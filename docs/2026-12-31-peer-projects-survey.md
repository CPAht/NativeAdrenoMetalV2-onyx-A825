# 2026-12-31 同类项目外部调研（A8xx 原生 Metal / AIR→IR3 / 同机型 onyx）

> 目的：用户要求「去 GitHub 上找同类做得比较好的项目，学习借鉴，写清差距」。
> 方法：GitHub API 列出仓库树与文件体积、抓取关键源文件与文档正文逐条比对；**全部为外部证据阅读，未 clone、未编译、未逐字节对拍**，因此本文只给「可借什么、怎么借、需要验证什么」，不给「已验证等价」的结论。
> 本仓库状态基线：`main = e73d55d`（T2.7 归档完成）。

---

## 1. 一句话结论

**有三条真正可借的东西，其余都要打折：**

1. **Mesa 主线已有 A825（`0xffff44030000`）与其 gen8 IR3 后端** —— 我们 T1 的「pin Mesa `85fda3b` 没有 gen8 IR3」不是「Mesa 没有」，而是「pin 太老」。`Snapintosh/air2ir3` 已经证明：把 Mesa pin 到 `bbeb2dca` + 5 个构建补丁，就能**只编 NIR + ir3（不编任何 GL/Vulkan 驱动）**，把 a8xx 的 AIR 编成 ir3。这是本仓 T1 最直接的解法。
2. **`Snapintosh/SnapMetal`（AdrenoMetal.bundle）是一个已跑通的 a8xx Metal → PM4 命令流实现**，它的 blit 就是我们 T2.6 的 A2D 路数（`GRAS_A2D_SRC/DEST`、`RB_A2D_BLT_CNTL`、`SP_A2D_OUTPUT_INFO` 的 `10_10_10_2 → 16_16_16_16_FLOAT` remap 完全同构），而且**在 LRZ 关闭、深度附件限制、resolve 拒绝的收窄范围内发布**——这给「LRZ 启用路径可以后置、先把无 LRZ 全 pass 跑通」提供了同类项目的工程先例。
3. **`Snapintosh/air2ir3` 的 `BINDING-ABI.md` §5「命令流构建者清单」正好填我们的「描述符 → PM4 状态」缺口**：它把每个 Metal 资源落到哪个 `T#`/`S#`/UBO/驱动表、以及 per-pipeline / per-draw 要写哪些寄存器逐项列清；配套 `src/a8xx_sampler.c` 是 A8XX `TEX_SAMP` 构造器（可与我们 T2.1 的 sampler 打包交叉核对）。

---

## 2. Mesa 主线的 A825 真值（可直接核对）

`mesa/main src/freedreno/common/freedreno_devices.py`（本次实测抓取）：

```
GPUId(chip_id=0xffff44030000, name="Adreno (TM) 825")
  props: a7xx_base, a7xx_gen3, a8xx_base, a8xx_gen1, a8xx_vpc_cache_med
  gmem_size=2432*1024, num_ccu=4, num_slices=2,
  tile_align_w=64, tile_align_h=32, num_vsc_pipes=32,
  cs_shared_mem_size=32*1024, wave_granularity=2, fibers_per_sp=64*2*32, max_waves=32?  (A825 条目未设)
```

与我们已固化的 FD825 真值一致：GMEM `2432 KiB`（`0x260000`）、4 CCU、2 slice、32 VSC pipe。差异与注意点：

- 主线条目 chip_id 是 **`0xffff44030000`**（带 UL 前缀的 drm-shim 形式）；我们内核/真机侧是 `0x44030000`（T0 现场 `chipid` 即此）。Mesa 里两者都认（A829/A830 均为双条目），不用改。
- `a8xx_vpc_cache_med` → 与我们在 T2.5b 用 oracle 现算的 VPC 尺寸同源，可当作独立复核。
- `a8xx_gen1`：`reg_size_vec4=96`、`sysmem_per_ccu_depth_cache_size=192 KiB?`（`gen2` 才是 192 KiB，`gen1` 是 256 KiB）——**A825 走 gen1**，我们 `RB_CCU_CACHE_CNTL=0x00180118` 的推导需按 gen1 再核一遍（本次未做）。

