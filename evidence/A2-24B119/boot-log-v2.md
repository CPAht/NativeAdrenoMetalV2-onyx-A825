# A2 第 4 步复测：24B119 起机日志的两次对照（v8 loader 早死 / v7 loader 起用户态）

日期：2026-12-31（本机时间）
目标：iOS 27.2 `24B119`（Darwin 27.2.0 / `xnu-13432.42.3~28` 真值）在 onyx（Redmi Turbo 4 Pro / POCO F7，SM8735）
上起机，为 S5-b 的 `[NM-V2]` / `FENCE-DONE` 证据做准备。本轮**只动 loader 一个变量**（内核、24B119 的
root/flashboot、系统镜像、cmdline 全部沿用），把「黑屏」从「内核进不去」降级为「用户态 FIPS 自检失败」。

## §0 结论（先说结果）

| 镜像 | label | loader | 结果 |
|---|---|---|---|
| v1（`bf26d07` 那版） | `ios-onyx-24b119-v1` | `loader-menu-mi8-v8-dt.bin`（带 4 个新 DT 属性） | **内核早期异常**：日志只有一行 `hakios: early exception esr=0x96000005 far=0x1a0 …`，50 s 无心跳被判 HUNG，屏幕黑 |
| v2（本轮） | `ios-onyx-24b119-v2-loader-v7` | `loader-menu-mi8-v7-touch2.bin`（无那 4 个属性） | **内核 + 用户态跑到 launchd**：151,065 字节内核日志、40 s+ 存活、GPU/触摸/显示/Wi-Fi/蓝牙/相机/调制解调器全上电、`ramfs-flash` 提交 762 代；**最后死在 `cc_fips_test` 的 FIPS 自检**→`panic`→自动重启 |

1. **`cluster-type` 是 v1 早死的直接原因（高置信）**。XNU 的 `osfmk/arm64/machine_routines.c:1300`
   在 `ml_topology_init` 里 `ml_readprop(… "cluster-type")`；onyx 的 `soc.dtsi` 是 `small-cores = <0x7f>`
   （7 个核全 small），v8 loader 于是给每个核都写 `cluster-type='E'`，内核把全机当 E 簇建拓扑，
   在**还没建立 current_thread / per-CPU 数据**的阶段就吃数据异常；异常入口自己又踩空
   （`x22 = current_thread() == 0`，随后 `[x22+0x1a0]` → `far=0x1a0`），于是**一行内核输出都没有**。
2. **旁证**：参考线 v3/v4/v5 也是 v8 loader，v4 日志同一位置是
   `hakios: early exception esr=0x96000004 far=0x40000a55a00601 pc=0xfffffff00758c698`（`pc` 贴着内核入口）；
   v1/v2（v7 loader）都没有这条。三方证据同向。
3. **那 3 个「用户态要用」的属性其实不是 launchd 的前置**：`crypto-hash-method` / `security-domain` /
   `/chosen/manifest-properties` 在 v2（完全没写）下，24B119 的 launchd 照样跑到 `fips` 任务。
   参考文档里「缺它们 libimage4/cryptexd 启动即挂」的说法**在本机 24B119 上未复现**，只能算未验证假设。
4. **真正的拦路石是 FIPS 自检**（见 §3）：`fipspost_post_integrity: FAILED: -74` → `FIPS_POST failed!` →
   `cc_fips_test[13] exited` → 内核 `proc_handle_critical_exit` panic。修法已知（§4），不需要改内核。

## §1 单变量表（两个镜像只差 loader）

| 项 | v1 | v2 |
|---|---|---|
| boot 镜像 | `boot_b-24b119-avb.img` 100,663,296 B，sha256 `87e6921c…` | `boot_b-24b119-v2-avb.img` 100,663,296 B，sha256 `2ec164cfaffa8f7486777d1b9cbfe122eedb25f80648f81f0e3ed0d0702b7ef5` |
| loader payload | `loader-menu-mi8-v8-dt.bin` 3,635,848 B，sha256 `8d5cbf97…` | `loader-menu-mi8-v7-touch2.bin` 3,635,848 B，sha256 `0fbf56f848be51345660fb87f0759eebed180584cc15dd9e722721cd38c1fe95` |
| 内核 | `kernel-v7` 22,291,328 B，sha256 `19189a85…`（真机验证过的 v7 内核，未动） | 同 |
| root / flashboot | `root26-darwin.apfs` 20,570,112 B / `flashboot.apfs` 4,194,304 B（24B119） | 同 |
| 系统镜像 | `system27.2-24B119.sparse.img` 7,669,749,880 B | 同 |
| 打包 | `mkrecovery.py --max 100663296` + `mkavbfooter.py`（原厂 `boot_a` vbmeta，rollback 1790812800） | 同 |

