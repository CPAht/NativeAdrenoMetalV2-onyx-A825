# GitHub 最成功 `NativeAdrenoMetalV2` 项目对标与差距清单（2026-12-30）

> 数据来源：[`BENCHMARKS.md`](BENCHMARKS.md)（GitHub API + 一手 README/patch 快照）。
> 本文件只写**可复核事实**与**由事实推出的差距**；不把别人的 GPU 常量或性能数字当成 onyx 的目标值。

---

## 0. 先给结论：谁最成功，跟谁比

| 维度 | 最成功 / 最值得对标的仓库 | 为什么是它 |
|---|---|---|
| **总体最成功（原生 NativeAdrenoMetalV2 全栈）** | **`breezeczz/UniXNU-caihong`**（77 stars，7 forks） | 唯一同时具备 **NativeMetal Route 3（零 Vulkan / Cross-Language LLVM LTO / PAC 审计）+ 9/9 项真机硬件验收 + 第三方大型游戏/基准实测 + 持久化 UFS 双系统 + 整机外设全通** 的项目。CP2077 `44.57 FPS`、Geekbench Metal 8/8、144 Hz 桌面 `144.8 fps`、`239,286` GPU jobs 零 fault |
| **工程体系与上游闭环最规范** | `zus12873/unixnu-huanmeng`（71 stars，25 forks） | 22 个 fork 统一钉住 `cd88dp6-16k`；硬件验证与 Host-only 严格分离；8 Ready + 5 Draft PR 回灌上游（含 `NativeMetal#81` / `Adreno740#34`） |
| **构建/CI 工程化最先进** | `TongHuaQWQ/UniXNU-uke-macOS`（27 stars，42 forks） | 独立 `NativeAdrenoMetalV2.bundle` workflow，与内核解耦；8 分钟零队列 Linux CI + OTA；Metal `10,561` |
| **与本机最可比的 Gen8 + iOS 26 方案** | **`chashaochang/NativeMetal-Adreno830`** | 同为 **iOS 26.6.2 + Gen8 (A830 `0x44050001`)**；93 提交 / `NativeMetal.patch` 49 文件 / `Mesa.patch` 22 文件；真机 120 帧游戏、Stage-3 Test1..Test6 `FAULTS_AFTER=0`；直接给出 A8xx 原生化所需补丁边界 |
| **同 GPU（A825）但不同路线** | `insen01/yupei-adreno825-metal-build` | 同样 SM8735 / A825 / iPadOS 27，但走 `metal2vulkan` + Turnip（上游弃用路径），**不是**零 Vulkan 原生栈；仅作板级/固件交叉参照 |

**一句话定位本机**：在「A825 原生零 Vulkan Metal」这条具体分支上，本机（本仓库）**目前是最靠前的公开尝试之一**，但相对于 `caihong`（A750 成熟态）和 `NativeMetal-Adreno830`（Gen8 iOS 26 成熟态），差距集中在 **编译器后端、PM4 全量发射、内核 ABI 与工程验收闭环** 四处，而不是硬件真值采集。

---

## 1. 分维度差距总表（本机 vs 最成功项目）

| 维度 | `breezeczz/UniXNU-caihong`（最成功） | `chashaochang/NativeMetal-Adreno830`（最可比 Gen8） | **本机 onyx A825** | 差距判定 |
|---|---|---|---|---|
| **GPU 代际 / chip_id** | A750v2 `0x43051401`（与上游主线同代） | A830 `0x44050001`（Gen8） | A825 `0x44030000`（Gen8.6.0） | 与 caihong 差 **一整代架构**；与 A830 同 Gen8 但 GMEM/CCU/UBWC 不同，需独立真值 |
| **原生编译链 AIR→NIR→IR3** | 上游 pin Mesa `85fda3b3` 直接用 + Cross-Language LTO（60+ 跨语言 FFI 内联，零 `blr`/`xpaci`） | `Mesa.patch` 22 文件改 gen8 IR3（`ir3_a6xx/ir3_nir/ir3_ra/ir3_sched/ir3_preamble/ir3_merge_regs` + `freedreno_devices.py`）+ 49 文件 NativeMetal 补丁 | **T1 后已更新**：AIR 前端 + `--chip-id` 合入 Mesa `85fda3b`（FD825），主机 `ir3_compiler --chip-id 0x44030000` 可编出 A825 IR3（117/516 指令）；真机像素回读与复杂 AIR 结构未闭环 | 🟡 **主机可用、真机未验收**（详见 §6） |
| **PM4 发射器** | `cpp/pm4-a740` 全功能 + HW-VSC tile binning / 并发 binning | `cpp/pm4-a740` 改 Gen8 A8XX 描述符 + `VPC_ATTR_BUF` 状态缓存 + 4 项 A830 A/B 开关 | `cpp/pm4-a825` **真值壳 + IBWriter + 39 dword sysmem A2D clear**；**T2 第一步** 补齐 `descriptors_a825`（26 tex + 5 buf + 8 sampler 逐比特对拍）与 `ubwc_a825`（58 用例 2461 检查 + 120 项格式表）；gmem/sysmem_3d/MSAA/MRT 仍未发射 | 🔴 gmem/sysmem_3d/MSAA/MRT 未做；描述符/UBWC5 布局已对拍（限主机） |
| **内核后端 / ABI** | 自维护 `PadA750*` KMD/DCVS/Coherence/SlabPool + `AGXAccelerator` 对接 | `GIT-LINCC/nx789j-hakios-ios26` 内核态 `RedwoodGPU` UAPI + `MiniIOSurface` | K90 `adreno8` + `AnnibaleGPU`（真机已验证）；`rust/backend-xnu-adreno` 只有 `annibale.rs` 157 行映射，**`AnnibaleTransport` 未实现** | 🟠 内核能力已有，但原生 Metal V2 的 ABI 桥未闭合 |
| **扫描输出 / 显示** | DPU 10.0 全特性、144 Hz DFPS、Display P3/XR10、UBWC4 companion publisher 保护、外接 DP | 横竖屏控制中心、120 帧游戏实机渲染 | 面板/GOP/DSC 真值已取（`htotal 1370/vtotal 2848/pclk 468.2112 MHz/stride 5120/UBWC swizzle 6`），**未接 XNU 显示路径** | 🟠 真值到位、对接未做；UBWC5 伴随面生命周期未验证 |
| **缓存与性能叠层** | `air-v3` + `pso-v1` 持久缓存、Metal HUD（`FrameInfo`/`RelbufInfo` 1:1）、DCVS 903 MHz + IFPC | 统一 `air-v3` / `pso-v1` 缓存、`BB_ASYNC_POLICY`、P0-3 `newTexIOS 1087.6→97.1 us/f` | 上游缓存组件随源码保留，但 A825 侧无实测性能数据，无 Metal HUD / DCVS 验收 | 🟠 差距在实测与调优，非代码缺失 |
| **真机验收** | **9/9 项**，CP2077 44.57 FPS、3DMark SNL 12.47/WLE 26.63、GB6 Metal 8/8、llama.cpp 15.00/9.00 t/s、144 Hz `144.8 fps`、`UBWC data_errors=0`、`gpu_fault_reset=0` | Stage-3 `Test1..Test6` 真机通过、`FAULTS_AFTER=0`、0 崩溃、120 FPS 游戏截图 | `diag35`/`diag36g`/`diag45a`/`diag50`/`diag56` 内核与部分 App 提交 PASS；`[NM-V2]` 1039 条 + `FENCE-DONE` 78 条；**无 FPS/p99/GPU ms/温度/长时间 soak** | 🟠 有功能实证，缺系统性能与稳定性验收 |
| **持久化 / 双系统** | 直连 UFS 4.0 MCQ + ICE 零拷贝，持久化 APFS + 双系统在线共存已验证 | 持久化系统（Y700 A840 方案亦有 UFS 4.1 持久化 + 锁 BL 回退） | 所有 GPU 真机验证仍是 **RAM-only `fastboot boot`**（另有 v7 双系统记录，但不含原生栈验收） | 🟠 持久化验收缺口 |
| **工程化 / 构建可复现** | 完整 `scripts/build_pad_native_metal_r3.py` + Cross-LTO + 明确 SHA/CDHash | `tools/build_gpu_clean.sh` + 清晰上游基线 `9ab2d5a` / Mesa `85fda3b` + `SOURCES.json` + `inventory.json` | `tools/build-nativemetal.sh` 依赖的 `build-stage2-ios26-arm64e.sh` **本机不存在**；无独立 bundle 构建产物/CI | 🔴 不可一键重建，影响协作与回归 |
| **上游 PR 回灌 / 合规** | 多项特性回灌上游 `NativeMetal` PR #145 等 | 53 个 A830 提交 + 22 文件 Mesa 补丁、完整许可与来源清单 | 无上游 PR；本仓刚完成首次归档；已剔除 408 个厂商二进制并留 SHA-256 索引 | 🟡 起步阶段 |

---

## 2. 与 `NativeMetal-Adreno830` 的逐层技术差距（最可操作对照）

1. **编译器层（差距最大）**
   - A830 方案：基于 `NativeMetal@9ab2d5a` + Mesa `85fda3b`，对 22 个 Mesa 文件打补丁，覆盖 A830 设备参数与 IR3 `preamble`/`waves32`/`ldga`/调度/寄存器分配/合并寄存器，从而让 `air-to-nir` 真正产出 Gen8 IR3。
   - 本机：`air_to_nir_cabi.cpp` 只识别不编译。缺的是**同一层 Mesa gen8 IR3 构建与 patch 集**，需要按 A825（`freedreno_devices.py` 已有 `FD825` 参数：gmem 2432 KiB / 4 CCU / 2 slice / tile 64×32 / 32 VSC pipes / CS shared mem 32 KiB）生成，而不是套 A830 参数。
2. **PM4 / 描述符层**
   - A830 方案：在 `descriptors_a740.cpp` 编译期直出 Gen8 A8XX 描述符，`ib_writer.cpp` 补 `VPC_ATTR_BUF` 状态缓存；主机测试 `test_a830_wave6_opt_host.cpp` 做 2,149 组逐比特一致。
   - 本机：`evidence/W03/GPU/S5-pm4-a825-emitter.md` 已证明可用 Mesa 85fda3b3 生成头里的 `A8XX_*` VARIANT 模板产出正确 A825 A2D clear（39 dword、`0x85xx` bank、拒 `0x8400`），但只覆盖单一 clear pass；需要按同样方法补齐 gmem/UBWC5/descriptor/sysmem_3d 与 2,000+ 组逐比特主机测试。
3. **内核传输层**
   - A830 方案：`RedwoodGPU` kernel UAPI + `MiniIOSurface` 已由伴生仓提供。
   - 本机：K90 `adreno8` + `AnnibaleGPU` 已在真机证明可用，甚至 `NativeAdrenoMetalV2` 已通过既有用户态链路发出 `[NM-V2]` 提交；缺 `AnnibaleTransport` 21 方法把 `NativeAdrenoABI v2` / `Method 21` 接到 AnnibaleGPU。
4. **验证回路与性能**
   - A830 方案：`tests/check_gpu.py` + Stage-3 Test1..Test6 + 实机截图；有明确 `newTexIOS`/FPS/Watt/温度 A/B 数据。
   - 本机：`check_capture.py` 针对内核日志判据，diag50/56 证明故障链修复；缺统一帧时间线与 A825 自身 FPS/p99 基线。
5. **构建可复现**
   - A830 方案：`tools/build_gpu_clean.sh` + Linux `arm64e` 交叉模板，干净构建二进制尺寸/符号与真机在用版一致。
   - 本机：构建入口脚本缺失（见 `STATUS.md` §4）。

---

## 3. 差距的结构性根因（不是「少写几行代码」）

1. **上游主线只服务 A740/A750**：`UniXNU/NativeMetal` HEAD `2ff51c48d9`（2026-12-29）仍在修 A740 barrier 与 serial-order，Mesa pin 只有 A740 IR3。所有 Gen8（A830/A840）成功方案都是**下游自维护 Mesa patch + NativeMetal patch**，不是 `git pull` 上游即得。
2. **A825 比 A830 更「冷门」**：公开仓库中同 GPU 的 `insen01/yupei-adreno825-metal-build` 走弃用 Turnip 路线；A830/A840 反而有 93 提交级原生 Metal 成果。因此本机必须自行承担 A825 gen8 IR3 的最后一公里。
3. **OS / 页表栈不同**：`caihong`/`huanmeng`/`uke` 是 **macOS 27.3 + 原生 16 KiB 页 + UniXNU 完整组件栈**；本机是 **iOS 26.6.2 + K90 Annibale GP 内核栈 + 16 KiB CPU / 4 KiB GPU 混合页表**，外设与引导栈来自不同谱系，不可整仓套用。
4. **工程组织差距**：成功项目均有「上游基线 SHA + patch 清单 + CI 构建 + 硬件验收矩阵 + 回灌 PR」五件套；本机此前以多会话取证和 RAM-only 单变量上机为主，补丁尚未提交内核 git，构建入口也缺。

---

## 4. 追赶路线与门禁（分层，不切栈）

| 优先级 | 动作 | 复用谁 | 门禁（不可回退） |
|---|---|---|---|
| **T0** | 把本仓 `patches/9901` diag46–56 内核修复与 `nativemetal-825` S5 改动正式提交到各自上游分支；补 `build-stage2-ios26-arm64e.sh` 或等价 Linux `arm64e` 交叉构建 | `chashaochang/tools/build_gpu_clean.sh` | `diag35`/`diag50`/`diag56` 判据不回退 |
| **T1** | 建 Mesa gen8（A825 `FD825`）静态构建树 + 22 类 IR3 补丁，参数化 `ir3_pipeline.cpp` 到 `0x44030000` | `chashaochang/patches/Mesa.patch` 清单 + 本机 `evidence/W1/GPU/freedreno_devices.py` | `run_air_tests.py` + `verify_mesa_pin.py` 全 PASS |
| **T2** | `cpp/pm4-a825` 全量补齐（gmem/UBWC5/descriptors/sysmem_3d/MSAA/MRT），做 `cffdump` 等价校验 | 本机 `S5-pm4-a825-emitter.md` 方法 + `docs/analysis/2026-12-28-a8xx-descriptor-layout.md` | `run_cpp_tests.py` + `cargo test --workspace` + `verify_rust_cpp_e2e.py` 全 PASS |
| **T3** | `AnnibaleTransport` 21 方法与 120 Hz GOP/UBWC5 扫描输出对接 | 本机 `annibale.rs` + `S7-panel-gop-truth.md` | 真机 `[NM-V2]` 提交无 `context_fail`/`GPU_REPORT` |
| **T4** | 建立 onyx 1280×2772@120 Hz 自身帧时间线与 A/B/C 档、持久化与 CI | `zus12873` 验收矩阵、`TongHuaQWQ` 独立 bundle workflow、`breezeczz` UBWC/FPS HUD 方法 | 长稳 soak 零 `gpu_fault_reset` / `UBWC data_errors` |

**明确不追的差距**：不把 `caihong` 的 A750 PM4 常量、144 Hz FPS 数字、macOS 27.3 组件栈搬进 onyx；不采用 `insen01` 的 Turnip 路线；不在无真值来源时补 `MACROTILE_MODE` 或写 PMIC/GPIO。

---

完整项目指标与链接见 [`BENCHMARKS.md`](BENCHMARKS.md)，本机逐项状态见 [`STATUS.md`](STATUS.md)。

---

## 5. 2026-12-30 增量修正（`defixoff/hakios-onyx-27.2`）

新增同机型一手对标：[`docs/2026-12-30-defixoff-hakios-onyx-27.2-gpu-analysis.md`](2026-12-30-defixoff-hakios-onyx-27.2-gpu-analysis.md)。据此修正上文两处判断：

- **编译器后端不再是「完全缺失」**：本机已有交叉编译好的 `libair.a` + `libfreedreno_ir3.a`（Mesa 25.0.7，无 Gen8）与带 FD825 的 Mesa `85fda3b`（无 AIR 前端）；剩余工作为两树合一并做 A825 `--chip-id 0x44030000` 主机验收。
- **内核 ABI 桥已落地一环**：`AnnibaleTransport`（`integration/annibale_transport.rs`）实现 `NativeAdrenoABI v2` → `AnnibaleGPU 0x4147` 隧道并通过 31/31 离线测试；尚待接入 `NmV2Device` 与上机验证。

另需注意：`defixoff` 的 onyx GPU 真机 100.3 FPS 是 `metal2vulkan + Turnip` 的成绩，其原生 `HakiosMetal` 栈真机成绩在 redwood/A642，不能合并统计成「A825 原生 Metal V2 已跑通」。

---

## 6. 2026-12-30 T1 增量裁决（编译器合一完成，主机验收）

详见 [`docs/T1-mesa-gen8-a825-ir3-20261230.md`](T1-mesa-gen8-a825-ir3-20261230.md)。对 §1/§2 的「编译器后端」差距作如下修正：

- **主机编译器后端已从 🔴 降为 🟢（限主机）**：18 文件补丁 `patches/t1/0001` 将 AIR 前端 + `ir3_cmdline.c` + `--chip-id` 接入带 FD825 的 Mesa `85fda3b`，并对齐 Mesa 25→26 NIR API；`patches/t1/0002` 解除 `air_to_nir_cabi.cpp` / `compiler_shim.cpp` 对 A825 的硬拒绝，按 `chip_id` 分派 `fd_dev_gen 8 vs 7`。
- **实证**：`libair.a` + `libfreedreno_ir3.a` + `ir3_compiler` 编译产出；`--chip-id 0x44030000` 将 CoreImage/VideoToolbox 真实 Apple AIR 编成 117/516 指令的 A825 IR3；同 CoreImage 函数在 A740 下为 112 指令且 SHA-256 不同；`verify_mesa_pin.py` PASS。
- **仍未追平**：`air_run` 像素回读（需 iOS DRM 环境）、复杂 AIR 结构（SwiftUI/SceneKit/ImageIO 3/5 被前端明确拒绝）、PM4 A825 全量发射（T2）、`NmV2Device` 与 120 Hz GOP（T3）、真机 FPS/p99/长稳（T4）。**不得把主机 IR3 编译成功表述为真机原生 Metal V2 跑通。**

