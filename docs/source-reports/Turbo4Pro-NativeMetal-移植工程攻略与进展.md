# NativeMetal → 红米 Turbo 4 Pro (Adreno 825 / iOS 26) 移植工程攻略与进展

> 独立项目文档 · 分析基线：`UniXNU/NativeMetal` `main@19d7e705ad716b3659908a7bc2eb7536de0b65e0`（2026-12-27T21:16:55Z，204 文件 / ~19 MiB，BSD-2-Clause-Patent，Mesa pin `85fda3b36405bcaea8bffc64aa4f2651dc90770d`）
> 本地源码：`/tmp/k90_analysis/NativeMetal`（已全量逐层核对）
> 目标机：`Redmi Turbo 4 Pro`（`onyx` / SM8735 / `Adreno825` / `qcom,chipid=0x44030000` / `adreno-gpu-gen8-6-0` / `0x3d00000` / IRQ `332+112` / 11 档 264–1150 MHz / 面板 `o10u_42_02_0a_dsc_vid` 1280×2772@120Hz）
> 目标系统：`iPhone18,2 / iOS 26.6.2 (23G90) / V54AP / t8150`（Metal 306.6.4 口径）
> 内核底座：`hackios-redmi-k90-annibale @ v0.3.9 / f89be7c590`（`bsd/dev/adreno8/` 31 文件 + `iokit/Kernel/AnnibaleGPU.cpp` + `tools/userland-driver/annibalemetal.m`）
> 配套证据：`evidence/Turbo4Pro/`（98 份，含 `dtb/live-merged.dtb`、`sysfs/kgsl-3d0.txt`、`firmware/gen80000_*`）
> 文档定位：本文件只讲**如何把 NativeMetal 这个项目一步步移植成你手机上 iOS 26 可用的 GPU 驱动**，含全源码解剖、740/750 完整驱动机制、825 改造矩阵、AI 分阶段执行包（M0–M9）与实时进展看板。

---

## 0. 一句话结论与当前进展

**NativeMetal 不是一个可切换的「驱动开关」，而是一整套 740/750 + macOS 27 的原生 Metal 驱动栈；要让它驱动 Turbo 4 Pro 的 Adreno 825 + iOS 26，必须做「内核底座换 K90 gen8、传输协议换 AnnibaleGPU、编译器/规划器/契约复用 NativeMetal、PM4 发射器按 a8xx 重建」的四层移植。**

**已完成 / 未完成进展看板（截至 2026-12-28 17:15）**

| 阶段 | 内容 | 状态 | 产物 / 依据 |
|---|---|---|---|
| **P-ANALYZE** | NativeMetal 204 文件全量盘点 + 740/750 完整运行链逆向 | ✅ **100% 完成** | 本文 §1、§2（逐文件、逐层、逐行号） |
| **P-HW** | Turbo 825 硬件真值采集（DTB/sysfs/固件/面板） | ✅ **现场项完成** | `evidence/Turbo4Pro/dtb/live-merged.dts:1206-1275`、`sysfs/kgsl-3d0.txt`、`firmware/gen80000_*` |
| **P-GAP** | GMEM 精确基址/容量等 825 寄存器真值 | ✅ **已结案（真机内核直读）** | `evidence/W1/GPU/P-GAP-825-寄存器真值报告.md`：`GMEM_BASE=0x04000000`、`GMEM_BYTES=0x260000`（2432 KiB）、`chip_id=0x44030000`、`UCHE_TRAP_BASE=0x1fffffffff000`、`UBWC=5`、`highest_bank_bit=16`、`min_access_length=32`；与 Mesa 上游 `freedreno_devices.py:1571-1588` `a8xx_825` 逐位吻合 |
| **M0** | 建树与基线校验 | ✅ **完成** | `~/WorkBuddy/nativemetal-825@19d7e705`，分支 `feat/adreno825-ios26`；`evidence/W0/GPU/m0-baseline.txt` 三条校验 EXIT=0 |
| **M1** | 内核 gen8 825 参数与 GMEM 适配 | ✅ **源码补丁完成，待真机刷入验证** | `~/WorkBuddy/k90-825`，补丁 `evidence/W1/GPU/m1-adreno825-kernel.patch`（3 文件 / +38 -13）；静态核查无 A830 常量残留；未编译 XNU、未刷机 |
| **M2** | Schema 与资源契约 825 扩展 | ✅ **完成并通过测试** | 3 文件 +61 行；`verify_schemas.py` 与 `cargo test -p native-metal-schema` 全绿 |
| **M3** | 编译器 825 识别与 gen8 阻塞门禁 | ✅ **识别与门禁完成；gen8 IR3 待 Mesa pin 升级** | `NM_AIR_CHIP_ADRENO_825=0x44030000`，`air_to_nir_cabi.cpp`/`compiler_shim.cpp` 显式拒绝在 Mesa `85fda3b3` gen7-only 后端上生成代码 |
| **M4** | `metal-plan` 825 布局与 Turbo 扫描输出 | ✅ **完成并通过 52 项测试** | `ADRENO825_GMEM_USABLE_BYTES=0x23B000`、tile `64×32`、GOP `1280×2772`；`cargo test -p metal-plan` 52/52 |
| **M5** | `cpp/pm4-a825` 硬件真值层与 GMEM tile 预算 | 🟡 **阶段 1 完成（真值层+测试）；全量 PM4 发射器待建** | `cpp/pm4-a825/` 4 文件；ASan/UBSan 测试通过；`pm4-a740` 47 文件尚未分叉 |
| **M6** | AnnibaleGPU 方法号/参数 ABI 映射层 | 🟡 **ABI 映射层完成（29 项测试）；IOKit 真机联调待做** | `rust/backend-xnu-adreno/src/annibale.rs`；`method` 与 `param` 真值表 + `abi_to_annibale_method` |
| **M7–M9** | ObjC Metal 前端合流 / 扫描输出 / 双系统固化 | ⬜ **未执行** | 依赖 M3/M5/M6 完整落地与真机 XNU 启动 |

> 诚实边界：本轮已把 P-GAP 用真机 KGSL UAPI **实测结案**，并完成 M0–M6 中全部可在 Mac 本地编译/测试/静态校验的代码改动（NativeMetal 分支 `commit 85667e3a`；`cargo test --workspace` 140 项 + C++ ASan/UBSan 全绿）。但**尚未编译 XNU、尚未刷入真机、尚未点亮 iOS 26 显示**；M3 的 gen8 IR3 与 M5 的全量 PM4 发射器是当前通往「能用」的两大工程阻塞，必须在真机 XNU 环境下推进。所有未实测值仍保持 0 或显式拒绝，不填猜测值。

---

## 1. NativeMetal 全源码盘点（204 文件，逐层解剖）

### 1.1 顶层结构与工作区

`Cargo.toml` 定义 7 个 workspace 成员（edition 2024，BSD-2-Clause-Patent，release `lto="fat", codegen-units=1`）：
`schema/rust`、`rust/metal-plan`、`rust/backend-linux-msm`、`rust/backend-xnu-adreno`、`rust/runner-tablet`、`rust/harness-host`、`rust/native-metal-v2-ffi`。
`.cargo/config.toml` 只给 `aarch64-unknown-linux-musl` 配了静态链接器（`aarch64-linux-gnu-gcc`, `+crt-static`），面向 Linux 实验床。
`.github/workflows/pr-checks.yml` 的 CI：`pr_guard.py` + `verify_schemas.py` + `verify_mesa_pin.py` + `run_cpp_tests.py`（ASan/UBSan + cffdump）+ `cargo check/test --workspace`；`macos-26` 上的 `run_objc_tests.py` 需手动 `workflow_dispatch`。
`.github/scripts/pr_guard.py:48-51` 对 `emitter.cpp`、`sysmem_3d.cpp`、`gmem_a740.cpp`、`ib_writer.cpp` 与 pin 清单做守卫，移植时须同步调整。

### 1.2 七层管线与辅助模块（文件数 / 规模 / 移植相关度）

