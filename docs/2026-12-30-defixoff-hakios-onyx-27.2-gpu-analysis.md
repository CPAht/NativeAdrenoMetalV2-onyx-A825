# `defixoff/hakios-onyx-27.2` GPU 驱动深度分析与 NativeAdrenoMetalV2 落地路线（2026-12-30）

> 一手来源：`https://github.com/defixoff/hakios-onyx-27.2` HEAD `90766d16d6`（2026-12-28 20:18 UTC，6★ / 28 MB / 1602 文件），README、源码、补丁与构建脚本全文已抓在本仓 `reference/hakios-onyx-27.2/`。
> 与本机 `/Users/ht/WorkBuddy/hakios-onyx-27.2-build/`、`ios-onyx-build/ext/turnip/mesa`、`refs/k90-userland-src/tools/mesa` 交叉核对。
> 所有数值均注明出处；未上机验证的一律标为「待验」，不写成已通过。

---

## 0. 结论先行（三条，不混淆）

1. **这个仓库的 onyx GPU 确实跑通了，但走的是 `metal2vulkan v2 + Turnip`，不是零 Vulkan 的 NativeAdrenoMetalV2。** README 一手实证：Adreno 825（`gen8_6_0`, `0x44030000`）1150 MHz、UBWC 5.0、~73% on-chip GMEM、GPU governor `264–1150 MHz`、GIC SPI 332、**100.3 FPS 平均 / 120–122 FPS 峰值**、0 panic / 0 `SIGBUS` / 0 `AegirPoster` crash，且 Wi‑Fi 7、BT、蜂窝、相机 30 FPS、AW86927 触感等整机外设均已真机验证（Darwin 27.2 / iOS 27.2 `24B119`）。
2. **同一仓库还带有一条真正的原生 Metal 栈 `HakiosMetal`（AIR→NIR→IR3→PM4→IOKit），但真机验证机型是 redwood / Adreno 642 (`0x06030500`)，不是 onyx A825。** `Documentation/metal-plugin.md` 与 `metal-glass.md` 给出 redwood iOS 27.2 实证：Liquid Glass 锁屏/主屏/控制中心 GPU 绘制，66–82 FPS，87–97% 帧 <18 ms，GPU 9.7–10.6 ms/帧，QuartzCore `default.metallib` 249 函数中 Vertex 39/39、Fragment 154/156 编译通过；`components/metal/plugin/src/compiler.cpp` 内置芯片 ID 为 `a6xx::kChipId`（`0x06030500`），PM4 常量来自 `a6xx.hpp`。**因此它不能直接套到 A825，但它是目前公开可拿到的、最接近「原生 Metal V2 成功态」的完整工程蓝本。**
3. **对本项目最大的增量不是「再抄一份 Turnip」，而是把四个核心差距中的三个从「从零写」变成「已有可复用资产 + 明确移植边界」**：AIR 前端与 IR3 集成、完整原生 Metal 驱动架构、A825 已验证 KMD 与 msm UAPI、可复现构建链。今天已据此落地 `AnnibaleTransport` 代码（§4），`cargo test -p backend-xnu-adreno --offline` **31/31 通过**。

---

## 1. 仓库 GPU 资产解剖（逐文件、可复核）

