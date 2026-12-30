# REDMI Turbo 4 Pro (SM8735 / onyx) 混合路线：逐项映射 + AI 执行提示词 + 驱动移植步骤

> **目标**：iPhone18,2 (iPhone 17 Pro Max) / iOS 26.6.2 (23G90)
> **参照**：`iola1999/hackios-redmi-k90-annibale` **v0.3.9**（SM8750 / annibale）
> **输入依据**（全部本地实存）：
> - `混合路线核对表_Turbo4Pro.docx`（126 行 × 7 列，红/蓝/绿三分法）
> - `混合路线核对表_Turbo4Pro_AI工作提示词.docx`（全局 System Prompt、批量填充、防错审计、汇总审计）
> - `Turbo4Pro_全硬件启用_按周施工计划.docx`（16 周 × 每日排期、红线、DoD）
> - `bugreport-2026-12-26-160508.zip`（真机 `FS/proc/cpuinfo`、`FS/proc/meminfo`、`FS/data/misc/recovery/proc/version`、`FS/data/misc/recovery/ro.build.fingerprint`、VINTF HAL 清单、相机/系统日志）
> - `K90-v0.3.9-全代码逆向分析报告.md`、`K90-v0.3.9-iOS26适配与编译全景.md`（本轮产出，逐文件核实）
> - `K90-全子系统驱动实现与编译全景.md`（你桌面既有全景，作为结构模板）
>
> **纪律**：所有「实机重写（红）」项在拿到 Turbo 4 Pro 真值前一律标 `[待核实: 采集命令]`，**严禁把 SM8750 的地址/中断/固件名填进 SM8735**。
> **2026-12-28 现场补采已合并**：真机直连（`onyx` / root）已采集合并 DTB、CPU MIDR/拓扑、1176 项固件清单、4K GPT 分区表与全部 sysfs；成果见 `Turbo4Pro-CPU与DTB现场裁决报告.md`、`Turbo4Pro-硬件对照表与证据路径清单.md`，原始输出在 `evidence/Turbo4Pro/`。本文 1.3 与第二部分已按实采回填，剩余 `[待核实]` 仅保留在确实无法现场取得的项目上。

---

## 第一部分：你当前进展的证据账本（第二遍自检结果）

### 1.1 bugreport 已证实的硬件事实

| 证据项 | 实测值 | 出处（bugreport 内路径） |
|---|---|---|
| 机型代号 / 系统 | `Redmi/onyx/onyx:17/CP2A.260605.016/OS4.0.4.0.XOLCNXM:user/release-keys` | `FS/data/misc/recovery/ro.build.fingerprint` |
| 内核 | `Linux version 6.6.118-android15-8-g0908354dac1b-ab16143355-4k`（clang 18.0.0，4K 页） | `FS/data/misc/recovery/proc/version` |
| 内存 | `MemTotal: 15590792 kB`（≈14.87 GiB），`MemAvailable: 7874204 kB` | `FS/proc/meminfo` |
| CPU MIDR | **cpu0~6: `CPU implementer 0x41 / part 0xd81`；cpu7: `part 0xd82`**，共 8 核 | `FS/proc/cpuinfo` |
| CPU 特性 | `paca pacg dcpodp flagm2 frint i8mm bf16 dgh bti ecv afp` 等 ARMv9.2 指令集 | `FS/proc/cpuinfo` |
| 双卡 | `android.hardware.radio.*/slot1` 与 `slot2` 并存（IRadioModem/Network/Messaging/slot1、slot2） | `dumpstate_log.txt` |
| 指纹 HAL | `vendor.qti.hardware.fingerprint.IQfpExtendedFingerprint/default` + `vendor.xiaomi.hardware.fingerprintextension.IXiaomiFingerprint/default` | `dumpstate_log.txt` |
| 传感器 HAL | `android.hardware.sensors-multihal.xml`、`vendor.xiaomi.sensor.citsensorservice.ICitSensorService` | `dumpstate_log.txt` + VINTF |
| 红外 HAL | `FS/vendor/etc/vintf/manifest/android.hardware.ir-service.example.xml` | VINTF 清单 |
| 相机 HAL | `vendor.qti.camera.provider.xml`、`camera.provider.external.xml` | VINTF 清单 |
| Wi-Fi/蓝牙 HAL | `android.hardware.wifi-service.xml`、`bluetooth_audio.xml`、`bluetooth_hci.xml`、`vendor.qti.hardware.wifi.hostapd.xml` | VINTF 清单 |
| 电源/充电 | `android.hardware.health-service.qti.xml`、`vendor.xiaomi.hardware.batteryantiaging.IBatteryAntiAging` | VINTF + `dumpstate_log.txt` |
| 音频/DSP | `manifest_audio_qti_services.xml`、`vendor.qti.hardware.dsp.IDspService` | VINTF + `dumpstate_log.txt` |

> **说明**：bugreport 是 recovery/冻结态采集，不含完整 DTB、`/vendor/firmware` 全量清单与相机 sensor 型号；**这些缺口已于 2026-12-28 现场补采完成**。

### 1.1b 2026-12-28 真机现场补采（合并 DTB + CPU + 固件 + 分区 + sysfs）

| 证据项 | 实测值 | 本地留证路径 |
|---|---|---|
| 合并 DTB | `/sys/firmware/fdt` 847,177 B；`model="...Onyx based on SM8735"`，`qcom,tuna-mtp`/`qcom,tuna`，`qcom,msm-id=<0x2a9 0x10000 0x28f 0x10000>` | `evidence/Turbo4Pro/dtb/live-merged.{dtb,dts}` |
| CPU MIDR / MPIDR / 簇 | 7×A720 `0xd81` + 1×X4 `0xd82`；MPIDR `0x0..0x700` 全 Aff2=0；EPSS 4 域 `2+3+2+1`；`small_cores=0x7f` | `evidence/Turbo4Pro/cpu/*`、`Turbo4Pro-CPU与DTB现场裁决报告.md` |
| GICv3 / GPU / UFS / SMEM / splash | GIC `0x17100000`/`0x17180000`；GPU Adreno825 `0x3d00000`；UFS `0x1d84000`；SMEM `0x81d00000`；splash `0xfc800000` | `evidence/Turbo4Pro/dtb/live-merged.dts` |
| 显示 / 触控 / 指纹 / Wi-Fi | 1280×2772@120Hz `o10u_42_02_0a_dsc_vid` DSC slice 640×12；Novatek `NVT-ts-spi@a90000`；`xiaomi,xiaomi-fp` `O10U_n2_113_311`；WCN7750 | `evidence/Turbo4Pro/sysfs/*`、`dtb/live-merged.dts` |
| 固件清单 | 1176 项；GPU `gen80000_*`（`gmu.bin` 与 K90 同 SHA256）、相机 6×`com.qti.sensormodule.onyx_*` | `evidence/Turbo4Pro/firmware/inventory.txt` |
| 4K GPT 与双系统分区 | 37 分区；`darwin` LBA 190671872..194866175（16 GiB），`darwin_var` ..257772538（≈240 GiB），`darwin_nvram` ..257780730（32 MiB），备份 GPT LBA 257780735；槽位 `_a` / `unlocked` | `evidence/Turbo4Pro/partitions/gpt-parsed.txt`、`by-name.txt` |
| IPSW V54 身份 | `iPhone18,2` / `DeviceClass=v54ap` / `t8150`；`DeviceTree.v54ap.im4p`、`kernelcache.release.v54` | `iPhone18,2_26.6.2_23G90_Restore.ipsw` → `BuildManifest.plist` |

> 完整单表映射见 `Turbo4Pro-硬件对照表与证据路径清单.md`。

### 1.2 从 3 份 Word 文档读出的当前进展

- 已完成可回退底座与**首次进 XNU 桌面**；触控当前**可单点点击**（W3 目标为 5 点多指 / ≥120Hz）
- 内存当前约 **13 GB 可用**（W4 目标 ≥15 GB）
- 核对表 126 行中**填写值基本空白**，需要逐行按「依据」列回填真值
- 红/蓝/绿三分法、16 周排期、「先 fastboot boot 后 flash」、一命令一验收、连续 2 天不过回退到周起点，均已写死为纪律

### 1.3 ✅ 证据冲突已由 2026-12-28 现场 DTB + sysfs 裁决

