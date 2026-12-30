# REDMI Turbo 4 Pro：1.4 未决项攻取、全硬件清单与短焦指纹优化方案

> 采集时间：2026-12-28 16:15–16:23 GMT+8；真机直连 root（KernelSU）
> 设备：`25053RT47C` / `onyx` / `SM8735` / `Redmi/onyx/onyx:17/CP2A.260605.016/OS4.0.4.0.XOLCNXM`
> 全部原始输出存于 `evidence/Turbo4Pro/`（本轮新增 `bootimg/`、`ios-v54/`、`sensors/`、`fingerprint/`、`debug/`）
> 参照基线：K90 v0.3.9（`K90-v0.3.9-全代码逆向分析报告.md`、`K90-v0.3.9-iOS26适配与编译全景.md`）

---

## 0. 本轮结论速览

1. **1.4 四项：3 项已现场取到 / 澄清，1 项拆成两半——V54AP 设备树已完整解出，仅系统卷内两份 plist 无法离线解密。**
2. **Turbo 4 Pro 物理传感器只有 5 颗**（`lsm6dsv`、`qmc630x`、`tsl2522_fb`、`sip1328`、Goodix 短焦），其余 67 项是 Android/HAL 融合与小米虚拟传感器；**无气压计、无温湿度、无霍尔、无无线充、无已启用 NFC**。
3. **你的指纹是 Goodix 光学短焦屏下指纹，不是 K90 的高通 QFS4008 超声波。** 底层（TA、SPI、供电、IRQ、触控 FOD 联动、AOI）必须重写；但 K90 的**上层 iOS 生物识别策略与密钥/状态机层完全可复用**——这是「优化成你能用」的最短、最稳路径。

---

## 1. 1.4 四项攻取结果与你需要做的事

### 1.1 ✅ `vendor_boot_a` 基础 DT 与 `dtbo_a` 独立镜像——已取

| 项 | 实测 |
|---|---|
| `vendor_boot_a` | 96 MiB dump → `evidence/Turbo4Pro/bootimg/vendor_boot_a.img`；vendor_boot **header v4**，page_size 4096，vendor_ramdisk_size 37,688,257；内含两个 DTB：`483,533 B @0x23fc110`（基础）、`483,373 B @0x246273d`（备份/第二） |
| `dtbo_a` | magic `0xd7b7ab1e`，表头 0x20，单 entry，DTB `440,477 B @0x40`，含 **46 个 fragment** |
| 反编译 | `vendor_boot_a-base.dts`（3,355 节点，`model="Qualcomm Technologies, Inc. Tuna SoC"`、`compatible="qcom,tuna"`、`qcom,msm-id=<0x28f 0x10000>`）、`dtbo_a-overlay.dts`（1,682 节点，板级/GPIO/面板/指纹覆盖） |
| 合并复现 | `fdtoverlay -i vendor_boot_a-base.dtb -o rebuilt-merged.dtb dtbo_a-overlay.dtb` → 879,750 B；现场 `/sys/firmware/fdt` 为 847,177 B；差值来自 bootloader 应用 overlay 后重排与裁剪 `__overlay__` 壳，关键节点（`model`、`qcom,msm-id`、`qcom,chipid=0x44030000`、`xiaomi,vendor_names="O10U_n2_113_311"`、`NVT-ts-spi`、`wcn7750`、面板 `o10u_42_02_0a_dsc_vid`）逐项一致 |

**你需要做**：无。

### 1.2 ⚠️ GPU GMEM 精确值——三遍验收纠错：12 MiB 属 Adreno 830，825 参考 2 MiB，最终由寄存器裁定

- Android 侧 `/sys/class/kgsl/kgsl-3d0/*` 与 `/sys/kernel/debug/kgsl/kgsl-3d0/globals` **都不暴露 `gmem_size`**（`globals` 仅列 memstore/ucode/capturescript/GMU 缓冲池，`GMU CSW PRIV NON SECURE = 11,321,344 B` 不是 GMEM）。
- 现场确定值：`gpu_model=Adreno825`、`qcom,chipid=0x44030000`、`compatible="qcom,adreno-gpu-gen8-6-0"`、11 档 264–1150 MHz；DTB GPU 节点只有 `qcom,gpu-mempools` 页池，无 GMEM 容量属性。
- **纠错**：K90 `adreno8_gpu.c:481` 的 `/* 12 MiB GMEM ... */` 与 `0x04000000`（`GEN8_UCHE_CCHE_GC_GMEM_RANGE_MIN_LO`）是 **Adreno 830（SM8750，6 CCU/3 slice）** 的值；Word 核对表第 37 行 `12582912`（12 MB，"已确认"）同样来自 830 口径，两者不构成 Turbo 825 的独立二源互证。
- **Turbo 825 外部参考**：freedreno/Turnip Gen8 补丁把 `0x44030000` 注册为 `FD825`（**4 CCU / 2 slice**）；硬件参数表给 Adreno 825 GMEM **2 MiB**（Adreno 830 为 12 MiB，Adreno 810 为 576 KiB）。此值仅作初期参考，**不得直接写死进驱动**。
- **最终确认方式**：Android 用户态无安全 MMIO 通道，在 XNU `adreno8` 初始化阶段映射 `0x3d00000` 后读 `GEN8_UCHE_CCHE_GC_GMEM_RANGE_MIN_LO/HI` 与 `GMEM_RANGE_MAX` 寄存器，按实测差值裁定后再填 825 的 GMEM 与 UCHE base。