| 层 | 目录 | 文件数 | 关键文件与规模 | 职责 | 825 相关度 |
|---|---|---:|---|---|---|
| L1 Metal 前端 | `objc/NativeAdrenoMetalV2/` | 8 | `NativeAdrenoMetalV2.mm` **2,750,345 B / 54,879 行**、63 个 `@implementation`；`NativeMetalV2FFI.h` 78 KB；`NativeMetalPsoCache.hpp` 35 KB；`RustPacBoundary.c` 3.7 KB；`tests/*.mm` 512 KB | `IOGPUMetalDevice` 子类 bundle、命令编码、ResourceLease/FenceToken、arm64e PAC 边界 | **D 主体不采用 / B 抽 PSO 缓存与 PAC 边界** |
| L2 ObjC↔Rust FFI | `rust/native-metal-v2-ffi/src/lib.rs` | 2 | **926,494 B**、100+ 个 `pub extern "C" fn nm_v2_*` | 无指针契约接口、Phase 1/2/3 提交状态机 | **B 复用接口，改后端/芯片参数** |
| L3 AIR 编译器 | `cpp/air-to-nir/` | 27 | `air_to_nir.cpp` 889 KB、`ir3_pipeline.cpp` 660 KB、`bitcode_reader.cpp` 102 KB、`air_cache.cpp` 61 KB、`air_metadata.cpp` 29 KB、`mtlb_parser.cpp` 19 KB；测试 4 份 ~740 KB；tools 7 个 | 零 `libLLVM` 的 Apple AIR 2.4–2.9 → NIR → IR3；SHA-256 原子缓存 | **A 直接复用（换 chip_id 与 IR3 目标）** |
| L3b 编译垫片 | `cpp/compiler-shim/` | 4 | `compiler_shim.cpp` 19 KB + C ABI 头 + 测试 | Mesa `AIR→SPIR-V→NIR→IR3` 备用薄 C ABI | A/B 备用 |
| L4 执行规划器 | `rust/metal-plan/` | 14 | `batch_builder.rs` 591 KB、`lib.rs` 279 KB、`resource.rs` 94 KB、`layout.rs` 71 KB、`sync.rs` 56 KB、`render_pass.rs` 17 KB + 7 个 `emit_*_batch.rs` 示例 | 平台无关的 9 大生命周期/同步/布局契约、10 维 `PipelineCacheKey` | **B 参数化移植（换 GMEM/UBWC/tile/GOP）** |
| L5 PM4 发射器 | `cpp/pm4-a740/` | 47 | `src/emitter.cpp` 714 KB、`sysmem_3d.cpp` 256 KB、`gmem_a740.cpp` 184 KB、`ib_writer.cpp` 133 KB、`descriptors_a740.cpp` 64 KB、`ubwc_a740.cpp` 37 KB；`tests/pm4_a740_test.cpp` 930 KB；`third_party/mesa-registers/` 含 12 个生成头 + `a8xx_{descriptors,enums,perfcntrs}.xml` + `gen_header.py` | 只读消费 `NmCommandBatch`，`IbWriter` 自动分段，输出 PM4 与 `.rd` | **C 核心重写为 `cpp/pm4-a825`；仅抽离 IbWriter 框架** |
| L6 内核后端 | `rust/backend-xnu-adreno/` + `rust/backend-linux-msm/` | 8 | `backend-xnu-adreno/src/lib.rs` 386 KB、`transport.rs` 104 KB、`abi.rs` 20 KB；`backend-linux-msm/src/lib.rs` 37 KB、`ioctl.rs` 9.6 KB、`sysfs.rs` 3.8 KB | `AGXAccelerator 0x4147` tunnel / Linux `DRM_IOCTL_MSM_*`；`NativeAdrenoABI` v2 21 methods | **C 传输重写；B 复用 MSM 参数探测语义与契约** |
| L0 ABI Schema | `schema/` | 12 | `command_batch.schema` 22 KB / `.h` 44 KB / `.rs` 47 KB；`resource_contract.schema` 7.9 KB / `.h` 11.6 KB / `.rs` 8.2 KB；`fence_contract.*`、`rpc_protocol.*`、`schema_layout_test.cpp` | 冻结 ABI v1.0，C/Rust 布局静态断言 | **A 复用契约 + 扩 825 常量** |
| 真机实验床 | `linux-busybox/` | 34 | `init`、`build-initramfs.sh`、`repack-bootimg.py`、`src/pm4_runner_bringup.rs` 43 KB、`src/turnip_runner.c` 51 KB、`scripts/run-sheng-full-hw-loop.sh` 72 KB、`reports/0A_gmem_report.json` 等 4 份、`shaders/` 7 个 | SM8550/`sheng` 的 Linux 7.3.4 bring-up、USB CDC-ECM RPC (`10.42.74.2:7400`)、隔离 Turnip | **D 不作为主线；B 借鉴 bring-up/取证方法** |
| 工具与清单 | `tools/` + `manifests/` + `rust/harness-host/` + `rust/runner-tablet/` | 35 | `verify_schemas.py`、`verify_mesa_pin.py`、`verify_rust_cpp_e2e.py`、`run_cpp_tests.py`、`run_objc_tests.py`、`nm-gpubench/`、`nm-emit-replay/`、`nm-a740-vsc-smoke/`、`rd_170_manifest.json` 240 KB、`xnu_mesa_audit.json` | 校验、离线 E2E、基准、主机 RPC 冒烟 | **B 复用校验/基准；改 3048×2032 硬编码** |

> 芯片绑定密度实测：`a740/A740/ADRENO740` 在核心源码出现最密集的是 `pm4_a740_test.cpp` 1016 次、`NativeAdrenoMetalV2.mm` 404 次、`emitter.cpp` 248 次、`gmem_a740.cpp` 165 次、`metal-plan/src/lib.rs` 161 次、`descriptors_a740.h` 105 次、`layout.rs` 91 次；`825` 出现 **0 次**。

---

## 2. NativeMetal 究竟如何驱动 Adreno 740/750（端到端机制）

### 2.1 设备发现与 Metal 前端注册（L1）

`objc/NativeAdrenoMetalV2/NativeAdrenoMetalV2.mm` 是 54,879 行的 ObjC++ 实现，核心对象关系：

1. **入口类 `NativeAdrenoMetalDevice`**（`:14933-14937`）：`#if TARGET_OS_OSX` 继承 `IOGPUMetalDevice`，否则继承 `_MTLDevice`（`:1857-1861` 注释解释：macOS `+[IOGPUMetalDevice registerAcceleratorService:]` 要求插件类继承 `IOGPUMetalDevice`，但真正返回给调用方的设备是动态子类化的 `_MTLDevice`，避免 `-dealloc` 拆掉未初始化的 `_deviceRef`，#179.4）。
2. **`initWithAcceleratorPort:`**（`:53841-53888`）：macOS 分支把 discovery shell 永久保活（`keptShells`），检查 `nm_check_publish_marker()`（同目录 `NativeAdrenoMetal.publish` 标记，Link Contract §1.2），然后创建 `NMV2DeviceState`，动态生成设备类 `nm_v2_metal_device_class()`，通过 `objc_setAssociatedObject` 把 state 绑到设备对象，`nm_v2_fill_base_limits` 填 64 字段 limits 表。
3. **内核连接 `NMV2BackendBox`**（`:1758-1800`）：持有 `io_service_t _acceleratorPort` 与 `NmV2Device *_dev`，调用 `nm_v2_device_create((uint32_t)port, &_dev)`；随后 `nm_v2_device_get_info` 读 `chip_id`，默认 `NM_ADRENO740_CHIP_ID`。同时管理 `IOSurfaceRef` 延迟释放（无回指避免 retain cycle）与 `_didModifyFastLock`。
4. **63 个 ObjC 类覆盖完整 Metal 协议族**：`NMV2Buffer/Texture/Heap/ResidencySet/Function/Library/ArgumentEncoder/PipelineState/SamplerState/DepthStencilState/Event/Fence/BinaryArchive/CommandQueue/CommandBuffer/{Blit,Compute,Render,DeferredRender,ParallelRender}CommandEncoder` 等（`:12309-14822`）；`NMV2IoSurfaceRoot`、`NMV2ShadowRoot`、`NMV2LinearUseLease`、`NMV2SmallBufferSlab` 等负责 IOSurface 影子同步、完成驱动的资源退休与池化。
5. **arm64e PAC 边界**：`RustPacBoundary.c` 提供 `nmb_pac_call_x0..x29` 与 `pthread`/`atexit`/`dyld`/`unwind` PAC 包装；FFI 注释（`rust/native-metal-v2-ffi/src/lib.rs:104`）要求 `bl _nm_pm4_a740_emit_batch` 直接调用，避免间接 PAC 危险。

### 2.2 内核侧与传输协议（L6）

**NativeMetal 本身不含内核驱动**。它依赖外部 `UniXNU/Adreno740` 内核服务 `AGXAccelerator`：

