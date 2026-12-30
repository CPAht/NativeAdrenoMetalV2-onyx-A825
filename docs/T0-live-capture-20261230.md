# T0 真机只读补采报告（2026-12-30 21:36–21:41，Android 运行态）

> **采集性质**：全程 `adb shell` 只读，未写分区、未改 sysfs、未改显示模式、未启停应用。原始输出逐项落盘于 [`evidence/T0-live-20261230/`](../evidence/T0-live-20261230/)（35 个文件）。
> **设备**：`8b882c23`，`product:onyx` / `model:25053RT47C`；`uid=0(root) ... context=u:r:ksu:s0`。
> **当前引导栈**：原厂 Android（`Linux 6.6.118-android15-8-g0908354dac1b-ab16143355-4k`），**不是** iOS/RAM-only。因此 T0 取得的是**原厂固件与硬件真值裁决**，iOS 侧现场读回仍需下一次 `fastboot boot` 上机。

---

## 1. 四项关键裁决（T0 的核心产出）

| # | 悬案 | 现场裁决 | 一手证据 | 对 NativeAdrenoMetalV2 的意义 |
|---|---|---|---|---|
| **1** | SMMU CB `ACTLR`：本地 `0x303` vs `defixoff` `0x32b` | **原厂 DTB = `0x32b`**（CB0 全局项 `0x3ff`） | `evidence/T0-live-20261230/17-dt-gmu-smmu.txt`：`qcom,actlr = 00000000000003ff 0000032b`；与 `reference/hakios-onyx-27.2/drivers/board/adreno_a8xx.c:919` `#define SMMU_ACTLR_ONYX 0x32bu` 一致 | 本地 `adreno8_smmu_private.h:19` `SMMU_GPU_ACTLR 0x303u` 注释来自 Linux `arm-smmu-qcom.c` 通用值，**与本机原厂不符**。`0x303 → 0x32b` 增加 bit3 (`0x8`) 与 bit5 (`0x20`)；下一步单变量 A/B，不盲改 |
| **2** | speed-bin fuse 属于哪一档 pwrlevel | **`0x00f2 = 242` → `bin 2`** | `26-speed-bin-fuse.txt`：`/sys/devices/platform/soc/221c8000.qfprom/qfprom16/nvmem` 偏移 `0x138` 读回 `f2 00`；DT `gpu_speed_bin@138` `bits=<0x9>`, `reg=<0x138 0x2>`；`25-pwrlevels-detail.txt` 三档 `qcom,speed-bin` = `0x0 / 0xd8 / 0xf2` | `bin 2` 的 11 档频率 `[1150,1100,1050,937,873,763,688,644,510,362,264] MHz` 与 `02-kgsl.txt` sysfs `freq_table_mhz` **逐档完全一致**，闭环。`bin 1` 为 9 档最高 1025 MHz，不适用本机 |
| **3** | GPU 固件家族与文件名 | **四个固件名与本地内核全部一致** | `15-dmesg-gpu.txt` 实际加载链：`gen80000_sqe.fw` (111,892 B)、`gen80000_aqe.fw` (25,340 B) from `/vendor/firmware`；`gen80600_gmu.bin` (88,964 B) from `/vendor/firmware`；`gen80000_zap.mbn` (12,088 B) from `/odm/firmware` | 印证 `adreno8_gmu.c:306-371` 的 onyx `gen80600` 优先别名与 `adreno8_gpu.c:263` / `adreno8_zap.c:141` 的文件名，固件侧无缺口 |
| **4** | GMU 频率表 / DAC/时钟真值 | **`{0, 500 MHz, 650 MHz}`** | `17-dt-gmu-smmu.txt`：`qcom,gmu-freq-table = 1dcd6500 26be3680`；`adreno8_cx.c:181` `adreno8_gmu_hz[3] = {0, 500000000, 650000000}` | 本地 GMU 频率常量与现场 DT 完全一致 |

---

## 2. 现场真值总表（逐项可查原始文件）

### 2.1 SoC / GPU 身份