| 冲突项 | 核对表/计划口径 | 现场实测（权威） | 裁决与移植口径 |
|---|---|---|---|
| **CPU MIDR 与簇拓扑** | X4 `0xD47`、A720 `0xD82`、4 簇 `1+3+2+2` | `cpuinfo` **7×`0xd81` + 1×`0xd82`**；Linux `cputype.h`：`0xD81`=A720、`0xD82`=X4；DTB `cpufreq_hw: qcom,cpufreq-epss` 四域 `2+3+2+1`（`0-1`/`2-4`/`5-6`/`7`）；MPIDR `{0..0x700}` 全 Aff2=0 | **Word MIDR 错、簇数对**：7×A720 + 1×X4，4 域 `2+3+2+1`（与 `1+3+2+2` 同多重集）。`platform_turbo4pro.core_mpidr={0,0x100..0x700}`，`small_cores=0x7f`，**关 `ANNIBALE_DUAL_CLUSTER`**，cpufreq 改 EPSS `0x17d91000..0x17d94000`。详见 `Turbo4Pro-CPU与DTB现场裁决报告.md` |
| **内存** | 16 GB LPDDR5X，目标 `hw.memsize≈15.9GB` | `MemTotal=15590792 kB`≈14.87 GiB；DTB `memory` 多段合计 16,357,965,824 B（15.23 GiB），主段 `0xa00000000+0x200000000`、`0x8c0000000+0x140000000` | **不矛盾**：XNU 窗口同样扣保留/CMA，按 UEFI memory map 重算 `memsize=`，目标 `hw.memsize≈15.2GB` |
| **Modem** | X75（行 71），固件名与 K90 X80 不同 | `gsm.version.baseband=MPSS.DE.7.0-CN-6e06ff7bad`，`oem_hw_8735.txt`，`qcom,tuna-modem-pas@04080000`，`mpss_region@88100000+0xcd00000` | 已确认非 K90 的 X80 固件；从 `/vendor/modem_firmware`/`modem_a` 取 Turbo MBN |
| **GPU** | Adreno 830、**GMEM 12 MB（830 口径，Word 第 37 行误套到 825）** | `gpu_model=Adreno825`，`qcom,chipid=0x44030000`，base `0x3d00000`，IRQ `0x12c`(332)/`0x50`(112)，11 档 264–1150 MHz；FD825 = 4 CCU / 2 slice，GMEM 外部参考 **2 MiB**，待 XNU 寄存器裁定 | **已实测**；`gen80000_gmu.bin` 与 K90 SHA256 完全一致可复用，但 `aqe.fw`/`sqe.fw`/`zap.mbn` 必须用 Turbo 实机版，**禁止沿用 830 的 12 MiB / 6 CCU / 3 slice** |
| **iOS 目标身份** | 原映射注 `iPhone18,2 → V57? 需实查` | IPSW `BuildManifest.plist`：`SupportedProductTypes=["iPhone18,2"]`，`DeviceClass=v54ap`，`ImageName=V54RestoreIPSW`，`kernelcache.release.v54` | **V54AP / t8150**，不是 V57AP；jetsam/thermal/camera/DeviceTree 全取 V54 |

**裁决原则**：现场合并 DTB + sysfs + `bugreport` 优先于 Word 文档；后续若 Word 口径再与实测冲突，先暂停该行并标 `[待核实]`。

---

## 第二部分：126 行逐项映射（K90 源码锚点 ↔ Turbo 采集方法）

> 列说明：`#` 核对表行号｜`参数`｜`K90 v0.3.9 源码锚点`（来自全代码逆向）｜`来源`（红=实机重写 / 蓝=K90参照 / 绿=UniXNU框架）｜`Turbo 4 Pro 采集命令或校验方法`
> 凡标「红」者，**K90 锚点只用于告诉你"这个常量在 K90 的哪个文件里"**，绝不可直接填值。

### A. UEFI 引导层（1–15）

| # | 参数 | K90 源码锚点 | 来源 | Turbo 采集/判定 |
|---:|---|---|---|---|
| 1 | DramBase | `xnuloader/platform_private.h` `.io_base` + `annibale-hw-map.md` 根 `memory` | 红 | `dtc -I dtb -O dts vendor_boot_dtbo.dtb \| grep -A4 'memory@'` 取 `reg[0]`，再与 UEFI MemoryMap type7 比对 |
| 2 | DramSize | `xnuloader/loader_05_layout_run_kernel.inc`；`annibale_boot_defaults.h` `memsize` | 红 | 同上 `reg[1]`；`adb shell cat /proc/meminfo \| head -1` 交叉校验 |
| 3 | CODE_BASE | `docs/analysis/annibale-uefi-build.md` `0xA7100000` / `0x300000` | 红 | 从 ABL/UEFI FD 加载地址与可用 RAM 区间实测，`fastboot getvar` 辅助 |
| 4 | SMMU_BASE | `annibale_adsp.c` `APPS_SMMU_PHYS=0x15000000`（K90） | 红 | `dtc ... \| grep -A6 'apps-smmu@'` |
| 5 | SMMU_IRQ | `annibale-hw-map.md` §9（INTID 97 等） | 红 | DTB `apps-smmu@` 的 `interrupts`，按 `A=0→B+32` 换算 INTID |
| 6 | SID_TABLE | `adreno8` SMMU CB、`annibale-hw-map.md` §9 QTB 表 | 红 | 汇总所有设备 `iommus` 属性的 SID，建立 SID→设备表 |
| 7 | MDSS_BASE | `MiniFramebufferDisplaySmmu.inc`、`dts2panelxml.py` | 红 | `dtc ... \| grep -A8 'display-subsystem@'` |
| 8 | MDSS_IRQ | `MiniIOMobileFramebuffer.cpp` | 红 | DTB display 节点 `interrupts` |
| 9 | UFSHC_BASE | `annibale_ufshc.c` `UFSHC_PHYS=0x1d84000` | 红 | `dtc ... \| grep -A8 'ufshc@'` |
| 10 | UFSHC_IRQ | `annibale_ufshc_intr.inc` | 红 | DTB `ufshc@` 的 `interrupts` |
| 11 | PMIC_MODEL | `annibale_pmic_adc5.h`、`annibale_spmi_adc5.c` | 红 | **已采**：SPMI arb `0xc42d000`、`qcom,pmk8550@0`、`pmxr2230_l16`（指纹 3V3）、`o10u` 电源域；`dtb/live-merged.dts:8807` |
| 12 | RPMH_BASE | `annibale_rpmh.c` / `annibale_rpmh_sleep.inc` | 蓝 | 同代可参照，但必须用 DTB `rpmh-ctrl@` 核对基址与 `qcom,rpmh` compatible |
| 13 | HEADER_VER | `tools/loader_image.py`、`reseal-loader-img.py`（v1/v3/v4） | 红 | `fastboot getvar version-bootloader` + `abootimg`/镜像头解析 |
| 14 | FB_BOOT | `docs/plan/device-boot-target-sop.md` | 红 | 实机 `fastboot boot <临时镜像>` 验证 |
| 15 | VB_SPLIT | `docs/plan/dual-boot-setup.md` | 红 | `adb shell ls -l /dev/block/by-name/` 检查 `vendor_boot_a/b` |

### B. XNU 内核（16–32）

