# UniXNU/NativeMetal 深度逆向 + 红米 Turbo 4 Pro (Adreno 825) 适配方案

> 分析基线：`https://github.com/UniXNU/NativeMetal`，`main` HEAD `19d7e705ad716b3659908a7bc2eb7536de0b65e0`（2026-12-27 21:16:55Z），204 文件 / 19 MiB，BSD-2-Clause-Patent。
> 本地源码：`/tmp/k90_analysis/NativeMetal`（本次实克隆并逐层核对）。
> 目标机：`Redmi Turbo 4 Pro`（`onyx` / SM8735 / `gpu_model=Adreno825` / `qcom,chipid=0x44030000` / base `0x3d00000` / IRQ `332+112`），目标系统 `iPhone18,2 / iOS 26.6.2 (23G90) / V54AP / t8150`。
> 配套证据：`evidence/Turbo4Pro/dtb/live-merged.dts:1206-1275`、`sysfs/kgsl-3d0.txt`、`firmware/gen80000_*`；K90 对照 `/tmp/k90_analysis/repos/kernel`、`/tmp/k90_analysis/repos/userland`。

---

## 0. 一句话结论（先给答案）

**NativeMetal 不能直接替换到 Turbo 4 Pro，必须「分层融合」。**

- 它是 **Adreno 740/750（gen7 / a7xx）**、**macOS 27.3 / iOS 27**、**UniXNU `AGXAccelerator` tunnel** 绑定的原生 Metal 驱动；源码芯片白名单只有 `0x43050a01`（740）与 `0x43051401`（750），**`0x44030000`（825）会被直接拒绝**。核心源码 `a740/A740` 出现 1,357 次，`825` 出现 0 次。
- 它的 **AIR→NIR→IR3 编译器、Metal 执行计划器、零指针 ABI 契约、自动分段 IB 写入器、缓存与测试框架** 是当前最值得引入的资产；而 **PM4 发射器/GMEM/UBWC/静态寄存器表/内核后端** 必须按 Adreno 825（gen8 / a8xx，4 CCU / 2 slice）重建。
- K90 v0.3.9 已有一套能在 **iOS 26.6.2 / Adreno 830（gen8）** 跑通的 gen8 内核驱动 `bsd/dev/adreno8/` 与 Metal 前端 `annibalemetal.m`。因此最优路线是：**保留 K90 的 gen8 内核侧 + 参照 K90 的 iOS 26 Metal 前端注册方式，引入 NativeMetal 的编译器/计划器/契约层，新建 a8xx PM4 发射器**，而不是用 NativeMetal 的 a740 发射器覆盖 K90 的 a8xx 内核。

---

## 1. 官方仓库基线与源码全景

### 1.1 仓库身份（GitHub API 实证）

| 项 | 值 |
|---|---|
| 仓库 | `UniXNU/NativeMetal`（`main`） |
| HEAD | `19d7e705ad716b3659908a7bc2eb7536de0b65e0`，2026-12-27T21:16:55Z |
| 描述 | `Standalone native Metal to Adreno 740 GPU driver (AIR -> NIR -> IR3, PM4, macOS Metal bundle)` |
| README 口径 | `Mainline native Metal -> Adreno 740/750 GPU driver for UniXNU on macOS 27 and iOS/iPadOS 27, with zero metal2vulkan, Vulkan/Turnip, or libLLVM dependency` |
| 许可 | BSD-2-Clause-Patent（`LICENSE`、`Cargo.toml`） |
| Mesa 锁定 | `85fda3b36405bcaea8bffc64aa4f2651dc90770d`（`manifests/mesa_pin.json`，生成头 bit-exact 校验） |
| 硬件验证机 | `sheng`（Xiaomi Pad 6S Pro，SM8550 / Adreno 740 `0x43050a01`），macOS 27.3 `26C5035r` |

### 1.2 七层管线与源码规模

`README.md` 给出的主链：
`objc/NativeAdrenoMetalV2 → cpp/air-to-nir → rust/metal-plan → cpp/pm4-a740 → rust/backend-xnu-adreno → UniXNU/Adreno740`

