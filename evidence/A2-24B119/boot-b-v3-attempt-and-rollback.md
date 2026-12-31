# A2 第 4 步续：`boot_b` v3（v9 loader）写入后 ABL 报错与回滚记录

日期：2026-12-31 深夜（本机时间）
结果先行：**v3 这条路失败在 ABL 层，没到内核**；已回滚，Android 正常。

## §0 发生了什么

1. 本轮把 `boot_b-24b119-v3-avb.img`（v9 loader，去掉 `cluster-type` 的那版，sha256 `30ba8b2c…`）
   写进 `boot_b`：**不是** `fastboot flash`，而是 root 下 `dd` 到 `/dev/block/by-name/boot_b`（`sde47`，
   整分区 100,663,296 B），写后整分区读回 sha256 = `30ba8b2cf6b007f44549ff33f2ec9f924fce07c9b69fd823ae84f56e0200c049`，
   与本地镜像逐字节一致。
2. 随后 `adb reboot`（当时 `ro.boot.slot_suffix=_a`，由 `/data/adb/service.d/ios-hyper.sh` 在安卓起机 8 s 后
   把活动槽设回 `b`）。
3. 手机屏上出现 **`Failed to Find an Operating System!`**（高通/Xiaomi ABL 的告警，带白色三角感叹号）：
   菜单没出、Android 也进不去。用户反馈「连安卓都选不了」。

## §1 为什么说这不是内核/系统镜像的问题

- 同一次改动里 `ios` 分区只是 7 块 FIPS 补丁（已校验），**内核、root、flashboot、cmdline 全同 v2**；
  v2 那版起机时内核已经跑到 launchd（见 `boot-log-v2.md`）。
- `Failed to Find an Operating System!` 是 **ABL** 在「当前槽的 boot 镜像不可引导」时给的字符串；
  XNU、我们的 loader、iOS 用户态都还没轮到执行——所以这一层与 `cluster-type`、FIPS 全部无关。

## §2 镜像自检（三个镜像都过了）

`checkrecovery.py` 对三个 `boot_b` 镜像的输出一致：

| 镜像 | label | bundle 头 | header FNV | resident FNV | payload FNV | XNUP |
|---|---|---|---|---|---|---|
| `boot_b-24b119-avb.img` | `ios-onyx-24b119-v1` | `IOSHBOOT` v1 136 B | ok | ok | ok | ✓ |
| `boot_b-24b119-v2-avb.img` | `ios-onyx-24b119-v2-loader-v7` | `IOSHBOOT` v1 136 B | ok | ok | ok | ✓ |
| `boot_b-24b119-v3-avb.img` | `ios-onyx-24b119-v3-loader-v9-no-cluster-type` | `IOSHBOOT` v1 136 B | ok | ok | ok | ✓ |

AVB footer：三者 `AVBf` 都在 `0x5ffffc0`，**距分区尾 0 字节**（`100,663,296 = 0x6000000`），
`vbmeta_offset 0x3000000`，布局完全一致。
⇒ 镜像没有「缺 footer / 缺 bundle / 头损坏」这类硬伤；v1 是同布局同尺寸且**真机起过菜单**的。

## §3 未分离的两个嫌疑（诚实记录）

| 嫌疑 | 依据 | 下一步怎么排除 |
|---|---|---|
| (a) **v9 loader 本体**：本轮改 `src/run.c` 去掉 `cluster-type` 后重编，`build.sh` 会顺带重生成 `platforms.h`（和 `identity.h`，若 `$IOS/DeviceTree.bin` 在） | v3 与 v1 结构相同、只差 loader 内容；v1（v8 loader）能起菜单 | 用**完全相同**的编译参数重编一次，`diff` 出 `identity.h`/`platforms.h`/`loader.obj` 的差异；先刷 v2 证明链路，再刷 v3 |
| (b) **`dd` 写入路径**：v1/v2 都是 `fastboot flash boot_b`，v3 是 root `dd` 直写整分区 | 读回 sha 一致只能证明「字节写进去了」，不能证明 ABL 侧对这次写入的其它状态（槽属性/校验缓存）没有意见 | 下次一律 `fastboot flash boot_b`；若 fastboot 刷 v3 能起菜单，则 (b) 成立 |

**不预设结论**：目前不能说「v9 loader 坏了」，也不能说「dd 写坏了」；两条都要单独验。

## §4 回滚（已完成，用户确认进 Android）

```
fastboot set_active a                          → Setting current slot to 'a'  OKAY
fastboot flash boot_b boot_b-before-24b119.img → Sending 98304 KB OKAY / Writing OKAY（100,663,296 B，sha256 bc1554c1…）
fastboot getvar current-slot                   → a
fastboot reboot                                → 手机进 Android（用户确认）
```

`boot_b-before-24b119.img` 就是 A2 第 4 步刷机前整分区 dump 的那份（参考线 v5，`bc1554c1a161b1d96ad080fe44ad7ec002a699d05afeddcae6ec3e42957b8a9c`），
即**回退件一直在手上**，所以这次没有造成不可恢复状态。

补充事实：回滚后 `adb` 侧未枚举（`adb devices` 空），因此 `boot_b` 的读回校验这次没做；
`fastboot flash` 已回报 `Writing 'boot_b' OKAY`，且手机已能正常进 Android。

## §5 教训（写进纪律）

1. **引导分区一律用 `fastboot flash`，不要用 root `dd` 直写**——`dd` 的成功只等价于「字节到位」，
   不等于「引导链认可」。本轮为了省一次进 fastboot 的来回而走了 dd，代价是一次起不来系统。
2. **改 loader 就必须重新验 v2/v1 那条已知可用路径**：每次换 loader 先 `fastboot flash` 一个
   真机起过菜单的镜像做基线，再换新版，单变量。
3. **刷前 dump 整分区**这条纪律继续有效（本次正是靠它 30 秒回滚）。

## §6 当前机器状态

| 项 | 状态 |
|---|---|
| Android | 正常，活动槽 `a`（`ios-hyper.sh` 会在起机 8 s 后把槽设回 `b`，但 `b` 现在是已知可用的参考线 v5 镜像） |
| `boot_b` | 参考线 v5（`bc1554c1…`）——**v9 loader 已从手机撤下** |
| `ios` 分区 | **仍是 FIPS 修好的 7 块补丁版**（`system27.2-fips.apfs` 逐块一致）。**未经验证**：本次根本没进内核，FIPS 是否修好仍未上机确认 |
| S5-b | 🔴 仍未验证（无 `[NM-V2]` / `FENCE-DONE`） |
| 待用产物 | v2（`2ec164cf…`，v7 loader，真机起过菜单 + 跑到 launchd）、v3（`30ba8b2c…`，v9 loader，本次失败）、`loader-menu-mi9-dt3.bin`（`9c15d27c…`） |

下一次上机的正确顺序：`fastboot flash boot_b boot_b-24b119-v2-avb.img` → 起机验菜单/iOS（FIPS 单变量）→
若通过，再 `fastboot flash boot_b boot_b-24b119-v3-avb.img` 做 loader 二分。
