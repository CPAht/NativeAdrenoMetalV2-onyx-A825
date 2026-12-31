# 外部参考整合台账（2026-12-31）

本文件记录"从外部同类项目里到底收进来了什么、按什么顺序用、什么还没用"，与 [`2026-12-31-peer-projects-survey.md`](2026-12-31-peer-projects-survey.md)（调研：谁在做什么、值不值得借）配对读。调研回答"看什么"，本文件回答"进来了没有、进了哪、后面怎么用"。

---

## 1. 已经 vendor 进仓库的（可 diff、可追溯、带许可）

| 本地目录 | 上游 | 版本 | 许可 | 收它的理由 |
|---|---|---|---|---|
| `reference/yupei-adreno825-metal-build/kits/AdrenoPM4/` | `insen01/yupei-adreno825-metal-build` `kits/AdrenoPM4` | 2026-12-30 更新 | MIT（`LICENSE` 随件） | **同 SoC（SM8735）同 GPU（A825 `0x44030000`）**的另一份原生 Metal PM4 发射器：`AdrenoPM4.{c,h}` 的 type4/type7 编码 + `AdrenoPM4Plan` 结构校验、`AdrenoConstants.c` 的 `CP_LOAD_STATE6` 常量上传、`AdrenoVPC.c` 52 dword varying map、`AdrenoRaster.c` 60 dword raster state、`AdrenoShader.c`，各自带 `test_*.c` |
| `reference/snapintosh-adreno-a8xx-regs/AdrenoA8xxRegs.h` | `Snapintosh/Snapintosh` `gpu/adreno-kext/include/` | main @ 2026-12-31 | MIT（文件头自带 Mesa 许可声明） | A8XX 寄存器/字段的**第二来源**（562 KB / 8,763 行），用来对撞本仓 pin 的 Mesa 生成头 |

两份都只收「分析/查表/对撞」用途，**不进编译单元**——`reference/` 在任何 `g++`/`meson` 目标里都不出现，这一点与 `reference/hakios-onyx-27.2/NOTICE.md` 的既有约定一致。未收：`drivers/AdrenoMetal/NativeBridgeMetalFrontend.mm`（488 KB）、2.1 GB 的 `prebuilt/`、Mesa 全树补丁——都在上游可查，抄进来只会让仓库变重。

---

## 2. 已经落地的整合（有代码、有测试）

| 采纳项 | 来源 | 落地物 | 验证 |
|---|---|---|---|
| **P0** 结构校验器：解码即重建-比对 + 先验证后写 | `AdrenoPM4.c` `AdrenoPM4Plan` 语义 | `cpp/pm4-a825/{include/pm4_a825/ib_validate_a825.hpp,src/ib_validate_a825.cpp}` | 296 项断言 + 16/16 变异 KILLED + 直接解析 Mesa 真实 golden 片段，见 [`T2-ib-validate-20261231.md`](T2-ib-validate-20261231.md) |
| **P0** 第二来源常量核对 | `AdrenoA8xxRegs.h` | `tools/crosscheck_a8xx_regs.py` → `evidence/T2.8-reg-crosscheck/a8xx-reg-crosscheck.txt` | 两边都有的常量：寄存器 378 / 字段 266 **全一致，0 冲突**；本仓发射器引用的 68 个 A8XX token **全部可解析** |
| **P0** 同步包 + 队列层回填 | Mesa `tu_cs.h:560-595`（`tu7_write_onchip_timestamp` / `tu7_wait_onchip_timestamp` / `tu7_wait_onchip_val`）+ `tu_lrz.cc:935-962`（27 dword BV 前置块）+ `tu_queue.cc:305-333`（跨 cmdbuf 倒序、`SIMULTANEOUS_USE` 断链） | `cpp/pm4-a825/{include/pm4_a825/sync_emit_a825.hpp,src/sync_emit_a825.cpp}` + `ib_patchpoint_a825` 的 `resolve_queue` | 235 项断言 + 28/28 变异 KILLED + 7 golden 用例逐 dword（含 27 dword LRZ 块，patchpoint 落绝对下标 22）+ 双路径等价（占位 + 回填 ≡ 直接发真值），见 [`T2-sync-wait-20261231.md`](T2-sync-wait-20261231.md) |
| **P0** LRZ 启用路径 | Mesa `tu_lrz.cc:113-215`（buffer 描述符 / CNTL+CNTL2 拆分 / 非法 view 禁用）、`:534-600`（`tu_lrz_tiling_begin`）、`freedreno_gpu_event.h:88-122` + `tu_cmd_buffer.cc:165-186`（`LRZ_*` 事件） | `cpp/pm4-a825/{include/pm4_a825/lrz_emit_a825.hpp,src/lrz_emit_a825.cpp}` | 173 项断言 + 31/31 变异 KILLED + 9 个 golden 用例逐 dword（含 27 dword 的 `tu_lrz_tiling_begin` 块）+ `fc_enable` 单变量对照，见 [`T2-lrz-20261231.md`](T2-lrz-20261231.md) |
| **P0** patchpoint / control-point 回填 | `CP_RESOURCE_LIST` 之外的握手机制（Mesa `tu_cmd_buffer.cc` / `tu_cs.h` / `tu_queue.cc` 逐行） | `cpp/pm4-a825/{include/pm4_a825/ib_patchpoint_a825.hpp,src/ib_patchpoint_a825.cpp}` + `IbWriter::patch_u32` | 205 项断言 + 21/21 变异 KILLED + 双路径等价（占位回填 ≡ 直接发真值），见 [`T2-patchpoint-20261231.md`](T2-patchpoint-20261231.md) |

这四项是同一件事的四个侧面：校验器保证"IB 的结构没错"，常量核对保证"IB 里写的寄存器号没抄错"，同步包 + 队列层回填保证"提交前的真值能被安全地补进去"，LRZ 启用路径保证"深度方向的开关真的被写进硬件寄存器"。剩下那一半（"这些寄存器在硅上的行为对不对"）只能 T4。

---

## 3. 还没落地、但已定好怎么落的（按顺序）

| 顺序 | 事项 | 借谁的 | 本仓入口 | 判定标准 |
|---|---|---|---|---|
| T2.11 ✅ | **IB 统计进测试**：包型分布、dword 体积、每 pass 体积 | `SnapMetal/perf/ibstats.py`（借口径，未 vendor 该文件） | `cpp/pm4-a825/{include,src}/ib_stats_a825.*`（Mesa 谓词逐行 + 聚合 + 两种 format）、`tests/pm4_a825_ib_stats_{test,probe}.cpp`、`tools/ib_stats_baseline.py`（Python 独立第二实现）、`tools/mutate_ib_stats.py` | 已落地：218 断言 + 132 用例双解析器 0 mismatch（2049 dword / 532 包进 `evidence/T2-ib-stats/`）+ 33/33 变异 KILLED；测试只断言两解析器一致，不写死绝对值 |
| T2.12 ✅ | **描述符→PM4 状态对照表** | `air2ir3/BINDING-ABI.md` §5 的 per-pipeline / per-draw 清单 + Mesa `tu_cmd_buffer.cc:4684-4760` / `tu_pipeline.cc:40-55,344-355` | `cpp/pm4-a825/{include,src}/desc_state_a825.*`（bindless base 3 dword / invalidate 2 / `SP_UPDATE_CNTL` 2 / stage CONFIG 2 / `CP_LOAD_STATE6`+`SS6_BINDLESS` 4）、`tests/pm4_a825_desc_state_test.cpp`、`tools/mutate_desc_state.py`、`docs/T2-desc-state-20261231.md`（15 项状态对照表） | 已落地：170 断言 + 11 golden 逐 dword + **30/30 killable 变异 KILLED（另 2 个等价变异经证明等价）**；对照表 15 项全部"已落地 / ➖不适用 / ⚠️GAP"三分类，无"两不靠"；同时把双解析器基线扩到 143 用例 0 mismatch |