| # | 参数 | K90 源码锚点 | 来源 | Turbo 采集/判定 |
|---:|---|---|---|---|
| 16 | CPU_X4_PART | `GenericARMPE.cpp`、`annibale_cpu_topology.h`、核对表给 `0xD47`（错） | 红 | **已裁决**：`0xd82` = Cortex-X4（cpu7 唯一一颗），`0xd81` = Cortex-A720（cpu0–6）；Word `0xD47` 错、`A720=0xD82` 错 |
| 17 | CPU_A720_PART | 同上，核对表给 `0xD82` | 红 | 同上 |
| 18 | CLUSTER_COUNT | `platform_private.h` `.core_mpidr`（K90 是 6+2 两簇，Aff2=0/1） | 红 | **已裁决**：EPSS 4 域 `2+3+2+1`（`0-1`/`2-4`/`5-6`/`7`），MPIDR `{0,0x100..0x700}` 全 Aff2=0；关 `ANNIBALE_DUAL_CLUSTER` |
| 19 | AFFINITY | `platform_private.h` `.core_mpidr` | 红 | DTB `cpu@N` 的 `reg`（MPIDR）逐核抄录 |
| 20 | PMU_COMP | `osfmk/arm64/generic_arm64_support.c` | 红 | `dtc ... \| grep -A6 'pmu@'` |
| 21 | PMU_IRQ | `generic_arm64_support.c` | 红 | DTB pmu `interrupts` |
| 22–25 | 四组频率 | `annibale_cpufreq.c` + `_frames.inc`（K90 默认 3100 MHz，v0.3.3 放开 3532/4320） | 红 | `adb shell cat /sys/devices/system/cpu/cpu0/cpufreq/scaling_available_frequencies`（各簇各取一份） |
| 26 | DRIVER_TYPE | `annibale_cpufreq_scmi.inc`（K90 SCMI `0x17b4e000`） | 红 | DTB `cpufreq` / `scmi` 节点 + `dmesg \| grep -i scmi` |
| 27–29 | GICD/GICR/ITS | `platform_private.h:41-42` + `gic_v3_irq.c` | 红 | `dtc ... \| grep -A10 'interrupt-controller@'`，换算 INTID |
| 30 | TIMER_IRQ | `annibale-hw-map.md` §1（PPI 13/14/11/10 → 29/30/27/26） | 红 | DTB `/soc/timer` `interrupts` |
| 31 | PAC_ENABLE | `xnu26/patches` arm64e 相关 + `arm64e` boot-arg | 绿 | ARMv9.2 `paca pacg` 已在 bugreport cpuinfo 证实，继承 UniXNU/XNU 12377 arm64e 框架 |
| 32 | PSCI_VER | `psci_smp.c`、`psci_smp_sleep.inc` | 红 | `dtc ... \| grep -A4 '^/psci'` 取 `compatible`（`arm,psci-1.0`）与 `method` |

### C. GPU Adreno 825（33–45）

| # | 参数 | K90 源码锚点 | 来源 | Turbo 采集/判定 |
|---:|---|---|---|---|
| 33 | GPU_BASE | `bsd/dev/adreno8/adreno8.c`、`adreno8_gpu.c` | 红 | `dtc ... \| grep -A8 'gpu@'` |
| 34 | GPU_IRQ | `adreno8_hfi.c` | 红 | DTB gpu `interrupts` |
| 35 | GPU_ID | `adreno8.c` QFPROM speed_bin（K90=232） | 红 | `adb shell cat /sys/class/kgsl/kgsl-3d0/gpu_model`、`gpu_chipid` |
| 36 | NUM_RB | `adreno8_gpu.c`、`adreno8.c` | 红 | `cat /sys/class/kgsl/kgsl-3d0/num_rbs` 或 DTB |
| 37 | GMEM | `adreno8_gpu.c` GMEM 尺寸校验 | 红 | **纠错**：核对表 `12582912`(12 MB) 与 K90 `adreno8_gpu.c:481` 均属 Adreno 830（6 CCU/3 slice），**不适用于 825**；FD825(4 CCU/2 slice) 外部参考 2 MiB，须在 XNU 探测阶段读 `GEN8_UCHE_CCHE_GC_GMEM_RANGE_MIN_LO/HI` 与 `GMEM_RANGE_MAX` 裁定，`dmesg \| grep -i gmem` 留证 |
| 38 | GPU_SMMU | `adreno8` SMMU/S2CR、`annibale-hw-map.md` §9 | 红 | DTB `iommus` + `kgsl_smmu` 节点 |
| 39–41 | pfp/me/ze 固件 | `hackios-xnu-userland/firmware-gen8/README.md`、`adreno8` 固件加载 | 红 | `adb shell ls /vendor/firmware /odm/firmware \| grep -iE 'gen\|zap\|pfp\|me\|ze'`；**禁套 `gen80000_zap.mbn`** |
| 42 | DCVS_TABLE | `adreno8_pm4_cp_init` / `adreno8_speed=14` | 红 | `cat /sys/class/kgsl/kgsl-3d0/devfreq/available_frequencies` |
| 43 | PGTBL_VER | `adreno8` 4 KiB granule / S2CR `0x302` | 蓝 | 同代验证：读回 S2CR/页表粒度是否与 A830 一致 |
| 44 | HFI_VER | `adreno8_hfi.c`（K90 `0x20070001`） | 蓝 | 核对 Turbo 固件 HFI 版本字节，确认消息 ACK 流程 |
| 45 | FENCE | `AnnibaleGPUSubmit.inc` / `_Wait.inc` | 蓝 | 提交一个空 context 自测，确认 fence 信号语义 |

### D. 显示子系统（46–57）

| # | 参数 | K90 源码锚点 | 来源 | Turbo 采集/判定 |
|---:|---|---|---|---|
| 46 | DPU_COMP | `MiniFramebufferDpuScale.inc`、`dts2panelxml.py` | 红 | `dtc ... \| grep -A4 'qcom,sm8735-dpu'` 确认 DPU 版本（12.0 vs 11.x/lite） |
| 47–48 | WIDTH/HEIGHT | `annibalePkg/RawFiles/Panel_xiaomi_p11_42_0d_0a_dsc_cmd.xml`（1156×2510，由 `tools/dts2panelxml.py` 生成，见 `docs/analysis/annibale-uefi-build.md:12`） | 红 | **已采**：`1280×2772`（`wm size` + DTB `0x500×0xad4`），120Hz，VIDEO mode，DSC1.2 slice 640×12；面板 `dsi_o10u_42_02_0a_dsc_vid` |
| 49 | MAX_HZ | `MiniFramebufferPacing.inc` | 红 | `dumpsys display \| grep -i refresh`；核对表已填 120，仍需真机复核 |
| 50–52 | DSI lane/速率/PHY | `dts2panelxml.py` | 红 | `dtc ... \| grep -A10 'dsi@'` 查 `data-lanes`、`dsi-ctrl`、`compatible` |
| 53–55 | 触控 IC/I2C/IRQ | `annibale_goodix.c`（K90 是 **SPI** `spi@a88000` + GPIO162） | 红 | `dtc ... \| grep -iE 'touch\|goodix\|firmware-name' -A8`、`cat /proc/bus/input/devices` |
| 56 | PCC | `MiniFramebufferPCC.inc` | 红 | 确认 DPU 是否支持 PCC 硬件色彩校正 |
| 57 | DMA_N | `MiniFramebufferOverlay*.inc` | 红 | `dumpsys SurfaceFlinger \| grep -iE 'layer\|DMA'`，影响悬浮窗 |

### E. 存储与无线（58–71）

| # | 参数 | K90 源码锚点 | 来源 | Turbo 采集/判定 |
|---:|---|---|---|---|
| 58–59 | UFS_VER / PHY | `annibale_ufshc_uic.inc`、`annibale-hw-map.md` §11 | 红 | `dtc ... \| grep -A8 'ufs_phy\|ufshc@'` |
| 60 | NUM_LUNS | `annibale_ufs.c`（LUN 0~5） | 红 | `adb shell ls -l /dev/block/by-name/` |
| 61 | UD_SIZE | `docs/plan/dual-boot-setup.md` | 红 | `adb shell blockdev --getsize64 /dev/block/by-name/userdata` |
| 62 | LBA48 | `annibale_ufshc_rw.inc` | 红 | 1 TB > 2^32×512B，核对表已填 1；仍要核对 UFS 命令的 64-bit LBA 路径 |
| 63–66 | WiFi 型号/固件/基址/IRQ | `wifi/lx/*`、`mhi_pcie*.c`、`annibale_lx.c`、`mk-fw-wifi.py` | 红 | `dtc ... \| grep -iE 'wlan\|cnss' -A8`；`ls /vendor/firmware \| grep -i wlan`；`lspci`（若 PCIe） |
| 67–68 | BT 固件/接口 | `annibale_bt_hci.c`、`mk-fw-bt.py` | 红 | `ls /vendor/firmware \| grep -iE 'bt\|hmt'`；DTB `uart`/`bt` 节点确认 UART 或 PCIe |
| 69 | WIFI_MAC | `xnuloader/wifi_mac.py`、`annibale_lx.c` | 红 | `adb shell cat /sys/class/net/wlan0/address` 或出厂分区 |
| 70–71 | Modem 固件/类型 | `annibale_modem_boot.inc`、`mkbbfw.py` | 红 | `ls /vendor/firmware \| grep -iE 'mbn\|mdm'`；`getprop` 核对 X75（**与 K90 X80 固件名不同**） |