| 层 | 目录 | 关键文件与规模 | 职责 |
|---|---|---|---|
| L1 Metal 前端 | `objc/NativeAdrenoMetalV2/` | `NativeAdrenoMetalV2.mm` **54,879 行 / 2.75 MB**、`NativeMetalV2FFI.h` 78 KB、`NativeMetalPsoCache.hpp` 35 KB、`RustPacBoundary.c` 3.7 KB | `IOGPUMetalDevice` 子类 bundle、命令编码、ResourceLease/FenceToken、arm64e PAC 边界 |
| L2 FFI | `rust/native-metal-v2-ffi/src/lib.rs` | **23,596 行 / 926 KB** | ObjC++ ↔ Rust 无指针契约接口 |
| L3 AIR 编译器 | `cpp/air-to-nir/` | `air_to_nir.cpp` **16,276 行 / 890 KB**、`ir3_pipeline.cpp` 661 KB、`air_to_nir_cabi.cpp` 150 KB、`bitcode_reader.cpp` 102 KB、`air_cache.cpp` 62 KB | 自包含 LLVM Bitcode 读取（零 libLLVM）→ Apple AIR 2.4–2.9 → Mesa NIR → IR3；SHA-256 原子管线缓存 |
| L4 编译器垫片 | `cpp/compiler-shim/` | `compiler_shim.cpp` 19 KB | Mesa `AIR→SPIR-V→NIR→IR3` 的薄 C ABI（备用路径） |
| L5 执行计划器 | `rust/metal-plan/` | `batch_builder.rs` **13,364 行 / 591 KB**、`lib.rs` 279 KB、`resource.rs` 94 KB、`layout.rs` 72 KB、`sync.rs` 56 KB | 平台无关的资源布局、GMEM/UBWC 资格、同步与 `NmCommandBatch` 生成 |
| L6 PM4 发射器 | `cpp/pm4-a740/` | `emitter.cpp` **12,064 行 / 715 KB**、`gmem_a740.cpp` 184 KB、`ib_writer.cpp` 133 KB、`descriptors_a740.cpp` 64 KB、`sysmem_3d.cpp` 256 KB、`ubwc_a740.cpp` 37 KB、Mesa XML 与生成头 | 只读消费 `NmCommandBatch`，自动分段 `IbWriter`，输出 PM4 命令流与 `.rd` 捕获 |
| L7 内核后端/契约 | `rust/backend-xnu-adreno/`、`rust/backend-linux-msm/`、`schema/` | `backend-xnu-adreno/src/lib.rs` **8,734 行 / 386 KB**、`transport.rs` 104 KB、`abi.rs` 20 KB；`schema/include/native_metal/*.h` | `NativeAdrenoABI` v2（21 methods）、`AGXAccelerator(0x4147)` tunnel、Linux MSM DRM ioctl 后端、跨语言 ABI schema |
| 辅助 | `linux-busybox/`、`tools/`、`manifests/` | initramfs + mainline Linux 7.3.4 硬件实验床、`nm-gpubench`、`run_cpp_tests.py`、`xnu_mesa_audit.json` | 真机 bring-up、离线 RPC 测试、KB/ABI 审计 |

### 1.3 关键架构不变量（值得直接吸收）

1. **零 Vulkan / Turnip / `metal2vulkan` / `libLLVM` 运行时依赖**：`bitcode_reader.cpp` 自实现 LLVM Bitstream/Bitcode 解析（AIR 2.4–2.9，FP16 保真）。
2. **ABI 契约化**：`schema/` 固定 `command_batch` / `resource_contract` / `fence_contract` / `rpc_protocol`，C/Rust 两侧布局测试，PM4 层只读消费不可变 blob（零裸指针、零资源所有权）。
3. **自动分段 IB**：`IbWriter` 只在合法 pass 边界切分，超限返回 `NM_EMIT_ERR_UNSPLITTABLE_PASS`，避免命令流截断。
4. **原子管线缓存**：key 含 `chip_id + compiler rev + AIR bitcode SHA-256 + semantic flags + FCs/linked funcs/VFTs`，分片目录 + 128B 头 + SHA-256 认证 + `F_FULLFSYNC` + 原子 rename。
5. **iOS 26 实测口径对照**：`cpp/air-to-nir/README.md` 的 macOS 27.3 语料审计为 15,638 入口 shader / 72.6% PASS / 核心桌面框架 531/531 缓存命中；**这是 macOS 27.3 的数据，不等于 iOS 26.6.2 的通过率**，不可直接搬用为 Turbo 验收指标。

