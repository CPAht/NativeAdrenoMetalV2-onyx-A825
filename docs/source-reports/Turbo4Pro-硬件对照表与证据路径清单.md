# REDMI Turbo 4 Pro ↔ K90 v0.3.9 硬件对照表 + 现场证据路径清单

> 采集时间：2026-12-28 16:05–16:12 GMT+8（真机直连，root via KernelSU）
> 设备：`8b882c23` / `25053RT47C` / `onyx` / `SM8735` / `Redmi/onyx/onyx:17/CP2A.260605.016/OS4.0.4.0.XOLCNXM`
> 全部原始输出存盘于 `evidence/Turbo4Pro/`；CPU 裁决详见 `Turbo4Pro-CPU与DTB现场裁决报告.md`。

---

## 第一部分：现场证据路径清单（手机路径 → 本地留证 → 关键值）

### 1.1 CPU 与合并 DTB

| 手机端路径 | 本地留证文件 | 关键实测值 | 状态 |
|---|---|---|---|
| `/proc/cpuinfo` | `evidence/Turbo4Pro/cpu/cpuinfo.txt` | 8 核；cpu0–6 `0x41:0x0:0xd81:r1`（A720），cpu7 `0x41:0x0:0xd82:r1`（X4） | ✅ 已采 |
| `/sys/devices/system/cpu/present`、`online`、`possible`、`kernel_max`；`cpu*/topology/*`；`cpu*/cpufreq/*`；`/sys/devices/system/cpu/cpufreq/policy*` | `evidence/Turbo4Pro/cpu/sysfs-topology.txt` + 上文 policy 采集 | `present=0-7`，`kernel_max=31`，4 个 policy：`0-1` 2.016GHz / `2-4` 3.0144GHz / `5-6` 2.8032GHz / `7` 3.2064GHz；驱动 `qcom-cpufreq-hw` | ✅ 已采 |
| `/sys/firmware/fdt`（847,177 B，实时合并 DTB） | `evidence/Turbo4Pro/dtb/live-merged.dtb`、`live-merged.dts` | `model="Qualcomm Technologies, Inc. Onyx based on SM8735"`，`compatible="qcom,tuna-mtp","qcom,tuna",...`，`qcom,msm-id=<0x2a9 0x10000 0x28f 0x10000>`，`qcom,board-id=<0x08 0x00>` | ✅ 已采并反编译 |

### 1.2 固件与分区

| 手机端路径 | 本地留证文件 | 关键实测值 | 状态 |
|---|---|---|---|
| `/vendor/firmware`、`/vendor/firmware_mnt`、`/odm/firmware`、`/vendor/lib64/camera`、`/odm/lib64/camera` | `evidence/Turbo4Pro/firmware/inventory.txt`（1176 项）、`key-blobs.txt` | GPU `gen80000_zap.mbn`/`aqe.fw`/`gmu.bin`/`sqe.fw`；相机 6 个 `com.qti.sensormodule.onyx_*`；震动 `aw8697_haptic.bin`；音频 `aw882xx_acf.bin` | ✅ 已采 |
| `/vendor/firmware/gen80000_{aqe.fw,gmu.bin,sqe.fw}`、`/odm/firmware/gen80000_zap.mbn` | `evidence/Turbo4Pro/firmware/gen80000_*` | `gmu.bin` 与 K90 v0.3.9 `root/fw/gen80000_gmu.bin` **SHA256 完全一致**；`aqe.fw`/`sqe.fw` 与 K90 **不同**；`zap.mbn` 12,088 B，SHA256 `f159b075…` | ✅ 已采并哈希比对 |
| `/dev/block/by-name/`（141 项） | `evidence/Turbo4Pro/partitions/by-name.txt`、`key-sizes.txt` | `darwin`→`sda35` 16 GiB；`darwin_var`→`sda36` 257,664,462,848 B；`darwin_nvram`→`sda37` 32 MiB；`boot_a/b`、`vendor_boot_a/b`、`dtbo_a/b` 均在 `sdd`；当前槽位 `_a`，`vbmeta.device_state=unlocked` | ✅ 已采 |
| `/dev/block/sda` 主 GPT（4K 逻辑块；`sgdisk` 在机上不支持 `-p`，已直接读扇区解析） | `evidence/Turbo4Pro/partitions/sda-first128.bin`、`sda-gpt-primary.bin`、`gpt-parsed.txt` | `primary_lba=1`，`backup_lba=257780735`（尾部 32 MiB），37 个分区；`userdata` 结束 LBA 190671866，`darwin` 起 190671872，间隔 6 块对齐 | ✅ 已采并解析 |