- `rust/backend-xnu-adreno/src/abi.rs:7,22-26`：`NATIVE_ADRENO_ABI_VERSION=2`，`PLUGIN_OPEN_TYPE=0x4147` (`'AG'`)、`HANDOFF_OPEN_TYPE=0x4148`、`TUNNEL_MAGIC=0x4E544E4C` (`'NTNL'`)、`SCANOUT_TYPE=0x5343` (`'SC'`)。
- `abi.rs:29-49`：21 个方法号 —— `QUERY=1, BO_ALLOC=2, BO_MAP=3, BO_FREE=4, SUBMIT=5, WAIT_FENCE=6, GET_TIMESTAMP=7, GET_STATUS=8, SET_METADATA=9, GET_METADATA=10, CREATE_QUEUE=11, CLOSE_QUEUE=12, BO_CPU_MAP=13, BO_CPU_UNMAP=14, GET_DEVICE_INFO=15, BO_IMPORT=16, SET_PRIORITY=17, NOTE=18, SUBMIT_MANIFEST=19, GET_SURFACE_GEN=20, SUBMIT_MANIFEST_FLEX=21`。
- `abi.rs:13-16`：Method 21 上限为 32 IB / 160 accesses / 168 entries / 4080 B wire；`params_flags::SUBMIT_MANIFEST_FLEX = 64`（`:60`）；status 页 `FLAG_IRQ_RETIRE/POISONED/PREEMPTION`（`:101-103`）。
- `rust/backend-xnu-adreno/src/transport.rs:311-360`：`IoKitAdrenoTransport::open()` 用 `IOServiceOpen(service, task, 0x4147)`，遍历 selector `0..256` 以 `{0x4E544E4C, 0xFFFFFFFF}` 探测沙盒放行的 tunnel selector（`discover_tunnel_selector`, `:40-47`），全部被拒则退到 `0xC0DE` 共享 mailbox（`:34-36,353`）。传输方法统一为 `IOConnectCallStructMethod`；`map_cpu_view`/`map_status_page` 走 `IOConnectMapMemory64`。
- **Linux 后端的「硬件参数自探测」机制**（`rust/backend-linux-msm/src/lib.rs:129-149` + `ioctl.rs:29-43`）：通过 `DRM_IOCTL_MSM_GET_PARAM` 读取 `MSM_PARAM_CHIP_ID(0x03)`、`GMEM_SIZE(0x02)`、`GMEM_BASE(0x06)`、`VA_START(0x0e)`、`VA_SIZE(0x0f)`、`HIGHEST_BANK_BIT(0x10)`、`UBWC_SWIZZLE(0x12)`、`MACROTILE_MODE(0x13)`、`UCHE_TRAP_BASE(0x14)`、`MAX_FREQ(0x04)`、`FAULTS(0x09)`、`SUSPENDS(0x0a)`。**这是本移植最关键的桥：K90 的 `AnnibaleGPU kMsmGetParam=0x40` 与它同构，因此 825 的未知硬件量可运行时自探测，而不是猜。**

### 2.3 FFI 与提交状态机（L2）

`rust/native-metal-v2-ffi/src/lib.rs`（926 KB）导出约 100+ 个 `nm_v2_*` C ABI（`nm_v2_device_create` `:2069`、`nm_v2_resource_alloc*` `:3274-3345`、`nm_v2_batch_*` `:5724-8177`、`nm_v2_compile_pso_draw_state*` `:5353/5442`）。ObjC 编码器先把每个 draw/dispatch 累积到 arena-buffered `CommandPlan`，再一次性调用 FFI，做到「零逐 draw FFI」；提交分三阶段（见 `:12730-12940`）：

- **Phase 1（unlocked）**：`batch_builder` 规划 `NmCommandBatch`、分配 `ResourceLease`/`FenceToken`；
- **Phase 2（emit）**：调用 `nm_pm4_a740_emit_batch_view_inprocess_borrowed_with_oq(..., &cfg, &seg_res)`（`:12759`），产出分段 PM4；若失败读 `nm_pm4_a740_last_error_detail()` 并回滚 pin/租约（`:12775-12805`）；
- **Phase 3（locked）**：先抢 `submit_ioctl_lock` 再抢 `d.inner`（锁序固定，避免并发串行化）；`drain_pending_cpu_writes` → cache 清理（`arm64_clean_dcache_range` / `arm64_clean_invalidate_dcache_range` / `arm64_release_store_barrier`，`backend-xnu-adreno/src/lib.rs:431-513`）→ `SUBMIT_MANIFEST_FLEX`（`:987`，`execute_prepared_submit_tunnel_raw` `:5373-5449`）→ fence commit 与完成驱动的资源退休。

### 2.4 AIR → NIR → IR3 编译器（L3，`cpp/air-to-nir/`）

- **输入**：`mtlb_parser.cpp` 解析 FAT32 (`0xcafebabe`) / 直接 `MTLB`（0x0b17c0de wrapper）、FIPS 180-4 SHA-256 校验；`bitcode_reader.cpp` 用纯 C++20 自实现 LLVM Bitstream/Bitcode 读取（AIR 2.4–2.9、`MODULE_CODE_VERSION=2`、`STRTAB_BLOCK=23`、100% typed pointer `TYPE_CODE_POINTER=8`、原生 FP16 `half`），**零 `libLLVM` 运行时依赖**（macOS VM 只有 x86_64 `libLLVM`，无 arm64e slice）。
- **中间**：`air_metadata.cpp` 解析 `!air.vertex/fragment/kernel/visible/function_constants/sampler_states/indirect_buffer` 等；`air_to_nir.cpp`（889 KB）做 `air.static_init` 构造执行、FC 阴影常量折叠与 DAG 死枝裁剪、原生 FP16 `nir_fmad`、扁平 if/CFG loop、PHI/spill、buffer/texture/atomic/barrier/derivatives/subgroup/quad、`MTLLinkedFunctions` 与 VFT 跨模块内联。
- **后端**：`ir3_pipeline.cpp`（660 KB）调用 Mesa `ir3_finalize_nir` → `ir3_shader_from_nir`（`:11695`）→ `ir3_shader_get_variant`（`:11714`）生成目标 IR3；`lower_fs_deriv_to_shfl_xor` 以 `chip_id < 0x43050000u` 为 gen6/7 判据（`:5672-5682`）；`ir3-disasm -c 43050a01` 校验。锁定 `storage_16bit=true` 与 A740 hardware reflection（`cs_wgid_constid=r48.x`、`fs_mrt_regid[0..7]`、`SP_REG_PROG_ID_0..3` 等）。
- **缓存**：`air_cache.cpp` 的原子 v2 缓存键含 `chip_id` + compiler rev + AIR SHA-256 + semantic flags + FCs/linked funcs/VFTs（`:354,507,581-583`），分片 `<dir>/<h01>/<h23>/<sha256>.nmir3`、128 B 头 + SHA-256 认证 + `F_FULLFSYNC` + 原子 rename（`:295`）。**缓存键中的 `chip_id` 天然按 825 隔离，无须清空 740 缓存即可安全切换。**
- **关键 ABI 陷阱**：`air_to_nir_internal.hpp:11-33` 必须在 include Mesa 头前定义 `HAVE_FUNC_ATTRIBUTE_PACKED=1`，并用 `static_assert(sizeof(nir_instr_type)==1)` 防止 `ENUM_PACKED` 导致 NIR 结构错位（4 vs 1 字节）。
- **官方实测口径（不可直接搬用）**：macOS 27.3 / A740 语料 15,638 入口 shader，11,353 PASS（72.6%）；5 个核心桌面框架 `fc=0` 运行期缓存 531/531 命中；SkyLight 33/33、CoreImage 60/60、QuartzCore 194/194（46 个 imageblock 诚实拒绝）。**这不是 iOS 26 / 825 的通过率。**

### 2.5 执行规划器（L4，`rust/metal-plan/`）

9 大契约：`resource`（buffer/texture/view/heap、别名、生命周期）、`BindlessDescriptorPool`、`ResourceLeaseSet`、`BatchLifecycleManager`（完成前不得释放/复用）、`sync`（队列/Event/Fence/Barrier/后端托管的 cache ownership）、`layout`（Linear/UBWC/GMEM 策略与 10 维 `PipelineCacheKey`）、外部 IOSurface/DMA-BUF 导入、`MemoryLimits/MemoryAccounting`、`GopFramebuffer` 扫描输出（`lib.rs:1-15`）。