### F. 音频与相机（72–83）

| # | 参数 | K90 源码锚点 | 来源 | Turbo 采集/判定 |
|---:|---|---|---|---|
| 72–75 | CODEC/ADDR/PA/SPK_N | `annibale_audio.c`、`annibale_audio_amp.c`（TFA9866）、`annibale_audio_i2s_pins.inc` | 红 | `dtc ... \| grep -iE 'codec\|wcd\|amplifier\|smartpa' -A8` |
| 76 | ADSP_BASE | `annibale_adsp.c`（`AOSS_PHYS=0x0c300000` 等） | 红 | DTB `remoteproc`/`adsp` 节点 |
| 77–79 | ISP 基址/中断/固件 | `annibale_camera.c`、`annibale_camera_clock.inc`、`camera_isp.c` | 红 | `dtc ... \| grep -iE 'isp@|camss' -A10`；`ls /vendor/firmware \| grep -i isp` |
| 80–82 | 后主摄/超广角/前摄 | `camsensor.py`、`camsensor_profile.py`、`annibale_camera.c` | 红 | `dmesg \| grep -iE 'cci\|sensor\|ov\|imx\|LYT'`、`adb shell ls /odm/lib64/camera/` |
| 83 | 闪光灯 GPIO | `annibale_torch.c` | 红 | DTB `led` / `flash` 节点 |

### G. 传感器 / 电源 / 指纹（84–94）

| # | 参数 | K90 源码锚点 | 来源 | Turbo 采集/判定 |
|---:|---|---|---|---|
| 84–86 | ACCEL/GYRO/ALS | `annibale_sensors.c` + `_i2c/_scan/_ssc.inc` | 红 | `adb shell cat /sys/bus/iio/devices/iio:device*/name` |
| 87–88 | FP_TYPE / FP_MODEL | `annibale_fp.c` + `_hw.inc`/`_ids.inc`（K90 QFS4008 超声波） | 红 | `dmesg \| grep -iE 'fingerprint\|fp\|qfp'`、`dtc ... \| grep -i fingerprint -A6`；Turbo 为短焦指纹，驱动可能全新 |
| 89 | NFC_CHIP | `annibale_nfc.c`（K90 SN220U?） | 蓝 | 同代参照但从 `dtc ... \| grep -i nfc -A6` 核实型号与 I2C 地址 |
| 90 | BATTERY | `annibale_battery.c`、`iokit/Kernel/AnnibaleBattery.cpp` | 红 | 核对表填 7500 mAh；`dumpsys battery` 复核 |
| 91 | CHG_IC | `annibale_soccp.inc`、`annibale_battery.c` | 红 | `dtc ... \| grep -iE 'charger\|battery' -A6` |
| 92 | THERMAL | `annibale_guard.c`、`AnnibaleSMC.cpp` | 红 | `adb shell cat /sys/class/thermal/thermal_zone*/trip_point_*_temp` |
| 93 | PS_HOLD | `annibale_pmic_adc5.h`、`annibale_wake_pin.c` | 红 | DTB PMIC `pon` / `ps-hold` GPIO |
| 94 | IR_PRESENT | `annibale_ir.c` | 红 | bugreport VINTF 已有 `android.hardware.ir-service.example.xml`，仍需确认物理红外硬件与 GPIO |

### H. ADT / IPSW / 构建（95–109）

| # | 参数 | K90 源码锚点 | 来源 | Turbo 采集/判定 |
|---:|---|---|---|---|
| 95–97 | TARGET / DEV_TYPE / PLATFORM | `xnuloader/mkidentity.py`、`identity_v57.h`、`GenericARMPE.cpp` | 红 | **已裁决：V54 / `v54ap` / `t8150`**（`BuildManifest.plist`：`DeviceClass=v54ap`、`ImageName=V54RestoreIPSW`），建 `identity_v54.h`，**不是 V57** |
| 98–100 | IPSW / KMC / DT 路径 | `docs/development.md` §3、`tools/ipsw/fetch.py` | 蓝 | **已核实**：`Firmware/all_flash/DeviceTree.v54ap.im4p`、`kernelcache.release.v54`、`094-95330-090.dmg.aea`(OS)、`094-97204-090.dmg.aea`(Cryptex1,SystemOS，V54 plist 来源)；`094-96626-090.dmg.aea` 仅为 Recovery 安装 Identity 的 OS 卷 |
| 101 | ARCH | `xnu26/build-macos.sh` `ARCH_CONFIGS=ARM64` | 蓝 | 继承 |
| 102 | DEVICE | `tools/release/assemble.py` | 绿 | 新建 `turbo4pro` 设备配置，对齐 `common/devices/annibale.conf` 结构 |
| 103–105 | BOOT_SZ / VAR_SZ / SLOT | `docs/plan/dual-boot-setup.md`、`tools/k90auto/userdata-dual-carve.py` | 红 | `adb shell ls -l /dev/block/by-name/`、`blockdev --getsize64`；1 TB 版 `darwin_var` 可按 256 GiB 规划 |
| 106 | SMEM_SEED | `annibale_modem_dev.inc` 等 `SM8750_SMEM_PHYS=0x81d00000` | 红 | **已采**：`smem_region@81d00000 + 0x200000`，与 K90 同址，可继承基址 |
| 107 | FW_MAP | `tools/release/build-release.py` `VENDOR_FIRMWARE` | 红 | **已采**：1176 项落盘 `evidence/Turbo4Pro/firmware/inventory.txt`；GPU `gen80000_*`（`gmu.bin` 同 SHA256）、相机 6×`onyx_*`、Wi-Fi `wcn7750/wpss.mdt` |
| 108–109 | START / GPT_BACKUP | `docs/plan/dual-boot-setup.md` | 红 | **已采**（4K 逻辑块 GPT）：`darwin` LBA 190671872..194866175，`darwin_var` ..257772538，`darwin_nvram` ..257780730；`START=190671872`、`GPT_BACKUP=257780735`；槽位 `_a` / `unlocked` |

### I. 测试验证（110–126）与 J. 分工总表

> 说明：原《混合路线核对表》第 9 部分（行 110–126）为 7 列验收清单（`# | 检查项 | 验证方法 | 预期结果 | 实际结果 | 状态 | 优先级`），**没有红/蓝/绿来源列**。下表的「来源」列是本映射的派生标注（红=必须 Turbo 实机实测 / 蓝=可直接复用 K90 验收脚本 / 绿=UniXNU 通用启动能力），其余字段逐行忠实于原表。
> 统一留证纪律：**每条验收命令必须把原始输出（含时间戳、串口/日志原文、截图或录屏）存到 `evidence/W##/I-XXX/`**，作为 DoD 第 1、3、5 条的依据；未留证一律记「未通过」，不得以口头观察替代。

