# T2.12 — 描述符 → PM4 状态对照表（A825 / SM8735 / `0x44030000`）

2026-12-31。T2.1 把 64 字节 bindless 描述符打到正确比特，但**描述符本身不会被硬件看到**：它必须
先被"声明在哪"（bindless base）、"哪个 stage 用不用"（`SP_<stage>_CONFIG`）、"哪一段什么时候搬进常量
文件"（`CP_LOAD_STATE6` + `SS6_BINDLESS`）这三层 PM4 状态包起来。本轮把这三层落地成
`desc_state_a825`，并产出这张对照表：**每一条 A825 图形/计算状态项，要么指向本仓已有发射入口，要么
登记为 GAP，不许"两不靠"**。

全部转写自 pinned Mesa `85fda3b36405`：
`tu_cmd_buffer.cc:4684-4760`（`tu6_emit_descriptor_sets`）、`tu_cmd_buffer.cc:382-393`
（`BINDLESS_DESCRIPTOR_INVALIDATE`）、`tu_pipeline.cc:40-55`（`emit_load_state`）、
`tu_pipeline.cc:344-355`（`sp_xs_config`）、`a6xx.xml:4217-4340,4850-4950`（寄存器与三代变体）。

## 1. 为什么非做不可

T2.1 的描述符是"内容正确但位置未知"的字节块。Turnip 里把它送到 SP 的是四条独立路径，任何一条缺
失都表现为**同样的症状**：shader 读到全零描述符 → 纹理黑、SSBO 越界读到 0、采样返回 0。四条里
前三条是 per-cmdbuf 一次性状态，第四条是 per-draw 的常量文件搬运：

1. `SP_GFX_BINDLESS_BASE[i]` / `SP_CS_BINDLESS_BASE[i]`（64 位，2 dword，表基址 + 描述符尺寸）；
2. `SP_GFX_BINDLESS_INVALIDATE` / `SP_CS_BINDLESS_INVALIDATE`（A8XX 上这是**唯一**的失效手段）；
3. `SP_UPDATE_CNTL`（告诉 SP 哪些 stage 的常量文件需要重读）；
4. `CP_LOAD_STATE6*` + `SS6_BINDLESS`（把 set 里某段描述符搬进某个 stage 的常量文件槽）。

## 2. 对照表（per-pipeline / per-draw 状态项 → 本仓入口）

| # | 状态项 | 值来源 | Mesa 出处 | 本仓入口 | 状态 |
|---|---|---|---|---|---|
| 1 | `SP_GFX_BINDLESS_BASE[set]`（0xab0a+2·set，64 位） | 描述符表 VA + `DESC_SIZE=64B` | `tu_cmd_buffer.cc:4812`、`a6xx.xml:4321` | `emit_a825_bindless_base`（`Gfx`） | ✅ 本轮 |
| 2 | `SP_CS_BINDLESS_BASE[set]`（0xa9e8+2·set，64 位） | 同上 | `a6xx.xml:4223` | `emit_a825_bindless_base`（`Cs`） | ✅ 本轮 |
| 3 | `SP_GFX_BINDLESS_INVALIDATE`（0xab08） | 常量 1 | `tu_cmd_buffer.cc:386-393` | `emit_a825_bindless_invalidate` | ✅ 本轮 |
| 4 | `SP_CS_BINDLESS_INVALIDATE`（0xa9c0） | 常量 1 | 同上 | 同上 | ✅ 本轮 |
| 5 | `SP_UPDATE_CNTL`（0xab1f，A8XX 只有 VS..CS_STATE 六位） | stage 掩码 | `tu_cmd_buffer.cc:4751-4754`、`a6xx.xml:4932` | `emit_a825_sp_update_cntl` | ✅ 本轮（拒 bindless 位） |
| 6 | `SP_VS/HS/DS/GS/PS/CS_CONFIG`（0xa823/0xa83b/0xa863/0xa894/0xab04/0xa9bb） | `BINDLESS_TEX/SAMP/UAV/UBO` + `ENABLED` + `NTEX/NSAMP/NUAV` | `tu_pipeline.cc:344-355` | `emit_a825_stage_config` | ✅ 本轮 |
| 7 | `CP_LOAD_STATE6{,_FRAG,_GEOM}` + `SS6_BINDLESS`（4 dword） | `base << 28 \| offset`，`NUM_UNIT=min(count,1023)` | `tu_pipeline.cc:40-55,130-200` | `emit_a825_load_state_bindless` | ✅ 本轮 |
| 8 | 描述符内容本身（26 tex / 5 buf / 8 sampler 布局、UBWC5） | Vulkan 描述符 | `TU_DEBUG`… | `descriptors_a825`、`ubwc_a825` | ✅ T2.1 |
| 9 | sampler / sampled image 的预取分支（`tu_pipeline.cc` 另一支） | — | `tu_pipeline.cc:130-200` | — | ⚠️ GAP（未细读，未建模） |
| 10 | `SP_PS_INITIAL_TEX_LOAD_CMD_BINDLESS`（A6XX 0x10000000 / A7XX 0x02000000） | — | `tu_pipeline.cc` | — | ⚠️ GAP |
| 11 | `HLSQ_*_BINDLESS_BASE`（仅 A6XX 需要） | — | `tu_cmd_buffer.cc` | 不适用 | ➖ A8XX 无此路径 |
| 12 | inline uniform / input attachment / mutable 描述符 | — | `tu_pipeline.cc:156-200` 不预取 | 不适用 | ➖ Mesa 明确不发包 |
| 13 | `CP_RESOURCE_LIST`（BV/BR 资源声明） | — | `tu_cmd_buffer.cc` | `resource_list_emit_a825` | ✅ T2.9 |
| 14 | LRZ 状态（`GRAS_LRZ_*`） | — | `tu_lrz.cc` | `lrz_emit_a825` | ✅ T2.10 |
| 15 | 描述符池 / set 生命周期（host 侧） | VkDescriptorPool | — | — | ➖ 属 T3 设备层，不在 PM4 发射范围 |

