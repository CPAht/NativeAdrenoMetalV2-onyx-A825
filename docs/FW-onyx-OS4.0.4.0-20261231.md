# 安卓固件包 `onyx` · OS4.0.4.0.XOLCNXM 深度解析（2026-12-31）

> 对象：`/Users/ht/Downloads/onyx_images_OS4.0.4.0.XOLCNXM_17.0`（12 GB Qualcomm fastboot 包，6 个 LUN）。
> 目的：把「本机硬件真值」从厂商包里挖出来，分成 **GPU 线能用 / iOS 线能用 / 不能用** 三档，避免继续靠猜。
> 解析器全部自研并随本仓发布（`tools/fw/`），不依赖 `lpunpack`/`7z`（本机 7-Zip 无 EROFS 支持，已实测）。

---

## 1. 包身份

| 项 | 值 | 来源 |
|---|---|---|
| 目录 | `onyx_images_OS4.0.4.0.XOLCNXM_17.0` | 目录名 |
| `vendor_boot` cmdline 指纹 | `onyx:15/OS4.0.3.1.XOLCN:user` | `vendor_boot.img` cmdline（**比目录名低一版，厂商包内容未跟着改指纹，勿当矛盾**） |
| cmdline 其他 | `erofs.reserved_pages=64`、`video=vfb:640x400,bpp=32,memsize=3072000` | 同上 |
| LUN 数 | 6（`gpt_main0..5.bin` + `rawprogram0..5.xml`） | `images/` |
| 扇区 | XML 全部 `SECTOR_SIZE_IN_BYTES=4096`；GPT 头里仍是 512 逻辑扇区的 `start_sector` 语义 | `rawprogram*.xml` |

---

## 2. LUN / 分区真值（iOS 线最需要的交叉核对表）

完整表见 `evidence/FW-onyx-OS4.0.4.0/lun-partitions.txt`（154 行）。与 iOS 线已经用过的设备名对齐后的关键行：

| 分区 | LUN | 起始 sector | 起始 | 大小 | 与 iOS 线既知名的对应 |
|---|---|---|---|---|---|
| `uefi_a` | 4 | 6 | 0.0 MiB | 5.0 MiB | `sdd1` |
| `uefi_b` | 4 | 245212 | 957.9 MiB | 5.0 MiB | `sdd34` |
| `boot_a` | 4 | 140326 | 548.1 MiB | 96.0 MiB | `sdd14` |
| `boot_b` | 4 | 385532 | 1506.0 MiB | 96.0 MiB | `sdd47` |
| `dtbo_a` / `dtbo_b` | 4 | 165030 / 410236 | 644.6 / 1602.5 MiB | 24.0 MiB | — |
| `vendor_boot_a` / `_b` | 4 | 184326 / 429532 | 720.0 / 1677.9 MiB | 96.0 MiB | — |
| `init_boot_a` / `_b` | 4 | 242758 / 480284 | 948.3 / 1876.1 MiB | 8.0 MiB | — |
| `misc` | **0** | 1024 | 4.0 MiB | 4.0 MiB | `sda12` |
| `devinfo` | 0 | 32768 | 128.0 MiB | （XML 记 0，实际 GPT 有值） | `sda18` |
| `persist` | 5 | 6656 | 26.0 MiB | 32.0 MiB | — |
| `super` | 0 | 241152 | 942.0 MiB | 11264.0 MiB | 动态分区容器 |
| `userdata` | 0 | 3124736 | 12206.0 MiB | 包内 `userdata.img` 1.72 GB | — |

**可用点**：`boot_a=548.1 MiB`、`boot_b=1506.0 MiB` 这两个绝对位置，正好解释 iOS 线为什么一直把 `boot_b` 当第二系统槽——它的 96 MiB 余量与本仓打包出的 `hakios-kernel`（96 MiB 定长）刚好对得上，不需要再靠 `fastboot` 猜槽。

`devinfo` 的 XML 尺寸写 0 但 GPT 里有实体，说明这行是「擦除/占位」语义；iOS 线读 `devinfo` 判槽时不能用 XML 尺寸当边界。

---

## 3. `super.img` 动态分区（`lp_probe.py` 解出，此前一直卡住的 header 错位已修）

- 容器：Android **sparse v1.0**，blk 4096，2,883,584 blocks（≈11 GiB），198 chunks。
- 逻辑布局：`4096` geometry / `8192` geometry 备份 / `12288` LP header / 之后每 65536 一个 metadata slot（3 槽主备）。
- LP 版本 **10.2**，`header_size=256`，`tables_size=1360`，`block_devices=[[2048,0]]`。