---

## 7. 2026-12-30 T2 第一步增量裁决（描述符 / UBWC5 布局 / 格式表，主机对拍）

详见 [`docs/T2-a8xx-descriptors-20261230.md`](T2-a8xx-descriptors-20261230.md)。对 §1「PM4 描述符层」与 §2-2 作如下修正：

- **描述符与 UBWC5 布局从"空"升为 🟢（限主机对拍）**：`cpp/pm4-a825` 新增 `descriptors_a825.h/.cpp`（64B 纹理/图像/YCbCr/buffer、SSBO、R8_UINT buffer、UBO、safe null、16B sampler）与 `ubwc_a825.h/.cpp`（完整移植 FD825 `fdl6_layout_image`，含 UBWC5 flag 布局、3D min layer size、MSAA blocksize 特例、r8g8、NV12/D32S8 平面模型、linear fallback、`tile_all` 与溢出保护）。
- **实证（对准 Mesa `85fda3b` 同源 oracle，证据 `evidence/T2-a8xx-descriptors/`）**：26 tex + 5 buf + 8 sampler golden 逐比特一致；58 个 `fdl6_layout_image` 用例 2461 项检查一致（变异测试可触发 8+ 项失败）；120 项格式属性表由 `util_format` 实测生成；`verify_mesa_pin.py` 13 头 PASS；`run_cpp_tests.py` 全套 PASS（含 C11 ABI 检查）。
- **发现并记录 GMEM 真值冲突**：FD825 `fd6_calc_gmem_cache_offsets` 给出 `usable_gmem = 0xF0000`（983,040 B），与仓内旧常量 `0x23B000`（`pm4_a825_hw.h` / `rust/metal-plan`）不符；本轮记录裁决依据、未静默改代码，列为 T2 下一步第一项同步。
- **仍未追平**：gmem planner、`sysmem_3d`、MSAA/MRT 与描述符→PM4 状态发射（`pm4-a825` 仍是 S5 的 39 dword clear 发射器）、`cffdump` 交叉校验、`NmV2Device`/120 Hz GOP（T3）、真机 FPS/p99/长稳（T4）。

---

## 8. 2026-12-30 T2 第二步增量裁决（GMEM 常量同步 + FD825 GMEM tile / VSC binning planner，主机对拍）

详见 [`docs/T2-gmem-planner-20261230.md`](T2-gmem-planner-20261230.md)。对 §1「PM4 发射器」、§7「GMEM 真值冲突」作如下修正：

- **GMEM usable 冲突已裁决并同步**：按 Mesa `85fda3b` `freedreno_devices.py` FD825 props 经 `fd6_calc_gmem_cache_offsets`（gen8 分支）复算，`usable_gmem = 0x260000 − 4×(262144 + 16384 + 24576 + 49152 + 24576) = 0xF0000`（983,040 B）；`pm4_a825_hw.h` 的 `NM_A825_GMEM_USABLE_BYTES`、`rust/metal-plan/src/layout.rs` 的 `ADRENO825_GMEM_USABLE_BYTES` 与两侧测试显式断言一致，旧值 `0x23B000` 记为漏算 per-CCU carveout 的历史错误。`gmem_probe` 原始输出（含 gmem 与 sysmem 两套 `depth_ccu/color_ccu/vpc_pos/vpc_attr/vpc_bvpos` 偏移与 per-CCU 大小）入库 `evidence/T2-a8xx-descriptors/`。
- **GMEM tile / VSC binning planner 从"空"升为 🟢（限主机对拍，只规划不发射）**：`cpp/pm4-a825` 新增 `gmem_a825.h/.cpp`（C11/C++20 ABI），逐行转写 Mesa `tu_render_pass_gmem_config` / `tu_gmem_alloc` / `tu_tiling_config_update_tile_layout` / `is_hw_binning_possible` / `divide_tile` / `update_pipe_layout` / `update_pipes` / `update_binning` / `tu_framebuffer_get_tiling_config`，输出两 layout（`FULL` 用 `0xF0000`、`AVOID_CCU` 按 Mesa 原样用 `color_ccu_offset 0x1F0000`）× 6 divisor 的 `tile_w/h`、`tile_count`、`pipe0`、`pipe_count_w/h`、`used_pipes`、`binning_useful/possible`、32 个 `VSC_PIPE_CONFIG` dword 与 32 个 `pipe_sizes` 值。
- **实证（对准 Mesa `85fda3b` 转写 oracle，证据 `evidence/T2-gmem-planner/`）**：33 个 FD825 render pass（单附件、D32F、D32S8 MSAA4、8×MRT RGBA32F MSAA4 不可行、纯 sysmem、128×128 layers6、共享分配、R8 layers2 触发 `tile_align_h` 移位等）31,943 项检查全一致，另有负例/不变量/helper 检查；变异测试（去掉 `tu_gmem_alloc` block 掩码）立即 `FAIL 1280x2772_bgra8_d32s8_msaa4 att1.stoff[layout=0]: got=901120 exp=884736`；`run_cpp_tests.py` 全套 PASS、`cargo test --workspace --offline` 140 ok；`verify_mesa_pin.py` 13 头 PASS。`verify_rust_cpp_e2e.py` 因本机缺 `cffdump` 仍失败（不伪报 PASS）。
- **诚实边界**：`gmem_oracle.cpp` 是 Mesa 算法的同源转写并链接 Mesa 静态库取设备常数（`fd_dev_info_raw(0x44030000)` + `fd6_calc_gmem_cache_offsets`），**不是**链接 Turnip 目标的独立实现；planner 尚未发射任何 PM4（无 `SET_BIN_SIZE` / `VSC_PIPE_CONFIG` / binning pass / tile begin-end / resolve）；FDM 路径未建模；Mesa `fb->initd_divisor` 的跨 layout 懒初始化簿记差异已在文档记录，oracle 与实现均按 layout 独立推进；UBWC5 flag 未进 planner 接口；仍未上机、无 cffdump。
- **仍未追平**：GMEM binning 的 PM4 发射、`sysmem_3d`、MSAA/MRT 状态、描述符→PM4 状态接线、`cffdump` 等价校验、`NmV2Device`/120 Hz GOP（T3）、真机 FPS/p99/长稳（T4）。

---

## 9. 2026-12-30 T2 第三步增量裁决（GMEM binning / bin-size / tile-select PM4 发射，主机对拍）

详见 [`docs/T2-gmem-emit-20261230.md`](T2-gmem-emit-20261230.md)。对 §8「planner 尚未发射任何 PM4」与 §1「PM4 发射器」作如下修正：

- **GMEM binning / bin-size / tile-select 的 A8XX PM4 发射从"空"升为 🟢（限主机对拍，仅结构化寄存器/包序列，不含 draw/clear/resolve 状态）**：`cpp/pm4-a825` 新增 `gmem_emit_a825.hpp/.cpp`（145+497 行），按 Mesa `85fda3b` `tu_cmd_buffer.cc` A8XX 路径逐行转写 `tu_set_render_mode<A8XX>`、`tu6_emit_bin_size<A8XX>` / `tu6_emit_bin_size_gmem<A8XX>`、`tu6_emit_window_scissor<A8XX>`、`tu6_emit_window_offset<A8XX>`、`update_vsc_pipe<A8XX>`、`emit_vsc_overflow_test`、`tu6_emit_binning_pass<A8XX>`（no-FDM）、`tu6_emit_tile_select<A8XX>`（no-FDM）、tile 蛇形遍历与 `tu6_lazy_init_vsc` 流布局。输出：binning pass begin 66 dword（scissor → `CP_SET_MARKER(RM6_BIN_VISIBILITY)` → visibility override/mode → WFI → `VFD_RENDER_MODE(BINNING_PASS)` → `VSC_BIN_SIZE`/`EXPANDED_BIN_CNTL`/32×`VSC_PIPE_CONFIG`/prim+draw stride+length/`VSC_UNKNOWN_0D08` → `VSC_BINNING_START` → RB+TPL1 window offset 0）；binning pass end `15+18×used_pipes` dword（`CP_SET_DRAW_STATE` 禁用 CONST 组、`VSC_BINNING_END`、`CACHE_CLEAN`、WFI、`CP_WAIT_FOR_ME`、每 used pipe 2 条 `CP_COND_WRITE5` overflow test、`CP_WAIT_MEM_WRITES`、visibility/mode 归零）；两种 33-dword bin size（`GRAS_SC_BIN_CNTL`、`RB_CNTL`、CRB 13 项、`RB_RESOLVE_CNTL_3`）；window scissor 6 dword / window offset CRB 5 项；tile select hw 67 / no-hw 62 dword（含 `CP_SET_BIN_DATA5_OFFSET` 5 dword：`pipe_sizes[pipe] | VSC_N(slot) | VSC_MASK(slot_mask>>slot) | ABS_MASK(1)`、`slot_mask`、`pipe×draw_pitch`、`pipe×4`、`pipe×prim_pitch`；no-hw 末尾 `GRAS_BIN_FOVEAT(A8XX,0)`/`RB_BIN_FOVEAT(A8XX,0)`，hw 分支 Mesa 不发）。寄存器值全部由 pin 的 A8XX pack 宏计算，未引用 A740/A750/A830 常量。
- **实证（对准 Mesa `85fda3b` 转写 oracle，证据 `evidence/T2-gmem-emit/`）**：`oracle/gmem_emit_oracle.cpp`（616 行，`fd_dev_info_raw(0x44030000)` 断言 `has_abs_bin_mask=1` / `has_hw_bin_scaling=1`，props 由 `gmem_probe` 补打 `has_lrz_feedback=1 has_early_preamble=0 has_fs_tex_prefetch=0`）生成 `gmem-emit-golden.txt`（1,465 行 / 121,539 B）；`pm4_a825_gmem_emit_test.cpp`（2,096 行）覆盖 7 个 FD825 用例（`rgba8_L0_D1`、`rgba8_L0_D2_scaled` 缩放 pitch 0x2040/0x8040、`rgba8_L1_D2` 32 pipes、`d32s8_msaa4_L0_D1` 200 tile/28 pipes、`d32f_L0_D1` 29 pipes、`sysmem_only_L0_D1` 4 pipes、`r8_layers6_L0_D1_nohw` `binning_useful=0`），**114 份完整 tile-select dump、12,095 项检查逐 dword 一致**，另有负例（7 入口未开段、bin 尺寸/坐标/pitch/VA/tiling/几何越界与拒绝时 IB 不变、VSC 总长溢出、容量不足 `OutOfCapacity`、不可分段 pass `UnsplitPass`、`max_dwords_per_ib=66` 自动切段且尾段等于 golden `binbegin`）、包结构独立解码（`pkt_is_type4/type7` 奇偶校验）与 dword 常量复核；变异测试 7 个定点变异（LRZ feedback 三目反转、overflow 阈值丢 `VSC_PAD`、BIN_DATA5 draw offset 错位、pipe 蛇形去掉、scissor BR 差一、VSC size/state 偏移互换、BIN_DATA5 `pipe×4` 槽写错）**7/7 KILLED**；`run_cpp_tests.py` 全套 PASS。
- **诚实边界**：FDM 未建模（`gmem_extent` 固定 1×1）；`tu6_emit_cond_for_load_stores()` 未实现（hw binning 的 slot_mask load/store 谓词跳过）；binning draw IB 由调用方在 begin/end 之间发射，本层不含 draw、clear（`RB_BUFFER_CNTL`/`RB_CLEAR_TARGET`）、resolve/store（`RB_RESOLVE_OPERATION`/`CCU_RESOLVE*`/`RM6_BIN_RESOLVE`/`RM6_BIN_END`）、`CP_REG_TO_MEM` VSC state 回读；`RB_RESOLVE_CNTL_3` 的 Mesa gen8 TODO（`!cbuf_cpp`/`!zsbuf_cpp` 发 0x0）按 Mesa 原样恒发 `bin_w/bin_h`；oracle 是 `tu_cmd_buffer.cc` 算法转写而非链接 Turnip 目标文件；未上机、无 `cffdump`，`verify_rust_cpp_e2e.py` 本机仍失败（不伪报 PASS）。
- **仍未追平**：tile begin/end 余项与 resolve/store、`sysmem_3d`、MSAA/MRT 状态、描述符→PM4 状态接线、`cffdump` 等价校验、`NmV2Device`/120 Hz GOP（T3）、真机 FPS/p99/长稳（T4）。

---

## 10. 2026-12-31 T2 第四步增量裁决（tile begin/end · cond load/store · tile_render_end PM4 发射，主机对拍）

详见 [`docs/T2-gmem-tile-20261231.md`](T2-gmem-tile-20261231.md)。对 §9「`tu6_emit_cond_for_load_stores()` 未实现」「tile begin/end 余项」作如下修正：

- **tile begin/end 从"空"升为 🟢（限主机对拍，无 resolve/store blit、无 LRZ 启用路径、无 renderpass begin VSC state 交接）**：`gmem_emit_a825.hpp/.cpp` 扩至 224+700 行，按 Mesa `85fda3b` 逐行转写 `tu7_emit_tile_render_begin_regs` / `tu7_emit_sysmem_render_begin_regs`（`RB_BUFFER_CNTL` 0x8812 + `RB_CLEAR_TARGET` 0x88e4，GMEM 0/1 与 sysmem 0x3FF/0）、`tu6_emit_cond_for_load_stores<A8XX>`（`CP_REG_TEST` 2 dword：`SCRATCH_MEM_OFFSET(pipe) | SOURCE(SOURCE_SCRATCH_MEM) | BIT(slot)<<20 | [skip] SKIP_WAIT_FOR_ME`，在 `tile_select_ex` 内以 `skip_wfm=hw_binning` 插在 `CP_SET_BIN_DATA5_OFFSET` 与 `CP_SET_VISIBILITY_OVERRIDE` 之间，在 `tile_draw_end` 内以 `skip_wfm=false` 在 draw IB 后重发）、`tu6_emit_lrz_buffer<A8XX>(NULL)` 与 `tu_lrz_before_tile` 空 LRZ 钩子（CRB 17 dword：8 对 `8104/8105/8108/8106/8107/810F/8101/8110` 全 0，含 `_BUFFER_SLICE_PITCH` 第 6 项）、`tu6_write_lrz_cntl(.enable=false)`（`GRAS_LRZ_CNTL` 0x8212 + `GRAS_LRZ_CNTL2` 0x810B，FD825 `lrz_track_quirk=0` 走 pkt4）、`tu6_render_tile` 尾部（`RM6_BIN_END_OF_DRAWS | USES_GMEM` = 0x85、`RM6_BIN_RESOLVE | USES_GMEM` = 0x86、`CP_WAIT_FOR_IDLE` + `RM6_BIN_RENDER_END` = 0x07）、`tu6_tile_render_end`（LRZ 禁用 + `LRZ_CACHE_FLUSH=0x26` + 4-dword `CP_EVENT_WRITE7`：`WRITE_ENABLED|WRITE_DST(EV_DST_ONCHIP)|CLEAR_RENDER_RESOURCE|INC_BR_COUNT|DUMMY_EVENT` = `0x09060001` hw / `0x09040001` no-hw、onchip `TU_ONCHIP_CB_RESLIST_OVERFLOW=5`、value 0；`CCU_RESOLVE_CLEAN=0x1A`）。`emit_a825_tile_select` 保留为 `_ex` 全 false 包装，T2.3 golden 默认可执行档逐字节未变。全部寄存器由 pin 的 A8XX pack 宏计算。
- **实证（对准 Mesa `85fda3b` 转写 oracle，证据 `evidence/T2-gmem-tile/`）**：`oracle/gmem_emit_oracle.cpp`（832 行）新增 `tileend` 子命令（默认模式输出与 T2.3 golden `diff` 为空），生成 `gmem-tileend-golden.txt`（1,765 行 / 139,918 B）；`pm4_a825_gmem_tile_test.cpp`（2,383 行，内嵌 golden）对同一 7 个 FD825 用例的 16 小节（tirbegin 4、tirbegin_sys 4、lrz_null 17、lrz_dis 4、cond 2、renderend 13、tile_begin_ex hw 73 / no-hw 68、tile_begin_chain hw 90 / no-hw 85、tile_draw_end hw 4 / no-hw 2、tile_store_begin 2、tile_end 3、cond_disabled 0）**3,528 项逐 dword 一致**；另有独立结构不变量（legacy select ≡ `_ex` 全 false、`tile_begin_ex` 由 legacy 去/插块逐 dword 重建、chain ≡ begin_ex‖lrz_null、tirbegin/sys 同址异值、lrz_null 8 对寄存器序列精确匹配、renderend hw/no-hw 恰差 `INC_BR_COUNT`、cond 差分恰为 `SKIP_WAIT_FOR_ME`、draw_end 无 cond 时仅 marker）、负例（10 入口未开段 `NoOpenSegment`；`pipe=32`/`slot=32` `InvalidArgument` 且 IB 不变，边界 31/31 值精确；tiling/几何非法拒绝且 IB 不变；`max_dwords_per_ib=16`/`12` `OutOfCapacity` 且 IB 空；`max=17` 自动切段且段 1 等于独立 `lrz_null`；`begin_pass` 内段满 `UnsplitPass`；`max=13`/`17` 恰好容纳）与 **14 个定点变异（14/14 KILLED）**；`run_cpp_tests.py` 全套 PASS（T2.3 的 12,095 项测试不变）。
- **诚实边界**：仅发 `RM6_BIN_RESOLVE` prologue，不含 resolve/store blit 载荷（`RB_RESOLVE_OPERATION`、`CCU_RESOLVE*`、`RB_CLEAR_TARGET` 切换、`CP_BLIT`/3D blit CS、cond store 的 `CP_COND_REG_EXEC`）；仅无 LRZ 图路径（NULL buffer + 禁用 CNTL/FLUSH），LRZ 实图/cache 清理/谓词未做；renderpass begin 的 VSC state 交接（`CP_REG_TO_MEM` + patchpoint、`CP_THREAD_CONTROL` BV/BR、`CP_BV_BR_COUNT_OPS`、`CP_SET_PSEUDO_REG` + `tu_emit_vsc`、`CP_MEM_TO_SCRATCH_MEM`、`tu_lrz_before_tiles` 谓词、`CP_SKIP_IB2_*`）未做；draw IB 仍由调用方插入；FDM / bin scaling 未建模；oracle 是 `tu_cmd_buffer.cc`/`tu_lrz.cc` 算法转写而非链接 Turnip；未上机、无 `cffdump`，`verify_rust_cpp_e2e.py` 本机仍失败（不伪报 PASS）。
- **仍未追平**：resolve/store blit 载荷、LRZ 启用路径、renderpass begin 的 VSC state 交接、`sysmem_3d`、MSAA/MRT 状态、描述符→PM4 状态接线、`cffdump` 等价校验、`NmV2Device`/120 Hz GOP（T3）、真机 FPS/p99/长稳（T4）。

