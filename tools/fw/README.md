# `tools/fw` — 骁龙整包（super/LP + DTBO/FDT + EROFS）解析工具

全部零外部依赖（Python 3 标准库），用于从厂商 fastboot 包里取「硬件真值」与 vendor 二进制。
唯一例外是 EROFS 解压依赖 `erofs-utils`（见下），因为它要解 lz4 压缩块，自己写风险大。

| 工具 | 输入 | 输出 |
|---|---|---|
| `lp_probe.py` | `super.img`（稀疏或 raw） | LP 10.2 动态分区表（名字/起点/大小/extent 数/文件系统类型） |
| `lp_extract.py` | `super.img` + 分区名 | 该分区的原始镜像文件（按 extent 拼回） |
| `fdt_probe.py` | `dtbo.img` 或裸 `.dtb` | 按关键字筛出的节点与属性（自动处理多容器/多 blob） |
| `dtb_node.py` | `.dtb` + 路径子串 | 该节点全部属性 |
| `dtb_gpu_truth.py` | `.dtb` | GPU OPP 阶梯 + GMU + SMMU + 微码区 |
| `lz4legacy_cpio.py` | `vendor_boot.img` | vendor_ramdisk（LZ4 **legacy** 帧）里的 cpio 条目清单 |
| `rawprogram_table.py` | `images/` 目录 | 6 个 LUN 的权威分区表 |
| `erofs_asset_manifest.py` | 已解出的目录 | sha256 + 大小的清单（只发布清单，不发布 vendor blob） |

## 标准流程

```bash
# 0) 一次性：EROFS 读取工具（brew，自带 lz4/lzma 支持）
brew install erofs-utils          # dump.erofs / fsck.erofs 1.9.x

# 1) 分区表 → 抽分区镜像
python3 tools/fw/lp_probe.py images/super.img
python3 tools/fw/lp_extract.py images/super.img vendor_dlkm_a /tmp/vendor_dlkm_a.img
python3 tools/fw/lp_extract.py images/super.img vendor_a /tmp/vendor_a.img
python3 tools/fw/lp_extract.py images/super.img odm_a /tmp/odm_a.img

# 2) 浏览 / 解包（dump.erofs 只读查询；fsck.erofs --extract 只往目标目录写）
dump.erofs -S /tmp/vendor_dlkm_a.img
dump.erofs --path=/lib/modules --ls /tmp/vendor_dlkm_a.img
fsck.erofs --extract=/tmp/dlkm /tmp/vendor_dlkm_a.img

# 3) 单文件抽取（不落整树；适合 1.6 GiB 的 vendor_a）
dump.erofs --cat --path=/firmware/gen80000_sqe.fw /tmp/vendor_a.img > gen80000_sqe.fw

# 4) 清单
python3 tools/fw/erofs_asset_manifest.py /tmp/dlkm/lib/modules
```

## 注意

- `dump.erofs --extract` 不存在；**抽取只能用 `fsck.erofs --extract=DIR`**，且 `--path` 与 `--extract` 组合在本机实测报
  `Failed to extract filesystem`。单文件请用 `dump.erofs --cat --path=...`。
- `/lib64/libGLESv2_adreno.so` 这类 23 字节文件是**软链**（指向 `egl/libGLESv2_adreno.so`），`--cat` 出来的是链接目标文本。
- 本机 7-Zip 无 EROFS 支持（`7z i` 不出 `Ero`），不要试图用它省事。

## 追加工具（2026-12-31 第三轮）

```bash
# 1) 内核模块真符号表（自研 ELF64 + 自应用 .rela；__ksymtab 三元组初值为 0，真值在 .rela 里）
python3 tools/fw/kgsl_symtab.py /tmp/dlkm/lib/modules/6.6.57-android15-8-4k/msm_kgsl.ko \
        --prefix gen8_ --json /tmp/kgsl_syms.json

# 2) zap 是否可用（复刻 adreno8_zap.c:adreno8_zap_parse 的规则）
python3 tools/fw/zap_check.py /tmp/zap8.mbn

# 3) 大分区清单 + 逐文件还原（fsck --extract 遇一个坏簇就整体退出，只能逐个来）
python3 tools/fw/erofs_walk.py    /tmp/odm_a.img /tmp/odm_walk.json
python3 tools/fw/erofs_restore.py /tmp/odm_a.img /tmp/odm_walk.json /tmp/odm_full
```

- `dump.erofs --cat --path=<file>` 对**普通文件**可用；`--ls` 只能用于目录，用在普通文件上报
  `failed to list directory contents`。
- `erofs_restore.py` 会校验字节数，失败件会打到 stdout（`FAIL <path> want=… got=…`），
  实测 `odm_a` 20 件、`product_a` 10 件失败，全是几十 MB 的压缩大文件（疑 erofs-utils 1.9.4 大簇解码边界）。
- 两个小坑：失败件多为「几十 MB 压缩大文件」，不是目录损坏；`product_a` 有 7 个目录的 inode 元数据本身坏了
  （`unsupported i_format` / `bogus i_mode`），随机抽样同镜像其它文件字节与签名字节正确 ⇒ 镜像坏区。