---

## 2. 芯片绑定硬证据：为什么不能直接替换

| 绑定点 | NativeMetal 源码实证 | Turbo 4 Pro 真值 | 结论 |
|---|---|---|---|
| 芯片白名单 | `schema/rust/src/resource.rs:8-10`：`is_supported_adreno_chip` 只接受 `0x43050a01` / `0x43051401` | `0x44030000`（FD825 / gen8） | **硬拒绝**，必须扩表并生成 a8xx 常量 |
| 芯片标识密度 | 核心源码 `a740/A740` 1,357 次，`825` 0 次，`a8xx` 仅 2 次（XML 注册表） | gen8 / a8xx | 不是「改几个宏」，是整层硬件模型 |
| GMEM | `resource_contract.h:16-17` `GMEM_BASE=0x1000000`、`GMEM_BYTES=3145728`(3 MiB)；`layout.rs:13-14` 740 usable `0x2F4000`(3 MiB−48KiB CCU)、750 `0x2AC000`；tile align `96×32`、max `2016×2032` | FD825 4 CCU/2 slice，GMEM 外部参考 **2 MiB**（待 XNU 寄存器裁定，见 §1.2 纠错） | GMEM 容量/基址/CCU 分区/tile 上限全部不同 |
| UBWC / 扫描输出 | `resource_contract.h:23-30` UBWC 4.0、swizzle 6、highest_bank_bit 16；GOP 锁 `3048×2032@120Hz`、stride 12192、total 24,774,144 B | 面板 `1280×2772@120Hz` VIDEO DSC slice 640×12、`fb_base=0xFC800000` | GOP 契约与面板完全不符，扫描输出需重建 |
| PM4 静态寄存器 | `cpp/pm4-a740/src/ib_writer.cpp:2405` `RB_CCU_CNTL(A7XX,...)`、`UCHE_CACHE_WAYS(A7XX,...)`、`PC_MODE_CNTL(A7XX,...)` 等 gen7 寄存器表 | `compatible="qcom,adreno-gpu-gen8-6-0"`、`qcom,chipid=0x44030000`、IRQ `332/112`、11 档 264–1150 MHz | 必须按 Mesa `a8xx.xml` 重建整套静态表 |
| Mesa 寄存器头 | `cpp/pm4-a740/third_party/mesa-registers/generated/` 只有 `a6xx*.xml.h`、`a7xx*.xml.h`、`adreno_*.xml.h`；`xml/adreno/` 虽有 `a8xx_descriptors.xml`/`a8xx_enums.xml`/`a8xx_perfcntrs.xml`，**没有 `a8xx.xml` 与生成头** | 需要 gen8 完整寄存器定义 | 需从上游 Mesa 取 `a8xx.xml` 并跑 `xml/gen_header.py` 生成头 |
| 内核后端 | `rust/backend-xnu-adreno/src/transport.rs:2,39`：`AGXAccelerator` open type `0x4147`、tunnel magic `0x4E544E4C`、selector 0..256 探测；`abi.rs` 21 methods（含 Method 21 `SubmitManifestFlex`） | K90 `AnnibaleGPU` 服务（MSM-shaped `IOConnectCallStructMethod`，`kMsmGemNew=0x42` / `kMsmGemInfo=0x43` / `kDrmGemClose=0x09`） | 后端协议不同，须写传输适配或新建 `NativeAdreno825` 内核服务 |
| Metal 前端与系统版本 | `objc/NativeAdrenoMetalV2/NativeAdrenoMetalV2.mm:1853-1857` 依赖 macOS `+[IOGPUMetalDevice registerAcceleratorService:]`；多处 `macOS 27` SPI；README 目标 macOS 27 / iOS 27 | K90 `annibalemetal.m` 实测 iOS 26.6.2 / Metal 306.6.4 用 `_MTLDevice` 子类 + `initWithAcceleratorPort:` + `class_addProtocol(MTLDeviceSPI)` | 前端注册路径不同，不能原样加载 |