---

## 11. 2026-12-31 T2 第五步（上）增量裁决（resolve/store blit 载荷 + VSC state 交接 PM4 发射，主机对拍）

详见 [`docs/T2-resolve-vsc-20261231.md`](T2-resolve-vsc-20261231.md)。对 §10「resolve/store blit 载荷未做」「renderpass begin 的 VSC state 交接未做」作如下修正：

- **resolve/store blit 载荷从"空"升为 🟢（限 blit-event fast path，无 2D/3D 慢路径与谓词）**：新增 `blit_emit_a825.h/.cpp`（125+220 行）：`emit_a825_blit_setup`（`event_blit_setup` 6 dword：`RB_RESOLVE_GMEM_BUFFER_INFO(samples=log2)` + `RB_RESOLVE_CNTL_0=0` + `RB_RESOLVE_OPERATION(type/sample_0/depth/clear_mask/buffer_id)`）、`emit_a825_blit_clear_color`（`STORE_AND_CLEAR` 清色块 5 dword）、`emit_a825_blit_scissor`（`tu6_emit_blit_scissor` 3 dword 相邻 pkt4 对，空矩形不发，`ALIGN_POT` 展开，14-bit 边界）、`emit_a825_blit_dst`（`event_blit_run`：彩色/深度 13、单独 stencil 9、无 att 11 dword；D32S8 深度 `FMT6_32_FLOAT`、单独模板 `FMT6_8_UINT` 清 FLAGS + `RB_RESOLVE_SYSTEM_BUFFER_PITCH` 无 flag 包；`source_addr + layer_size*layer` / `ubwc + ubwc_layer_size*layer` 溢出与 48-bit VA 校验）、`emit_a825_resolve_group_end`（`CP_EVENT_WRITE7(CCU_END_RESOLVE_GROUP)` 2 dword）。
- **VSC state 交接从"空"升为 🟢（限 `use_cb=false`、无 LRZ 图）**：新增 `vsc_state_emit_a825.h/.cpp`（130+209 行）：`emit_a825_vsc_mark_all_visible`（非 bin 全可见 pkt4 1+pipe_count）、`emit_a825_vsc_state_save`（`CP_REG_TO_MEM` 4 dword：`VSC_CHANNEL_VISIBILITY(0) | CNT(32)` + qw）、`emit_a825_vsc_sync`（`CP_WAIT_MEM_WRITES` + `CP_WAIT_FOR_ME`）、`emit_a825_thread_control`（BR=1/BV=2/BOTH=3 + `CONCURRENT_BIN_DISABLE` bit27）、`emit_a825_bv_done_event`（`CP_EVENT_WRITE7(DUMMY_EVENT|INC_BV_COUNT)` + `CP_SET_MARKER(RM7_BIN_VISIBILITY_END)`）、`emit_a825_bv_br_count_op`（`PIPE_BR_WAIT_FOR_BV=3` / `PIPE_BV_WAIT_FOR_BR=4`）、`emit_a825_vsc_emit_pseudo`（`CP_SET_PSEUDO_REG` 10 dword：`VSC_PIPE_DATA_DRAW_BASE`/`VSC_SIZE_BASE`/`VSC_PIPE_DATA_PRIM_BASE`）、`emit_a825_vsc_state_restore`（`CP_MEM_TO_SCRATCH_MEM` 5 dword）、`emit_a825_skip_ib2`、`emit_a825_vsc_state_handoff`（hw 31 / no-hw 13 dword）。
- **实证（对准 Mesa 85fda3b 转写 oracle，证据 `evidence/T2-resolve-vsc/`）**：`oracle/resolve_vsc_oracle.cpp`（559 行）生成 `resolve-vsc-golden.txt`（122 行 / 4,546 B）；`pm4_a825_blit_vsc_test.cpp`（947 行，内嵌 golden）对 6 个 blit 用例（`clearcolor`/`blitsetup`/`scissor`/`blitdst`/`group` 五小节）+ 15 单元 + 2 组合共 23 用例 **363 项逐 dword 一致**，另有 169 项负向/不变量/容量/切段检查（15 入口 `NoOpenSegment` 零写入、33+ 负例、13/9/11 与 31/13/33 等精确容量边界、不可切 `UnsplitPass` 与可切 2 段切分），**25 个定点变异 25/25 KILLED**；`run_cpp_tests.py` 全套 PASS。
- **诚实边界**：仅 blit-event fast path，不含 `tu_store_gmem_attachment` 的 `RB_CLEAR_TARGET` 切换 / `CP_BLIT` / 3D blit CS / `tu6_emit_blit_consts_load` / render feedback loop 副本；view dword 由调用方提供；无 FDM、无 `CP_COND_REG_EXEC` 谓词（store fast/no-fast/cond store）；VSC 交接仅 `use_cb=false` 且无 LRZ 图：无并发 binning 握手、无 `tu_lrz_after_bv`（`PRED_TEST CB_ENABLED` 包裹的 `LRZ_CACHE_FLUSH`）、无 `tu_lrz_before_tiles`、无 `CP_RESOURCE_LIST`/`CP_MODIFY_TIMESTAMP`，pseudo reg 的 VSC IOVA 由调用方传入而非 patchpoint；oracle 是转写不是链接；未上机、无 `cffdump`。
- **仍未追平**：`sysmem_3d`、MSAA/MRT 状态接线（本轮后续）、LRZ 启用路径、blit 慢路径与谓词、并发 binning 握手、描述符→PM4 状态接线、`cffdump` 等价校验、`NmV2Device`/120 Hz GOP（T3）、真机 FPS/p99/长稳（T4）。

---

## 12. 2026-12-31 T2 第五步（下）增量裁决（sysmem 3D 直接渲染框架 + MSAA/MRT 状态接线 PM4 发射，主机对拍）

详见 [`docs/T2-sysmem-msaa-20261231.md`](T2-sysmem-msaa-20261231.md)。对 §11「`sysmem_3d`、MSAA/MRT 状态接线（本轮后续）未做」作如下修正：

- **sysmem 3D 直接渲染从"空"升为 🟢（限 no FDM / no LRZ 图 / `use_cb=false` / no autotune，仅前导与收尾）**：新增 `sysmem_emit_a825.h/.cpp`（162+416 行）：`emit_a825_sysmem_bin_size`（`tu6_emit_bin_size<A8XX>` sysmem 调用 33 dword：`GRAS_SC_BIN_CNTL`/`RB_CNTL`=`0x30000000`、CRB 13 全 0、`RB_RESOLVE_CNTL_3`=0）、`emit_a825_sysmem_ccu`（`tu_emit_cache_flush_ccu<A8XX>(TU_CMD_CCU_SYSMEM)`：`RB_CCU_CACHE_CNTL`=`0x00180118`、VPC attr CRB 9 对、`CP_THREAD_CONTROL` BOTH / BR|`CONCURRENT_BIN_DISABLE`、CCU 事件；prev Gmem 29 / Unknown 33 / Sysmem 0 / 无 VPC 6 dword）、`emit_a825_sysmem_render_begin`（`tu6_sysmem_render_begin<A8XX>`：scissor 6 + window offset 11 + bin size 33 + `RB_BUFFER_CNTL` 0x3FF/`RB_CLEAR_TARGET` SYSMEM 4 + `RM6_DIRECT_RENDER` 2 + `CP_SKIP_IB2_ENABLE_GLOBAL 0` 2 + CCU + visibility 1 2 + mode 0 2 + GRAS/RB FOVEAT 4 = 95/99/66/72 dword）、`emit_a825_sysmem_render_end`（13 dword：skip IB2 + LRZ 禁用 CNTL + `LRZ_CACHE_FLUSH` + `CP_EVENT_WRITE7` 4 值 flags `0x09040001` onchip `TU_ONCHIP_CB_RESLIST_OVERFLOW=5`）、`emit_a825_sysmem_resolve_begin`（5/7）、`emit_a825_sysmem_unresolve_begin`（5）、`emit_a825_sysmem_unresolve_end`（5/9）。FD825 sysmem CCU/VPC 配置由 oracle 链接 `fd_dev_info_raw(0x44030000)` + `fd6_calc_gmem_cache_offsets(info, 0x260000, …)` 现算后固化进 C++ 常量（`color_ccu_offset=0x118000`、`depth_ccu_offset=0x18000`、fraction 0/0、`vpc_attr=0x20000@0x1c8000`、`vpc_pos=0xc000@0x198000`、`vpc_bv_pos=0x6000@0x248000`）。
- **MSAA 状态从"空"升为 🟢（限 `tu6_emit_msaa`/`tu6_update_msaa`/空 `tu6_emit_render_cntl`；MRT 格式/UBWC 状态仍归描述符层）**：`emit_a825_msaa`（CRB 6 对：TPL1 `0xb300`/`0xb301`、GRAS `0x8232`/`0x8233`、RB `0x8802`/`0x8803`；`samples=log2(vk_samples)` 1/2/4/8→0/1/2/3；`msaa_disable |= samples==MSAA_ONE`；13 dword）、`emit_a825_update_msaa`（`rasterization_samples==0→1`）、`emit_a825_render_cntl`（A8XX 空特化 0 dword，保留 `NoOpenSegment`）。
- **实证（对准 Mesa 85fda3b 转写 oracle + 链接设备真值，证据 `evidence/T2-sysmem-msaa/`）**：`oracle/sysmem_oracle.cpp`（578 行）生成 `sysmem3d-golden.txt`（129 行 / 8,017 B，26 用例）；`pm4_a825_sysmem_msaa_test.cpp`（947 行，内嵌 golden）26 用例 **741 项逐 dword 一致**（8 MSAA、2 `render_cntl` 空、1 sysmem bin size、4 CCU、4 sysmem begin、1 end、5 resolve/unresolve、1 begin‖end 108），另有 **178 项负向/不变量/容量/切段检查**（22 常量 + 5 设备配置常量、10 入口 `NoOpenSegment` 零写入、MSAA 6 负 6 正、CCU 2 负 3 正、begin 5 负 2 正、5 组结构不变量、精确容量边界与拒绝不改 IB、可切 3/4/5 填充切分与不可切 `UnsplitPass`）；**27 个定点变异 27/27 KILLED**；`run_cpp_tests.py` 全套 PASS（56 行 / 4,992 B）。
- **诚实边界**：无 FDM / subsampled metadata / autotune / 并发 binning 握手（`tu7_emit_concurrent_binning_*`）；LRZ 仅 NULL 图路径（启用路径未做）；`resolve_sysmem` 的 `CP_BLIT`/2D copy 载荷未转写（只有 CCU 事件 + WFI 前导/收尾）；MSAA/MRT 只做 6 对 RAS/DEST 与 `RB_MRT_GMEM_DIMENSION 0..7` 全 0 CRB（MRT 格式/UBWC 标志、sample position、draw state 未做）；`CP_THREAD_CONTROL(BR|CONCURRENT_BIN_DISABLE)` 为 patchpoint 原值；oracle 是转写而非链接 Turnip，设备真值链接 Mesa 公共库；未上机、无 `cffdump`，`verify_rust_cpp_e2e.py` 本机仍失败（不伪报 PASS）。
- **仍未追平**：LRZ 启用路径、`resolve_sysmem` 2D copy 载荷、blit 2D/3D 慢路径（`RB_CLEAR_TARGET` 切换 / `CP_BLIT` / 3D blit CS）、`CP_COND_REG_EXEC` 谓词（store/load/`tu_lrz_after_bv`/`tu_lrz_before_tiles`）、并发 binning 握手、MRT/描述符→PM4 状态接线、`cffdump` 等价校验、`NmV2Device`/120 Hz GOP（T3）、真机 FPS/p99/长稳（T4）。

---

## 13. 2026-12-31 T2 第六步增量裁决（resolve_sysmem CP_BLIT 载荷 + VSC 交接续：谓词 / LRZ 钩子 / 非 binning 线程补丁点，主机对拍）

详见 [`docs/T2-resolve-sysmem-20261231.md`](T2-resolve-sysmem-20261231.md)。对 §12「`resolve_sysmem` 2D copy 载荷未做」「`CP_COND_REG_EXEC` 谓词（`tu_lrz_after_bv`/`tu_lrz_before_tiles`）未做」作如下修正：

