# Turbo 4 Pro / K90 v0.3.9 / NativeMetal 交付物三遍验收报告

> 验收时间：2026-12-28 16:38–16:46 GMT+8（16:47 终检复现通过）  
> 验收范围：工作区 7 份交付 Markdown + `evidence/Turbo4Pro/` 97 份原始/派生证据 + 3 个 K90 子模块仓库 + `UniXNU/NativeMetal@19d7e705`  
> 原则：只改有确证的错；每处修改写出处与改法；不猜值、不沿用 K90/740 常量套 825。



---

## 1. 验收发现并已修复的 6 项确证问题

| #     | 严重度   | 问题（原表述）                                                                                                | 确证依据                                                                                                                                                                                                                                                                                                                        | 修复动作                                                                                                                                                      |
| ----- | ----- | ------------------------------------------------------------------------------------------------------ | --------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- | --------------------------------------------------------------------------------------------------------------------------------------------------------- |
| **1** | **高** | GPU GMEM 写成「Adreno 825 规格同为 12 MiB」「二源互证 12 MiB」；映射表第 37 行沿用 Word 的 `12582912`                         | K90 `adreno8_gpu.c:481` 注释 `/* 12 MiB GMEM ... */` 与 `0x04000000` 属 **Adreno 830（6 CCU/3 slice）**；Word 核对表第 37 行 `12MB(已确认)` 同属 830 口径，两者不是 825 的独立二源。freedreno/Turnip Gen8 补丁将 `0x44030000` 注册为 `FD825`（**4 CCU / 2 slice**），硬件参数表给 825 GMEM **2 MiB**（830 = 12 MiB、810 = 576 KiB）                                         | 全部 3 份文档 8 处改为「12 MiB 属 830；FD825 外部参考 2 MiB，**最终以 XNU 读 `GEN8_UCHE_CCHE_GC_GMEM_RANGE_MIN_LO/HI` 与 `GMEM_RANGE_MAX` 裁定**，此前不得写死」；映射表第 37 行同步纠错；P2 提示词加禁令 |
| **2** | **高** | 把 `094-96626-090.dmg.aea` 当作 iPhone18,2 目标 iOS 系统卷写入 3 处（对照表 41/79/93、主映射 186）                         | `iPhone18,2_26.6.2_23G90_Restore.ipsw` → `BuildManifest.plist`：Identity 0/1 的 `OS=094-95330-090.dmg.aea`（8,388,608,000 B）、`Cryptex1,SystemOS=094-97204-090.dmg.aea`（2,013,265,920 B，V54 plist 实际来源）、`Cryptex1,AppOS=094-96441-094.dmg`；`094-96626-090.dmg.aea`（218,103,808 B）仅属 Identity 2（Recovery Customer Install）的 OS 卷 | 全部替换为真实 OS/SystemOS 路径，并显式注明 `094-96626-090.dmg.aea` 为 Recovery 卷、非目标系统卷                                                                                  |
| **3** | 中     | 指纹节点写成 `dtb/live-merged.dts:1218643`（文件仅 36,823 行）                                                     | `live-merged.dts` 全文检索：`xiaomi_fingerprint` 在 **34661** 行，`xiaomi,vendor_names = "O10U_n2_113_311"` 在 **34664** 行                                                                                                                                                                                                           | 对照表第 74 行改为 `:34661,34664`                                                                                                                                |
| **4** | 中     | AOI 结果路径写成 `evidence/Turbo4Pro/fingerprint/aoi-calibration.json`                                       | 实际落盘为 `evidence/Turbo4Pro/fingerprint/aoi-calibration/aoi-result.json`；AOI 实测已完成                                                                                                                                                                                                                                            | 指纹方案阶段 0 交付条改为真实路径并回填实测中心/矩形/椭圆                                                                                                                           |
| **5** | 低     | 2 份 0 字节「留证」文件：`partitions/sgdisk-sda.txt`（Android `sgdisk` 不支持 `-p` 的失败输出）、`sensors/sensor-props.txt` | 空文件不能作为证据；1.2 节已写明机端 `sgdisk` 不支持 `-p` 且已改直读扇区解析                                                                                                                                                                                                                                                                            | 删除失败的 `sgdisk-sda.txt`；从同机原始 `sysfs/getprop.txt` 派生 67 行 `sensor-props.txt`；`094-97204-090.dmg.aea.pem` 落盘至 `ios-v54/` 留证                                 |
| **6** | 低     | 新增文档 §7 误引「§1.2 GMEM 纠错」，与本文 §1.2（管线）不符                                                                | 自检发现内部交叉引用错位                                                                                                                                                                                                                                                                                                                | 改为明确指向 `Turbo4Pro-全硬件与短焦指纹优化方案.md` §1.2 与 `Turbo4Pro-硬件对照表与证据路径清单.md` §1.4                                                                                |