---

## 3. 与 K90 v0.3.9 GPU 栈逐层对照

| 层 | K90 v0.3.9（已跑通 iOS 26.6.2 + Adreno 830） | UniXNU/NativeMetal（已跑通 macOS 27.3 + Adreno 740） | 融合决策 |
|---|---|---|---|
| 内核 GPU 驱动 | `bsd/dev/adreno8/` 31 文件（stage 1~23：GMU/HFI/SMMU/ZAP/RPMH/上下文/时钟），`adreno8_gpu.c:481` 写 830 的 12 MiB GMEM / `0x04000000` | 不在本仓库；依赖外部 `UniXNU/Adreno740` 内核（`NativeAdrenoABI.h` v2、21 methods） | **保留 K90 并重写为 825 真值**（4 CCU/2 slice、GMEM 待寄存器裁定、IRQ 332/112、11 档 OPP、Turbo gen80000 固件） |
| IOKit 服务 | `AnnibaleGPU`（MSM-shaped 方法） | `AGXAccelerator` 0x4147 tunnel | **保留 `AnnibaleGPU`**，传输层参考 `rust/backend-linux-msm` 的 MSM GEM 语义做适配 |
| Metal 前端 | `tools/userland-driver/annibalemetal.m`（57 KB）+ 40 个 `.inc`（~700 KB），`_MTLDevice` 子类、`initWithAcceleratorPort:`、`MTLDeviceSPI` 运行时声明、dlopen `/annibale/lib/libannibaleair.dylib` | `objc/NativeAdrenoMetalV2/NativeAdrenoMetalV2.mm`（2.75 MB / 54,879 行），`IOGPUMetalDevice` 子类、macOS 27 SPI、Rust FFI | **以 K90 前端骨架为 iOS 26 底座**，吸收 NativeMetal 的 `ResourceLease` / `FenceToken` / `NativeMetalPsoCache` / `RustPacBoundary.c` 设计 |
| AIR 编译器 | `tools/mesa/air/`（C 版）+ `/annibale/lib/libannibaleair.dylib`；`tools/mesa/rebase-26/0000a-air-metal.patch` | `cpp/air-to-nir/`（C++20 自包含 bitcode 读取 + NIR + IR3 + 原子缓存） | **优先引入 NativeMetal 的 `cpp/air-to-nir`**，但 IR3 目标 chip_id 必须换成 825 并在 iOS 26 语料重测 |
| 执行规划 | `annibalemetal_*_commandbuffer*.inc` / `_texture_layout.inc` 内嵌逻辑 | `rust/metal-plan/`（独立 crate，布局/同步/GMEM/UBWC 解耦） | **引入 `rust/metal-plan`** 作为规划层，替换内嵌启发式 |
| PM4 发射 | 由 Mesa 驱动/用户态 Meson 链生成 | `cpp/pm4-a740/`（自研发射器，a740 专用） | **复用 `IbWriter` 分段/契约/测试框架，新建 `cpp/pm4-a825`**（不能直接编译 a740 发射器） |
| 构建链 | `tools/mk-mesa.sh`、`tools/k90auto/setup-mesa-arm64e.py`、`build-air.py`；Docker `hackios-dev` | Cargo workspace（edition 2024）+ Python 测试脚本 + `tools/rust_arm64e_pac.cpp` | 并入 K90 构建链，Mesa pin 与 K90 `tools/mesa` 对齐后统一 |

---

## 4. 四级适配矩阵（逐组件结论）