---

## 4. 明确不采纳（附理由，避免反复讨论）

| 候选 | 为什么不用 |
|---|---|
| **整包套用 `AdrenoPM4` 的 C 结构 / arena** | 本仓是 C++20 + `std::vector` + `EmitStatus`，套进去会为了"像上游"牺牲已有的 `ensure_budget`/`UnsplitPass` 契约。只借语义 |
| **yupei 的 `has_fs_tex_prefetch=False` / `fibers_per_sp=128*2*16` 直接改成我们的 A825 真值** | 这两项会改变 IR3 编译结果，属**单变量实验**：必须先在同一 AIR 上做 A/B（现 pin 值 vs yupei 值）比对指令序列，再决定。现在改等于同时动两个变量。待 T1 复现脚本扩成 A/B 模式后再议 |
| **Mesa pin 一次性跳到最新主线** | 会把 T1 已验证的 13 个生成头 + 全部 goldens 一起搅动，收益（A825 已有条目）小于风险（goldens 全失效）。正确做法是**分两步**：先把 air2ir3 的"只编 nir+ir3"4 补丁用到现 pin 上验证可行性，再整体升级 pin 并重生成 |
| **`NativeBridgeMetalFrontend.mm`（488 KB Objective-C++）** | 那是上游用户态桥接层，我们的目标是自己写 `NmV2Device`（T3）；抄进来只会变成第二个不可维护的桥 |
| **`iDroid` / `Crimson` 的 Metal→Vulkan 路线** | 方向相反（我们是 Metal 原生 PM4 直发），已在调研文档裁决 |
| **把 2.1 GB prebuilt / 整个 Mesa 树 vendor 进来** | 体积换不到新信息；需要时按 URL 现取 |

---

## 5. 诚实边界

1. vendor 进来的都是**分析参考**，仓库里没有任何一行编译产物依赖它们；删掉 `reference/` 两个新目录，`run_cpp_tests.py` 与 `crosscheck_a8xx_regs.py` 之外的构建与测试全部不受影响（`crosscheck` 会报缺文件，这是唯一依赖点）。
2. 常量核对的一致率再高，也只是"两家没有转写漂移"；Snapintosh 的头自己声明是从 Mesa 的 register DB 生成的，所以它**不是独立第二来源**，不能当硅证据。
3. yupei 的 kit 是 C，我们没跑过它的 `test_*.c`（未在本机编译），只做了源码级比对；它的 A825 turnip 补丁值只用于核对我们的真值表，没有进构建。
4. 是否把 pin 升级、是否采纳 `has_fs_tex_prefetch` / `fibers_per_sp`、是否 vendor 更多文件，都是**用户的决策点**，本文件只列代价与顺序，不代用户拍板。

---

## 6. 2026-12-31 增补：上游 `UniXNU/NativeMetal` 全量 PR 审计落盘 + `pm4-a740` 同步

审计原件：[`UPSTREAM-PR-AUDIT-20261231.md`](UPSTREAM-PR-AUDIT-20261231.md)（154 个 PR 全量清单 + A/B/C 分档 + 12 项逐条裁决 + 负向知识表 + 20 条 `night/*` 在研分支）。

**已做（本轮实际落地的两件事）**：

1. **`pm4-a740` 同步到上游 main `2ff51c4`**：`cpp/pm4-a740/src/{emitter.cpp,ib_writer.cpp}` 与 `tests/pm4_a740_test.cpp` 三个文件直搬上游，吃到
   - `#155`（`ec29141` TPL1/UCHE 在 shader 纹理屏障上失效、`9cb2f08` A740 sysmem fast clear sync 默认关）——我们原先停在这两个 commit 之前；
   - `#153`（`1a15702` GMEM draw 内重叠 framebuffer fetch 定序，新增 `may_overlap()` 判定"这次 draw 是否可能产生 >1 图元"）。
   三文件 grep `a825|onyx|A825` = 0 本地改动，差异仅 45/26 行，整文件替换后 `pm4_a740_test` **25 项 PASS、exit 0**（ASan/UBSan + `-Werror`），
   全套 `run_cpp_tests.py` **56 项 PASS、exit 0**。证据 `evidence/T2-upstream-sync/{sync-run.log,run_cpp_tests-full.log}`。

2. **把 `#33`（`8616728`）的硬件事实写进本仓契约**：`SP_UPDATE_CNTL(.fs_state = 1)`（每次 pipeline bind 都会写）**会丢弃**此前排队
   的 `CP_LOAD_STATE6_FRAG(SB6_FS_TEX)`。这条直接约束我们的发射顺序：**FS 的 load-state plan 必须在 bind 之后发**，先发会被硬件静默丢掉，
   而 `emit_a825_load_state_plan` 只看 dword 合法性能，看不见 bind，所以这个错误在本仓是"接受但失效"。已落为
   `tex_load_a825.hpp::kA825FsTexLoadMustFollowPipeBind` + 注释段（含上游 GMEM 内"记 body 偏移、按 tile 从 IB1 重发"的做法）+ 测试里的
   `static_assert`，`pm4_a825_tex_load_test` 仍 **232 checks**。

**登记但本轮不动（见审计 §3/§7）**：`#154`（与我们**同 Mesa pin `85fda3b`** 的 1261 行 ir3 补丁，需 A/B 单变量）、`#141`+`#99`（A8XX/A840
**第二实现**对撞，只取差异不整包移植）、`#142`/`#147`/`#148`（机制可借、A825 真值必须重算）、`#152`/`#149`（用户态缓存，`#149` 可直同步）、
`#76`/`#114`/`#115`/`#117`/`#128`（iOS 缓存与 Seatbelt，纯用户态，与我们 iOS 线直接相关）。

**负向知识（写进 §4 就是为了别反复讨论）**：不要发明墙钟超时（`#126` revert `#124`）、不要 CPU 侧 YCbCr→BGRA 影子转换（`#127` revert `#125`）、
`__ARM_RANGE_TLBI__`/`CTR_EL0.DIC|IDC`/`inject.conf` 里写 `#` 注释会让 SpringBoard spinner 卡死（PR69 排除 `767abf6`）。

---

## 7. 2026-12-31 增补：A 档四线动手（`#154` / `#141`+`#99` / LRZ 纠错 / FS 顺序 lint）

详见 [`T2.16-upstream-borrow-20261231.md`](T2.16-upstream-borrow-20261231.md)。