---

## 2. 三遍验收明细

### 第一遍：内部逻辑与前后一致（通过）

| 检查项                                                         | 结果                                        |
| ----------------------------------------------------------- | ----------------------------------------- |
| 126 行核对表映射覆盖                                                | **126 / 126，缺失 `[]`，越界 `[]`**             |
| 7 份文档全部 `file:line` 引用有效性                                   | **0 异常**（此前 `:1218643` 已修）                |
| 错误表述残留（12 MiB 二源互证 / 旧 AOI 路径 / 旧 DMG 主路径 / `V57? 需实查` 现行值） | **0**（仅保留「原映射注」「Recovery 卷注记」等正确历史/澄清上下文） |
| 空证据文件                                                       | **0**（97 份均非空）                            |
| 文档间数值一致（CPU/GMEM/DMG/AOI/分区/V54/NativeMetal）                | 一致                                        |

### 第二遍：逐项溯源到原始证据并重算（34 / 34 通过）

| 类别            | 重算项                                                                                                                                                                                                              | 结果                 |
| ------------- | ---------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- | ------------------ |
| CPU / DTB     | 8 核 MPIDR `0x00..0x700` 全 Aff2=0；`cpuinfo` 7×`0xd81` + 1×`0xd82`；EPSS 4 域 `0x17d91000..0x17d94000` + IRQ SPI `30/31/19/738`；GIC `0x17100000`；UFSHC `0x1d84000`；SMEM `0x81d00000`                                 | 全部与 DTS/cpuinfo 一致 |
| GPU / 显示 / 外设 | `0x3d00000` / `0x44030000` / `Adreno825` / IRQ `332+112` / 11 档 264–1150 MHz；面板 `o10u_42_02_0a_dsc_vid` 1280×2772；Novatek `NVT-ts-spi@a90000`；`xiaomi_fingerprint` `:34661` / `O10U_n2_113_311` `:34664`；WCN7750 | 全部与 DTS 一致         |
| 内存 / 分区       | DTB `memory` 合计 `16,357,965,824 B`；4K GPT `backup_lba=257780735`；`darwin 190671872..194866175`、`darwin_var 194866176..257772538`、`darwin_nvram 257772539..257780730`                                             | 全部与原始二进制重算一致       |
| 固件哈希          | `gen80000_gmu.bin` 与 K90 v0.3.9 SHA256 **完全相同**；`aqe.fw`/`sqe.fw` 不同；`zap.mbn` 12,088 B `f159b075…`                                                                                                              | SHA256 逐文件比对通过     |
| iOS V54       | `jetsamproperties.V54.plist` `Daemon.Override=639`、`CommCenter ActiveSoft=36MB / Priority=190`；`CMCapture.framework/V54` 19 份；`DeviceTree.v54ap.txt` 9,785 行；IPSW `BuildManifest` V54AP + 95330/97204            | 全部与原始文件一致          |
| AOI           | `aoi-result.json` 9 组配对、中心 `(646.5,2513)`、椭圆 `a=100,b=118`、负样本 `(751,2513)` 排除                                                                                                                                   | 与日志时间戳配对一致         |
| NativeMetal   | HEAD `19d7e705`；白名单 `0x43050a01`/`0x43051401`；GMEM `3,145,728`；GOP `3048×2032`                                                                                                                                   | 与源码逐行一致            |

### 第三遍：GitHub 官方项目与权威外部交叉（通过）

| 外部源                                                                                                                                            | 核对结论                                                                                                                                  |
| ---------------------------------------------------------------------------------------------------------------------------------------------- | ------------------------------------------------------------------------------------------------------------------------------------- |
| `github.com/iola1999/hackios-redmi-k90-annibale` `v0.3.9` = `f89be7c590c174d60ae019b974f0cf85395c116b`；kernel `2e41e149…`、userland `760a3f55…` | 与本地三仓克隆及 `manifest.json` 完全一致；`xnu26/patches` 117 个 `.patch` + `series`/`.gitattributes` = 119 文件，与「117 补丁」一致                         |
| `github.com/UniXNU/NativeMetal` HEAD `19d7e705`，BSD-2-Clause-Patent，Mesa pin `85fda3b36405`                                                    | 与新增分析文档逐项一致；确认是 **Adreno 740/750、macOS 27/iOS 27** 驱动，不可直接替换 825                                                                      |
| Linux `arch/arm64/include/asm/cputype.h`                                                                                                       | `A720=0xD81`、`X4=0xD82`、`X925=0xD85`、`A725=0xD87`，与 CPU 裁决报告一致；Word 的 `0xD47` / `A720=0xD82` 确证为错                                     |
| applefirmwares / superipsw / PhoneDB                                                                                                           | `iPhone18,2 = iPhone 17 Pro Max`、`Board=V54AP`、`Platform=t8150`、`CPID=0x8150`，与 IPSW BuildManifest 一致                                 |
| 高通 SM8735 / Adreno 825 规格与 freedreno Turnip Gen8 补丁                                                                                            | `1×X4@3.21 + 7×A720`（3.01/2.80/2.02 三档）与现场 EPSS 四域同多重集；`FD825 chip_id=0x44030000` = 4 CCU/2 slice，GMEM 2 MiB（830 = 12 MiB），支撑 GMEM 纠错 |
| 23G90 AEA1 密钥                                                                                                                                  | `ipsw extract --fcs-key` 实产 `094-97204-090.dmg.aea.pem` 并成功解密系统卷，已落盘留证；无需越狱机                                                          |