### 1.3 sysfs 与属性

| 手机端路径 | 本地留证文件 | 关键实测值 | 状态 |
|---|---|---|---|
| `/sys/class/kgsl/kgsl-3d0/*` | `evidence/Turbo4Pro/sysfs/kgsl-3d0.txt` | `gpu_model=Adreno825`，11 档 264–1150 MHz，`default_pwrlevel=10` | ✅ 已采 |
| `/sys/class/devfreq/*` | `evidence/Turbo4Pro/sysfs/devfreq.txt` | `3d00000.qcom,kgsl-3d0` governor `msm-adreno-tz`，`kgsl-busmon` governor `gpubw_mon` | ✅ 已采 |
| `/sys/bus/iio/devices/*` | `evidence/Turbo4Pro/sysfs/iio.txt` | `c42d000.qcom,spmi:qcom,pmk8550@0:vadc@9000`、`soc:qcom,pmic_glink_log:qcom,glink-adc` | ✅ 已采 |
| `/sys/class/backlight/panel0-backlight/*` | `evidence/Turbo4Pro/sysfs/backlight.txt` | `max_brightness=16383`（14bit），DRIVER=`msm_drm`，`OF_FULLNAME=/soc/qcom,mdss_mdp@ae00000` | ✅ 已采 |
| `/sys/class/power_supply/*` | `evidence/Turbo4Pro/sysfs/power_supply.txt` | battery 53% / 3.958V / 充电 1.033A；USB PD 4.658V；UCSI 5V/3A；无线充 | ✅ 已采 |
| `/sys/class/thermal/thermal_zone*` | `evidence/Turbo4Pro/sysfs/thermal.txt` | Thermal zone 列表（30 项，含 tsens / pmic / battery） | ✅ 已采 |
| `/sys/class/net/*`、`/sys/class/bluetooth/*`、`/sys/class/input/input*/name` | `evidence/Turbo4Pro/sysfs/net-bt-input.txt` | `wlan0 → 17110040.qcom,wcn7750`；`input100=NVTCapacitiveTouchScreen`；`input6=awinic_haptic`；`tuna-mtp-snd-card` | ✅ 已采 |
| `/sys/class/video4linux/*`、`/dev/*`、`getprop`（指纹） | `evidence/Turbo4Pro/sysfs/camera-fp.txt`、`touch-fp.txt`、`getprop.txt` | `soc:xiaomi_fingerprint`，供电 `rpmh-regulator-ldob16-pmxr2230_l16`；`gsm.version.baseband=MPSS.DE.7.0-CN-6e06ff7bad`；`ro.board.platform=sun`、`ro.soc.model=SM8735` | ✅ 已采 |
| `wm size`、`wm density`、`dumpsys display`、`chosen/bootargs` | `evidence/Turbo4Pro/sysfs/display.txt` + DTS | 1280×2772 / 520 dpi；`msm_drm.dsi_display0=qcom,mdss_dsi_o10u_42_02_0a_dsc_vid` | ✅ 已采 |
| 本地 IPSW：`iPhone18,2_26.6.2_23G90_Restore.ipsw` → `BuildManifest.plist` 与包内路径 | 直接解析 | `SupportedProductTypes=["iPhone18,2"]`，`DeviceClass=v54ap`，`ImageName=V54RestoreIPSW`；`Firmware/all_flash/DeviceTree.v54ap.im4p`（67,382 B）、`kernelcache.release.v54`（22,036,069 B）、`OS=094-95330-090.dmg.aea`（8,388,608,000 B）、`Cryptex1,SystemOS=094-97204-090.dmg.aea`（2,013,265,920 B，含 V54 plist）、`Cryptex1,AppOS=094-96441-094.dmg`（14,680,064 B）；注 `094-96626-090.dmg.aea` 是 Recovery 安装 Identity 的 OS 卷，非目标系统卷 | ✅ 已核实 |