1. **`#154`**：T1 pin 树 8/8 文件 `patch` 干净应用 → `ninja` 33/33 → `libfreedreno_ir3.a` 1,173,976 B，新增导出
   `_ir3_nir_cap_icache_loop_unroll`、`_ir3_sched_set_tight_sy_cap`。**它只覆盖 A740/A750**：pin `85fda3b3` 的 ir3 没有
   gen8 后端（无 a8xx chip 表项；`air_to_nir_cabi.h` 自述 "not in pinned Mesa 85fda3b3"），因此**不替代抬 pin**。
   补丁原件 vendor 进 `reference/mesa-85fda-ir3-opt/`（含出处）。
2. **`#141`/`#99` 对撞**：`a8xx_enums.xml.h`/`a8xx_descriptors.xml.h` 与 `#99` **md5 相同**（零漂移），上游只多
   `a8xx_perfcntrs.xml.h`；`A8XX_SP_UPDATE_CNTL` **只有宏没有 pack 函数**、struct 无 bindless 字段 ⇒ `#99` 的
   A8XX 实例化路径在本 pin 编不过。我们 T2.12 的拒绝决策二次确认。
3. **LRZ 纠错**：`tu6_clear_lrz` = `FD_CACHE_CLEAN` + 2×r2d Z16 清（A7XX+ 两个 LRZ 缓冲）+ 收尾
   `CCU_CLEAN_COLOR|CACHE_INVALIDATE|WAIT_FOR_IDLE`；`CP_MEM_TO_REG` 只用于 VSC 可见性/autotune/SO 偏移回读。
   GAP 里三处旧笔记已标注纠错，T2.17 按"复用 `blit_emit_a825`"设计，前置 5 条真值清单已列。
4. **落地代码**：`emit_order_a825.{hpp,cpp}` + `tests/pm4_a825_emit_order_test.cpp`（53 断言）+
   `tools/mutate_emit_order.py`（**15/15 KILLED**）+ 门控接入 → 全套 `run_cpp_tests.py` **57 项 PASS、exit 0**。

## 8. 2026-12-31 增补：LRZ 布局层落地（T2.17/T2.18 前置）

- `lrz_layout_a825.{hpp,cpp}` 落地：块表 4×4、`pitch`/`height`/`slice_pitch`/`layer_size`/`buffer_size`、`buffer_count=2`、`clear_height>16384 ⇒ TooTallToClear`、FC 32576 B 布局块与 `>2048` 双重钳位、`fast_clear || dir_tracking` 才占 FC 块、MSAA 超采样严格按 Mesa `FALLTHROUGH`。
- 测试 **191 断言**、**20/20 killable 变异 KILLED + 1 等价（2,097,152 点扫描 0 分歧）**、`run_cpp_tests.py` 门控接入、全套 **58 项 PASS exit 0**。
- 自纠一条：MSAA 8x 是"高上乘两次"（宽×2、高×4），不是直觉的 ×8 均匀放大。
- 与既有模块的关系：`lrz_emit_a825` 的三个尺寸入参自此有了唯一真值来源；但**尚未接线**，接线在 T2.18（r2d 清 blit）。
- 文档：[`T2-lrz-layout-20261231.md`](T2-lrz-layout-20261231.md)、`GAP-ANALYSIS.md` §24、`STATUS.md` §0。
- 证据：`evidence/T2-lrz-layout/`。

## 9. 2026-12-31 增补：安卓整包固件解析（用户给的 `onyx_images_OS4.0.4.0.XOLCNXM_17.0`）

- 自研 6 个解析器落 `tools/fw/`，全部无外部依赖：`lp_probe.py`（sparse + LP 动态分区）、`fdt_probe.py`（DTBO + 裸 FDT、
  支持一 img 多容器/多 blob）、`dtb_node.py`、`dtb_gpu_truth.py`、`lz4legacy_cpio.py`（LZ4 **legacy** 帧 + newc cpio）、
  `rawprogram_table.py`。
- 修掉 `lp_probe.py` 自身 4 个 bug，最后定位到**本包 LP header 描述符在 80/92/104/116**（非 AOSP 24/36/48/60），
  靠「条目尺寸 52/24/48/64 + 偏移单调 + 18 个分区名可打印」三重自洽确认。
- 拿到可直接改设计的两条真值：**GPU 顶频 1150 MHz / bin1 1025 MHz / 11 档 ACD**；**独立 `qcom,gen8-gmu`（500/650 MHz、
  cx/gmu_cx/gx）+ 微码区仅 8 KiB 且与 zap-shader 共用**。另取全面板参数（1280×2772@120、DSI 1.11 GHz、DSC v1.2 640×12）。
- 证据：`evidence/FW-onyx-OS4.0.4.0/{super-partitions,lun-partitions,gpu-dtb-truth,panel-o10u,vendor-ramdisk-gpu}.txt`。
- 文档：[`FW-onyx-OS4.0.4.0-20261231.md`](FW-onyx-OS4.0.4.0-20261231.md)；`GAP-ANALYSIS.md` §25；`STATUS.md` §0。

## 10. 2026-12-31 增补：EROFS 解包落地（GPU 模块 / gen8 固件 / Adreno 库 / zap 来源）

- 工具：`brew install erofs-utils`（1.9.4，lz4+lzma）→ `dump.erofs`（只读查询）+ `fsck.erofs --extract=DIR`（抽取）。
  **坑**：`dump.erofs --path` 不能与 `fsck.erofs --extract` 合用（报 `Failed to extract filesystem`），单文件必须
  `dump.erofs --cat --path=…`；`/lib64/libGLESv2_adreno.so` 是 23 B 软链（指向 `egl/`）。已写进 `tools/fw/README.md`。
- 抽分区镜像的新工具 `tools/fw/lp_extract.py`（按 extent 拼回），配合 `dump.erofs` 覆盖 `vendor_dlkm_a` / `vendor_a` / `odm_a`。
- 结果：`vendor_dlkm_a` 400 个模块 → `msm_kgsl.ko` 3,225,464 B（`6.6.57-android15-8-4k`，553 个 `gen8_*` 字样，
  `gen8_hwsched_*`+`gen8_gmu_hfi_probe`+`gen8_hfi_irq_handler`）；`vendor_a:/firmware` 的 gen8 四件套
  `gen80000_sqe.fw`/`gen80000_gmu.bin`/`gen80000_aqe.fw`/`gen80600_gmu.bin`；**`gen80000_zap.mbn` 在 `odm_a:/firmware`**
  （12,088 B，ELF 头，sha256 `f159b075…`），vendor 里只有 gen7 两份 zap。
- 与内核侧对账：`adreno8_gpu.c` 的 `gen80000_sqe.fw`+`gen80000_aqe.fw`、`adreno8_gmu.c` 的 onyx 别名 `gen80600_gmu.bin` 全部对上；
  `adreno8_zap.c` 的 `gen80000_zap.mbn` 需改从 odm 取。
- 证据：`evidence/FW-onyx-OS4.0.4.0/{fw-manifest.txt,vendor-dlkm-modules.txt}`；工具说明 `tools/fw/README.md`。
- 文档：[`FW-onyx-OS4.0.4.0-20261231.md`](FW-onyx-OS4.0.4.0-20261231.md) §9；`GAP-ANALYSIS.md` §26；`STATUS.md` §0。

## 11. 2026-12-31 增补：符号表 / zap 换代 / 四分区清单（FW 第三轮）

- 新工具 4 个：`tools/fw/kgsl_symtab.py`（自研 ELF64 + 自应用 `.rela` + `__ksymtab` PREL32 还原）、
  `tools/fw/zap_check.py`（复刻 `adreno8_zap_parse()` 规则）、`tools/fw/erofs_walk.py`（BFS 清单）、
  `tools/fw/erofs_restore.py`（逐文件 `--cat` + 字节数校验）。