- **`resolve_sysmem` 的 CP_BLIT（2D A2D）载荷从"空"升为 🟢（限 r2d_ops，`dst_msaa == false`）**：新增 `resolve_sysmem_emit_a825.h/.cpp`（213+569 行）：`emit_a825_a2d_setup`（`r2d_setup_common`：`RB_A2D_PIXEL_CNTL` 0x8c01=0、`RB_A2D_BLT_CNTL` 0x8c00、`GRAS_A2D_BLT_CNTL(A8XX)` 0x8500、`TPL1_A2D_BLT_CNTL(A8XX)` 0xb2d2=`0x20000000`、`SP_A2D_OUTPUT_INFO(A8XX)` 0xa9bf；`is_src_yuv`、sRGB→`R2D_UNORM8_SRGB`、`FMT6_10_10_10_2_UNORM_DEST→FMT6_16_16_16_16_FLOAT` 仅作用于 SP，10 dword）、`emit_a825_a2d_coords`（`GRAS_A2D_DEST_TL/BR` 0x8505/0x8506 3 dword + `GRAS_A2D_SRC_XMIN/XMAX/YMIN/YMAX` 0x8501..0x8504 5 dword；`src_x == -1`（`blt_no_coord`）跳过源坐标）、`emit_a825_a2d_src`（Color 10 dword：`TPL1_A2D_SRC_TEXTURE_INFO..PITCH` 0xb2c0..0xb2c4 5 值 + flag pkt4 0xb2ca 3 值，含 `fixup_src_format` S8→Z24S8 → `FMT6_A8_UNORM`；Depth 10：强制 `FMT6_32_FLOAT` + depth 基址/pitch + flag；Stencil 6：强制 `FMT6_8_UINT` 清 `FLAGS(0x1000)` 无 flag 包）、`emit_a825_a2d_dst`（Color 9：`RB_A2D_DEST_BUFFER_INFO` 0x8c17 4 值 + flag pkt4 0x8c20 3 值，含 `fixup_dst_format`；Depth 9；Stencil 5 无 flag）、`emit_a825_a2d_run`（FD825 `RB_DBG_ECO_CNTL == RB_DBG_ECO_CNTL_blit == 0`、`blit_wfi_quirk=0` → `CP_BLIT(CP_BLIT_0_OP(BLIT_OP_SCALE))` 2 dword `702c0001 00000003`；eco 不一致 / quirk 的 WFI 与 `RB_DBG_ECO_CNTL` 写/还原分支由 `A825A2dRunCfg` 建模）、`emit_a825_resolve_sysmem_2d`（setup →（`!per_layer_rect` 时一次 coords）→ `for_each_layer` 每活动层 coords（per-layer 时）+ src + dst + run；teardown 0；单次 `ensure_budget` 原子预留：RGBA8 39 / D32S8 stencil 31 / multilayer 60 / per-layer rect 68 dword；`dst_multisampled=true`（`r3d_ops`）拒绝 `InvalidArgument`）。`r2d_setup` 在 `!cmd->state.pass` 的 `tu_emit_cache_flush_ccu(SYSMEM)` 由调用方用 `emit_a825_sysmem_ccu(prev)` 组合。
- **VSC 交接续从"空"升为 🟢（谓词原语 + `tu_lrz_after_bv` + `tu_lrz_before_tiles` + 非 binning 分支；LRZ 启用路径与并发 binning 握手仍未做）**：`vsc_state_emit_a825.h/.cpp` 扩至 206+339 行：`emit_a825_set_pred_bit`（`tu7_set_pred_bit`：`CP_REG_TEST`(0xb9) 3 值 `PRED_UPDATE|SKIP_WAIT_FOR_ME`=`0x82000000`、`mask=1<<bit`、`val?mask:0`，4 dword；`A825PredicateBit` 0..7）、`emit_a825_lrz_after_bv`（`CP_COND_REG_EXEC`(0xc7) `[0x10080000 (PRED_TEST|PRED_BIT(CB_ENABLED=2)<<18), dwords=2]` + `CP_EVENT_WRITE7(LRZ_CACHE_FLUSH=0x26)`，5 dword）、`emit_a825_lrz_before_tiles`（`FIRST_TILE=true` 4 dword；`has_lrz_image && use_cb` 追加 `CP_EVENT_WRITE7(3)[0x00080001 (EVENT(DUMMY_EVENT)|CLEAR_LRZ_RESOURCE), fc_iova lo/hi]` 4 dword → 4/8）、`emit_a825_thread_br_patchpoint`（`CP_THREAD_CONTROL(BR|CONCURRENT_BIN_DISABLE)`=`70970001 08000001`，2 dword）、`emit_a825_tile_render_begin_vsc`（`tu6_tile_render_begin` VSC 块 + `tu_lrz_before_tiles`：binning_possible→save/sync/[BV→lrz_after_bv→bv_done]/BR/[count_op→pseudo]/restore，否则 thread BR patchpoint；长度 40/44/17/21/6/10 dword；`a825_tile_render_begin_vsc_dwords()` 同口径）。
- **实证（对准 Mesa 85fda3b 转写 oracle，证据 `evidence/T2-resolve-sysmem/` 与 `evidence/T2-vsc-pred/`）**：`oracle/resolve_sysmem_oracle.cpp`（897 行，链接 `fd6_format_table.o` + `libmesa_util.a` 现算 `fd6_color_format`/`util_format_is_*`）生成 `resolve-sysmem-golden.txt`（128 行 / 8,176 B，15 用例：RGBA8、RGB10A2 remap、R8_UINT、R32_SINT、R16G16_SFLOAT、D24S8 UBWC、Z24S8→S8 与 S8→Z24S8 双向 fixup、D32S8 depth/stencil、RGBA8 sRGB、multilayer mask、per-layer rect、no-src coords、run）；`pm4_a825_resolve_sysmem_test.cpp`（1,180 行，内嵌 golden）**844 项逐 dword 一致** + **143 项负向/不变量/容量/切段**（坐标 14-bit/17-bit 边界、pitch/48-bit VA/层溢出、stencil 忽略 ubwc、run 4 分支、组合校验 9、精确容量边界与拒绝不改 IB、可切 8/2 与不可切 `UnsplitPass`/原子 `OutOfCapacity`），**24 个定点变异 24/24 KILLED**。`oracle/vsc_pred_oracle.cpp`（358 行）生成 `vsc-pred-golden.txt`（54 行 / 2,850 B，14 用例）；`pm4_a825_vsc_pred_test.cpp`（599 行，内嵌 golden）**246 项逐 dword 一致** + **101 项负向/不变量/容量/切段**（fc 校验仅 img+cb、坏 addrs 在 !binning_possible 被忽略、pipe_count 边界、nohw == T2.5a handoff + FIRST_TILE 结构重建、可切 4/5 与 6/4、不可切 `UnsplitPass`），**18 个定点变异 18/18 KILLED**。`run_cpp_tests.py` 追加两个块并全套 PASS（60 行 / 5,286 B）。
- **诚实边界**：`resolve_sysmem` 仅 r2d_ops（`dst_msaa>1` 的 `r3d_ops` shader unresolve 拒绝）；格式分类（`fmt`/`ifmt`/`output_ifmt_type`/`srgb`/`half_precision`/`format_class`）与 view dword 由调用方（T2.1 格式/布局层）提供；CCU 刷新由调用方组合；组合为原子单次预留；`clear`/`scissor`/`rotate` 字段仅忠实保留默认值路径。VSC 交接续未做 LRZ 启用路径（非 NULL `lrz.image_view` 的 buffer/view/cntl/fast_clear/gpu_dir_tracking/`CP_RESOURCE_LIST`/`LRZ_CLEAR`/`LRZ_FLIP`/`tu_lrz_before_sysmem_br`）、未做并发 binning 握手（`tu7_emit_concurrent_binning_start/_/sysmem/gmem` 的 `CP_MODIFY_TIMESTAMP`/`CP_WAIT_TIMESTAMP`/`CP_WAIT_REG_MEM`/`CP_COND_REG_EXEC(REG_COMPARE)`/patchpoint 重定位）、未做 store/load 谓词体（`FAST_STORE`/`NO_FAST_STORE` 仅 bit 原语）、`CP_THREAD_CONTROL(BR|CONCURRENT_BIN_DISABLE)` 为 patchpoint 原值；oracle 是转写而非链接 Turnip；未上机、无 `cffdump`，`verify_rust_cpp_e2e.py` 本机仍失败（不伪报 PASS）。
- **仍未追平**：LRZ 启用路径、并发 binning 握手、store/load `CP_COND_REG_EXEC` 谓词体、r3d_ops 着色器 unresolve、blit 2D/3D 慢路径（`RB_CLEAR_TARGET` 切换 / 3D blit CS）、MRT/描述符→PM4 状态接线、`cffdump` 等价校验、`NmV2Device`/120 Hz GOP（T3）、真机 FPS/p99/长稳（T4）。

## 14. 2026-12-31 T2 第七步增量裁决（GMEM store/load 的 `CP_COND_REG_EXEC` 谓词体 + `FAST_STORE`/`NO_FAST_STORE` 选择，主机对拍）

详见 [`docs/T2-store-load-pred-20261231.md`](T2-store-load-pred-20261231.md)。对 §13「未做 store/load 谓词体（`FAST_STORE`/`NO_FAST_STORE` 仅 bit 原语）」作如下修正：

- **store/load 谓词括号从"空"升为 🟢（括号与账目；慢路径 3D body 仍未做）**：新增 `store_load_pred_emit_a825.h/.cpp`（153+164 行）：`emit_a825_set_pred_mask`（`tu7_set_pred_mask`：`CP_REG_TEST`(0xb9) `[0x82000000, mask, val]`，4 dword；mask 外比特按硬件语义忽略，不额外校验）、`emit_a825_cond_exec_pred`（`tu_cond_exec_start/end` 的预算等价形式：`pkt7(CP_COND_REG_EXEC,2)[MODE(PRED_TEST)|PRED_BIT(bit)<<18, DWORDS=body]`，3+body dword；`body_dwords==0` 完全不发，等价 Mesa 的 3 dword 回滚）、`emit_a825_cond_exec_load_store`（`tu_begin/end_load_store_cond_exec`，`PRED_BIT` 留 0 = `TU_PREDICATE_LOAD_STORE`，load/store 同字节）、`emit_a825_cond_exec_fast_store`（`PRED_BIT=6`）、`emit_a825_cond_exec_no_fast_store`（`PRED_BIT=7`）；`emit_a825_gmem_store_pred_envelope`（`tu_store_gmem_attachment` A7XX+：`[cond_store: LOAD_STORE{ [has_fdm: FAST_STORE{fast}] [has_fdm: NO_FAST_STORE{slow}] }]`；`!has_fdm` 时快路径后立即返回、慢路径不发，与 `tu_clear_blit.cc:6265-6410` 一致；`has_fdm && !AVOID_CCU` 拒绝，对应 Mesa 的 `assert(gmem_layout == AVOID_CCU)`）、`emit_a825_gmem_load_pred_envelope`（`tu_load_gmem_attachment`：仅 `LOAD_STORE{body}`，无 fast/slow 分叉）；`a825_gmem_store_pred_dwords` / `a825_gmem_load_pred_dwords` 给精确预算（14 / 11 / 8 / 5 与 9 / 6 dword），单次 `ensure_budget` 原子预留；body 由调用方给，且用 dword delta 校验（不符报 `IoError`），慢体在 `!has_fdm` 路径不得被调用。
- **实证（`evidence/T2-store-load-pred/`）**：`store_load_pred_oracle.cpp`（328 行）**不**照抄"预算算准"写法，而是实现 Mesa 真实的占位 → 回填 → 空体 `resize(cur-3)` 机制，生成 `store-load-pred-golden.txt`（40 行 / 13 用例）；`pm4_a825_store_load_pred_test.cpp`（647 行，内嵌 golden）**153 项逐 dword 一致** + **93 项负向/不变量/容量/切段**（8 个谓词位、4 组合预算加法、10 类拒绝、body 计数不符、慢体不可达、容量精确边界 14/13、`UnsplitPass`、3/14 切段）；`tools/mutate_store_load_pred.py` **20 个定点变异 20/20 KILLED**；`run_cpp_tests.py` 追加块并全套 PASS（62 行 / 5,469 B）。
- **诚实边界**：body 不是本模块产物——快路径 2D store 仍来自 `blit_emit_a825`，慢路径 3D store（`store_3d_blit` + `RB_CLEAR_TARGET` 切换 + `RB_CNTL`/`GRAS_SC_BIN_CNTL` 重设）与 load 侧 3D blit **仍未实现**；`REG_COMPARE`/`RENDER_MODE`/`THREAD_MODE` 三种 `CP_COND_REG_EXEC` 模式未做；`TU_DEBUG(LOG_SKIP_GMEM_OPS)` 的 `CP_MEM_TO_MEM` 探针不发射；oracle 是转写而非链接 Turnip；未上机、无 `cffdump`。
- **仍未追平**：慢路径 3D store/load 与 `RB_CLEAR_TARGET` 切换、LRZ 启用路径、并发 binning 握手、`r3d_ops` 着色器 unresolve、MRT/描述符→PM4 状态接线、`cffdump` 等价校验、`NmV2Device`/120 Hz GOP（T3）、真机 FPS/p99/长稳（T4）。

## 15. 2026-12-31 T2 第八步增量裁决（A8XX PM4 结构校验器 + A8xx 常量第二来源核对，主机对拍）

- **裁决**：新增 `ib_validate_a825` 作为 `cpp/pm4-a825` 的**横向不变量层**——此前 11 个发射模块各自只有"golden 逐 dword 对拍"，只能证明"已知用例上输出与 Mesa 一致"，不能证明"调用方拼起来的整条 IB 是合法 PM4"。三类漏检风险（拼接错位、包头 count 与实际 body 不符、奇偶校验位误清）由此收口。语义借同 SoC/同 GPU 的 yupei `kits/AdrenoPM4`（MIT）：**解码即重建-比对**（用同一套编码函数重建包头与原词逐位比较）与**两遍纪律**（先全量校验并计数、再写输出）。未借其 C 结构体 / arena / relocation 表。
- **验证**：296 项断言（ASan+UBSan `-Werror`）；`16/16` 变异被杀；直接解析 Mesa 真实 golden 片段（`70b98003 …` `CP_REG_TEST`、`70c70002 …` `unit_lrz_after_bv`）与自产 store/load 信封互验。变异过程暴露**测试断言过软**（`bad_word` 只需为 0 时被断言过，退化实现能活），补 `late_bad` 用例后杀掉——这类"变异杀掉测试而不是实现"的记录保留在文档里。
- **第二来源常量核对**：`tools/crosscheck_a8xx_regs.py` 对撞 Snapintosh `AdrenoA8xxRegs.h`（562 KB / 8,763 行）。两边同名常量：寄存器偏移 **378 一致 / 0 冲突**，字段 MASK/SHIFT/WIDTH **266 一致 / 0 冲突**；本仓发射器引用的 **68 个 A8XX token 全部可解析**（0 未解析）。诚实边界：Snapintosh 头自述派生自 Mesa register DB，一致只证"无转写漂移"，不是独立第二来源、不是硅证据；单边存在的 4,876 寄存器 / 2,905 字段一律记为未验证。
- **仍未解（T2.9+）**：patchpoint 重定位与 `CP_RESOURCE_LIST`（并发 binning 握手必需）、LRZ 启用路径、慢路径 3D store/load + `RB_CLEAR_TARGET`、`r3d_ops` unresolve、MRT/描述符→PM4 状态、IB 统计基线。校验器只解决"IB 拼错"，**不解决"寄存器语义/硬件行为对不对"**。
- **决策未拍板（属用户）**：① 是否采纳 yupei 的 `has_fs_tex_prefetch=False` / `fibers_per_sp=128*2*16`（会改 IR3 编译结果，须先 A/B 单变量实验）；② 是否把 Mesa pin 提到带 A825 的主线（须先用 air2ir3 的 4 个补丁在现 pin 上验证，再整体升级并重生成 goldens）。
- 证据：`evidence/T2-ib-validate/{run_cpp_tests.log,mutation-ib-validate.log}`、`evidence/T2.8-reg-crosscheck/a8xx-reg-crosscheck.txt`、`docs/T2-ib-validate-20261231.md`、`docs/2026-12-31-integration-log.md`。

## 16. 2026-12-31 T2 第九步增量裁决（`CP_RESOURCE_LIST` BV/BR 资源声明，主机对拍）

- **裁决**：补上并发 bin / LRZ 双缓冲的唯一握手手段。此前 T2.4 已经发过 on-chip `RESLIST_OVERFLOW` 复位事件（`TU_ONCHIP_CB_RESLIST_OVERFLOW=5`），但**从未发过资源列表本身**，等于 CP 侧不知道任何 BV/BR 依赖，LRZ 启用路径（T2.10）无握手可用。逐行转写 `tu_lrz.cc:487-517`（`tu_lrz_cb_begin` 三种形态）与 `tu_lrz.cc:948-956`（`tu_lrz_clear_resource` 溢出形态）：BV 计数为裸字面量、BV 值词 `iova | WRITE | ENCODING`、BR flags 在**计数词**（`OVERFLOW` bit31、`ONCHIP_ADDR` 24..26）、BR 值词是裸 VA、包恒声明 4 payload。
- **形态约束**：Mesa 只会发"恰好一个资源"（1 BV 或 1 BR），两种形态互斥且刚好填满 4 payload；更宽的列表需要不同 declared count，pin 的 Mesa 无证据，故一律拒绝而非猜测。
- **验证**：132 项断言（ASan+UBSan `-Werror`）；5 个 golden（Mesa 真实宏 + `pm4_pkt7_hdr`）逐 dword 一致；每个包再走 `ib_validate`；4 个 `BV_RES_*` 编码逐位验证；切段/容量/不可切段 pass 三类边界；**18/18 变异被杀**。
- **顺手修的工程隐患**：`tools/mutate_*.py` 原实现就地改工作区源文件、靠 `finally` 还原。本轮 `mutate_resource_list.py` 被中途截断，`src/resource_list_emit_a825.cpp` 被留在变异态（编译过、测试炸）。两个脚本已改为**临时目录内改副本**，工作区只读；`mutate_ib_validate.py` 同步改造后仍 16/16。
- **诚实边界**：golden 来自我们转写的 oracle（遍历序按 `tu_lrz.cc` 手抄），Mesa 别处若有别的形态不覆盖；`BV_RES_DIRECT/INDIRECT_*` 三个编码只验证位域，硬件行为无证据；资源列表从未在真机执行。
- **下一步 T2.9b**：`tu7_set_thread_br_patchpoint` 与并发 binning 的 `CP_WAIT_TIMESTAMP`/`CP_WAIT_REG_MEM` 需要 BO 地址**占位后回填**，需给 `IbWriter` 增加按 dword 下标回填 64 位值的能力并保留 segment 归属，落成 `ib_patchpoint_a825`；回填前后都必须能通过 `ib_validate`——这才是 T2.8 校验器的真正用武之处。
- 证据：`evidence/T2-resource-list/{resource_list_oracle.cpp,resource-list-golden.txt,run_cpp_tests.log,mutation-resource-list.log}`、`docs/T2-resource-list-20261231.md`。

## 17. 2026-12-31 T2 第十步增量裁决（patchpoint / control-point 回填 `ib_patchpoint_a825` + `IbWriter::patch_u32`，主机对拍）

- **裁决**：前 12 个发射模块的共同前提是"每个 dword 发射时就知道真值"。并发 bin 打破它：能否与别的 BV 并发，只有 `vkQueueSubmit()` 排到一堆时才决定。于是补上 Turnip 的两形状回填机制——**值词 patch**（`tu7_set_thread_br_patchpoint`，`tu_cmd_buffer.cc:458-483`）与**包头 patch**（`tu_cs_patchable_start/end`，`tu_cs.h:464-490`），解析语义照 `tu_queue.cc:305-333`（倒序遍历 + `CB_ENABLED`/`BARRIER` 状态机 + one-time submit 冻结）。
- **写入原语**：`IbWriter` 新增 `dword_index()` 与 `patch_u32()`。契约是**只改值不改长度**，故回填不可能让 `words()`/`segments_` 失效、不破坏 `ensure_budget` 记账；且回填**不要求 segment 开着**（真正回填发生在提交前）。下标是跨段绝对下标。
- **本地扩展（非 Mesa）**：`add_va_patchpoint()` 把 64 位操作数记成一个控制点（连续两 dword），服务 `CP_WAIT_REG_MEM`/`CP_WAIT_TIMESTAMP` 的地址回填。明确标注无上游出处。
- **验证**：205 项断言（ASan+UBSan `-Werror`）；7 个 golden 用例逐 dword（含 `70970001 08000001` 占位 → `70970001 00000001` 允许 CB；`70108003` → `70108000` 区域开关）；**21/21 变异被杀**；双路径等价（占位+回填 vs 直接发真值，用真实 `CP_RESOURCE_LIST` BV 包做载体，逐 dword 完全相同）；切段后下标 1/9 双命中；每个状态都过 `ib_validate`。
- **对拍抓到自己的两处**：① resolve 第一版忘写 `enable_cb` 状态转移，golden 立即炸；② `BARRIER` 清位一开始无任何用例覆盖（M08 SURVIVED），补"BARRIER 在 CB_ENABLED 之前"的 oracle 用例后才杀掉。另删掉一段永远为假的防御检查（`dword_index() != before + 2`），理由是变异测试无法对永不为真的分支施压。
- **诚实边界**：只复现机制，不复现 `cb_control_points` 那 9 个调用点的上层决策；解析是**单 cmdbuf 内**模型，跨 cmdbuf 倒序与 `SIMULTANEOUS_USE` 语义未建模（T2.9c 随队列层补）；Va64 无上游证据；patchpoint 从未上机；`patch_u32` 无线程安全契约。
- **下一步**：T2.9c（`CP_WAIT_TIMESTAMP` / `CP_WAIT_REG_MEM` / `CP_MODIFY_TIMESTAMP` + 队列层跨 cmdbuf 解析）、T2.10（LRZ 启用路径）。
- 证据：`evidence/T2-patchpoint/{patchpoint_oracle.cpp,patchpoint-golden.txt,run_cpp_tests.log,mutation-patchpoint.log}`、`docs/T2-patchpoint-20261231.md`。

