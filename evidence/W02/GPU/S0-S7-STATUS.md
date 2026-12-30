# W02 / GPU — S0→S7 阶段状态与下一步（2026-12-29 10:45 CST）

> 依据：`Turbo4Pro-NativeMetal-GPU驱动适配分析.md` §5（S0–S7）+ `Turbo4Pro-NativeMetal-移植工程攻略与进展.md`（M0–M9 看板）。
> 本轮新增：S1 的「GMEM 先读后写」真机验证（`S1-gmem-probe.md`）。平台侧复核全绿（`w02-checks.txt`、`w02-cargo-test.txt`）。

| 阶段 | 状态 | 关键位置 / 证据 | 未完成项 |
|---|---|---|---|
| **S0 源码与常量基线** | ✅ | `~/WorkBuddy/nativemetal-825`（branch `feat/adreno825-ios26`，基线 `19d7e705`，HEAD `85667e3`）；`verify_mesa_pin.py` PASS（11 个 Mesa 头 bit-exact，pin `85fda3b36405`）；生成头 `cpp/pm4-a740/third_party/mesa-registers/generated/a6xx.xml.h` 含 2319 处 `A8XX_*`（gen8 寄存器在 Mesa 的 `a6xx.xml` 里，行 1226-1227 / 4427-4428 为 `A8XX-` 专属） | — （a8xx 无独立 xml；已按 pin 原样） |
| **S1 内核 gen8 真值** | ✅（本轮补完探测） | `xnu-src/xnu-12377.121.6/bsd/dev/adreno8/adreno8_gpu.c:472-507`（GMEM probe pre / adopt / KGSL fallback），`:536` diag18 TRUTH；`bsd/dev/annibale/annibale_gpu_dispatch.c:68-83`（825 / 0x260000 / 0x44030000 / VA 0x12 GiB / UBWC 5 / BANK 16 / TRAP 0x1fffffffff000）；真机 diag45a 日志三处 `GMEM probe pre: ... =0` → use KGSL base，`wrc=0` 82，无 SMMU fault/panic；固件 `evidence/Turbo4Pro/firmware/gen80000_{zap,aqe,gmu,sqe}` | 剩余真值 `UBWC_SWIZZLE/MACROTILE_MODE` 目前按 diag18 打印固定 6/1（来自现有寄存器设置），仍待逐寄存器对照 Mesa a8xx 定义复核 |
| **S2 契约与 schema** | ✅ | `schema/include/native_metal/resource_contract.h:17-24`（CHIP_ID 0x44030000 / GMEM base 0x04000000 / bytes 2490368 / TRAP / UBWC 5 / BANK 16 / MIN_ACCESS 32 / VA 48）；`schema/rust/src/resource.rs:9-15,35-39`；`verify_schemas.py` PASS | GOP 常量（1280×2772/stride/total）是否入 schema 待与 S4 对齐确认 |
| **S3 编译器接入** | 🟡 未完成（仅识别） | `cpp/air-to-nir/src/air_to_nir_cabi.cpp:268-272`：识别 `NM_AIR_CHIP_ADRENO_825` 但**拒绝编译**（Mesa pin 无 gen8 IR3）；`cpp/compiler-shim/src/compiler_shim.cpp:315` 识别 0x44030000 | 需要可编 gen8 IR3 的 Mesa 源码与静态库（`libnir.a`/freedreno），本机无 Mesa 构建树 → 阻塞；本机成品走的是 K90 的 Mesa AIR C 链 + `libannibaleair.dylib` |
| **S4 规划层移植** | ✅（参数层） | `rust/metal-plan/src/layout.rs:17-38`（825 usable 0x23B000、tile 64×32、4 CCU/2 slice）；`cargo test --workspace` 140 项全 ok | layout.rs 的 740/750 旧分支仍在（靠 `if chip_id == ADRENO825_CHIP_ID` 分派），未删除 |
| **S5 新建 cpp/pm4-a825** | 🟢 真值壳 + IBWriter + sysmem A2D clear 发射器（2026-12-29） | `cpp/pm4-a825/include/pm4_a825/pm4_a825_hw.h` + `ib_writer_a825.*` + `emitter_a825.*`（39 dword A825 clear 序列，A8XX 0x85xx bank）+ 两个测试；`tools/run_cpp_tests.py` 已接线；ASan/UBSan PASS；证据 `evidence/W03/GPU/S5-pm4-a825-emitter.md`、`S5-w03-tests.log` | gmem/ubwc/descriptors/sysmem_3d/静态寄存器表全量移植未做；S3 Mesa gen8 静态库、S6 `AnnibaleTransport`、S7 120Hz/GOP 对接未做；`MACROTILE_MODE` 真值仍缺；`cffdump` 交叉校验未做 |
| **S6 iOS26 前端与后端对接** | 🟡 走 K90 路线 | 真机现在用 K90 `annibalemetal.m`（_MTLDevice + initWithAcceleratorPort: + AnnibalaleGPU MSM-shaped）+ `hackios-xnu-kernel/bsd/dev/adreno8`，**不是** NativeMetal 的 S3–S5；`rust/backend-xnu-adreno/src/annibale.rs`（157 行）仅 ABI 映射表 | 将 NativeMetal S3–S5 接入 annibalemetal 底座；`AnnibaleTransport` IOKit 调用层未实现 |
| **S7 系统级验收** | 🟡 部分 | diag45a 日志：BootUI 清理 `BKDisplayRenderOverlayAppleLogo`、`[TouchEvents] contact 1 … touching`、`wrc=0` 82；桌面已显示、可触摸 | 打开应用卡白片（P3）；120Hz / LHBM / 面板 `o10u_42_02_0a_dsc_vid` 未对接（GOP 常量已取真值，见 `S7-panel-gop-truth.md`）；无帧率/温度留证 |