- 符号：`msm_kgsl.ko` 66 段 / `.symtab` 20,996 / 重定位 44,809；`STT_FUNC` 2,606、`STT_OBJECT` 3,157；
  **`gen8_*` 真函数 232**；真 `EXPORT_SYMBOL` 仅 6 个（`kgsl_{add,del}_rcu_notifier`、`kgsl_gpu_{frame_count,num_freqs,stat}` +
  `mi_soc_gov_update_gpufreq`），**无一个 `gen8_*`** ⇒ gen8 无跨模块 ABI。
- zap：三代代码段 948 / 1,072 / 1,948 B（不可换代）；odm gen8 与旧打包件差 96 B 全在 hash 段（同代不同签名）；
  已把打包目录的 `gen80000_zap.mbn` 换成 odm 原件 `f159b075…`，旧件留 `.k90orig-20261231`；驱动不改码（走 `fw/` 目录）。
- 分区：`system_a` 4,519 文件 / 1,389.6 MiB（`fsck --extract` exit=0）、`mi_ext_a` 76 / 106.3 MiB（exit=0）、
  `odm_a` 2,005 / 1,919.5 MiB（逐文件 1,922 成功 / 20 失败）、`product_a` 1,652 / 4,887.7 MiB（遍历 7 错 + 逐文件 1,626/1,636）。
- 证据：`evidence/FW-onyx-OS4.0.4.0/{kgsl-symbols.txt,kgsl-gen8-functions.txt,zap-compare.txt,erofs-partitions.txt}`。
- 文档：[`FW-onyx-OS4.0.4.0-20261231.md`](FW-onyx-OS4.0.4.0-20261231.md) §10–§12、
  [`onyx-GPU-bringup-decision-20261231.md`](onyx-GPU-bringup-decision-20261231.md)、`GAP-ANALYSIS.md` §27。

## 12. 2026-12-31 增补：r2d 缓冲清除 / `tu6_clear_lrz` 落地（T2.19）

- 吸收对象：Mesa pin `85fda3b` 的 `tu_clear_blit.cc`
  `r2d_coords:283-301` / `r2d_clear_value:303-379` / `format_to_ifmt:175` / `r2d_dst_buffer:587-603` /
  `r2d_setup_common:605-697` / `r2d_run:728-756` / `tu6_clear_lrz:2461-2509` / `tu6_dirty_lrz_fc:2511-2547`，
  外加 `fdl/fd6_format_table.c:79`（`Z16_UNORM → FMT6_16_UNORM + WZYX`）、`fdl/freedreno_lrz_layout.c:13`
  （`lrz_pitch` 以 2 字节为单位）与第二源 `gallium/a6xx/fd6_blitter.cc:826-877` + `:672-777`。
- 落地：`cpp/pm4-a825/{include/pm4_a825,src}/r2d_clear_a825.{hpp,cpp}` —— 28 dword 骨架
  （setup 10 + clear color 5 + dst buffer 7 + coords 4 + `CP_BLIT` 2）与 `emit_a825_lrz_clear`（`buffers*28`）。
- 验证：92 checks / 全套 **59 PASS** / **26/26 变异 KILLED** / golden 由独立第二实现复算且 `diff` 空 /
  IB 统计基线 153 用例未变 / A8XX 寄存器对撞 0 冲突。
- 证据：`evidence/T2-r2d-clear/{r2d_oracle.cpp,oracle-output.txt,mutations.txt}`。
- 分歧登记：Z16 clear color 的 `tu`（float `0x3f800000`）与 gallium（unorm `0x0000ffff`）不一致，
  取 `tu` 语义、待真机单变量 A/B（`GAP-ANALYSIS.md` §28.2）。
- 文档：[`T2.19-r2d-lrz-clear-20261231.md`](T2.19-r2d-lrz-clear-20261231.md)、`GAP-ANALYSIS.md` §28、`STATUS.md` §0。

## 13. 2026-12-31 增补：LRZ begin 链组合器 + 顺序 lint（T2.20）

- 吸收对象：Mesa pin `85fda3b` 的 `tu_lrz.cc:474-517`（`tu_lrz_cb_begin`）/ `:534-604`（`tu_lrz_tiling_begin`）/
  `:113-160`（`tu6_emit_lrz_buffer`）/ `:177-194`（A7XX+ 的 `CNTL`/`CNTL2` 拆分）/ `:196-214`（`disable_via_depth_view`），
  加 `tu_clear_blit.cc:2461-2547`（T2.19 的两套清法）与 `common/freedreno_lrz.h:112-190`（`fd_lrzfc_layout<A8XX>`）。
- 为什么必须是"链"：到 T2.19 为止布局（T2.17）、`GRAS_LRZ_*`（T2.18）、r2d 慢清（T2.19）、BV/BR（T2.10）各自都对了，
  但"谁先谁后"写在 `tu_lrz_tiling_begin` 一个函数体里，**没有任何包承载它**；而 `LRZ_CNTL.fc_enable`（硬件清 FC 位图）
  与 `tu6_clear_lrz`（r2d 慢清）是 Mesa 的**互斥两分支**，同发即矛盾 —— 这个错在 dword 计数上完全看不出来。
- 落地：`cpp/pm4-a825/{include/pm4_a825,src}/lrz_begin_a825.{hpp,cpp}` —— 11 个 step 的 `a825_lrz_begin_dwords`
  （0 / 29 / 37 / 35 / 39 / 42 / 32 / 134 / 124 / 93 分档）、`emit_a825_lrz_begin`（全量前置校验 + 末尾断言实际写入量）、
  `emit_a825_dirty_lrz_fc`（41 dword，`fc1`@0 + `fc2`@0x1000，`PIXEL_FORMAT_R32_UINT` 按 Mesa 原样发 `R2D_INT32` +
  `OUTPUT_IFMT_2D_UINT` 这对上游自身不一致的组合）、`a825_check_lrz_begin_order`（L1–L8 全 fatal）。
- 验证：**300 checks** / 全套 **60 PASS** / **25/25 变异 KILLED** / 37 dword 全链 golden + 41 dword `dirty_lrz_fc` golden
  由独立 oracle（`evidence/T2-lrz-begin/lrz_begin_oracle.cpp`）复算 / IB 统计基线 153 用例 0 mismatch / 寄存器对撞 0 冲突。
- 关键教训（本轮唯一新增方法论）：首轮变异 4 条存活（FLIP 事件、`CNTL.enable`、`CNTL2.fc_enable`、`BUFFER_PITCH`），
  因为当时只测"包数/步数/trace 形状"。**形状测试对分支正确性有效，对字段正确性零覆盖** —— 补 37 dword 全链 golden 后 4/4 被杀。
- 勘误：T2.19 §4.3 / `r2d_clear_a825.hpp` / `GAP-ANALYSIS.md` §28.3 关于「`sizeof(fc1)` < 64 会截断到 0」的说法是错的，
  `fc1` = 4096 B（golden 实测字段 `0x40`），三处已就地改正。
- 文档：[`T2.20-lrz-begin-20261231.md`](T2.20-lrz-begin-20261231.md)、`GAP-ANALYSIS.md` §29、`STATUS.md` §0。

