# W02 / GPU — Android 现场探测（面板 / GOP / UBWC / 频率真值）

时间：2026-12-29 10:47–10:50 CST，adb root（uid=0, ksu），设备 8b882c23，Android 版本 `CP2A.260605.016`，机型 25053RT47C。
原始输出：`android-probe-20261229.txt`；本地 DT 对照：`evidence/Turbo4Pro/bootimg/dtbo_a-overlay.dts:10743+`。

## 1. 面板 / GOP（S7 对接用）

| 项 | 值 | 来源 |
|---|---|---|
| DRM modes | `1280x2772x120vid` / `90vid` / `60vid` / `30vid`；status connected | `/sys/class/drm/card0-DSI-1/modes` |
| SurfaceFlinger 活跃模式 | 1280×2772, vsyncRate 120.00 Hz, dpi 447.21×447.04 | `dumpsys SurfaceFlinger` |
| 面板节点 | `qcom,mdss_dsi_o10u_42_02_0a_dsc_vid`，`"xiaomi o10u 42 02 0a video mode dsc dsi panel"` | dtbo_a-overlay.dts:10743 / 10826 |
| panel-width × height | 0x500 × 0xad4 = **1280 × 2772** | dtbo:10897-10896 |
| hsync / hbp / hfp | 0x10 / 0x20 / 0x2a = 16 / 32 / 42 → **htotal 1370** | dtbo:10893-10895 |
| vsync / vbp / vfp | 0x02 / 0x12 / 0x38 = 2 / 18 / 56 → **vtotal 2848** | dtbo:10890-10892 |
| pclk（按 htotal×vtotal×fps） | 1370×2848×120 = **468,211,200 Hz** | 推导 |
| `qcom,mdss-dsi-panel-clockrate` | `0x42385cb0` = 1,110,990,000 | dtbo:10881 |
| DSC | slice 640×12（0x280×0x0c），slice-per-pkt 2，bpp 8，bpc 10，version 0x12 | dtbo:10875-10880 |
| 扫描输出 stride（RGBA8888） | 1280×4 = **5120 B** | 推导 |
| 整帧字节 | 5120×2772 = **14,192,640 B** | 推导 |
| demura-panel-id | `0x0122e70000000471` | `/proc/device-tree/soc/qcom,dsi-display-primary/qcom,demura-panel-id` |
| TE source | 0 | 同上 `qcom,panel-te-source` |
| 对比 NativeMetal 740 GOP | 3048×2032 / stride 12192 / total 24,774,144 —— **不得写入 825** | 分析文档 §2 |

## 2. UBWC（补上 S1 里两项「未实测」真值之一）

| 项 | 值 | 来源 |
|---|---|---|
| `qcom,sde-ubwc-swizzle` | **6** | `/proc/device-tree/soc/qcom,mdss_mdp@ae00000/qcom,sde-ubwc-swizzle` |
| `qcom,sde-ubwc-version` | `0x50000001`（UBWC 5） | 同上 |
| `qcom,sde-ubwc-static` / `bw-calc-version` | 1 / 1 | 同上 |
| KGSL `UBWC_MODE` | 5（W1 P-GAP 报告） | KGSL GETPROPERTY 0x1B |
| `HIGHEST_BANK_BIT` / `MIN_ACCESS_LENGTH` | 16 / 32（W1 P-GAP） | KGSL 0x17 / 0x1A |

→ diag18 打印的 `ubwc_swizzle=6` 现在有 DT 真值背书。`MACROTILE_MODE` 在 DT / KGSL 里都没有对应字段（仍缺真值，不猜）。

## 3. GPU 频率与驱动模型（S1 OPP 表复核）

- `gpu_model`: **Adreno825**
- `gpu_available_frequencies`: 1150/1100/1050/937/873/763/688/644/510/362/264 MHz（11 档，与之前 264–1150 一致）
- `devfreq/governor`: `msm-adreno-tz`，cur 264 MHz，max 763 MHz（当时负载态）
- `gpu_busy_percentage`: 0
- Mesa `freedreno_devices.py:1572-1588`（FD825）交叉核对：`gmem_size=2432*1024`, `num_ccu=4`, `num_slices=2`, `tile_align 64×32`, `tile_max 16384×16384`, `num_vsc_pipes=32`, `cs_shared_mem_size=32*1024`, `wave_granularity=2`, `fibers_per_sp=64*2*32`。

## 4. 其他现场读数

- `ro.gfx.driver.1 = com.qualcomm.qti.gpudrivers.sun.api35`（Adreno 驱动包名 sun）
- `ro.hardware.egl = adreno`，`ro.hardware.vulkan = adreno`
- DRM 设备：card0, card0-DSI-1, card0-Virtual-1/2, card0-sde-crtc-0..3, renderD128；sde-conn-2-DSI-1
- display area = 3,548,160（=1280×2772）
- 像素密度 rsf 520 dpi

## 5. 结论 / 下一步

- S7 的 GOP 常量（1280×2772 / htotal 1370 / vtotal 2848 / pclk 468.2112 MHz / stride 5120）已全部有 DT 真值来源。
- S1 的 `UBWC_SWIZZLE=6` 获 DT 证实；仅剩 `MACROTILE_MODE` 无来源（保持不写死）。
- `S0-S7-STATUS.md` 中 S7 行的「面板 stride/total 未测」可更新为已取到。