## 18. 2026-12-31 T2 第十一步增量裁决（同步包 `sync_emit_a825` + 队列层 `resolve_queue`，主机对拍）

- **裁决**：T2.9b 只给了回填工具和"单 cmdbuf 内"的解析模型，喂的两种形状都不带 64 位操作数。真正逼出 Va64 patchpoint 的是同步包：`CP_WAIT_REG_MEM(6)` 等的是内存里的一个 dword（操作数 64 位 IOVA，提交前不确定）、`CP_WAIT_TIMESTAMP(3)` 虽等 on-chip 槽位但 Mesa 仍按 `tu_cs_emit_qw()` 发 qw、`CP_MODIFY_TIMESTAMP(1)` / `CP_EVENT_WRITE7` 的 on-chip 写是 LRZ 三连的配对计数。同时 T2.9b 缺 `SIMULTANEOUS_USE` 与跨 cmdbuf `enable_cb` 延续，而"能不能并发"本就是跨提交决定的。故本步一次补两件：同步包发射器 + 队列层倒序解析。
- **落点**：`sync_emit_a825.{hpp,cpp}` 六个入口（`wait_reg_mem` / `wait_onchip_val` / `wait_reg_mem_reloc` / `wait_onchip_timestamp` / `write_onchip_timestamp` / `modify_timestamp`）与四个长度常量（7/4/3/2 dword）；`ib_patchpoint_a825` 新增 `A825QueueResolveItem` / `A825QueueResolveReport` / `resolve_queue`，并在 `A825ResolveReport` 补 `entry_enable_cb` 作为跨 cmdbuf 的继承状态。
- **下标事实（关键）**：`CP_WAIT_REG_MEM` 载荷布局 `[hdr, cond, lo, hi, ref, mask, delay]`，**payload word 0 是条件词**，64 位操作数低半在**绝对下标 `at + 2`**。首版写 `at + 1`，golden 表现为"回填把条件词 `00000013` 写成地址低半 `bc000000`"，7 个 check 直接失败——真机上的后果是包仍可解析、CP 却卡在永不成立的条件上。
- **验证**：235 项断言（ASan+UBSan、`-Werror`）；7 个 golden 用例逐 dword，含 `tu_lrz.cc:935-962` 的 **27 dword BV 前置块**（patchpoint 落绝对下标 22、`original_value = 0x08000001`）与 4 个队列用例；双路径等价（占位 + 回填 vs 直接发真值，回填后逐 dword 相同，`restore` 后占位复原且包仍过 `ib_validate`）；**28/28 变异 KILLED**。
- **变异逼出来的三件事**：① `CP_WAIT_REG_MEM_3_REF/_4_MASK/_5_DELAY_LOOP_CYCLES` 三个字段宏是 identity（shift 0 / mask `0xffffffff`），"宏换裸值"是**等价变异**，任何测试杀不掉——改成 ref/mask 互换、ref 硬编 1、delay 硬编 0 才 KILLED；② `emit_a825_wait_reg_mem_reloc` 里独立的 `valid_va(placeholder_iova)` 与紧随其后的 `emit_a825_wait_reg_mem(emitted)` 校验在**任何输入下行为不可区分**，属"变异无法施压的防御"，已删；③ `M12/M13` 首轮 SURVIVED 是因为用例被下一个检查遮住（on-chip 拒绝对照用了默认 `mem_iova = 0`），补 `onchip.mem_iova = final_va` 才真正施压——**用例必须把被测分支孤立出来**。
- **诚实边界**：只复现机制不复现决策（Mesa 那 9 个登记 patchpoint 的调用点没搬）；`resolve_queue` 是队列层模型，不涉及 fence/信号量顺序与 `tu_queue` 真装填；on-chip 时间戳的硬件语义（`TS_WAIT_GE_TIMESTAMP_SUM` 是否真按 sum 计数、`MODIFY_TIMESTAMP` 的 ADD 域是否 8 位）只有 Mesa 单来源，无第二来源无真机读数；无 cffdump，所有 dword 都靠源码 + 生成头对拍；`REF_CMD`（ref 选择值/寄存器）Mesa 四个调用点都不用，故不发明参数；`patched/restored` 计数不含被 `SIMULTANEOUS_USE` 跳过的 cmdbuf（只记 `simultaneous_skipped`），已知且写死。
- **下一步**：T2.10 LRZ 启用路径（`CP_RESOURCE_LIST` + `CP_EVENT_WRITE7` + `tu_lrz_before_sysmem_br` 包头 patch，把 `emit_a825_lrz_cb_begin` 与 27 dword 块接成完整 LRZ 生命周期）、T2.11 IB 统计基线。
- 证据：`evidence/T2-sync-wait/{sync_oracle.cpp,sync-golden.txt,run_cpp_tests.log,mutation-sync.log}`、`docs/T2-sync-wait-20261231.md`。

## 19. 2026-12-31 T2 第十二步增量裁决（LRZ 启用路径 `lrz_emit_a825`，主机对拍）

- **裁决**：T2.9/9b/9c 合起来能"声明 LRZ 资源、等时间戳、回填地址"，但没有一个 dword 告诉硬件 LRZ 缓冲区在哪、该不该开、方向对不对。那部分是 `GRAS_LRZ_*` 一组寄存器 + 三条 `LRZ_*` 事件，于是补 `lrz_emit_a825`。
- **A7XX 起的寄存器拆分是这一步最容易错的地方**：`GRAS_LRZ_CNTL` 被拆成 `CNTL` + `CNTL2`（0x8212 / 0x810b），`fc_enable` 与 `disable_on_wrong_dir` 搬到 CNTL2，CNTL 那两个位必须先清零再发；顺序错了硬件按旧值判方向。已用"只翻 `fc_enable` 一个位、其余 26 个 dword 不变"的单变量对照钉死。
- **A8XX 寄存器号（生成头 A8XX 分支实测）**：CNTL 0x8212、CNTL2 0x810b、VIEW_INFO 0x810a、BUFFER_BASE 0x8104（64 位，占 0x8104/0x8105）、BUFFER_PITCH 0x8108、FAST_CLEAR_BUFFER_BASE 0x8106（64 位）、DEPTH_BUFFER_INFO 0x810f、CB_CNTL 0x8101、BUFFER_SLICE_PITCH 0x8110、DEPTH_CLEAR 0x810d。
- **落点**：9 个入口（`lrz_cntl` / `lrz_view_info` / `lrz_view_info_invalid` / `lrz_buffer` / `lrz_event` / `lrz_depth_clear` / `lrz_clear_then_flush` / `disable_lrz_via_depth_view` / `lrz_tiling_begin`），长度 4/2/2/17/2/2/4/10/27 dword；`A825LrzDir` 用三条 `static_assert` 绑死 `LRZ_DIR_LE/GE/INVALID`。`tu_lrz_tiling_begin` 的 27 dword 块 = buffer 17 + view 2 + CNTL 4 + DEPTH_CLEAR 2 + LRZ_CLEAR 2。
- **验证**：173 项断言（ASan+UBSan、`-Werror`）；9 个 golden 用例逐 dword（oracle 用 Mesa 真实 pack 宏 + `pm4_pkt7_hdr`/`pm4_pkt4_hdr`）；负向覆盖 view 的 11/11/4 位越界与**上界刚好可用**、`dir>3`、`z_func>7`、`depth_format>7`、9 入口 `NoOpenSegment`、非法事件枚举；容量覆盖 8 dword 上限下 27 dword 块 `OutOfCapacity` 且 writer 保持空、32 上限下整块正好放入；**31/31 变异 KILLED**（cpp + header 副本同时可变异）。
- **抓到自己的三处**：① `>> 32` 变异首轮 SURVIVED，因为用例把 FC base 设成 0，改用 >32 位地址才杀死——**跨 32 位边界的输入必须出现在用例里**；② 手抄 golden 与 oracle 不一致（fc 参数不同），改成两侧同参数逐字对撞——**golden 只许从 oracle 输出贴回来**；③ `WRITE_SRC`/`WRITE_DST` 是等价变异（`EV_WRITE_USER_32B==0`、`EV_DST_RAM==0`），改成误置 `WRITE_ENABLED` / EVENT 域写死 DUMMY 才 KILLED。
- **诚实边界**：只复现发射不复现决策（`tu6_calculate_lrz_state` 的整套位推导未转写，`lrz_track_quirk` 的 `CP_REG_WRITE(3)` 路径未建模）；`depth_format` 是字段值不是 VkFormat（`tu6_pipe2depth` 表未转写，只校验 ≤ 7）；`tu_lrz_tiling_begin` 只覆盖 fast-clear + gpu-dir-tracking 一条分支（`reuse_previous_state`、`!valid_at_start`、CB 谓词 flip、`!fast_clear` 的 `tu6_clear_lrz`/`dirty_lrz_fc` 都未落）；A8XX pack 的 `greater` 位 Mesa 从不显式设置，本仓不发明参数；无 cffdump 无真机。
- **下一步**：T2.11 IB 统计基线、T2.12 描述符→PM4 对照表；LRZ 剩余分支（`tu6_clear_lrz` 的 **2×r2d Z16 清**（§23 纠错：原记作 `CP_MEM_TO_REG`，错）、`dirty_lrz_fc`、CB 谓词 flip 复用 `cond_exec_pred` + `CP_RESOURCE_LIST`）。
- 证据：`evidence/T2-lrz/{lrz_oracle.cpp,lrz-golden.txt,run_cpp_tests.log,mutation-lrz.log}`、`docs/T2-lrz-20261231.md`。

## 20. 2026-12-31 T2 第十三步增量裁决（IB 统计 `ib_stats_a825`，双解析器基线 + 变异全杀）

- **裁决**：到 T2.10 为止所有测试都是"与 golden 逐 dword 比对"，结构性盲点在于 golden 自己错了比对照样通过（发射器与 golden 出自同一份理解）。`ib_stats_a825` 换方向：不产流，用 Mesa 自己的包头谓词重新走一遍已生成的流，回答"这条流能不能按包解析、多大、体积花在哪"，并作为 T3 `NmV2Device` 预算表的输入。
- **认知修正（关键）**：type-7 的 opcode 只有 **7 位（bits 22:16）**，bit23 是奇偶校验位——`0x70dc0010` 是 opcode `0x5c`（`CP_CONTEXT_REG_BUNCH`），`70e50001` 是 `0x65`（`CP_SET_MARKER`）。初版拿裸字节当 opcode 索引被 `-Warray-bounds` 拦下，改正后成为两条断言。
- **落点**：`ib_stats_a825.{hpp,cpp}`（Mesa 谓词/字段解码逐行 + `A825IbStats` 聚合 + `format_*` 两种输出 + 128 项 opcode 名字表 + 抽出对外可调用的 `check_a825_ib_stats_sum`）、`IbWriter` 纯记账增量（`IbPass` + `passes()` + `begin/end_pass`）、`tests/{pm4_a825_ib_stats_test.cpp,pm4_a825_ib_stats_probe.cpp}`、`tools/ib_stats_baseline.py`（Python 独立第二实现）、`tools/mutate_ib_stats.py`（33 个变异）。
- **验证**：218 项断言（ASan+UBSan、`-Werror`）；**双解析器 132 用例 0 mismatch**（2049 dword / 532 包，写 `evidence/T2-ib-stats/ib-stats-baseline.txt`）；`run_cpp_tests.py` 门控接入，全套 exit 0；**33/33 变异 KILLED**。
- **变异逼出来的四件事**：① 首轮 6 个 SURVIVED 全是"掩码比真实字段窄"（type0 0xC→0xE、type3 0x80FE→0x80FF、type4 offset 0x7FFFF→0x3FFFF / size 0x7F→0x3F、type7 size 0x3FFF→0x1FFF、type7 保留 nibble 被删）——自家流永远用不到字段高位，必须用"只有该宽度能编码"的头（`0x20000000`+8192、`0xC0000001`、`0x44000001`、`0x401234c1`+65、`0x7010bfff`+16383、`0x71108000`）才能压住，且这些头必须由上游编码器算，不能手拼；② `a825_type3_total_dwords/opcode` 是死代码（walker 在解码前就拒绝 type-3），杀不掉的变异正确解法是**删掉函数**而不是硬凑测试，M16/M17 改指向求和循环与上下文下界；③ 求和校验在原实现里不可构造，抽出 `check_a825_ib_stats_sum` 变成可独立校验的契约，用 7=3+4 / 6 / 8 三个方向把"削弱成 `sum < total`"杀死；④ 去掉 `+1` 的变异在 size=0 时给出零步长，walker 自旋 23 分钟——`compile_and_run` 加 `timeout=30` 计 KILLED，并把"发射器永远 +1、外部流若 0 步长需硬断言"写进边界。
- **另一条不对称事实**：Mesa `pm4_pkt4_hdr` 把寄存器号 mask 到 `0x3FFFF`（18 位），`pkt_is_type4` 读 `0x7FFFF`（19 位）——bit18 只有外来流可能带，本仓解码器跟 `pkt_is_type4` 保持 19 位并在用例里标注"外来头"。
- **诚实边界**：只做结构统计不判语义；两个解析器共享同一份 Mesa 理解（排除抄写错误，不排除误读）；基线数字是当刻快照，测试只断言两解析器一致、不断言绝对值；opcode 名字表有别名（92 既是 `CP_CONTEXT_REG_BUNCH` 也是 `CP_WAIT_UNTIL_READ`）；`pass` 是 `IbWriter` 语义不是硬件概念；无 cffdump 无真机回读。
- **下一步**：T2.12 描述符→PM4 状态对照表；LRZ 剩余分支（`tu6_clear_lrz` 的 **2×r2d Z16 清**（§23 纠错：原记作 `CP_MEM_TO_REG`，错）、`dirty_lrz_fc`、CB 谓词 flip、`tu_lrz_tiling_end`）；给 walker 补 0 步长硬断言。
- 证据：`evidence/T2-ib-stats/{ib-stats-baseline.txt,run_cpp_tests.log,mutation-ib-stats.log}`、`docs/T2-ib-stats-20261231.md`。

## 21. 2026-12-31 T2 第十四步增量裁决（描述符→PM4 状态 `desc_state_a825` + 对照表）

- **裁决**：T2.1 的描述符是"内容正确、位置未知"的字节块，硬件永远看不到它，除非被三层 PM4 状态包住：bindless base（表在哪）、`SP_<stage>_CONFIG`（哪个 stage 用不用）、`CP_LOAD_STATE6`+`SS6_BINDLESS`（哪一段搬进常量文件）。于是补 `desc_state_a825`，并产出 `docs/T2-desc-state-20261231.md` 的 **15 项状态对照表**——每项要么指向已有 emitter，要么登记 GAP。
- **两个必须写死的认知修正**：① A8XX 的 `SP_UPDATE_CNTL`（0xab1f）**没有 bindless 字段**（A6XX `9..13`/`14..18`、A7XX `9..16`/`17..24`、A8XX 只有 `VS..CS_STATE`），Mesa 的跨代 union pack 对 A8XX **静默丢弃** `.cs_bindless/.gfx_bindless`，而 `tu_cmd_buffer.cc:4751` 那条没有 `CHIP < A8XX` 守卫——照抄 A7XX 会写保留位；本仓改为**拒绝**（`state_bits & ~0x3f` → `InvalidArgument`），失效语义走独立的 `SP_*_BINDLESS_INVALIDATE`。② `sp_xs_config` 把 `num_samp` **同时**写进 `NTEX` 和 `NSAMP`（bindless 下"非 bindless 纹理槽数"无意义），本仓逐位复刻并用不变量断言钉死，防止后来"顺手修正"。
- **落点**：`desc_state_a825.{hpp,cpp}`（5 个发射入口 3/2/2/2/4 dword + 7 个纯查询函数 + 9 条拒绝 + 6 stage 寄存器 + 8 set 上限 + `kA825BindlessTableAlign=64`），`tests/pm4_a825_desc_state_test.cpp`（170 断言）、`tools/mutate_desc_state.py`、`evidence/T2-desc-state/{desc_state_oracle.cpp,desc-state-golden.txt,run_cpp_tests.log,mutation-desc-state.log}`。
- **验证**：170 项断言（ASan+UBSan、`-Werror`）；11 个 golden 用例逐 dword（oracle 用仓库 pinned 生成头的 `A7XX_*_BINDLESS_BASE_DESCRIPTOR_DESC_SIZE/_ADDR`、`A8XX_SP_UPDATE_CNTL_*` 位常量、`A6XX_SP_VS_CONFIG_*`、`CP_LOAD_STATE6_0_*` + `pm4_pkt4_hdr`/`pm4_pkt7_hdr` 重算）；**30/30 killable 变异 KILLED + 2 等价变异经证明**；门控接入、全套 exit 0；顺带把 T2.11 双解析器基线从 132 用例扩到 **143 用例 0 mismatch**（2049→2084 dword、532→545 包，因基线自动扫 `evidence/**/*golden*.txt`）。
- **变异逼出的等价分析**：`(iova & ~3) | 3` ≡ `iova | 3`（`DESC_SIZE` 恰为 3，掩码不可观测）；`CP_LOAD_STATE6` 64 位源操作数高半字结构性恒零（`offset | base<<28`，`base ≤ 7`，上限 `0x7fffffffc`）。两个都**不是**测试缺口，本轮把等价性做成"跑变异体并断言输出逐字节相同"的正向证据，而不是塞进 killable 里追。
- **两个工具坑**：`A7XX_SP_GFX_BINDLESS_BASE_DESCRIPTOR(_i, …)` 在 pinned pack 头里展开成**逗号表达式**（只能在 `fd_reg_pair x[]={...}` 里用，不能赋给单个变量）→ oracle 改用 `..._DESC_SIZE()/_ADDR()` 自拼；`A8XX_SP_UPDATE_CNTL` 的 pack 函数 pinned reggen 模板**未生成**（只有宏引用）→ oracle 直接用 `A8XX_SP_UPDATE_CNTL_VS_STATE` 等位常量。
- **诚实边界**：不复现决策（哪些 set 已绑定、动态偏移落哪个 reserved set 由调用方定，本仓不持描述符池）；描述符内容与表基址从未在同一条流里被硬件读过（无 cffdump 无真机）；`SP_*_CONFIG` 的 `N*` 只按字段宽度拒，与硬件容量无关；**sampler/sampled image 预取分支（`SB6_*_TEX` + `SP_PS_INITIAL_TEX_LOAD_CMD_BINDLESS`）未建模 ⇒ 目前只有 UAV/SSBO/storage image/AS 类描述符能端到端发射**；`SS6_INDIRECT`/`SS6_UBO` 未建模，`count*mul` 的 `mul` 未参与。
- **下一步**：T2.13 sampler/采样图预取分支补齐；把"等价变异"分类固化进所有 `mutate_*.py`；LRZ 剩余分支；`cffdump` 等价校验。
- 证据：`evidence/T2-desc-state/{desc_state_oracle.cpp,desc-state-golden.txt,run_cpp_tests.log,mutation-desc-state.log}`、`docs/T2-desc-state-20261231.md`。