**你需要做**：无（此值到 W3 GPU 阶段由驱动自证；在此之前任何文档与代码均不得沿用 12 MiB / 6 CCU / 3 slice）。

### 1.3 ✅ V54 配置——设备树与系统卷 plist 已全部离线解出（2026-12-28 16:29）

**已取到的权威件（这是 `V54AP-Info.plist` 的等价源）**：

- `Firmware/all_flash/DeviceTree.v54ap.im4p`（67,382 B）并非加密，而是 ASN.1 `IM4P` + **LZFSE（`bvx2`）压缩**；用 `compression_tool -decode -a lzfse` 解出 Apple ADT 349 KB，再用 `ipsw dtree` 解析为 9,785 行 / 419 KB 文本与 JSON。
- 落盘：`evidence/Turbo4Pro/ios-v54/DeviceTree.v54ap.{adt,txt,json}`。
- 关键实证：`target-type="V54"`、`target-sub-type="V54AP"`、`compatible="V54AP","iPhone18,2","AppleARM"`、`model="iPhone18,2"`、`Product Name=iPhone 17 Pro Max`、`secure-root-prefix="md"`、`device-tree-tag="EmbeddedDeviceTrees-11156.160.23"`。

**系统卷 plist 已解出（无需越狱机）**：

- **23G90 的 AEA1 密钥已公开**：`ipsw extract --fcs-key` 直接取得 `094-97204-090.dmg.aea.pem`（EC PRIVATE KEY），随后 `ipsw extract --files --pattern 'jetsamproperties|V54|CMCaptureResources|CameraResources'` 解密挂载系统卷，共提取 5,330 个匹配文件。
- 已落盘 40 份核心配置到 `evidence/Turbo4Pro/ios-v54/`：
  - `LaunchDaemons/com.apple.jetsamproperties.V54.plist`（123,338 B，12 组 Default/Override，`Daemon.Override` 639 项，例：`com.apple.CommCenter` ActiveSoftMemoryLimit=36MB / InactiveHard=27MB / JetsamPriority=190）
  - `CMCapture.framework/V54/` **19 份相机 plist**：`CameraSetup.plist`、`AVCaptureSession.plist`、`Back{Wide,Tele,SuperWide}-ModuleConfig.plist` 与 `-IQTuning.plist`、`Front-ModuleConfig.plist`、`*-SDOFRenderingParameters.plist`、`*-DeviceInfoBase.plist`
  - `ThermalMonitor/V54AP-Info.plist`、EventTimingProfiles `V54.Default/Touch.plist`、`cam_mic_constraints-V54.plist`、`usr/lib/bbmasks/V54_*.dmc`（13 份）
- **你需要做什么**：无。K90 `tools/k90auto/package_jetsam.py` 中 V57 基线在 W4 直接整体换成上述 V54 真值，绝不改名沿用。

### 1.4 ✅ 蓝牙 `hci0`——已澄清，不存在采集遗漏

- 蓝牙实际处于 `curState=On`，已连接音频并播放（LHDCV5），`hci_version=V_6_0(0x0e)`、`manufacturer_name=29`（Qualcomm）。
- WCN7750 的 BT HCI 走字符设备 **`/dev/ttyHS0`（major 488, minor 0，组 `net_bt`）**，DTB 有 `qcom,wcn7750-bt` / `bt_tuna` 节点，`/sys/kernel/debug/bluetooth/{l2cap,rfcomm,sco}` 有内容；`/sys/class/bluetooth/` 为空是高通 vendor 栈的正常表现。
- **移植含义**：XNU 侧 BT 不能指望自动出现 `hci0` sysfs，必须按 `/dev/ttyHS0` + `hci_uart`/`bt_qca` 协议实现。

**你需要做**：无。

---

## 2. Turbo 4 Pro 全硬件清单（现场实证）

### 2.1 传感器：72 项 → 5 颗物理芯片

来源：`evidence/Turbo4Pro/sensors/sensorservice.txt`（`dumpsys sensorservice`）、`sensor-hal.txt`、`iio-full.txt`、DTS。