刷机：`fastboot flash boot_b` 96 MiB / 2.366 s，`current-slot: b`，`fastboot reboot`。
**诚实标注**：v2 用的 v7 loader 自带更长的默认 cmdline（多出 `ufs_write=1 vbat=1 cam=5 ssc=3 spk=1
voice_audio=1 cpu_live=2 gpu8_stock=1 gpu8_llcc=1 gpu8_iocoherent=1 touch_spi=1 fb_pcc=0` 等），
所以本轮把变量压到「loader」，但**没有压到「只差那 4 个 DT 属性」**——见 §5 的分叉实验。

## §2 v1 日志全文（v8 loader，boot_b 93 MiB `IOSHLOG2`）

```
kernel va fffffff007004000..fffffff008ae0000 entry fffffff0075954a8
kernel loaded at pa 8c3004000..8c4ae0000
resident image at pa 8c8000000 size 400000: it is the root (md0), the payload ramdisk is md1
ios (LBA 190671872..257780728, 262143 MB): NXSB 1878600 blocks; writable from block 4194304
the kernel will run on core 100 (this is core 0)
jumping to 8c35954a8
core 0: dozes when the storage is quiet for 2 ms
core 100: the firmware answers 0 to the request to start it
pac: CORE200-PROBEv6 pacib_zero=0 pacib_real=0 pacia_zero=0 (fault lr 1aac2370073e3604)
THE KERNEL HUNG on core 100: no sign of life for 50 seconds
== KERNEL LOG ==
hakios: early exception esr=0x96000005 far=0x1a0 pc=0xfffffff007d6f4f0 x20=0xf200bffc x21=0x15
== END OF LOG ==
```

`esr=0x96000005` 解：EC=0x25（Data Abort，同 EL）、DFSC=0b000101（translation fault, level 3）；
`pc` 落在 `_sleh_synchronous`（`__TEXT_EXEC` 起点 `0xfffffff007354000`）内部 `ldr x8, [x22, #0x1a0]`。
反汇编该函数入口：`bl _current_thread` → `mov x22, x0` → `cbz x0, +0x8cc`，即 `x22` 就是
`current_thread()` 的返回值；`far=0x1a0` 说明**当前线程为空、且后续路径没有再判空**。

## §3 v2 日志全文要点（v7 loader，151,065 字节）

**loader → 内核**：

```
autoboot: boot_b: ios-onyx-24b119-v2-loader-v7
kernel va fffffff007004000..fffffff008ae0000 entry fffffff0075954a8
resident image at pa 8c8000000 size 400000: it is the root (md0)
jumping to 8c35954a8
core 0: dozed in 1742 passes of the 3 s run
ufs: the kernel came back: UEFI's transfer list is in the controller (d69c2000), running, doorbell 0
ufs: 9 writes into darwin, 327680 bytes, read back the same; 0 refused
kernel returned: log at 8c3f20800, 151065 bytes
```

**内核段（不是空壳）**：

```
hakios: psci CPU_ON cpu 1 (MPIDR 0x200) at 0x8c3595000 … cpu 6 (MPIDR 0x700)   (7 核全部拉起来)
AppleARMBacklight: published (CoreBrightness's slider -> the kernel's backlight)
dd: onyx: pipe vig0 (off 0x5000): addr 0xfc800000 stride 5120 src 1280x2772@0 out 1280x2772@0
MiniIOMobileFramebuffer: display 880x1912 on a panel of 1280x2772 (5120 bytes per row)
IOAcceleratorES: metal=1: Metal's plug-in is HakiosMetal (HakiosMetalDevice)
cpufreq: group 0/1/2/3 = 1/3/2/1 核，2016/3014/2803/3206 MHz；prime 0x40 middle 0x3e slow 0x1
```

**用户态（launchd 起来了）**：

```
$ exec /sbin/launchd.darwin
com.apple.xpc.launchd <Notice>: hello, launchd UUID: B6C82430-…
com.apple.xpc.launchd <Notice>: Darwin Bootstrapper Version 7.0.0: Wed Oct  7 23:41:26 PDT 2026;
    root:libxpc_executables-3298.42.1~13/launchd/RELEASE_ARM64E
(exclaves-boot)  (fsck)  (mount-phase-1)  (data-protection)  (finish-obliteration)
(detect-installed-roots)  (select-boot-mode)  (commit-boot-mode)  (mount-phase-2)
(init-with-data-volume)  (fixup-mobile-tmp)  (MSUEarlyBootTask)  (MobileAssetEarlyBootTask)  (fips)
```