**关键修正**：这个厂商 `lpmake` 把四张表的描述符放在 header 内 **80 / 92 / 104 / 116**，不是 AOSP 的 24/36/48/60。判定依据是三重自洽——条目尺寸 `52 / 24 / 48 / 64` 与 `LpMetadataPartition`/`Extent`/`Group`/`BlockDevice` 完全吻合、偏移单调递增（0 → 936 → 1152 → 1296）、且 18 个分区名全部解出可打印 ASCII。之前读 24/36/48/60 得到 `tables_size=0x641b8af3`（1.6 GB 荒谬值）就是错位症状。

分区表（A 槽，全部 **erofs**；B 槽 9 个分区尺寸全 0 ⇒ 这个包里 B 槽动态分区是空的）：

| 分区 | 起始 MiB | 大小 MiB |
|---|---|---|
| `odm_a` | 1.0 | 1459.3 |
| `product_a` | 1461.0 | 5204.5 |
| `system_a` | 6666.0 | 932.4 |
| `system_dlkm_a` | 7599.0 | 14.6 |
| `system_ext_a` | 7614.0 | 779.8 |
| `vendor_a` | 8394.0 | 1622.5 |
| `vendor_dlkm_a` | 10017.0 | 54.7 |
| `mi_product_a` | 10072.0 | 0.3 |
| `mi_ext_a` | 10073.0 | 106.2 |

**可用点**：GPU 驱动模块（`msm_kgsl.ko`）与 Adreno 固件按 Android 15 的布局应该在 `vendor_dlkm_a`（54.7 MiB，最小、最好啃）与 `vendor_a`（1.6 GiB，内含 `/vendor/firmware` 与 `/vendor/lib*/libGLESv2_adreno.so`）。本轮**没有**做 EROFS 解压，见 §6 边界。

---

## 4. GPU 真值（从 `vendor_boot` 的 DTB 里挖出来，全部是设备自述，不是推断）

`vendor_boot.img` v4：`header_size=2128`、`vendor_ramdisk_size=37,688,257`、`dtb_size=966,906`（实际单 blob **483,533**，其余为 padding）。DTB 提取后逐节点解出：

### 4.1 OPP 频率阶梯 —— 3 个 speed bin

| bin | 档位数 | 顶频 | 说明 |
|---|---|---|---|
| bin0 | 11 | **1150 MHz** | 与 bin2 同阶梯 |
| bin1 | 9 | **1025 MHz** | 降档体（少 1150/1100/1050 三档） |
| bin2 | 11 | **1150 MHz** | 与 bin0 逐档同值 |

bin0/bin2 阶梯（MHz）：`1150, 1100, 1050, 937, 873, 763, 688, 644, 510, 362, 264`；对应 `qcom,level` `432,416,400,384,320,256,224,192,128,64,56`；每档都带 `qcom,acd-level`（如顶档 `0xa8285ffd`）。

**可用点**：本仓此前对 A825 的时钟假设是「顶频按 1.1 GHz 量级」，现在有设备自述的 1.15 GHz 顶档与 11 档 ACD 编码，`T3` 的 GOP/时钟表可以直接按这张表落，不必再猜。

### 4.2 GMU（A8XX 有独立 GMU，且是 gen8 命名）

```
compatible = "qcom,gen8-gmu"
reg = <0x3d37000 0x68000>, <0x3d70000 0x10000>      # 425,984 / 65,536 字节
qcom,gmu-freq-table = <500000000 64, 650000000 128>  # 两档：500 MHz@level64、650 MHz@level128
qcom,gmu-perf-ddr-bw = 6074218                       # KB/s ≈ 5.79 GiB/s
clock-names = gmu_clk, cxo_clk, axi_clk, memnoc_clk, ahb_clk, hub_clk
power-domain-names = cx, gmu_cx, gx
qcom,ipc-core = <0x400000 0x140000>
```

**可用点**：这条对 GPU 线是硬收益——GMU 有 **650 MHz** 这一档和独立的 `gx` 电源域。iOS 侧 `adreno8`/KGSL 移植若只按 A6XX「无 GMU」模型走，会漏掉 GMU 上电序列与 IPC 队列；本仓 `T2.x` 之后要在 `NmV2Device` 上电路径里显式加 GMU 使能。

### 4.3 SMMU / QTB / 微码区

