# onyx（SM8735 / Adreno 825）硬件与固件真值表

> 原则：只录入原厂固件只读采集、Android live 只读采集、XNU MMIO 上电读回三类来源；无来源字段标「缺」，不猜。
> 原始输出位于本机 `/Users/ht/Desktop/适配ios26/evidence/`，本仓库保留全部文本证据与 `binary-manifest.sha256` 哈希索引。

## 1. 身份与引导

| 项 | 真值 | 来源 |
|---|---|---|
| Android 身份 | `Redmi/onyx/onyx:17/CP2A.260605.016/OS4.0.4.0.XOLCNXM`，设备 `8b882c23`，机型 `25053RT47C` | `evidence/W02/GPU/S7-panel-gop-truth.md` |
| DTB root | `model = "Qualcomm Technologies, Inc. Onyx based on SM8735"`；`compatible = "qcom,tuna-mtp","qcom,tuna",...`；`msm-id = <0x2a9 0x10000 0x28f 0x10000>` | `docs/source-reports/Turbo4Pro-CPU与DTB现场裁决报告.md` |
| **目标 iOS** | iPhone18,2 / **iOS 27.2 `24B119`** | [`TARGET.md`](TARGET.md) |
| **目标内核（Apple 官方）** | **`Darwin Kernel Version 27.2.0 … root:xnu-13432.42.3~28`**（iPhone12,1 24B119 kernelcache，2026-12-31 远程抽取） | [`evidence/A1-24B119/kernel-version-truth.txt`](../evidence/A1-24B119/kernel-version-truth.txt) |
| 目标 AIR / Metal | `air64_v29-apple-ios27.2.0`，Metal 编译器 `2023.922.4`（27.2 系统卷 strings，待挂载确认） | 同上 §6 |
| **基线 iOS（已跑通）** | iPhone18,2 / iOS 26.6.2 `23G90` / `Darwin 25.6.0 · xnu-12377.121.6` | `evidence/onyx-ios26-docs/docs/contracts/numbers.toml`、真机日志 |
| 内核源码基线 | XNU `12377.121.6`（HackiOS 树）—— **构建基线**，不是 24B119 的内核标签 | [`TARGET.md`](TARGET.md) §1 |
| CPU | 1× Cortex-X4 (`MIDR 0xd82`, cpu7) + 7× Cortex-A720 (`0xd81`, cpu0–6)；EPSS 4 域 `2+3+2+1`，`qcom,cpufreq-epss 0x17d91000..0x17d94000` | 同上；`docs/source-reports/K90-v0.3.9-全代码逆向分析报告.md` |
| 引导约束 | stock `boot_a` 的 `text_offset` 必须为 0（ABL 按 `load+text_offset` 跳转）；loader `payload_text()` 要求 cmdline 条目内含 NUL，否则 "payload entry 'cmdline' has no end to its text" 且 0 字节 | `docs/source-reports/Turbo4Pro-CPU与DTB现场裁决报告.md`、`source/tools/repack_boot.py` |

## 2. GPU / Adreno 825（原生 Metal 的核心真值）