| 路径 | 体积 | 内容与可复用点 |
|---|---:|---|
| `README.md` | 12.5 KB | onyx 27.2 整机与 GPU 实证（100.3 FPS / UBWC5 / ~73% GMEM / 0 panic），U‑Boot `1c65228`、XNU `12377.121.6`、固件清单 |
| `drivers/board/adreno_a8xx.c` | 126 KB | **A825 专属 KMD 上电与运行**：21 步上电、GMU/HFI、SMMU 双上下文、PAS 13 zap、动态 governor、IRQ SPI 332、自检提交与恢复 |
| `drivers/board/adreno.c`, `adreno_a8xx.h`, `adreno_profile.h` | 213 KB | 通用 GPU 服务调度与板级 profile |
| `drivers/iokit/BoardGPU.cpp` | 92 KB | **`HakiosGPU` IOKit 用户态服务**：msm DRM UAPI `0x40–0x4c` + `0x7b` userptr / `0x7d` worked / `0x7e` IOSurface / `0x7f` show / `0xffffffff` describe |
| `external/osmesa/mesa/air/` | 约 0.8 MB | **AIR bitcode (`.metallib`) → NIR 前端**（`air_to_nir.c` 87 KB、`air_module.c` 61 KB、`air_intrinsics.c` 43 KB、`air_run.c` 55 KB），可编成 `libair.a` |
| `external/osmesa/mesa/air-frontend.patch`, `air-ir3.patch` | 9.4 KB | 把 `air` 编入 `src/compiler/meson.build`，把 `load_air` 接到 `ir3_cmdline.c`，**新增 `--chip-id` 参数**并修掉 `ir3_nir_lower_variant` 二次调用断言 |
| `components/metal/plugin/src/compiler.cpp` | 127 KB | **原生 Metal 编译器集成**：`air_to_nir` → 3 个 lowering → `ir3_finalize_nir` → `ir3_nir_post_finalize` → `ir3_compile_shader_nir` → `ir3_shader_assemble`，含 function constant、known-buffer folding、stage cache |
| `components/metal/plugin/include/hakios-metal/` | 约 0.8 MB | `a6xx.hpp` 368 KB（PM4/寄存器/descriptor）、`compiler.hpp`、`render.hpp` 55 KB、`command.hpp` 45 KB、`texture.hpp` 30 KB 等完整 Metal 对象模型 |
| `components/metal/plugin/tools/compiler.mk`, `Makefile` | 14 KB | `libair.a` + Mesa ir3/nir/util 静态库链接清单与 `make test MESA=1` / `make sweep MESA=1` 验证方法 |
| `external/turnip/mesa-85fda3b-popsicle.patch` | 218 KB | A825 真值与 Gen8 Vulkan 修正：GPUId `0x44030000`、2-slice A825 VPC cache、LRZ 陈旧标志、TU_A825 shader feature、degenerate indexed draw、per-wave private memory |
| `external/metal2vulkan/build.sh` + 两个 patch | 937 KB | `UniXNU/AdrenoMetal bfb49d4` + `steelbrain/metal2vulkan 13d88d6e` + 本机修补（on 27.2 跑通的实际生产栈） |
| `external/osmesa/build.sh`, `external/turnip/build.sh` | 12 KB | Mesa 25.0.7 OSMesa 与 Mesa `85fda3b` Turnip 的 `meson` 交叉编译、确定性 build id、去 flat-namespace 导入、`ldid` 签名完整流程 |
| `Documentation/metal-plugin.md`, `metal-glass.md` | 58 KB | 原生 Metal 栈设计、逐项性能 A/B、iOS 27 适配坑（`-targetDeviceArchitecture`、`setResponsibleTaskIDs:`、texture usage `0x10005`、`air.get_read_sampler()`、48 B constant 边界） |

**本地同构资产（此前盘点遗漏，今日核对确认）**：

- `/Users/ht/WorkBuddy/hakios-onyx-27.2-build/xnu-12377-hakios-deps/build/mesa/mesa-25.0.7/src/compiler/air/`：完整 AIR 前端源码；`build-arm64/src/compiler/air/libair.a` 与 `build-arm64/src/freedreno/ir3/libfreedreno_ir3.a` **已交叉编译存在**。但该 Mesa 25.0.7 的 `freedreno_devices.py` **无 Gen8 / FD825 条目**。
- `/Users/ht/WorkBuddy/ios-onyx-build/ext/turnip/mesa`：Mesa `26.2.0-devel @ 85fda3b`，`freedreno_devices.py` **已有 FD825**（`0x44030000` / `0x44030020` / `0xffff44030000`，4 CCU、2 slice、tile 64×32、`has_early_preamble=False`、`has_fs_tex_prefetch=False`、`sysmem_vpc_attr_buf_size=128 KiB`），但没有 `src/compiler/air`。
- `/Users/ht/WorkBuddy/refs/k90-userland-src/tools/mesa/rebase-25/air-ir3.patch` 与 `rebase-26/0001..0030-*.patch`：K90 侧 AIR→IR3 补丁和 30+ 个 Gen8/A830 驱动补丁。
- `/Users/ht/WorkBuddy/refs/k90-userland-src/firmware-gen8/`：Gen8 固件素材。

**因此编译器后端的真实工作量 = 把 `src/compiler/air` + `air-ir3.patch` 移植到带 FD825 的 Mesa `85fda3b` 并编译出 A825 IR3 静态库，而非从零实现 AIR 前端。**

---

## 2. A825 硬件/内核真值对照（新仓库 vs 本地 `adreno8`）