## 22. 2026-12-31 T2 第十五步增量裁决（sampler/采样图预取分支 + PS 预取 `tex_load_a825`）

- **裁决**：T2.12 自己登记的缺口——"只有 UAV/SSBO/storage image/AS 能端到端发射，sampler 与 sampled image 走另一条分支"——是本轮的全部工作。纹理走 `SB6_*_TEX` 常量块而不是 `SB6_UAV`，所以 UAV 通了纹理仍全 0；PS 另有 `SP_PS_INITIAL_TEX_LOAD_CNTL/_CMD/_INDEX_CMD` 一组前置采样预取寄存器。
- **三个认知修正**：① `SP_PS_INITIAL_TEX_LOAD_CMD` 的字段宽度 A7XX-/A8XX 与 A6XX **不兼容**（`SAMP_ID` 3b@7 vs 4b@7、`TEX_ID` 3b@10 vs 5b@11、`DST` 6b@13 vs 6b@16、`HALF` bit23 vs bit26、`BINDLESS` bit25 vs bit28、`CMD` 4b@26 vs 3b@29），初版按 5 位写被 Mesa 自己的 `assert((samp_id & 0xfffffff8)==0)` 打掉；② `tu6_load_state_size` 对 UAV binding 只预算 1 包，`tu6_emit_load_state` 在 graphics+compute 同时存在时发 2 包 —— Mesa 自身不一致，本仓不复现、把两个方向都断言成"已知差异"；③ `mul = size/(16*4)` 为 0 时 Mesa 会发 `NUM_UNIT=0` 的包，本仓**跳过并计入 `skipped_zero_count`**，而空 binding（`array_size==0`/stage 不相交）**不计数**。
- **落点**：`tex_load_a825.{hpp,cpp}`（`plan_a825_load_state` 全 walk + 9 条 layout 拒绝 + `emit_a825_load_state_plan` 先校验后写 + 预取三寄存器发射 + 三个 stage 映射查询）、`tests/pm4_a825_tex_load_test.cpp`（232 断言）、`tools/mutate_tex_load.py`（38 killable + 1 等价）、`evidence/T2-tex-load/{tex_load_oracle.cpp,tex-load-golden.txt,run_cpp_tests.log,mutation-tex-load.log}`、`docs/T2-tex-load-20261231.md`（17 项对照表）。
- **验证**：232 项断言（ASan+UBSan、`-Werror`）；11 golden（9 layout + 2 预取）逐 dword，oracle 打印 `# size= packets=` 与 Mesa 预算对照；**38/38 killable KILLED + 1 等价经证明**；`run_cpp_tests.py` 门控接入、全套 exit 0；双解析器基线扩到 **153 用例 0 mismatch / 2160 dword / 565 包**。
- **变异逼出的两个测试缺口**（补用例而非改断言）：① compute-only UAV 形状原本没有用例，放宽 graphics 门控不失败 → 补 `test_uav_and_empty_bindings`；② `array_size==0` 跳过被删会让 `skipped_zero_count` 多记一次，原测试只断言 `step_count` → 补断言。删 `stages==0` 跳过是**真等价**（两个门控都假、不发包、不计数），按 T2.12 立的规矩移入 `EQUIVALENT` 并做"输出逐字节相同"的正向证明。
- **诚实边界**：无真机无 `cffdump`（golden 与发射器共享同一份 Mesa 理解，排除抄写错误不排除误读）；不复现决策（谁绑 set、谁置 `active_desc_sets`、dynamic 落哪个 reserved set、预取开不开）；`skipped_zero_count` 是本仓偏差不是 Mesa 行为；**预取区间自撞未实证**（`SP_PS_INITIAL_TEX_LOAD(i)` 的 `0xa99f+n-1` 在 `n>4` 时撞进 `SP_PS_INITIAL_TEX_INDEX_CMD(0)` 的 `0xa9a3`，Mesa 不设防，本仓只暴露 `kA825PsPrefetchNonOverlapping=4` 不禁，因无真机无法定论硬件按 `COUNT` 还是按寄存器连续解码）；`SS6_INDIRECT`/`SS6_UBO` 未建模。
- **下一步**：并发 binning 握手整链；LRZ 剩余分支（`tu6_clear_lrz` 的 **2×r2d Z16 清**（§23 纠错：原记作 `CP_MEM_TO_REG`，错）、`dirty_lrz_fc`、CB 谓词 flip、`tu_lrz_tiling_end`）；`SS6_INDIRECT`/`SS6_UBO`；把"等价变异"分类固化进其余 `mutate_*.py`。
- 证据：`evidence/T2-tex-load/{tex_load_oracle.cpp,tex-load-golden.txt,run_cpp_tests.log,mutation-tex-load.log}`、`docs/T2-tex-load-20261231.md`。

## 23. 2026-12-31 T2 第十七步裁决（上游四线：`#154` 编译落地 / `#141`+`#99` 对撞 / LRZ 纠错 / FS 顺序 lint）

- **裁决**：上一轮把 154 个上游 PR 分了档，本轮按 A 档顺序真动手，并把一条自己的错笔记钉正。结论表见 [`T2.16-upstream-borrow-20261231.md`](T2.16-upstream-borrow-20261231.md)。
- **`#154`（同 pin ir3 补丁）**：`patch -p1` 在 T1 pin 树 8/8 文件干净应用，`ninja` 33/33 编过，`libfreedreno_ir3.a` 1,173,976 B，新增导出 `_ir3_nir_cap_icache_loop_unroll`、`_ir3_sched_set_tight_sy_cap`。**边界**：pin `85fda3b3` 的 ir3 **没有 gen8 后端**（`ir3_compiler.c`/`ir3_shader.c` 无 a8xx 表项，全目录只有 `ir3_cp.c:337` 一句注释；`air_to_nir_cabi.h:14` 自述 "not in pinned Mesa 85fda3b3"）⇒ 它只改善 A740/A750 参照路径，**不能替代抬 pin**，不给 A825 任何 IR3 能力。运行时 A/B（两套归档 + metallib 语料）未做，不报效果数字。
- **`#141`+`#99` 对撞**：`a8xx_enums.xml.h`/`a8xx_descriptors.xml.h` 与 `#99` **md5 逐字相同**（零漂移）；上游仅多 `a8xx_perfcntrs.xml.h`（发射器不需要，T4 计数时才用）。并证明 pinned 头里 `A8XX_SP_UPDATE_CNTL` **只有宏没有 pack 函数**、struct 无 `cs_bindless`/`gfx_bindless`，因此 `#99`（`emitter.cpp:8028/8333`，且 `emitter.cpp:10775` 真实例化 `<A8XX>`）在本 pin 下对 A8XX **不可编译** ⇒ T2.12「拒绝 bindless 位、失效走 `SP_*_BINDLESS_INVALIDATE`」二次确认。
- **LRZ 纠错（取消一条死路）**：`tu6_clear_lrz`（`tu_clear_blit.cc:2463-2505`）**不是** `CP_MEM_TO_REG` 读 FC buffer，而是 `FD_CACHE_CLEAN` + 对 `CHIP>=A7XX ? 2 : 1` 个 LRZ 缓冲各跑一次 **r2d 2D blit**（`PIPE_FORMAT_Z16_UNORM`、dst=`lrz_offset + i*lrz_buffer_size`、pitch=`lrz_pitch*2`、extent=`lrz_pitch × lrz_height*array_layers`） + 收尾 `CCU_CLEAN_COLOR|CACHE_INVALIDATE|WAIT_FOR_IDLE`。`CP_MEM_TO_REG` 在 pin 全仓仅 3 处且都不在 LRZ 路径：`tu_autotune.cc:2084`（scratch）、`tu_cmd_buffer.cc:2361`（`VSC_CHANNEL_VISIBILITY` 32 寄存器回读）、`:5270`（`VPC_SO_BUFFER_OFFSET`）。
- **落地 `emit_order_a825`**：把 T2.15 的上游 `#33` 事实升级为序列级检查——`LoadStateFragment` 必须在 graphics bind 之后，且「load → 之后 graphics bind → 中间无第二次 FS load」判 fatal；`FsLoadSupersededByBind` 只算 warning；vertex/geometry/compute 顺序**故意不立规则**（无证据）。53 断言 + **15/15 变异 KILLED** + 门控接入（全套 **57 项 PASS**）。
- **诚实边界**：`emit_order_a825` 只 lint，不重排任何真实字节流（我们还没有 pass 级序列）；`#154` 的效果未测；`#141` 的 A840 值一条都没抄。
- **下一步**：T2.17 `lrz_clear_a825`（先钉 §3 的 5 条真值清单，再用 `blit_emit_a825` 组合）；`#154` 运行时 A/B；`emit_order_a825` 接进 binning 握手后的 pass 组装。
- 证据：`evidence/T2-mesa-ir3-opt/apply-build.log`、`evidence/T2-upstream-a8xx-probe/probe.log`、`evidence/T2-emit-order/{mutation-emit-order.log,run_cpp_tests-full.log}`。

## 24. 2026-12-31 T2 第十八步裁决（LRZ 缓冲布局 `lrz_layout_a825`，T2.18 清 blit 的尺寸来源）

- **裁决**：T2.12 的 `lrz_emit_a825` 一直在收 caller 自己填的 `pitch/array_pitch/double_buffer_pitch/fc_offset`，本仓从没算过——这是"能发 LRZ 寄存器组但不知道发什么数"的空壳。本轮把 `fdl6_lrz_layout_init<A8XX>`（`freedreno_lrz_layout.h:118-240`）与 `fdl6_lrz_get_fc_size<A8XX>`（`:56-100`）、`fd_lrzfc_layout<A8XX>`（`freedreno_lrz.h:112-190`）、`tu_lrz.cc:134-170` 逐行转成纯函数。
- **一条自纠**：MSAA 超采样初版按直觉写（8x 当 ×4/×8），实际 Mesa `FALLTHROUGH` 是 **8x=宽×2 高×4（高上乘两次）**、4x=宽×2 高×2、2x=仅高×2。这条直接进 1 bit/block 计数，错一档就把 `fc_size` 从 0 翻成 2048，靠 `4096x4096 s8` 边界用例兜住。
- **落点**：`lrz_layout_a825.{hpp,cpp}`（`A825LrzLayoutParams/A825LrzLayout/A825LrzLayoutStatus` + 5 个常量 + `a825_lrz_block` + `a825_lrz_layout`，9 条拒绝）、`tests/pm4_a825_lrz_layout_test.cpp`（191 断言）、`tools/mutate_lrz_layout.py`（20 killable + 1 等价）、`evidence/T2-lrz-layout/`（oracle + golden + 等价扫描 + 两份日志）、`docs/T2-lrz-layout-20261231.md`。
- **验证**：13 组 golden 逐字段 + 块表逐行 + extent 边界（`1024`→`64` / `1025`→`128`）+ FC 关闭/目录追踪/base 三态 + 9 条拒绝"不写输出"；**20/20 killable KILLED**；等价变异 `M12_fc_supersample_8x` 用 `2,097,152` 点扫描（`sl 1..4 × s{1,2,4,8} × w,h 64..8192 step 64 × layers 1..8`）证明 0 分歧，写进 `fc-count-equivalence.txt`；`run_cpp_tests.py` 门控接入，全套 **58 项 PASS exit 0**。
- **变异逼出的三个测试缺口**（都是补用例）：① `4096x4096 s8`（8x 缩放错误必须能翻过 2048 上限）；② `extra_width/extra_height`（原测试全零，`M19/M20` 只靠溢出检查被杀，补 `test_extents()` 后才真杀）；③ `1024x4608 sl3`（`fc_slice_pitch` 的 256 对齐只在 slice≠2 时不被 64 字节补齐吃掉）。
- **诚实边界**：无真机无 `cffdump`；golden 与实现同源（排抄写、不排误读）；`buffer_count=2` 照抄 `CHIP>=A7XX` 分支未验证 A8XX；`clear_height>16384 ⇒ 关 LRZ` 是 Mesa 自己的保护不是我们的策略；`lrz_dir_tracking` 只当开关、不建模目录布局；**本函数尚无调用方**（T2.18 才接线）。
- **下一步**：T2.18 `tu6_clear_lrz` 的 **r2d** 路径（`tu_clear_blit.cc:607-756`）：`FD_CACHE_CLEAN` → 逐缓冲 `r2d_setup_common`/`r2d_clear_value(0)`/`r2d_coords`/`r2d_dst_buffer(Z16_UNORM, pitch=pitch*2)`/`r2d_run(CP_BLIT SCALE)`/`r2d_teardown` → `CCU_CLEAN_COLOR|CACHE_INVALIDATE|WAIT_FOR_IDLE`。**不可复用 `blit_emit_a825`**（那是 r3d/RB_RESOLVE）。
- 证据：`evidence/T2-lrz-layout/{lrz_layout_oracle.py,lrz-layout-golden.txt,fc-count-equivalence.txt,mutation-lrz-layout.log,run_cpp_tests.log}`。

## 25. 2026-12-31 固件线裁决（安卓整包解到底，GPU/iOS 两侧可吸收项与不可吸收项）

1. **`super.img` 的 LP header 布局不是 AOSP 顺序**：本包（LP 10.2，厂商 `lpmake`）四张表描述符在 header 内 80/92/104/116，
   条目尺寸 `52/24/48/64`、偏移 `0→936→1152→1296`、18 个分区名全部可打印 ⇒ 三重自洽。按 AOSP 24/36/48/60 读会得到
   `tables_size=0x641b8af3` 这种荒谬值。**GAP**：换包/换版本要重新反推，脚本已内置断言而不是硬信任。
2. **B 槽动态分区全空**（9 个分区 size=0）：本包不能用来做 A/B 动态分区对照；B 槽的 boot/uefi 等静态分区仍在（LUN4）。
3. **GPU 真值到手**：顶频 1150 MHz（bin0/bin2）、降档体 bin1 1025 MHz、11 档带 `acd-level`；**独立 GMU** `qcom,gen8-gmu`
   双窗口 0x3d37000/0x3d70000、freq 500/650 MHz、电源域 `cx/gmu_cx/gx`；SMMU `iova-width=49`、QTB `0x3de8000`、2 端口、
   三域 user/lpac/secure；微码区 `0x94e9a000` **仅 8 KiB** 且与 `zap-shader` 共用。
   ⇒ 修正两处旧假设：**（a）T3 时钟表按 1.15 GHz 顶档重写；（b）微码不是「整块普通 BO 上传」，而是搬进 8 KiB 共用区**。
   **GAP**：`NmV2Device` 上电序列仍无 GMU 步骤，也没有 8 KiB 区的映射。
4. **面板真值**：1280×2772@120 Hz、`panel-clockrate=1,110,990,000`、DSC v1.2（`version=18`）8bpp/10bpc、slice 640×12、
   2 slice/pkt、porch h42/32 v56/18；两块面板（`o10u_42_02_0a` / `o10u_36_02_0b`）时序同值。**GAP**：GOP/120 Hz 仍未对接。
5. **`vendor_ramdisk` 是 LZ4 legacy（单 magic）**，37,688,257 B → 88,758,016 B / 454 条目；`msm_kgsl.ko` **不在** ramdisk，
   只有 `governor_msm_adreno_tz.ko` 与 `Adreno822`/`Adreno825` 字符串 ⇒ 驱动模块与固件在 `vendor_dlkm_a`/`vendor_a`。
   **GAP**：EROFS 未解析（7-Zip 实测无 EROFS），`a825_*.fw`/`libGLESv2_adreno.so` 清单仍缺。
6. **不可吸收**：`flash_all*.sh`（会覆盖 A/B 两槽 uefi/boot/abl，毁 iOS 引导链）；`dtbo.img` 只是差分 overlay，GPU 全量在
   `vendor_boot` 的 dtb 里，面板只在 dtbo 里；`devinfo` 的 XML 尺寸写 0，判槽只能信 GPT。