| 项 | 真值 | 来源 |
|---|---|---|
| `chip_id` | **`0x44030000`**（Gen8.6.0） | XNU diag18 MMIO 读回、`source/nativemetal-825/cpp/pm4-a825/include/pm4_a825/pm4_a825_hw.h` |
| GMEM | base `0x04000000`，总大小 `0x260000`（2,490,368 B / 2432 KiB），usable `0x23B000` | `adreno8_gpu.c` probe pre → KGSL fallback、`evidence/W03/GPU/android-fw-msm_kgsl-gen860-truth-20261229.md`、Mesa `freedreno_devices.py` |
| `UCHE_TRAP_BASE` | `0x1fffffffff000` | XNU MMIO 读回，`source/nativemetal-825/schema/include/native_metal/resource_contract.h` |
| `HIGHEST_BANK_BIT` / `MIN_ACCESS_LENGTH` | `16` / `32` | Android KGSL GETPROPERTY `0x17` / `0x1A`，`evidence/W1/GPU/P-GAP-825-寄存器真值报告.md` |
| `UBWC_MODE` / `UBWC_VERSION` / `SWIZZLE` | `5` / `0x50000001` / **`6`** | KGSL `0x1B` + DT `/proc/device-tree/soc/qcom,mdss_mdp@ae00000/qcom,sde-ubwc-swizzle` |
| `MACROTILE_MODE` | **缺真值**（现按 diag18 打印固定 1，未逐寄存器复核） | `evidence/W02/GPU/S0-S7-STATUS.md` §S1 |
| CCU / Slice / Tile | `4` CCU、`2` slice、tile align `64×32`、tile max `16384×16384`、32 VSC pipes、CS shared mem 32 KiB | Android live + Mesa `freedreno_devices.py:1572-1588`，`evidence/W02/GPU/S7-panel-gop-truth.md` |
| VA / 页粒度 | 内核 16 KiB CPU 页，SMMU/BO 4 KiB 粒度；VA 48 bit，VA 窗口 12 GiB；`max_buffers=8192`、`buffer_slot_bytes=56` | `docs/source-reports/Turbo4Pro-NativeMetal-GPU驱动适配分析.md`、`numbers.toml` |
| 频点 | 11 档：1150 / 1100 / 1050 / 937 / 873 / 763 / 688 / 644 / 510 / 362 / 264 MHz；governor `msm-adreno-tz` | Android `gpu_available_frequencies`，`S7-panel-gop-truth.md`；与 `adreno8_cx.c:148-161` 一致 |
| 固件 | `gen80000_{zap,aqe,gmu,sqe}`（`evidence/Turbo4Pro/firmware/`，本机原始树） | `evidence/W02/GPU/S0-S7-STATUS.md` §S1 |
| HFI | 队列布局 / `0x1f994` 门铃 / HFI14 `{14,0}` 与 XNU bit 级同构；`adreno_gpu_core_gen8_6_0` 字段复核一致；XNU boot 序列相对 Android 缺 perf table(15)/640B inline/ACD(12)/CLX(21)/BCL(11)/LPAC(24)/HW_FENCE(25) 且 cmdline 未开 ifpc/preempt | `evidence/W03/GPU/android-fw-msm_kgsl-gen860-truth-20261229.md`、`API-2026-12-29-p3-diag46-android-gen860-hfi.md` |

## 3. 面板 / GOP / DSC（120 Hz 对接真值）

| 项 | 真值 | 来源 |
|---|---|---|
| 面板节点 | `qcom,mdss_dsi_o10u_42_02_0a_dsc_vid`（`"xiaomi o10u 42 02 0a video mode dsc dsi panel"`） | `dtbo_a-overlay.dts:10743+` |
| 分辨率 / 刷新 | `1280×2772` @ `120 Hz`（亦支持 90/60/30 vid）；dpi 447.21×447.04 | `dumpsys SurfaceFlinger`、`/sys/class/drm/card0-DSI-1/modes` |
| 时序 | hsync 16 / hbp 32 / hfp 42 → **htotal 1370**；vsync 2 / vbp 18 / vfp 56 → **vtotal 2848** | `dtbo:10890-10896` |
| 像素时钟 | `1370×2848×120 = 468,211,200 Hz`；panel clockrate `0x42385cb0 = 1,110,990,000` | 推导 + `dtbo:10881` |
| DSC | slice `640×12`、slice-per-pkt 2、bpp 8、bpc 10、version `0x12` | `dtbo:10875-10880` |
| 扫描 stride / 整帧 | RGBA8888 `stride = 5120 B`，整帧 `14,192,640 B` | 推导；`source/nativemetal-825/cpp/pm4-a825/include/pm4_a825/pm4_a825_hw.h` 未提交部分已录入 |
| demura / TE | `demura-panel-id 0x0122e70000000471`；`qcom,panel-te-source 0` | `/proc/device-tree/soc/qcom,dsi-display-primary/` |
| 禁止混用 | A740 GOP `3048×2032 / stride 12192` **不得写入 825** | `docs/source-reports/Turbo4Pro-NativeMetal-GPU驱动适配分析.md` §2 |

## 4. 外围真值（与系统级验收相关）