| 项 | 现场值 | 证据文件 |
|---|---|---|
| `compatible` | `qcom,adreno-gpu-gen8-6-0`, `qcom,kgsl-3d0` | `16-dt-kgsl3d0.txt` |
| `qcom,chipid` | `44030000`（BE → `0x44030000`） | `16-dt-kgsl3d0.txt` |
| `qcom,gpu-model` | `Adreno825`（`gpu_model` sysfs 同） | `16-dt-kgsl3d0.txt`, `02-kgsl.txt` |
| `qcom,ubwc-mode` | `00000005` (= 5，UBWC 5.0) | `16-dt-kgsl3d0.txt` |
| `qcom,min-access-length` | `0x20` (32 B) | `16-dt-kgsl3d0.txt` |
| `soc_id` / `hw_platform` / `platform_version` | `655` / `MTP` / `65536` | `18-debugfs-socinfo.txt` |
| Android / GPU HAL | Android 17 (SDK 37)；`com.qualcomm.qti.gpudrivers.sun.api35` `0.1.0` (versionCode 4096) | `00-id.txt`, `11-gpu-hal.txt`, `23-gpu-hal-version.txt` |

### 2.2 MMIO / 中断 / SMMU

| 项 | 现场值 | 证据文件 |
|---|---|---|
| GPU `reg` 块 | `0x03d00000/0x400000` (kgsl_3d0_reg_mem), `0x03d50000/0x10000` (rscc), `0x03d610000/0x30000` (cx_dbg), `0x03d9e0000/0x20000` (cx_misc), `0x10900000/0x80000` (qdss_gfx), `0x10048000/0x800` (qdss_etr), `0x10b05000/0x1000` (qdss_tmc) | `16-dt-kgsl3d0.txt` |
| GMU `reg` 块 | `0x3d37000/0x68000` (gmu), `0x3d40000/0x10000` (gmu_ao_blk_dec)；`qcom,ipc-core = 0x40000000, 0x140000` | `17-dt-gmu-smmu.txt` |
| GPU `interrupts` | `<0 300 4>` (`kgsl_3d0_irq`), `<80 4>` (`cx_host_irq`) | `16-dt-kgsl3d0.txt` |
| GMU `interrupts` | `<0 304 4>` (`hfi`), `<0 305 4>` (`gmu`) | `17-dt-gmu-smmu.txt` |
| `/proc/interrupts` 实际 | `324: GICv3 337 Level gmu`（运行态重编号，与 DT 304/305 不同；本地内核默认 polling `gpu_irq`，见 `adreno8_hfi.c:291-341`） | `35-interrupts.txt` |
| SMMU 节点 | `kgsl-smmu@3da0000`：`qcom,qsmmu-v530`, `qcom,adreno-smmu`, `qcom,use-3-lvl-tables`, `dma-coherent`, `qcom,actlr = 0x3ff / 0x32b` | `17-dt-gmu-smmu.txt` |
| SMMU 地址转换 | `arm-smmu 3da0000.kgsl-smmu: Stage-1: 48-bit VA -> 36-bit IPA` | `15-dmesg-gpu.txt` |
| IOMMU 上下文 / group | `gfx3d_user` (CB0, group 27)、`gfx3d_lpac` (CB1, group 29)、`gfx3d_secure` (CB2, group 31)、GMU (CB5, group 32) | `22-gpu-subnodes.txt`, `15-dmesg-gpu.txt` |

### 2.3 时钟、功耗、内存池

| 项 | 现场值 | 证据文件 |
|---|---|---|
| `available_frequencies` | `1150000000 1100000000 1050000000 937000000 873000000 763000000 688000000 644000000 510000000 362000000 264000000`（11 档） | `02-kgsl.txt`, `08-kgsl-extra.txt` |
| `max_gpuclk` / `max_clock_mhz` | `873000000` / `873`（thermal/策略上限，非硬件上限 1150） | `08-kgsl-extra.txt` |
| `num_pwrlevels` / `initial-pwrlevel` | `11` / `0xa` (bin 2 & bin 0) | `08-kgsl-extra.txt`, `25-pwrlevels-detail.txt` |
| `gpu_mempools` | 6 池：`4 KiB×0x800`、`8 KiB×0x400`、`64 KiB×0x100`、`128 KiB×0x80`、`256 KiB×0x50`、`1 MiB×0x20` | `25-pwrlevels-detail.txt`, `28-mempools-45.txt` |
| `zap-shader` | `memory-region = <0x304>`（保留内存 phandle） | `22-gpu-subnodes.txt` |
| GPU 显存快照 | `dumpsys gpu` `Global total: 517,554,176 B`（启动初期）/ `326,242,304 B`（30 s 后） | `11-gpu-hal.txt`, `34-gpu-work.txt` |
| 故障计数 | `gpufaults = 0 0 0 0 0 0 0 0`；`pagefaults` 全 0；`reset_count = 110`（累计） | `08-kgsl-extra.txt` |

### 2.4 面板 / 显示