### 1.4 原「仍无法在现场取到」四项：2026-12-28 16:15–16:22 攻取结果

| 项 | 攻取状态 | 实取结果 / 证据路径 | 剩余动作（如有） |
|---|---|---|---|
| `vendor_boot_a` 基础 DT 与 `dtbo_a` 独立镜像 | ✅ **已取** | `evidence/Turbo4Pro/bootimg/vendor_boot_a.img`（96 MiB，vendor_boot v4，cmdline 见内）；内含基础 DTB `483,533 B @0x23fc110` 与第二 DTB `483,373 B @0x246273d`；`dtbo_a.img` 前 1 MiB 含 overlay `440,477 B @0x40`（46 个 fragment）。已反编译 `vendor_boot_a-base.dts` / `dtbo_a-overlay.dts`，并用 `fdtoverlay` 重建合并 `rebuilt-merged.dtb`（879,750 B）与 `/sys/firmware/fdt`（847,177 B）核对关键节点一致（bootloader 合并时重排/裁剪冗余 fixup） | 无 |
| GPU `chipid` 对应 GMEM 精确值 | ⚠️ **三遍验收纠错：12 MiB 属 Adreno 830；825 外部参考 2 MiB，待寄存器裁定** | `kgsl-3d0/sysfs` 与 `/sys/kernel/debug/kgsl/kgsl-3d0/globals` 均不暴露 `gmem_size`；现场 `qcom,chipid=0x44030000`、`gpu_model=Adreno825`、11 档 264–1150 MHz；K90 `adreno8_gpu.c:481` 的 `12 MiB GMEM` / UCHE base `0x04000000` 是 **Adreno 830（SM8750，6 CCU/3 slice）** 口径；Word 核对表第 37 行 `12582912` 同为 830 口径，不构成 825 的二源互证。freedreno/Turnip Gen8 补丁把 `0x44030000` 注册为 `FD825`（**4 CCU / 2 slice**），硬件参数表给 825 GMEM **2 MiB**（830 = 12 MiB） | Android 用户态无安全 MMIO 通道；在 XNU `adreno8` 初始化阶段映射 `0x3d00000` 后读 `GEN8_UCHE_CCHE_GC_GMEM_RANGE_MIN_LO/HI` 与 `GMEM_RANGE_MAX` 寄存器差值裁定；此前不得把 12 MiB 写入驱动 |
| iPhone18,2 的 `V54AP-Info.plist` / `V54` 相机目录 / `com.apple.jetsamproperties.V54.plist` | ✅ **全部已取（16:29，无需越狱机）** | 23G90 AEA1 密钥已公开：`ipsw extract --fcs-key` 取得 `094-97204-090.dmg.aea.pem`（EC 私钥），`ipsw extract --files --pattern 'jetsamproperties\|V54\|CMCaptureResources\|CameraResources'` 解密挂载系统卷并提取 5,330 个匹配文件。已落盘 40 份到 `evidence/Turbo4Pro/ios-v54/`：`LaunchDaemons/com.apple.jetsamproperties.V54.plist`（123,338 B，含 12 组 Default/Override，`Daemon.Override` 639 项，如 `CommCenter` ActiveSoft=36MB/JetsamPriority=190）、`CMCapture.framework/V54/` **19 份相机 plist**（CameraSetup / 各 ModuleConfig / IQTuning / SDOF / DeviceInfoBase）、`ThermalMonitor/V54AP-Info.plist`（2,162 B）、`EventTimingProfiles/V54.{Default,Touch}.plist`、`cam_mic_constraints-V54.plist`、`usr/lib/bbmasks/V54_*.dmc`（13 份）、`DeviceTree.v54ap.{adt,txt,json}`（9,785 行，实证 `V54`/`V54AP`/`iPhone18,2`/`iPhone 17 Pro Max`） | 无；后续 W4 直接用 V54 真值替换 K90 `tools/k90auto/package_jetsam.py` 的 V57 基线，严禁混用 |
| 真机 `bluetooth` sysfs 目录 | ✅ **已澄清（非遗漏）** | 蓝牙实际 `curState=On`、已连音频（LHDCV5）、`hci_version=V_6_0(0x0e)`、`manufacturer_name=29`（Qualcomm）；HCI 走字符设备 `/dev/ttyHS0`（488,0，`net_bt`），DTB 节点 `qcom,wcn7750-bt` / `bt_tuna`，debugfs `/sys/kernel/debug/bluetooth/{l2cap,rfcomm,sco}` 有内容 | `/sys/class/bluetooth/` 为空是高通 WCN7750 `hci_uart` + vendor 栈架构的正常表现；移植 XNU 时需按 `ttyHS0` 实现 HCI 而非期待 hci0 sysfs |