驱动报告里同时上电的（`ONYX DRIVER REPORT`）：`HakiosGPU: buffers made ahead … 96 MB at most`、
`dgpu: gov: rest 362 MHz, at least 763, to 1025`、`novatek: THP frames arrive … touch is live`、
`wifi: the radio is being brought up (wifi=1)`、`bt-uart: product id 0x20 … sending /fw/ornbtfw10.tlv`、
`cam8: SM8735 CamSS 980 ready`、`mpss: mwatch: +560 ms: the modem's state 0x6 READY HANDOVER`、
`ramfs-flash: generation 761 back: 31717 nodes`、`ramfs-flash: commit 762 (sync, delta)`、
结尾 `** Stackshot Succeeded **`。

**死因（FIPS）**：

```
(fips) <Notice>: Doing boot task
FIPSPOST_USER … Apple corecrypto Module v27.0 [Apple ARM, User, Software, SL1, N/A]
FIPSPOST_USER … PASSED: (1 ms) - fipspost_post_hmac
FIPSPOST_USER … MAC generated: A9D4D65E54D2B7B0C8ECB811860468FDE2C350DC691E5A92B598EBB53096A32F
FIPSPOST_USER …   In variable: 85E15D1BCD95321D6BD336B4C6CED6EC709BF4F2FA644D40641800BD6957C580
FIPSPOST_USER … FAILED: fipspost_post_integrity: -74
… （其余 21 个子测试全 PASSED）…
Returned from calling the FIPS_POST function in the corecrypto.dylib: result = false
FIPS_POST failed!
---
panic(cpu 0 caller 0xfffffff007d94670): cc_fips_test[13] exited -- no exit reason available -- (signal 0, exit status -2074 )
Debugger message: panic
== END == (the phone restarts in 3 minutes)
```

根因链：我们的 24B119 系统镜像里 corecrypto 的代码被 `pacstrip` 改写过（PAC 指令替换），
**计算值变了、库里存的期望值还是 Apple 原值**，`fipspost_post_integrity` 就失败；launchd 的 `fips`
boot task 是 `RequireSuccess`，`cc_fips_test` 非零退出 → 内核 `bsd/kern/kern_exit.c:1992`
`proc_handle_critical_exit` → `panic_with_options("… no exit reason available …")` → 3 分钟后重启。
黑屏因此是「wallpaper/SpringBoard 还没到、背光和 framebuffer 已经点起来」的中间态，不是显示问题。

**佐证反汇编**：`proc_should_trigger_panic`（`bsd/kern/kern_exit.c:1868`）里有 tunable
`panic_on_crash_disabled`——只能吃掉 panic，吃不掉 launchd 的 `RequireSuccess` 失败，所以**不是解法**。

## §4 修法（已在本机执行，产物 §6）

`darwin/tools/fips26.py`（参考栈，`pacstrip` 之后跑）就是为这件事写的：把库里存的 HMAC 换成
pacstrip 改写过后的计算值，再让 `pacstrip resign` 重算页哈希。**24B119 的这两个值本轮从真机日志取得**：

```
STORED   = 85E15D1BCD95321D6BD336B4C6CED6EC709BF4F2FA644D40641800BD6957C580   ("In variable")
COMPUTED = A9D4D65E54D2B7B0C8ECB811860468FDE2C350DC691E5A92B598EBB53096A32F   ("MAC generated")
```

执行：

```
PACSTRIP=…/arch/arm64/tools/pacstrip fips26.py \
  refs/ios24b119/image-tree/System/Cryptexes/OS/System/Library/Caches/com.apple.dyld \
  85E15D1B…  A9D4D65E…
```

结果：唯一命中的缓存文件是 `dyld_shared_cache_arm64e.21`（130,957,312 B），`stored HMAC replaced` 于
偏移 `0x3546ef8`，`7977 page hashes made again`；**逐 4 KB 比对只有 2 页变化**：
`0x3546000`（含 HMAC 的那页）与 `0x7cbe000`（代码签名页哈希表）。
（注：镜像里这 5.8 GB 缓存是按 `-z` 压缩存的，原始页在镜象里搜不到，所以**不能**用「在稀疏包里改两页」
的捷径，必须重打 APFS。）

## §5 重打结果与「7 块原地补丁」（不用重刷 7.7 GB）

`mkapfs.py -z` 用打完 FIPS 值的 `image-tree` 重打，与上次**同参数同规模**：

```
mkapfs.py: volume 0 "System": 151759 files, 35712 directories, 2757 symbolic links,
           1838343 blocks of data (17349 compressed in their resource fork, 123187 whole in their attribute)
mkapfs.py: system27.2-fips.apfs: 1878600 blocks of 4096 bytes, 256 free
```

`system27.2-fips.apfs` 7,694,745,600 B（与旧镜像**字节数完全相同**），sha256
`8aabcb83af3e5ad1bda92f8ca875b0dc553efe2cc3653807414321ed5404489e`。