Mesa main **没有** A825 之外的 jailbreak：`0x44030020`（SM8735 2-slice 变体）只有我们本地树加过，主线没有 → 上机若报 `0x44030020`，仍要保留本地补丁。

---

## 3. `Snapintosh` 栈解剖（a8xx 原生 Metal 最完整的公开实现，1,419★）

四个仓库，全部 2026-10-25 冻结：

| 仓库 | 角色 | 规模 |
|---|---|---|
| `Snapintosh/Snapintosh` | EL2 monitor + 工具 + `compat/` IB 层 + A8XX 寄存器头 | 1,437 文件 |
| `Snapintosh/SnapMetal` | **AdrenoMetal.bundle**：Metal 驱动插件（PM4 命令流） | 109 文件 |
| `Snapintosh/SnapAdreno` | AdrenoX2 IOGPU + AdrenoDisplay kext | 49 文件 |
| `Snapintosh/air2ir3` | **AIR → NIR → ir3 编译器 kit** + 差分测试基建 | 1,599 文件 |

目标芯片：Adreno X2-90，`chip_id 0x44070041`（同 a8xx 家族，不是 825）。

### 3.1 可直接借的四件事

**(a) 只编 NIR+ir3 的 Mesa 构建法**（`air2ir3/patches/0000-*.patch` + `tools/mesa-setup.sh` + `tools/mesa-options.txt`）

- 做法：`src/compiler/nir/meson.build` 里把 `with_nir_headers_only` 强制 `false`；`src/freedreno/ir3/meson.build` 里**去掉 bison/flex 的 `ir3_parser`/`ir3_lexer` custom_target**，换成手写 `ir3_parse_stub.c` + `ir3_parser.h`。这样 macOS 自带 bison 2.3 也能编，且不需要任何 GL/Vulkan 驱动。
- 对我们：T1 现在靠两棵树（`hakios-onyx-27.2-build` 的 `src/compiler/air` + `ios-onyx-build` 的 FD825 Mesa）拼；改用单棵 Mesa 主线 + 这 4 个补丁，可以把「AIR 前端 + ir3 后端」压到一棵树、一条命令，并彻底摆脱 `air_to_nir_cabi.h:17` 那句「pin 内无 gen8 IR3」的自注。

**(b) `AdrenoA8xxRegs.h`：562 KB / 8,763 行的 A8XX 寄存器与字段库**（`Snapintosh/Snapintosh/gpu/adreno-kext/include/`）

- 每个寄存器带 `__SHIFT/__WIDTH/__MASK` 与 `__xxx(v)` 打包宏，含 `A8XX_REG_GRAS_A2D_BLT_CNTL 0x08500`、`A8XX_E_CP_COND_REG_EXEC 0x47`、`A8XX_E_CP_BLIT 0x2c` 等。
- 对我们：**这是 Mesa 之外的第二套独立 A8XX 寄存器真值**。我们目前所有 pack 宏来自 pin 的 `adreno_pm4.xml` 生成头；用这套头可以对 `resolve_sysmem`（A2D）、`CP_COND_REG_EXEC`、`RB_*`/`GRAS_*` 全部做**逐字段交叉核对**，这正是「主机对拍」缺的第二来源。

**(c) IB 层：`compat/adreno-ib-command/{validate,stage_relocate,submit}.c` + `adreno-resource-list.c`**（`Snapintosh/Snapintosh/compat/`）

- 这是「发射之后」的部分：IB 校验、patchpoint 重定位（stage relocate）、提交、**资源列表**。
- 对我们：对应三个现存缺口——① 我们只发不校验（无 validator）；② `vsc_state` 的 patchpoint 只发占位 dword，没有重定位器；③ LRZ 的 `CP_RESOURCE_LIST` 完全没有。**这三块可以直接借结构，不必自己发明。**

**(d) `SnapMetal/AdrenoDrawCommands/*`：整 pass 的命令流**