## 14. 2026-12-31 增补：慢清分支全链 golden + coords 语义纠正（T2.21）

- 补口：T2.20 §8.5 / `GAP-ANALYSIS.md` §29.4 登记的"慢清分支未逐 dword 对拍"。
- oracle 扩为三数组：`kGoldenLrzBeginFast`(37) / `kGoldenLrzBeginSlow`(**134**) / `kGoldenDirtyLrzFc`(41)。
- **真错误（首轮抓到）**：`tu6_clear_lrz` 的 coords 宽度是 `lrz_pitch`（2 字节元素数）而非字节 pitch ——
  `PITCH = lrz_pitch × 2` 与 `BR.x = lrz_pitch − 1` 是两把尺。按字节 pitch 写 255 会让 128×256 B 的 buffer
  被按 512 B/行 清，越过缓冲区边界踩到第二个 LRZ buffer 头；dword 计数 / trace 形状 / "pitch×2" 断言都看不出来。
- 验证：**313 checks**（+13）/ **28/28 变异 KILLED**（+M26/M27/M28）/ 全套 **60 PASS**。
- 证据：`evidence/T2-lrz-begin/{lrz_begin_oracle.cpp,oracle-output.txt,mutations.txt}`。
- 文档：[`T2.21-lrz-slow-chain-20261231.md`](T2.21-lrz-slow-chain-20261231.md)、`GAP-ANALYSIS.md` §30、`STATUS.md` §0。

## 15. 2026-12-31 增补：LRZ 结束侧 + 结束链 lint E1–E7（T2.22）

本轮把渲染结束侧的 LRZ 链补齐，形成"BV begin（T2.20/T2.21）→ per-tile before_tile → BR tiling_end"的闭合。

| 项 | 内容 |
|---|---|
| 新增模块 | `include/pm4_a825/lrz_end_a825.hpp` + `src/lrz_end_a825.cpp`：`emit_a825_lrz_before_tile`（31 / 23 / 17 dword）、`emit_a825_lrz_tiling_end`（29 / 25 / 23 / 25 / 6 dword）、`a825_check_lrz_end_order`（E1–E7 全 fatal） |
| 真值锚 | Mesa `85fda3b` `src/freedreno/vulkan/tu_lrz.cc:700-735`（before_tile）、`:808-856`（tiling_end）、`:113-196`（buffer 17 dword + CNTL/CNTL2 拆分） |
| golden | `evidence/T2-lrz-end/lrz_end_oracle.cpp` 独立复算 7 组：31 / 23 / 17 / 29 / 6 / 25 / 23，落 `tests/lrz_end_golden_a825.hpp` |
| 测试 | `tests/pm4_a825_lrz_end_test.cpp` **98 checks**；`run_cpp_tests.py` 注册后全套 **61 项 PASS** |
| 变异 | `tools/mutate_lrz_end.py` 26 源码 + 2 头文件，**28/28 KILLED**；首轮 M09（fc-only 无段流）、M18（`base_mip_level` 未验证）存活 → 补 golden 与双路径拒绝用例后杀 |
| 方法论 | 变异脚本改为"依赖 TU/测试 TU 预编一次 + 每条只重编被测 TU"，29 条从 >3 min 降到 ~60 s（GAP §31.5） |
| 认知修正 | flip 是**双层**谓词、外层长度写 5；Mesa **先 flip 后清 `FIRST_TILE`**（lint E6 语义据此改写）；`tiling_end` 的分支决定"写不写 buffer 寄存器"而非"清不清" |
| 未做（登记） | `tu_lrz_before_sysmem_br`（首帧 errata 绕过，需 `CP_COND_EXEC`/`CP_MEM_TO_REG`）、`sysmem_begin/end`、`tu_disable_lrz`、`tu_lrz_clear_depth_image`、`lrz_track_quirk` 建模 |

## 16. 2026-12-31 增补：`tu_lrz_before_sysmem_br` 首帧 errata 绕过（T2.23）

| 项 | 内容 |
|---|---|
| 新增模块 | `include/pm4_a825/lrz_sysmem_br_a825.hpp` + `src/lrz_sysmem_br_a825.cpp`：`a825_lrz_before_sysmem_br_dwords`（17 / 27 / 25 / 47）、`emit_a825_lrz_before_sysmem_br`、`a825_check_lrz_sysmem_br_order`（F1–F7 全 fatal）、`kA825LrzFcOffsets` |
| 真值锚 | Mesa `85fda3b` `src/freedreno/vulkan/tu_lrz.cc:735-806`（before_sysmem_br）、`:624-637`（clear_resource）、`src/freedreno/common/freedreno_lrz.h:112-190`（A8XX 快清布局）、`src/freedreno/fdl/freedreno_lrz_layout.h:230`（`lrz_size += sizeof(fd_lrzfc_layout<CHIP>)`） |
| 上游一致性修正 | `kA825LrzFcLayoutBytes` **32576 → 32584**（嵌套 struct 未 pack ⇒ 单槽 1028、`metadata` union 取 4104）；`lrz_layout_test` 12 处 `total` 同步 +8 |
| golden | `evidence/T2-sysmem-br/sysmem_br_oracle.cpp` 独立复算 4 组：17 / 27 / 25 / 47，落 `tests/lrz_sysmem_br_golden_a825.hpp` |
| 布局证据 | `evidence/T2-sysmem-br/fc_layout_offsets_a8xx.cpp`（逐字段打印 32584 / 8252 / 9280 / 10248 / 11272 / 12296 / 16392）、`…_a7xx_proof.cpp`（同法复现 Mesa 自己的两条 static_assert，证明方法本身可信） |
| 测试 | `tests/pm4_a825_lrz_sysmem_br_test.cpp` **122 checks**；`run_cpp_tests.py` 注册后全套 **62 项 PASS** |
| 变异 | `tools/mutate_lrz_sysmem_br.py` 44 源码 + 14 头文件，**57/58 KILLED + 1 已证等价**（M34 被 `view_fields_fit()` 二次校验挡住） |
| 方法论修正 | 变异脚本 `-I td` 必须放**最前**（首轮放最后导致 14 个 header 变异全存活、实际没生效）；dword 常量另需**字面 pin** 的 static_assert，否则常量一变则计数与发射同步变、自洽通过 |
| 认知修正 | reuse 分支**不 flip**（flip 由 `sysmem_begin` 配对）；lint「flip 必须带清值」是**计划相关**的，改为 `FlipNotTerminal`；`GRAS_LRZ_DEPTH_CLEAR` 字段名是 `.gras_lrz_depth_clear`；`emit_a825_lrz_event` 白名单曾漏 `CacheClean`（枚举存在 ≠ 路径可用） |
| 未做（登记） | `tu_lrz_sysmem_begin/end`、`tu_disable_lrz`（`CP_THREAD_CONTROL`+`CP_MODIFY_TIMESTAMP`+onchip wait+`CP_RESOURCE_LIST`）、`tu_lrz_clear_depth_image`、`lrz_track_quirk`（`CP_REG_WRITE(TRACK_LRZ)`）建模 |

## 17. 目标版本切换：切到 iOS 27.2 `24B119`（文档层审计，2026-12-31）