| 物理芯片 | 厂商 | 提供的硬件传感器 | DTB / sysfs 证据 |
|---|---|---|---|
| **lsm6dsv** | STMicro | 加速度计 (`type 1`)、陀螺仪 (`type 4`)、各自的 uncalibrated 版本 | `sensorservice` ver 28676 |
| **qmc630x** | QST | 磁力计 (`type 2`)、uncalibrated (`type 14`) | `sensorservice` ver 131329 |
| **tsl2522_fb** | amsAG | 环境光 (`type 5`, wake/non-wake)、原始光感 (`33171111`)、接近 (`type 8`, "Proximity Sensor" xiaomi Inc.) | `sensorservice` ver 131328 |
| **sip1328** | SI | 后置环境光 `back_lux` (`33171055/33171085`)、频闪 `flicker` (`33171056`) | `sensorservice` ver 256 |
| **Goodix 短焦指纹 + fod_detector** | Goodix / XiaoMi | `fod_detector` (`33171030`, XiaoMi V1.0, Wakeup)、指纹 `sensorId=5` | `dumpsys fingerprint` count=3；`/dev/xiaomi-fp` |

**其余 67 项为虚拟/融合/算法传感器**：QTI（gravity、linear_acceleration、rotation_vector、game_rotation_vector、geomagnetic_rotation_vector、significant_motion、tilt_detector、stationary/motion_detect、activity_recognition、wwan/hst）、XiaoMi（orientation、step_detector/counter、device_orientation、NonUi、Aod、Elevator_Acc_Grv、pickup、screen_down、knuckle、treadmill、dbtap_v2、har、pocket_mode、traffic_detect、eqm、collision_detection、gpd、offbody_detect、basement_detect、holder、healthy_use_of_mobile）、AOSP（7 个 corrected/fused 变体）、Google Dynamic Sensor Manager、Touch Sensor (`33171031` Xiaomi Large Area Detect)、ois_manager。

**明确缺席**（有权限 XML/DTB 实证，不要凭空写驱动）：
- 无气压计 / 环境温度 / 相对湿度：`/vendor/etc/permissions/sku_tuna/` 仅有 8 类权限（accelerometer、compass、gyroscope、light、proximity、stepcounter、stepdetector、head_tracker）。
- 无霍尔皮套开关 / 无线充电：`DTB mca_strategy_basic_wireless_class` 与 `quick_wireless` 均 `status="disabled"`，`support-hall = <0x00>`，`mca_charger_thermal support_wireless = <0x00>`。
- NFC 仅有 pinctrl 留脚（`gpio55`），未见已启用的 NFC 控制器节点，getprop 无 nfc 属性。
- UWB 未见节点或属性。

### 2.2 其他硬件子系统速查

| 子系统 | Turbo 4 Pro 实测 | 证据 |
|---|---|---|
| 相机 | 6 个 `com.qti.sensormodule.onyx_*`：`aac_imx882_wide_ii`(395KB)、`ofilm_imx882_wide_i`、`aac_ov08f_ultra_i`、`sunny_ov08f_ultra_ii`、`aac_ov20b40_front_i`、`sunny_ov20b40_front_ii`；`video0/1/32/33` + 22 v4l-subdev | `firmware/inventory.txt`、`sysfs/camera-fp.txt` |
| 音频 | `tuna-mtp-snd-card`；SIA91xx 双功放 `sipa_i2c_L@6C` / `R@6D`；`aw882xx_acf.bin` | `sysfs/net-bt-input.txt`、DTS:7318/7348 |
| 震动 | `aw8697_haptic.bin`，`input6=awinic_haptic`；DTS `aw8697` 20 处 | `firmware/inventory.txt`、DTS:20652 |
| 电量 / 充电 | `ti,bq27z561_master@55` 电量计；PMIC `pmk8550@0`、`pm7550ba@7`、`pmxr2230`；`smb1398_1_iin` 充电；电池 3.958V/53%/1.033A，USB PD 4.658V，UCSI 5V/3A | `sysfs/power_supply.txt`、DTS:21123/13653 |
| 显示 / 触控 | `o10u_42_02_0a_dsc_vid` 1280×2772@120Hz VIDEO DSC slice 640×12；背光 14bit 16383；Novatek `NVT-ts-spi@a90000` (`input100`) | `sysfs/display.txt`、`backlight.txt`、DTS:20513/29659 |
| Wi-Fi / BT | WCN7750；`wlan0 → 17110040.qcom,wcn7750`；BT `/dev/ttyHS0`、`hci_version 6.0`；固件 `wcn7750/wpss.mdt` | `sysfs/net-bt-input.txt`、`fingerprint/turbo-fp-extra.txt` |
| 指纹 | `xiaomi,xiaomi-fp` `"O10U_n2_113_311"`；IRQ GPIO131；RESET GPIO130；L16B 3.3V；netlink 25；Goodix HAL `/odm/lib64/hw/fingerprint.goodix_fod.so` + `/odm/lib64/libgf_hal.so`；`/dev/xiaomi-fp` + `/dev/mifp_id`；已录 3 枚 | DTS:34661-34672,6861-6905,2114；`dumpsys fingerprint` |
| 基带 | `MPSS.DE.7.0-CN-6e06ff7bad`，`qcom,tuna-modem-pas@04080000`，双卡 IMEI 并存 | `sysfs/getprop.txt`、DTS:3599 |