| 项目 | `defixoff/hakios-onyx-27.2` | 本地 `hackios-xnu-kernel` `bsd/dev/adreno8` | 判定 |
|---|---|---|---|
| CHIP_ID / GMEM | `0x44030000` / `2432 KiB (0x260000)` | 同 | 一致 |
| 11 档 OPP | 264/362/510/644/688/763/873/937/1050/1100/1150 MHz，level 56..432 | `adreno8_cx.c` 同表 | 一致 |
| GMU 固件 chipid | `GMU_GENERAL_10 = 0x08060000` | `0x08060000`（gen80600 时） | 一致 |
| GPU 中断 | `32 + 0x12c = SPI 332` level-high | 332 | 一致 |
| SMMU MAIR0 / TCR2 | `0xf404ff44` / `1 \| 1<<4 \| 7<<15` | `MAIR0_NORMAL 0xf404ff44` / `TCR2_39_BITS` | 一致 |
| SMMU CB ACTLR | `SMMU_ACTLR_ONYX = 0x32b` | `SMMU_GPU_ACTLR = 0x303` | **差异待 A/B 实证**，不得盲改 |
| GPU 基址块 | `0x3d00000` GPU / `0x3d37000` GMU / `0x3da0000` SMMU / `0x3d90000` GPUCC / `0x221c8138` speed-bin fuse / `0x81c60000` cmd_db | 同 | 一致 |
| GPU VA | `0x20000000` 起，大小 `0xe0000000` | `ADRENO8_GPU_BO_START..END` 12 GiB | 同量级 |
| LLCC / HFI | SCID 9 (GPU) / 11 (GPUHTW)；`HFI_CORE_FW_START = 14` | HFI 14 已在 diag45b 链中出现 | 一致 |
| 用户态 ABI | `HakiosGPU`：`0x40 GET_PARAM`…`0x46 SUBMIT` / `0x47 WAIT_FENCE` / `0x7b` userptr / `0x7d` worked / `0x7e` surface / `0xffffffff` describe | `AnnibaleGPU` 同号 + `0x4147` `NTNL` 隧道 21 方法 | **本地更进一层**：已具备 NativeAdrenoABI v2 隧道 |
| 固件 | `fw/gen80600_gmu.bin`、`gen80000_{sqe,aqe}.fw`、`gen80000_zap.mbn` | 同名（已从手机/固件取） | 一致 |

**重要判断**：两份 A825 内核驱动同源（`announce` 日志措辞逐字相同），本地 `adreno8` 已 `diag35/36g/45a/50/56` 真机多轮 PASS 且多了 `NativeAdrenoABI v2` 隧道；不要整仓替换内核驱动，只对 `ACTLR 0x303 vs 0x32b`、PM4/GMEM 初始化细节做单变量交叉验证。

---

## 3. 与最成功原生项目的差距：更新后的真实位置

`docs/GAP-ANALYSIS.md` 以 `breezeczz/UniXNU-caihong`（A750, 9/9 真机验收、CP2077 44.57 FPS）为总体标杆、`chashaochang/NativeMetal-Adreno830`（Gen8 + iOS 26.6.2、Stage-3 `FAULTS_AFTER=0`）为最可比标杆。加入本次分析后差距重估：

| 差距项 | 更新判定 |
|---|---|
| 编译器后端（Mesa gen8 IR3 + AIR 前端） | 🔴→🟠 **不再缺前端**：`libair.a` 已在本地交叉编出；`air-ir3.patch` 与 FD825 Mesa 两棵本地树齐备。剩余工作为两树合一 + `ir3_compiler -c 0x44030000` / `air_run` 主机验收 |
| PM4 全量发射 | 🔴 仍为最大硬块：`a6xx.hpp` 是 A6xx；`cpp/pm4-a825` 仅真值壳 + 39 dword A2D clear。需按 A8xx 描述符与 Turnip A825 真值补齐并做逐比特主机测试 |
| 内核 ABI 桥 | 🟠→🟡 **今日已补关键一环**：`AnnibaleTransport` 落地并通过 31/31 离线测试；还需在 `NmV2Device` 中按 `ADRENO825_LIVE_PARAMS` 实例化并上机验证 `napQuery`/`napSubmit`/`napWaitFence` |
| 构建可复现 | 🟠→🟡 `defixoff` 提供 `build.sh` + 明确 SHA + `ldid` 签名模板；A825 侧仍需补齐 `build-stage2-ios26-arm64e.sh` 或等价 Linux `arm64e` 交叉入口 |
| 性能/稳定性验收 | 🟠 未变：尚无 onyx 1280×2772@120 Hz 自身 FPS/p99/GPU ms/温度/长稳 soak 基线 |