---

## 3. NativeMetal 替换/并入结论（已并入主文档）

- **结论**：不能直接替换，采用「K90 gen8 内核 + NativeMetal 编译器/规划器/契约 + 新建 `cpp/pm4-a825`」的分层融合。
- **硬证据**：`schema/rust/src/resource.rs:8-10` 白名单仅 740/750；核心源码 `a740/A740` 1,357 次、`825` 0 次；`resource_contract.h:16-30` 锁 740 GMEM 3 MiB 与 GOP 3048×2032；`transport.rs:2,39` 锁 `AGXAccelerator 0x4147`；`generated/` 无 a8xx 头文件。
- **已并入**：新增 `Turbo4Pro-NativeMetal-GPU驱动适配分析.md`（S0–S7 + P8 提示词），主映射文档 S4 与硬件对照表 GPU 行已改为融合路线并交叉引用。

---

## 4. 仍须实测裁定、未猜值的边界

1. **Adreno 825 GMEM 精确基址/容量**：Android 用户态无 MMIO 通道，2 MiB 仅为外部参考，S1 XNU 寄存器读取为最终值。
2. **825 UBWC 版本 / macrotile / UCHE trap base**：NativeMetal 锁定 740 的 UBWC 4.0/swizzle 6/highest_bank_bit 16，须从 S1 内核探测或 Mesa a8xx 定义确认。
3. **iOS 26.6.2 系统 metallib 在 825 IR3 上的通过率**：NativeMetal 的 72.6% 是 macOS 27.3/740 数据，S3 须在 iOS 26 语料重测。
4. **Goodix TA 命令号与 AOI 右边界**：TA 命令须反汇编 + 真机日志双证；AOI 右侧 `x=745..760` 须 W3 联调复验。
5. **W4 启动阶段真机串口/panic 与双系统引导**：尚未进入实刷阶段，所有内核改动仍属待验证工程方案。

---

## 5. 复现命令

```sh
# 第一遍：126 行覆盖 + 行号引用 + 空证据
python3 - <<'PY'
import re,glob,os
t=open('Turbo4Pro-混合路线逐项映射与AI提示词.md').read()
r=[]
for l in t.splitlines():
    m=re.match(r'^\|\s*(\d+)(?:[–-](\d+))?\s*\|',l)
    if m: r.extend(range(int(m.group(1)),int(m.group(2) or m.group(1))+1))
print('coverage',len(set(r)),'missing',[i for i in range(1,127) if i not in set(r)])
print('empty',[os.path.join(dp,f) for dp,dn,fn in os.walk('evidence/Turbo4Pro') for f in fn if os.path.getsize(os.path.join(dp,f))==0])
PY

# 第二遍：关键硬件与证据重算
dtc -I dtb -O dts -o /tmp/live.dts evidence/Turbo4Pro/dtb/live-merged.dtb
grep -n "xiaomi_fingerprint\|O10U_n2_113_311\|0x44030000\|0x17d91000" /tmp/live.dts
shasum -a 256 evidence/Turbo4Pro/firmware/gen80000_gmu.bin /tmp/k90_analysis/v039/hackios-k90-v0.3.9/root/fw/gen80000_gmu.bin

# 终检（16:47 复现）：映射 126/126、证据 97 份非空、NativeMetal 关键锚点与两仓 HEAD 复核一致

# 第三遍：外部权威
curl -sL https://api.github.com/repos/UniXNU/NativeMetal | head -c 400
curl -sL https://api.github.com/repos/iola1999/hackios-redmi-k90-annibale/commits/v0.3.9 | head -c 200
curl -sL https://raw.githubusercontent.com/torvalds/linux/master/arch/arm64/include/asm/cputype.h | grep ARM_CPU_PART_CORTEX_A720
```