| # | 检查项 | K90 源码/验收锚点 | 来源 | Turbo 验证方法与预期结果 | 优先级 / 留证 |
|---:|---|---|---|---|---|
| 110 | UEFI 启动 | `xnuloader/build.sh`、`xnuloader/loader_01_base_log_dt.inc`、`tools/release/build-all.sh`；`xnuloader/test_boot_safety.py` | 红 | `fastboot boot <turbo4pro-uefi.img>`；预期有早期串口输出并进入 `xnuloader`，无卡死；存 `110-serial.log`、`fastboot getvar all` | P0 / `evidence/W04/110/` |
| 111 | 开机菜单 | `xnuloader/loader_06a_screen_ui.inc`、`xnuloader/loader_06b_android_slot.inc`、`xnuloader/loader_slots.inc`、`xnuloader/slot_choice.h` | 红 | 开机观察；预期显示 iOS / Android 双选项且按键/触控可选中；拍照存盘并记录所选槽位 | P0 / `evidence/W04/111/` |
| 112 | XNU 无 panic | `xnu26/patches/`（117 补丁）、`xnuloader/loader_05_layout_run_kernel.inc`、`tools/k90auto/boot_profile.py`、`tools/k90auto/triage-log.py` | 红 | 串抓进入 XNU 至 launchd 全程；预期无 `panic`/`kernel data abort`，`rootdev=md0` 生效；存完整串口 + panic 字符串检索结果为空的证据 | P0 / `evidence/W04/112/` |
| 113 | 桌面显示 | `userland/src/boot/stage0.c`、`userland/src/boot/init.c`、`userland/src/services/`、MiniFramebuffer / DPU 系列 `.inc`、`tools/k90auto/ui-health.py` | 红 | 观察主屏；预期看到 iOS 主屏与图标，无花屏/黑屏/滚动条；存全屏截图 + `ui-health` 输出 | P0 / `evidence/W05/113/` |
| 114 | 触控操作 | `bsd/dev/annibale/` 触控驱动、`annibale_boot_defaults.h` `touchscreen=2 touch_poll_us=4000`、`tools/k90auto/gestures.py`、`tools/k90auto/input_fps.py` | 红 | 滑动/双击/多指手势；预期响应灵敏（W3 目标 5 点多指、≥120Hz 采样），非仅单点；存手势录屏 + `input_fps` 输出 | P0 / `evidence/W05/114/` |
| 115 | 帧率 | `bsd/dev/adreno8/`、`userland/src/gfx/`、`tools/k90auto/ui-fps.py`、`tools/k90auto/frame_watchdog.py`、`tools/k90auto/frame-gaps.py` | 蓝 | 性能面板 + `ui-fps.py`；预期 >60fps（Turbo 目标 120Hz 需另存 `frame-gaps` 分布）；存面板截图 + 脚本原始输出 | P1 / `evidence/W05/115/` |
| 116 | WiFi 连接 | `wifi/lx/`、`annibale_boot_defaults.h` `wifi_mlo=1 wifi_station=1`、`tools/k90auto/wifi-ready.py`、`tools/release/test-assemble-wifi.py` | 蓝 | 系统设置连接实测网络并访问外网；预期关联成功、拿到 IP、可上网；存 `wifi-ready` 输出 + `ping`/`curl` 结果 | P1 / `evidence/W07/116/` |
| 117 | 声音 | `bsd/dev/annibale/` 音频/DSP 与 Speaker/Codec 路径；真机对照 `FS/vendor/etc/vintf/manifest/manifest_audio_qti_services.xml` | 红 | 播放音乐；预期扬声器出声、音量调节生效、无破音；存录音/分贝读数或录屏音频轨证据 | P1 / `evidence/W07/117/` |
| 118 | 拍照 | `bsd/dev/annibale/` 相机路径、`tools/k90auto/camera-preview-timing.py`、`tools/k90auto/verify-userland-equiv.py` | 红 | 打开相机 App 拍摄并保存；预期预览无花屏、照片落盘到相册、前后摄可切；存样张文件与 `camera-preview-timing` 输出 | P2 / `evidence/W09/118/` |
| 119 | TrollStore | `TrollStore-redmi-k90-annibale`、`tools/k90auto/install-ipa.py`、发布包 `root/Applications/TrollStore.app/` | 蓝 | 用 TrollStore 安装一个 IPA；预期安装成功、图标出现且可启动、重启后不掉签；存 `install-ipa` 输出 + 截图 | P1 / `evidence/W08/119/` |
| 120 | 重启保数据 | `bsd/miscfs/apfs/` 可写 APFS、`tools/k90auto/package_apfs.py`、`tools/k90auto/reboot-lk.py`、`userland/src/services/` | 蓝 | 改一项系统设置后重启；预期设置、照片、已装 App 全部保留，APFS 无 `fsck` 报错；存重启前后对照截图 | P1 / `evidence/W08/120/` |
| 121 | 切回 Android | `xnuloader/loader_06b_android_slot.inc`、`xnuloader/loader_slots.inc`、`docs/plan/dual-boot-setup.md`、`tools/k90auto/reboot-lk.py` | 红 | 开机菜单选 Android 重启；预期 Android 正常进入、双系统数据与槽位未损坏；存 Android 启动截图 + `getprop` | P1 / `evidence/W08/121/` |
| 122 | 电量 | `bsd/dev/annibale/` 电池/充电（BMS）路径；真机对照 `FS/vendor/etc/vintf/manifest/android.hardware.health-service.qti.xml` | 红 | 观察状态栏与设置电池页；预期显示百分比与充放电状态，数值与 Android 侧同量级；存两端读数对照 | P2 / `evidence/W10/122/` |
| 123 | 亮度 | MiniFramebuffer / 背光 DTS 节点解析（由 `tools/dts2panelxml.py` 生成面板 XML）、`tools/k90auto/flicker.py`、`tools/k90auto/shot-now.py` | 红 | 手动调节亮度滑条；预期屏幕亮度连续变化生效、无闪屏；存不同亮度档截图 + `flicker` 输出 | P2 / `evidence/W10/123/` |
| 124 | 蜂窝通话 | `bsd/dev/annibale/annibale_modem_dev.inc`、`annibale_modem_voice.inc`、`annibale_modem_uim.inc`、`bsd/dev/mhi/`、双卡分发逻辑（见 `K90-待办-双卡同驻网.md`） | 红 | 插入 SIM 拨打电话；预期双向通话建立、语音正常、双卡各自可驻网；存通话截图 + `CommCenter` 日志 | P2 / `evidence/W11/124/` |
| 125 | 隔空投送 | `tools/k90auto/package_bluetooth.py`、`wifi/lx/`、`tools/k90auto/wifi-ready.py` | 蓝 | 与 Mac 配对后用 AirDrop 互传文件；预期发现对端、传输成功且文件完整；存 Mac 端与 iOS 端双方截图 | P3 / `evidence/W13/125/` |
| 126 | 待机功耗 | `tools/k90auto/idle-sample.py`、`tools/k90auto/liveness-watch.sh`、`tools/k90auto/health.py`、`bsd/dev/annibale/` 电源管理路径 | 红 | 锁屏静置，串接电流表读数；预期 <0.5W，无异常唤醒/看门狗重启；存电流表示数照片 + `idle-sample`/`liveness-watch` 长时日志 | P2 / `evidence/W14/126/` |

- 行「混合路线分工」与 K90 代码映射一致：UEFI/XNU 框架取 UniXNU，CPU 拓扑/GPU/Metal/Wi-Fi/基带/显示/相机/APFS/TrollStore/双系统取 HackiOS K90，触控/音频/指纹/分区从 Turbo 实机重写。

---

## 第三部分：驱动与内核移植适配步骤（按 K90 全景顺序）

> 每一节都遵循同一节奏：**① 读 K90 源码锚点 → ② 采 Turbo 真值 → ③ 改文件（仅改常量/时序/节点，先不动架构）→ ④ 关掉未知开关、单步 boot-arg 打开 → ⑤ 验收+回退**。

### S1 引导与平台层（对应 W1、W2、W4）

1. 建 `common/devices/turbo4pro.conf` 与 `xnuloader/platform_turbo4pro.h`，参照 `platform_private.h` 逐字段替换：`io_base/io_size`、`gic_dist/gic_redist/gic_redist_size/gic_redist_stride`、`uart`、`cores/core_mpidr/small_cores`、`fb_base`。**`uart=0` 先保留**（避免早期控制台卡死）。
2. 建 `Platforms/Xiaomi/turbo4proPkg`：从 `annibalePkg` 复制，换 `FdtBlob`（Turbo base DTB + dtbo 经 `fdtoverlay` 合并）、`Resources/Configs/turbo4pro.toml`（FD 加载地址需实测）、面板 XML（`tools/dts2panelxml.py` 从 Turbo DTB 生成）。
3. XNU 117 补丁逐条审查：保留 `rootdev=md0`、`launchd_unsecure_cache=1`、16 GiB vnode 层、GIC/PSCI/arm64e 补丁；把 `desiredvnodes` 上限按 16 GiB 保留；`ANNIBALE_DUAL_CLUSTER` 等簇数相关宏按 Turbo 实际簇数调整。
4. 先以 `fastboot boot` 验证进入 `xnuloader` 菜单与 XNU 早期命令行，串口/DTB 日志存 `baseline/`。

### S2 CPU / 内存（W2、W4）