硬件常量全部集中在 `layout.rs` 与 `schema`：
- `ADRENO740_GMEM_USABLE_BYTES = 0x002F_4000`（3 MiB − 48 KiB CCU），`ADRENO750_GMEM_USABLE_BYTES = 0x002A_C000`（`:13-14`），`gmem_usable_bytes_for_chip()`（`:17-22`）；
- tile align `96×32`、max `2016×2032`、GMEM align `16×4`、max tiles `256`（`:24-28`）；
- UBWC 4.0：`MIN_WIDTH=16`、`BASE_ALIGN=4096`、`FLAG_PITCH_ALIGN=64`、`FLAG_HEIGHT_ALIGN=16`、`UNCOMPRESSED_BYTE=0x1F`（实测 750 硅片上 `0xFF` 会损坏 17 种格式中的 13 种，`:35-42`）；
- 扫描输出 `GOP_SCANOUT_WIDTH=3048`、`HEIGHT=2032`、`REFRESH_HZ=120`、`STRIDE=12192`、`TOTAL=24774144`（`schema/include/native_metal/resource_contract.h:29-33`），且 `layout.rs:1709-1718` 硬编码 `"scanout dimensions must match 3048x2032 or 3000x2120"`；
- `PipelineCacheKeyInput` 以 `is_supported_adreno_chip(chip_id)` 为门（`:1749-1805`），825 会被拒绝。

### 2.6 PM4 发射器（L5，`cpp/pm4-a740/`）

入口 `cpp/pm4-a740/include/pm4_a740/pm4_a740_cabi.h:111-144` 与其实现 `src/emitter.cpp:11605-11660`：`nm_pm4_a740_emit_batch*`、`nm_pm4_a740_compile_pso_draw_state(_binning)`（`:11816/11863`）、`nm_pm4_a740_write_rd`（`:11787`）。

- **IbWriter**（`include/pm4_a740/ib_writer.hpp:43-65,209-275,721` + `src/ib_writer.cpp`）：默认 `max_dwords_per_ib=16384`、`max_bo_refs_per_ib=256`、`max_relocs_per_ib=1024`、`max_segments=128`；只在合法 pass 边界自动分段，pass 超预算返回 `NM_EMIT_ERR_UNSPLITTABLE_PASS`，绝不盲切/静默降级；输出 `SegmentedBatch` 与 `.rd`（`:1162-1164`），`tools/run_cpp_tests.py` 用 `cffdump` 逐包比对。
- **740/750 静态寄存器表**（`src/ib_writer.cpp:2395-2470`）：`CP_WAIT_FOR_IDLE` 后用 `PKT4 IMMEDIATELY` 写 33+ 个 `A7XX`/`A6XX` 寄存器（`RB_CCU_CNTL(A7XX)`、`UCHE_CACHE_WAYS(A7XX)`（750 读 `NM_A750_UCHE_CACHE_WAYS`，默认 `0x00800000`）、`A6XX_TPL1_DBG_ECO_CNTL1`、`PC_MODE_CNTL(A7XX)`、`PC_UNKNOWN_9E24(A7XX)`、`RB_CCU_DBG_ECO_CNTL(A7XX)`、`GRAS_SC_SCREEN_SCISSOR_CNTL(A7XX)` 等），全部来自 Mesa `freedreno_devices.py FD740/FD750 raw_magic_regs`。
- **GMEM / UBWC / descriptor / sysmem**：`gmem_a740.cpp` 183 KB（binning/resolve、`NM_A740_GMEM_*`）、`ubwc_a740.cpp` 37 KB + `ubwc_a740.h`（与 Rust `Ubwc4Layout` 逐位镜像）、`descriptors_a740.cpp` 64 KB + `descriptors_a740.h`（105 次 740 绑定）、`sysmem_3d.cpp` 256 KB（sysmem 3D/LRZ/VSC/直接渲染）。`emitter.cpp` 内含大量 A750 专属路径（`sDisableA750VscGmem` `:4624`、`sDisableA750FbVsc` `:5915`、`sDisableA750LinearFbGmem` `:5987` 等）。
- **Mesa 寄存器头**：`third_party/mesa-registers/generated/` 只有 `a6xx*`/`a7xx*`/`adreno_*` 生成头，由 `manifests/mesa_pin.json` 做 bit-exact SHA-256 校验；`xml/adreno/` 虽有 `a8xx_descriptors.xml`、`a8xx_enums.xml`、`a8xx_perfcntrs.xml`，**但缺少核心 `a8xx.xml` 与其生成头**，需要另取上游 Mesa 并用 `xml/gen_header.py` 生成。

### 2.7 硬件实验床与验证体系（辅助）

`linux-busybox/`（34 文件）在 `sheng`（SM8550 / Adreno 740）上以 `fastboot boot` 非破坏性 RAM 启动 Linux 7.3.4 + BusyBox initramfs，USB CDC-ECM `10.42.74.2:7400` 跑二进制 RPC（`NM_RPC_DEFAULT_TCP_PORT`，32 B `NmRpcFrameHeader` magic `0x4e4d5250` + CRC32），`/opt/turnip/` 严格隔离 Turnip/Vulkan，用于 `0A_gmem_report.json` 与 `0B_fp16_report.json` 取证；**Turbo 移植不走这条主线**，但可借鉴其「离线取证 + 隔离回退 + RPC 逐阶段验收」工程方法。

工具集：`tools/verify_schemas.py`、`tools/verify_mesa_pin.py`、`tools/verify_rust_cpp_e2e.py`、`tools/run_cpp_tests.py`（ASan/UBSan + cffdump）、`tools/run_objc_tests.py`、`tools/nm-emit-replay/`、`tools/nm-gpubench/`（7 场景，错误容差 2–3/255，`blur_chain_offscreen` 写死 3048×2032）。

---

## 3. Adreno 740/750 → Turbo 4 Pro Adreno 825 / iOS 26 逐层改造矩阵

### 3.1 硬件真值对照（全部来自现场证据，非推测）

| 项目 | NativeMetal 740/750（源码） | K90 v0.3.9 / Adreno 830（已跑通） | Turbo 4 Pro / Adreno 825（现场真值） |
|---|---|---|---|
| `chip_id` | `0x43050a01`(740) / `0x43051401`(750) | `0x44050001` | **`0x44030000`**（`live-merged.dts:1216`） |
| 架构 / compatible | gen7 / `a7xx` | gen8 / `adreno-gpu-gen8` | **`qcom,adreno-gpu-gen8-6-0`**（`:1225`） |
| base / 寄存器窗口 | 740 GMEM base `0x1000000` | `0x3d00000` | **`0x3d00000` + `0x40000`**（`:1223`） |
| IRQ | — | — | **SPI `332` (`0x12c`) + `112` (`0x50`)**（`:1220`） |
| OPP | 740 sheng 220–680 MHz | — | **11 档 264–1150 MHz**（`kgsl-3d0.txt`） |
| CCU / slice | 740/750 各自独立表 | 6 CCU / 3 slice | **FD825 = 4 CCU / 2 slice**（freedreno Gen8 补丁） |
| GMEM | **3 MiB**（`3145728`，740 usable `0x2F4000`，750 `0x2AC000`） | **12 MiB**（`0xc00000`，`adreno8_gpu.c:481-485`） | **2432 KiB**（`0x260000`，真机 KGSL `DEVICE_INFO` + Mesa `a8xx_825` 双源闭环；usable `0x23B000`） |
| UBWC | **4.0**（swizzle 6、highest_bank_bit 16、`0x1F` sentinel） | **UBWC 5**（`adreno8_gpu.c:497` 注释 `sun-gpu.dtsi: UBWC 5`） | **`qcom,ubwc-mode=<5>`、`qcom,min-access-length=<32>`**（`:1214-1215`） |
| GOP / 面板 | **3048×2032@120Hz**，stride 12192 | 1440×3200 级 | **`1280×2772@120Hz`**，DSC，`o10u_42_02_0a_dsc_vid`，`fb_base=0xFC800000` |
| 固件 | `a740_sqe.fw` / `gmu_gen70200.bin` / `a740_zap.mbn` | `gen80000_{zap,aqe,gmu,sqe}` | **`gen80000_{zap,aqe,gmu,sqe}`**，`gmu.bin` 与 K90 SHA256 相同；`aqe/sqe/zap` 必须换 Turbo 版 |
| 内核服务 | `AGXAccelerator` `0x4147` tunnel / 21 methods | `AnnibaleGPU` MSM-shaped `0x09/0x40/0x42..0x47` | **沿用并扩展 `AnnibaleGPU`** |
| Metal 前端 | `IOGPUMetalDevice` + macOS 27 `registerAcceleratorService` | `_MTLDevice` + `MTLAddDevice` + `initWithAcceleratorPort:` + `MTLDeviceSPI` | **K90 骨架（iOS 26.6.2 / Metal 306.6.4 实证）** |

