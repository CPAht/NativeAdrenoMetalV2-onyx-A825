# 目标版本（唯一真相）

> 本文件是本仓库**目标版本与基线版本的唯一出处**。其余文档、STATUS、README、审计报告一律引用本文件，
> 不得各自另写一套。任何「某阶段已验收」的表述，都必须满足本文件 §3 的判据，否则只能写成「基线成立 / 目标未验证」。

## 1. 目标（Target）

| 项 | 值 |
|---|---|
| 目标系统 | **iOS 27.2 `24B119`** |
| 目标机型 | `onyx` — Redmi Turbo 4 Pro / POCO F7（SM8735，Adreno 825 `0x44030000` / Gen8.6.0，1280×2772@120 Hz） |
| 目标用户态来源 | 27.2 `24B119` 的 Restore/系统卷（**不是** 26.6.2 的 23G90 系统卷）。已到手：`iPhone18,3_27.2_24B119_Restore (1).ipsw`（12.17 GiB，用户提供）；用户态按 build 共享，机型差异不影响 SystemOS/FileSystem |
| 目标内核（Apple 官方） | **`Darwin 27.2.0 / xnu-13432.42.3~28`**（24B119 kernelcache 一手，已取证） |
| 本项目内核源码基线 | XNU `12377.121.6`（HackiOS 树，**Darwin 25**）。它与目标内核**不是同一代**，本项目的实际形态是「Darwin 25 内核 + Darwin 27 用户态」的混合构建；要不要切到 `13432` 见 §4 G-5 |

**为什么内核基线可以沿用 12377**：同机型参考项目 `defixoff/hakios-onyx-27.2`（HEAD `90766d1`）的
`kernel/UPSTREAM` 也是 `12377.121.6`，且它发布的正是 24B119 用户态 + 该内核的组合。所以「内核源码」
与「用户态/系统卷版本」在本项目里是**两条独立的版本轴**，必须分开记。

## 2. 基线（Baseline，只能作为「已跑通」的历史证据）

| 项 | 值 |
|---|---|
| 基线系统 | iOS 26.6.2 `23G90` |
| 基线内核 | `Darwin Kernel Version 25.6.0 … xnu-12377.121.6-1-gae10a9-dirty`（真机日志原文） |
| 覆盖面 | `evidence/` 里 18 份文件提到 23G90；**0 份**提到 24B119，**0 份**出现 `Darwin Kernel Version 26.x/27.x` |

**基线证据一律不得充当目标验收**。它只能说明「这条路在本机能走通」，不能说明「在 24B119 上成立」。

## 3. 三档判定（审计与 STATUS 只用这三档）

| 档 | 含义 | 能否计入目标验收 |
|---|---|---|
| **V — 版本无关** | 只依赖 Adreno 825 硬件、Mesa pin、安卓固件；换 iOS 用户态不影响数值 | ✅ 可直接沿用 |
| **B — 仅基线成立** | 结论/数值是在 23G90 上取的；换到 24B119 需重取，但预期同码同结果 | ⚠️ 只能写「基线通过」，目标侧记「未验证」 |
| **X — 不能计入** | 把基线证据当成目标验收的引用点，或该证据根本不在目标链路上 | ❌ 从目标验收里删除 |

判定要点：**「跑通过」和「跑通过的是哪条链路」是两件事**。例如 `[NM-V2] … FENCE-DONE` 是真机事实（B），
但它走的是 K90 的 `annibalemetal.m` + 内核 `bsd/dev/adreno8`，**不是** `cpp/pm4-a825` 的发射器；
所以它连「S5 的基线验证」都不成立（X，见审计报告 §3.5）。

## 4. 目标侧新增待取真值（T0′）

> **G-1 已于 2026-12-31 取证**：iOS 27.2 `24B119` 的内核 = **`Darwin Kernel Version 27.2.0 … root:xnu-13432.42.3~28`**（iPhone12,1 kernelcache，
> 用 `ipsw extract --remote --kernel` 只取 67.8 MB 成员，没下 10.22 GiB 整包）。
> 因此 **`24B119 = XNU 12377.121.6` 是错的**（`12377` 属 Darwin 25）。证据 [`evidence/A1-24B119/kernel-version-truth.txt`](../evidence/A1-24B119/kernel-version-truth.txt)。

| 编号 | 待取 | 从哪取 | 状态 |
|---|---|---|---|
| **G-1** | 24B119 的内核版本标签 | kernelcache / 真机 `uname -a` | ✅ **已取：Darwin 27.2.0 / xnu-13432.42.3~28** |
| **G-1b** | Darwin 大版本 ↔ xnu 主编号的对应 | 三个 build 的 kernelcache | ✅ 25→`12377`、27→`13432`（24A446 与 24B119 两点验证） |
| **G-2** | 24B119 的 AIR / Metal 框架版本 | 系统卷 `/System/Library/Frameworks` | ✅ **已取（挂载确认）**：Metal.framework `383.1.2`；AIR **只有 `air64_v29-apple-ios27.2.0`**（DSC 65 处，无 v28）；Metal 编译器 `2023.922`。并已实测 **T1 对 v29 继续成立**（`convert_rgb8_to_rgba8_texture` 两侧同为 896 B / 117 指令，IR3 文本 186 行一致） |
| **G-3** | 24B119 上 `[NM-V2]` 通路是否仍然成立（K90 路径） | 真机 diag 系列 | ❌ 未做（需能进桌面） |
| **G-4** | 24B119 系统卷/数据卷挂载链 | 真机 | 🟡 **素材侧已通 + root 镜像已产**：AEA 解密链打通（SystemOS 6.32 GB / FileSystem 10.56 GB 只读挂载）；且已用它们做出 24B119 的 `root26-darwin.apfs`（20,570,112 B，`/etc/motd` = `Darwin with iOS 27.2 24B119 user space`）与 `flashboot.apfs`（4 MiB，`/sbin/launchd` 34,632 B）；**真机挂载仍 ❌** |
| **G-5** | 内核源码要不要从 `12377`（Darwin 25）切到 `13432`（Darwin 27） | 决策 | ❓ 待拍板：真 27.2 内核 = `13432`；现在走的是「Darwin 25 内核 + Darwin 27 用户态」的混合构建（参考项目 `defixoff/hakios-onyx-27.2` 的 `kernel/UPSTREAM` 也是 12377，同样混合） |