- `CommandStream.m`：`cs_pkt7/cs_raw/cs_reg32/cs_crb/cs_ncrb/cs_event/cs_wfi/cs_marker/cs_thread_br/cs_reloc/cs_use`，配 `REG32/AF/AFS` 打包宏，并对每个寄存器做 `_Static_assert(A8XX_REG_*__BIT_SIZE==32|64)`。
- `RenderPass.m`：`RM6_DIRECT_RENDER` marker、`RB_RESOLVE_CNTL_1/2/3`、`RB_RESOLVE_WINDOW_OFFSET`、`GRAS_SC_BIN_CNTL`（`FORCE_BI_DIR_LRZ_DISABLE` + `LRZ_FEEDBACK_EARLY_Z_LATE_Z`）、`RB_CNTL`（同 LRZ feedback）、`GRAS_LRZ_CB_CNTL=0`、`GRAS_LRZ_MRT_BUFFER_INFO_0`、`RB_RESOLVE_GMEM_BUFFER_INFO`、`emit_lrz_off()`、`cs_event(LRZ_CACHE_FLUSH)`。
- `Blit.m`：A2D blit（与 T2.6 `resolve_sysmem_emit_a825` 同构）。
- `AdrenoResources.m`（48 KB）、`AdrenoCommandBuffer.m`（44 KB）：资源/命令缓冲的完整生命周期。
- **工程口径**：`AdrenoDrawRefuse(...)` 显式拒绝（如「深度/模板附件必须 level/slice 0、未 resolve、store 或 discard」），不做静默降级；`perf/ibstats.py`、`perf/replay-validator.py`、`perf/costmodel.py` 是 IB 统计/回放校验/成本模型——**我们的 `run_cpp_tests.py` 只有 PASS 行，没有 IB 体积/包型统计**，这块可借。

### 3.2 `air2ir3` 的三份文档（比代码更值钱）

| 文档 | 内容 | 对我们的用处 |
|---|---|---|
| `BINDING-ABI.md`（26 KB） | 资源 → `UBO n` / 驱动表 / `T#`/`S#` / API sampler / constexpr sampler / framebuffer fetch；**§5 命令流构建者清单（per pipeline、per draw）** | 直接填「描述符 → PM4 状态」与「MRT/格式状态」缺口 |
| `FORMATS.md` | Adreno 无对应格式的 XR/打包 YCbCr，及**在 shader 里 lowering** 的做法 | 我们在 T2.6 处理 `10_10_10_2 → 16_16_16_16_FLOAT` 只在 SP 侧 remap；他们的思路是 shader lowering，可作旁路 |
| `COVERAGE.md` | 32,125/32,136 WindowServer shader 编译通过，11 个按设计拒绝；函数常量未知就拒绝，不猜 | 与我们「诚实边界 + 不伪报 PASS」同一方法论，且给出「拒绝率」这种可验收指标 |
| `tests/`：`regress.py`、`fcrand/fcv4/fcv5/fc6`、`corpus_compile.c`、`vtools/reflcmp.py`、`nirexec.cpp`、`spvnir.cpp`、`nirdiff.cpp` | 差分测试：NIR 在 llvmpipe 跑结果 vs Metal；SPIR-V 前端与 AIR 前端结果互差 | 我们 T3 之后的「AIR 编译正确性」验收可以直接照这套（我们现在只有「编出 117/516 指令」这种计数，没有正确性对拍） |

---

## 4. Turnip 侧的 A8xx 真值（只借常量与开关，不借路线）

- `whitebelyash/mesa-unified`（`turnip/gen8`，53★）是 A8xx Turnip 的事实标准栈；`The412Banner/Banners-Turnip` 把它按 Mesa main 每提交重建，并把补丁清单写在 release 里：
  - `a825_entry.py`：A825 条目（**whitebelyash 的 enable + DVD 的 cache 设置与 offsets**），Mesa 有自己条目后即让位（Mesa MR 46716 / Artem Peshkov）。
  - `a8xx_shared_mem.py`：`cs_shared_mem_size` 32 → 64 KiB（A830 上 >32 KiB 的 CTS 会挂）。
  - `a8xx_no_double_threadsize.py`：保持 `supports_double_threadsize = False`（DVD 的「update a8xx family configs」打开后 A830 的 subgroup 数学出错）。
  - `disable_gmem` 属性 + `tu_cmd_buffer.cc` 里 A810 走 sysmem 的检查；`TU_DEBUG=sysmem` / `deck_emu` / `nocb` / `nolrz`。