## 3. 两个必须写死的认知修正

**① A8XX 的 `SP_UPDATE_CNTL` 没有 bindless 字段。** Mesa 的 pack 助手是**跨代 union**：A6XX 有
`low=9 high=13` / `low=14 high=18`，A7XX 有 `low=9 high=16` / `low=17 high=24`，而 A8XX 变体
（offset `0xab1f`）只有 `VS/HS/DS/GS/FS/CS_STATE`。所以 `tu_cmd_buffer.cc:4751` 那条**没有
`CHIP < A8XX` 守卫**的 `SP_UPDATE_CNTL(CHIP, .cs_bindless=…, .gfx_bindless=…)` 在 A8XX 上两个字段被
静默丢弃——照抄 A7XX 会把保留位写进 `0xab1f`。本仓的处理是**拒绝**：`emit_a825_sp_update_cntl` 对
`state_bits & ~0x3f` 返回 `InvalidArgument`，而不是像 pack 助手那样悄悄截掉。失效语义改走独立的
`SP_*_BINDLESS_INVALIDATE`（Mesa 在 `tu_cmd_buffer.cc:386-392` 的 `CHIP < A8XX` 分支外就是这么做的）。

**② `sp_xs_config` 把 `num_samp` 同时写进 `NTEX` 和 `NSAMP`。** 这不是转写笔误：走 bindless 采样时
"非 bindless 纹理槽数"没有意义，Mesa 就拿 sampler 数喂它。本仓逐位复刻，并在测试里用
`(v>>9)&0x7f == (v>>17)&0xf == num_samp` 断言钉死，防止后来"顺手修正"把它改坏。

## 4. 接口与长度

| 入口 | dword | 说明 |
|---|---|---|
| `emit_a825_bindless_base` | 3 | pkt4 头 + 64 位值（`(iova & ~3) \| 3`） |
| `emit_a825_bindless_invalidate` | 2 | pkt4 头 + 1 |
| `emit_a825_sp_update_cntl` | 2 | pkt4 头 + 掩码（只允许 bit0..5） |
| `emit_a825_stage_config` | 2 | pkt4 头 + CONFIG |
| `emit_a825_load_state_bindless` | 4 | pkt7 头 + 3 payload（NUM_UNIT 10 位） |

纯查询函数（不发射）：`a825_bindless_base_reg`、`a825_bindless_base_value`、
`a825_sp_update_cntl_reg/value`、`a825_stage_config_reg/value`、`a825_load_state_num_unit`、
`a825_load_state_src`——对照表里的每个字段都能单独验，不必先发一条流。

拒绝矩阵（全部零写入）：`set_index ≥ 8`、`iova == 0`、`iova` 非 64 字节对齐、`SP_UPDATE_CNTL` 带
bindless 位或 bit6、`num_samp > 0x7f`、`num_uav > 0x7f`、`base_set ≥ 8`、`count == 0`、
`offset_dwords` 非 4 dword 对齐（`EXT_SRC_ADDR` 把低 2 位吃掉，非对齐只能拒绝不能四舍五入）、
五个入口的 `NoOpenSegment`。

**本地安全边界（不是 Mesa 语义，已在头文件里分开标注）**：`iova` 必须 64 字节对齐。`DESC_SIZE`
就住在 bit1:0，一个非 64 字节对齐的表基址会让"描述符字节"和"尺寸字段"互相踩。

## 5. 验证

- 单测 **170 项断言**（ASan+UBSan、`-Werror`）：11 个 golden 用例逐 dword、`ib_validate` 互验、
  6 个 stage CONFIG 寄存器号、`NTEX==NSAMP==num_samp` 不变量、NUM_UNIT 4 档钳位、低位被尺寸字段
  替换、拒绝矩阵、`NoOpenSegment`、容量（`max_dwords_per_ib=8u` 的不可切段 pass 里第三个 base 包
  `OutOfCapacity` 且流不变）。