---

## 4. 今日已落地代码：`AnnibaleTransport`

新增 `/Users/ht/WorkBuddy/nativemetal-825/rust/backend-xnu-adreno/src/annibale_transport.rs`（同步副本在本仓 `integration/annibale_transport.rs`），`lib.rs` 增加 `pub mod annibale_transport;`。

设计依据全部来自本机内核源码，无猜测：
- `AnnibaleGPU.cpp:964/1128`：`fClientType == 0x4147u` 时 `externalMethod()` 直接转 `nativeAdrenoMethod(args)`，selector 被忽略；
- `AnnibaleGPUNative.inc:12,196-205`：`structureInput` 前 8 字节为 `NATIVE_ADRENO_TUNNEL_MAGIC (0x4e544e4c, LE)` + `abi_method`，`0xffffffff` 为探针；
- `AnnibaleGPUNative.inc:456-472`：`napBoCpuMap` 返回 `token = (uint32_t)handle`，直接用于 `IOConnectMapMemory64`。

实现 `XnuAdrenoTransport` 的 `call_tunnel` / `map_cpu_view` / `unmap_cpu_view`，含 `open(io_service_t)` 探针、Drop 时自动反映射与关闭；附 2 个线格式单元测试。验证：`cargo test -p backend-xnu-adreno --offline` → **31 passed; 0 failed**。

---

## 5. 分阶段落地路线（目标：达到/超过 `NativeMetal-Adreno830` 与 `caihong` 的原生栈）

| 阶段 | 动作（文件级） | 门禁（不可回退） |
|---|---|---|
| **T0 恢复可观测** | 手机重新枚举后，按 §6 只读补采；若-on 正在运行 defixoff 栈，先录 30 s `[NM-V2]`/`FENCE-DONE` 与 GPU governor 基线 | `diag35` 判据不回退（`BO_FAIL=0`, `wrc=0`, `didFinishFirstBoot=1`） |
| **T1 编译器合一** | 把 `external/osmesa/mesa/air/` + `air-frontend.patch` + `air-ir3.patch` 应用到 `/Users/ht/WorkBuddy/ios-onyx-build/ext/turnip/mesa`（Mesa 85fda3b, FD825），编译 `libair.a` + `libfreedreno_ir3.a`；必要时并入 `rebase-26/0001..0018` Gen8 补丁 | `ir3_compiler --chip-id 0x44030000` 编译 `fill_id.ll` 与 QuartzCore `default.metallib` sweep 通过；`air_run` 像素回读一致 |
| **T2 PM4 A825 全量发射** | 以 `compiler.cpp` 调用链为骨架，将 `a6xx.hpp` 的 A6xx 寄存器/描述符替换为 A8xx（参考 `evidence/W03/GPU/S5-pm4-a825-emitter.md`、本仓 `TRUTH.md` 与 `mesa-85fda3b-popsicle.patch`）；补 gmem/UBWC5/descriptor/sysmem_3d/MSAA/MRT | `run_cpp_tests.py` + 2000+ 组逐比特主机校验 + `cargo test --workspace` 全通 |
| **T3 后端与上机闭环** | 在 `NmV2Device` 中接入 `AnnibaleTransport`；把 `transport.rs` 里的 A740 常量换为 `ADRENO825_LIVE_PARAMS` 与实测 `VA_START/VA_SIZE/UBWC_SWIZZLE/MACROTILE_MODE`；接 120 Hz GOP/UBWC5 扫描输出（`S7-panel-gop-truth.md`：`htotal 1370/vtotal 2848/pclk 468.2112 MHz/stride 5120`） | 真机 `[NM-V2]` 提交无 `context_fail`/`GPU_REPORT`；`FENCE-DONE` 持续；Liquid Glass/控制中心完整 |
| **T4 性能与稳定性对标** | 建立 onyx 1280×2772@120 Hz 自身帧时间线（不照搬 sheng/caihong 数字）；A/B `SMMU ACTLR 0x303 vs 0x32b`；长稳 soak + 持久化 UFS 验收 | A 档 avg ≥118 FPS / p99 ≤12.5 ms 或明确 onyx 基线；零 `gpu_fault_reset` / `UBWC data_errors` |