| 项 | 值 |
|---|---|
| `kgsl-smmu@3da0000` | GPU SMMU 基址 `0x3da0000` |
| `gpu_qtb@3de8000` | `reg=<0x3de8000 0x1000>`，`iova-width=49`，`stream-id-range=0..1024`，`num-qtb-ports=2` |
| `qcom,kgsl-iommu@3da0000` | 子树含 `gfx3d_user` / `gfx3d_lpac` / `gfx3d_secure` 三个域（`vendor_boot` 字符串实见） |
| `gpu_microcode_region@94e9a000` | `reg=<0x94e9a000 0x2000>`（**8 KiB**，`no-map`），`zap-shader` 的 `memory-region` 也指它 |

**可用点**：微码区只有 8 KiB 且被 `zap-shader` 共用，说明 A825 的 SQE/GMU 固件不是整块常驻，而是「搬到这块再交给硬件」——与本仓 `T2` 里把微码上传当普通 BO 的假设不同，值得在 `NmV2Device` 里按该区实际寻址。

### 4.4 其他字符串实证

`vendor_boot` 内可直接搜到 `Adreno825`、`Adreno822`、`governor_msm_adreno_tz.ko`、`kgsl_3d0_irq`、`kgsl_smmu`、`kgsl-bus`、`kgsl_3d0_reg_memory`。`Adreno822` 与 `Adreno825` 同时存在 ⇒ 同一份 vendor 二进制同时服务 822/825 两个 SKU（Turbo 4 Pro 与 POCO F7 同板不同名），这也解释了上游 PR 里 `0x44030000`/`0x260000` 双 ID 的写法。

---

## 5. 面板真值（iOS 线 + 120 Hz GOP 直接可用）

`dtbo.img` 只有一个 **差分 overlay**（`/fragment@113`、`/fragment@114`），里面就是本机两块面板：

| 项 | `qcom,mdss_dsi_o10u_42_02_0a_dsc_vid` | `qcom,mdss_dsi_o10u_36_02_0b_dsc_vid` |
|---|---|---|
| 分辨率 | **1280×2772** | 1280×2772 |
| 帧率 | **120 Hz** | 120 Hz |
| DSI 时钟 | **1,110,990,000 Hz** | 同 |
| 压缩 | DSC：`version=18`(v1.2)、`bpp=8`、`bpc=10`、slice **640×12**、`slice-per-pkt=2`、block prediction 开 | 同 |
| porch | h 42/32，v 56/18 | 同 |

面板电源子树 `dsi_panel_pwr_supply_O10U`（3 个 supply entry）也在同一 overlay 里。

**可用点**：iOS 线此前对面板只知「1280×2772@120」，现在有了 DSC 的 slice/pkt 布局与 1.11 GHz 时钟——这正是本仓 `T3` 计划里 120 Hz GOP 与 scanout 需要的那组数。

---

## 6. 分档结论：哪些能用

### 6.1 GPU 线（`NativeAdrenoMetalV2-onyx-A825`）直接吸收

1. **1.15 GHz × 11 档 + ACD 编码** → `T3` 时钟/GOP 表的唯一真值来源，替换现有假设值。
2. **`qcom,gen8-gmu`（0x3d37000 / 0x3d70000，500/650 MHz，cx/gmu_cx/gx 三域）** → `NmV2Device` 上电序列必须补 GMU；现在有基址与两档频率，可先写「不碰 GMU」的退化路径 + 显式 TODO。
3. **微码区 8 KiB @0x94e9a000 且与 zap-shader 共用** → 修正「微码当普通 BO 上传」的错误模型。
4. **SMMU `iova-width=49`、QTB 2 端口、3 个 iommu 域（user/lpac/secure）** → 与内核侧 `bsd/dev/adreno8` 的域划分对齐，避免只映射 user 域。
5. **`Adreno822`/`Adreno825` 同包共存** → 支持上游「双 chip id」写法，不必二选一。

### 6.2 iOS 线直接吸收

1. **LUN 绝对位置表**：`boot_a=548.1 MiB@LUN4`、`boot_b=1506.0 MiB@LUN4`、`uefi_a/b=0/957.9 MiB`、`misc=LUN0@4 MiB` —— 与既有 `sdd14/sdd47/sdd1/sdd34/sda12` 一一对应，第二系统槽方案得到厂商包背书。
2. **面板 DSC 参数 + 1.11 GHz DSI 时钟**：display bring-up 与 120 Hz 的输入。
3. **`devinfo` 尺寸不能信 XML**：判槽代码只认 GPT，不认 `rawprogram`。
4. **`erofs.reserved_pages=64`**：内核 cmdline 里的 EROFS 预留页，如果 iOS 侧要读 vendor 分区镜像，得按这个对齐。

### 6.3 明确不能用 / 本轮没做