---

## 第二部分：Turbo 4 Pro ↔ K90 v0.3.9 硬件映射对照表（单表）

> 列说明：`子系统/参数`｜`K90 v0.3.9 实测值与源码锚点`｜`Turbo 4 Pro 现场实测值`｜`证据出处`｜`来源（红/蓝/绿）`｜`移植动作`
> 红 = 必须按 Turbo 实机重写；蓝 = K90 协议/架构可复用但需替换常量；绿 = UniXNU/XNU 通用框架。

| 子系统 / 参数 | K90 v0.3.9（SM8750 / annibale） | Turbo 4 Pro（SM8735 / onyx，现场实测） | 证据出处 | 来源 | 移植动作 |
|---|---|---|---|---|---|
| **SoCID / 板型** | `qcom,sun`，`qcom,msm-id=<0x26a 0x10000>`，SM8750；iOS 身份 iPhone18,3 / **V57AP** | `qcom,tuna-mtp`/`qcom,tuna`，`qcom,msm-id=<0x2a9 0x10000 0x28f 0x10000>`，`qcom,board-id=<0x08 0x00>`，SM8735；iOS 身份 iPhone18,2 / **V54AP / t8150** | `dtb/live-merged.dts:5-7`；IPSW `BuildManifest.plist` | 红 | 新建 `identity_v54.h`（`target-type="V54"`），`mkidentity.py` 重生成；`com.apple.jetsamproperties.V54.plist`、`V54AP-Info.plist`、V54 相机配置全部替换，**不得沿用 V57** |
| **CPU 核型 / MIDR** | 8× Oryon 类（双簇 E6+P2），`small_cores=0x3f`，`ANNIBALE_DUAL_CLUSTER=1`；`annibale_cpu_topology.h` 按 Aff2 分 E/P | **7× Cortex-A720 (`0xd81`) + 1× Cortex-X4 (`0xd82`)**；4 个 EPSS 域 `2+3+2+1`；cpu7 `capacity-dmips-mhz=0x485`，其余 `0x400` | `cpu/cpuinfo.txt`；`cpu/sysfs-topology.txt`；`dtb/live-merged.dts` cpus 节点 | 红 | 纠错 Word MIDR；`small_cores=0x7f`；`small_cores_after=0`；**关 `ANNIBALE_DUAL_CLUSTER`** 或重写 `annibale_k90_classify_mpidr()` 为 4 域分类器 |
| **CPU MPIDR 数组** | `{0, 0x100, 0x200, 0x300, 0x400, 0x500, 0x10000, 0x10100}`（`platform_private.h:51`） | `{0, 0x100, 0x200, 0x300, 0x400, 0x500, 0x600, 0x700}`（全 Aff2=0，Aff1=0..7） | `dtb/live-merged.dts` `cpu@N/reg` | 红 | `platform_turbo4pro.core_mpidr` 替换；否则 `platform_core_index()` 只能识别前 6 核 |
| **CPU 调频硬件** | `annibale_cpufreq_scmi.inc` SCMI `0x17b4e000`/doorbell `0x17830000`；`annibale_cpufreq_gemnoc.inc` `0x24100000` | `qcom,cpufreq-epss`：`0x17d91000/0x17d92000/0x17d93000/0x17d94000`（各 0x1000）；IRQ SPI `30/31/19/738`；11 档频率 364.8–3206.4 MHz | `dtb/live-merged.dts:cpufreq_hw`；`cpu/sysfs-topology.txt` | 红 | 整块重写 EPSS 四域寄存器与 OPP；默认 `cpufreq=0`，逐域开启验证 |
| **GICv3 / ITS** | dist `0x16000000+0x10000`；redist `0x16080000+0x200000`，stride `0x40000`；ITS `0x16040000` | dist `0x17100000+0x10000`；redist `0x17180000+0x200000`，stride `0x40000`；ITS `0x17140000` | `dtb/live-merged.dts:1618,35563` | 红 | 更新 `platform_turbo4pro.gic_dist/gic_redist`，`gic_v3_irq.c`、`gic_v3_its.inc` 常量；stride 不变 |
| **UART 控制台** | `serial0 = /soc/qcom,qupv3_1_geni_se@ac0000/qcom,qup_uart@a9c000`，`stdout-path="serial0:115200n8"`，IRQ INTID 611；`uart=0` | **完全相同** `serial0` 路径、`stdout-path`、`hsuart0` 别名 `0x898000` | `dtb/live-merged.dts` aliases/chosen | 蓝 | 先保持 `uart=0`（QUP 时钟门控同理）；接探针后再开 |
| **DDR / 内存窗口** | 16 GiB LPDDR5X；XNU 窗口 `memsize=340000000`（约 13 GiB），`disable_dma32=on`；根 `memory` 节点占位 | `MemTotal=15590792 kB`（≈14.87 GiB）；DTB `memory` 多段合计 16,357,965,824 B（15.23 GiB），主段 `0xa00000000+0x200000000`(8G)、`0x8c0000000+0x140000000`(5G)；chosen 同样带 `disable_dma32=on` | `bugreport FS/proc/meminfo`；`dtb/live-merged.dts` memory/chosen | 红 | 按 UEFI memory map 重算最大连续窗口；`memsize=` 与 `zone_map` 逐档收敛，目标 `hw.memsize≈15.2GB` |
| **SMEM / splash / UFS / PAS 基址** | `SM8750_SMEM_PHYS=0x81d00000`；`splash_region=0xfc800000+0x2b00000`；`ufshc@1d84000`；`remoteproc-mss@04080000` | `smem_region@81d00000+0x200000`；`splash_region=0xfc800000+0x2b00000`；`ufshc@1d84000` IRQ `0x109`=SPI265；`remoteproc-mss@04080000`（`qcom,tuna-modem-pas`）；`mpss_region@88100000+0xcd00000` | `dtb/live-merged.dts:151,459,8682,3599,220` | 蓝 | **四项基址完全一致**，`fb_base=0xFC800000` 与 `SMEM_SEED=0x81d00000` 可直接继承；PAS compatible 换成 `qcom,tuna-*` |
| **GPU** | Adreno 830，base `0x3d00000`，gen80000 固件；`adreno8/` 23 阶段；`adreno8_zap.c` 读 `gen80000_zap.mbn`，GMEM 12 MiB / 6 CCU / 3 slice | **Adreno 825**，base `0x3d00000`，`compatible="qcom,adreno-gpu-gen8-6-0"`，`qcom,chipid=0x44030000`，IRQ `0x12c`(332)+`0x50`(112)，11 档 264–1150 MHz；FD825 = 4 CCU / 2 slice，GMEM 外部参考 2 MiB 待寄存器裁定；`/odm/firmware/gen80000_zap.mbn` + `/vendor/firmware/gen80000_{aqe,gmu,sqe}` | `sysfs/kgsl-3d0.txt`；`dtb/live-merged.dts:1206-1275`；`firmware/gen80000_*` | 蓝 | **base 与 GMU 固件一致**（`gen80000_gmu.bin` SHA256 与 K90 完全相同）；`aqe.fw`/`sqe.fw`/`zap.mbn` 必须换 Turbo 实机版；保留 K90 gen8 内核、按 825 常量重写，引入 `UniXNU/NativeMetal@19d7e705` 的 AIR→NIR→IR3 编译器/规划器/契约并新建 `cpp/pm4-a825`（详见 `Turbo4Pro-NativeMetal-GPU驱动适配分析.md`）；先 `adreno8=0` 单步推进 |
| **显示 / 面板** | MDP `0xae00000`，DSI ctrl0 `0xae94000`；P11 CMD 面板 **1156×2510**，DSC 1.2 slice 578×10，4 lane；背光上限 0x3fff；`fbwidth=1206 fbheight=2622` | MDP `0xae00000`（`qcom,sde-reg-dma-version=0x30000`），DSI ctrl0 `0xae94000`；激活面板 `qcom,mdss_dsi_o10u_42_02_0a_dsc_vid` **1280×2772 @120Hz**，VIDEO mode，DSC 1.2 slice 640×12，8bpp/10bpc，4 lane；背光 `max_brightness=16383` | `sysfs/display.txt`；`sysfs/backlight.txt`；`dtb/live-merged.dts:29659-29830` | 红 | MDP/DSI 基址可继承；用 `tools/dts2panelxml.py` 对 `dsi_o10u_42_02_0a_dsc_vid` 重生成面板 XML（video mode、slice 640×12）；`fbwidth/fbheight/fbpitch` 改为 1280/2772 对应值并核对 `iPhone18,2` 状态栏布局 |
| **触摸** | Goodix，`xiaomi,touch-spi` @ `spi@a88000`（QUP1 SE2，15MHz），IRQ GPIO162，复位 GPIO161 | **Novatek** `novatek,NVT-ts-spi` @ `spi@a90000`（QUP1 SE4，控制器 50MHz / 设备 19.2MHz），`novatek,irq-gpio=<0x37 0x4e 0x2008>`，lcd_id GPIO `<0x37 0x1b>`/`<0x37 0x2e>`；`input100=NVTCapacitiveTouchScreen` | `dtb/live-merged.dts:20513-20548`；`sysfs/net-bt-input.txt` | 红 | **整块重写触控驱动**（协议、寄存器、IRQ、供电、坐标 1280×2772）；`touchscreen=` 从 K90 值改为新驱动档位，默认关，先单点再 5 点/120Hz |
| **Wi-Fi / BT** | WCN7850 **kiwi**，PCIe RC0 `0x1c00000`，`wlan-en` GPIO16、`sw-ctrl` GPIO18；BT reset PMIC GPIO；内核 ath12k | **WCN7750**（`wcn-hw-version="wcn7750"`），`firmware-name="wcn7750/wpss.mdt"`；PCIe RC0 `0x1c00000`（`pcie_sm 0x1d07000+0x7000`）；`wlan0 → 17110040.qcom,wcn7750` | `dtb/live-merged.dts:7915,7900,1081`；`sysfs/net-bt-input.txt` | 红 | 固件目录从 `wcn7850` 改 `wcn7750`；`wifi/lx/` ath12k 需核对 WCN7750 PCI DeviceID 与固件；GPIO 上电序列按 Turbo DTB 重写 |
| **相机** | titan/CAMSS，主摄 OV50E；sensormodule 名 `com.qti.sensormodule.annibale_*` | 6 个 `com.qti.sensormodule.onyx_*`：IMX882 wide（aac/ofilm）、OV08F ultra（aac/sunny）、OV20B40 front（aac/sunny）；video4linux `video0/1/32/33` + 22 个 v4l-subdev | `firmware/inventory.txt`；`sysfs/camera-fp.txt` | 红 | 相机 HAL/sensormodule 全换 `onyx_*`；CAMSS 基址与 CSIPHY/IFE 通道从 Turbo DTB 重采；`V54` 相机 plist 替换 K90 的 `V57` |
| **指纹** | MiniAKS/MiniACM，`/dev/annibale-fp`，L9B/L16B 稳压器二选一 | `soc:xiaomi_fingerprint`，`compatible="xiaomi,xiaomi-fp"`，`xiaomi,vendor_names="O10U_n2_113_311"`，IRQ `<0x37 0x83 0x00>`，`fp_3v3_vreg-supply`=`rpmh-regulator-ldob16-pmxr2230_l16`，`netlink-event=0x19` | `dtb/live-merged.dts:34661,34664`；`sysfs/touch-fp.txt` | 红 | 稳压器改用 PMX R2230 L16B；`TIC` 中断拥有者唯一；指纹模组厂商名从 `O10U_n2_113_311` 核对 |
| **音频 / 震动 / 电源** | PMIH010X haptics；TFA9866/SIA91xx 双功放；bq27z561 电量计 | `tuna-mtp-snd-card`、SIA91xx 双功放 `sipa_i2c_L@6C`/`R@6D`；`aw8697_haptic.bin`（awinic_haptic）；battery 3.958V/53%；PMIC `pmk8550@0`；IADC `c42d000.qcom,spmi:qcom,pmk8550@0:vadc@9000` | `sysfs/net-bt-input.txt`、`power_supply.txt`、`iio.txt`；`firmware/inventory.txt` | 红 | 功放/震动/电量计驱动按 Turbo 节点重写；`aw882xx_acf.bin` 随固件一起打包 |
| **SPMI / TLMM / PCIe RC0** | SPMI `0xc42d000` 同结构；TLMM `0xf000000` IRQ INTID 240；PCIe RC0 `0x1c00000` | **完全相同**：SPMI `0xc42d000` 五段窗口；TLMM `qcom,tuna-tlmm @0xf000000+0x1000000` IRQ `<0 0xd0 4>`；PCIe RC0 `qcom,pci-msm @0x1c00000`，`pcie_sm@0x1d07000+0x7000` | `dtb/live-merged.dts:8807,3763,1081` | 蓝 | 基址与中断直接继承；仅 compatible 中 `sun`→`tuna`、`pcie_sm` 窗口大小差异需核对 |
| **Modem / 基带** | `qcom,sun-modem-pas @04080000`；X80；SMEM `0x81d00000` | `qcom,tuna-modem-pas @04080000`；`gsm.version.baseband=MPSS.DE.7.0-CN-6e06ff7bad`；`oem_hw_8735.txt`；双卡 IMEI1/IMEI2 均存在 | `dtb/live-merged.dts:3599`；`sysfs/getprop.txt` | 红 | PAS compatible 改 `tuna`；modem 固件与 MBN 配置从 `/vendor/modem_firmware`/`modem_a` 重取；双卡分发逻辑沿用 `K90-待办-双卡同驻网.md` 但按 SM8735 槽位重写 |
| **分区 / 双系统** | `START`/`BOOT_SZ`/`VAR_SZ`/`GPT_BACKUP` 待填 | 4K 逻辑块 GPT：37 分区；`darwin` LBA 190671872–194866175（16 GiB），`darwin_var` 194866176–257772538（≈240 GiB），`darwin_nvram` 257772539–257780730（32 MiB）；备份 GPT LBA 257780735；槽位 `_a`，`unlocked` | `partitions/gpt-parsed.txt`、`by-name.txt`、`key-sizes.txt` | 红 | 回填核对表 103–105 / 108–109；`START=190671872`、`GPT_BACKUP=257780735`；`darwin_var` 已切出 240 GiB，可沿用 |
| **iOS 目标镜像** | iPhone18,3 / V57AP；`kernelcache.release.v57.macho`；`V57AP-Info.plist`；`com.apple.jetsamproperties.V57.plist` | iPhone18,2 / **V54AP / t8150**；`Firmware/all_flash/DeviceTree.v54ap.im4p`、`kernelcache.release.v54`、`094-95330-090.dmg.aea`(OS)、`094-97204-090.dmg.aea`(Cryptex1,SystemOS) | `iPhone18,2_26.6.2_23G90_Restore.ipsw` → `BuildManifest.plist` | 红 | **TARGET/DEV_TYPE/PLATFORM 全部改 V54**；jetsam/thermal/camera/DeviceTree 配置取 V54，不能复用 V57 |

