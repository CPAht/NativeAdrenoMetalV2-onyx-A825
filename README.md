# NativeAdrenoMetalV2 · onyx / Adreno 825 原生 GPU 移植全量归档

> Redmi Turbo 4 Pro / POCO F7（`onyx`，Qualcomm SM8735，**Adreno 825 `0x44030000` / Gen8.6.0**，1280×2772@120 Hz），iOS 26.6.2 `23G90` / XNU `12377.121.6`，机型 `iPhone18,2`。
> 归档日期：2026-12-30。原则：**有据可依、单变量、编译≠可用、未验证明确标注、不猜改硬件、不提交厂商闭源二进制**。

---

## 一句话结论

**内核 GPU 线已在真机跑通并修掉三条致命链；用户态 `NativeAdrenoMetalV2` 已真机产生 `[NM-V2 pid=...]` 提交与 `FENCE-DONE`；`AnnibaleTransport` 已落地并通过 31/31 离线测试；T1 已把 Mesa `85fda3b`（FD825）与 AIR 前端合一，主机 `--chip-id 0x44030000` 可把真实 Apple AIR 编成 A825 Gen8 IR3；T2 第一步已完成 A8XX 描述符打包器、UBWC5 布局计算器（58 用例 2461 检查）与 120 项格式表，T2 第二步完成 FD825 GMEM tile / VSC binning planner（33 pass / 31,943 项检查对拍 Mesa，并把 GMEM usable 真值 `0xF0000` 同步进 C++/Rust/测试）；T2 第三步把 GMEM binning / bin-size / tile-select 的 A8XX PM4 发射落地（`gmem_emit_a825`：7 个 FD825 用例、114 份完整 tile-select dump、12,095 项检查逐 dword 对拍 Mesa 转写 oracle，7/7 变异测试被杀），T2 第四步落地 tile begin/end / cond load-store / tile_render_end（同一批 7 用例 16 小节 3,528 项检查，14/14 变异被杀），T2 第五步（上）落地 resolve/store blit 载荷与 VSC state 交接（`blit_emit_a825` + `vsc_state_emit_a825`：6 个 blit 用例 + 15 单元 + 2 组合共 23 用例 363 项检查 + 169 项负向/容量/切段检查，25/25 变异被杀），T2 第五步（下）落地 sysmem 3D 直接渲染框架与 MSAA/MRT 状态接线（`sysmem_emit_a825`：MSAA CRB 6 对 13 dword、`update_msaa`、空 `render_cntl`、sysmem bin-size 33、CCU 切换 29/33/0/6、`sysmem_render_begin` 95/99/66/72、`render_end` 13、resolve/unresolve 前导收尾 5/7/5/5/9；26 用例 741 项检查 + 178 项负向/容量/切段检查，27/27 变异被杀），T2 第六步落地 `resolve_sysmem` 的 CP_BLIT 载荷（`resolve_sysmem_emit_a825`：A2D setup 10 / coords 3·5 / src color·depth 10 · stencil 6 / dst color·depth 9 · stencil 5 / `CP_BLIT` run 2 / 组合 resolve 39·31·60·68 dword；15 用例 844 项检查 + 143 项负向/容量/切段检查，24/24 变异被杀）与 VSC 交接续（`vsc_state_emit_a825` 新增 `set_pred_bit` 4、`lrz_after_bv` 5、`lrz_before_tiles` 4/8、`thread_br_patchpoint` 2、`tile_render_begin_vsc` 40/44/17/21/6/10 dword；14 用例 246 项检查 + 101 项负向/容量/切段检查，18/18 变异被杀），T2 第七步落地 GMEM store/load 的 `CP_COND_REG_EXEC` 谓词体与 `FAST_STORE`/`NO_FAST_STORE` 选择（`store_load_pred_emit_a825`：`set_pred_mask` 4 dword、`cond_exec_*` 3+body dword、store 组合 14/11/8/5 dword、load 组合 9/6 dword；13 用例 153 项检查 + 93 项负向/容量/切段检查，20/20 变异被杀；oracle 跑 Mesa 真实占位+回填+空体回滚），全部对 Mesa 85fda3b 逐位对拍。剩余硬缺口是 LRZ 启用路径（非 NULL 图）、并发 binning 握手、blit 2D/3D 慢路径（3D store/load + `RB_CLEAR_TARGET` 切换）、描述符→PM4 状态发射、120 Hz GOP 对接、iOS 真机原生栈闭环与系统级性能验收。**