### 3.2 逐文件改造矩阵（A 复用 / B 参数化 / C 重写 / D 弃用）

| 等级 | NativeMetal 模块 | 目标动作 | 真值/证据锚点 |
|---|---|---|---|
| **A** | `schema/{command_batch,fence_contract,rpc_protocol}.{schema,h,rs}`、`schema/tests/schema_layout_test.cpp` | 保持 ABI v1.0 不动；仅在 `resource_contract.*` 增 `ADRENO825_CHIP_ID=0x44030000`、`ADRENO825_GMEM_*`（M1 探测后填）、`NM_GOP_SCANOUT_WIDTH=1280/HEIGHT=2772/STRIDE/TOTAL`；`is_supported_adreno_chip` 扩表 | `schema/rust/src/resource.rs:8-10`、`schema/include/native_metal/resource_contract.h:14-33` |
| **A** | `cpp/air-to-nir/` 全层（27 文件） | 编为 arm64e 静态库；`ir3_pipeline.cpp` 目标 chip 改 `0x44030000`，`air_cache.cpp:1469-1471` 默认 chip 从 740 改 825；保留 `HAVE_FUNC_ATTRIBUTE_PACKED=1` 与 `sizeof(nir_instr_type)==1` | `air_to_nir_internal.hpp:11-33`、`ir3_pipeline.cpp:11695/11714`、`air_cache.cpp:507/581` |
| **B** | `rust/metal-plan/src/layout.rs`、`lib.rs`、`batch_builder.rs`、`resource.rs`、`sync.rs` | `gmem_usable_bytes_for_chip` 增 825 分支；tile align/max、UBWC（版本 5、min-access-length 32）、GOP 1280×2772 换 825 值；`layout.rs:1718` 扫描输出放行条件扩到 1280×2772；`PipelineCacheKeyInput` 扩表 | `layout.rs:13-42,1305-1353,1709-1718,1749-1805` |
| **B** | `cpp/pm4-a740/include/pm4_a740/ib_writer.hpp` + `src/ib_writer.cpp` 的分段/契约部分 | 抽离 `IbWriter`/`SegmentedBatch`/`NM_EMIT_ERR_UNSPLITTABLE_PASS`/`.rd` 序列化框架到 `cpp/pm4-a825`；**删除 `ib_writer.cpp:2402-2470` 的 `A7XX` 静态寄存器表，改由 `a8xx.xml.h` 生成 825 表** | `ib_writer.hpp:43-65,209-275,1162`、`ib_writer.cpp:2395-2470` |
| **B** | `objc/NativeAdrenoMetalV2/NativeMetalPsoCache.hpp`、`RustPacBoundary.c`、`tools/rust_arm64e_pac.cpp` | 把 PSO 缓存与 PAC 边界设计移植进 K90 `annibalemetal.m` | `NativeAdrenoMetalV2.mm:1758,53841`、`annibalemetal.m:1-60` |
| **B** | `tools/{verify_schemas,verify_mesa_pin,verify_rust_cpp_e2e,run_cpp_tests}.py`、`tools/nm-gpubench/` | 扩展 825 测试用例；`nm-gpubench` 的 3048×2032 改为参数化 1280×2772 | `tools/nm-gpubench/README.md`、`tools/run_cpp_tests.py` |
| **C** | `cpp/pm4-a740/src/{emitter,sysmem_3d,gmem_a740,ubwc_a740,descriptors_a740}.cpp` 与对应头文件 | **新建 `cpp/pm4-a825`**：从上游 Mesa 取 `a8xx.xml` 并运行 `third_party/mesa-registers/xml/gen_header.py` 生成 `a8xx.xml.h`/`a8xx-pack.xml.h`；按 4 CCU/2 slice、实测 GMEM、UBWC 5、1280×2772 重写 GMEM binning/resolve、UBWC 布局、descriptor 表、sysmem/PM4 静态寄存器 | `pm4_a740_cabi.h:111-144`、`emitter.cpp:11605`、`third_party/mesa-registers/xml/adreno/`（缺 `a8xx.xml`） |
| **C** | `rust/backend-xnu-adreno/src/{lib,transport,abi}.rs` | 弃用 `AGXAccelerator 0x4147` tunnel 与 selector 0..256 探测；新建 `AnnibaleTransport` 走 `AnnibaleGPU`（`IOServiceOpen(type 0)` + `IOConnectCallStructMethod`），映射 21 methods 到 K90 的 `0x09/0x40/0x42..0x47/0x4a/0x4b`，并纳入 `kMsmGetParam` 硬件参数探测 | `transport.rs:2,311-360`、`abi.rs:7,22-26,29-49`、`AnnibaleGPU.cpp:119-131` |
| **C** | `objc/NativeAdrenoMetalV2/NativeAdrenoMetalV2.mm` 主体（54,879 行） | 不直接加载；以 K90 `annibalemetal.m` 为 iOS 26 底座，接入 S3–S5 编译器/规划器/发射器 | `annibalemetal.m:1-60,905-975` |
| **D** | `linux-busybox/`、`rust/runner-tablet/`、`rust/harness-host/`（SM8550/sheng 专用） | 不进主线；仅作协议/离线测试参考 | `linux-busybox/README.md` |

### 3.3 最关键的桥：用「运行时自探测」替代 GMEM/UBWC 猜值

这是本移植区别于泛泛而谈的核心设计，直接消解当前唯一的高危未知量：

1. **K90 现状**：`xnu/files/bsd/dev/annibale/annibale_gpu_dispatch.c:64-88` 的 `annibale_gpu_parameter()` 把 830 常量写死：
   `GPU_ID(0x01)=830`、`GMEM_SIZE(0x02)=0xc00000`、`CHIP_ID(0x03)=0x44050001`、`GMEM_BASE(0x06)=0x04000000`、`MAX_FREQ(0x04)=adreno8_gx_hz[last]`、`PRIORITIES(0x07)`、`HIGHEST_BANK_BIT(0x10)=16`、`UCHE_TRAP_BASE(0x14)=0x1fffffffff000`。
   而 `adreno8_gpu.c:481-497` 的 `gpu_register_config()` 已经具备 `gpu_read`/`gpu_write` 对 `GEN8_UCHE_CCHE_GC_GMEM_RANGE_MIN_LO/HI` (`0xf08/0xf09`)、`GEN8_SP_HLSQ_GC_GMEM_RANGE_MIN_LO/HI` (`0xae10/0xae11`)、`GEN8_UCHE_TRAP_BASE_LO/HI` (`0xe08/0xe09`)、`GEN8_UCHE_CCHE_TRAP_BASE_LO/HI` (`0xf06/0xf07`) 的读写能力（定义见 `adreno8_gpu_private.h:187-235`），且注释明确 `sun-gpu.dtsi: UBWC 5, min-access-length 32; gen8_0_0 highest_bank_bit 16`。
2. **M1 改造（已按现场实测落地）**：K90 `adreno8_gpu_private.h` 中**没有 `GMEM_RANGE_MAX` 宏**，不得虚构该寄存器；改用真机 KGSL `IOCTL_KGSL_DEVICE_GETPROPERTY` 直读的实测常量 `GMEM_BASE=0x04000000`、`GMEM_BYTES=0x260000`（2432 KiB）写入 `GEN8_UCHE_CCHE_GC_GMEM_RANGE_MIN_LO/HI` 并读回校验，经 `annibale_gpu_parameter()` 暴露；`CHIP_ID` 改 `0x44030000`、`GPU_ID` 改 `825`、`MAX_FREQ` 取 TurboBox 11 档最高 `1150000000`、`UBWC_VERSION` 取 DTB `qcom,ubwc-mode=5`。
3. **补齐缺失参数**：K90 未实现 `MSM_PARAM_VA_START(0x0e)`、`VA_SIZE(0x0f)`、`UBWC_SWIZZLE(0x12)`、`MACROTILE_MODE(0x13)`（对照 `rust/backend-linux-msm/src/ioctl.rs:38-43`），需在 `annibale_gpu_parameter()` 中补齐，让 `MsmHwParams` 同构探测一次拿全。
4. **上层消费**：`AnnibaleGPU kMsmGetParam = 0x40`（`AnnibaleGPU.cpp:1096-1098`）把 `struct msm_param` 原样透出，因此 NativeMetal 的 `MsmHwParams` 探针逻辑（`backend-linux-msm/src/lib.rs:129-149`）几乎照搬即可，只需把 ioctl 换成 `IOConnectCallStructMethod(gpu, 0x40, ...)`（K90 `annibalemetal.m:938-950` 已有现成实现）。