---

## 3. 你的短焦指纹 vs K90 超声波指纹：逐层对照

| 层 | K90 v0.3.9（高通 QFS4008 超声波） | Turbo 4 Pro（Goodix 光学短焦） | 可复用性 |
|---|---|---|---|
| **传感原理** | 超声波 CSI，TEAV 5×3 子区扫描（`findAOIRegion`/`findScanCoordinates`），带 `debug_lite ptype=0x05` CSI 遥测 | 光学短焦成像 + LHBM（局部高亮补光），Goodix `GdxInit`/`GdxEnc`/`QSEECom` | ❌ 全换 |
| **TA / 椭圆曲线** | QTEE `fingerpr_ann`（`policy_set_touchinfo` 0x92dd0）+ `fpapp` + `keymaster64` | Goodix QTEE TA（`QSEECom_start_app`/`send_cmd`/`send_modified_cmd`，`libQSEEComAPI.so` + `libdmabufheap.so` + `libion.so`） | ❌ 全换，命令号/UUID 不同 |
| **内核设备** | `/dev/annibale-fp`（0600 root:wheel），12 个 ioctl ABI | `/dev/xiaomi-fp` (487,0) + `/dev/mifp_id` (487,1)，小米 `xiaomi-fp` + Goodix 字符设备 | ❌ 新写 `/dev/turbo-fp` |
| **供电 / GPIO** | `FP_GPIO_1V8_EN=164`（1.8V）+ `FP_GPIO_IPC=85`；QUPv3_1 SE4 SPI 归 QTEE 独占 | L16B `pmxr2230_l16` 3.3V；RESET GPIO130；IRQ GPIO131（pull-down）；`netlink-event=25` | ❌ 全换 |
| **触控 FOD 联动** | `annibale_fp_notify_touch()` 打包 40B `fp_qfp_touch_event`（含 minor/major=160、4px 边界钳位）喂给 `fingerpr_ann` | Novatek `NVT-ts` 的 `nvt_set_fod_downup`、`/sys/devices/virtual/touch/touch_dev/fod_press_status`、`fod_detector` 传感器、`Touch_Fod_Enable`、`TOUCH_FINGERPRINT_AUTHSTATE`；面板 `mi,need-fod-animal-in-normal-enabled`；`disp_lhbm_fod:0` 线程 | ⚠️ 事件源换，联动逻辑可借鉴 |
| **AOI 坐标** | 1156×2510，`TEAV = "0,479,1817,675,1999"`（动态从 TA `GetConfigValue("TEAV")` 读） | **1280×2772 实测**：中心 `(646.5, 2513)`，椭圆半轴 `a=100, b=118`，矩形 `[546,2395,747,2631]`（见 §7.5，源 `aoi-result.json`） | ✅ 已标定，动态读取机制可借鉴 |
| **模板存储** | `/private/var/annibale/fingerprint/identities.bin`（`FID1` CRC）、`gk_ios_501.bin`（`FGK1`） | Android `/gf_data/encrypted_data/` + `/data/vendor/fpdata/gf_dynamic_persist.so`（动态加密/混淆） | ⚠️ iOS 侧需自建独立模板库，不共用 Android 加密模板 |
| **iOS 生物识别策略** | `MiniAppleKeyStoreArmBioUnlock(30s)` / `DropBioUnlock`；`MiniAppleCredentialManagerGrantBiometry` / `ClearAllBiometry`；`fp_ids_compute_bio_hash()`（SHA-256(uid‖uuid) 对齐 `bkdm1_catacomb.inc`）；隔离 `FP_IOS_GK_UID=501` | 无（Android 侧） | ✅ **完全可复用** |
| **ioctl ABI / 用户态** | 12 个 `ANNIBALE_FP_IOC_*`、`fptool.c`、16 步录入状态机、`fp_target_sysctl`（仅 SpringBoard 可写、5s 超时防抢触摸）、`fp_lock_target()` | 无 | ✅ **完全可复用**（换后端实现） |
| **Keymaster / Gatekeeper** | `0x205 / 0x220e / 0x220f / 0x21001-21003`（SM8750 `keymaster_a.img` 实测命令号） | SM8735 对应 `keymaster` TA 命令号需重核 | ⚠️ 设计可复用，命令号待校验 |

### 关键判断