| 域 | 真值 | 状态 |
|---|---|---|
| Wi-Fi | 无 PCI；`platform/soc/17110040.qcom,wcn7750`，`icnss2` + 12,533,760 B 私有 `qca_cld3_wcn7750` + CNSS QMI；固件 `/vendor/firmware_mnt/image/wcn7750/` 21.7 MB | 结构性不可移植（与 `Ath12kWifi` 路线不同） |
| BT | `898000.qcom,qup_uart` GPIO40–43（K90 为 24–27）；`/vendor/bt_firmware` 含 `hmtbtfw20.tlv/.ver`（HAMILTON 2.0.1）+ `hmtnv20.bin` | B6 离线落地，无运行态验收 |
| 基带 | 无 `/sys/class/mhi`；`4080000.remoteproc-mss` + `soc:modem0-qmi`/`modem2-qmi` + SMP2P/IPCC `0x406000` + GLink + IPA/rmnet；SMEM `0x81d00000` | B7 PAS 离线落地，无运行态验收 |
| 触摸 | Novatek NT38771（K90 为 Goodix） | `[TouchEvents]` 持续上报，手势/多点未验收 |
| 背光 | DT `bl-min=0x0f / bl-max=0x3fff / init=0x4cc` | B2 量程入补丁，`dcs:` 0 条 |
| 触感 | AW8697 `a94000.i2c` 地址 `0x5a`；Android `awinic_haptic 5-005a` 正常；iOS `addr_w 0xb4` NACK | B3 未验收 |
| 指纹 | Goodix `gfonyx.{mdt,b00..b08}`；`gfonyx.mdt` sha256 `5b1f5933...92e2bf`；QTEE UID 122、`GF_CMD_AUTH`、28 B 头 CRC32 IEEE `0xEDB88320`；AOI `(646.5,2513)` | B5 ABI/协议/模板取证完成，无运行态验收 |
| 传感器 | 五组 disabled SE 候选 SE1(4/5)、SE2(8/9)、SE9(179/180)、SE12(32/33)、SE13(20/21) Android 侧 `UNCLAIMED`；SE5(12/13) 为 AW8697 总线 | B4 离线落地，合并臂未验收 |
| 分区 | `darwin` 16 GiB / `darwin_var` 240 GiB / `darwin_nvram` 32 MiB；boot 镜像 `ANDROID!` + `XNUP` 六条目 | v7 双系统有记录；原生 GPU 栈仍 RAM-only |

## 5. T0 现场只读补采裁决（2026-12-30，Android `8b882c23`）

详见 [`T0-live-capture-20261230.md`](T0-live-capture-20261230.md) 与 `evidence/T0-live-20261230/`（35 份原始输出）。

| 项 | 现场真值（一手来源） | 与本地内核 / 上游对账 |
|---|---|---|
| SMMU CB `ACTLR` | **`0x32b`**（`qcom,actlr = 0x3ff / 0x32b`，`17-dt-gmu-smmu.txt`；DT 节点 `kgsl-smmu@3da0000`，`qcom,qsmmu-v530` + `qcom,adreno-smmu` + `qcom,use-3-lvl-tables`） | `defixoff` `0x32b` 一致；本地 `adreno8_smmu_private.h:19` `0x303` **唯一实质偏差**，待单变量上机 A/B |
| speed-bin fuse | `0x00f2 = 242`（`221c8000.qfprom/qfprom16/nvmem` 偏移 `0x138` → `f2 00`，`26-speed-bin-fuse.txt`）→ `qcom,speed-bin 0xf2` = **bin 2**，11 档 `[1150,1100,1050,937,873,763,688,644,510,362,264] MHz` 与 sysfs 逐档闭合 |
| GPU / GMU `reg` | GPU `0x3d00000/0x400000` 等 7 块；GMU `0x3d37000/0x68000` + `0x3d40000/0x10000`；`qcom,ipc-core = 0x40000000, 0x140000` | 与 `adreno8_gmu.c` / `adreno8_cx.c` 一致 |
| 中断 | DT GPU `<0 300 4><80 4>`、GMU `<0 304 4><0 305 4>`；`/proc/interrupts` 运行态 `GICv3 337 Level gmu` | 本地默认 polling (`gpu_irq`)，模式不同非真值冲突 |
| 固件加载链 | `gen80000_sqe.fw`(111,892 B)、`gen80000_aqe.fw`(25,340 B)、`gen80600_gmu.bin`(88,964 B) from `/vendor/firmware`；`gen80000_zap.mbn`(12,088 B) from `/odm/firmware` | 与本地 `adreno8_gpu.c:263` / `adreno8_gmu.c:306-371` / `adreno8_zap.c:141` 完全一致 |
| GMU 频率 | `{0, 500, 650} MHz`（`qcom,gmu-freq-table = 1dcd6500 26be3680`） | 与 `adreno8_cx.c:181` 一致 |
| GPU mempool | 6 池：`4K×0x800 / 8K×0x400 / 64K×0x100 / 128K×0x80 / 256K×0x50 / 1M×0x20` | 新增现场真值 |
| 面板 / 刷新率 | `1280×2772`、density 520、`port=147`、`pnpId=QCM`、支持 `120.00001 / 90 / 60.000004 Hz`、defaultModeId=1 (120 Hz)；采集时 active=60 Hz | 与 `S7-panel-gop-truth.md` 的 120 Hz 时序真值不冲突 |
| 空闲基线 | 30 s `cur_freq` 恒定 `264 MHz`、`gpufaults=0`、`pagefaults=0`、`reset_count=110`（累计） | 空闲稳态，非负载帧率基线 |
| GPU HAL | `com.qualcomm.qti.gpudrivers.sun.api35` `0.1.0` (4096)，kernel `6.6.118-android15-8-g0908354dac1b` | 新增现场真值 |