**明确不追**：不把 defixoff 的 m2v+Turnip 当「原生 V2 已成功」，不用 A750/A830 的 PM4 常量，不改无真值来源的 `MACROTILE_MODE` 或 PMIC/GPIO。

---

## 6. 需要从手机读取的信息（以及当前状态）

**T0 已完成（2026-12-30 21:36–21:41，手机经 adb 上线 `8b882c23` / `onyx` / `25053RT47C`，全程只读）**：35 份原始输出落盘于 `evidence/T0-live-20261230/`，逐项结论见 [`docs/T0-live-capture-20261230.md`](T0-live-capture-20261230.md)。四项关键裁决：
1. **SMMU CB `ACTLR` 现场原厂 DTB = `0x32b`**（`qcom,actlr = 0x3ff / 0x32b`），与 `defixoff` 一致，本地 `adreno8_smmu_private.h:19` 的 `0x303` 是唯一实质偏差，待单变量上机 A/B；
2. **speed-bin fuse `0x00f2` → `bin 2`**，11 档 264–1150 MHz 与 sysfs `freq_table_mhz` 逐档闭合；
3. **四固件名全一致**：`gen80600_gmu.bin` / `gen80000_sqe.fw` / `gen80000_aqe.fw` / `gen80000_zap.mbn`（后者在 `/odm/firmware`）；
4. **GMU 频率 `{0, 500, 650} MHz`、chipid `0x44030000`、UBWC 5、gen8-6-0** 与本地/上游全一致；30 s 空闲 KGSL 基线恒定 264 MHz、零 fault。

**仍未取得**：iOS/RAM-only 侧 ACTLR 寄存器 readback（待下次上机）；120 Hz 主动渲染负载帧率/p99（为守只读约束未改显示模式或启动基准 App，于 T4 在 iOS 侧建立 onyx 自身基线）。

以下为当时（21:11–21:30 手机未枚举）拟定的只读采集命令清单，现已执行完毕、保留作复采脚本：

```sh
A=/Users/ht/android-tools/platform-tools/adb
# 1. Android 侧只读真值（若手机在 Android）
$A shell 'getprop | grep -E "ro.product|ro.board|ro.hardware|ro.build.version|vendor|gpu"'
$A shell 'cat /proc/device-tree/soc/gpu@3d00000/compatible; cat /proc/device-tree/soc/gpu@3d00000/chip-id' 2>/dev/null
$A shell 'ls -l /vendor/firmware | grep -E "gen80600|gen80000|zap|sqe|aqe|gmu"'
$A shell 'dumpsys SurfaceFlinger --display-id | head -40'
$A shell 'cat /sys/class/kgsl/kgsl-3d0/devfreq/available_frequencies; cat /sys/class/kgsl/kgsl-3d0/gmem_size' 2>/dev/null

# 2. iOS/RAM-only 侧（若手机跑在 defixoff 或我们的 fastboot boot 镜像）
python3 /Users/ht/WorkBuddy/onyx-ios26/tools/capture_boot.py --out /Users/ht/Desktop/适配ios26/evidence/W03/GPU/live-20261230.log
python3 /Users/ht/WorkBuddy/onyx-ios26/tools/check_capture.py /Users/ht/Desktop/适配ios26/evidence/W03/GPU/live-20261230.log
```

采集目标：确认当前引导栈与 GPU 实际运行频率/GMEM/UBWC、补齐 `ACTLR 0x303 vs 0x32b` 的现场读回、核对固件名与 speed-bin fuse，并录 30 s 稳定帧率基线。

---

## 7. 引用与合规

- 上游：`defixoff/hakios-onyx-27.2 @ 90766d16d6`，`reference/hakios-onyx-27.2/NOTICE.md` 写明各文件来源与许可（hakios-metal MIT、Mesa MIT、metal2vulkan GPL-2.0-or-later/LGPL-3.0-or-later、`device-tree.dtb` 为厂商二进制故未收录）。
- 本仓既有的 `docs/GAP-ANALYSIS.md`、`docs/BENCHMARKS.md`、`docs/TRUTH.md`、`docs/STATUS.md`、`evidence/W03/GPU/S5-pm4-a825-emitter.md`、`S7-panel-gop-truth.md` 与 `docs/plan/2026-12-29-unixnu-native-metal-adaptation-plan.md` 仍为有效基线，本文在其上更新。