**不要试图把 K90 的 `fingerpr_ann` 超声波代码「改改参数」套到短焦上**——两者是完全不同的传感器、不同的 TA、不同的 AOI 算法。真正优化成可用的方法是**把 K90 的 `annibale_fp.c` 当成一个「iOS Touch ID 标准后端框架」：保留上层 ioctl/策略/密钥/状态机，把 `fp_ta_cmd()` 与 `annibale_fp_hw.inc` 两个后端替换为 Goodix 短焦实现**。这样 `biometrickitd` / `fptool` / `MiniAKS` / `MiniACM` / SpringBoard 一整套 iOS 侧代码几乎不用动。

---

## 4. 分阶段落地方案（可直接派给 AI）

### 阶段 0：AOI 与 TA 精确标定（AOI 已完成现场标定；TA 命令待反汇编，见 §7.5）

产出 `evidence/Turbo4Pro/fingerprint/aoi-calibration/aoi-result.json`（**已完成**）：短焦中心 `(646.5,2513)`、判定矩形 `[546,2395,747,2631]`、椭圆 `a=100,b=118`；Goodix TA app 名/UUID 仍待反汇编（见 §1.4 与 §7.5）。

### 阶段 1：内核骨架 `/dev/turbo-fp`（不碰 TA）

- 从 `xnu/files/bsd/dev/annibale/annibale_fp.c` 复制结构，保留 12 个 ioctl 常量与所有 struct 定义（`sys/annibale_fp.h` → `sys/turbo_fp.h`），将 `fp_ta_cmd()` 改为「未实现返回 `ENOTSUP`」。
- 实现 `FP_TLMM_PHYS=0x0f100000`，按 4 KiB 页单独映射 GPIO130（RESET）与 GPIO131（IRQ），绝不映射 `qcom,gpios-reserved` 中的保留脚（TLMM:3772）。
- 实现 L16B 稳压器开/关与 `reset_high`/`reset_low`/`irq_default` 三组 pinctrl 切换；`TIC` 中断拥有者唯一。
- 验收：`fptool status` 能读出 `powered`、`gpio130_cfg/io`、`gpio131_cfg/io`、`panel_on`，`probe` 返回明确 `ENOTSUP` 而非崩溃。

### 阶段 2：Goodix QTEE TA 桥接（核心工作量）

- 参照 `/odm/lib64/libgf_hal.so` 的 `goodix::CaEntry::startTap / shutdownTap / sendCommand / setDeviceHandle` 与 `QSEECom_start_app / QSEECom_send_cmd / QSEECom_send_modified_cmd`，在 XNU 侧通过 QTEE 通道打开 Goodix TA，建立 `ion`/`dmabufheap` 共享内存。
- 把 `fp_ta_cmd()` 封装为 Goodix 命令帧；模板与 authenticator_id 存 iOS 侧独立 `/private/var/annibale/fingerprint/`（`FID1` + `FGK1` 格式可沿用），**不解析 Android 加密模板**。
- 命令号、TA 名称、初始化序列必须从 `libgf_hal.so` 反汇编与真机 `QSEE` 日志校验，**禁止猜值**。

### 阶段 3：短焦 FOD / 触控 / LHBM 联动

- `annibale_fp_notify_touch()` 不再打包 40B 超声波事件；改为消费 Novatek `NVT-ts` 的 FOD down/up 与 `fod_press_status`（`/sys/devices/virtual/touch/touch_dev/fod_press_status` 在 Android 侧实测为 0/1），并通过 `netlink-event=25` 与 `fod_detector` 对齐。
- 面板亮起时触发 LHBM 补光（对应 Android `setHbmMode` / `closeGlobalHbmMode` / `CMD_TEST_SZ_SET_GHBM_MODE` 与 `disp_lhbm_fod:0` 线程）；XNU 显示驱动需提供等效 `mi,need-fod-animal-in-normal-enabled` 行为。
- AOI 填 §7.5 实测的 1280×2772 框：中心 `(646.5,2513)`、椭圆 `a=100,b=118`、矩形 `[546,2395,747,2631]`；保留 K90 `fp_target_sysctl`（SpringBoard 专属写入、5s 超时）防止锁屏 HUD 抢触摸。

### 阶段 4：MiniAKS / MiniACM / BiometricKit 接入

- 直接复用 `annibale_fp_km.inc` 的 Gatekeeper 隔离 uid=501 与 `fp_ids_compute_bio_hash()`；**但 `0x205/0x220e/0x220f/0x21001-21003` 需在 SM8735 `keymaster_a.img` 上重新核对**。
- 保留 `MiniAppleKeyStoreArmBioUnlock(30)`、`GrantBiometry`、`ClearAllBiometry` 的触发时机与 `fp_bio_hash` 冷启动 primer。

### 阶段 5：16 步录入与验收