| 项 | 现场值 | 证据文件 |
|---|---|---|
| 分辨率 / 密度 | `1280 × 2772`，`density 520` (447.20773 × 447.03998 dpi) | `09-display-id.txt`, `10-dumpsys-display.txt` |
| 支持刷新率 | `120.00001 / 90.0 / 60.000004 Hz`；`defaultModeId = 1` (120 Hz)，采集时 `activeModeId = 3` (60 Hz，未改设置) | `10-dumpsys-display.txt` |
| vsync / latency | `dumpsys SurfaceFlinger --latency` = `16666666 ns` (60 Hz 周期) | `30-latency-probe.txt`, `31-frame-probe.txt` |
| 物理端口 / HDR | `port=147`, `pnpId=QCM`, `supportedHdrTypes=[1,2,3,4]`, max luminance `3200.0` nit | `09-display-id.txt`, `10-dumpsys-display.txt` |
| 面板 cmdline | `msm_drm.dsi_display0=qcom,mdss_dsi_o10u_42_02_0a_dsc_vid`, `msm_drm.panel_cell_id=AHC551P0DAAE4`, `msm_drm.oled_wp=0260030003030105` | `14-mem-cmdline.txt` |

### 2.5 30 s 空闲 KGSL 基线

`32-30s-kgsl.csv`：30 次 1 s 采样，`cur_freq` 恒定 `264000000 Hz`（最低档），零 GPU 负载与零 fault。这是**空闲稳态**，不是渲染负载基线。

---

## 3. 与本地内核树 / 上游的逐项对账

| 真值 | 现场 Android (T0) | 本地 `hackios-xnu-kernel` | `defixoff/hakios-onyx-27.2` | 结论 |
|---|---|---|---|---|
| chipid | `0x44030000` | `0x44030000` | `0x44030000` | 一致 |
| GPU 架构 | `gen8-6-0`, UBWC 5 | gen8.6.0, UBWC 5 | gen80600, UBWC5 | 一致 |
| GMU 固件 | `gen80600_gmu.bin` | `gen80600_gmu.bin` 优先别名 | `gen80600_gmu.bin` | 一致 |
| SQE/AQE/ZAP | `gen80000_{sqe.fw,aqe.fw,zap.mbn}` | 同名 | 同名 | 一致 |
| GMU hz | 500 / 650 MHz | `{0, 500000000, 650000000}` | `qcom,gmu-freq-table` 同 | 一致 |
| 频率档 | 11 档 264–1150 MHz（bin 2） | 11 档 264–1150 MHz | 11 档 264–1150 MHz | 一致 |
| **SMMU CB ACTLR** | **`0x32b`** | **`0x303`** (`adreno8_smmu_private.h:19`) | **`0x32b`** (`adreno_a8xx.c:919`) | **本地唯一实质偏差；待单变量 A/B** |
| GPU 中断 | DT 300 / 304 / 305；运行态 GICv3 337 | 默认 polling `gpu_irq=1` | 需查 | 模式不同，非真值冲突 |

---

## 4. T0 边界与 T1 接手项

**已闭环**：ACTLR 现场裁决、speed-bin fuse → bin 2、四固件名、GMU 频率、MMIO/中断/DT 真值、UBWC 5、面板刷新率能力与 display-id、30 s 空闲基线。

**仍未取得（不臆测）**：
1. **iOS/RAM-only 运行态的 ACTLR 寄存器读回**：须下次 `fastboot boot` 后进 XNU，从 `adreno8_smmu.c:1010` 的 readback 日志核对。
2. **120 Hz 主动渲染负载帧率 / p99**：采集时手机为 60 Hz 空闲；为守「只读」约束未切换显示模式或启动基准 App。此基线在 iOS 侧 T4 建立，不照搬 Android 或 defixoff 数字。
3. **`/dev/mem` 与 debugfs 不可用**：`/dev/mem`、`/sys/kernel/debug/kgsl` 均不存在；现场真值来自 DT + sysfs + nvmem + dmesg，已足够裁决上述四项。

**T1 接手（不混入 T0）**：两棵本地 Mesa 树合一（`hakios-onyx-27.2-build/.../mesa-25.0.7` 的 `src/compiler/air` + `ios-onyx-build/ext/turnip/mesa` 的 FD825 gen8 IR3），编出 A825 原生 `libfreedreno_ir3.a`；以本报告的真值表校验 `chip_id = 0x44030000` 与 `gen8-6-0`。SMMU `ACTLR 0x303 → 0x32b` 作为独立单变量补丁，等下一次上机 A/B 验收。