- 对我们：
  1. **A825 的 offsets/cache 设置可以拿来交叉核对**我们在 T2.5b 由 oracle 现算的 `RB_CCU_CACHE_CNTL=0x00180118`、VPC attr CRB 9 对、`0x118000/0x18000/0x1c8000/0x198000/0x248000`。
  2. `cs_shared_mem_size`、`supports_double_threadsize` 是 **IR3 侧输入**，会直接影响我们 T1/T3 的编译结果——如果 onyx 的 A825 也应该 32 KiB，就别跟着 DVD 的「family configs」走。
  3. `TU_DEBUG=nolrz`（`DiskDVD/TurniptoolsA8XX` 明确写 A8xx 用它）—— 与 SnapMetal 的 `emit_lrz_off` 相互印证：**A8xx 上 LRZ 是不稳的，先关**。

---

## 5. 同路线/邻近路线的对照（决定「不借什么」）

| 项目 | 是什么 | 裁决 |
|---|---|---|
| `ry-diffusion/Chlorophyll`（6★，**已归档 2026-11-26**） | Bergamota 的 Metal 驱动：AIR→NIR→ir3 + Metal API over freedreno Gallium（A630） | ❌ 不借代码（A6xx + 已退役），但它的 AIR 前端来源与我们的同源（「OOSEX GANG / redwood contributors 的 hackios userland」）——**证明我们这条 AIR 前端不是孤例** |
| `ry-diffusion/Crimson`（Chlorophyll 的继任） | 转成 metal2vulkan + Turnip on iOS 26 | ❌ 弃用路线（与我们「零 Vulkan 原生」相反），仅作「iOS 26 CoreAnimation 能跑」的旁证 |
| `tiann/iDroid`（metal2vulkan，Adreno 840 实测） | iOS 画到 Android GPU 上（Vulkan 转译） | ❌ 弃用路线；但其「feature floor + 小 floor 回退」的判定表可借作 T3 能力协商思路 |
| `AristraHane/AetherMetal`（4★） | 「Native Metal 4 driver on Turnip」，光追/mesh/tile 着色器 | ⚠️ 建立在 Turnip 上 → 与我们「不用 Vulkan」冲突；只看它的 Metal 4 特性分层 |
| `UniXNU/NativeMetal`（50★，2026-12-29 仍在动） | A740 原生栈（我们的上游） | ❌ 仍是 A740（近 5 个提交全是 `pm4-a740` barrier/order 修复），无 a8xx → 我们 fork 的必要性成立 |
| `TongHuaQWQ/UniXNU-uke-macOS`（33★） | 小米平板 7（SM7675 / Adreno 732）原生 macOS | ⚠️ A7xx，常量不可抄；可看它的「设备包 + 验收」组织法 |
| `deanu/NativeMetal-A830`、`chashaochang/NativeMetal-Adreno830` | A830 原生 userland | ⚠️ 已知：chashaochang 是 22 文件 Mesa gen8 IR3 补丁 + Stage-3 `FAULTS_AFTER=0`；A830 ≠ A825（6 CCU / 3 slice / 12 MB GMEM），只借方法 |

---

## 6. 同机型（onyx）侧的两个新发现（与 GPU 无关，但对主线一有用）