沿用 `fptool` 的 16 步录入流程与 `K90-待办-TouchID人工录入.md` 验收口径，替换为 Turbo 真机指标：锁屏一触解锁、重启后模板恢复、10 次解锁成功率统计、Android ↔ iOS 双系统往返、L16B 断电后不误触。

### 文件级改动清单

| 动作 | K90 源文件 | Turbo 目标 |
|---|---|---|
| 复用 ABI | `bsd/sys/annibale_fp.h` | `bsd/sys/turbo_fp.h`（PANEL 1280×2772、AOI 填 `(646.5,2513)` / `a=100,b=118` / `[546,2395,747,2631]`） |
| 复用骨架 | `bsd/dev/annibale/annibale_fp.c` | `bsd/dev/annibale/turbo_fp.c`（保留 ioctl/策略/状态机，替换 `fp_ta_cmd`） |
| 重写 | `annibale_fp_hw.inc` | `turbo_fp_hw.inc`（TLMM GPIO130/131、L16B、Novatek FOD、LHBM） |
| 校验后复用 | `annibale_fp_km.inc`、`annibale_fp_ids.inc` | 同名，核对 SM8735 keymaster 命令号 |
| 复用 | `userland/src/apps/fptool.c`、`MiniAKS*`/`MiniACM*` | 仅替换设备路径与 FOD 坐标 |
| 新增 | — | `tools/dts2panelxml.py` 输入换 `o10u_42_02_0a_dsc_vid`；`platform_turbo4pro` 加入指纹 GPIO/稳压器定义 |

**红线**：① 严禁把 K90 的 GPIO164/GPIO85、1.8V L9B/L16B、QFS4008 `TEAV` 坐标、`fingerpr_ann` 命令号写进 Turbo；② L9B 与 L16B 稳压器禁止同开；③ `TIC` 中断拥有者唯一；④ Goodix TA 命令不得猜值，须反汇编 + 真机日志双证。

---

## 5. 需要你配合的两件事（都很轻）

1. **短焦 AOI 像素框标定**（约 1 分钟，不影响手机）：
   - 亮屏解锁状态，用手指**按住你平时指纹解锁的那个圆圈中心不要松开**，然后告诉我一声，我执行：
     ```sh
     adb shell 'cat /sys/devices/virtual/touch/touch_dev/fod_press_status; dumpsys input | grep -i -A8 "NVTCapacitiveTouchScreen"'
     ```
     并结合 `wm size`（1280×2772）确定 FOD 中心与半径；再读一次松开后的值确认 0/1 翻转。
   - 如果你愿意，我可以顺手用 `adb shell dumpsys fingerprint` 读取当前已录 3 枚模板的状态（只读，不删不改）。
2. **V54 系统卷 plist**：✅ 已通过 23G90 公开 AEA1 密钥离线解出并落盘 `evidence/Turbo4Pro/ios-v54/`（见 §1.3），不再需要越狱 iPhone18,2。

---

## 6. 直接可复制给 AI 的 P7 提示词

```text
【P7 · Turbo 4 Pro 短焦指纹 → iOS 26 Touch ID 移植】
目标设备：REDMI Turbo 4 Pro (onyx / SM8735)，Goodix 光学短焦屏下指纹，
目标系统：iOS 26.6.2 (23G90) / iPhone18,2 / V54AP。
基线源码：/tmp/k90_analysis/repos/kernel 与 userland（K90 v0.3.9，QFS4008 超声波）。

1. 分层原则：保留 K90 上层 iOS 生物识别策略与 ABI
   （sys/annibale_fp.h 的 12 个 ioctl、annibale_fp.c 的 ioctl/状态机/
   fp_target_sysctl/fp_lock_target、annibale_fp_ids.inc 的 bio_hash、
   annibale_fp_km.inc 的 uid=501 Gatekeeper 隔离、MiniAKS/MiniACM 钩子、
   userland fptool.c），只替换硬件后端 fp_ta_cmd() 与 annibale_fp_hw.inc。
2. Turbo 真值（来自 evidence/Turbo4Pro/dtb/live-merged.dts:34661-34672,6861-6905,2114）：
   compatible="xiaomi,xiaomi-fp"，vendor_names="O10U_n2_113_311"，
   IRQ=TLMM GPIO131 (pull-down, 2mA)，RESET=TLMM GPIO130，
   供电=pmxr2230_l16 L16B 3.3V，netlink-event=25；TLMM base 0x0f100000，
   只映射 GPIO130/131 各 4KiB 页，禁止映射 qcom,gpios-reserved。
3. Goodix 短焦后端证据：/odm/lib64/libgf_hal.so 用 QSEECom_start_app /
   QSEECom_send_cmd / QSEECom_send_modified_cmd + libQSEEComAPI +
   libdmabufheap/libion；触控联动来自 Novatek NVT-ts 的 fod down/up、
   /sys/devices/virtual/touch/touch_dev/fod_press_status、fod_detector、
   netlink-event=25；补光对应 setHbmMode/closeGlobalHbmMode；
   面板 1280x2772 o10u_42_02_0a_dsc_vid 带 mi,need-fod-animal-in-normal-enabled。
4. 严格禁止：沿用 K90 的 GPIO164/GPIO85、1.8V、TEAV=(479,1817,675,1999)、
   fingerpr_ann 命令号或 Android /gf_data/encrypted_data 加密模板；
   L9B/L16B 不得同开；TIC 中断拥有者唯一；TA 命令号须反汇编 + 真机日志双证。
5. AOI 实测真值（evidence/Turbo4Pro/fingerprint/aoi-calibration/aoi-result.json）：
   屏幕 1280x2772，中心 (646.5, 2513)，椭圆 ((x-646.5)/100)^2+((y-2513)/118)^2<=1，
   判定矩形 [546,2395,747,2631]，LHBM 补光圈中心 (647,2513) 半径 130；
   禁止用 K90 TEAV=(479,1817,675,1999)，W3 联调复验右边界 x=745..760。
6. 交付：turbo_fp.h / turbo_fp.c / turbo_fp_hw.inc、fptool 适配、
   16 步录入与 10 次解锁验收清单；每步输出所依据的证据文件路径与行号。
```