- **不能整包刷**：`flash_all*.sh` 会覆盖 A/B 两槽 `uefi`/`boot`/`abl`，会直接毁掉 iOS 线的引导链，只能取文件不能跑脚本。
- **`dtbo.img` 不是全量 DTB**：它只是差分 overlay，GPU 全量节点在 `vendor_boot` 的 dtb 里；反过来，面板只在 dtbo 里。两者要分开取。
- **本轮没做 EROFS 解压**，所以 `vendor_a` 的 Adreno 用户态库与 `/vendor/firmware/*.fw` 清单、`vendor_dlkm_a` 的 `msm_kgsl.ko` 都还**没有**落地到证据。已确认本机 7-Zip 无 EROFS 支持，下一步要自写 EROFS + LZ4 解压（`tools/fw/lz4legacy_cpio.py` 里已有可复用的 LZ4 block 解码器）。
- **`super.img` B 槽全空**：不能从本包取 B 槽动态分区做 A/B 对照。

---

## 7. 本轮交付的工具（全部自研、无外部依赖）

| 工具 | 作用 | 已验证事实 |
|---|---|---|
| `tools/fw/lp_probe.py` | Android sparse 读取 + LP 动态分区表解析 | 解出 LP 10.2 全表；修掉 4 个自身 bug（chunk 循环、`read_at` 漏 `(lsec-start)`、FILL 重复长度、geometry magic 位置） |
| `tools/fw/fdt_probe.py` | DTBO（`0xd7b7ab1e`）+ 裸 FDT 解析，按关键字筛节点 | 正确处理「一个 img 多容器」与「裸 dtb 多 blob」 |
| `tools/fw/dtb_node.py` | 按路径子串 dump 全部属性 | — |
| `tools/fw/dtb_gpu_truth.py` | 一次性输出 OPP 阶梯 + GMU + SMMU + 微码区 | 见 §4 |
| `tools/fw/lz4legacy_cpio.py` | LZ4 **legacy** 帧解压 + cpio 列举 | `vendor_ramdisk` 37,688,257 B → **88,758,016 B / 454 条目 / 11 块**；GPU 模块不在 ramdisk（只在 `vendor_dlkm`） |
| `tools/fw/rawprogram_table.py` | `rawprogram*.xml` → LUN 分区表 | 见 §2 |

**LZ4 legacy 格式踩坑记录**（值得留着）：帧内只有**一个** magic，之后反复 `[u32 压缩长度][载荷]`，**没有**每块的 magic 也没有每块解压长度；块内不压缩时按原样存放。按「每块一个 magic」写会立刻在第 2 块失败（实测第 2 块头 `0x0029c5cd` 被误读成 magic）。

---

## 8. 诚实边界

1. 所有数字都来自**本包自述**（DTB/XML/LP header），没有一条是本机运行时实测；与真机是否一致仍未在设备上交叉验证。
2. `kgsl-3d0@3d00000` 这个节点在本 DTB 里**自身没有任何属性**（属性分散在子节点），所以 `qcom,chipid`/`qcom,gpu-model` 不在包内；chip id `0x44030000` 仍沿用用户此前的设备识别结果。
3. §3 的「描述符在 80/92/104/116」是**按本包实测反推**的布局，不是 AOSP 头文件结论；换厂商/换版本可能又变，脚本里已加三重自洽断言。
4. `dtb_size=966,906` 与实读 483,533 不符，差额为 padding，未逐字节核对。
5. 没有解 EROFS，因此「vendor 里有 `a825_sqe.fw`/`a825_gmu.bin` 之类文件」这句话**尚未被证实**，只是 Android 15 的常规布局推断。

---

## 9. 2026-12-31 补：EROFS 已解开 —— GPU 模块、gen8 固件、Adreno 用户态库全部落地

上一版留的「EROFS 未解」已经补上：`brew install erofs-utils`（1.9.4，带 lz4/lzma）后 `dump.erofs` / `fsck.erofs` 可用，
`vendor_dlkm_a`、`vendor_a`、`odm_a` 三个分区按 §3 的 extent 表抽出后全部可读。

### 9.1 `vendor_dlkm_a`（409 inode / 405 文件 / 4 目录，398 个压缩，120.9 MB → 56.1 MB）

`lib/modules` 下共 **400 个 .ko**，GPU 相关的四个：

| 模块 | 大小 | sha256 前缀 |
|---|---|---|
| `msm_kgsl.ko` | 3,225,464 B | `e18c5732…` |
| `governor_gpubw_mon.ko` | 41,416 B | `cc3f4d34…` |
| `governor_msm_adreno_tz.ko` | 56,648 B | `c5c9f7a1…` |
| `gpu_dump_skip_cdev.ko` | 42,000 B | `1b083f1c…` |