逐 4 KB 比对新旧两个镜像：**只有 7 块不同**——`0x0` / `0x2000`（容器超块+checkpoint，xid 变）、
`0x1646000`（元数据）、`0x7d154000` / `0x7d155000` / `0x7d159000`（改写后的缓存压缩块）、
`0x7ee84000`（压缩块/属性区）。**1,878,600 块里 7 块**，说明重打是「最小差异」，不是重新排布。

于是不再走 `fastboot flash ios`（189 s + 7.7 GB 传输），改用**块级原地补丁**：

1. 先读手机 `/dev/block/by-name/ios`（= `sda35`）在 7 个偏移上的块，与本地**旧**镜像逐个比对
   —— 7/7 sha256 完全一致 ⇒ 手机上的系统卷就是本地这份镜像；
2. 把新镜像那 7 块 `dd` 进同一偏移（`bs=4096 count=1 seek=N conv=fsync`，共 28 KB）；
3. 读回 7 块再比对 —— 7/7 与**新**镜像一致；另抽 4 块随机偏移（`7`/`123456`/`900000`/`1878599`）
   与本地新镜像比对，4/4 一致。

⇒ 手机 `ios` 分区现在**逐块等于** `system27.2-fips.apfs`。这次改动**没有触碰 `boot_b`**
（仍是 v2 的 v7 loader、`kernel-v7`、24B119 root），所以下一次起机是纯粹的「FIPS 值」单变量。

## §6 已构建、未刷的下一批产物

| 产物 | 说明 | sha256 |
|---|---|---|
| `loader.efi`（v9） | 去掉 `cluster-type`（只留 `small-core`），`LOADER_CFLAGS=-DPAYLOAD_BASE=0xA8000000ULL` | `f8d1254f4b89dbed640a6b271480827c1e6eb2e1326155f06d42ce8924474780` |
| `loader-menu-mi9-dt3.bin` | `mkpayload.py --menu 0f100000:101:8 --autoboot boot_b`，3,635,848 B | `9c15d27cf2c9a57253bc42f3ead5f901e86f652f837446e2c139ba6786280b51` |
| `boot_b-24b119-v3-avb.img` | v9 loader + 同一 `kernel-v7`/root/flashboot/cmdline（504 字符），label `ios-onyx-24b119-v3-loader-v9-no-cluster-type` | `30ba8b2cf6b007f44549ff33f2ec9f924fce07c9b69fd823ae84f56e0200c049` |
| `system27.2-fips.apfs` | 24B119 FIPS 值修好的系统镜像（本机 + 手机 `ios` 分区逐块一致） | `8aabcb83af3e5ad1bda92f8ca875b0dc553efe2cc3653807414321ed5404489e` |

**下一轮顺序（单变量纪律）**：
1. **现在就只起机**（`boot_b` 仍是 v2、`ios` 已是 FIPS 修好的镜像）→ 若进桌面，则「FIPS 是唯一拦路石」
   坐实，立刻取 `[NM-V2]` / `FENCE-DONE`，S5-b 可以判绿。
2. 若仍黑屏，再单换 `boot_b` 到 v3（v9 loader，去 `cluster-type`、留 3 条用户态属性），
   把「4 个属性里哪几条真需要」二分到底。

## §7 观测边界（不夸大）

- v2 **没有进桌面**：没有 SpringBoard 画面，没有 `[NM-V2]`，没有 `FENCE-DONE`。**S5-b 仍不算验证通过**。
- v2 的「内核 + 用户态起来」有日志为证（151 KB、launchd UUID、14 个 boot task、stackshot），
  但**屏幕是黑的**，而 `AppleARMBacklight` / `MiniIOMobileFramebuffer` 已初始化——即「点亮硬件 ≠ 有画面」。
- 块级补丁只写了 7 块，但**没有校验整个 APFS 卷的元数据自洽**（`apfs.py` 全量 walk 未跑）；依据是
  「重打产物与旧镜像仅 7 块不同」+ 这些块是同一 `mkapfs.py`、同一入树、同参数的输出。
  若起机时 APFS 报错，回退路径 = `fastboot flash ios system27.2-24B119.sparse.img`（旧镜像仍在）。
- v7 loader 的 cmdline 与 v1 不同（§1 诚实标注），所以「4 个属性里到底是 `cluster-type` 一条还是几条一起」
  尚未逐条二分；v9 只去掉了 `cluster-type`，另 3 条保留，正好做这个二分。
- 参考文档「缺 3 条用户态属性 libimage4/cryptexd 启动即挂」在本机 24B119 上**未复现**（v2 一条没写也跑到
  `fips` 任务），本轮把它降级为未验证假设。