**为什么做**：归档头写的是 `iOS 26.6.2 23G90 / XNU 12377.121.6`，而项目目标是 **iOS 27.2 `24B119`**；
同时 `[NM-V2]`/`FENCE-DONE` 被当成「阶段 5（S5）已验证」。这两件事都必须改。

**新增**
- `docs/TARGET.md`：目标/基线的唯一出处（目标 24B119、基线 23G90）、三档判定（V 版本无关 / B 仅基线 / X 不能计入）、
  S5 在目标侧的 5 条判据、G-1..G-4 待取真值（24B119 内核标签、Metal 框架版本、K90 通路复现、卷挂载链）。
- `docs/iOS-27.2-24B119-audit-20261231.md`：逐项审计（T0 / T1 / T2.1–T2.23 / S0–S4 / S5 / S6 / S7 / GAP / BENCHMARKS），
  含取证命令与「为什么 evidence 不改」的理由。

**修改**
- `README.md`：归档头改两栏制（目标 24B119 / 基线 23G90），并写明 `12377.121.6` 是**构建基线**不是 24B119 的内核标签；
  「一句话结论」前加版本口径块，`FENCE-DONE` 去掉「阶段 5 已验证」的暗示。
- `docs/STATUS.md`：头部加目标/基线；§0 第 1 条标「基线 23G90 / B」；第 2 条加「K90 链路不含 pm4-a825」限定；
  §1.1 的 **S5 拆成 S5-a（V 档 🟢）与 S5-b（🔴 未开始）**，S6/S7 标 B 档并注明 24B119 未验证。
- `docs/GAP-ANALYSIS.md`：新增 **§33**（33.1–33.10 十条裁决）。
- `docs/TRUTH.md`：目标 iOS 行拆成「目标 / 基线 / 内核源码基线」三行。
- `docs/BENCHMARKS.md`：§4 一句话结论加基线限定，补版本口径行。
- `docs/AI-PROMPTS.md`：提示词里的目标版本改为 24B119，并要求上机结论必须标版本。

**没改**：`evidence/**`、`docs/T0-*.md`、`docs/T1-*.md`、`docs/T2*.md` —— 原始取证/对拍记录，改即篡改证据。

**本轮最重要的结论**
1. 本仓**没有**任何 24B119 的运行证据（0 份文件、0 条 `Darwin 26.x/27.x`），所以目标侧一切都是「未验证」，没有中间地带。
2. `FENCE-DONE` 不只是「版本旧」——它跑的是 K90 `annibalemetal.m` + 内核 `adreno8`，**`cpp/pm4-a825` 一行代码都没参与**。
   所以它连 S5 的基线验证都不成立，判 X。这条比版本问题更致命，是本次审计的核心发现。
3. 好消息：T0/T1/T2.1–T2.23/固件线/寄存器对撞全部是 **V 档**，换目标不失效。发射器没白干。

**下一步**：按审计 §4 的 A1→A6 依赖链走，**A3（旧 K90 通路在 24B119 复现）是分水岭**；A3 之前不谈 24B119 的 GPU 结论。
发射器侧继续 T2.24（`tu_lrz_sysmem_begin/end`、`tu_disable_lrz`、`tu_lrz_clear_depth_image`）不受影响，可以并行。

## 18. A1 取证：24B119 内核真值 + 混合构建定性（2026-12-31 晚）

**做了什么**：不下载 10.22 GiB 整包，用 `ipsw extract --kernel --remote` 走 HTTP Range 只取 kernelcache（67,796,992 B），
读出 iOS 27.2 `24B119` 的内核串。

**结果**
- 目标：`Darwin Kernel Version 27.2.0 … root:xnu-13432.42.3~28/RELEASE_ARM64_T8030` → **`24B119 = xnu-13432.42.3~28`**
- 对照：27.0.1 `24A446` = `xnu-13432.2.10~2`；26.6.2 `23G90` = `xnu-12377.121.6`（Darwin 25）
- ⇒ 上一轮标「待取证」的那格现在**证伪**：`12377.121.6` 不是 24B119 的内核，它属 Darwin 25
- ⇒ 我们的实际形态是**混合构建**（Darwin 25 内核源码 + Darwin 27 用户态），参考项目 `defixoff/hakios-onyx-27.2` 同样如此

**G-2 部分取证**：本机 27.2 系统卷（`system27-v10.sparse.img`，只读 strings）里出现 `air64_v29-apple-ios27.2.0`
（26.0 的 `v28` 仍在），Metal 编译器 `2023.922.4` ⇒ **T1 的 AIR 兼容性要在 v29 上复测**。

**A2 的两道新门槛**
1. 24B119 整包 11 GiB，CDN 实测 **250 KB/s**（本机 12 h 级）⇒ 由你自己下，链接+sha256 已给。
2. 24B119 系统卷是 **AEA 加密**（`…dmg.aea`），要先用 `aea.py`/`aea-key.py` 解密才能挂载。

**状态**：A1 完成；A2 阻塞在上述两点，未刷机、未改内核、未碰手机。

## 19. A2 素材侧打通：24B119 用户态解密挂载 + T1 在 AIR v29 复验（2026-12-31 晚）

**输入**：用户放入 `~/Downloads/iPhone18,3_27.2_24B119_Restore (1).ipsw`（13,070,375,798 B，真包）。

**做法（零自研密码学）**
1. `ipsw fw aea <dmg.aea> -k` 取存档密钥（HPKE RFC9180 解封装 + wkms-public 取私钥）
2. macOS 自带 `aea decrypt -i … -o … -key-value base64:…`
3. `hdiutil attach -readonly` 只读挂载

**结果**
- `SystemOS-24B119.dmg` 6,322,913,280 B → 挂载后 `SystemVersion = iPhone OS 27.2 / 24B119`（一手）
- `FileSystem-24B119.dmg` 10,561,257,472 B → 完整根（Applications/Developer/private/var/…），`Metal.framework 383.1.2`
- 24B119 的 DSC 里 AIR **只有 `air64_v29-apple-ios27.2.0`**（65 处，无 v28）；Metal 编译器 `2023.922`
- **T1 复验**：同一函数 `convert_rgb8_to_rgba8_texture`，26.6.2(v28) 与 24B119(v29) 都是 **896 B / 117 指令**，
  IR3 文本 186 行一致 ⇒ AIR 版本跳变不破坏 T1（限此函数）

**仍没做的**：把用户态做成可启动根（`inj26.sh` → `root26-darwin.sh` → `flashboot.apfs`/`root26-darwin.apfs`）、
内核采用混合构建、刷 `boot_b`、真机进桌面取 G-3。本轮**未刷机、未改内核**。

## 20. A2 第 1–2 步落地：24B119 的 31 个 arm64e 库 + root/flashboot APFS 镜像（2026-12-31 夜）

**目标**：不是「再取一次真值」，而是把 24B119 的用户态做成能启动的根。

**四个卡点（逐个解掉）**
1. `7z`（p7zip 17.05）读不了 APFS dmg → `brew install sevenzip`（26.07，`7zz`），同一 dmg 列出 523,860 条
2. Xcode 的 iPhoneOS26.2 SDK **没有** `PrivateFrameworks` → `-weak_framework CMPhoto` 链接失败；
   改用本机既有的叠加 SDK `hakios-onyx-27.2-build/sdk27`（对 Xcode SDK 的符号链接农场 + 自建 CMPhoto 桩）