## 26. 2026-12-31 EROFS 解开后的增量裁决（GPU 模块 / gen8 固件 / Adreno 库 / zap 真实来源）

1. **工具链**：`erofs-utils 1.9.4`（brew，lz4+lzma）。`dump.erofs` 只读查询 + `fsck.erofs --extract=DIR` 抽取；
   **`dump.erofs --path` 与 `fsck.erofs --extract` 不能合用**（实测 `Failed to extract filesystem`），单文件必须走
   `dump.erofs --cat --path=…`。本机 7-Zip 无 EROFS。
2. **`vendor_dlkm_a`**：400 个 .ko，GPU 四个（`msm_kgsl.ko` 3,225,464 B / `governor_gpubw_mon.ko` / `governor_msm_adreno_tz.ko` /
   `gpu_dump_skip_cdev.ko`）。`msm_kgsl.ko` 自述 `6.6.57-android15-8-4k`，553 个含 `gen8_` 前缀符号，
   `gen8_hwsched_*` + `gen8_gmu_hfi_probe` + `gen8_hfi_irq_handler` ⇒ **安卓走 GMU HFI + hwsched**，与我们 RB 路径不同。
3. **gen8 固件只四件**：`gen80000_sqe.fw`(111,892) / `gen80000_gmu.bin`(88,896) / `gen80000_aqe.fw`(25,340) /
   `gen80600_gmu.bin`(88,964)。**Adreno 825 用 `gen80600_gmu.bin`** 被厂商包直接证实（此前只是我们内核侧代码里的别名猜测）。
4. **`gen80000_zap.mbn` 不在 vendor_a**，在 **`odm_a:/firmware/`**（12,088 B，ELF 头 `7f454c46`，sha256 `f159b075…`）。
   ⇒ `adreno8_zap.c` 的分区来源必须改；vendor 里只有 gen7 的两份 zap（同 12,088 B 但内容不同）。
5. **Adreno 用户态库**：`egl/libGLESv2_adreno.so` 6,215,288 B（`V@0800.75.1`）、`hw/vulkan.adreno.so` 5,350,296 B、
   `libgsl.so` 2,284,152 B；`/lib64/libGLESv2_adreno.so` 是 23 B 软链，别当空文件。
6. **GAP**：① `msm_kgsl.ko` 导出符号表未解析（553 是字符串计数，含 bpf/kcfi 符号）；② zap 三种同尺寸但内容不同，
   跨代可替换性未验证；③ `system_a`/`product_a`/`mi_ext_a` 未解；④ vendor 闭源 blob **不入库**，只留 sha256 清单。

## 27. 2026-12-31 符号 / zap / 分区裁决（FW 第三轮）

| # | 发现 | 裁决 | 落到哪 |
|---|---|---|---|
| 27.1 | `msm_kgsl.ko` 真 `gen8_*` 函数 **232** 个（不是字符串计数 553）；`STT_FUNC` 2,606、`STT_OBJECT` 3,157；真正 `EXPORT_SYMBOL` 只有 6 个且无 `gen8_*` | **吸收（只读对照，不链接）**：gen8 无跨模块 ABI，无法链接其实现；符号大小顺序作为我们 `adreno8_*` 各模块"该有多少活"的参照（如 `gen8_hwsched_process_msgq` 9,504 B 对应我们 `adreno8_hfi.c` 1,079 行是合理的量级） | `tools/fw/kgsl_symtab.py`、`evidence/…/kgsl-{symbols,gen8-functions}.txt`、`FW-…md §10` |
| 27.2 | 三份 zap 同 12,088 B 但代码段 948 / 1,072 / 1,948 B；odm gen8 与旧打包件只差 **96 B，全在 hash/证书段** | **不吸收跨代**（尺寸即证据）；**同代换签名**（已执行：`fw-gpu/gen80000_zap.mbn` ← `f159b075…`，旧件留 `.k90orig-20261231`）；解析层无法分辨签名对错 ⇒ 加构建期 sha256 断言 | `tools/fw/zap_check.py`、`evidence/…/zap-compare.txt`、`FW-…md §11`、`onyx-GPU-bringup-decision-20261231.md` |
| 27.3 | `adreno8_zap.c` 走 `annibale_image_file("fw", …)` 从 md0/md1 APFS 读，**不存在 odm 分区读取路径** | **不改驱动**（改分区读取要新增整套 UFS/EROFS 栈，收益为 0）；odm 来源在构建期由 `build.sh:420` 的 `cp ../fw-gpu/* root/fw/` 解决 | 同上 §1 |
| 27.4 | GMU/HFI：`gen8_hfi_*` 一整套 + `gen8_hwsched_*` 与 `gen8_ringbuffer_submitcmd` 并存 | **保留现状**（RB 直提可出首帧，hwsched 不是首帧前置）；HFI 必须（投票/ perf 表）；`gen8_gmu_oob_set` 对应我们 `gx_power` | `onyx-GPU-bringup-decision-20261231.md` §2 |
| 27.5 | 我们 `zap` 在 `gpu_cp_init` **之后**，与 PAS「先保护再使用」语义可疑 | **暂不改次序**（无真机证据不动已通过的 17 步）；待 PAS 三条命令有日志后做单变量 A/B | 同上 §2.3 / §2.4 |
| 27.6 | `system_a` 4,519 文件 / `mi_ext_a` 76 / `odm_a` 2,005 / `product_a` 1,652，全部清单化；`system_a`+`mi_ext_a` 完整解出，`odm_a` 1,922/1,942、`product_a` 1,626/1,636 | **吸收为事实台账**：GPU 材料没有新增（`system_a` 只有 `gpuservice` 框架层；`odm_a /lib64` 无 Adreno 库）；`odm_a` 的 qdcm json 供 T3 面板对齐 | `tools/fw/erofs_walk.py`、`tools/fw/erofs_restore.py`、`evidence/…/erofs-partitions.txt`、`FW-…md §12` |
| 27.7 | `product_a` 7 个目录报 `unsupported i_format` / `bogus i_mode`，同镜像其它文件字节与签名全对 | **判定镜像坏区**（不是工具问题）；不深挖（GPU 无关），登记避免以后重复排查 | `FW-…md §12.1` |
| 27.8 | `odm_a` 20 / `product_a` 10 个失败件全是几十 MB 压缩大文件（`libarcsoft_*`、camera dlc、`/overlay/*.apk`） | **登记为工具边界**（疑 erofs-utils 1.9.4 大簇解码），需要时可换版本或单文件 `fsck --extract` 重试；GPU 相关文件无一失败 | `FW-…md §12.2` |
| 27.9 | `odm_a/etc/thermal-gl-*.conf` 33 份为加密/二进制（头 `6e8160ae…`） | **不吸收内容**（不猜解密），只登记"有 33 份温控表"；T4 长稳压测若需温控参数再回来 | `FW-…md §12.3` |

## 28. 2026-12-31 T2 第十九步裁决（r2d 缓冲清除 / `tu6_clear_lrz`，`r2d_clear_a825`）

| # | 发现 | 裁决 | 落到哪 |
|---|---|---|---|
| 28.1 | `tu6_clear_lrz` 是 A7XX+ 的 **2×r2d Z16 buffer clear**（`tu_clear_blit.cc:2461-2509`），不是 `CP_MEM_TO_REG`（§23.3 已纠错），也不是 CCU resolve | **吸收并落地**：`r2d_clear_a825` 提供 28 dword 骨架 + `buffers*28` 组合器；查 T2.10 的握手"清完再启"顺序约束 | `docs/T2.19-r2d-lrz-clear-20261231.md`、`r2d_clear_a825` |
| 28.2 | Z16 clear color 侧 **两个真值源不一致**：`tu` 发 `fui(quantize(depth,16))`（1.0→`0x3f800000`），gallium `emit_clear_color` 在 `R2D_FLOAT32` 分支发 `color->ui[i]`（1.0→`0x0000ffff`） | **取 `tu` 语义**（iOS/桌面真跑的是 Vulkan 路径），gallium 分歧登记为**待真机单变量 A/B**，不当作等价 | 同上 §4.1 |
| 28.3 | `DEST_BUFFER_PITCH` 是**字节**、单位 64 B（pack 右移 6）；`lrz_pitch` 是 **2 字节单位**（`freedreno_lrz_layout.c:13`）。**勘误**：本表初版称 `sizeof(fc1)` < 64 会截断到 0 是错的，`fd_lrzfc_layout<A8XX>::fc1` = 4096 B（T2.20 golden 实测字段值 `0x40`） | **照 Mesa 原样发**，不在模块里做对齐放大/钳位；两个调用点均无损 | 同上 §4.3（已改正） |
| 28.4 | `RB_A2D_BLT_CNTL` 与 `GRAS_A2D_BLT_CNTL`（0x8c00 / 0x8500）位布局完全相同；`tu` 与 gallium 的写入**顺序不同** | **断言两个 dword 逐位相等**（变异 M03/M04 各自独立被杀证明这条断言是活的）；顺序取 `tu` 序（纯寄存器写，无跨寄存器序约束） | 同上 §3 #2-#5、§4.4 |
| 28.5 | `FD_CACHE_CLEAN` / 收尾 flush（`CCU_CLEAN_COLOR｜CACHE_INVALIDATE｜WAIT_FOR_IDLE`）/ `RB_DBG_ECO_CNTL_blit` / `blit_wfi_quirk` 的 WFI 都是**设备级 magic/props** | **归 caller**，不进模块（与 `sync_emit`/`store_load_pred` 的边界一致）；登记为接线项，不算 GAP | 同上 §4.5、§7 |
| 28.6 | 只做了 linear buffer 目标；image/tiled/UBWC 的 `r2d_src`/`r2d_dst`/`fixup_src_format`/`is_src_yuv` 未 port | **显式收窄范围**（`tu6_clear_lrz`/`dirty_lrz_fc`/sysmem clear 全走 buffer 目标，够用）；tiled 路径登记为 T2.x 后续 | 同上 §7 |

## 29. 2026-12-31 T2 第二十步裁决（LRZ begin 链组合器 + 顺序 lint，`lrz_begin_a825`）

| # | 发现 | 裁决 | 落到哪 |
|---|---|---|---|
| 29.1 | `tu_lrz_tiling_begin` 的真实次序**不是"先清后启"**：buffer regs → [FLIP@CB_ENABLED] → [reuse: 写完 view 就 return] → [无效 view: disable+view0 return] → view → CNTL/CNTL2 → DEPTH_CLEAR → `FD_LRZ_CLEAR` → [仅 `!fast_clear`: `tu6_clear_lrz` + `dirty_lrz_fc`] | **按函数体原顺序整体转写**，不按"直觉顺序"重排；分支互斥做成 fatal lint（L2） | `lrz_begin_a825`、`docs/T2.20-…md §2-§3` |
| 29.2 | A7XX+ 把 `fc_enable`/`disable_on_wrong_dir` 搬进 `GRAS_LRZ_CNTL2`，`GRAS_LRZ_CNTL` 自身只留 `enable` 等位 | **吸收（T2.18 已落地，本步首次在链中取值校验）**：`CNTL=0x00000001`、`CNTL2=0x00000003` 进 golden | `docs/T2.20-…md §4` #29-#32 |
| 29.3 | `reuse_previous_state` 在 Mesa 是 `assert(gpu_dir_tracking)`，release 下该约束不存在 | **改成拒绝**（`InvalidArgument`），比上游更严；不属于等价变异 | `lrz_begin_a825.cpp` 前置校验、`docs/T2.20-…md §8.2` |
| 29.4 | 慢清分支（134/124/93 dword）只做了计数与 trace 断言，未做全链 golden | **显式收窄**：`dirty_lrz_fc` 41 dword 与 `clear_lrz` 28 dword 各自有 golden，但"链内拼接"未逐 dword 对拍；列为 T2.21 第一项 | `docs/T2.20-…md §8.5` |
| 29.5 | 首轮变异 M01–M04（FLIP 事件 / `CNTL.enable` / `CNTL2.fc_enable` / `BUFFER_PITCH*2`）全部存活 | **不能当等价变异**：补 37 dword 全链 golden 后 4/4 KILLED；确立"形状测试不覆盖字段值"为后续所有模块的硬要求 | `tools/mutate_lrz_begin.py`、`docs/T2.20-…md §7` |
| 29.6 | `PIPE_FORMAT_R32_UINT` 在 Mesa 里同时被判定为 `R2D_INT32`（`is_pure_integer`）与 `OUTPUT_IFMT_2D_UINT`（`is_pure_uint`） | **按上游原样发**，不"修正"；登记为真机 A/B 可选项（若 32 位 FC 清无效，这是第一嫌疑） | `docs/T2.20-…md §5`、§8.4 邻域 |
| 29.7 | `GRAS_LRZ_BUFFER_PITCH` 两个字段是 **64 字节单位**，而 `CB_CNTL.double_buffer_pitch` / `BUFFER_SLICE_PITCH` 是原始字节 | **单元转换留在调用点**，模块不猜；golden 逐 dword 钉死（`0x000b0004` / `0x0002c000` / `0x00016000`） | `docs/T2.20-…md §4` #10-#21 |

## 30. 2026-12-31 T2 第二十一步裁决（慢清分支全链 golden，T2.21）

| # | 发现 | 裁决 | 落到哪 |
|---|---|---|---|
| 30.1 | **慢清 coords 宽度是 `lrz_pitch`（2 字节元素数），不是字节 pitch**：`PITCH=lrz_pitch×2` 与 `BR.x=lrz_pitch−1` 是两把尺。首版 oracle 按字节 pitch 写成 255，实测发射器 127 | **发射器正确、oracle 错**（已改）；若按 255 清，128×256 B 的 buffer 会被按 512 B/行 写穿到相邻 buffer | `docs/T2.21-lrz-slow-chain-20261231.md §2`、`lrz_begin_oracle.cpp` |
| 30.2 | 134 / 124 / 93 三个慢清分支原先只有计数断言 | **134 补成逐 dword golden**（37+28+28+41）；124（无 dir）与 93（`fc_size==0`）仍只有计数，继续登记 | 同上 §1、§5.2 |
| 30.3 | `lrz_clear_height = lrz_height × array_layers`（`freedreno_lrz_layout.h:235`），`>16384` 整张关（`TooTallToClear`） | 1 层用例下 `clear_height == height`，故「传 height 而非 clear_height」是**等价变异**，不记缺口；多层用例才是分叉点 | 同上 §5.3 |
| 30.4 | 第二 buffer 的 `DEST_BASE = lrz_iova + buffer_size`；清同一块会让第二个 LRZ buffer 永久脏 | 用 M27（步长写 1）证明 golden 抓得住 | 同上 §3、`mutate_lrz_begin.py` |

## 31. 2026-12-31 T2 第二十二步裁决（LRZ 结束侧 + 结束链 lint，T2.22）

| # | 发现 | 裁决 | 落到哪 |
|---|---|---|---|
| 31.1 | `before_tile` 的 flip 是**双层**谓词：`CB_ENABLED{ FIRST_TILE{ FD_LRZ_FLIP } }`，外层 `CP_COND_REG_EXEC` 的长度字段必须写 **5**（内层 3 + 事件 2） | 单独成 `seq_nested_flip`（8 dword），并用 M02（长度 5→4）证明 golden 抓得住 | `docs/T2.22-lrz-end-20261231.md §1`、`mutate_lrz_end.py` |
| 31.2 | Mesa 是**先 flip、再清 `FIRST_TILE`**（`tu_lrz.cc:722-733`）。首版 lint E6 写成"flip 前必须先清"，把自己发射器的合法 trace 判成 fatal | E6 改成"flip 之后必须有一个 PredClear"（后置判定 `flip_pending`）；E6 的用例也改成 `Buffer,Flip,View`（无 PredClear）才应报 | 同上 §1.2、§4 |
| 31.3 | `tiling_end` 的分支不是"要不要清"，而是"要不要写 buffer 寄存器"：`fast_clear \|\| gpu_dir_tracking` 为真才发 17 dword CRB，否则只写 `CNTL{enable=0}` 4 + flush 2 | 8 个分支各自给计数；其中 **fc-only（fast 开、dir 关）= 17+4+2 = 23** 必须有独立 golden，因为只靠计数会被"该发不发 / 不该发却发"互相抵消 | 同上 §2、§5（M09 首轮存活） |
| 31.4 | 首轮变异 `M09_writes_state_ignores_fast_clear` 与 `M18_view_mip_not_validated` **存活** | 二者都是**真实覆盖缺口**（不是等价变异）：补 fc-only golden + `base_mip_level=0x10` 双路径拒绝用例后 2/2 KILLED | 同上 §5 |
| 31.5 | 变异脚本"每条用例都重编 7 个 TU"要 ~7 s/条，29 条 >3 分钟 | 改成 **依赖 TU 与测试 TU 只编一次、每条只重编被测 TU + 链接**，29 条降到 **~60 s**；`-I td` 仍保证变异头遮蔽真头 | `tools/mutate_lrz_end.py` |
| 31.6 | `lrz_track_quirk` 为真时 `tu6_write_lrz_reg` 会把每个 `GRAS_LRZ_*` 写改成 `CP_REG_WRITE(TRACK_LRZ)`；本仓一律 pkt4 | 等价于假设 quirk = false，**未验证**；登记为诚实边界，不硬猜 | `docs/T2.22-…md §6.1`、`lrz_end_a825.hpp` 头注 |
| 31.7 | oracle 里 `GRAS_LRZ_BUFFER_BASE(A8XX, .qword=…)` 展开为 `(reg), {.reg=0}` **两个元素** | 必须 `fd_reg_pair base[2] = {GRAS_LRZ_BUFFER_BASE(...)};` 再取 `base[0].reg/value`；否则编译不过或取到第二个元素 | `evidence/T2-lrz-end/lrz_end_oracle.cpp` |
| 31.8 | 事件/reg 写入不能落到 T2.21 oracle 里那个全局 `g_out`（会被 dirty-fc 段吃掉） | end oracle 自带 `chain_pkt4/pkt7/event7` 与 `dump()`，每个数组独立 `clear()` | 同上 |