---

## 第三部分：补采后 126 行核对表回填结果

本轮现场证据可直接消解原映射文档中以下 `[待核实]` 项：

| 核对表行 | 参数 | 原状态 | 回填真值 |
|---:|---|---|---|
| 1–2 | DramBase / DramSize | `[待核实]` | DTB `memory` 多段合计 15.23 GiB / `MemTotal=15590792 kB`，主段 `0xa00000000+0x200000000`、`0x8c0000000+0x140000000` |
| 11 | PMIC_MODEL | `[待核实]` | `pmk8550@0`；SPMI arb `0xc42d000`；`o10u` 电源域 |
| 47–48 | WIDTH / HEIGHT | `[待核实]` | `1280×2772`（`wm size` + DTB `0x500×0xad4`），面板 `o10u_42_02_0a_dsc_vid` |
| 95–97 | TARGET / DEV_TYPE / PLATFORM | `V57? 需实查` | **V54** / `v54ap` / `t8150`（iPhone18,2 IPSW BuildManifest 实证） |
| 98–100 | IPSW / KMC / DT 路径 | `需按 18,2 核对` | `Firmware/all_flash/DeviceTree.v54ap.im4p`、`kernelcache.release.v54`、`094-95330-090.dmg.aea`(OS)、`094-97204-090.dmg.aea`(Cryptex1,SystemOS) |
| 103–105 | BOOT_SZ / VAR_SZ / SLOT | `[待核实]` | `darwin` 16 GiB、`darwin_var` 257,664,462,848 B（≈240 GiB）、`darwin_nvram` 32 MiB，槽位 `_a` |
| 106 | SMEM_SEED | `[待核实]` | `0x81d00000`（`smem_region@81d00000 + 0x200000`），与 K90 同址 |
| 107 | FW_MAP | `[待核实]` | 1176 项清单已落盘；GPU `gen80000_*`、相机 `onyx_*`、Wi-Fi `wcn7750/wpss.mdt` |
| 108–109 | START / GPT_BACKUP | `[待核实]` | `START=190671872`（4K LBA），`GPT_BACKUP=257780735` |
| CPU 冲突 | MIDR / 簇拓扑 | 冲突未裁决 | **已裁决**：7×A720 `0xd81` + 1×X4 `0xd82`，4 EPSS 域 `2+3+2+1`，MPIDR 全 Aff2=0 |

1.4 四项已于 16:15–16:29 全部攻取：独立 `vendor_boot_a`/`dtbo_a` 已 dump 并用 `fdtoverlay` 复现合并；V54AP 设备树与 V54 系统卷内 `com.apple.jetsamproperties.V54.plist`、19 份 V54 相机 plist 已借 23G90 公开 AEA1 密钥离线解出（无需越狱 iPhone18,2）；`bluetooth`/`hci0` 已澄清为 `ttyHS0` 架构；GPU GMEM 经三遍验收纠错，12 MiB 属 K90 的 Adreno 830，Turbo 825（FD825 / 4 CCU / 2 slice）外部参考 2 MiB，最终以 XNU 寄存器裁定。