> 这样一来：**GMEM 2432 KiB、`UCHE_TRAP_BASE=0x1fffffffff000`、UBWC 5、highest_bank_bit 16、min_access_length 32 已由真机 KGSL UAPI 实测并写入 M1/M2/M4/M5**；剩余 `VA_START/VA_SIZE/UBWC_SWIZZLE/MACROTILE_MODE` 四项仍待 XNU 上电读寄存器，在实测前返回 `false` 而非 0，符合「有据可依、不猜值」的纪律。

### 3.4 内核与 Metal 前端的两条桥

- **内核传输**：NativeMetal 的 `AGXAccelerator` 21-method ABI ≠ K90 的 MSM-shaped ABI。做法是新增 `BackendKind::XnuAnnibale`（或在 `XnuAdrenoBackend` 下新增 `AnnibaleTransport`），把 `BO_ALLOC/INFO/FREE` 映射到 `0x42/0x43/0x09`，`SUBMIT_MANIFEST_FLEX` 映射到 `0x46 kMsmGemSubmit`（`AnnibaleGPU.cpp:123-126`），`WAIT_FENCE` 映射到 `0x47`，保留 `native-metal-schema` 的命令批/资源契约不变。
- **Metal 前端**：`annibalemetal.m:1-60` 已实测 iOS 26.6.2 / Metal 306.6.4 的 `MTLAddDevice (0x181a1875c)` 硬要求：`-initWithAcceleratorPort:` 返回非 nil、遵守 `MTLDevice` 与 `MTLDeviceSPI`（`class_addProtocol` 运行时声明）、回答 `-featureProfile`、`-maxBufferLength`、`-supportsVertexAmplificationCount:`；而 NativeMetal 的 `IOGPUMetalDevice registerAcceleratorService` 是 macOS 27 路径。因此 **L1 保留 K90 前端骨架，只移植 NativeMetal 的 PSO 缓存/租约/PAC 设计与 L2–L5 的规划、编译、发射层**。

---

## 4. AI 分阶段移植攻略（M0–M9）与可复制提示词

> 执行纪律：每一步都必须输出「源码文件路径与行号 → 改动常量与真值证据 → 编译命令 → 运行日志/失败回退开关 → 留证路径到 `evidence/W##/GPU/`」；任何一步没过不得进入下一步。

### M0 · 建立独立移植分支与基线（当前可立即执行）

- **目标**：把 `/tmp/k90_analysis/NativeMetal@19d7e705` 与 K90 三仓建成可编译的本地工作树，锁定两边版本。
- **AI 任务**：`git clone` NativeMetal 到 `~/WorkBuddy/nativemetal-825/`；`git checkout 19d7e705` 建分支 `feat/adreno825-ios26`；把 K90 kernel/userland 放到同级 `k90/`；运行 `python3 tools/verify_schemas.py && python3 tools/verify_mesa_pin.py && cargo check --workspace` 留基线日志。
- **验收**：3 条校验全通过；`git rev-parse HEAD` = `19d7e705...`；Mesa pin = `85fda3b36405...`。
- **回退**：原仓库只读不动，所有改动在 `feat/adreno825-ios26`。
- **留证**：`evidence/W0/GPU/m0-baseline.txt`。

**P0 提示词**
```text
建一个 NativeMetal 到红米 Turbo 4 Pro (Adreno 825 / iOS 26.6.2) 的移植工作树：
克隆 UniXNU/NativeMetal 并固定到 19d7e705ad716b3659908a7bc2eb7536de0b65e0，
分支 feat/adreno825-ios26；同时准备 K90 v0.3.9 (f89be7c590) 的 kernel/userland 只读参照。
运行 tools/verify_schemas.py、tools/verify_mesa_pin.py、cargo check --workspace，
把输出与 git rev-parse HEAD 写入 evidence/W0/GPU/m0-baseline.txt。
不要修改任何芯片常量，这一步只建基线。
```

### M1 · 内核 gen8 825 真值自探测（最关键、风险最高）

- **目标**：把 K90 `bsd/dev/adreno8/` 改成 825，并让 `annibale_gpu_parameter()` 成为 825 硬件真值的唯一来源。
- **AI 任务**：
  1. 按 Turbo DTB 改 base `0x3d00000`、IRQ `332/112`、11 档 264–1150 MHz、`chipid=0x44030000`、4 CCU/2 slice、`compatible="qcom,adreno-gpu-gen8-6-0"`。
  2. 固件换 Turbo 实机 `/odm/firmware/gen80000_zap.mbn` + `/vendor/firmware/gen80000_{aqe,gmu,sqe}`（`gen80000_gmu.bin` 已证实与 K90 同哈希可复用）。
  3. 在 `gpu_register_config()` 中用真机 KGSL 实测值 `0x04000000` / `0x260000` 编程 `GEN8_UCHE_CCHE_GC_GMEM_RANGE_MIN_LO/HI` (`0xf08/0xf09`) 并读回校验，改 `annibale_gpu_dispatch.c:64-88` 的 830 硬编码为 825 真值；`MSM_PARAM_VA_START/VA_SIZE/UBWC_SWIZZLE/MACROTILE_MODE` 在 M1 XNU 上电读寄存器前必须返回 `false`（不得回 0）；UBWC 版本按 `qcom,ubwc-mode=5` 与 `min-access-length=32`。
  4. 用 `adreno8=N` 逐阶段推进（K90 阶段判据见 `docs/2026-10-24-a830-command-startup.md`）。
- **验收**：内核串口 `adreno8=1..N` 无 panic；`kMsmGetParam` 返回 `CHIP_ID=0x44030000`、`GMEM_SIZE=0x260000`、`GMEM_BASE=0x04000000`、UBWC=5，且 `MIN_LO/HI` 读回一致；`dmesg | grep -i gmem` 留证。**禁止继续沿用 830 的 12 MiB / 6 CCU / 3 slice，也禁止把 2 MiB 近似值或未探测的 0 写死。**
- **回退**：`adreno8=0` 关闭 GPU；保留 K90 原 `annibale_gpu_dispatch.c` 830 分支用于对照。
- **留证**：`evidence/W1/GPU/`（串口日志、`kMsmGetParam` 全参数表、固件 SHA256）。

**P1 提示词**
```text
在 K90 v0.3.9 内核 bsd/dev/adreno8/ 上把 Adreno 830 适配为红米 Turbo 4 Pro 的 Adreno 825。
硬真值：qcom,chipid=0x44030000、compatible="qcom,adreno-gpu-gen8-6-0"、
base=0x3d00000、IRQ=332/112、11 档 OPP 264–1150 MHz、FD825=4 CCU/2 slice、
DTB qcom,ubwc-mode=5、qcom,min-access-length=32；固件使用 Turbo 实机 gen80000_*
（gen80000_gmu.bin 与 K90 SHA256 相同可复用，aqe/sqe/zap 必须换 Turbo 版）。
关键纪律：不要沿用 K90 的 12 MiB GMEM / 0x44050001 / UBWC 4；真机 KGSL 已实测
GMEM_BASE=0x04000000、GMEM_BYTES=0x260000 (2432 KiB)、UCHE_TRAP_BASE=0x1fffffffff000、
HIGHEST_BANK_BIT=16、UBWC_MODE=5、MIN_ACCESS_LENGTH=32（与 Mesa a8xx_825 一致）。
在 gpu_register_config() 中用这组实测值编程 GEN8_UCHE_CCHE_GC_GMEM_RANGE_MIN_LO/HI (0xf08/0xf09)
并读回校验（K90 adreno8_gpu_private.h 无 GMEM_RANGE_MAX 宏，不得虚构），
经 annibale_gpu_dispatch.c:64 的 annibale_gpu_parameter() 与 AnnibaleGPU kMsmGetParam=0x40 暴露；
MSM_PARAM_VA_START(0x0e)/VA_SIZE(0x0f)/UBWC_SWIZZLE(0x12)/MACROTILE_MODE(0x13) 在 XNU MMIO 实测前返回 false，不得回 0。
按 adreno8=N 逐阶段推进并输出每阶段串口判据、失败回退 adreno8=0、证据路径 evidence/W1/GPU/。
```

