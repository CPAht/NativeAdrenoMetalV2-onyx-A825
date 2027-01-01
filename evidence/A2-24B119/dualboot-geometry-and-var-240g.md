# 双系统落地方案与「16 GiB / 240 GiB」的空间账（2027-01-01）

上游项目：`https://github.com/defixoff/hakios-onyx-27.2`（本地 `refs/hakios-onyx-27.2`，HEAD `90766d1`）。
本机手机：`onyx`，`ios` 分区 = **274,877,878,272 B（67,108,857 × 4096）**，`boot_b` = 100,663,296 B。

## §1 项目是什么（核对过的部分）

- 它就是 **Darwin 27.2 / 24B119 的 onyx 完整移植**：`arch/arm64/boot`（xnuloader，EFI）、`kernel/`（XNU 12377 + overlay + patches，`kernel/build.sh` 支持 Linux 与 macOS）、`darwin/tools/{mkimage26.py, fips26.py, pacstrip, boot26.py}`、`darwin/userland/{inj26.sh, root26-darwin.sh}`、`devices/onyx`（U-Boot board/DTS/defconfig/prebuilt）。
- 它的**官方引导方式**是 `fastboot boot onyx-boot.img` 的 **RAM-only** 路径（`boot-onyx-d27.ps1`，脚本头写明 "Nothing is flashed or erased"），双系统 `boot_b` 是 README 声称的另一条路（"one-shot `boot_b` dual boot"，持久 `58 GiB` APFS `/private/var`）。**仓库里没有 boot_b 打包脚本**（全仓 grep `boot_b` 只有 README/注释命中），打包工具在我们自己的 `refs/ios-onyx/tools/ios-hyper/{mkrecovery.py,mkavbfooter.py}`，菜单也是我们加的。
- 它自己的 `/private/var` 设计：`var_apfs=1` + `init` 首次把镜像里的 `/etc/var-apfs.tmpl`（`HKVAPFS1` 容器模板）写进 `/dev/rufs_darwin_var`；容器声明多少块，`/private/var` 就是多大。

## §2 空间账：16 GiB 不是「数据」，是系统窗口

| 量 | 值 | 出处 |
|---|---|---|
| `ios` 分区 | 67,108,857 块 = 256 GiB | `blockdev --getsize64`，与 `board.dts` `first-lba 190671872 / last-lba 257780728` 逐块吻合 |
| 系统窗口（`UFS_WRITE_FIRST`/`UFS_VAR_FIRST`） | 4,194,304 块 = **16 GiB** | `drivers/board/ufs.c`、`board.dts write-first` |
| Data 卷可用 | **67,108,857 − 4,194,304 = 62,914,553 块 = 239.99 GiB** | 同上 |

⇒ **不是二选一**：前 16 GiB 是系统盘（system + root + flashboot 都塞这里，现用 7.69 GB + 20 MB + 4 MiB），16 GiB 以后的 **240 GiB 全是 `/private/var`**。所以按 240 GiB 走，Android 的 `userdata` 不在这个分区里，不受影响。

## §3 一个此前没暴露的真缺口（已核实）

- 手机 `ios` 分区 16 GiB 处现在的 4 KB 是 **`HAKIFSH1`**（`fs/ramfs/ramfs_flash.h` 的 ramfs-flash 超级块，来自旧栈的 `var_flash=` 挂载），**不是 APFS 容器**。
- 我们现在的 `refs/ios24b119/root26-darwin.apfs`（20,570,112 B）里**根本没有 `/etc/var-apfs.tmpl`**（`apfs-tool ls /etc` 只有 `var.skel`）——当初 `root26-darwin.sh` 因找不到 `mkapfs` 跳过了它。⇒ 只要 `var_apfs=1` 而没有模板，`init` 就保持内存盘，**从不存在「持久 var」**。这解释了为什么此前从未见过 APFS 数据卷。
- 本轮已用纯 Python 路线（`tools/apfs/mkapfs.py --slack` 迭代，无需 apfsprogs）造出 **62,914,553 块（239.99 GiB）的合法空容器**：`Data` 卷、`apfs-tool info` 读出 `62914553 blocks`、`tree: 4 records in 1 nodes`，并打成模板 `/tmp/varimg/var-apfs.tmpl`（1,339,464 B，2 段、327 块）。校验方式：用**内核自己的 apfs_lib**（`apfs-tool`）读，与 mkapfs.py 无关。

## §4 本轮已做的动作

1. 手机重新连上（`adb 8b882c23`），确认 `ios` 分区令牌还是 FIPS 补丁版（块 0 NXSB 可读）。
2. `adb reboot bootloader` → `fastboot flash boot_b boot_b-24b119-v2-avb.img`（`2ec164cf…`，96 MiB / 2.28 s）+ `set_active b` **成功** ⇒ 这次走的是 `fastboot flash`（上一轮 v3 走 `dd` 被 ABL 拒）。
3. 造出 240 GiB 的 var 容器模板（§3）。
4. **停在「等重启」**：环境规则不允许我替手机重启，手机现在**在 fastboot 里**，`boot_b`=v2、活动槽=b。

## §5 下一步（重启后按这个判）

1. 长按电源起机 → 菜单选 iOS。这一版 = **FIPS 单变量**（v2 内核/root/cmdline 全同，只有 `ios` 分区换了 7 块补丁）：
   - 若到桌面 ⇒ FIPS 修法成立，S5-b 解锁，再换 240 GiB var 的 root 并 `var_apfs=format` 一次。
   - 若仍 `fipspost_post_integrity` 失败 ⇒ 模板值要按这次日志重取，或换 HEAD 内核（`90766d1` 带 APFS `CRTIME|ACCTIME` 修复）。
2. 拿到桌面后再做 var：重打 root（`VAR_BLOCKS=62914553` + 本模板），`var_apfs=format` 写入一次，`Settings → General → iPhone Storage` 应显示约 240 GiB。
3. 全程 `fastboot flash`，不再 `dd` 引导分区。

## §6 待补

- `root26-darwin.sh` 的 var 模板块数写死 `2097147`，需改成可传参；重打 root 需要 `OBJ`（`ios-onyx-build/obj24b` 有 53 个产物，`libhakios.dylib` 在）与 `xnu-clang`/16.5 SDK（当前 `refs/hakios-onyx-27.2` 树下缺，需从 `kernel/build.sh` 重建或复用 `hakios-onyx-27.2-build` 的 `obj27`）。
- 未验证假设：240 GiB 容器在**内核 APFS 写入器**下长时间读写是否稳（现只验证了挂载/读取）。