## 阻塞与建议顺序（下一轮）

1. **S6 的现实路径**：真机 Metal 能用的是 K90 栈，继续 NativeMetal 的 S3/S5 全量重写在无 Mesa gen8 构建树时不可推进 → 先把「打开应用白片」查清楚（P3），它决定能否与 K90 v0.3.9 对齐。
2. S5 之前需要造一个能在本机编 gen8 IR3 的 Mesa 构建树（或把 `cpp/air-to-nir` 的目标从 0x43050a01 换成走 Mesa `ir3` a8xx 的定义并补编译期依赖）。
3. S7 验收：面板真值已取到（`S7-panel-gop-truth.md`：htotal 1370 / vtotal 2848 / pclk 468.2112 MHz / stride 5120 / UBWC swizzle 6），下一步是把 GOP 常量入库并与 XNU 显示路径对接。

## W03 追加（2026-12-29）

- **P3 根因修正 + diag46 取证内核**：见 `evidence/W03/GPU/P3-diag45b-rootcause-and-diag46.md`；外部 API（gpt-6.1-sol）分析全文 `evidence/W03/GPU/API-2026-12-29-p3-diag45b-hfi-failure.md`。diag46 内核已编译并打包为 `out/boot-ios26-onyx-diag46.r54.img`（纯只读 diag21 诊断：HFI reason 分类 + BO 释放/复用 last-vs-retired），未真机启动。
- **S5 进展**：`evidence/W03/GPU/S5-pm4-a825-emitter.md`（IBWriter + A825 sysmem A2D clear 39 dword，ASan/UBSan PASS，run_cpp_tests 已接线）。
- **Android 运行时 + 官方固件 + `msm_kgsl.ko` 反汇编真值（W03 新方向）**：见 `evidence/W03/GPU/android-fw-msm_kgsl-gen860-truth-20261229.md`、原始 `android-gpu-live-20261229.txt`、解包 `fw-extract/`。要点：官方 vendor_boot DTB 的 GPU 节点与手机 live DTB 逐行一致；Android KGSL 运行时 11 档频点 = `adreno8_cx.c:148-161`；HFI 队列布局/0x1f994 门铃/HFI14 `{14,0}` 与 XNU 现有实现 bit 级同构；`adreno_gpu_core_gen8_6_0` 原始字段复核 gmem 0x04000000 / size 0x260000 / min_access 32 / UBWC 5 / bank 16 / 4 CCU；解出 gen8.6.0 HFI feature ID 表，发现 XNU boot 序列缺 Android 的 perf table(15)/640B inline/ACD(12)/CLX(21)/BCL(11)/LPAC(24)/HW_FENCE(25) 且 cmdline 未开 ifpc/preempt（已发外部 API 评估，输出待回）。
- **diag47 只读快照内核（P3 取证增强，未真机启动）**：`evidence/W03/GPU/P3-diag47-readonly-snapshot.md`；在 diag46 上仅增 `adreno8_hfi_snapshot()`（GMU 9 个只读状态字 + q0/1/2 队列头）+ `hfi_tx`（ID 3/10/11/14/15 前两字）diag21，不改状态机/恢复顺序/无新 feature；`out/mach.development.onyx-diag47` sha256 `3f5660df…089899`，`out/boot-ios26-onyx-diag47.r54.img` sha256 `3d2e1acb…1d1c905`。外部 API 复核输出 `evidence/W03/GPU/API-2026-12-29-p3-diag46-android-gen860-hfi.md`（结论：先真机跑 diag46/47 拿首错分支，再决定是否 gated 补 feature；HFI 15/3 已发，勿误判缺失）。

- **diag47 真机 RAM-only 结果（P3 未复现）+ Gemini 协同 + diag48**：`evidence/W03/GPU/P3-diag47-live-no-repro-and-diag48.md`、`API-2026-12-29-p3-diag47-gemini.md`、`API-2026-12-29-p3-diag48-review-gemini.md`。diag47 日志 `out/logs/diag47-p3-hfi-live-20261229.log`（1,120,552 B）无 GPU_REPORT/hfi_why/hfi_failed/hfi_snap/Metal 失败，HFI 启动 9 条全部 ACK，健康运行 BO_REUSE 常见 last=retired+1，input26-service 连续 tl: split 后日志截断。Gemini 4-hydrogen（用户提供 API；gemini-2.0-flash 404，neon 524，gpt-6.1-sol 404）确认优先抓 HFI 首错分支、BO lifecycle 降级，并审查通过 diag48 方案。diag48 已离线编译：移除 BO 热路径 IOLog，128 项内存事件 ring 仅在故障快照 dump 32 条；hfi_snapshot 加 hfi_snap_sw + bo_recent；GPU_REPORT 路径调用快照；hfi_tx 由 boot-arg `adreno8_hfi_trace` 默认 0 控制。`out/mach.development.onyx-diag48` 22,354,104 B sha256 `45d9da10103ee9114131bcdb0f4696beaaa95985b4897e70b9326c5d859e45d3`；`out/boot-ios26-onyx-diag48.r54.img` sha256 `5c22166691abdac317df83b1b314eed8fff3b3c05346ab5d68cb0aa4f8865041`。未真机启动（本轮系统约束禁止重启/刷写相关操作）。