`msm_kgsl.ko` 自述：`vermagic=6.6.57-android15-8-4k SMP preempt mod_unload modversions aarch64`，`license=GPL v2`；
含 **553 个 `gen8_*` 符号**，其中能直接定位架构成因的一批是 `gen8_hwsched_submit_drawobj`、`gen8_hwsched_send_recurring_cmdobj`、
`gen8_gmu_hfi_probe`、`gen8_hfi_irq_handler`、`gen8_gmu_gx_is_on`、`gen8_gmu_handle_watchdog`、`gen8_hwsched_create_hw_fence`。
⇒ 安卓侧走的是 **GMU HFI + hwsched** 提交模型，不是 RB 轮询模型；这与我们 iOS 线 `bsd/dev/adreno8` 现在的 RB 路径是两套东西（§9.4）。

### 9.2 gen8 固件（`vendor_a:/firmware`，全目录仅 63 个文件）

| 文件 | 大小 | sha256 |
|---|---|---|
| `gen80000_sqe.fw` | 111,892 B | `9c8f009b…`（头 `00000000 81005001 446d0001 …`，PM4 形） |
| `gen80000_gmu.bin` | 88,896 B | `1ad8175e…` |
| `gen80600_gmu.bin` | 88,964 B | `75b3282a…` ← **onyx / Adreno 825 专用别名** |
| `gen80000_aqe.fw` | 25,340 B | — |
| `gen71700_gmu.bin` | 81,348 B | `75b2c175…` |
| `gen70900_zap.mbn` / `gen70e00_zap.mbn` | 均 12,088 B | `4ee516f1…` / `2b810117…` |

**kgsl 里引用的名字集合**（`strings` 实证）：`gen80000_{sqe.fw,aqe.fw,gmu.bin,zap.mbn}`、`gen80300_{sqe.fw,gmu.bin,zap.mbn}`、
`gen80600_gmu.bin`、`gen71100_*`、`gen71700_gmu.bin`，另有整代历史 `a6xx/a7xx` 名。

### 9.3 `gen80000_zap.mbn` 不在 vendor —— 它在 **odm_a**

`vendor_a:/firmware` 里没有 gen8 的 zap，只有 gen7 的两份。改从 `odm_a` 抽，命中：

| 项 | 值 |
|---|---|
| 路径 | `odm_a:/firmware/gen80000_zap.mbn` |
| 大小 / sha256 | 12,088 B / `f159b075…` |
| 头 | `7f 45 4c 46 01 01 01` → **ELF 包装** |
| 与 gen7 zap 对比 | 三份同为 12,088 B，但内容各不相同（sha256 互不相等）⇒ 「定长 + 每代一份」，不能互相顶替（跨代能否加载未验证） |

⇒ 这条直接命中 iOS 侧：`adreno8_zap.c:141` 请求 `gen80000_zap.mbn`，如果只从 `vendor` 分区找，必然找不到；**onyx 的 zap 在 odm 分区**。

### 9.4 与内核侧四处对账（`$K/xnu-src/xnu-11417.140.69-annibale18/bsd/dev/adreno8/`）

| 内核侧请求 | 包里是否存在 | 结论 |
|---|---|---|
| `gen80000_sqe.fw`（`adreno8_gpu.c:188`） | ✅ 111,892 B | 名字与文件都对上 |
| `gen80000_aqe.fw`（同处） | ✅ 25,340 B | 对上 |
| `gen80600_gmu.bin`（`adreno8_gmu.c:315` onyx 别名） | ✅ 88,964 B | 对上，且证实「825 用 80600 名字」不是猜的 |
| `gen80000_zap.mbn`（`adreno8_zap.c:141`） | ✅ 但**在 odm_a** | 分区来源要改；vendor 里没有 |

### 9.5 Adreno 用户态库（`vendor_a:/lib64`，`lib64/egl`）

| 文件 | 大小 | 说明 |
|---|---|---|
| `egl/libGLESv2_adreno.so` | 6,215,288 B | 版本串 `V@0800.75.1 (GIT@7cd9369a93, I3835602fb2) (Date:05/26/26)`，`0800` = gen8 驱动系 |
| `egl/libEGL_adreno.so` | 83,960 B | — |
| `hw/vulkan.adreno.so` | 5,350,296 B | Vulkan 驱动 |
| `libgsl.so` | 2,284,152 B | kgsl 用户态封装，含 `KGSL_PROP_IS_LPAC_ENABLED`/`KGSL_PROP_UCHE_TRAP_BASE` 等 property 名 |
| `libadreno_utils.so` | 134,224 B | — |
| `lib64/libGLESv2_adreno.so` | **23 B** | 软链 → `egl/libGLESv2_adreno.so`（不是空文件） |