对标 GitHub 最成功的 `NativeAdrenoMetalV2` 项目 [`breezeczz/UniXNU-caihong`](https://github.com/breezeczz/UniXNU-caihong)（77★，A750，9/9 项真机验收、CP2077 44.57 FPS）与最可比的 Gen8+iOS26 项目 [`chashaochang/NativeMetal-Adreno830`](https://github.com/chashaochang/NativeMetal-Adreno830)（93 提交、Mesa.patch 22 文件、120 FPS 游戏真机），当前差距是 **「完整 A825 PM4 发射器（gmem binning/bin-size/tile-select、tile begin/end、resolve/store、sysmem 3D 框架与 MSAA 状态、resolve_sysmem 2D CP_BLIT、VSC 交接谓词/LRZ 钩子、store/load `CP_COND_REG_EXEC` 谓词体已发射；LRZ 启用路径、并发 binning 握手、慢路径与描述符状态尚未发射）」+「iOS 真机原生栈与工程验收/CI 闭环」**（编译器后端已于 T1 达成主机可用；描述符/UBWC5 布局、GMEM tile/VSC binning 规划与 binning/bin-size/tile-select 发射已于 T2 前三步达成主机对拍）。详见 [`docs/GAP-ANALYSIS.md`](docs/GAP-ANALYSIS.md)。

2026-12-30 新增同机型一手对标：[`defixoff/hakios-onyx-27.2 @ 90766d16`](https://github.com/defixoff/hakios-onyx-27.2) 的 onyx A825 GPU 已真机 100.3 FPS 平均（走 `metal2vulkan + Turnip`），其原生 Metal 栈 `HakiosMetal` 在 redwood/A642 iOS 27.2 跑通 Liquid Glass；本仓已收录其 GPU 源码与补丁作为 [`reference/hakios-onyx-27.2/`](reference/hakios-onyx-27.2/NOTICE.md)，并给出合并本机两棵 Mesa 树的可执行路线：[`docs/2026-12-30-defixoff-hakios-onyx-27.2-gpu-analysis.md`](docs/2026-12-30-defixoff-hakios-onyx-27.2-gpu-analysis.md)。

---

## 快速导航

| 文档 | 内容 |
|---|---|
| [`docs/STATUS.md`](docs/STATUS.md) | **全量进展台账**：S0–S7 / M0–M9 / P0–P4 / diag17–diag56，逐项写清「已做到 / 未做到 / 还缺哪些」 |
| [`docs/GAP-ANALYSIS.md`](docs/GAP-ANALYSIS.md) | **与 GitHub 最成功项目的差距清单**（分维度量化表 + 逐层技术差距 + 结构性根因 + 追赶门禁） |
| [`docs/BENCHMARKS.md`](docs/BENCHMARKS.md) | 对标项目一手数据、星标/提交/实测指标与来源链接（可复核） |
| [`docs/TRUTH.md`](docs/TRUTH.md) | onyx A825 原厂固件与真机读出的确定性真值表（含「缺真值」项） |
| [`docs/FILE-INDEX.md`](docs/FILE-INDEX.md) | **全仓库逐文件索引**（来源路径、大小；408 个未上传厂商二进制的 SHA-256 清单说明） |
| [`docs/AI-PROMPTS.md`](docs/AI-PROMPTS.md) | 可直接复制的 AI 提示词：总纲、外脑、单变量改码、T1/T2/T3、上机判据、止损 |
| [`docs/2026-12-30-defixoff-hakios-onyx-27.2-gpu-analysis.md`](docs/2026-12-30-defixoff-hakios-onyx-27.2-gpu-analysis.md) | **同机型 GPU 深度拆解与落地路线**（2026-12-30，含 A825 真值对照、Mesa 两树合一、手机只读采集命令） |
| [`docs/T0-live-capture-20261230.md`](docs/T0-live-capture-20261230.md) | **T0 真机只读补采裁决**（35 份原始输出在 `evidence/T0-live-20261230/`）：`ACTLR=0x32b`、fuse `0xf2`→bin 2、四固件名、GMU 500/650 MHz 全闭合 |
| [`docs/T1-mesa-gen8-a825-ir3-20261230.md`](docs/T1-mesa-gen8-a825-ir3-20261230.md) | **T1 编译器合一验收**（`patches/t1/` 两份补丁）：AIR 前端 + `--chip-id` 合入 Mesa `85fda3b`（FD825），主机编出 `libair.a` / `libfreedreno_ir3.a` / `ir3_compiler`，A825 真实 AIR→IR3 117/516 指令，A740 对照 112 指令 |
| [`docs/T2-a8xx-descriptors-20261230.md`](docs/T2-a8xx-descriptors-20261230.md) | **T2 第一步：A8XX 描述符 / UBWC5 布局 / 格式表**：`descriptors_a825` 26 tex + 5 buf + 8 sampler golden 逐比特一致；`ubwc_a825` 58 个 FD825 `fdl6_layout_image` 用例 2461 项一致；120 项格式表实测；FD825 GMEM usable 真值 `0xF0000` 与旧常量 `0x23B000` 冲突裁决 |
| [`docs/T2-gmem-planner-20261230.md`](docs/T2-gmem-planner-20261230.md) | **T2 第二步：FD825 GMEM tile / VSC binning planner**：GMEM 常量同步 `0xF0000`（C++/Rust/测试，`cargo test --workspace` 140 ok）；`gmem_a825`（FULL/AVOID_CCU、附件共享、D32S8 stencil、layers 移位、VSC pipe 32、divisor 1..6）33 pass / 31,943 项检查一致，变异测试有效；仅规划层、未发 PM4 |
| [`docs/T2-gmem-emit-20261230.md`](docs/T2-gmem-emit-20261230.md) | **T2 第三步：FD825 GMEM binning / bin-size / tile-select 的 PM4 发射**：`gmem_emit_a825`（binning pass begin 66 dword / end `15+18×used`、bin-size 33 dword、window scissor/offset、hw 67 / no-hw 62 dword tile select、`CP_SET_BIN_DATA5_OFFSET` `ABS_MASK`、蛇形 tile 遍历）；7 用例 / 114 份完整 tile dump / 12,095 项逐 dword 对拍，7/7 变异被杀；FDM、cond load/store、resolve/store、sysmem_3d 未做 |
| [`docs/T2-gmem-tile-20261231.md`](docs/T2-gmem-tile-20261231.md) | **T2 第四步：FD825 tile begin/end、cond load/store 与 tile_render_end 的 PM4 发射**`gmem_emit_a825` 新增 `tile_render_begin_regs`/`sysmem_render_begin_regs`、`cond_for_load_stores`（`CP_REG_TEST`）、`lrz_before_tile_null`（CRB 17 dword）、`lrz_disable_cntl`、`tile_select_ex`（custom_resolve + cond）、`tile_draw_end`（`END_OF_DRAWS` + cond 重发）、`tile_store_begin`（`BIN_RESOLVE`）、`tile_end`（WFI + `RENDER_END`）、`tile_render_end`（LRZ 禁用/FLUSH + reslist overflow + `CCU_RESOLVE_CLEAN`）；7 用例 / 3,528 项逐 dword 对拍，14/14 变异被杀；T2.3 golden 逐字节未变；resolve/store blit、VSC state 交接、LRZ 启用路径、sysmem_3d 未做 |
| [`docs/T2-resolve-vsc-20261231.md`](docs/T2-resolve-vsc-20261231.md) | **T2 第五步（上）：FD825 resolve/store blit 载荷与 VSC state 交接的 PM4 发射**：`blit_emit_a825`（`event_blit_setup` / `event_blit_run` 三形态 13/9/11 dword、`STORE_AND_CLEAR` 清色块、`tu6_emit_blit_scissor`、`tu_emit_resolve_group`）+ `vsc_state_emit_a825`（`CP_REG_TO_MEM` 32 pipe、`CP_WAIT_MEM_WRITES`/`CP_WAIT_FOR_ME`、`CP_THREAD_CONTROL`、`CP_EVENT_WRITE7 INC_BV_COUNT` + `RM7_BIN_VISIBILITY_END`、`CP_BV_BR_COUNT_OPS`、`CP_SET_PSEUDO_REG`、`CP_MEM_TO_SCRATCH_MEM`、`CP_SKIP_IB2_ENABLE_*`、组合 handoff hw 31 / no-hw 13 dword）；23 用例 / 363 项逐 dword + 169 项负向/容量/切段，25/25 变异被杀；无 2D/3D 慢路径、无谓词、无 LRZ 图与并发 binning 握手、无 sysmem_3d 未做 |
| [`docs/T2-sysmem-msaa-20261231.md`](docs/T2-sysmem-msaa-20261231.md) | **T2 第五步（下）：FD825 sysmem 3D 直接渲染框架与 MSAA/MRT 状态接线的 PM4 发射**：`sysmem_emit_a825`（`tu6_emit_msaa` CRB 6 对 13 dword、`tu6_update_msaa` 0→1×、空 `tu6_emit_render_cntl`、sysmem bin-size 33、`tu_emit_cache_flush_ccu(SYSMEM)` 29/33/0/6、`tu6_sysmem_render_begin` 95/99/66/72、`tu6_sysmem_render_end` 13、resolves/unresolves 前导收尾 5/7/5/5/9）；26 用例 / 741 项逐 dword + 178 项负向/容量/切段，27/27 变异被杀；无 FDM/autotune、无 LRZ 启用路径、无 `resolve_sysmem` 2D copy、无 MRT/描述符状态、无谓词/慢路径 |
| [`docs/T2-resolve-sysmem-20261231.md`](docs/T2-resolve-sysmem-20261231.md) | **T2 第六步：FD825 resolve_sysmem 的 CP_BLIT 载荷与 VSC 交接续（谓词 / LRZ 钩子 / 非 binning 线程补丁点）的 PM4 发射**：`resolve_sysmem_emit_a825`（r2d_ops 2D A2D：`r2d_setup_common` 10、`r2d_coords` 3/5、`r2d_src` color/depth 10 · stencil 6、`r2d_dst` color/depth 9 · stencil 5、`r2d_run` `CP_BLIT(BLIT_OP_SCALE)` 2、`resolve_sysmem` 组合 39/31/60/68；S8↔Z24S8 fixup、D32S8 depth/stencil、UBWC、sRGB、10_10_10_2 remap）+ `vsc_state_emit_a825` 续（`set_pred_bit` 4、`lrz_after_bv` 5、`lrz_before_tiles` 4/8、`thread_br_patchpoint` 2、`tile_render_begin_vsc` 40/44/17/21/6/10 dword）；resolve 15 用例 / 844 项 + 143 项负向/容量/切段，24/24 变异被杀；VSC 14 用例 / 246 项 + 101 项负向/容量/切段，18/18 变异被杀；无 r3d_ops、无 LRZ 启用路径、无并发 binning 握手、无 store/load 谓词体/慢路径 |
| [`docs/T2-store-load-pred-20261231.md`](docs/T2-store-load-pred-20261231.md) | **T2 第七步：FD825 GMEM store/load 的 `CP_COND_REG_EXEC` 谓词体与 `FAST_STORE`/`NO_FAST_STORE` 选择**：`store_load_pred_emit_a825`（`tu7_set_pred_mask` 4 dword、`tu_cond_exec_start/end` 预算等价形式 3+body、`tu_begin/end_load_store_cond_exec`、FAST/NO_FAST 括号、`tu_store_gmem_attachment` A7XX+ 信封 14/11/8/5、`tu_load_gmem_attachment` 信封 9/6；`has_fdm && !AVOID_CCU` 拒绝；body 按 dword delta 校验）；13 用例 / 153 项逐 dword + 93 项负向/容量/切段，20/20 变异被杀；无 3D 慢路径 body、无 `REG_COMPARE`/`THREAD_MODE` 模式、无 `cffdump`/上机 |
| [`docs/T2-ib-validate-20261231.md`](docs/T2-ib-validate-20261231.md) | **T2 第八步：A8XX PM4 结构校验器 + A8xx 常量第二来源核对**：`ib_validate_a825`（重建-比对解码、两遍先验证后写、`bad_word` 精确定位、拒绝不改输出、输入不可变）；296 项断言、16/16 变异被杀、直接解析 Mesa golden 片段；`tools/crosscheck_a8xx_regs.py` 对撞 Snapintosh `AdrenoA8xxRegs.h`：378 寄存器 + 266 字段 0 冲突、68 个自用 token 全解析；纯结构校验，**通过 ≠ 硬件授权** |
| [`docs/T2-resource-list-20261231.md`](docs/T2-resource-list-20261231.md) | **T2 第九步：`CP_RESOURCE_LIST` BV/BR 资源声明**：并发 bin / LRZ 双缓冲唯一的握手手段；`tu_lrz.cc:487-517` 三形态 + `tu_lrz.cc:948-956` 溢出形态逐行转写；1 BV / 1 BR 两种互斥形态各 4 payload；132 项断言 + 18/18 变异被杀；**从未在真机执行** |
| [`docs/2026-12-31-integration-log.md`](docs/2026-12-31-integration-log.md) | **外部参考整合台账**：把同类项目里"收进来/已落地/待落地/不采纳"四类分开记——vendor 进 `reference/` 的两份 MIT 源（yupei AdrenoPM4 kit、Snapintosh 寄存器头）、已落地的 P0 两项、T2.9–T2.12 的顺序与判定标准，以及整包套用/直接改 A825 真值/一次跳 pin 等明确不采纳的理由 |
| [`docs/2026-12-31-peer-projects-survey.md`](docs/2026-12-31-peer-projects-survey.md) | **同类项目外部调研**：Mesa 主线已有 A825（`0xffff44030000`，GMEM 2432 KiB / 4 CCU / 2 slice / `a8xx_vpc_cache_med`）→ T1 的「pin 无 gen8 IR3」其实是 pin 太老；`Snapintosh` 栈（1,419★）解剖：`air2ir3`（Mesa `bbeb2dca` + 4 个「只编 nir+ir3」补丁、`BINDING-ABI.md` §5 命令流清单、32,125/32,136 shader 覆盖口径）、`SnapMetal`（a8xx Metal→PM4，A2D blit 与我们的 T2.6 同构，`emit_lrz_off` 先关 LRZ）、`AdrenoA8xxRegs.h`（562 KB 第二来源寄存器真值）、`compat/adreno-ib-command`（IB 校验/patchpoint 重定位/资源列表）；turnip `gen8` 的 A825 entry 与 `disable_gmem`/`nolrz`/shared-mem 开关；同机型 onyx 两个 0★ 仓库（设备包 + `redwood_ufshc.c`）；附 P0–P3 采纳清单与诚实边界 |

---

## 仓库结构

```text
.
├── docs/                      状态、差距、基准、真值、索引、提示词
│   └── source-reports/        9 份桌面原始总报告全文（不改动）
├── source/
│   ├── nativemetal-825/       完整 A825 fork 源码（含未提交 S5 发射器与面板真值）
│   ├── kernel-gpu/            当前内核 adreno8 / AnnibaleGPU 源码快照（含 diag46–56 未提交修复）
│   ├── tools/                 build-nativemetal.sh / capture / check-capture / repack_boot 等
│   └── legacy-adrenometal-plugin/
│                              已弃用 m2v+Turnip 插件，仅作对照（不是 NativeAdrenoMetalV2）
├── patches/
│   ├── 0036-*.patch           内核零地址解映射致命链修复
│   ├── 9901-onyx-gpu-diag46-56-uncommitted.patch
│   │                          diag46–56 内核 GPU 未提交差异（583 行，首次进版本控制）
│   └── t1/
│       ├── 0001-mesa85fda3b-air-a825-ir3.patch
│       │                      Mesa 85fda3b + AIR 前端 + --chip-id（18 文件，dry-run PASS）
│       └── 0002-native-a825-compiler-dispatch.patch
│                              本仓 air_to_nir_cabi / compiler_shim A825 gen8 分派
├── integration/
│   └── annibale_transport.rs  NativeAdrenoABI v2 → AnnibaleGPU 0x4147 隧道（31/31 离线测试通过）
├── reference/hakios-onyx-27.2/
│                              defixoff 同机型 GPU 源码/补丁/构建脚本参考副本（77 文件，见 NOTICE.md）
└── evidence/
    ├── W0/GPU, W1/GPU, W02/GPU, W03/GPU
    │                          全部 GPU 取证报告、上机日志、外脑分析、Android 固件真值、DT 文本
    ├── T0-live-20261230/      35 份 Android 现场只读输出
    ├── T1-mesa-gen8-a825/     A825 sweep 原始日志 + .ir3.bin + A740 对照
    ├── T2-a8xx-descriptors/   FD825 描述符/布局/格式/GMEM 的 Mesa 对拍 oracle 与 golden
    ├── T2-gmem-planner/       FD825 GMEM tile/VSC planner oracle、golden、C++/cargo 测试日志与变异测试
    ├── T2-gmem-emit/          FD825 GMEM binning / bin-size / tile-select 发射 oracle、golden、测试日志与变异测试
    ├── T2-gmem-tile/          FD825 GMEM tile begin/end / cond load-store / tile_render_end 发射 oracle、golden、测试日志与 14/14 变异测试
    ├── T2-resolve-vsc/        FD825 resolve/store blit 载荷 + VSC state 交接发射 oracle、golden、测试日志与 25/25 变异测试
    ├── T2-sysmem-msaa/        FD825 sysmem 3D 直接渲染框架 + MSAA 状态发射 oracle、golden、测试日志与 27/27 变异测试
    ├── T2-resolve-sysmem/     FD825 resolve_sysmem CP_BLIT（2D A2D）载荷发射 oracle、golden、测试日志与 24/24 变异测试
    ├── T2-store-load-pred/   FD825 GMEM store/load CP_COND_REG_EXEC 谓词体 oracle、golden、测试日志与 20/20 变异测试
    ├── T2-vsc-pred/           FD825 VSC 交接续（谓词 / LRZ 钩子 / 非 binning 线程补丁点）发射 oracle、golden、测试日志与 18/18 变异测试
    ├── onyx-ios26-docs/       全量进展/分析/计划/外脑文档
    └── binary-manifest.sha256 408 个未上传厂商二进制/大日志的路径与 SHA-256
```

---

## 实证摘要

### 已做到
- **A825 硬件真值闭环**：`chip_id 0x44030000`、GMEM `0x04000000/0x260000`、UBWC 5 / swizzle 6、4 CCU / 2 slice、VA 48 bit、面板 1280×2772@120 Hz / htotal 1370 / vtotal 2848 / pclk 468.2112 MHz / DSC 640×12、11 档频点。来源：`docs/TRUTH.md`、`evidence/W1/GPU/P-GAP-825-寄存器真值报告.md`、`evidence/W02/GPU/S7-panel-gop-truth.md`、`evidence/W03/GPU/android-fw-msm_kgsl-gen860-truth-20261229.md`。
- **内核 GPU 致命链修复并真机 PASS**：零地址解映射（`diag35`/`diag36g`）、64 位 TLBIVA 高位截断与 guard PTE 同步（`diag50`）、非 4 KiB 对齐 IB 误判 `IB unmapped`（`diag56`）；多轮 `BO_FAIL=0`、`smmu_fault=0`、`wrc=0`、`context_fail=0`、`didFinishFirstBoot=1`。
- **用户态 `NativeAdrenoMetalV2` 真机提交**：`diag50` 1039 条 `[NM-V2 pid=...]` / 78 条 `FENCE-DONE`；`diag56` Preferences/Maps 等 App 提交 `rc=0`、`FENCE-DONE ms=5.62`（`rp=1206x2622`）。
- **`cpp/pm4-a825` 离线真值壳 + IBWriter + 39 dword sysmem A2D clear**：ASan/UBSan 0 warning，9 项测试通过，`run_cpp_tests.py` 已接线（`evidence/W03/GPU/S5-pm4-a825-emitter.md`）。
- **T2 第一步（描述符 / UBWC5 / 格式表，主机对拍）**：`descriptors_a825.h/.cpp`（26 tex + 5 buf + 8 sampler + null/UBO + 负例逐比特一致）、`ubwc_a825.h/.cpp`（58 个 FD825 `fdl6_layout_image` 用例 2461 项检查一致，120 项格式属性表实测，变异测试有鉴别力）、`verify_mesa_pin.py` 13 头 PASS、C11 ABI 检查通过；证据 `evidence/T2-a8xx-descriptors/`，结论见 `docs/T2-a8xx-descriptors-20261230.md`。
- **T2 第二步（GMEM tile / VSC binning planner，主机对拍）**：GMEM usable 真值 `0xF0000` 已同步（`pm4_a825_hw.h`、`pm4_a825_test.cpp`、`rust/metal-plan/src/layout.rs`）；`gmem_a825.h/.cpp` 移植 Mesa `tu_pass.cc`/`tu_util.cc`，33 pass / 31,943 项检查 golden 一致、变异测试可捕获对齐缺陷、负例与 carveout 一致性通过；`run_cpp_tests.py` 全 PASS、`cargo test --workspace` 140 ok；证据 `evidence/T2-gmem-planner/`，结论见 `docs/T2-gmem-planner-20261230.md`。
- **T2 第三步（GMEM binning / bin-size / tile-select PM4 发射，主机对拍）**：`gmem_emit_a825.h/.cpp`（145+497 行）把 planner 的 `tile_w/h`、`pipe_config[32]`、`pipe_sizes[32]` 接进 `IbWriter`，发射 binning pass begin/end（含 VSC pipe 表与 overflow test）、binning/gmem 两种 33-dword bin size、window scissor/offset、hw/no-hw tile select 与蛇形 tile 遍历；`pm4_a825_gmem_emit_test.cpp`（2,096 行，内嵌 1,465 行 golden）7 用例 / 114 份完整 tile dump / 12,095 项逐 dword 一致 + 负例/不变量/分段检查，7/7 变异被杀；`run_cpp_tests.py` 全 PASS；证据 `evidence/T2-gmem-emit/`，结论见 `docs/T2-gmem-emit-20261230.md`。
- **T2 第四步（tile begin/end、cond load/store、tile_render_end PM4 发射，主机对拍）**：`gmem_emit_a825` 扩至 224+700 行，新增 `emit_a825_tile_render_begin_regs` / `sysmem_render_begin_regs`、`cond_for_load_stores`（`CP_REG_TEST`）、`lrz_before_tile_null`（CRB 17 dword）、`lrz_disable_cntl`、`tile_select_ex`（`custom_resolve` + cond 谓词）、`tile_draw_end`（`RM6_BIN_END_OF_DRAWS` + cond 重发）、`tile_store_begin`（`RM6_BIN_RESOLVE`）、`tile_end`（WFI + `RM6_BIN_RENDER_END`）、`tile_render_end`（LRZ 禁用/FLUSH + onchip reslist overflow 复位 + `CCU_RESOLVE_CLEAN`）；`pm4_a825_gmem_tile_test.cpp`（2,383 行，内嵌 1,765 行 golden）7 用例 16 小节 / 3,528 项逐 dword + 结构不变量/负例/分段，14/14 变异被杀；T2.3 golden 逐字节未变；`run_cpp_tests.py` 全 PASS；证据 `evidence/T2-gmem-tile/`，结论见 `docs/T2-gmem-tile-20261231.md`。
- **T2 第五步（下）（sysmem 3D 直接渲染框架 + MSAA/MRT 状态接线 PM4 发射，主机对拍）**：新增 `sysmem_emit_a825.h/.cpp`（162+416 行）：`emit_a825_msaa`（`tu6_emit_msaa<A8XX>`：`CP_CONTEXT_REG_BUNCH` 6 对 TPL1 0xb300/0xb301、GRAS 0x8232/0x8233、RB 0x8802/0x8803，`samples=log2(vk_samples)`、`msaa_disable |= samples==MSAA_ONE`，13 dword）、`emit_a825_update_msaa`（0→1×）、`emit_a825_render_cntl`（A8XX 空特化 0 dword）、`emit_a825_sysmem_bin_size`（33 dword：`GRAS_SC_BIN_CNTL`/`RB_CNTL` = `0x30000000`、CRB 13 全 0、`RB_RESOLVE_CNTL_3`=0）、`emit_a825_sysmem_ccu`（`RB_CCU_CACHE_CNTL`=`0x00180118`、VPC attr CRB 9 对、`CCU_CLEAN/INVALIDATE` 事件、`CP_THREAD_CONTROL` BOTH 与 BR|`CONCURRENT_BIN_DISABLE`；prev Gmem 29 / Unknown 33 / Sysmem 0 / 无 VPC 6 dword）、`emit_a825_sysmem_render_begin`（95/99/66/72 dword：scissor 6 → window offset 11 → bin size 33 → `RB_BUFFER_CNTL` 0x3FF + `RB_CLEAR_TARGET` SYSMEM → `RM6_DIRECT_RENDER` → `CP_SKIP_IB2_ENABLE_GLOBAL 0` → CCU 切换 → visibility 1 → mode 0 → GRAS/RB FOVEAT 复位）、`emit_a825_sysmem_render_end`（13 dword：skip IB2 + LRZ 禁用 CNTL + `LRZ_CACHE_FLUSH` + `CP_EVENT_WRITE7` 5 dword flags `09040001` onchip 5）、`emit_a825_sysmem_resolve_begin`（5/7）、`emit_a825_sysmem_unresolve_begin`（5）、`emit_a825_sysmem_unresolve_end`（5/9）；`pm4_a825_sysmem_msaa_test.cpp`（947 行，内嵌 129 行 golden）26 用例 / 741 项逐 dword + 178 项负向/不变量/容量/切段，27/27 变异被杀；`run_cpp_tests.py` 全 PASS；证据 `evidence/T2-sysmem-msaa/`，结论见 `docs/T2-sysmem-msaa-20261231.md`。
- **T2 第五步（上）（resolve/store blit 载荷 + VSC state 交接 PM4 发射，主机对拍）**：新增 `blit_emit_a825.h/.cpp`（125+220 行）与 `vsc_state_emit_a825.h/.cpp`（130+209 行）：`event_blit_setup`（6 dword：`RB_RESOLVE_GMEM_BUFFER_INFO(samples=log2)` + `RB_RESOLVE_CNTL_0=0` + `RB_RESOLVE_OPERATION`）、`RB_RESOLVE_CLEAR_COLOR_DW0..3`（5 dword）、`tu6_emit_blit_scissor`（3 dword 相邻 pkt4 对，空矩形不发，`ALIGN_POT` 展开）、`event_blit_run`（`RB_RESOLVE_SYSTEM_BUFFER_INFO` + flag 包 + gmem 包 + `CCU_RESOLVE`；彩色/深度含 att 13、stencil 9、无 att 11 dword；D32S8 深度 `FMT6_32_FLOAT`、单独模板 `FMT6_8_UINT` 清 FLAGS + `RB_RESOLVE_SYSTEM_BUFFER_PITCH` 无 flag 包）、`CCU_END_RESOLVE_GROUP`（2 dword）；VSC：`CP_REG_TO_MEM`(32)+`CP_WAIT_MEM_WRITES`+`CP_WAIT_FOR_ME`+`CP_THREAD_CONTROL`(BR/BV/BOTH + CB disable)+`CP_EVENT_WRITE7(DUMMY_EVENT|INC_BV_COUNT)`+`CP_SET_MARKER(RM7_BIN_VISIBILITY_END)`+`CP_BV_BR_COUNT_OPS`+`CP_SET_PSEUDO_REG`(10 dword)+`CP_MEM_TO_SCRATCH_MEM`+`CP_SKIP_IB2_ENABLE_GLOBAL/LOCAL`，组合 handoff hw 31 / no-hw 13 dword；`pm4_a825_blit_vsc_test.cpp`（947 行，内嵌 122 行 golden）23 用例 / 363 项逐 dword + 169 项负向/不变量/容量/切段，25/25 变异被杀；`run_cpp_tests.py` 全 PASS；证据 `evidence/T2-resolve-vsc/`，结论见 `docs/T2-resolve-vsc-20261231.md`。
- **T2 第六步（resolve_sysmem CP_BLIT 载荷 + VSC 交接续 PM4 发射，主机对拍）**：新增 `resolve_sysmem_emit_a825.h/.cpp`（213+569 行）：`emit_a825_a2d_setup`（10 dword：`RB_A2D_PIXEL_CNTL`/`RB_A2D_BLT_CNTL`/`GRAS_A2D_BLT_CNTL(A8XX)`/`TPL1_A2D_BLT_CNTL(A8XX)`/`SP_A2D_OUTPUT_INFO(A8XX)`，`is_src_yuv`、sRGB、`10_10_10_2→16_16_16_16_FLOAT` remap）、`emit_a825_a2d_coords`（DEST 3 / 全 8 dword，`src_x==-1` 跳过源坐标）、`emit_a825_a2d_src` / `dst`（Color 10/9 含 `fixup_src/dst_format` 与 flag 包；Depth 10/9 强制 `FMT6_32_FLOAT`；Stencil 6/5 强制 `FMT6_8_UINT` 清 `FLAGS` 无 flag 包）、`emit_a825_a2d_run`（FD825 `CP_BLIT(BLIT_OP_SCALE)` 2 dword；eco 不一致/quirk 分支由 `A825A2dRunCfg` 建模）、`emit_a825_resolve_sysmem_2d`（setup → coords → `for_each_layer` 每层 coords/src/dst/run，原子预留 39/31/60/68 dword；`dst_multisampled` 拒绝）；`pm4_a825_resolve_sysmem_test.cpp`（1,180 行，内嵌 128 行 golden）15 用例 / 844 项逐 dword + 143 项负向/不变量/容量/切段，24/24 变异被杀；`vsc_state_emit_a825` 扩至 206+339 行：`emit_a825_set_pred_bit`（`CP_REG_TEST` PRED_UPDATE 4 dword）、`emit_a825_lrz_after_bv`（`CP_COND_REG_EXEC(PRED_TEST CB_ENABLED){LRZ_CACHE_FLUSH}` 5 dword）、`emit_a825_lrz_before_tiles`（FIRST_TILE 4 + `CLEAR_LRZ_RESOURCE` 4）、`emit_a825_thread_br_patchpoint`（2 dword）、`emit_a825_tile_render_begin_vsc`（handoff + LRZ after BV + before_tiles 组合 40/44/17/21/6/10 dword）；`pm4_a825_vsc_pred_test.cpp`（599 行，内嵌 54 行 golden）14 用例 / 246 项逐 dword + 101 项负向/不变量/容量/切段，18/18 变异被杀；`run_cpp_tests.py` 全 PASS；证据 `evidence/T2-resolve-sysmem/`、`evidence/T2-vsc-pred/`，结论见 `docs/T2-resolve-sysmem-20261231.md`。

- **T2 第七步（GMEM store/load `CP_COND_REG_EXEC` 谓词体 + `FAST_STORE`/`NO_FAST_STORE` 选择，主机对拍）**：新增 `store_load_pred_emit_a825.h/.cpp`（153+164 行）：`emit_a825_set_pred_mask`（`CP_REG_TEST` PRED_UPDATE 4 dword）、`emit_a825_cond_exec_pred` / `_load_store` / `_fast_store` / `_no_fast_store`（`CP_COND_REG_EXEC` 3+body dword，空体不发等于 Mesa 回滚）、`emit_a825_gmem_store_pred_envelope`（`[cond_store: LOAD_STORE{ [has_fdm: FAST_STORE{fast}] [has_fdm: NO_FAST_STORE{slow}] }]`，14/11/8/5 dword，`!has_fdm` 时慢路径不发）、`emit_a825_gmem_load_pred_envelope`（9/6 dword）；`pm4_a825_store_load_pred_test.cpp`（647 行，内嵌 40 行 golden）13 用例 / 153 项逐 dword + 93 项负向/不变量/容量/切段，`tools/mutate_store_load_pred.py` 20/20 变异被杀；oracle `store_load_pred_oracle.cpp`（328 行）跑 Mesa 真实占位+回填+空体回滚机制；`run_cpp_tests.py` 全 PASS；证据 `evidence/T2-store-load-pred/`，结论见 `docs/T2-store-load-pred-20261231.md`。
- **T2 第八步（A8XX PM4 结构校验器 + A8xx 常量第二来源核对，主机对拍）**：新增 `ib_validate_a825.h/.cpp`（63+110 行）——`ib_type4_header` / `ib_type7_header` 编码器（type4 拒绝域 `reg ≤ 0x3ffff`、`1 ≤ count ≤ 127`、寄存器序列不回绕；type7 拒绝域 `opcode ≤ 127`、`count ≤ 0x3fff`；奇校验位用 popcount 自算，`0` 表示不可编码）与 `ib_validate`（**解码即重建-比对** + **两遍「先全量校验、再写出」** + `bad_word` 精确定位 + 拒绝时不写任何输出 + 输入不可变 + 减法形式截断检查）。语义借同 SoC（SM8735）同 GPU（A825 `0x44030000`）的 `insen01/yupei-adreno825-metal-build` `kits/AdrenoPM4`（MIT）`AdrenoPM4Plan`，未借其 C 结构/arena。`pm4_a825_ib_validate_test.cpp` 296 项断言（含直接解析 Mesa 真实 golden 片段 `70b98003 …`（`CP_REG_TEST`）与 `70c70002 …`（`unit_lrz_after_bv`），以及自产 store/load 信封互验）；`tools/mutate_ib_validate.py` **16/16 变异被杀**（过程中发现 `bad_word` 断言过软、补 `late_bad` 用例后杀掉）。同时新增 `tools/crosscheck_a8xx_regs.py`，把本仓 pin 的 Mesa 生成头与 `Snapintosh` 的 `AdrenoA8xxRegs.h`（562 KB / 8,763 行，MIT）逐常量对撞：两边同名的寄存器偏移 **378 一致 / 0 冲突**、字段 MASK/SHIFT/WIDTH **266 一致 / 0 冲突**，本仓发射器引用的 **68 个 A8XX token 全部可解析**；单边存在的 4,876 寄存器 / 2,905 字段一律记为未验证。外部参考首次 vendor 进 `reference/`（两份均 MIT，各附 NOTICE）。`run_cpp_tests.py` 全 PASS（11 个 pm4-a825 测试程序）；证据 `evidence/T2-ib-validate/`、`evidence/T2.8-reg-crosscheck/`，结论见 `docs/T2-ib-validate-20261231.md`、整合台账见 `docs/2026-12-31-integration-log.md`。

- **T2 第九步（`CP_RESOURCE_LIST` BV/BR 资源声明，主机对拍）**：新增 `resource_list_emit_a825.h/.cpp`——`CP_RESOURCE_LIST`（opcode 24）两种形态：1 BV（`bv_count` 裸字面量 + `iova|WRITE|ENCODING` 64 位值 + `br_count=0`）与 0 BV + 1 BR（BR flags 放**计数词**：`OVERFLOW` bit31、`ONCHIP_ADDR` 24..26，值词为裸 VA），各 4 payload、包恒 5 dword；`emit_a825_lrz_cb_begin` 复刻 `tu_lrz_cb_begin` 的三连包（复用态/溢出态/无条件 LRZ 编码，5·10·15 dword）。拒绝矩阵 9 条且**拒绝零写入**（形态不互斥、指针空、BV 奇数 iova、BV iova ≥ 2^62 撞编码位、BR 未对齐、onchip 无 overflow、onchip 超 3 位）。`pm4_a825_resource_list_test.cpp` 132 项断言（5 个 golden 用例逐 dword + 每个包再过 `ib_validate` + 4 个 `BV_RES_*` 编码逐位 + 切段/容量/不可切段 pass），`tools/mutate_resource_list.py` **18/18 变异被杀**；oracle `evidence/T2-resource-list/resource_list_oracle.cpp` 跑 Mesa 真实字段宏与 `pm4_pkt7_hdr`。同时把 `tools/mutate_*.py` 改为**临时目录内改副本**（原实现就地改工作区、靠 finally 还原，本轮真被截断留在变异态一次）。证据 `evidence/T2-resource-list/`，结论见 `docs/T2-resource-list-20261231.md`。

### 未做到 / 还缺
- **S3 编译器（T1 主机已完成，真机未验收）**：`patches/t1/0001` + `0002` 解除 A825 拒绝，主机 `ir3_compiler --chip-id 0x44030000` 可编出 A825 IR3；仍缺 `air_run` 像素回读（iOS DRM 环境）、复杂 AIR 结构支持与真机 `[NM-V2]` 原生编译闭环。
- **S5 PM4 全量**：描述符打包、UBWC5 布局计算（T2 第一步）、GMEM tile / VSC binning 规划（T2 第二步）、binning/bin-size/tile-select 发射（T2 第三步）、tile begin/end / cond load-store / tile_render_end（T2 第四步）、resolve/store blit 载荷 / VSC state 交接（T2 第五步（上））、sysmem 3D 直接渲染框架 / MSAA 状态（T2 第五步（下））、resolve_sysmem CP_BLIT 载荷 / VSC 交接续（T2 第六步）与 store/load `CP_COND_REG_EXEC` 谓词体（T2 第七步）已主机对拍；**仍缺 LRZ 启用路径（非 NULL 图）、并发 binning 握手、blit 2D/3D 慢路径与 `RB_CLEAR_TARGET` 切换 / 3D blit CS、r3d_ops 着色器 unresolve、MRT/描述符→PM4 状态发射、间接绘制、`cffdump` 校验**（见 `docs/T2-resolve-sysmem-20261231.md` §4-5）。
- **S6 传输**：`AnnibaleTransport` 已实现并离线 31/31 测试通过（`integration/annibale_transport.rs`），但尚未接入 `NmV2Device` 并上机验证 21 方法；S7 120 Hz GOP 常量未接 XNU 显示路径；`MACROTILE_MODE` 无真值。
- **S7 验收**：无 onyx 自身 FPS / p99 / GPU ms / 温度 / 长稳 soak；所有 GPU 上机仍是 RAM-only `fastboot boot`。
- **构建可复现**：`tools/build-nativemetal.sh` 依赖的 `build-stage2-ios26-arm64e.sh` 本机不存在，无法一键重建 bundle。

---

## 合规与二进制说明

本仓库**不含** Apple IPSW / DMG、XNU 原厂源码、厂商闭源固件（`gen80000_*`、`wcn7750`、`gfonyx.*`、vendor `.ko`/`.so`）或预编译启动镜像。原厂二进制与大日志（>4 MiB 或厂商 blob，共 408 个）保留在本机 `/Users/ht/Desktop/适配ios26/evidence/`，其完整路径、字节数与 SHA-256 见 [`evidence/binary-manifest.sha256`](evidence/binary-manifest.sha256)；所有取证文本、日志摘录、DT 文本、补丁与源码均已上传。