| 组件 | 等级 | 动作 | 依据 |
|---|---|---|---|
| `cpp/air-to-nir/`（bitcode_reader / air_to_nir / air_cache / C ABI） | **A 直接复用（换 chip_id）** | 编译进 iOS 26 arm64e 用户态；`ir3_pipeline.cpp` 的 `0x43050a01` 换 `0x44030000`，缓存 key 的 chip_id 随之更新 | 编译器前端与 OS 无关；零 libLLVM 依赖适合 iOS 26 |
| `schema/`（command_batch / fence / resource / rpc） | **A 复用契约，改常量** | 新增 `ADRENO825_CHIP_ID=0x44030000`、825 GMEM/UBWC/GOP 常量；`is_supported_adreno_chip` 扩表 | `schema/rust/src/resource.rs:8-10` |
| `rust/metal-plan/`（规划、同步、资源生命周期） | **B 参数化移植** | 替换 `layout.rs` 的 740/750 GMEM/UBWC/tile 常量为 825 实测常量；GOP 3048×2032 → 1280×2772 | `layout.rs:11-50` |
| `cpp/pm4-a740/include/pm4_a740/ib_writer.hpp`、`src/ib_writer.cpp` 的分段/契约框架 | **B 抽离复用** | 保留 `SegmentedBatch` / `NM_EMIT_ERR_UNSPLITTABLE_PASS` / `.rd` 输出；删除 `ib_writer.cpp:2405` 起的 `A7XX` 静态寄存器表 | `cpp/pm4-a740/README.md`、`:2405` |
| `objc/NativeAdrenoMetalV2/` 的 PSO 缓存、ResourceLease/FenceToken、PAC 边界 | **B 抽取思想/模块** | 移植到 K90 `annibalemetal.m` 的 `_MTLDevice` 子类；不采用 `IOGPUMetalDevice` 注册路径 | `annibalemetal.m:1-60` 实测 vs `NativeAdrenoMetalV2.mm:1853` |
| `cpp/pm4-a740/src/{emitter,gmem_a740,ubwc_a740,descriptors_a740,sysmem_3d}.cpp` | **C 必须重写为 a825** | 从 Mesa `a8xx.xml` 生成寄存器头，重建 825 的 GMEM binning/UBWC/descriptor/静态寄存器，按 4 CCU/2 slice 与实测 GMEM 标定 | `a740` 1,357 次；`generated/` 无 a8xx 头 |
| `rust/backend-xnu-adreno/`（`AGXAccelerator` 0x4147 tunnel） | **C 必须重写传输层** | 实现 `AnnibaleGPU` 后端；可参考 `rust/backend-linux-msm` 的 MSM GEM 语义（与 K90 `annibale-drm` 同族） | `transport.rs:2,39`、`ioctl.rs:29-43,217-223` |
| `linux-busybox/`（SM8550 / sheng 硬件实验床） | **D 不用于 Turbo 主线** | 仅作 RPC/协议/离线测试参考；Turbo 的 bring-up 用 `evidence/Turbo4Pro/` 与 K90 双系统链 | `linux-busybox/README.md`（SM8550/sheng） |
| `objc/NativeAdrenoMetalV2/NativeAdrenoMetalV2.mm` 主体与 macOS 27 SPI | **D 不直接采用** | iOS 26.6.2 继续用 K90 `annibalemetal.m` 骨架，避免 macOS 27 私有 SPI 与 `IOGPUMetalDevice` 依赖 | `annibalemetal.m` 针对 Metal 306.6.4 实测 |

---

## 5. Turbo 4 Pro 分阶段落地步骤（S0–S7）