### 9.6 对两条线的净收益

1. **GPU 线**：`gen80000_*` 四件套齐了（sqe/aqe/gmu×2），且 **Adreno 825 用 `gen80600_gmu.bin`** 被厂商包证实；
   安卓驱动为 hwsched+HFI ⇒ 我们的 `NmV2Device` 上电路径应该按「GMU 先起、HFI 通道、hwsched」设计，而不是沿用 RB 假设。
2. **iOS 线**：zap 的真实来源是 **odm 分区**，`adreno8_zap.c` 的取文件逻辑要么改分区，要么把 zap 预置到 fw 目录。
3. **不做的事**：vendor blob（约 15 MB：6 MB GLES + 5 MB Vulkan + 3.2 MB kgsl + 固件）**没有提交进仓库**，只提交 sha256 清单，
   避免把厂商闭源二进制塞进 git。

### 9.7 诚实边界

- 大小与哈希是实测；但「gen80000_aqe.fw 未被 kgsl 在 hwsched 路径请求」只按字符串出现判断，未做运行验证。
- `msm_kgsl.ko` 的 **导出符号表未解析**（只按字符串统计），553 这个数含 `__bpf_trace_*`/`__kcfi_typeid_*` 前缀的符号，不是函数个数。
- zap 三份同尺寸但内容不同，是否「同尺寸是因为 ELF 头 + 固定 payload」未展开验证。
- 未解 `system_a` / `product_a` / `mi_ext_a`，也没查 `odm_a` 其它目录（只按 `/firmware` 定位）。

---

## 10. `msm_kgsl.ko` 的真符号表（不是 553 个函数）

### 10.1 为什么要重做

§9.3 里那个「553 个 `gen8_*`」是 `strings` 计数，里面混着 `__bpf_trace_*`（199）、`__kcfi_typeid_*`（184）、
`__SCK__*`（106）等编译器生成的符号，不能当函数名用。新写 `tools/fw/kgsl_symtab.py`：自研 ELF64 解析 + **自己应用 `.rela`**。

关键点：内核模块 `EXPORT_SYMBOL` 产生的 `__ksymtab*` 三元组初值全是 0，真值在 `.rela___ksymtab*` 里；
符号表下标必须与原始 `.symtab` 一一对应（`SECTION`/`FILE` 要占位），否则下标错位——这是第一版算出来的名字全乱的原因。

### 10.2 实测数字（`evidence/FW-onyx-OS4.0.4.0/kgsl-symbols.txt`）

| 项 | 值 |
|---|---|
| 段数 | 66 |
| `.symtab` 条目 | 20,996 |
| 应用的重定位 | 44,809 |
| `STT_FUNC` 带非零大小 | 2,606（GLOBAL 1,112 / LOCAL 1,494） |
| `STT_OBJECT` | 3,157 |
| **`gen8_*` 真函数** | **232** |
| 伪符号 | `__bpf_trace_*` 199 / `__kcfi_typeid_*` 184 / `__SCK__*` 106 / `__UNIQUE_ID_*` 18 / `__param_*` 6 / `_note_*` 2 |

最大的几个（`kgsl-gen8-functions.txt`）：`gen8_hwsched_process_msgq` 9,504 B、`gen8_snapshot` 6,676、
`gen8_start` 4,916、`gen8_ringbuffer_submitcmd` 3,360、`gen8_fault_header` 1,800、`gen8_hwsched_submit_drawobj` 1,784、
`gen8_gmu_probe` 1,468、`gen8_hwsched_hfi_start` 1,420、`gen8_gmu_first_open` 1,396、`gen8_hwsched_reset_replay` 1,276。

### 10.3 真正导出到模块外的只有 6 个

`__ksymtab`：`kgsl_add_rcu_notifier`、`kgsl_del_rcu_notifier`、`kgsl_gpu_frame_count`、`kgsl_gpu_num_freqs`、`kgsl_gpu_stat`；
`__ksymtab_gpl`：`mi_soc_gov_update_gpufreq`。

**没有一个 `gen8_*`** ⇒ gen8 全是模块内部符号（`GLOBAL` 只是模块内可见），外部拿不到 ABI。
对我们意味着：不能链接 kgsl 的 gen8 实现，只能**读它、对照它的结构**（这也是本仓库一直只借逻辑不整包塞的原因之一）。

---

## 11. zap 能不能跨代换？——不能（`evidence/FW-onyx-OS4.0.4.0/zap-compare.txt`）

