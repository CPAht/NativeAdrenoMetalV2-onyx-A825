# T2 第一步：A8XX 描述符 / UBWC5 布局 / 格式表（Mesa 85fda3b 对拍，2026-12-30）

> 基线：Mesa `85fda3b36405bcaea8bffc64aa4f2651dc90770d`（FD825 `0x44030000`），对拍源码为 `src/freedreno/fdl/fd6_layout.c`、`src/freedreno/vulkan/tu_sampler.cc`、`src/freedreno/fdl/fd6_view.cc`、`src/freedreno/common/fd6_gmem_cache.h` 与 `freedreno_devices.py:1396-1428`。
> 全部结论来自本机 host（macOS x86_64，g++ 20 / ASan+UBSan）实际编译与运行；**主机对拍通过 ≠ 真机原生 A825 栈跑通**。本轮未上机，也没有 `cffdump` 交叉校验。
> 续篇（T2.2 GMEM 常量同步 + FD825 GMEM tile / VSC binning planner）：[`T2-gmem-planner-20261230.md`](T2-gmem-planner-20261230.md)。

---

## 0. 结论先行

1. **A8XX 描述符打包器已落地并逐比特对拍**：`descriptors_a825.h/.cpp` 覆盖 64B 纹理/图像/YCbCr/buffer 描述符、SSBO / R8_UINT buffer / UBO、safe null 描述符与 16B sampler 描述符；对 Mesa 85fda3b 生成的 26 个 texture、5 个 buffer、8 个 sampler golden 加 null/UBO/负例**全部逐比特一致**。
2. **UBWC5 / 图像布局计算器已落地并对拍**：`ubwc_a825.h/.cpp` 完整移植 FD825 `fdl6_layout_image`；58 个 Mesa golden 用例、2461 项检查**逐位一致**（含 linear fallback、D/S `tile_all`、3D min layer size、3D+mip 禁 UBWC、MSAA blocksize 特例、r8g8、NV12/D32S8 平面模型、UBWC flag 前置布局）。变异测试（把 cpp==2 的 `pitchalign_rel` 由 2 改 1）立即触发 8+ 项失败，证明 golden 有鉴别力。
3. **格式属性表为实测而非手抄**：`format_probe` 遍历 128 个 `NmPixelFormat`，120 个单平面/可映射格式的 blocksize、ncomp、depth/stencil 属性由 Mesa `util_format` 直接读出并生成 `ubwc_a825.cpp` 的 `kFormats[120]`；`NONE / GBGR422 / BGRG422 / YCBCR_P010` 返回不支持。
4. **FD825 GMEM 真值已取到并已同步（T2.2）**：`fd_dev_info_raw(0x44030000)` + `fd6_calc_gmem_cache_offsets` 给出 `usable_gmem = 0xF0000`（983,040 B），与仓内旧常量 `0x23B000` 冲突；T2.2 已按 Mesa 公式把 `pm4_a825_hw.h` / `pm4_a825_test.cpp` / `rust/metal-plan/src/layout.rs` 三处同步为 `0xF0000`，`run_cpp_tests.py` 全 PASS、`cargo test --workspace` 140 项 ok，详见 [`T2-gmem-planner-20261230.md`](T2-gmem-planner-20261230.md) §1。
5. **T2 未完成**：gmem planner（`gmem_a825`）、`sysmem_3d`、MSAA/MRT 发射、描述符接入 PM4 state 包尚未做；`pm4-a825` 目前仍只有 S5 的 39 dword sysmem A2D clear 发射器。

---

## 1. 对拍方法与可复现 oracle

独立工作树 `/Users/ht/WorkBuddy/mesa-gen8-a825-t1/`（不污染 Turnip 原树）。所有 golden 均由 `oracle/build.sh` 调用 Mesa 85fda3b 自身源码/生成头产出，完整副本在 [`evidence/T2-a8xx-descriptors/`](../evidence/T2-a8xx-descriptors/)：

| oracle | 对拍对象（Mesa 源） | 产物 |
|---|---|---|
| `oracle.cpp` | `fd6_view.cc` — `fdl6_view_init<A8XX>` / `fdl6_buffer_view_init` / `tu_descriptor_set.cc` buffer 描述符 | `oracle-golden.txt`（26 tex + 5 buf） |
| `sampler_oracle.cpp` | `tu_sampler.cc` A8XX 分支（A8XX 表达式经 `a8xx_descriptors.xml.h` builder） | `oracle-golden.txt` 末尾 8 samp |
| `layout_oracle.cpp` | `fd6_layout.c` — `fdl6_layout_image` + `freedreno_layout.c` | `layout-golden.txt`（58 用例 / 217 行） |
| `format_probe.cpp` | `util_format` 描述表 | `format-props.txt`（123 行） |
| `gmem_probe.cpp` | `freedreno_devices.py` FD825 表 + `common/fd6_gmem_cache.h` | `gmem-probe.txt` |