| 阶段 | 目标 | 具体操作 | 验收判据 / 留证 |
|---|---|---|---|
| **S0 源码与常量基线** | 固定三方版本 | 克隆 `UniXNU/NativeMetal@19d7e705`；Mesa pin 对齐 `85fda3b36405`；从上游 Mesa 取 `src/freedreno/registers/adreno/a8xx.xml` 并跑 `xml/gen_header.py` 生成 `a8xx.xml.h` | `tools/verify_mesa_pin.py` 通过；a8xx 生成头含 `0x44030000` 相关寄存器 |
| **S1 内核 gen8 真值** | 把 K90 `bsd/dev/adreno8/` 改为 825 | base `0x3d00000`、IRQ `332/112`、11 档 264–1150 MHz、`chipid=0x44030000`、4 CCU/2 slice；**GMEM 由 XNU 读 `GEN8_UCHE_CCHE_GC_GMEM_RANGE_MIN_LO/HI` 与 `GMEM_RANGE_MAX` 裁定，禁止写 12 MiB**；固件用 Turbo 的 `gen80000_{zap,aqe,gmu,sqe}`（`gmu.bin` 与 K90 同哈希可复用） | `adreno8=1..N` 串口逐阶段日志；`kernel.bin` 无 panic；固件哈希留证 `evidence/Turbo4Pro/firmware/` |
| **S2 契约与 schema 扩展** | 让 NativeMetal 契约认识 825 | `schema/resource_contract.schema` + `.h` + `rust/src/resource.rs` 增 `ADRENO825_CHIP_ID=0x44030000`、`ADRENO825_GMEM_*`（S1 实测后填）、`NM_GOP_SCANOUT_WIDTH=1280/HEIGHT=2772/STRIDE/TOTAL`；`is_supported_adreno_chip` 扩表 | `tools/verify_schemas.py` + `schema/tests/schema_layout_test.cpp` 通过 |
| **S3 编译器接入** | 替换 K90 C 版 AIR 前端 | 编译 `cpp/air-to-nir` 为 arm64e 静态库；`ir3_pipeline.cpp` 目标 chip 改 `0x44030000`；保留 `HAVE_FUNC_ATTRIBUTE_PACKED=1` 与 `static_assert(sizeof(nir_instr_type)==1)` | 用 iOS 26.6.2 系统 metallib 语料跑 `tools/precompile_corpus.py`，记录 825 PASS/拒绝分类，不搬用 macOS 27.3 的 72.6% |
| **S4 规划层移植** | 引入 `rust/metal-plan` | `layout.rs` 换 825 GMEM/UBWC/tile 常量，GOP 换 1280×2772；`batch_builder.rs`/`sync.rs` 保持逻辑 | cargo test；`emit_*_batch.rs` 示例生成合法 batch |
| **S5 新建 `cpp/pm4-a825`** | 生成 825 PM4 命令流 | 从 `cpp/pm4-a740` 抽 `IbWriter` 分段与契约；按 a8xx 生成头重写 `emitter`/`gmem`/`ubwc`/`descriptors`/`sysmem_3d` 与 `ib_writer.cpp` 静态寄存器表；保留 `.rd` 输出与 `cffdump` 交叉校验 | `tools/run_cpp_tests.py` 扩展至 a825；PM4 包逐包与 `cffdump` 比对 |
| **S6 iOS 26 前端与后端对接** | 跑通 Metal | 以 K90 `annibalemetal.m` 的 `_MTLDevice`/`initWithAcceleratorPort:`/`MTLDeviceSPI` 为入口，接入 S3–S5；传输层实现 `AnnibaleGPU` MSM-shaped 方法（参考 `backend-linux-msm`）；引入 `NativeMetalPsoCache`/`RustPacBoundary.c` 设计 | `MTLAddDevice` 不 fatal；`libannibaleair.dylib` 等价库加载；`Metal` 基本 clear/draw/compute 通过 |
| **S7 系统级验收** | 锁屏/桌面/120Hz | 对接 Turbo `o10u_42_02_0a_dsc_vid` 1280×2772@120Hz 与 LHBM；跑 `nm-gpubench` 等价基准 + 系统 UI 稳定性 | 无 GPU panic/hang；帧率与温度留证；`evidence/W##/GPU/` 归档 |

---

## 6. 可直接复制给 AI 的 P8 提示词