| 仓库 | 内容 | 价值 |
|---|---|---|
| `3h1xy/hakios-device-onyx`（0★，2026-12-27） | HakiOS / ios-hyper 的 **onyx 设备包**：`board.dts`、`soc.dtsi`、`notes/uboot-ufs/{sm8735-xiaomi-onyx.dts, hakios-onyx.env, ufs-qcom.c}`、CI check | 板级事实（UFS/DTS）与我们同机型，可交叉核对；`ufs-qcom.c` 与「iOS 侧磁盘枚举」直接相关 |
| `mkygraphics-dev/ONYXIOS_POCO_F7`（0★，2026-10-22） | POCO F7 的 HackiOS XNU 移植：**per-phone profile** 思路（`common/devices/onyx.conf` / `onyx.platform.c`）+ `redwood_*` 驱动族（含 `redwood_ufshc.c` 51 KB、`redwood_adreno.c` 188 KB）、`onyx.patch`(96 KB)、`xnu/redwood.patch`(125 KB) | ① 「地址从 per-phone profile 读」正是我们想要的设备抽象；② `redwood_ufshc.c` 可对照我们 `disk1s1/s2` 枚举与挂载失败；③ `redwood_adreno.c` 可与 `source/kernel-gpu` 的 adreno8 对照 |

> 说明：两者都是 0★ 小仓，**未经任何验证**，只能当「另一种写法/另一份地址表」看待，不能当正确性依据。

---

## 7. 采纳清单（按性价比排序，均需验证）

| 优先级 | 动作 | 依据 | 验证方式 |
|---|---|---|---|
| P0 | 把 Mesa pin 从 `85fda3b` 提到带 A825 的主线（≥ `bbeb2dca` 级别），采用 air2ir3 的「只编 nir+ir3」4 补丁 | `air2ir3/patches` + `tools/mesa-setup.sh` | 编出 `libair`+`libfreedreno_ir3`，对同一 AIR 出 IR3 与现 T1 结果逐字节比 |
| P0 | 用 `AdrenoA8xxRegs.h` 对 T2 全部 pack 做第二来源交叉核对 | §3.1(b) | 写脚本对 `pm4_a825_hw.h` 的每个字段比 `__SHIFT/__WIDTH` |
| P1 | 抄 IB validator + patchpoint 重定位 + 资源列表骨架 | `compat/adreno-ib-command/*` | 对现有 golden IB 跑 validate，预期 0 报错；再注入 1 dword 破坏预期报错 |
| P1 | 抄 `BINDING-ABI.md` §5 的「per pipeline / per draw 寄存器清单」成一张对照表，接 MRT/描述符 → PM4 | §3.2 | 表项逐条映射到现有 emitter 入口，缺项登记为 GAP |
| P2 | 加 IB 统计（包型、dword 分布、每 pass 体积）进 `run_cpp_tests.py` | `SnapMetal/perf/ibstats.py` | 对 7 个 FD825 用例出基线数字 |
| P2 | 明确「LRZ 后置」决策，先把无 LRZ 全 pass 跑通 | SnapMetal `emit_lrz_off` + `TU_DEBUG=nolrz` 实践 | 在 `docs/GAP-ANALYSIS.md` 记录该决策与代价 |
| P3 | A825 的 CCU/VPC offset 与 `a825_entry.py`/`gen1` 属性再核一遍 | §2、§4 | 单项比对，差异写清 |

---

## 8. 诚实边界

- 本文全部来自**外部仓库的源码/文档阅读**（GitHub API 树 + raw 文件正文）：未 clone、未编译、未运行它们的测试，也未与我们的 golden 做逐字节对拍。文中所有「同构/一致」都是**结构层面**的判断。
- `Snapintosh` 目标是 Adreno X2-90（`0x44070041`），**不是 A825**；其寄存器头是 A8XX 家族级，字段名与位宽可借，具体默认值不可照抄。
- Mesa 主线 A825 条目本次只读了 `freedreno_devices.py`；`gmem_size`/CCU/slice/VPC 与我们 T2 常量「看起来一致」，但没跑过 Mesa 的 `fd6_calc_gmem_cache_offsets` 现算对比（T2.5b 的 oracle 是对 pin 版本算的）。
- 同机型两个 0★ 仓库未验证；它们的地址表与驱动代码不能当正确性依据。
- 本步（T2.7）与本文都不含任何真机证据：主机对拍通过 ≠ 真机跑通。