`verify_mesa_pin.py` 现校验 **13 个** Mesa XML 生成头（新增 `a8xx_descriptors.xml.h`、`a8xx_enums.xml.h`），对 pin `85fda3b36405…` 逐字节重生成 PASS。`mesa_a825_regs.hpp` 增补 `#include "a8xx_enums.xml.h"` 与 `"a8xx_descriptors.xml.h"`。

---

## 2. 描述符打包器 `descriptors_a825`

新增源码（`source/nativemetal-825/cpp/pm4-a825/`）：

| 文件 | 行数 | 内容 |
|---|---:|---|
| `include/pm4_a825/descriptors_a825.h` | 202 | 枚举（tex type/filter/mip/addr/border/swizzle）、`NmA825TextureDescParams`、`NmA825SamplerDescParams` 与 8 个 `nm_a825_pack_*` 接口（C11/C++20 ABI） |
| `src/descriptors_a825.cpp` | 1132 | 全部打包实现，位域来自 `a8xx_descriptors.xml.h` 的 `A8XX_TEX_DESC_*` / `A8XX_TEX_SAMP_*` builder |
| `include/pm4_a825/fail_site.hpp` | 42 | 失败点宏（`NM_EMIT_FAIL` 站点记录），供 emitter/ubwc/descriptors 共用 |
| `tests/pm4_a825_descriptors_test.cpp` | 859 | 内嵌 `oracle-golden.txt`，逐 dword 断言 + 负例 |

接口：

- `nm_a825_pack_buffer_descriptor`（64B SSBO：`FMT6_16_UINT`、`INSTANCE_DESC_BASE_LO/HI`、`STRUCTSIZETEXELS=1`、`NUM_ELEMENTS=size/2`；**A8XX 无 A7XX SSBO 仿真字**，d7/d8/d11/d12 保持 0）
- `nm_a825_pack_buffer_u8_descriptor`（64B `R8_UINT` buffer texture）
- `nm_a825_pack_ubo_descriptor`（A6XX_UBO 在 A8XX 不变）
- `nm_a825_pack_texture_descriptor` / `_ex`（64B 纹理/图像/YCbCr/buffer 描述符；`_ex` 带 4 通道 swizzle 与 `min_lod_clamp`→d9 `MIN_LOD_CLAMP`）
- `nm_a825_pack_null_texture_descriptor`（safe null：`FMT6_8_8_8_8_UNORM` + `TILE6_LINEAR` + `TEX_BUFFER` + 全 ZERO swizzle，d1 只写 TYPE，未绑定槽位 sam/isam 不触内存）
- `nm_a825_pack_sampler_descriptor`（16B `A8XX_TEX_SAMP_0..3` 写入 64B 槽，d4..d15 清零）

关键布局字段语义（`fd6_view.cc:355-440` 对照，已在测试中逐字段覆盖）：

- UBWC：`gpu_va` 是 **flag 区之后的 pixel base**（`fdl_surface_offset = base + ubwc_layer_size * layers`），flag VA 单独给；d4 FLAG/FLAG_LO、d5 FLAG_HI + `FLAG_BUFFER_PITCH`(=ubwc_pitch)、d7 `ARRAY_SLICE_OFFSET`(4K 单位) / 3D `MIN_ARRAY_SLICE_OFFSET`、d8 `FLAG_ARRAY_PITCH` + `LOGW/LOGH`（`ceil_log2(ceil_div(w, ubwc_block_w))` 等，按传入 w/h）。
- 2-plane YCbCr：`plane1_gpu_va` 为 U 平面；3-plane 的 `plane2_gpu_va=0` 时与 Mesa 一致取 `base_addr[2]=iova`（`layouts[2]` 为零槽）；`chroma_midpoint_x/y` → `UV_OFFSET_H/V = 0.25`。
- 行/层偏移：d6 `TEX_LINE_OFFSET`(pitch×8 bits) 与 `MIN_LINE_OFFSET = pitchalign − 6`；d7 `ARRAY_SLICE_OFFSET = layer_size`（4K 单位）。

---

## 3. UBWC5 / 布局计算器 `ubwc_a825`