```text
你在给 REDMI Turbo 4 Pro (onyx / SM8735 / Adreno 825, chipid=0x44030000,
base=0x3d00000, IRQ=332/112, 面板 1280x2772@120Hz) 适配 iOS 26.6.2 (23G90,
iPhone18,2 / V54AP / t8150) 的原生 Metal GPU 驱动。

参考两个已验证仓库：
A) UniXNU/NativeMetal @ 19d7e705ad716b3659908a7bc2eb7536de0b65e0
   (Adreno 740/750, macOS 27.3, Mesa pin 85fda3b36405)
B) hackios-redmi-k90-annibale @ v0.3.9 / f89be7c590
   (Adreno 830, iOS 26.6.2, 已跑通 bsd/dev/adreno8/ + annibalemetal.m)

硬性纪律：
1. NativeMetal 的芯片白名单 schema/rust/src/resource.rs:8-10 只认 0x43050a01 /
   0x43051401，其 cpp/pm4-a740 与 layout.rs 锁死 740 GMEM 3MiB / tile 96x32 /
   GOP 3048x2032。严禁把 740 的 GMEM/UBWC/静态寄存器/3048x2032 扫描输出
   或 K90 830 的 12MiB GMEM / 6 CCU / 3 slice 写进 825 驱动。
2. Turbo 825 的 GMEM 必须由 XNU 探测阶段读 GEN8_UCHE_CCHE_GC_GMEM_RANGE_MIN_LO/HI
   与 GMEM_RANGE_MAX 寄存器裁定；初始外部参考 2MiB / 4 CCU / 2 slice，不得写死。
3. 不可直接采用 NativeMetal 的 IOGPUMetalDevice 注册路径与 AGXAccelerator 0x4147
   tunnel；iOS 26.6.2 以 K90 annibalemetal.m 的 _MTLDevice +
   initWithAcceleratorPort: + AnnibaleGPU(MSM-shaped) 为底座。
4. 必须保留 NativeMetal 的零 Vulkan/Turnip/metal2vulkan/libLLVM 约束；
   air-to-nir 编译时定义 HAVE_FUNC_ATTRIBUTE_PACKED=1 并保留
   static_assert(sizeof(nir_instr_type)==1)。

按 S0→S7 顺序执行，每步输出：源码文件路径与行号、改动的常量及其真值证据、
编译命令、运行日志与失败回退开关。每步留证到 evidence/W##/GPU/。
```

---

## 7. 三遍验收记录（NativeMetal 部分）

| 遍 | 检查方法 | 结果 |
|---|---|---|
| 第 1 遍 内部一致 | 核对本方案的 chip_id、GMEM、GOP、ABI 方法号、文件路径与 `NativeMetal@19d7e705` 源码逐行一致 | 通过：`0x43050a01`/`0x43051401`、`3145728`、`3048×2032`、`0x4147`、21 methods、`54,879` 行等均与源码吻合 |
| 第 2 遍 真机溯源 | 对照 `evidence/Turbo4Pro/dtb/live-merged.dts:1206-1275`、`sysfs/kgsl-3d0.txt`、`firmware/gen80000_*` 与 K90 `adreno8_gpu.c:481`、`annibalemetal.m` | 通过：825 `0x44030000`、base `0x3d00000`、IRQ `332/112`、11 档 264–1150 MHz、GMU 固件同哈希均实证 |
| 第 3 遍 外部交叉 | GitHub API 仓库元数据、K90 `v0.3.9` tag、freedreno/Turnip Gen8 补丁 `FD825=4 CCU/2 slice`、Adreno 825 GMEM 2 MiB 硬件参数表 | 通过：仓库 HEAD/许可/Mesa pin/740-750 定位均外部证实；GMEM 纠错见 `Turbo4Pro-全硬件与短焦指纹优化方案.md` §1.2 与 `Turbo4Pro-硬件对照表与证据路径清单.md` §1.4 |

**已知不确定项（不猜值）**：
- Adreno 825 GMEM 精确基址/容量：Android 用户态无 MMIO 通道，外部 2 MiB 仅作参考，最终以 S1 的 XNU 寄存器读数为准。
- 825 的 UBWC 版本、macrotile 模式、uche trap base：NativeMetal 契约锁定 740 的 UBWC 4.0/swizzle 6/highest_bank_bit 16；Turbo 825 必须从 S1 内核探测或 Mesa `a8xx` 定义确认，不得照抄。
- iOS 26.6.2 系统 metallib 语料在 825 IR3 上的通过率：须在 S3 实测，不得沿用 NativeMetal 在 macOS 27.3 的 72.6%。