### M2 · Schema 与资源契约扩展

- **目标**：让 NativeMetal 的冻结 ABI 认识 825。
- **AI 任务**：`schema/rust/src/resource.rs:5-33`、`schema/include/native_metal/resource_contract.h:14-33`、`schema/resource_contract.schema` 增 `ADRENO825_CHIP_ID=0x44030000` 与 M1 探测得到的 GMEM/UBWC/VA/UCHE_TRAP_BASE 常量、GOP `1280×2772`（stride 按 1280 像素对齐后实测），扩 `is_supported_adreno_chip`；跑 `verify_schemas.py` 与 `schema/tests/schema_layout_test.cpp`。
- **验收**：布局静态断言全通过；740/750 常量不被破坏（多芯片共存）。
- **留证**：`evidence/W2/GPU/m2-schema.txt`。

**P2 提示词**
```text
扩展 NativeMetal schema 以同时支持 740/750/825（不得删除 740/750 常量）：
在 schema/rust/src/resource.rs:5-33 与 schema/include/native_metal/resource_contract.h:14-33
增加 ADRENO825_CHIP_ID=0x44030000、ADRENO825_GMEM_BASE/BYTES（取自 M1 的 kMsmGetParam 实测，
未拿到前留 TODO 不写死）、ADRENO825_UBWC_VERSION=5、NM_GOP_SCANOUT_WIDTH=1280、
HEIGHT=2772、REFRESH_HZ=120，扩展 is_supported_adreno_chip。
运行 tools/verify_schemas.py 与 schema/tests/schema_layout_test.cpp 并把结果写到 evidence/W2/GPU/。
```

### M3 · 编译器接入 iOS 26 / 825 IR3

- **目标**：`cpp/air-to-nir/` 产出 825 IR3 并在 iOS 26.6.2 系统 metallib 上验证。
- **AI 任务**：把 `cpp/air-to-nir/` 编为 arm64e 静态库；`ir3_pipeline.cpp:11695/11714` 目标 chip 改 `0x44030000`、`air_cache.cpp:1469-1471` 默认 chip 改 825；保留 `HAVE_FUNC_ATTRIBUTE_PACKED=1` + `sizeof(nir_instr_type)==1`；用 `tools/precompile_corpus.py` 跑从 `094-95330-090.dmg.aea` / `094-97204-090.dmg.aea` 提取的 iOS 26.6.2 系统 metallib 语料，统计 825 PASS/拒绝分类。
- **验收**：0 crash、0 UB；给出 iOS 26 真实通过率（**禁止搬用 macOS 27.3 / 740 的 72.6%**）；核心框架缓存命中率记录。
- **留证**：`evidence/W3/GPU/m3-air-corpus.json`。

**P3 提示词**
```text
把 NativeMetal cpp/air-to-nir/ 编译为 iOS 26.6.2 arm64e 静态库，目标 chip_id=0x44030000。
必须保留 air_to_nir_internal.hpp:11-33 的 HAVE_FUNC_ATTRIBUTE_PACKED=1 与
static_assert(sizeof(nir_instr_type)==1)，保持零 libLLVM/零 Vulkan/零 metal2vulkan 依赖。
修改 ir3_pipeline.cpp:11695/11714 与 air_cache.cpp:1469-1471 的芯片目标，
用 tools/precompile_corpus.py 在 iOS 26.6.2 (23G90, V54AP) 系统 metallib 语料上重测，
输出 PASS/Contract-7 拒绝分类与缓存命中统计到 evidence/W3/GPU/m3-air-corpus.json。
不得沿用 macOS 27.3 / A740 的 72.6% 数据。
```

### M4 · 规划层移植到 825 布局

- **目标**：`rust/metal-plan` 的 GMEM/UBWC/tile/GOP 策略全部切到 825。
- **AI 任务**：`layout.rs:13-42` 增 825 分支（GMEM usable bytes 由 M1 实测、tile align/max 由 Mesa a8xx 定义核对、UBWC 5 与 min-access-length 32）；`layout.rs:1709-1718` 扫描输出校验允许 1280×2772；`PipelineCacheKeyInput`（`:1749-1805`）扩表；跑 `cargo test -p native-metal-plan` 与 7 个 `examples/emit_*_batch.rs`。
- **验收**：GMEM 超预算拒绝、UBWC 不合格拒绝、1280×2772 scanout 放行三类测试全通过。
- **留证**：`evidence/W4/GPU/m4-plan-tests.txt`。

### M5 · 新建 `cpp/pm4-a825`（最大工程量）

- **目标**：用 a8xx 寄存器定义重建 PM4 发射器，取代 `pm4-a740`。
- **AI 任务**：
  1. 从上游 Mesa（与 `manifests/mesa_pin.json` 对齐或独立 pin）取 `src/freedreno/registers/adreno/a8xx.xml`，用 `third_party/mesa-registers/xml/gen_header.py` 生成 `a8xx.xml.h` / `a8xx-pack.xml.h`，并把新 pin 写入清单。
  2. 抽离 `pm4_a740/include/pm4_a740/ib_writer.hpp` 与 `src/ib_writer.cpp` 的分段/契约/`.rd` 框架到 `cpp/pm4-a825`。
  3. 重写 `emitter.cpp`、`gmem_a740.cpp`、`ubwc_a740.cpp`、`descriptors_a740.cpp`、`sysmem_3d.cpp` 为 a825 版本：静态寄存器表按 a8xx 生成头、GMEM 按 M1 实测、UBWC 5、4 CCU/2 slice、1280×2772。
  4. 扩展 `tools/run_cpp_tests.py` 与 `pm4_a740_test.cpp` 为 a825 用例，用 `cffdump` 逐包比对 `.rd`。
- **验收**：ASan/UBSan 0 错；所有 PM4 包与 `cffdump` 一致；`NM_EMIT_ERR_UNSPLITTABLE_PASS` 行为保持；无 `A7XX` 寄存器残留。
- **留证**：`evidence/W5/GPU/`（生成头 SHA256、`.rd`、`cffdump` 对照）。

**P5 提示词**
```text
新建 cpp/pm4-a825，移植 NativeMetal cpp/pm4-a740 的工程框架但不继承任何 a7xx 硬件假设：
1) 从上游 Mesa 取 src/freedreno/registers/adreno/a8xx.xml，用仓库自带
   third_party/mesa-registers/xml/gen_header.py 生成 a8xx.xml.h 与 pack 头，记录 commit 与 SHA256；
2) 复用 IbWriter/SegmentedBatch/自动分段/NM_EMIT_ERR_UNSPLITTABLE_PASS/.rd 输出；
3) 删除 ib_writer.cpp:2402-2470 的 A7XX static_pkt4[] 表，按 a8xx 生成头重建 825 静态寄存器；
4) 按 4 CCU/2 slice、M1 实测 GMEM、UBWC 5 (qcom,min-access-length=32)、1280x2772 重写
   emitter/gmem/ubwc/descriptors/sysmem_3d；
5) 扩展 tools/run_cpp_tests.py 用 ASan/UBSan + cffdump 逐包验收，输出 evidence/W5/GPU/。
严禁出现 A7XX 寄存器宏、740 的 3MiB GMEM / UBWC 4.0 / 3048x2032 或 830 的 12MiB GMEM。
```

### M6 · AnnibaleGPU 传输后端

- **目标**：用 K90 `AnnibaleGPU` 替换 NativeMetal 的 `AGXAccelerator 0x4147` tunnel。
- **AI 任务**：新建 `AnnibaleTransport`（位于 `rust/backend-xnu-adreno/` 或新 crate），`IOServiceOpen(port, task, 0)` + `IOConnectCallStructMethod`，按 `AnnibaleGPU.cpp:119-131` 方法号映射 21 个 ABI 方法；`kMsmGetParam=0x40` 读取 M1 的 825 真值；保留 `arm64_clean_dcache_range` 等 cache 维护与 `status_page` 完成语义；实现 `ResourceLease`/`FenceToken` 到 `kMsmGemSubmit(0x46)` / `kMsmWaitFence(0x47)` 的桥接。
- **验收**：`MockXnuTransport` 测试全通过；真机能 `open → get_param → bo_alloc → submit（简单 clear）→ wait_fence`。
- **留证**：`evidence/W6/GPU/m6-transport.txt`。

### M7 · iOS 26 Metal 前端合流