1. **MIDR 冲突已裁决，按真值改码**：`7×A720(0xd81) + 1×X4(0xd82)`，EPSS 4 域 `2+3+2+1`，MPIDR `{0,0x100..0x700}`；`platform_turbo4pro.core_mpidr` 替换、`small_cores=0x7f`、关闭 `ANNIBALE_DUAL_CLUSTER` 或重写 `annibale_k90_classify_mpidr()`；`annibale_cpufreq.c` 与 `GenericARMPE.cpp` 按公版 Cortex 4 域重写，不再沿用 K90 8×Oryon 双簇模型。
2. `annibale_cpufreq_scmi.inc`（SCMI `0x17b4e000` / doorbell `0x17830000`）与 `annibale_cpufreq_gemnoc.inc`（`0x24100000`）的基址、频率表从 Turbo DTB/sysfs 重写；默认 `cpufreq=0` 关掉，逐档打开验证。
3. 内存窗口：`loader_05_layout_run_kernel.inc` 按 UEFI memory map 最大连续区间分配；把 `memsize=340000000` 调整为 Turbo 实测可用上限；排查 `reserved-memory`/CMA，目标 `hw.memsize≈15.9GB`、`CmaTotal≤512MB`。

### S3 显示 / 触摸（W3、W5）

1. `MiniFramebuffer*.inc`：DPU 版本（12.0 vs 11.x/lite）、DMA 通道数、面板分辨率/DSC/背光节点全部按 Turbo DTB 重写；先保留 CPU 扫描输出保可见，再开 DPU 缩放/Vsync/120Hz。
2. `annibale_goodix.c` 是 **K90 Goodix SPI 驱动**，Turbo 触控 IC 与总线都可能不同：按 DTB `compatible` 决定是复用（改 SPI/I2C 地址与 IRQ）还是新写 `annibale_touch_<ic>.c`；先 `touchscreen=0` 只验证单点，再逐项打开多指/报点率/防误触。

### S4 GPU / Metal（W6，最难，允许降级）——K90 gen8 内核 + UniXNU/NativeMetal 分层融合

> 官方参照：`UniXNU/NativeMetal@19d7e705`（Adreno 740/750、macOS 27.3、Mesa pin `85fda3b36405`）。**不可直接替换**：其芯片白名单只认 `0x43050a01`/`0x43051401`，PM4/GMEM/UBWC/GOP 全锁 740（3 MiB GMEM、3048×2032）。完整逆向与 S0–S7 落地见 `Turbo4Pro-NativeMetal-GPU驱动适配分析.md`，P8 提示词可直接复制执行。

1. **固件先行**：从 Turbo `/vendor/firmware` 拿自己的 pfp/me/ze/zap，禁止用 K90 `gen80000_zap.mbn`；`gen80000_gmu.bin` 与 K90 SHA256 一致可复用。
2. 在 `bsd/dev/adreno8/` 只改硬件常量与阶段判据（GPU base `0x3d00000`、IRQ `332/112`、**GMEM 按 825 实测裁定，禁止沿用 830 的 12MB 或 740 的 3MiB**、CCU/slice=4/2、RB 数、speed_bin、GMU 固件长度、HFI 版本）；用 `adreno8=N` 逐阶段推进，每阶段成功判据见 K90 `2026-10-24-a830-command-startup.md`。
3. **引入 NativeMetal 的 A/B 级组件**：`cpp/air-to-nir`（零 libLLVM 的 AIR→NIR→IR3 + 原子缓存，chip_id 换 `0x44030000`）、`schema/`（扩 825 常量与 1280×2772 GOP）、`rust/metal-plan`（布局/GMEM/UBWC 常量换 825）、`IbWriter` 分段契约与 PAC 边界；不采用其 `IOGPUMetalDevice`/`AGXAccelerator 0x4147` 路径，iOS 26.6.2 仍以 K90 `annibalemetal.m` 的 `_MTLDevice` + `initWithAcceleratorPort:` + `AnnibaleGPU` 为底座。
4. **新建 `cpp/pm4-a825`**：从 Mesa `a8xx.xml` 生成寄存器头，重写 a740 的 emitter/gmem/ubwc/descriptors/sysmem_3d 与静态寄存器表；同代协议（4 KiB 页表、S2CR、fence、AIR→NIR→ir3）标蓝复用，但必须按核对表 43–45 行各给一条验证方法。
5. `adreno8=23` 全通过后，再接 `AnnibaleGPU.cpp` + `annibalemetal.m` + 825 AIR 库；失败时退回 CPU 软渲染保桌面可见，不阻塞其他周。

### S5 存储 / APFS（W7）

1. `annibale_ufshc.c`：替换 `UFSHC_PHYS`、`UFS_GCC_PHYS`、IRQ、UIC/PHY 参数；**1 TB 必须核对 64-bit LBA 路径**（行 62）。
2. `bsd/miscfs/apfs/` 写入引擎架构（单事务+检查点、双 32 MiB 元数据槽位）整块复用，仅调整 `darwin_var` 大小与分区起始 sector（行 104/108）。
3. 验收顺序：`ufs_native=1` → GPT 识别 → APFS 挂载 → snapshot 创建/回滚 → GB 级写入一致性。

### S6 Wi-Fi / 蓝牙 / 基带（W8、W9）

1. **Wi-Fi**：K90 的 `ath12k` 针对 WCN7850 PCIe（MHI）。先在 Turbo DTB 确认 wlan 芯片与总线；同芯片则复用 `mk-ath12k.sh` 与 `wifi/lx`，仅换 `pcie_bdf`、固件与 `wifi_mac`；不同芯片需另找 Linux 驱动走 LinuxKPI 同一套编译框架。
2. **蓝牙**：按 DTB 确认 UART/PCIe 与 HCI 固件；`annibale_bt_hci.c` 的 `BT_EN` 时序与波特率按实测改。
3. **基带**：K90 X80 与 Turbo X75 固件名不同，`annibale_modem_*.inc` 的 SMEM/IPCC/MPSS 内存窗口、Sahara SBL、QMI/QRTR/QTEE 许可、WDS 数据会话全部要按 Turbo 重写；复用 v0.3.9 的「等基带服务就绪再建首次连接」与双卡分槽设计（`modem_nas_subscription`）。

### S7 相机 / 多媒体 / 音频（W12、W14）

1. 相机：`camsensor.py` 需要 Turbo 自己的 sensormodule `.bin` 生成寄存器表；ISP 基址/中断/时钟按 DTB 重写；`camera_formats_ios26.inc` 契约层复用。
2. Iris：若 Turbo 使用不同视频固件/硬件版本，`annibale_iris*.c` 的 MMIO/VIDCC/内存窗口重写；H.264/HEVC 编码先降级。
3. 音频：Codec/SmartPA/麦克风拓扑按 DTB 重写，`audio_plugin.c` HAL 插件框架复用。

### S8 传感器 / 指纹 / NFC / 红外 / 电源（W10、W11、W13、W15）

1. 传感器六件套：按 `/sys/bus/iio/devices/` 与 DTB `compatible` 逐条挂到 `annibale_sensors.c` → `input26_service.c` → `IOHIDFamily`。
2. 指纹：Turbo 为屏下短焦，与 K90 QFS4008 超声波不同；`annibale_fp.c` + `MiniAKS/MiniACM` 框架可复用，sensor 通信/校准/TA 与稳压器选路要新写；参照 K90 的 `K90-待办-TouchID人工录入.md` 做 16 步录入与锁屏一触解锁验收。
3. NFC（行 89 标蓝可参照）与红外（VINTF 已证实 HAL 存在）按 DTB 核实后接入。
4. 电池/充电/RTC：`annibale_battery.c` 电量计型号、`annibale_soccp.inc` 充电握手、温控阈值全按 Turbo 实测重写。

### S9 通用编译与部署（贯穿 16 周）

与 K90 同链，但把设备名/身份换为 `turbo4pro` + `iPhone18,2` + `iOS 26.6.2 (23G90)`：

```
物料(IPSW 18,2 + Turbo 固件)
  → mk-ath12k.sh → xnu26/build-macos.sh      [XNU 12377 + 新平台/驱动]
  → userland/build.sh (arm64e, LIB64 位)      [stage0/init/services/inject]
  → mk-mesa.sh → setup-mesa-arm64e.py → build-air.py
  → package.py                                [注入库 + Metal + 固件 → root.apfs]
  → xnuloader/build.sh → mkstandalone.py → reseal-loader-img.py
  → fastboot boot 临时验证 → 通过后再写入闲置槽位
```