---

## 7. 短焦 AOI 像素框现场标定 SOP（可逐步执行）

### 7.1 标定目标与原理

AOI（Area of Interest）= Goodix 短焦光学传感器在屏幕坐标系下的有效采集窗口。它决定 iOS 侧三件事：① 锁屏指纹提示圈 / LHBM 补光区域；② 触控 FOD 命中判定；③ 指纹图像裁切和坐标映射。K90 的 `TEAV=(479,1817,675,1999)` 属于超声波器件，**不可复用**。

Turbo 4 Pro 的硬件判据是双通道同步：
- **触控轴**：`/dev/input/event7` = `NVTCapacitiveTouchScreen`，`ABS_MT_POSITION_X` 0..127999、`ABS_MT_POSITION_Y` 0..277199，即 **触控原始值 = 屏幕像素 × 100**（`wm size` = 1280×2772，density 520）。
- **FOD 判据**：`/sys/devices/virtual/touch/touch_dev/fod_press_status`，手指落入触控 IC 固化的 FOD 区域时由 0 翻 1，离开回 0。

因此 **AOI = 所有 `fod_press_status=1` 时刻的触控坐标包络**，是硬件自证的精确框，无需猜半径。DTS 中并无 FOD 坐标属性（仅 `mi,need-fod-animal-in-normal-enabled` 两处），必须现场标定。

### 7.2 逐步操作（用户 + AI 分工）

| 步 | 谁做 | 具体操作 | 判据 / 留证 |
|---|---|---|---|
| 1 | 用户 | 手机回到 **Android 系统**（不能停留在 `ONYX XNU Debug` 枚举，否则 ADB 掉线），开启 USB 调试与 root（KernelSU），USB 连电脑 | `adb shell id` 返回 `uid=0(root)`；`adb devices -l` 显示 `product:onyx` |
| 2 | AI | 固定亮度与亮屏时间，避免标定中息屏 | `settings put system screen_brightness 160`；`settings put system screen_off_timeout 600000`（结束后恢复原值） |
| 3 | AI | 确认触控设备与轴范围、FOD 节点初值 | `/dev/input/event7` `NVTCapacitiveTouchScreen`；`fod_press_status=0`；`wm size=1280x2772` |
| 4 | AI | **同时启动两路只读采集**（Mac 两路 `adb shell`，各写独立日志）：① `getevent -lt /dev/input/event7 > touch.log`；② `while true; do echo "$(date +%s%3N) $(cat /sys/devices/virtual/touch/touch_dev/fod_press_status)"; done > fod_status.log` | 不修改任何系统设置或模板，仅监听 |
| 5 | 用户 | 按以下顺序做 **5 次点按**，每次按住 2 秒再抬指，每次之间停 1 秒：<br>① 息屏，手指直接按到**平时解锁用的圆圈中心**（会亮屏并尝试解锁）；<br>② 亮屏锁屏界面，按圆圈中心；<br>③ 中心**偏上约 40 px**；<br>④ 中心**偏下约 40 px**；<br>⑤ 中心**偏左/右约 40 px**；<br>⑥ 圆圈外（中心偏上约 200 px）作**负样本** | 每次抬指后告诉我「下一次好了」也可；一次跑完 6 下最省事 |
| 6 | AI | 停止两路采集，按毫秒时间戳配对 `ABS_MT_POSITION_X/Y`（除以 100 转屏幕像素）与 `fod_press_status` 的 0→1 / 1→0 翻转 | 输出 `evidence/Turbo4Pro/fingerprint/aoi-calibration/` 下的 `touch.log`、`fod_status.log`、`aoi-result.json` |
| 7 | AI | 由命中点集合计算 **中心 (cx,cy)、半径 r、矩形 [x0,y0,x1,y1]**；用负样本验证圈外 `fod_press_status` 保持 0 | 圈内 100% 命中、圈外 0% 命中；±40 px 内点必须全中 |
| 8 | AI | 将 Turbo 真值回填 `turbo_fp_hw.inc` 替代 K90 TEAV，并同步 LHBM 补光圈坐标；恢复第 2 步改过的亮度/超时设置 | 文档 §5 与 P7 提示词红线中的「待标定」改为实测值 |