`tools/fw/zap_check.py` 把 `adreno8_zap.c:adreno8_zap_parse()` 的规则逐条搬到 Python（`ehsize=52`、`phentsize=32`、
首 PH `type!=1 && p_offset==0`、`flags & 0x07000000 == 0x02000000` 为 hash 段、`0x08000000 + type==1` 为可加载段、
`minimum` 4 KiB 对齐、header ≤ 4096、`memory_size ≤ 0x2000`），五份文件全部 `ACCEPT`。

| 文件 | 大小 | sha256 | metadata | 代码段 | hash 段 | 判定 |
|---|---|---|---|---|---|---|
| `odm_a:/firmware/gen80000_zap.mbn` | 12,088 | `f159b075…` | 148 B | 948 B | 3,896 B | ACCEPT |
| 旧打包件（k90 来源，现留 `.k90orig-20261231`） | 12,088 | `288c7f33…` | 148 B | 948 B | 3,896 B | ACCEPT |
| `vendor_a:/firmware/gen70900_zap.mbn` | 12,088 | `4ee516f1…` | 148 B | **1,072 B** | 3,896 B | ACCEPT |
| `vendor_a:/firmware/gen70e00_zap.mbn` | 12,088 | `2b810117…` | 148 B | **1,948 B** | 3,896 B | ACCEPT |

逐字节差（以 odm gen8 为基准）：旧打包件 **只差 96 B，且全部落在 3,896 B 的 hash 段**（头 0、代码 0）
⇒ **同代不同签名**；gen70900 差 3,040 B、gen70e00 差 3,632 B ⇒ **跨代连代码段长度都不同，不能换**。

三条结论：

1. 跨代 zap 不可替换（代码段长度都不同，未做真机 PAS 验证）；
2. 同代 zap 只要签名段不同，**解析层分辨不出来**，只能靠「打包时用对文件」+ 构建期 sha256 断言；
3. 已把 `turbo4pro-port/onyx/fw-gpu/gen80000_zap.mbn` 换成 odm 原件（`f159b075…`），旧件留
   `gen80000_zap.mbn.k90orig-20261231`。驱动**不需要改**：`adreno8_zap.c:141` 走 `annibale_image_file("fw", …)`
   从 md1/md0 的 APFS `fw/` 目录读，链路是 `build.sh:420` 的 `cp ../fw-gpu/* root/fw/`。详见
   [`onyx-GPU-bringup-decision-20261231.md`](onyx-GPU-bringup-decision-20261231.md)。

---

## 12. 四个分区全解开（`evidence/FW-onyx-OS4.0.4.0/erofs-partitions.txt`）

新工具 `tools/fw/erofs_walk.py`（逐目录 `dump.erofs --ls` BFS 出清单）与 `tools/fw/erofs_restore.py`
（逐文件 `dump.erofs --cat` + 字节数校验）。为什么不用 `fsck.erofs --extract`：它遇到**一个**坏簇就整体退出，
大分区只能落几百个文件。

| 分区 | sb.blocks | 目录 | 文件 | 解出总字节 | 压缩文件 | 遍历错误 | 结果 |
|---|---|---|---|---|---|---|---|
| `system_a` | 234,215 (914.9 MiB) | 274 | 4,519 | 1,389.6 MiB | 4,088 | 0 | `fsck --extract` exit=0 |
| `mi_ext_a` | 26,763 (104.5 MiB) | 99 | 76 | 106.3 MiB | 74 | 0 | `fsck --extract` exit=0 |
| `odm_a` | 366,575 (1431.9 MiB) | 161 | 2,005 | 1,919.5 MiB | 1,931 | 0 | 逐文件 **1,922 成功 / 20 失败** |
| `product_a` | 1,307,377 (5106.9 MiB) | 549 | 1,652 | 4,887.7 MiB | 1,624 | **7** | 逐文件 **1,626 成功 / 10 失败** |

### 12.1 `product_a` 的 7 个遍历错误全在**一段连续 nid** 上

`/priv-app`、`/usr`、`/vm-system`、`/prebuilts/com.android.deskclocklib.res20190812`、
`/pangu/system/app/NQNfcNci/NQNfcNci.apk`、`/pangu/system/priv-app/SystemHelper/SystemHelper.apk`、
`/pangu/system/framework/oat/arm64/com.tms.nfc.vdex`；报错形如 `unsupported i_format 54334/2198/4930`、
`bogus i_mode (0)`。随机抽 6 个正常文件（`/app/MIS/MIS.apk` 24,224,913 B `PK\003\004`、`/lib64/libc++.so`
1,152,760 B ELF、`/app/Healthkit/lib/arm64/libc++_shared.so` ELF、两个 `*_vdex0237…`）字节数与签名字节全对
⇒ **不是抽取错误，是镜像里那一片 inode 元数据本身坏的**（`product_a.img` 的 sb `blocks` 也比分区实际小 102 MB）。

