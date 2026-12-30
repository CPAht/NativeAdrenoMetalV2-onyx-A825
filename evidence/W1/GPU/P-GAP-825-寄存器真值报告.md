# P-GAP 结案：Adreno 825 GMEM 与关键寄存器真值（真机现场直读）

> 取证时间：2026-12-28 17:07–17:10 GMT+8
> 设备：`onyx` / 红米 Turbo 4 Pro（`8b882c23`），Android 15 / Linux 6.6.118，`Adreno825`
> 结论：**GMEM 精确容量 = `0x00260000` = 2,490,368 B = 2432 KiB；GMEM GPU 基址 = `0x04000000`；chip_id = `0x44030000`；UBWC = 5；highest_bank_bit = 16；min_access_length = 32；UCHE_TRAP_BASE = `0x0001ffff_fffff000`。**
> 这两项不再是「待 XNU 内核探测」的猜测值，而是真机运行内核给出的实测值；M1 在 XNU 侧仍应回读 `GEN8_UCHE_CCHE_GC_GMEM_RANGE_MIN_LO/HI` 做交叉校验。

## 1. 取证方法与可复现命令

Android 用户态虽无 `/dev/mem`（`# CONFIG_DEVMEM is not set`），但高通 KGSL 提供 UAPI `IOCTL_KGSL_DEVICE_GETPROPERTY` 直接向运行中的 GPU 内核查询寄存器派生的硬件属性。

- UAPI 依据：`msm_kgsl.h.dl:327-369`（`KGSL_PROP_*`）、`:555`（`#define KGSL_IOC_TYPE 0x09`）、`:568-575`（`struct kgsl_device_getproperty` 24 B，`_IOWR(0x09, 0x2, 24) = 0xC0180902`）、`:266-283`（`struct kgsl_devinfo`）。
- 探测程序：`kgsl_probe.S`（aarch64 纯 syscall 静态 ELF，无 NDK 依赖；编译命令 `clang --target=aarch64-linux-android -c` + `ld.lld -static`），运行 `/data/local/tmp/kgsl_probe`。
- 原始输出：`kgsl_probe_result.bin`（42 条记录 × 144 B = 6048 B）；解析表：`kgsl-properties.txt`。
- 与 `libgsl.so` 字符串交叉印证：`Failure %d getting GMEM size from kernel`、`Failure %d getting GMEM base from kernel`、`Error %d attempting to get GMEM_VABASE property`、`Error %d attempting to get KGSL_PROP_UCHE_TRAP_BASE property`、`pm4cc_gpu_gmem_size`、`pm4cc_gpu_gmem_base`。

## 2. 现场实测真值表

| KGSL_PROP | 值（现场直读） | 解释 |
|---|---|---|
| `DEVICE_INFO 0x01` | `device_id=0x1`, `chip_id=0x44030000`, `mmu_enabled=0x1`, `gmem_sizebytes=0x00260000` | `gmem_size = 2432 KiB`；`gmem_gpubaseaddr` 在新内核已置 0，改用 `UCHE_GMEM_VADDR` |
| `UCHE_GMEM_VADDR 0x13` | `0x04000000` | **GMEM GPU 基址**（GMEM 区间 `0x04000000..0x04260000`） |
| `UCHE_TRAP_BASE 0x2F` | `0x0001ffff_fffff000` | UCHE trap 基址；配合 `DEVICE_BITNESS=48` |
| `HIGHEST_BANK_BIT 0x17` | `0x10` = 16 | 最高 bank 位 |
| `DEVICE_BITNESS 0x18` | `0x30` = 48 | GPU VA 位宽 |
| `MIN_ACCESS_LENGTH 0x1A` | `0x20` = 32 | 与 DTB `qcom,min-access-length=32` 一致 |
| `UBWC_MODE 0x1B` | `0x5` | 与 DTB `qcom,ubwc-mode=5` 一致 |
| `GPU_MODEL 0x29` | `"Adreno825"` | 型号确认 |
| `VK_DEVICE_ID 0x2A` | `0x44030000` | Vulkan device id |
| `SPEED_BIN 0x25` | `0xf2` | 速度 bin |
| `UCODE_VERSION 0x15` | `0x1500081`, `0x1500022` | 微码版本 |
| `IS_RAYTRACING_ENABLED 0x2D` | `1` | 硬件光追可用 |
| `IS_FASTBLEND_ENABLED 0x2E` | `1` | |
| `IS_AQE_ENABLED 0x30` | `1` | 与 `gen80000_aqe.fw` 对应 |
| `IS_LPAC_ENABLED 0x2B` | `1` | |
| `MMU_ENABLE 0x06` | `1` | |
| `DEVICE_SHADOW 0x02` | `gpuaddr=0xeffff000`, `size=0x8000`, `flags=0x204` | shadow memstore |