- **目标**：以 K90 `annibalemetal.m` 为底座接入 M3–M6。
- **AI 任务**：保留 `_MTLDevice` 子类、`-initWithAcceleratorPort:`、`class_addProtocol(MTLDeviceSPI)` 与 4 个必需方法（`annibalemetal.m:1-60,905-975`）；把 `nm_v2_*` FFI 与 `NativeMetalPsoCache.hpp`/`RustPacBoundary.c` 设计接入其 command buffer 编码路径；`MTLDevice` 加载失败时仍返回仅答名称与 limits 的诚实设备对象（K90 原有策略）。
- **验收**：`MTLAddDevice` 不 fatal；`MTLCreateSystemDefaultDevice` 返回设备；`nm-gpubench` 基础场景 clear/draw/compute 通过且像素比对在容差内。
- **留证**：`evidence/W7/GPU/`（crash 日志、`nm-gpubench --json`）。

### M8 · 扫描输出、120Hz 与系统级稳定性

- **目标**：对接 `o10u_42_02_0a_dsc_vid` 1280×2772@120Hz、LHBM 与 WindowServer/backboardd。
- **AI 任务**：把 M4/M5 的 GOP 契约与 Turbo MDP（`0xae00000`）、DSC 面板时序对接；验证 UBWC 5 直接/companion 扫描输出；跑桌面/锁屏/滑屏/视频与 `nm-gpubench` 7 场景参数化到 1280×2772。
- **验收**：无 GPU panic/hang；帧率与温度留证；锁屏/桌面连续运行稳定。
- **留证**：`evidence/W8/GPU/`。

### M9 · 双系统引导与回退固化

- **目标**：并入混合路线 W0–W7 的总工程，固化回退开关。
- **AI 任务**：`adreno8=0` 可安全关 GPU；iOS/Android 双系统引导不互相破坏；把 M0–M8 的补丁与提示词汇总进 `Turbo4Pro-混合路线逐项映射与AI提示词.md` 的 S4 章节并做三遍验收。
- **验收**：三遍验收全通过，证据路径无空文件、无越界行号。

---

## 5. 实际执行记录（2026-12-28 17:05–17:15）与你需要做的事

### 5.1 本轮已实际落地

| 项 | 落盘位置 | 验证结果 |
|---|---|---|
| **P-GAP 结案** | `evidence/W1/GPU/P-GAP-825-寄存器真值报告.md`、`kgsl_probe.S`、`kgsl_probe_result.bin`、`kgsl-properties.txt`、`msm_kgsl.h.dl`、`freedreno_devices.py` | 真机 `IOCTL_KGSL_DEVICE_GETPROPERTY` 42 项属性直读 + Mesa 上游 `a8xx_825` 交叉一致；GMEM `0x04000000 / 0x260000` |
| **M0 建树** | `~/WorkBuddy/nativemetal-825`（`feat/adreno825-ios26`）、`evidence/W0/GPU/m0-baseline.txt` | `verify_schemas.py` / `verify_mesa_pin.py` / `cargo check --workspace` 三条 EXIT=0 |
| **M1 内核补丁** | `~/WorkBuddy/k90-825`、`evidence/W1/GPU/m1-adreno825-kernel.patch` | 3 文件 +38/-13；`annibale_gpu_dispatch.c` 无 A830 常量残留；未编译 XNU、未刷机 |
| **M2–M6 代码** | `~/WorkBuddy/nativemetal-825` commit `85667e3a`（13 文件 +496/-9） | `cargo test --workspace` 140 项全通过；`tools/run_cpp_tests.py` ASan/UBSan 全通过，含新增 `pm4_a825_test`；完整日志 `evidence/W1/GPU/m2-m6-build-validation.txt` |
| **现场全量补采** | `evidence/W1/GPU/{sysfs,debugfs,vendor-libs}/`、`getprop.txt`、`dmesg.txt`、`firmware-sha256.txt` | 5 份厂商 GPU `.so`、sysfs/debugfs、固件哈希留证 |

### 5.2 诚实边界：尚未跑通的部分

- **M3 硬阻塞**：NativeMetal 锁定的 Mesa `85fda3b36405` 的 IR3 后端仅支持 gen7（`fd_dev_gen == 7`），无 FD825/gen8。已新增 `NM_AIR_CHIP_ADRENO_825` 识别并显式拒绝在 gen7 后端上生成代码，**绝不把 740 IR3 冒充 825 使用**。
- **M5 硬阻塞**：`cpp/pm4-a825` 目前落地的是硬件真值层、防 A740/A830 泄漏门禁与 GMEM tile 预算；`cpp/pm4-a740` 47 文件的全量 PM4 发射器（静态寄存器表、UBWC 5、GMEM binning/resolve、descriptor）尚未分叉重建。
- **M6/M7/M8/M9**：`annibale.rs` 已落地方法号与参数 ABI 映射，但 IOKit `IOServiceOpen`/`IOConnectCallStructMethod` 真机联调、ObjC Metal 前端 825 合流、120Hz 扫描输出与双系统固化均需 XNU 真机环境。

### 5.3 需要你配合的事项（按优先级）

1. **XNU 真机启动与寄存器补读（解锁 M1 最后 4 个真值）**：把含本轮 `m1-adreno825-kernel.patch` 的 XNU 镜像用 `fastboot boot` 临时引导到 Turbo 4 Pro（`adreno8=1..N` 逐阶段），把屏幕/串口日志回传。目的：读出 `VA_START(0x0e)`、`VA_SIZE(0x0f)`、`UBWC_SWIZZLE(0x12)`、`MACROTILE_MODE(0x13)` 与 GMEM `MIN_LO/HI` 读回值，并验证 `kMsmGetParam=0x40` 全表。当前这 4 项在补丁中返回 `false`，绝不以 0 冒充。
2. **确认是否投入 Mesa gen8 pin 升级 + `pm4-a825` 全量分叉**：这是数万行级工程（M3+M5），完成后才可能真正点亮 Metal 渲染；在此之前本机可编译部分已全部就绪。
3. **路径提醒**：`/Users/ht/WorkBuddy/2026-12-26-13-53-43/` 中 8 份 Markdown 与 98 份证据已在 16:53 移至 `/Users/ht/Desktop/适配ios26/`；本文与之同目录，原引用 `evidence/Turbo4Pro/...` 均以该目录为根。

---

## 6. 三遍自检记录

| 遍 | 检查方法 | 结果 |
|---|---|---|
| 第 1 遍 内部一致 | 核对本文所有 `chip_id`、GMEM、UBWC、GOP、方法号、阶段顺序与 §0 进展看板一致 | 通过：明确区分「740/750 源码值」「830 已跑通值」「825 现场真值/待探测值」 |
| 第 2 遍 逐行溯源 | 对 §1–§3 中每个 `path:line` 在 `/tmp/k90_analysis/NativeMetal`、`/tmp/k90_analysis/repos/kernel` 与 `evidence/Turbo4Pro` 逐条核对 | 通过：`resource.rs:8-10`、`resource_contract.h:14-33`、`layout.rs:13-42,1709-1718,1749-1805`、`ib_writer.cpp:2395-2470`、`transport.rs:311-360`、`abi.rs:7,22-26,29-49`、`emitter.cpp:11605`、`annibalemetal.m:1-60,905-975`、`AnnibaleGPU.cpp:119-131,1096-1098`、`annibale_gpu_dispatch.c:64-88`、`adreno8_gpu.c:481-497`、DTB `:1206-1275` 全部吻合 |
| 第 3 遍 外部交叉 + 真机复验 | GitHub API 两仓 HEAD、Linux `cputype.h`、Mesa `freedreno_devices.py` `a8xx_825`、真机 KGSL `GETPROPERTY` 42 项属性、140 项 Rust 测试 + C++ ASan/UBSan | 通过：NativeMetal `main=19d7e705` → 分支 `85667e3a`、K90 `v0.3.9=f89be7c590`；GMEM `0x260000` 由 Mesa 与真机内核双源闭环；「2 MiB 外部参考」已纠正为精确 2432 KiB；M1 虚构 `GMEM_RANGE_MAX` 的表述已移除 |

**尚未验证（不猜值、不虚报）**：XNU 内核编译与真机刷入、825 `VA_START/VA_SIZE/UBWC_SWIZZLE/MACROTILE_MODE` 四项寄存器真值、gen8 IR3 编译通过率与 `pm4-a825` 全量发射器、iOS 26.6.2 系统 metallib 在 825 IR3 上的通过率、真机 120Hz 扫描输出与锁屏稳定性。