3. `libhakios-brightness.dylib` 缺 `_MGCopyAnswer`/`_MGCopyAnswerWithError`/`_MGGetBoolAnswer`
   → 按参考项目自身惯例加 `-Wl,-undefined,dynamic_lookup`（真机 `/usr/lib/libMobileGestalt.dylib` 运行期绑定），
   补丁做成 `inj26-24b119.sh` 副本，不改上游文件
4. 挂载卷「忽略属主」（`stat` 全 501:20）→ `var.skel` 不能用挂载树反推，改用 `7zz l -slt` 清单 +
   `mkvarskel.py`，得 130 条（属主 0/64/501 真实）

**产物（`/Users/ht/WorkBuddy/refs/ios24b119/`）**
- `root26-darwin.apfs` 20,570,112 B = 5022 blocks；卷 `hakios`，files 110 / dirs 18
  `ls /` = bin etc fw LaunchDaemons lib sbin share var；`/fw` 40 个固件；`/lib` 有 31 个 dylib +
  `HakiosAudio.driver` + `HakiosMetal.bundle`；`/sbin/init` decmpfs 压缩 70,624 B 未压缩
  `cat /etc/motd` = **`Darwin with iOS 27.2 24B119 user space, HakiOS`**
- `flashboot.apfs` 4,194,304 B；卷 `Boot`：`/sbin/launchd` 34,632 B（stage0）+ 空挂载点 `/flash /dev /hakios`
- `jobs26` 589 个 plist（取自 24B119 自己的 plist，不是 26.6.2 的）
- 校验工具：`tools/apfs/build-tool.sh` 现编的 `apfs-tool`（内核 `apfs_lib` 的读路径），不是自写解析器

**未做**：系统镜像（`mkimage26.py`）、`boot_b` 打包与刷机、内核跟到 24B119、`HakiosMetal` 用 24B119 重编。
**未刷机、未改内核。**

## 21. A2 第 3 步：24B119 系统镜像（`--metal`，7.17 GiB）+ fastboot 稀疏包（2026-12-31 深夜）

**共享缓存先去 PAC**：`pacstrip cache $IOS/dyld-strip …`（82 个 CodeDirectory / 381,035 页哈希重算；
WebCore 的 FJCVTZS 139 处、MobileAssetDaemon 的 EOR3/XAR 等）。删 `.symbols/.atlas/.map` 省 1.5 GB。

**第一次打包装不下**：9,117,630,464 B（8.49 GiB）> `darwin-write.py` 的 `SYSTEM_END`=2,042,368 blocks
（7.79 GiB）。不是传输问题，是位置不够。

**第二次**：本地副本 `mkimage26-24b119.py` 加 `EXTRA_LEFT_OUT`（前缀表，命中不收但留 Info.plist），
砍 13 处与点屏无关的资源（MediaAnalysis/VisualLookUp/EmbeddingCore/VoiceServices/AppleDepth/CVNLP/
NanoUniverse/iWorkImport/TextToSpeechMauiSupport/GeoServices/TextRecognition/ExtensionKit/Assistant）：
7,694,745,600 B = 1,878,600 blocks（7.17 GiB），余量 163,768 blocks ≈ 640 MB。
151,759 文件 / 3,219 arm64e 被 pacstrip 改写 / 6,513 空 .lproj / LaunchDaemons 551。

**校验**：`apfs-tool info/ls/stat`；`/sbin/launchd` 是我们的 stage0、`launchd.darwin` 留档、
`HakiosMetal.bundle` 是指向 `/hakios/lib/` 的链接、`HakiosImageID` 每次构建新 UUID。

**稀疏包**：`make_sparse.py`（上一轮同一脚本）→ 7,669,749,880 B / 1,885 chunks / crc 223b51ba。

**风险登记**：FIPS 自检值仍是 23G90 的（`fips26.py` 说明里写着 24B119 要从首启日志取两行补）；
HakiosMetal 仍 26.6.2 二进制；App cryptex 未进镜像。**未刷机。**

## 22. A2 第 4 步：24B119 的 boot_b 打包 + 刷机 + 第一次起机（2026-12-31 晚）

**先定单变量**：手机上刷前跑的是参考线 `ref-onyx-27.2-drivers-v5-topodbg`，而参考线 v3/v4/v5 的日志都停在
`jumping to 8c35864a8` 之后——没有 `kernel returned`、没有 hung 报告、`IOSHLOG2` 全 0 ⇒ 参考内核早期挂死。
所以这轮不动内核：内核原样从真机验证过的 `out-v7-touch2/boot-ios-avb.img` 的 XNUP `kernel` 条目取出
（22,291,328 B，sha256 `19189a85…`，与 12-30 那份逐字一致），只把用户态换成 24B119
（`root26-darwin.apfs` 20,570,112 B / `flashboot.apfs` 4,194,304 B / `system27.2.apfs`），
内核要不要切 `xnu-13432` 继续挂在 `TARGET.md` G-5。

**loader 用 v8**：`loader-menu-mi8-v8-dt.bin`（3,635,848 B，`8d5cbf97…`）——它在 v7 基础上补了 24B119 的
`libimage4`/`cryptexd` 要的 4 个设备树属性（`crypto-hash-method=sha2-384`、`security-domain=1`、
空 `/chosen/manifest-properties`、CPU `cluster-type`）。

**打包**：`mkrecovery.py` 的 `--base` 必须是没 8 MiB 包的干净镜像，手上只有整包 64 MB 的
`boot-ios.img`，按 boot v4 头自算长度截成 `base-clean.img` 3,026,944 B（4096+align(3,013,928)+align(5)+align(4096)）。
产物 `boot_b-24b119-raw.img` 55,451,648 B（boot 3,031,040 / resident 4,194,304 / payload 42,862,056），
`mkavbfooter.py` 补 AVB（原厂 `boot_a` footer 里的 2,368 B vbmeta，rollback 1790812800，algorithm NONE）
→ `boot_b-24b119-avb.img` 100,663,296 B，sha256 `87e6921ccd3ae0402343711de04102e8752dabad2159d794a7200e1887367b70`。

**逐字段复核**（不只看大小）：IOSHBOOT 头 FNV、resident FNV（`2b2879da…`）、payload FNV、
payload 内 kernel/ramdisk/cmdline 三段 sha256 全部对上；cmdline 504 字符 + loader 前缀 82 B = 586 ≤ 607
（参考线 v1 就是 526+119=645 越界，`run.c` 直接不启动内核）。

**刷机**：`ios` 分区 = `/dev/block/sda35`，partition-size `0x3FFFFF9000`（256 GiB）。`fastboot flash ios`
稀疏包 10 包 / **189.390 s**；`fastboot flash boot_b` 96 MiB / **2.505 s**；`current-slot b`；`fastboot reboot`。
刷前把旧 `boot_b`（v5）整分区 dump 成 `boot_b-before-24b119.img`，sha256 `bc1554c1…`，回退直接 dd 回去。

**观测边界**：起机后 45/120/300 s 三次 USB 枚举都没有手机设备，`adb`/`fastboot` 均空。这**不能判成败**——
本轮 payload 没有 `--usb` 条目，双系统菜单期本来就不枚举 USB；内核黑屏时也不枚举。
**本轮没有屏幕/内核日志证据，S5-b 仍 🔴。** 下一步按证据分叉：菜单→点 iOS；黑屏→回 Android 读
`boot_b` 93 MiB 的 `IOSHLOG2`；进桌面→立刻取 `[NM-V2]`/`FENCE-DONE`，并注意 24B119 首启的 `cc_fips_test`
（`fips26.py` 的 STORED/COMPUTED 还是 23G90 的值）。