`-19 (ENODEV)` / `-22 (EINVAL)` 的属性为该内核版本不支持或需子类型参数（如 `0x27 QUERY_CAPABILITIES` 需 `struct kgsl_capabilities`），不构成缺口。

## 3. 与 Mesa 上游逐位交叉核对

Mesa `freedreno_devices.py:1571-1588`（存档 `freedreno_devices.py`）：

```python
GPUId(chip_id=0xffff44030000, name="Adreno (TM) 825"),
[ a7xx_base, a7xx_gen3, a8xx_base, a8xx_gen1, a8xx_vpc_cache_med ]
gmem_size = 2432 * 1024      # == 0x260000，与现场 KGSL 完全一致
num_ccu = 4, num_slices = 2
tile_align_w = 64, tile_align_h = 32
tile_max_w = 16384, tile_max_h = 16384
num_vsc_pipes = 32, cs_shared_mem_size = 32 * 1024
wave_granularity = 2, fibers_per_sp = 64 * 2 * 32
gmem_ccu_color_cache_fraction = EIGHTH, gmem_per_ccu_color_cache_size = 16 KiB
gmem_ccu_depth_cache_fraction = FULL,   gmem_per_ccu_depth_cache_size = 256 KiB
gmem_vpc_attr_buf_size = 48 KiB, pos = 24 KiB, bv_pos = 24 KiB
```

**现场内核 `0x260000` 与上游 Mesa `2432 * 1024` 完全一致**，P-GAP 的 GMEM 精确容量由两条独立权威来源闭环确认。此前外部参考的「2 MiB」为近似值，应废弃；「12 MiB」属 Adreno 830，严禁使用。

## 4. 对 K90 v0.3.9 硬编码的直接纠偏

| 项目 | K90 `annibale_gpu_dispatch.c:64-88` / `adreno8_gpu.c:481`（830） | 825 真值（本报告的实测） |
|---|---|---|
| `CHIP_ID` | `0x44050001` | **`0x44030000`** |
| `GPU_ID` | `830` | **`825`** |
| `GMEM_SIZE` | `0xc00000`（12 MiB） | **`0x260000`（2432 KiB）** |
| `GMEM_BASE` | `0x04000000` | **`0x04000000`（现场 UCHE_GMEM_VADDR 证实相同，但仍改为探测值）** |
| `UBWC_VERSION` | `4` | **`5`**（`qcom,ubwc-mode=5`, `KGSL_PROP_UBWC_MODE=5`） |
| `CCU / slice` | `6 / 3` | **`4 / 2`** |
| `tile_align` | `96 × 32` | **`64 × 32`** |
| `HIGHEST_BANK_BIT` | 830 配置 | **`16`** |
| `UCHE_TRAP_BASE` | 830 配置 | **`0x0001ffff_fffff000`** |
| `MIN_ACCESS_LENGTH` | 830 配置 | **`32`** |

## 5. 仍须 XNU 侧回读校验的项（不猜值）

1. `GEN8_UCHE_CCHE_GC_GMEM_RANGE_MIN_LO/HI (0xf08/0xf09)` 与 `GMEM_RANGE_MAX`：XNU 起来后应回读确认 `MIN_LO=0x04000000`、`MAX=0x04260000`（或物理映射等价范围），与本报告交叉验证。
2. `MSM_PARAM_VA_START(0x0e)/VA_SIZE(0x0f)/UBWC_SWIZZLE(0x12)/MACROTILE_MODE(0x13)`：KGSL UAPI 无直接对应公开属性，M1 在 `gpu_register_config()` 读寄存器后经 `annibale_gpu_parameter()` 暴露。
3. 825 的 UBWC swizzle 与 macrotile 具体编码：Mesa `a8xx` 与高通 `libgsl.so` 可作静态参考，最终以 XNU 寄存器读值为准。

## 6. 留证清单

- `kgsl_probe.S` / `kgsl_probe_result.bin` / `kgsl-properties.txt` / `msm_kgsl.h.dl`
- `freedreno_devices.py`（Mesa `main` 上游原件，`a8xx_825` 定义）
- `sysfs/all-sysfs.txt`、`sysfs/list.txt`、`debugfs/globals.txt`、`debugfs/events.txt`
- `getprop.txt`、`dmesg.txt`、`firmware-list.txt`、`firmware-sha256.txt`
- `vendor-libs/{libgsl.so,libadreno_utils.so,libEGL_adreno.so,libGLESv2_adreno.so,libar-gsl.so}`