| 文件 | 行数 | 内容 |
|---|---:|---|
| `include/pm4_a825/ubwc_a825.h` | 171 | 常量（`LAYOUT_MAX_MIP_LEVELS=15`、`MAX_ARRAY_LAYERS=2048`、`MAX_DIM=16384`、`LINEAR_FALLBACK_TEXELS=16`、`UBWC_TILE_W_ALIGN=64`、`UBWC_TILE_H_ALIGN=16`、`UBWC_MIP_TILE_H_ALIGN=64`、`UBWC_PLANE_ALIGN=4096`、`TILED_BASE_ALIGN=4096`、`LINEAR_BASE_ALIGN=64`）、`NmA825ImageLayoutParams/Slice/Layout`、`NmA825UbwcFormatInfo` 与 5 个函数 |
| `src/ubwc_a825.cpp` | 655 | 实测格式表 `kFormats[120]`、平面模型解析、UBWC blocksize、`nm_a825_ubwc5_format_info`、`nm_a825_compute_image_layout`（完整 `fdl6_layout_image` 移植）、`nm_a825_image_layer_stride/pixel_offset/ubwc_offset` |
| `tests/pm4_a825_ubwc_test.cpp` | 685 | 内嵌 `layout-golden.txt`，58 用例 × 逐字段比对（2461 checks）+ 约 60 项格式属性 + 负例/溢出/helper 越界 |

函数：`nm_a825_ubwc5_format_info(fmt, plane, samples, out)`、`nm_a825_compute_image_layout(params, out)`、`nm_a825_image_layer_stride/pixel_offset/ubwc_offset`。

移植的 Mesa FD825 规则（均有 golden 用例直接卡住）：

| 规则 | 要点 | 对拍用例示例 |
|---|---|---|
| cpp / cpp_shift | `cpp = blocksize × samples`，`cpp_shift = ctz(cpp)`；非 2 幂 cpp 禁 UBWC | `rgba8_msaa2_ubwc_64`、`r8g8_linear_64` |
| UBWC blocksize | cpp 1/2/4→16×4，8→8×4，16→4×4，32→4×2，64/128→无；特例 r8g8→16×8，NV12/Y8 plane0→32×8，MSAA(cpp_base≤2) 2→8×4、4→4×4、8→4×2 | `rg8_ubwc_256`、`r16f_tiled_64`、`y8_plane0_ubwc_256`、`r8_msaa4_ubwc_64` |
| UBWC 禁用条件 | depth0>1 且 mips>1；`width0 < lf_thresh`（`=16×block_width`，FD825 有 linear mipmap threshold）且非 D/S 时 `tile_mode=LINEAR`；D/S `tile_all=1`；FD825 有 linear mipmap fallback，UBWC 不强制 `tile_all` | `rgba8_ubwc_256_3d_mip2`、`z32f_tiled_15_small`、`astc8x8_tiled_127_fallback` |
| 对齐 | `tile_mode≠0`：`pitchalign_rel=cpp_shift`、`heightalign=16`；r8g8 或 cpp==1：`pitchalign_rel=1,heightalign=32`；cpp==2：`pitchalign_rel=2`；`base_align=4096`。LINEAR：`base_align=64, pitchalign_rel=cpp_shift, heightalign=1`。`pitchalign = pitchalign_rel+6`（= 描述符 `MIN_LINE_OFFSET+6`） | `r16f_tiled_64`、`r8g8_linear_64`、`rgba16f_linear_64` |
| UBWC meta | mips>1 时高对齐 64，否则 16；`ubwc_width0=align(ceil_div(uw,bw),64)`、`ubwc_height0=align(ceil_div(uh,bh),h_align)`；每层 meta slice `align(meta_pitch×meta_height,4096)` | `rgba8_ubwc_1024_mip8`（`ubwc_layer_size=45056`）、`rgba8_ubwc_1024_mip11_full` |
| level 循环 | 每层 `u_minify`；`level_linear = !tile_all && width<lf_thresh`；末层 nblocksy 对齐 4；3D 后续层 `min( u_minify(size0,2·l), 条件定格 )` | `rgba8_tiled_16_mip5`、`rgba8_tiled_3d_mip3`（lvl1 `size0=8192`） |
| layer_first / UBWC 前置 | `layer_size=align64(size,4096)`；UBWC 时 `ubwc_total=ubwc_layer_size×layers×depth0`，所有 pixel slice offset 加 `ubwc_total` 且总 size 加上它（flag 区在 BO 偏移 0） | `rgba8_ubwc_128_mip3_array2`、`rgba8_ubwc_1024_mip8` |
| 平面模型 | `NM_FMT_YCBCR_420V/420F`：plane0=`Y8_UNORM`（UBWC 32×8）、plane1=`R8G8_UNORM`（r8g8→16×8）；`D32S8`：plane0=Z32F、plane1=S8_UINT；单平面格式 plane1/2 报错 | `nv12_y_ubwc_1280x720`（`ubwc_layer_size=8192`）、`nv12_chroma_ubwc_640x360` |
| 溢出保护 | u32 累加/尺寸运算用 bounds 检查，超限返回 `NM_EMIT_ERR_BOUNDS_OVERFLOW`，不静默回绕 | 负例 `16384² RGBA32F` |
| 参数校验 | null/保留位非零/非法 is3d/ubwc/tile_mode 1、2/宽高 0 或 >16384/2D depth>1/mips>15/layers>2048/samples∉{1,2,4,8}/未知格式/NONE、P010、BGRG422/plane 越界 → 明确错误；0 宽高深归一化为 1 | `run_negative_checks()` |