## 23. 2026-12-31 深夜：24B119 起机日志的两次对照（黑屏降级为 FIPS）

**做了什么**：把 A2 第 4 步的黑屏读完、定位、并给出两处处置。

1. **v8 loader 的 `cluster-type` 判死**：`ios-onyx-24b119-v1`（`loader-menu-mi8-v8-dt.bin`）日志只有
   `hakios: early exception esr=0x96000005 far=0x1a0 pc=0xfffffff007d6f4f0 x20=0xf200bffc x21=0x15`；
   反汇编 `_sleh_synchronous` 确认 `x22 = current_thread()`（`bl _current_thread` → `cbz` 分支），
   即异常入口自己踩空、内核一行输出都没有。参考线 v4 同位置 `esr=0x96000004 far=0x40000a55a00601
   pc=0xfffffff00758c698`，三方同向 ⇒ 共同改动就是 v8 新增的 4 个 DT 属性，其中只有 `cluster-type`
   被内核 `ml_topology_init` 真读，而 onyx 的 `small-cores=0x7f` 让 7 核全 `'E'`。
2. **换 v7 loader 复测（单变量）**：`boot_b-24b119-v2-avb.img`（sha256 `2ec164cf…`，label
   `ios-onyx-24b119-v2-loader-v7`），内核/root/系统卷/cmdline 全不动 → 151,065 B 内核日志、40 s+ 存活、
   launchd 起来、14 个 boot task、GPU `362/763/1025 MHz`、`MiniIOMobileFramebuffer 880x1912 on 1280x2772`、
   `novatek … touch is live`、`wcn6750` 射频拉起、`ornbtfw10.tlv` 下发、`SM8735 CamSS 980 ready`、
   `modem's state 0x6 READY HANDOVER`、`ramfs-flash commit 762`、`** Stackshot Succeeded **`。
3. **死因 = FIPS**：`fipspost_post_integrity: FAILED: -74`（`A9D4D65E…` vs `85E15D1B…`）→
   `FIPS_POST failed!` → `panic(cpu 0 caller 0xfffffff007d94670): cc_fips_test[13] exited`。
   内核侧 `bsd/kern/kern_exit.c:1868 proc_should_trigger_panic` 有 tunable `panic_on_crash_disabled`，
   但 launchd 的 `fips` boot task 是 `RequireSuccess`，盖住 panic 也过不去 ⇒ 必须修值。
4. **修值与重打包**：`PACSTRIP=…/pacstrip fips26.py <image-tree 的 com.apple.dyld> 85E15D1B… A9D4D65E…`
   → 唯一命中 `dyld_shared_cache_arm64e.21`（130,957,312 B），`stored HMAC replaced @0x3546ef8`、
   `7977 page hashes made again`，逐 4 KB 比对**只有 2 页变化**（`0x3546000` / `0x7cbe000`）；
   镜像里这 5.8 GB 缓存按 `-z` 压缩存，原始页搜不到，所以走重打 `mkapfs.py -z`（同参数），
   不做「稀疏包里改两页」的捷径。
5. **loader v9（二分用，未刷）**：`src/run.c` 去掉 `cluster-type`（只留 `small-core`），
   `LOADER_CFLAGS=-DPAYLOAD_BASE=0xA8000000ULL` → `loader.efi` 3,635,712 B / sha256 `f8d1254f…`；
   `mkpayload.py --menu 0f100000:101:8 --autoboot boot_b` → `loader-menu-mi9-dt3.bin` 3,635,848 B / `9c15d27c…`。

**认知修正**：此前参考文档说「24B119 的 `libimage4`/`cryptexd` 需要 `crypto-hash-method`/`security-domain`/
`manifest-properties` 否则启动即挂」——v2 完全没写这 3 条，24B119 的 launchd 照样跑到 `fips` 任务。
该说法在本机 24B119 上**未复现**，降级为未验证假设；loader v9 保留 3 条、只去 `cluster-type`，
正好用下一次起机把它证实或证伪。

**诚实边界**：v2 的 v7 loader 自带更长默认 cmdline（多 `ufs_write/vbat/cam=5/ssc=3/spk/voice_audio/
cpu_live/gpu8_*/touch_spi/fb_pcc`），所以「只差 4 个 DT 属性」还没压到纯单变量；`system27.2-fips.apfs`
重打完成后仍需一次 `flash ios` + 起机才能判 FIPS 是否真是唯一拦路石。桌面未到，**S5-b 仍 🔴**。

6. **重打与「7 块原地补丁」**：`mkapfs.py -z System=image-tree` 重打得到 `system27.2-fips.apfs`
   7,694,745,600 B（与旧镜像字节数相同，1,878,600 blocks / 256 free，sha256 `8aabcb83…`）。
   逐 4 KB 比对：**新旧只差 7 块**（`0x0`/`0x2000`/`0x1646000`/`0x7d154000`/`0x7d155000`/`0x7d159000`/`0x7ee84000`）。
   据此不走 189 s 的 `flash ios`，改块级原地补丁：先读手机 `by-name/ios` 那 7 块与本地旧镜像比对（7/7 一致
   ⇒ 手机就是这份镜像），`dd bs=4096 count=1 seek=N conv=fsync` 写入 28 KB，读回 7/7 与新镜像一致，
   另抽 4 块随机偏移也一致 ⇒ 手机 `ios` 分区现逐块等于 `system27.2-fips.apfs`，`boot_b` 一字未动。

证据：`evidence/A2-24B119/boot-log-v2.md`。


7. **v3（v9 loader）写入后的 ABL 失败与回滚**：`boot_b-24b119-v3-avb.img`（`30ba8b2c…`）用 root `dd`
   直写 `boot_b`（`sde47`，100,663,296 B，整分区读回 sha 一致）→ 手机重启 → 屏上
   `Failed to Find an Operating System!`，菜单与 Android 均进不去。ABL 报错 ⇒ 与内核/系统卷/FIPS 无关。
   三个 boot_b 镜像过 `checkrecovery.py` 全部通过（`IOSHBOOT` v1 头、header/resident/payload FNV ok、`XNUP`），
   `AVBf` 同在 `0x5ffffc0` 距尾 0 字节，布局一致 ⇒ 镜像无结构硬伤。回滚：`fastboot set_active a` →
   `fastboot flash boot_b boot_b-before-24b119.img`（参考线 v5，`bc1554c1…`）→ 手机重启，用户确认回到 Android。
   嫌疑两侧未分离：(a) v9 loader 本体（本轮改 `src/run.c` 去 `cluster-type` 后重编，`build.sh` 会重生成
   `platforms.h` 等）；(b) `dd` 写入路径（v1/v2 都是 `fastboot flash`）。下次纪律：**引导分区一律走 fastboot，
   换 loader 先用已知可用镜像做基线、单变量**。ios 分区仍是 7 块 FIPS 补丁版、**尚未被任何一次起机验证**。

证据：`evidence/A2-24B119/boot-b-v3-attempt-and-rollback.md`。