### 7.3 最小可验证版本（若只想先定中心）

若不方便做 6 次点按，可只做 **第 5 步的 ① + ⑥**：按一次圆心、按一次圈外。两路日志即可直接给出中心坐标与「是否落圈」判据，误差约 ±40 px；正式移植前再补全上下左右 4 点确定精确边界。

### 7.4 现场采集记录（2026-12-28 16:31–16:33，已结束并还原设置）

- 采集：`touch.log`（1,083 行 / 77 KB，`getevent -lt /dev/input/event7`）+ `fod_status.log`（3,027 行 / 44 KB，毫秒轮询 `/sys/devices/virtual/touch/touch_dev/fod_press_status`），配对结果 `aoi-result.json`，脚本 `aoi_collect.py`，均存 `evidence/Turbo4Pro/fingerprint/aoi-calibration/`。
- 时钟对齐：`wall_ms - kernel_ms = 1798446660502`，由前 6 组配对中位数求得，9 组配对残差 **2.8–26.2 ms**（等于 FOD 轮询间隔 ~25 ms）。
- 亮度/超时已还原：`screen_brightness=19`、`screen_off_timeout=2147483647`、`screen_brightness_mode=1`（自动亮度开），备份见 `settings-orig.txt`；设备端 `/data/local/tmp/aoi_stop` 已清理。
- DTB 中的 `mca_nu1652_fod_data` / `mca_sc96281_fod_data` 是**无线充异物检测（FOD）**参数，与指纹 AOI 无关，切勿误用。

### 7.5 ✅ AOI 实测配对结果与工程参数（9 命中 / 1 未命中）

| 配对 | 触控簇 | 触控坐标范围（屏幕像素） | 中位 (x,y) | `fod=1` 时长 | 对齐残差 |
|---|---|---|---|---|---|
| F1 | T29 | (627, 2626) | (627, 2626) | 210 ms | 2.8 ms |
| F2 | T30 | x 607–718, y 2486–2610 | (662.5, 2548) | 476 ms | 3.0 ms |
| F3 | T31 | x 666–671, y 2400–2403 | (668.5, 2401.5) | 180 ms | 21.2 ms |
| F4 | T32 | x 635–668, y 2403–2410 | (651.5, 2406.5) | 480 ms | 10.9 ms |
| F5 | T33 | x 639–643, y 2601–2603 | (641, 2602) | 453 ms | 6.7 ms |
| F6 | T34 | (551, 2532)〔边缘短时〕 | (551, 2532) | 102 ms | 4.4 ms |
| **未命中** | **T35** | **(751, 2513)**〔负样本/去抖待复验〕 | (751, 2513) | — | — |
| F7 | T36 | (742, 2491) | (742, 2491) | 372 ms | 26.2 ms |
| F8 | T37 | (569, 2537) | (569, 2537) | 453 ms | 7.7 ms |
| F9 | T38 | x 630–632, y 2517–2519 | (631, 2518) | 372 ms | 14.5 ms |

**几何结论**（`aoi-result.json` `aoi_final`）：

- 命中点包络 `[551, 2400, 742, 2626]` → 中心 **`(646.5, 2513)`**，半宽 95.5 / 半高 113。
- **工程判定椭圆**：`((x-646.5)/100)^2 + ((y-2513)/118)^2 <= 1`。全部 20 个命中采样点满足（最大归一化距离 0.955），负样本 `(751,2513)` 归一化距离 1.092 → 正确排除。
- **判定矩形（±5 px 容差）**：`[546, 2395, 747, 2631]`；LHBM 补光圈建议中心 `(647,2513)`、半径 130 px（只做补光，不参与命中判定）。
- **置信度中-高、一处待复验**：T35 `(751,2513)` 与 T36 `(742,2491)` 仅差 9 px x / 22 px y 且间隔 150 ms，既可能是真实右边界，也可能是触控 IC 去抖窗口；W3 联调时用 `fod_press_status` 定点复测 `x=745..760, y=2490..2520` 即可收敛 ±5 px。