### 12.2 20 + 10 个失败文件的共同特征：**都是几十 MB 的压缩大文件**

`odm_a` 全清单见证据文件，典型：`libarcsoft_turbo_hdr_raw.so` want 90,269,088 got 82,051,072、
`models.mbundle` 25,271,476→8,073,216、`evass.mbn` 2,183,784→0；`product_a` 集中在 `/overlay/*`、`/pangu/*`。
小文件（含全部 GPU 相关：zap、qdcm json、`libadreno_utils`）**全部完好**。
判断：这是 **erofs-utils 1.9.4 对「大簇（big pcluster）压缩文件」的解码边界**，不是文件夹坏；
要完整取这几份大库，后续可换 `erofs-utils` 1.8/新 main 或改用 `fsck.erofs --extract` 逐个单文件跑。

### 12.3 各分区里真正有用的东西

- `system_a`：只有框架层 GPU 组件 —— `lib64/{libstatslog_gpustats,libgpuwork,libgralloctypes}.so`、`bin/{gpuservice,gpu_counter_producer}`、
  `etc/init/gpuservice.rc`、`etc/bpf/{gpuMem,gpuWork}.bpf` + `bpf/miui/MiuiBpfGpuMem.o`。**没有驱动、没有固件**（符合预期）。
- `mi_ext_a`：MIUI 附加（`etc/init/init.miui.mi_ext.rc`、`product/app/messaging`、权限 xml），与 GPU 无关。
- `odm_a`：**真正的 GPU 资产在这里** ——
  - `/firmware/gen80000_zap.mbn`（已采用）；
  - 33 份 `/etc/thermal-gl-*.conf`（`4k/normal/mgame/tgame/video/camera/arvr/highfps/huanji/per-*/class0/cgame/danmu/xingtie/yuanshen` 等），
    **内容是加密/二进制**（头 `6e 81 60 ae 0e 20 be d7…`），`--cat` 与还原件都不可读 ⇒ 只能当「有这份温控表」的事实，读不出参数；
  - `/etc/display/qdcm_calib_data_xiaomi_o10u_{36_02_0b,42_02_0a}_video_mode_dsc_dsi_panel.json`（面板校准，T3 扫描输出对齐可用）；
  - `/etc/camera/render/BuildIn/binShaders64/` **83 个 `*.bin`**：3 个 u32 头（`0x8740/0x7a6/0x2d54`）+ **zlib 流**，
    解出 `OGL_BASE.bin` 11,604 B、头 `ce ca 0b b1`（不是明文 SHRM，暂只作 shader 格式旁证）；
  - **`/lib64` 138 项里没有任何 Adreno/kgsl/gsl/vulkan 库**（全是相机/触控/显示特性：`libMiDispDevManager.so`、`libdither`、
    `libframemasterintf`、`vendor.xiaomi.hardware.framemaster-V1-ndk.so`、arcsoft 系列）。GPU 用户态库只在 `vendor_a:/lib64`。
- `product_a`：`/overlay/*` UI 层、`/pangu/*` NFC/TMS、apex —— 与 GPU 无直接关系，**唯一价值是确认「系统里没有别处藏 GPU blob」**。

### 12.4 GPU 侧净结论

**GPU 需要的四类文件全部到齐且有哈希**：固件（`gen80000_{sqe.fw,gmu.bin,aqe.fw}` + `gen80600_gmu.bin` + `gen80000_zap.mbn`）、
内核模块（`msm_kgsl.ko`）、用户态（`egl/libGLESv2_adreno.so`、`hw/vulkan.adreno.so`、`libgsl.so`、`libEGL_adreno.so`、`libadreno_utils.so`）、
校准（qdcm json）。**再解别的分区不会带来新的 GPU 材料**。

### 12.5 诚实边界

- 232 / 2,606 / 3,157 等数字来自自研 ELF 解析，未与 `readelf` 交叉验证（本机无 `llvm-objdump`，`readelf` 也不在 PATH）；
  但 `__ksymtab` 三元组靠 `.rela` 还原后能还原出 6 个合理名字，是自校验的一个强证据。
- 「大簇解码边界」是基于「失败件全是大文件、小文件全对」的推断，没有逐簇验证 cluster size。
- `odm_a` 的 `thermal-gl-*.conf` 只确认不可读，没有尝试解密（不猜算法）。