## 5. 阶段 5（S5）在目标侧的定义与判据

**S5 =「新建 `cpp/pm4-a825`，让它真正驱动一次绘制」**。判据必须同时满足（缺一不算）：

1. 用户态是 **24B119** 的系统卷（`SystemVersion.plist` 打印出来）；
2. IB 由 **`cpp/pm4-a825` 的发射器**产出（日志里带发射器版本戳 / `ib_stats` 指纹）；
3. 内核 `bsd/dev/adreno8` 接受该 IB（`context_fail=0`、无 `IB unmapped`、`GPU_REPORT=0`）；
4. 至少一帧完成（`FENCE-DONE` 且 `ms` 有值），并能重复 ≥ 10 次；
5. 屏幕像素有对应变化（不是只看日志）。

当前状态：**1–5 一条都没在 24B119 上取到**。23G90 上的 `FENCE-DONE` 满足的是「另一条链路 + 另一个系统」，
按 §3 判为 **X**。

## 6. 维护规则

- 新增任何上机结论，必须在文档里写明「基线 23G90」或「目标 24B119」，不得只写「真机通过」。
- 版本轴变动（换用户态 / 换内核 / 换 Mesa pin）必须新开一行审计记录，不允许改写历史结论。
- 审计明细见 [`iOS-27.2-24B119-audit-20261231.md`](iOS-27.2-24B119-audit-20261231.md)。

## 7. A2 的三步与当前落点

| 步 | 内容 | 状态 |
|---|---|---|
| 1 | 24B119 的 arm64e 库（`inj26-24b119.sh`，31 个） | ✅ 31/31 arm64e |
| 2 | 24B119 的 root 镜像与 jobs（`root26-darwin.sh`，`BOARD=onyx`） | ✅ `root26-darwin.apfs` 5022 blocks / `flashboot.apfs` 4 MiB / `jobs26` 589 |
| 3 | 24B119 的系统镜像（`mkimage26.py` + `LAUNCHDAEMONS=$IOS/jobs26`） | ✅ `system27.2.apfs` 1,878,600 blocks（7.17 GiB，余量 640 MB）+ `system27.2-24B119.sparse.img` 7.67 GB；151,759 文件 / 3,219 arm64e 已 pacstrip / 551 个 LaunchDaemons |
| 4 | `boot_b` 打包 → 刷 → 进桌面 → 取 `FENCE-DONE`（S5-b 的 G-3） | 🟡 **内核+用户态已到 launchd，未进桌面**。两次起机日志把病根拆清（`evidence/A2-24B119/boot-log-v2.md`）：①`ios-onyx-24b119-v1`（v8 loader，带 `cluster-type`）→ 内核早期异常、一行日志、50 s HUNG；②`ios-onyx-24b119-v2-loader-v7`（v7 loader，同内核/root/系统卷）→ **151,065 B 内核日志、40 s+ 存活、launchd 起来（Darwin Bootstrapper 7.0.0 / `libxpc_executables-3298.42.1~13`）、14 个 boot task、GPU/触摸/显示/Wi-Fi/蓝牙/相机/调制解调器全上电、ramfs-flash 提交 762 代、stackshot 成功**，最后死在 `cc_fips_test` 的 `fipspost_post_integrity: -74` → `FIPS_POST failed!` → `panic(cc_fips_test[13] exited)` → 3 分钟后重启。**黑屏 = FIPS 自检挡住用户态，不是显示/GPU**。修法已执行：用真机取到的 24B119 STORED/COMPUTED 值重跑 `fips26.py`（只 2 页变化：`0x3546000` HMAC 页 + `0x7cbe000` 签名页哈希表）并重打 `system27.2-fips.apfs`；另编好去掉 `cluster-type` 的 loader v9（`loader-menu-mi9-dt3.bin`，sha256 `9c15d27c…`；配套 `boot_b-24b119-v3-avb.img` `30ba8b2c…`）待刷。重打后的 `system27.2-fips.apfs`（7,694,745,600 B / `8aabcb83…`）与旧镜像**只差 7 块**，已按块级补丁写进手机 `ios` 分区并读回校验（7/7 + 随机 4 块全一致），`boot_b` 未动 ⇒ 下次起机是纯 FIPS 单变量。**S5-b 仍 🔴**（缺 `[NM-V2]`/`FENCE-DONE`）。**另：v3（v9 loader）用 root `dd` 写入 `boot_b` 后 ABL 报 `Failed to Find an Operating System!`，未到内核；已回滚到参考线 v5（`bc1554c1…`），Android 正常。三个镜像 `checkrecovery` 全过、`AVBf` 同偏移 ⇒ 嫌疑在 v9 loader 本体或 `dd` 路径（未分离）。下次纪律：引导分区只走 `fastboot flash`、换 loader 先刷已知可用基线做单变量。见 [`boot-b-v3-attempt-and-rollback.md`](../evidence/A2-24B119/boot-b-v3-attempt-and-rollback.md)** |