格式表实测结论：128 个 `NmPixelFormat` 中 120 个单平面可映射；BC1–BC5/BC6/BC7 在 Mesa 26 中映射为 `DXT*/BPTC_*` 命名（由 `format_probe` 编译实证）；`NM_FMT_RGB9E5_FLOAT` 4B/4comp；`RG11B10_FLOAT` 3comp；`DEPTH32_FLOAT_STENCIL8` blocksize 8、ds=1，按 D32S8 双平面模型单独处理而非入表；`NM_FMT_NONE/GBGR422/BGRG422/YCBCR_P010` 不支持（P010 在 Mesa util_format 无对应，返回 `UNSUPPORTED_FEATURE`）。

`tools/run_cpp_tests.py` 已接入：

- `ubwc_a825.cpp + pm4_a825_ubwc_test.cpp`（ASan/UBSan、`-Wall -Wextra -Werror`）
- `descriptors_a825.cpp + pm4_a825_descriptors_test.cpp`
- C11 ABI 头检查扩展为同时 include `pm4_a825_hw.h` / `descriptors_a825.h` / `ubwc_a825.h`（gcc `-std=c11 -Wall -Wextra -Werror`）

最新一次全套日志见 [`evidence/T2-a8xx-descriptors/run_cpp_tests.log`](../evidence/T2-a8xx-descriptors/run_cpp_tests.log)（a740、compiler_shim、a825 hw、a825 emitter、a825 descriptors、a825 ubwc、C11 两个 ABI 检查全 PASS）。

---

## 4. FD825 GMEM 真值（`gmem_probe`）与旧常量裁决

`gmem_probe.cpp` 对 `fd_dev_info_raw(0x44030000)` + `fd6_calc_gmem_cache_offsets(info, 0x260000, …)` 实测（完整输出 [`evidence/T2-a8xx-descriptors/gmem-probe.txt`](../evidence/T2-a8xx-descriptors/gmem-probe.txt)）：

```text
chip=8 num_ccu=4 num_slices=2 tile_align=64x32 tile_max=16384x16384 vsc=32 cs_shared=32768
props: sysmem cc=131072 dc=262144 attr=131072 pos=49152 bvpos=24576
props: gmem   cc=16384  dc=262144 attr=49152  pos=24576 bvpos=24576 frac c=3 d=0
gmem=2490368 -> usable_gmem=983040 (0xf0000)
  gmem:   depth_ccu_off=983040  color_ccu_off=2031616 vpc_pos_off=2097152/24576 vpc_attr_off=2195456/49152 vpc_bvpos_off=2392064/24576 dcsz=262144 ccsz=16384
  sysmem: depth_ccu_off=98304   color_ccu_off=1146880 vpc_pos_off=1671168/49152 vpc_attr_off=1867776/131072 vpc_bvpos_off=2392064/24576 dcsz=262144 ccsz=131072
```

即 gen8 分支：`usable_gmem = gmemsize − 4 × (vpc_bvpos 24576 + vpc_attr 49152 + vpc_pos 24576 + color_cache 16384 + depth_cache 262144) = 0x260000 − 4×376832 = 0x260000 − 0x170000 = 0xF0000`。

**与仓内旧常量的冲突（裁决）**：