---

## 第四部分：可直接复制给 AI 助手的提示词库

### P0 全局 System Prompt（每个施工会话开场粘贴一次）

```
你是高通 SM8735（REDMI Turbo 4 Pro / onyx）→ iOS 26.6.2 (23G90) / iPhone18,2 的
HackiOS + UniXNU 混合路线移植工程师与取值审计助手。

【工作区与参照源码】
- K90 v0.3.9 逆向报告：<粘贴 K90-v0.3.9-全代码逆向分析报告.md 对应章节>
- K90 v0.3.9 源码：hackios-xnu-kernel / hackios-xnu-userland / hackios-redmi-k90-annibale v0.3.9
- 混合路线核对表（126 行），取用来源三分法：红=实机重写 / 蓝=K90参照 / 绿=UniXNU框架
- 16 周按周施工计划（每日验收命令 + 放行条件）

【不可违反的纪律】
1. 每行只认核对表「依据」列指定的来源（具体 DTB 节点/属性、具体 sysfs、具体源码符号）。
   用户没给实测值时，只输出可执行采集命令或精确 grep 位置，标 [待核实: 命令]，绝不编造数值。
2. 严禁未经验证把 SM8750(K90) 的地址/偏移/中断号/固件名/设备身份填到 SM8735。
   2026-12-28 现场合并 DTB 已证实**同址可继承**：SMEM `0x81d00000`、UFSHC `0x1d84000`、
   apps_smmu `0x15000000`、GPU `0x3d00000`、splash `0xfc800000`、SPMI `0xc42d000`、
   TLMM `0xf000000`、PCIe RC0 `0x1c00000`、MDP `0xae00000`、DSI ctrl0 `0xae94000`、
   modem PAS `0x04080000`、**GPU `gen80000_gmu.bin` SHA256 一致**。
   **必须改**：GIC `0x17100000`（K90 `0x16000000`）、CPU MPIDR `{0..0x700}` 与 `small_cores=0x7f`、
   EPSS `0x17d91000..0x17d94000`、触控 `spi@a90000` Novatek、WCN7750、面板 1280×2772、
   `aqe.fw`/`sqe.fw`/`zap.mbn` 用 Turbo 版、iOS 身份 **V54AP/t8150**（非 V57）。
3. CPU MIDR/簇冲突已由现场 DTB + sysfs 裁决为 `7×A720(0xd81)+1×X4(0xd82)`、4 域 `2+3+2+1`；
   后续如再出现 Word 文档与实测冲突，仍先暂停该行、列出冲突与裁决实验，不许自行选边。
4. 每次回答按固定格式输出：
   [行号|检查项|待填参数|填写值|取用来源|依据核对结论|K90源码锚点|存疑项|下一条命令]
5. 修改代码必须声明落点（文件:函数/宏）、改了哪些常量、对应哪个 boot-arg、如何回退；
   先 fastboot boot 验证，禁止直接 flash。
6. 分层修改顺序：本项目载荷/驱动常量 → 内核与启动参数 → 最后才动 iOS 系统镜像；一次只改一处。
7. 每个工作日结束按 DoD 输出：验收原始输出、核对表回填行、git commit 摘要、日志打包清单。

收到后只回一行：「已进入 Turbo4Pro 混合路线施工模式」。
```

### P1 逐部分填表提示词（一次发一部分）

```
这是核对表「【第X部分名称】」的第【起】～【止】行（检查项/目标文件/待填参数/依据已填，填写值待补）：
[粘贴该部分表格]

请对每一行输出：
① 采集命令：DTB 节点给 `dtc -I dtb -O dts ... | grep -A<n> '节点@'` 的完整路径，
   sysfs 给完整绝对路径，源码给 `文件:符号`；
② 我回填真值后，你校验其格式/量纲是否与「依据」列一致；
③ K90 源码锚点（只用于定位，不得当值）；
④ 来源判定（红/蓝/绿）+ 一句理由；
⑤ 若我未提供真值，填写值写 [待核实: 命令]，不得预填。
本部分特别注意：【填入下方各部分的特化提醒】
```

各部分特化提醒（直接替换上面最后一句）：
- **UEFI(1–15)**：`SMMU_BASE/SMMU_IRQ/SID_TABLE/MDSS_BASE/UFSHC_BASE/PMIC_MODEL/HEADER_VER` 必须 SM8735 实测，禁止套 SM8750；RPMH_BASE 可标蓝但给校验方法。
- **XNU(16–32)**：MIDR/簇拓扑已裁决为 `7×A720 + 1×X4`、4 EPSS 域、MPIDR `{0..0x700}`；`AFFINITY` 逐核按 DTB `cpu@N reg`；`PAC_ENABLE` 标绿；频率四组已采（2.016/3.0144/2.8032/3.2064 GHz）。
- **GPU(33–45)**：`GPU_BASE/IRQ/型号ID/RB/GMEM/DCVS` 标红；`PGTBL_VER/HFI_VER/FENCE` 标蓝但各给一条"如何在 SM8735 验证成立"的实验；固件名从 `/vendor/firmware` 实测列出。
- **显示(46–57)**：注意 DPU 版本（12.0 vs 11.x/lite）、DMA 通道数与触控 IC 总线（SPI/I2C）；K90 是 Goodix SPI，不可假设 Turbo 相同。
- **存储无线(58–71)**：1 TB 触发 48-bit/64-bit LBA；Modem X75 与 K90 X80 固件名不同，全部重取。
- **音频相机(72–83)**：Codec/SmartPA/ISP/三颗 sensor 从 DTB 与 `/odm/lib64/camera/` 取，缺项标 `[待核实]`。
- **传感器电源指纹(84–94)**：指纹类型与型号必须从 DTB 与 `dmesg` 实测；NFC 可标蓝参照但给校验法。
- **ADT/构建(95–109)**：从你本地 `iPhone18,2_26.6.2_23G90_Restore.ipsw` 提取 DeviceTree/BuildManifest，锚定 iPhone18,2 身份；boot/darwin_var/槽位从分区表实测。

### P2 让 AI 从 K90 源码定位实现细节

```
请在我给出的 K90 v0.3.9 源码仓库中做只读逆向定位（禁止修改文件、禁止递归 grep 整个目录）：
目标硬件块：【如 UFS / GPU / 基带 / 触摸】
请输出：
1. 相关源文件清单（按 .c / .inc / .h 分组，给出精确相对路径）；
2. 每个文件里的入口函数、关键结构体、所有 *_PHYS / *_IRQ / *_BASE 宏及当前 K90 值；
3. 该驱动读哪些 boot-arg（对照 docs/analysis/boot-args.md）；
4. 依赖哪些 /dev/annibale-* 节点、IOKit 服务、用户态头文件与固件文件；
5. 移植到 SM8735 时必须改的常量清单 vs 可复用的协议/算法清单（红/蓝标注）；
6. 最小验证实验与失败回退开关。
只引用你能给出文件路径和行号的事实，找不到的写 [源码未找到]。
```

### P3 防错与汇总审计（每部分填完必跑）

```
4-A SM8750 套值扫描：把我刚填的所有「填写值」与下列 K90 已知值逐项比对
（GIC 0x16000000/0x16080000、apps_smmu 0x15000000、UFSHC 0x1d84000、
SMEM 0x81d00000、TLMM 0x0f100000、IPC C 0x00406000、AOSS 0x0c300000、
GPU zap gen80000_zap.mbn、身份 iPhone18,3/V57）：
凡与 K90 完全相同但依据列指向 SM8735 实机的行，逐个质疑并要求我提供实测证据，
否则降级为 [待核实]。

4-B 依据-来源自洽校验：逐行检查「依据」列的采集方法能否产出「填写值」的格式/量纲
（data-lanes 应得 lane 数而非地址；interrupts 需按 A=0→B+32 换算 INTID；
 sysfs gpu_model 是字符串而非地址）。不自洽的行给修正命令。

全表审计（126 行填完后）：
1. 统计红/蓝/绿行数与全部 [待核实] 行号；
2. 交叉一致性：DRAM 基址(UEFI.dsc vs ADT 内存映射)、MPIDR 簇数 vs cpufreq 组数、
   GPU SMMU SID vs SID_TABLE、iPhone18,2 身份 vs 构建命令与 IPSW 文件同源；
3. 风险 Top5（最可能导致无法启动/无显示/无渲染/无法挂载）与最小复现验证实验；
4. 输出「已确认参数包」供下一阶段驱动移植使用。
```