- oracle：`evidence/T2-desc-state/desc_state_oracle.cpp`，**用仓库 pinned 的 Mesa 生成头**
  （`a6xx.xml.h` 的 `A7XX_*_BINDLESS_BASE_DESCRIPTOR_DESC_SIZE/_ADDR` 字段宏、`A8XX_SP_UPDATE_CNTL_*`
  位常量、`A6XX_SP_VS_CONFIG_*`、`CP_LOAD_STATE6_0_*`）+ `pm4_pkt4_hdr`/`pm4_pkt7_hdr` 重算，
  产出 `desc-state-golden.txt`，测试里嵌的就是这份输出。
- 变异 **30/30 killable KILLED** + **2 个等价变异经证明等价**（`mutation-desc-state.log`）。
- `run_cpp_tests.py` 门控接入；全套 exit 0（`evidence/T2-desc-state/run_cpp_tests.log`）。
- 顺带把 T2.11 的双解析器基线扩到 **143 用例 0 mismatch**（2049→2084 dword、532→545 包），因为
  `ib_stats_baseline.py` 会自动扫 `evidence/**/*golden*.txt`，新 golden 直接进了覆盖面。

## 6. 变异逼出来的两件事

首轮 32 个变异有 2 个 SURVIVED，两个都不是测试缺口，而是**真等价**——所以本轮的做法是把它们从
"killable" 里拿出来，单独跑一遍并断言"变异体输出与原版逐字节相同"，写进日志当证据：

- `E01 (iova & ~3) | 3` vs `iova | 3`：`DESC_SIZE` 恰好是 `3`，掩码后 OR 3 与直接 OR 3 恒等。源码里
  保留掩码是因为**ISA 就是这么定义的**，不是因为它可观测。
- `E02` `CP_LOAD_STATE6` 64 位源操作数的高 32 位：`offset | (base << 28)`，`offset < 2^32`、
  `base ≤ 7`，取值上限 `0x7fffffffc`，高半字结构性恒零。字段在 ISA 里是 64 位，本仓照实现，但
  任何合法输入都测不出差别。

另外两处是小坑：`A7XX_SP_GFX_BINDLESS_BASE_DESCRIPTOR(_i, …)` 在 pinned pack 头里展开成**逗号表达式**
（只能在 `fd_reg_pair x[] = {MACRO(...)}` 里用，不能赋给单个变量），所以 oracle 改用
`..._DESC_SIZE()/_ADDR()` 两个字段宏自己拼 64 位值；`A8XX_SP_UPDATE_CNTL` 的 pack 函数在 pinned
reggen 模板里**没有生成**（只有宏引用），oracle 直接用 `A8XX_SP_UPDATE_CNTL_VS_STATE` 等位常量。

## 7. 诚实边界

- **只复现发射，不复现决策**：`tu6_emit_descriptor_sets` 里"哪些 set 已绑定、动态偏移落在哪个
  reserved set、set 内容的写入时机"全部由调用方负责；本仓不持有描述符池。
- **描述符内容与位置的连接没有端到端验证**：`descriptors_a825` 产出的 64 字节块与这里算出的表
  基址从未在同一条流里被硬件读过——没有 cffdump、没有真机回读，`ib_validate` 只证明包结构合法。
- **`SP_*_CONFIG` 的 `N*` 上限只按字段宽度拒**：`NTEX` 7 位 / `NSAMP` 5 位 / `NUAV` 7 位来自
  xml 字段宽度，与硬件实际容量（A8XX 的 sampler/UAV 上限）无关，后者是 T4 真机标定的事。
- **sampler / sampled image 预取分支未建模**（对照表 #9/#10）：`tu_pipeline.cc` 那一支走的是
  `CP_LOAD_STATE6` 的 `SB6_*_TEX` 与非 bindless 源，和本轮的 `SB6_*_SHADER/UAV` 不是同一条路；
  在补齐前，**只有 UAV/SSBO/storage image/AS 类描述符能端到端发射**。
- **`SS6_INDIRECT` / `SS6_UBO` 未建模**：本仓只发 `SS6_BINDLESS`（`count*mul` 的 `mul` 也未参与，
  只按调用方给的 `count` 计）。

## 8. 下一步

1. **T2.13**：sampler / sampled image 的预取分支（对照表 #9/#10），把 `SB6_*_TEX` +
   `SP_PS_INITIAL_TEX_LOAD_CMD_BINDLESS` 补上，描述符通路才算全类型闭环。
2. 变异框架升级：把"等价变异"分类固化进所有 `mutate_*.py`（现在只有本轮有），避免以后把
   等价当 SURVIVED 反复追。
3. LRZ 剩余分支：`tu6_clear_lrz`（`CP_MEM_TO_REG` 读 FC buffer）、`tu6_dirty_lrz_fc`、
   CB 谓词下的 `LRZ_FLIP`（复用 `emit_a825_cond_exec_pred` + `CP_RESOURCE_LIST`）、
   `tu_lrz_tiling_end` 的 `LRZ_FLUSH`/`CLEAR_LRZ_RESOURCE`。
4. 真机前最后一块结构性缺口：`cffdump` 等价校验（把 `.rd` 导出喂给 freedreno 的解码器，与本仓
   `ib_stats` + `ib_validate` 三方对齐）。

证据：`evidence/T2-desc-state/{desc_state_oracle.cpp,desc-state-golden.txt,run_cpp_tests.log,mutation-desc-state.log}`。