## 32. 2026-12-31 T2 第二十三步裁决（`tu_lrz_before_sysmem_br` 首帧 errata 绕过，T2.23）

| # | 发现 | 裁决 | 落到哪 |
|---|---|---|---|
| 32.1 | `fd_lrzfc_layout<A8XX>` 真实尺寸 **32584**，旧常量 **32576** 少 8 字节：内层匿名 struct 里 `enum dir_track`(4)+`pad[47]`=51，后接 `uint32_t gras_lrz_depth_view` 需 4 字节对齐 → 补 1 字节 → 单槽 1028（非 1024）；`PACKED` 不 pack 嵌套类型，于是 `metadata` union 取 4104 而非 4096 | 改 `kA825LrzFcLayoutBytes=32584` + 新增 7 个 `kA825LrzFcOffset*`；`lrz_layout_test` 12 处 `total` 同步 +8。**这是上游一致性偏差，不是风格问题**：少算 8 字节会让 `wrdisbuf`/`compmaskidx` 落进 ubo/ibo 地址 | `docs/T2.23-…md §3`、`lrz_layout_a825.hpp`、`tests/pm4_a825_lrz_layout_test.cpp` |
| 32.2 | A8XX 上游**没有** `static_assert` 钉布局，A7XX 有（`sizeof==0x1800`、`fc2@0x1000`） | 用「同构复刻 + A7XX 自证」：把方法套到 A7XX 上必须精确复现那两条 assert，clang/g++ 双编译器一致后，A8XX 数字才可用；该自证固化进测试的 `replica::fd_lrzfc_layout<7>` static_assert | `tests/pm4_a825_lrz_sysmem_br_test.cpp`、`evidence/T2-sysmem-br/fc_layout_offsets_a7xx_proof.cpp` |
| 32.3 | `CP_COND_EXEC`(68) 的 6 dword 载荷**xml 里没有字段定义**（`adreno_pm4.xml` 只给 opcode） | 按 Mesa 字节复刻 `(br_cur_buffer, br_cur_buffer, 2, if_dwords+1)`，**不声称**知道第 3/4 dword 与 `REF=2` 的语义，登记为诚实边界 | `lrz_sysmem_br_a825.hpp` 头注、`docs/T2.23-…md §7.1` |
| 32.4 | reuse 分支**不 flip**（flip 由 `sysmem_begin` 配对，BR 再翻会多翻一格），与 `before_tile` 的 flip 语义相反 | 分支各自建模，`reuse` 只走 errata 序列；lint F6 只判「flip 之后还有东西」，**不再**把「flip 无清值」当错（非快清镜像本来就不写清值） | `src/lrz_sysmem_br_a825.cpp`、§32.5 |
| 32.5 | 首版 lint「flip 必须有 depth clear」把自己发射器的**合法** trace（`fast_clear=false`）判成 fatal | F6 改语义为 `FlipNotTerminal`：flip 之后只允许 `DepthClear`（再往后即 fatal）；并补「flip 无清值必须 PASS」的正例 | `tests/pm4_a825_lrz_sysmem_br_test.cpp`（lint 段） |
| 32.6 | `emit_a825_lrz_event` 的白名单没收 `CacheClean`，reuse 分支一进去就 `InvalidArgument` 静默退 23 dword | 白名单加 `A825LrzEvent::CacheClean`；`A825LrzEvent` 早已有该枚举但发射器不放行——**枚举存在 ≠ 路径可用** | `src/lrz_emit_a825.cpp:132-138` |
| 32.7 | 变异脚本的 `-I td` 放在真 include 之后，**变异头根本没生效**（首轮 14 个 header 变异全存活） | `flags(td)` 把 `-I td` 放最前；header 变异写进镜像 `td/pm4_a825/...` 影子树，跑完 `unlink` 还原；同时补「dword 常量字面 pin」的 static_assert（这些常量一变，计数与发射同步变，只有字面 pin 抓得住） | `tools/mutate_lrz_sysmem_br.py` |
| 32.8 | `M34_view_mip_unchecked` 存活 | **等价变异**（不是覆盖缺口）：`emit_a825_lrz_view_info()` 内部 `view_fields_fit()` 再查同一字段（`src/lrz_emit_a825.cpp:18-21`），手工编该变异体仍 122/122 PASS。记入脚本 `EQUIVALENT` 表并输出证明文本 | 同上、`evidence/T2-sysmem-br/mutations.txt` |
| 32.9 | `A825LrzBrFinding::FlipWithoutDepthClear` 是**计划相关**的，lint 拿不到 plan 就无法判 | 该枚举项删除，改为 `FlipNotTerminal`；`GRAS_LRZ_DEPTH_CLEAR` 字段名是 `.gras_lrz_depth_clear`（不是 `.depth`） | `lrz_sysmem_br_a825.hpp` |

---

## 33. 2026-12-31 目标版本切换裁决（iOS 26.6.2 `23G90` → iOS 27.2 `24B119`）

触发：归档头把目标写成 `iOS 26.6.2 23G90 / XNU 12377.121.6`，且把真机 `[NM-V2]`/`FENCE-DONE` 当作「阶段 5（S5）已验证」。
裁决依据 [`TARGET.md`](TARGET.md) §3 三档（V/B/X），明细见 [`iOS-27.2-24B119-audit-20261231.md`](iOS-27.2-24B119-audit-20261231.md)。

| # | 发现 | 裁决 | 落到哪 |
|---|---|---|---|
| 33.1 | `evidence/` 里 18 份文件提到 `23G90`，**0 份**提到 `24B119`，**0 份**出现 `Darwin Kernel Version 26.x/27.x`；所有真机内核串均为 `Darwin 25.6.0 … xnu-12377.121.6` | 所有「真机通过」在目标侧一律降级为「未验证」；本仓**不存在** 24B119 的运行证据，这不需要讨论 | `docs/TARGET.md` §2、审计 §2 取证命令 |
| 33.2 | `[NM-V2]`/`FENCE-DONE` 被当作 S5 实证，但 S6 行自述真机走的是 K90 `annibalemetal.m` + 内核 `adreno8`「**不是 S3–S5 原生链**」 | **双重不成立**：①版本不对（B/X）；②链路不对（X，决定性）——`cpp/pm4-a825` 一行代码都没参与那次提交。S5 行拆成 **S5-a 发射器（V 档 🟢）** 与 **S5-b 上真机（🔴 未开始）** | `docs/STATUS.md` §0 第 2 条 + §1.1 S5/S5-b 行 |
| 33.3 | S5 的验收判据此前是「真机出现过 FENCE-DONE」，**没有定义过「谁来发 IB」** | 目标侧判据固化为 5 条（24B119 系统卷 + 由 `cpp/pm4-a825` 发射 + 内核接受 + 一帧完成可复现 ≥10 次 + 像素有变化），缺一不算 | `docs/TARGET.md` §5 |
| 33.4 | 内核 `12377.121.6` 与 `24B119` 被写成同一件事（另一仓 `onyx-ios26/docs/progress/2026-12-31-reference-…md:4` 写「当前 iOS 27.2/24B119（XNU 12377.121.6）」） | 拆成两条版本轴：**内核源码基线**（12377.121.6，与参考项目 `defixoff/hakios-onyx-27.2` 的 `kernel/UPSTREAM` 一致）≠ **用户态/系统卷版本**（24B119）。24B119 的内核标签必须从该 build 的 kernelcache 读，不许沿用 | `docs/TARGET.md` §1、`docs/TRUTH.md`「目标/基线/内核基线」三行 |
| 33.5 | T2.1–T2.23 是否因换目标而失效 | **不失效（V 档）**：全部对齐 Mesa pin `85fda3b` 的 FD825 路径 + A825 生成寄存器头，验证的是「我们的发射器与 Mesa 逐 dword 一致」，与哪个 iOS 用户态无关。62 项门控/变异/寄存器对撞继续有效 | 审计 §3.3 |
| 33.6 | T0（安卓侧只读取证）、固件线（FW1–FW3）、寄存器对撞 | **V 档，不受影响**：采的是 QCOM 熔丝 / DTB / 安卓分区，与 iOS 无关 | 审计 §3.1、§3.3 |
| 33.7 | T1（AIR→IR3）证明的是「26.6.2 的 AIR 我们能编」 | **V 档保留，但补一条待验**：27.2 可能换 AIR 版本，117/516 指令数届时会变；登记 `TARGET.md` G-2（24B119 的 Metal/框架版本） | `docs/TARGET.md` §4 |
| 33.8 | 本仓「真机验收 9/9 → 实际 0/9」列里引用的 `diag35/36g/45a/50/56` | 全部是 23G90 基线；该列语义改为「基线验收 9/9、目标验收 **0/9**」 | `docs/BENCHMARKS.md` §4、审计 §3.7 |
| 33.9 | `evidence/**`、`docs/T0/T1/T2*.md` 里遍布 `23G90` 口径 | **不改这些文件**：它们是原始取证/对拍记录，改即篡改证据。版本判定由 `docs/TARGET.md` + 审计报告统一覆盖，引用处加限定 | 审计 §5「没有改」段 |
| 33.10 | 目标侧落地顺序未定义，容易被「先把发射器写完再说」带偏 | 定 6 步依赖链 A1→A6，**A3（旧 K90 通路在 24B119 复现）是分水岭**：A3 之前任何 24B119 的 GPU 结论都是猜 | 审计 §4、`docs/TARGET.md` §4 G-1..G-4 |

| 33.11 | 24B119 的内核标签此前「待取证」 | **已取证并证伪旧配对**：`24B119` = `Darwin 27.2.0 / xnu-13432.42.3~28`（kernelcache 一手），`12377` 属 Darwin 25；24A446(27.0.1)=`xnu-13432.2.10~2` 作为第二点验证「27 线 = 13432」 | [`evidence/A1-24B119/kernel-version-truth.txt`](../evidence/A1-24B119/kernel-version-truth.txt)、`docs/TRUTH.md` |
| 33.12 | 24B119 用户态 AIR 只有 `air64_v29-apple-ios27.2.0`（DSC 65 处，无 v28） | **已实测通过**：用 T1 的 `ir3_compiler` 编两侧同一函数 `convert_rgb8_to_rgba8_texture`，26.6.2 与 24B119 都是 896 B / 117 指令，IR3 文本 186 行除指针外一致 ⇒ v28→v29 不改变此函数结果。仍只测了 1 个函数，SwiftUI/SceneKit/ImageIO 三类未测 | `evidence/A1-24B119/userland-truth.txt` §4 |
| 33.13 | 24B119 系统卷 AEA 加密 | **已解**：`KEY=$(ipsw fw aea X.dmg.aea -k)` + `/usr/bin/aea decrypt -key-value $KEY`，SystemOS/FileSystem 全部解出并挂载；不需要自写密码学代码 | `evidence/A1-24B119/userland-truth.txt` §1 |
| 33.14 | 真 27.2 内核源码是 `xnu-13432`，本仓/参考仓都用 `12377` 源码 | 明确记为**混合构建**（Darwin 25 内核 + Darwin 27 用户态）；是否把内核切到 `13432` 是独立决策，登记 `TARGET.md` G-5 | `TARGET.md` §1/§4 |
| 33.15 | 用户视角「24B119 用户态拿不到」 | **不成立**：iPhone18,3 的 24B119 整包已在本机，SystemOS/FileSystem 均已解密挂载（`SystemVersion = 27.2 / 24B119` 一手确认）。A2 的真实剩余工作是把用户态做成可启动根（`inj26.sh` → `root26-darwin.sh` → boot_b），不是再去找包 | `evidence/A1-24B119/userland-truth.txt`、`docs/TARGET.md` §5 |
| 33.16 | 24B119 的 root 镜像与库已产，但系统镜像/内核未跟到 24B119 | 已产：31 个 arm64e 库、`root26-darwin.apfs`（20,570,112 B）、`flashboot.apfs`（4 MiB）、`jobs26`（589）。缺口：① 系统镜像仍缺（`mkimage26.py` 需从 24B119 rootfs 挑文件）；② `HakiosMetal` 是 26.6.2 时代二进制（23 MB，未经 24B119 Metal 383.1.2 验证）；③ 内核仍是 12377 混合构建（G-5 未拍板）；④ AppOS/ExclaveOS cryptex 未解，Safari 系 daemon 无程序 | `evidence/A2-24B119/root-build.txt` |
| 33.17 | 24B119 系统镜像已产，但**没有任何一张 24B119 的着色器在 Adreno 825 上跑过**，且 FIPS 自检值仍是 23G90 的 | 已产：1,878,600 blocks / 7.17 GiB（`--metal`，砍 13 处 ML/语音/地图/扩展宿主资源以塞进 `SYSTEM_END` 7.79 GiB）、`system27.2-24B119.sparse.img` 7.67 GB。风险：① `fips26.py` 的 STORED/COMPUTED 属 23G90，24B119 首启若跑 cc_fips_test 会停；② HakiosMetal 仍是 26.6.2 二进制；③ App cryptex 未进镜像 | `evidence/A2-24B119/system-image.txt` |

| 33.18 | A2 第 4 步此前只有「未做」：24B119 的 `boot_b` 没打过、`ios` 分区里还是旧系统、手机上跑的是参考线 v5 | **已做打包+刷写+起机，但无验收证据**：`out-24b119/boot_b-24b119-avb.img`（label `ios-onyx-24b119-v1`，sha256 `87e6921c…`，结构逐字段复核：IOSHBOOT 头/resident/payload 三段 FNV 全 OK，kernel `19189a85…`、ramdisk `987f9cb3…`、cmdline 504 字符 ≤ 607 门限）；`fastboot flash ios` 24B119 稀疏包 10 包 / 189.4 s，`flash boot_b` 2.5 s，`current-slot b`，已 reboot。**未取屏幕/内核日志**（payload 无 `--usb`，菜单期不枚举 USB，三次 USB 枚举为空不能判成败），S5-b 仍 🔴。另一个事实：刷前手机上是参考线 `ref-onyx-27.2-drivers-v5-topodbg`，其 v3/v4/v5 全部在 `jumping to 8c35864a8` 之后无内核日志 ⇒ 参考内核早期挂死，本轮因此**只换用户态、不换内核**（单变量） | [`evidence/A2-24B119/boot-image.txt`](../evidence/A2-24B119/boot-image.txt) |

| 33.19 | 24B119 起机「黑屏」的真实层级此前未定：既可能内核进不去，也可能显示/GPU 没起 | **已分两层拆开、并各自给出证据与处置**：① **内核层**：v8 loader 写的 `cluster-type`（onyx `soc.dtsi` `small-cores=0x7f` ⇒ 7 核全 `'E'`）被 `ml_topology_init` 真读，内核在建 current_thread 之前吃数据异常（`esr=0x96000005 far=0x1a0 pc=_sleh_synchronous+0x224`），一行日志后 50 s HUNG；换 v7 loader 同一内核即起。② **用户态层**：v2 起机拿到 151,065 B 内核日志、launchd `Darwin Bootstrapper Version 7.0.0 / libxpc_executables-3298.42.1~13`、14 个 boot task、GPU/触摸/显示/Wi-Fi/蓝牙/相机/调制解调器全上电、`ramfs-flash` 提交 762 代、stackshot 成功，**死在 `fipspost_post_integrity: -74`（MAC generated `A9D4D65E…` vs In variable `85E15D1B…`）→ `FIPS_POST failed!` → `panic(cc_fips_test[13] exited)`**。⇒ 黑屏是 FIPS 挡用户态，不是显示链。处置：`fips26.py` 用 24B119 实测值重跑（唯一命中 `dyld_shared_cache_arm64e.21`，仅 2 页变化），重打 `system27.2-fips.apfs`；loader v9 去掉 `cluster-type`（另 3 条用户态属性保留）作二分。**仍未进桌面，S5-b 仍 🔴** | [`evidence/A2-24B119/boot-log-v2.md`](../evidence/A2-24B119/boot-log-v2.md) |

| 33.20 | FIPS 修好后「再起一次机就该进桌面」这个预期此前未验 | **本轮实测否掉了它，而且失败点比内核更早**：把去掉 `cluster-type` 的 loader v9 打成 `boot_b-24b119-v3-avb.img`（`30ba8b2c…`）后，用 **root `dd` 直写** `boot_b` 整分区（读回 sha 一致）→ 手机重启 → 屏上 **`Failed to Find an Operating System!`**，菜单与 Android 都进不去。这是 ABL 层的报错 ⇒ 与 FIPS、`cluster-type`、系统卷全部无关。镜像自检三项（`IOSHBOOT` 头 FNV / resident / payload `XNUP`）对 v1/v2/v3 全 OK，`AVBf` 三者同在 `0x5ffffc0`（距分区尾 0）⇒ 镜像本身无硬伤。已回滚：`set_active a` + `fastboot flash boot_b boot_b-before-24b119.img`（`bc1554c1…`）+ 手机重启，Android 恢复。两个嫌疑未分离：① v9 loader 本体；② `dd` 写入路径（v1/v2 均走 `fastboot flash`）。**ios 分区的 7 块 FIPS 补丁仍在、但从未被验证过**；S5-b 仍 🔴 | [`evidence/A2-24B119/boot-b-v3-attempt-and-rollback.md`](../evidence/A2-24B119/boot-b-v3-attempt-and-rollback.md) |