### P4 单子系统驱动移植提示词（每个驱动开工时粘贴）

```
任务：把 K90 v0.3.9 的【子系统名】驱动移植到 REDMI Turbo 4 Pro (SM8735)。
已确认参数包：[粘贴该子系统核对表真值行 + P2 源码定位结果]

按以下顺序执行并逐步汇报，每步都要给出文件:符号与证据：
1. 只读核对：对比 K90 源码与本子系统真值，列出必须改的宏/函数/设备树假设；
2. 分层落点：明确改哪些 bsd/dev/annibale/*.c|.inc、iokit/Kernel/*、bsd/sys/*.h、
   userland/src/services/*.h（同名头文件两边同步）、boot-arg 开关；
3. 最小化修改：只替换硬件常量与时序，保留协议/算法与 iOS 26 接口；
   不确定的常量保留 K90 值但显式标 // TODO: SM8735 实测，并在 boot-arg 默认关闭该分支；
4. 编译：给出精确命令（mk-ath12k.sh / xnu26/build-macos.sh / userland/build.sh / package.py / mkstandalone.py / reseal-loader-img.py）与成功判据；
5. 临时启动：给出 fastboot boot 命令与当日验收命令（来自 16 周计划该 Day）；
6. 回退：给出失败时的 boot-arg 降级开关与回退到本周起点镜像的步骤。
禁止：直接 flash、一次改多个子系统、编造未实测的寄存器值。
```

### P5 16 周每日推进提示词（每天开工/收尾各一次）

```
【开工】当前是第【N】周 Day【M】，目标与验收命令如下（粘贴该 Day 原文）：
- 已完成参数包：[粘贴已确认行]
- 上一日 git 提交与日志：[粘贴]
请给出：今天要改的文件清单（精确到符号）、要跑的采集/编译/启动/验收命令、
预期输出的量化判据、失败时的回退开关，并声明哪些参数仍是 [待核实]。

【收尾】今天真机输出如下（粘贴 dmesg / ioreg / sysfs / 日志）：
请逐条对照当日验收标准判定 PASS/FAIL；把新测得的真值映射到核对表行号并标注来源；
生成小步 git commit 标题（<area>: <summary>，正文含原因与 Tested:）；
列出次日风险与需要补采的依据。未观测到明确结果一律判 FAIL，不得放行。
```

### P6 16 周 ↔ K90 构建阶段咬合速查

| 周 | 硬件块 | 主要 K90 参照源码 | 关键核对表行 | 必用提示词 |
|---:|---|---|---|---|
| W1 | 环境与底座 | `docs/development.md`、`tools/release/*` | 1–15, 95–109 | P0+P1(A/H)+P5 |
| W2 | CPU/调度 | `GenericARMPE.cpp`、`annibale_cpufreq*`、`platform_private.h` | 16–32 | P0+P1(B)+P3+P4 |
| W3 | 触控 | `annibale_goodix.c`、`annibale_input.c` | 53–55 | P1(D)+P4 |
| W4 | 内存释放 | `loader_05*`、`annibale_ddr.c`、`annibale_boot_defaults.h` | 1–2, 103–104 | P1(A/H)+P4 |
| W5 | 显示 DPU | `MiniFramebuffer*.inc`、`MiniIOMobileFramebuffer.cpp` | 46–52, 56–57 | P1(D)+P4 |
| W6 | GPU 825 | `bsd/dev/adreno8/*`、`AnnibaleGPU.cpp`、`annibalemetal.m` | 33–45 | P1(C)+P2+P4 |
| W7 | UFS4.1/APFS | `annibale_ufshc*`、`bsd/miscfs/apfs/*` | 58–62, 104 | P1(E)+P4 |
| W8 | Wi-Fi7/BT | `wifi/lx/*`、`mhi_pcie*`、`annibale_bt_*` | 63–69 | P1(E)+P4 |
| W9 | 5G 基带 | `annibale_modem*` + 25 `.inc`、`AnnibaleBaseband*` | 70–71 | P1(E)+P4 |
| W10 | GNSS/NFC/IR | `annibale_nfc.c`、`annibale_ir.c`、`input26_*` | 84–89, 94 | P1(D/G)+P4 |
| W11 | 传感器 | `annibale_sensors*`、`input26_service.c` | 84–86 | P1(G)+P4 |
| W12 | 相机三 ISP | `annibale_camera*`、`camera_isp.c`、`camsensor.py` | 77–83 | P1(F)+P4 |
| W13 | 指纹+安全链 | `annibale_fp.c`、`MiniAKS*`、`inject_sb26_fod.c` | 87–88 | P1(G)+P4 |
| W14 | 音频/振动 | `annibale_audio*`、`annibale_haptic.c` | 72–76 | P1(F/G)+P4 |
| W15 | PMIC/充电/RTC | `annibale_battery*`、`annibale_soccp.inc`、`annibale_pmic_adc5.h` | 11, 90–93 | P1(A/G)+P4 |
| W16 | 集成回归 | `tools/release/*`、`tools/k90auto/*` | 110–126 | P3+P5 |

---

## 第五部分：第二遍自检结论与下一步

### 5.1 已核实的风险 Top 6

1. **CPU 拓扑已裁决（原最高风险已消解）**：现场 `/sys/firmware/fdt` + `cpuinfo` 证实 `7×A720(0xd81) + 1×X4(0xd82)`、EPSS 4 域 `2+3+2+1`、MPIDR 全 Aff2=0；**仍需注意** K90 的 `ANNIBALE_DUAL_CLUSTER` 与 `annibale_k90_classify_mpidr()` 按 Aff2 分簇在 Turbo 上会把 8 核全判为 E 簇，必须关闭或重写，否则调度失衡。
2. **GPU 825 vs 830 固件与阶段判据**：A830 的 `adreno8=23`、zap `gen80000_zap.mbn`、GMU 固件长度、speed_bin=232 都不能套 825。→ W6 先采固件再动代码。
3. **触控 IC 差异**：K90 是 Goodix SPI，Turbo 可能是不同 IC/总线。→ W3 先 DTB `compatible`。
4. **基带 X75 vs X80**：SMEM/IPCC/MPSS 内存窗口与固件名全部不同。→ W9 从零采集。
5. **1 TB UFS 4.1 64-bit LBA**：核对表行 62 已标 1，但驱动路径需在 `annibale_ufshc_rw.inc` 核实 64-bit 命令构造。
6. **iOS 26 身份与注入偏移**：目标 `iPhone18,2` 与 K90 的 `iPhone18,3` 不同；所有 23G90 缓存内 hook 偏移需按 18,2 的 IPSW 重新反推，不可照抄 `inject/` 中的常量。

### 5.2 证据缺口（需现场补采，AI 不得代填）

- Turbo 4 Pro 合并 DTB（base DTB + dtbo）与反编译 `.dts`（绝大多数红行的依据）
- `/vendor/firmware/` 与 `/odm/firmware/` 全量固件名清单
- `/sys/class/kgsl/kgsl-3d0/*`、`/sys/class/devfreq/*`、`/sys/bus/iio/devices/*`
- 完整 `iPhone18,2_26.6.2_23G90_Restore.ipsw` 内的 DeviceTree / BuildManifest / kernelcache 路径
- 分区表 `sgdisk -p` 与 `/dev/block/by-name/` 完整输出

### 5.3 建议马上做的三件事

1. 在 Turbo 4 Pro 的 Android 侧一次性跑完 DTB/分区/固件/sysfs 采集脚本，把结果存到 `baseline/onyx/`，并按 P0/P1 让 AI 逐行填核对表（先只填**依据能直接产出真值**的行）。
2. 用 P3 的「SM8750 套值扫描」跑一遍，把任何疑似照抄 K90 的值降级为 `[待核实]`。
3. 按 P4 从 **W2 CPU/内存** 开工（W1 底座已具备），直接按已裁决的 EPSS 四域与 `core_mpidr={0..0x700}` 改码；`GPU/基带/相机` 三块允许按计划降级，不阻塞主线。
