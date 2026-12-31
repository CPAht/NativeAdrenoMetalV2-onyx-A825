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