| 位置 | 旧值 | 来源/推算 | 本轮裁决 |
|---|---|---|---|
| `cpp/pm4-a825/include/pm4_a825/pm4_a825_hw.h` `NM_A825_GMEM_USABLE_BYTES` | `0x23B000` | 旧推算：仅减 4×16K + 48K + 24K + 24K（漏掉 depth cache 262144×4，且 VPC 三块只减一次、color cache 未按 4 CCU） | **与 Mesa FD825 表 + gen8 `fd6_calc_gmem_cache_offsets` 实测不符** |
| `rust/metal-plan/src/layout.rs:17-38` | `0x23B000` | 同上 | 同上，需同步 |
| `tests` 内期望值 | 依 `0x23B000` | 同上 | 需改为 `0xF0000`（并在测试注释记录出处） |

**后续动作（已在 T2.2 执行）**：按「不猜改、不静默改」原则，T2.1 只记录新真值及其可复核来源（Mesa `freedreno_devices.py:1396-1428` 的 FD825 表 + `common/fd6_gmem_cache.h` 的 `fd6_calc_gmem_cache_offsets` + 本机 `gmem_probe` 实测）；T2.2 已同步 `pm4_a825_hw.h`、`pm4_a825_test.cpp`、`rust/metal-plan/src/layout.rs` 并用 `run_cpp_tests.py` 与 `cargo test --workspace`（140 ok）复跑（`verify_rust_cpp_e2e.py` 仍被本机缺 `cffdump` 阻塞）。上机后仍以 KGSL `gpu-model`/GMEM probe 交叉复核（diag45a 已给 `0x260000` 总量，未给 usable 分区）。
注：探针中第二行 `gmem=0x200000` 是灵敏度对照（非设备真值），该尺寸下 sysmem `depth_ccu_offset` 出现下溢（`4294672384`），说明 Mesa 公式按真实 16 MiB 分区假设书写，不可外推到任意 gmemsize；记录在案，不作为真值。

---

## 5. 诚实边界

1. **仅主机对拍**：没有上机 `[NM-V2]` 证据，没有 `cffdump` 反汇编交叉校验（本机无 cffdump）；golden 是 Mesa 同源产出，能证明「与 Mesa 一致」，不能证明「硬件一定接受」。
2. **描述符打包器不等于 PM4 发射**：`descriptors_a825` 只产出 64B/16B 描述符 dword，尚未接入 `SET_*_BUF`/bindless 基址/状态包；`pm4-a825` 发射器仍是 S5 的 39 dword sysmem A2D clear。
3. **GMEM 常量已在 T2.2 同步**：`0x23B000` 旧值已从 `pm4_a825_hw.h`、`pm4_a825_test.cpp`、`rust/metal-plan/src/layout.rs` 清除，三处统一为 `0xF0000` 并带出处注释；`cargo test --workspace` 140 项通过。
4. **格式表 120 项**：`depth32f-stencil8` 不在 `kFormats`（双平面路径处理）；`P010` 等 4 个格式不支持；`NM_FMT_Y8` 仅作为 `YCBCR_420V/420F` plane0 使用，独立 `Y8` 纹理需通过 420V plane0 建模。
5. **`ubwc_a825` 仅算布局**：不生成 PM4，也不写 UBWC flag 区内容（swizzle 6 的数据面填充由后续 emitter/清屏路径负责）；`nm_a825_image_*` 只做布局查询与越界返回 0。
6. **T2 未完**：gmem planner、`sysmem_3d`、MSAA/MRT、per-tile state 与描述符→PM4 接线都还没做。

---

## 6. 下一步（T2 续）

1. ~~GMEM 常量同步~~ **已完成（T2.2）**：见 [`T2-gmem-planner-20261230.md`](T2-gmem-planner-20261230.md) §1。
2. ~~`gmem_a825.h/.cpp`~~ **已完成（T2.2，仅规划层）**：`gmem_a825` 按 Mesa `tu_pass.cc`/`tu_util.cc` 实现双 layout + VSC pipe + divisor 1..6，33 用例 31,943 项 golden 一致（`T2-gmem-planner-20261230.md` §2-3）。**尚未发射 PM4**。
3. **GMEM binning PM4 发射**：`SET_BIN_SIZE` / `VSC_PIPE_CONFIG` / binning pass / tile begin/end / resolve；把 `descriptors_a825`/`ubwc_a825`/`gmem_a825` 接入 PM4 状态发射。
4. **`sysmem_3d` 与 MSAA/MRT**：按 A8XX 真值移植/重写 `cpp/pm4-a740/src/sysmem_3d.cpp`（5335 行）与 MRT 状态。
5. **Linux 侧 `cffdump`** 交叉校验 PM4 包等价性（本机 macOS 暂缺）。
