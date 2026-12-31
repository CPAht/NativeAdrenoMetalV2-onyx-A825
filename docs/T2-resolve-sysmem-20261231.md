# T2 第六步：FD825 resolve_sysmem 的 CP_BLIT 载荷与 VSC 交接续（谓词 / LRZ 钩子 / 非 binning 线程补丁点）（Mesa 对拍，2026-12-31）

> 基线：Mesa `85fda3b36405bcaea8bffc64aa4f2651dc90770d`（FD825 `0x44030000`）。
> 对拍源码 A（resolve_sysmem CP_BLIT 载荷）：`src/freedreno/vulkan/tu_clear_blit.cc`（`blit_format_color` 236-245、`blit_base_format` 247-280、`format_to_ifmt` 256-279、`fixup_src_format` / `fixup_dst_format` 391-408、`r2d_coords` 281-303、`r2d_src` 414-445、`r2d_src_depth` 447-464、`r2d_src_stencil` 466-479、`r2d_dst` 546-566、`r2d_dst_depth` 568-577、`r2d_dst_stencil` 579-588、`r2d_setup_common` 605-699、`r2d_setup` 701-720、`r2d_run` 729-756、`resolve_sysmem` 3959-4027）、`tu_image.cc`（`tu_layer_address` / `tu_layer_flag_address` / `tu_cs_image_ref_2d<A7XX+>` / `tu_cs_image_flag_ref` 144-174）、`tu_image.h`（`tu_image_view_depth` / `tu_image_view_stencil` 26-33）、`tu_common.h`（`for_each_layer` 229-233）；格式分类取链接的 `fdl/fd6_format_table.c`（`fd6_color_format`）与 `libmesa_util`（`util_format_is_srgb` / `_is_float16` / `_is_pure_uint` / `_is_pure_sint` / `_is_pure_integer` / `_is_float` / `_get_component_bits`）。
> 对拍源码 B（VSC 交接续）：`tu_cs.h`（`tu7_set_pred_mask` / `tu7_set_pred_bit` 555-558、`tu_cond_exec_start/end` 496-534）、`tu_cmd_buffer.cc`（`tu7_set_thread_br_patchpoint` 458-477、`tu6_tile_render_begin` VSC 块 3611-3668）、`tu_lrz.cc`（`tu_lrz_after_bv` 607-620、`tu_lrz_clear_resource` 624-637、`tu_lrz_before_tiles` 637-679）、`tu_common.h`（`enum tu_predicate_bit` 152-161）；寄存器位域全部取自 pin 的 `adreno_pm4.xml.h` / `a6xx-pack.xml.h` / `a6xx.xml.h` / `a6xx_enums.xml.h`。
> 全部结论来自本机 host 编译与运行；**主机对拍通过 ≠ 真机原生 A825 栈跑通**。本轮未上机、无 `cffdump`。

---

## 0. 结论先行

1. **`resolve_sysmem` 的 CP_BLIT 载荷落地**（r2d_ops 2D A2D 引擎路径）：新增 `cpp/pm4-a825/include/pm4_a825/resolve_sysmem_emit_a825.hpp`（213 行）与 `src/resolve_sysmem_emit_a825.cpp`（569 行）：
   - `emit_a825_a2d_setup`（`r2d_setup_common`，**10 dword**：`RB_A2D_PIXEL_CNTL` / `RB_A2D_BLT_CNTL` / `GRAS_A2D_BLT_CNTL(A8XX)` / `TPL1_A2D_BLT_CNTL(A8XX)` / `SP_A2D_OUTPUT_INFO(A8XX)` 各 1 条单寄存器 pkt4；`is_src_yuv`、`srgb→R2D_UNORM8_SRGB`、`10_10_10_2→16_16_16_16_FLOAT` 仅作用于 SP 的 remap 均按 Mesa 原样）；
   - `emit_a825_a2d_coords`（`r2d_coords`：DEST_TL/BR 相邻 pkt4 对 **3 dword** + SRC_XMIN/XMAX/YMIN/YMAX pkt4 **5 dword**；`src_x == -1`（`blt_no_coord.x == ~0`）只发 3 dword）；
   - `emit_a825_a2d_src`（`r2d_src` / `r2d_src_depth` / `r2d_src_stencil`：Color **10**、Depth **10**、Stencil **6** dword；Color 应用 `fixup_src_format`（S8 源→Z24S8 目标→`FMT6_A8_UNORM`）；Depth 强制 `FMT6_32_FLOAT` + depth 地址/pitch + flag 包；Stencil 强制 `FMT6_8_UINT` 且清 `FLAGS`(0x1000)，**无 flag 包**）；
   - `emit_a825_a2d_dst`（`r2d_dst` / `r2d_dst_depth` / `r2d_dst_stencil`：Color **9**、Depth **9**、Stencil **5** dword；Color 应用 `fixup_dst_format`；Depth 强制 `FMT6_32_FLOAT` + flag 包；Stencil 清 `FLAGS` 且无 flag 包）；
   - `emit_a825_a2d_run`（`r2d_run`：FD825 `magic.RB_DBG_ECO_CNTL == magic.RB_DBG_ECO_CNTL_blit == 0`、`blit_wfi_quirk == 0` → 仅 `CP_BLIT(CP_BLIT_0_OP(BLIT_OP_SCALE))` **2 dword** `702c0001 00000003`；eco 不一致/quirk 的 WFI + `RB_DBG_ECO_CNTL` 写/还原分支按 `A825A2dRunCfg` 忠实建模）；
   - `emit_a825_resolve_sysmem_2d`（`resolve_sysmem`：setup →（`!per_layer_rect` 时一次 coords）→ `for_each_layer` 每活动层 coords（per-layer 时）+ src + dst + run；teardown 0 dword；**单次 `ensure_budget` 原子预留**，一条 resolve pass 39 dword（color/depth，1 层）/ 31 dword（separate stencil pass）；`dst_multisampled=true`（`r3d_ops` shader unresolve 路径）拒绝 `InvalidArgument`）。
2. **VSC state 交接续落地**：扩展 `vsc_state_emit_a825.hpp/.cpp`（206+339 行，T2.5a 130+209 → 本轮 +76/+130）：
   - `emit_a825_set_pred_bit`（`tu7_set_pred_bit`：`CP_REG_TEST` 3 值 `PRED_UPDATE | SKIP_WAIT_FOR_ME`、`mask=1<<bit`、`val?mask:0`，**4 dword**；`A825PredicateBit` 0..7 对齐 `enum tu_predicate_bit`）；
   - `emit_a825_lrz_after_bv`（`tu_lrz_after_bv`：`CP_COND_REG_EXEC(MODE=PRED_TEST | PRED_BIT(CB_ENABLED=2), dwords=2){ CP_EVENT_WRITE7(LRZ_CACHE_FLUSH=0x26) }`，**5 dword**）；
   - `emit_a825_lrz_before_tiles`（`tu_lrz_before_tiles`：`FIRST_TILE=true` 4 dword；`has_lrz_image && use_cb` 时追加 `CP_EVENT_WRITE7(3)[EVENT(DUMMY_EVENT) | CLEAR_LRZ_RESOURCE(0x80000), fc_iova lo, hi]` 4 dword → **4 / 8 dword**）；
   - `emit_a825_thread_br_patchpoint`（`tu7_set_thread_br_patchpoint(false)`：`CP_THREAD_CONTROL(BR | CONCURRENT_BIN_DISABLE)` **2 dword** `70970001 08000001`）；
   - `emit_a825_tile_render_begin_vsc`（`tu6_tile_render_begin` VSC 块 + `tu_lrz_before_tiles` 组合）：`vsc->binning_possible` 分支 save→sync→`[use_binning: thread BV → tu_lrz_after_bv → bv_done]`→thread BR→`[use_binning: count_op(BR wait BV) → pseudo]`→restore；`!binning_possible` 分支 `tu7_set_thread_br_patchpoint(false)`；末尾 `tu_lrz_before_tiles`。长度：**40**（binning_possible + use_binning + 无图无 cb）/ **44**（+ 图 + use_cb）/ **17**（非 hw binning）/ **21**（非 hw + 图 + cb）/ **6**（not possible）/ **10**（not possible + 图 + cb）dword；`a825_tile_render_begin_vsc_dwords()` 提供同口径计数。
3. **resolve_sysmem golden 逐 dword 对拍**：`tests/pm4_a825_resolve_sysmem_test.cpp`（1,180 行，内嵌 128 行 / 8,176 B `resolve-sysmem-golden.txt`）覆盖 **15 个用例 / 844 项检查**（RGBA8、RGB10A2 remap、R8_UINT、R32_SINT、R16G16_SFLOAT、D24S8 UBWC、Z24S8→S8 与 S8→Z24S8 两个 fixup 方向、D32S8 depth/stencil 两 pass、RGBA8 sRGB、multilayer mask 0b1010、per-layer rect、no-src coords、`r2d_run`），每例逐 dword 比对 + 独立 PM4 包解码；另有 **143 项负向/不变量/容量/切段检查**。
4. **VSC 交接续 golden 逐 dword 对拍**：`tests/pm4_a825_vsc_pred_test.cpp`（599 行，内嵌 54 行 / 2,850 B `vsc-pred-golden.txt`）覆盖 **14 个用例 / 246 项检查**（7 个单元：FIRST_TILE true/false、lrz_after_bv、lrz_before_tiles 无图/有图无 cb/有图 cb、thread BR patchpoint；7 个组合：hw/nohw/not_possible × 图/cb），另有 **101 项负向/不变量/容量/切段检查**。
5. **变异测试证鉴别力**：resolve_sysmem **24/24 KILLED**（`evidence/T2-resolve-sysmem/mutation-resolve-sysmem.log`，26 行 / 2,625 B）；VSC 交接续 **18/18 KILLED**（`evidence/T2-vsc-pred/mutation-vsc-pred.log`，20 行 / 2,031 B）。全套 `python3 tools/run_cpp_tests.py` PASS（`evidence/T2-resolve-sysmem/run_cpp_tests.log` 与 `evidence/T2-vsc-pred/run_cpp_tests.log`，各 60 行 / 5,286 B）。
6. **仍未完成**：LRZ 启用路径（非 NULL image view 的 buffer/view/cntl/fast-clear/CP_RESOURCE_LIST/FLIP）、并发 binning 握手（`tu7_emit_concurrent_binning_start/_/sysmem/gmem`：时间戳、`CP_COND_REG_EXEC REG_COMPARE`、patchpoint）、`tu_lrz_before_sysmem_br`、blit 2D/3D 慢路径（`RB_CLEAR_TARGET` 切换 / `CP_BLIT` 之外的 3D blit CS）、~~store/load 的 `CP_COND_REG_EXEC` 谓词体~~（已由 T2 第七步 [`T2-store-load-pred-20261231.md`](T2-store-load-pred-20261231.md) 补齐括号与账目；3D 慢路径 body 仍缺）、MRT/描述符→PM4 状态、`cffdump` 与真机（§4）。

---

## 1. Mesa 函数映射与 A8XX 真值

### 1.1 resolve_sysmem CP_BLIT 载荷（`resolve_sysmem_emit_a825.cpp`）

| Mesa 85fda3b 函数（行号） | 实现函数 | A8XX 包与要点 |
|---|---|---|
| `blit_format_color`（236-245）/ `blit_base_format`（247-280，`gmem=false`）/ `format_to_ifmt`（256-279）/ `fixup_*_format`（391-408） | 调用方格式表层 → `A825A2dSetup{fmt, ifmt, output_ifmt_type, srgb, half_precision}` 与 `A825A2dView.format_class` | `fmt = blit_base_format(dst, ubwc, false)` 再 `fixup_dst_format`（S8 dst ← Z24S8 src → `FMT6_A8_UNORM`）；`ifmt = format_to_ifmt(fixed dst)`；`srgb = util_format_is_srgb(fixed dst)`；`half_precision = is_float16(src) \|\| src == R11G11B10`；`output_ifmt_type` 取 dst 的 pure uint/sint。emitter 侧派生：`is_src_yuv = fmt == FMT6_Z24_UNORM_S8_UINT_AS_R8G8B8A8 && !clear`、`ifmt` 在 `srgb` 时换 `R2D_UNORM8_SRGB`、`SP_A2D_OUTPUT_INFO` 独享 `10_10_10_2 → 16_16_16_16_FLOAT` remap；`r2d_src` 的 `fixup_src_format`（S8 src → Z24S8 dst → `FMT6_A8_UNORM`）由 src/dst 的 `format_class` 决定。 |
| `r2d_setup_common`（605-699，`resolve_sysmem` 固定 `aspect=COLOR_BIT` → pixel_op disabled、blend factors zero；`clear=false`、`blit_param=0`、`scissor=false`） | `emit_a825_a2d_setup` | **10 dword**（5×单寄存器 pkt4）：`A6XX_RB_A2D_PIXEL_CNTL` 0x8c01 = `0x00000000`；`A6XX_RB_A2D_BLT_CNTL` 0x8c00 = `rotate \| solid_color<<7 \| color_format<<8 \| scissor<<16 \| is_src_yuv<<19 \| 0xf<<20 \| ifmt<<24`；`GRAS_A2D_BLT_CNTL(A8XX)` 0x8500 同字段；`TPL1_A2D_BLT_CNTL(A8XX)` 0xb2d2 = `raw_copy(0) \| A6XX_TEX_2D(1)<<29`（`0x20000000`）；`SP_A2D_OUTPUT_INFO(A8XX)` 0xa9bf = `half_precision \| ifmt_type<<1 \| sp_fmt<<3 \| srgb<<11 \| 0xf<<12`。RGBA8 例：`488c0101 00000000 408c0001 00f03000 40850001 00f03000 48b2d201 20000000 40a9bf01 0000f180`。 |
| `r2d_coords`（281-303） | `emit_a825_a2d_coords` | DEST：`GRAS_A2D_DEST_TL` 0x8505 + `_BR` 0x8506 同一 pkt4 对（**3 dword** `40850502 <tl> <br>`，x/y 14-bit，BR = dst + extent - 1）；SRC（`src.x != ~0`）：`GRAS_A2D_SRC_XMIN/XMAX/YMIN/YMAX` 0x8501..0x8504 同一 pkt4（**5 dword** `48850104 <xmin> <xmax> <ymin> <ymax>`，17-bit 字段，值 `<<8`）。`resolve_sysmem` 以 `dst=src=rect.offset`。 |
| `r2d_src`（414-445，`VK_FILTER_NEAREST`）+ `tu_image.cc:157-174` | `emit_a825_a2d_src(Color)` | **10 dword**：pkt4 `TPL1_A2D_SRC_TEXTURE_INFO(A8XX)` 0xb2c0 cnt=5：`[src_info(COLOR_FORMAT 经 fixup), TPL1_A2D_SRC_TEXTURE_SIZE, base_lo, base_hi, TPL1_A2D_SRC_TEXTURE_PITCH(A8XX,.pitch=pitch).value]`；flag pkt4 `__TPL1_A2D_SRC_TEXTURE_FLAG_BASE<A8XX>({}).reg` 0xb2ca cnt=3：`[flag_lo, flag_hi, FLAG_BUFFER_PITCH]`。基址 = `base_addr + layer_size*layer`，flag = `ubwc_addr + ubwc_layer_size*layer`。 |
| `r2d_src_depth`（447-464） | `emit_a825_a2d_src(Depth)` | **10 dword**：同形状，COLOR_FORMAT 强制 `FMT6_32_FLOAT`（0x4a），基址/pitch 用 `depth_base_addr + depth_layer_size*layer` / `depth_pitch`，flag 包用 view 的 ubwc/flag。 |
| `r2d_src_stencil`（466-479） | `emit_a825_a2d_src(Stencil)` | **6 dword**：COLOR_FORMAT 强制 `FMT6_8_UINT`（0x05）并清 `A6XX_TPL1_A2D_SRC_TEXTURE_INFO_FLAGS`(0x1000)，基址/pitch 用 stencil 字段，**无 flag 包**。 |
| `r2d_dst`（546-566） | `emit_a825_a2d_dst(Color)` | **9 dword**：pkt4 `REG_A6XX_RB_A2D_DEST_BUFFER_INFO` 0x8c17 cnt=4：`[dst_info(COLOR_FORMAT 经 fixup), base_lo, base_hi, A6XX_RB_A2D_DEST_BUFFER_PITCH(.rb_a2d_dest_buffer_pitch=pitch).value]`；flag pkt4 `REG_A6XX_RB_A2D_DEST_FLAG_BUFFER_BASE` 0x8c20 cnt=3：`[flag_lo, flag_hi, FLAG_BUFFER_PITCH]`。 |
| `r2d_dst_depth`（568-577） | `emit_a825_a2d_dst(Depth)` | **9 dword**：COLOR_FORMAT 强制 `FMT6_32_FLOAT`，depth 基址/pitch + flag 包。 |
| `r2d_dst_stencil`（579-588） | `emit_a825_a2d_dst(Stencil)` | **5 dword**：COLOR_FORMAT 强制 `FMT6_8_UINT` 并清 `A6XX_RB_A2D_DEST_BUFFER_INFO_FLAGS`(0x1000)，stencil 基址/pitch，**无 flag 包**。 |
| `r2d_run`（729-756） | `emit_a825_a2d_run` | FD825：`RB_DBG_ECO_CNTL=RB_DBG_ECO_CNTL_blit=0`、`blit_wfi_quirk=0`（oracle 经 `fd_dev_info_raw` 断言输出）→ **2 dword** `702c0001 00000003`（`CP_BLIT` 1 值 `CP_BLIT_0_OP(BLIT_OP_SCALE=3)`）。eco 不一致分支：`WFI → pkt4 RB_DBG_ECO_CNTL_blit` 前置、`WFI → pkt4 RB_DBG_ECO_CNTL` 后置；`blit_wfi_quirk` 在 CP_BLIT 前加 1 条 WFI（计数函数 `a825_a2d_run_dwords`）。 |
| `resolve_sysmem`（3959-4027，r2d_ops，`dst nr_samples == 1`） | `emit_a825_resolve_sysmem_2d` | setup；`!per_layer_rect` 时循环前一次 coords；`for_each_layer(i, layer_mask, layers)`：`layer_mask!=0` 时 `i < log2(mask)+1` 取置位层，否则 `0..layers-1`；每层（per-layer 时先 coords）→ src（按 `src_separate_ds`/D32/S8 选择 Color/Depth/Stencil）→ dst → run；teardown 无指令。总长 = setup 10 + coords 8 + Σ(层数 ×(src+dst+run))（典型 39 / 31 / 60 / 68）。`dst->image->layout[0].nr_samples > 1` 走 `r3d_ops` → 本模块 `dst_multisampled=true` 返回 `InvalidArgument`。`r2d_setup` 在 `!cmd->state.pass` 时调用的 `tu_emit_cache_flush_ccu(SYSMEM)` 由调用方用 `sysmem_emit_a825.hpp::emit_a825_sysmem_ccu(prev)` 组合（本模块不含 CCU 状态机）。 |

### 1.2 VSC state 交接续（`vsc_state_emit_a825.cpp`）

| Mesa 85fda3b 函数（行号） | 实现函数 | A8XX 包与要点 |
|---|---|---|
| `tu_cs.h:555-558` `tu7_set_pred_bit`（经 `tu7_set_pred_mask`） | `emit_a825_set_pred_bit` | **4 dword**：`CP_REG_TEST`(0xb9) cnt=3 `[A6XX_CP_REG_TEST_0_PRED_UPDATE(0x80000000) \| SKIP_WAIT_FOR_ME(0x02000000) = 0x82000000, mask = 1<<bit, val ? mask : 0]`。FirstTile(5)：`70b98003 82000000 00000020 00000020`（false 末值 `00000000`）。bit 0..7 对应 `enum tu_predicate_bit`（CB_ENABLED=2、FIRST_TILE=5、FAST_STORE=6、NO_FAST_STORE=7）。 |
| `tu_lrz.cc:607-620` `tu_lrz_after_bv`（A7XX+） | `emit_a825_lrz_after_bv` | **5 dword**：`CP_COND_REG_EXEC`(0xc7) cnt=2 `[MODE=PRED_TEST(1)<<28 \| PRED_BIT(CB_ENABLED=2)<<18 = 0x10080000, dwords=2]` + 主体 `CP_EVENT_WRITE7(LRZ_CACHE_FLUSH=38/0x26)` 2 dword：`70c70002 10080000 00000002 70460001 00000026`。 |
| `tu_lrz.cc:624-637` `tu_lrz_clear_resource` + `637-679` `tu_lrz_before_tiles`（A7XX+） | `emit_a825_lrz_before_tiles(writer, has_lrz_image, use_cb, fc_iova)` | 先 `CP_REG_TEST(FIRST_TILE=true)` **4 dword**；`!has_lrz_image` 返回（总 **4**）；`use_cb` 时追加 `CP_EVENT_WRITE7`(0x46) cnt=3 `[CP_EVENT_WRITE7_0_EVENT(DUMMY_EVENT) \| CLEAR_LRZ_RESOURCE(0x80000) = 0x00080001, fc_iova_lo, fc_iova_hi]` **4 dword**（总 **8** `70468003 00080001 040a1080 00000000`）。`fc_iova` 仅在 `has_lrz_image && use_cb` 时校验（非零/4 字节对齐/48-bit）。 |
| `tu_cmd_buffer.cc:458-477` `tu7_set_thread_br_patchpoint(cmd, cs, false)` | `emit_a825_thread_br_patchpoint` | **2 dword**：`CP_THREAD_CONTROL`(0x97) `[THREAD(BR=1) \| CONCURRENT_BIN_DISABLE(0x08000000)]` = `70970001 08000001`（patchpoint 原值；CB 启用后重定位到 `00000001` 的补丁未建模，与 T2.5a 口径一致）。 |
| `tu_cmd_buffer.cc:3611-3668` `tu6_tile_render_begin` VSC 块 + `tu_lrz.cc:637-679` | `emit_a825_tile_render_begin_vsc` | `if (vsc->binning_possible)`：`CP_REG_TO_MEM` save(4) → `CP_WAIT_MEM_WRITES`+`CP_WAIT_FOR_ME`(2) → `[use_binning: thread BV(2) → tu_lrz_after_bv(5) → CP_EVENT_WRITE7(DUMMY_EVENT\|INC_BV_COUNT)+CP_SET_MARKER(RM7_BIN_VISIBILITY_END)(4)]` → thread BR(2) → `[use_binning: CP_BV_BR_COUNT_OPS(PIPE_BR_WAIT_FOR_BV)(2) → CP_SET_PSEUDO_REG×3 (10)]` → `CP_MEM_TO_SCRATCH_MEM` restore(5)；否则 `tu7_set_thread_br_patchpoint(false)`(2)；末尾 `tu_lrz_before_tiles`(4/8)。组合长度：binning_possible+use_binning 无图/无 cb **40**（36+4，T2.5a 31 + after_bv 5 + before_tiles 4）；+ 图 + cb **44**；binning_possible 非 hw binning **17**（13+4）/ + 图 + cb **21**；!binning_possible **6**（2+4）/ + 图 + cb **10**。 |

---

## 2. Golden 结构与 dword 常量

### 2.1 resolve_sysmem（`evidence/T2-resolve-sysmem/resolve-sysmem-golden.txt`，128 行 / 8,176 B，15 用例）

`oracle/resolve_sysmem_oracle.cpp`（897 行）转写 `tu_clear_blit.cc` 的 `resolve_sysmem` / `r2d_*` 并链接 Mesa `fd6_format_table.o` + `libmesa_util` 现算格式分类；view dword 用 A8XX pack 宏按 `fdl6_view_init` 同款字段合成（`TPL1_A2D_SRC_TEXTURE_SIZE` = 1280 | 2772<<15）。

| 用例 | 输入要点 | 输出小节（dword） |
|---|---|---|
| `resolve_rgba8` | RGBA8→RGBA8 线性，1 层 1280×2772，pitch 5120 | setup 10 / coords 8 / srccolor 10 / dstcolor 9 / run 2 / resolve **39**（`setup‖coords‖src‖dst‖run` 逐 dword 相等） |
| `resolve_rgb10a2` | RGB10A2：BLT_CNTL 保留 `FMT6_10_10_10_2_UNORM_DEST(0x37)`，SP 用 `FMT6_16_16_16_16_FLOAT(0x62)` | setup（`…03f03700…0000f310`）/ resolve 39 |
| `resolve_r8_uint` | R8_UINT：ifmt `R2D_INT8`、`OUTPUT_IFMT_2D_UINT` | setup / resolve 39 |
| `resolve_r32_sint` | R32_SINT：ifmt `R2D_INT32`、`OUTPUT_IFMT_2D_SINT` | setup / resolve 39 |
| `resolve_r16g16_sfloat` | 16-bit float 源 → `half_precision=1`、`R2D_FLOAT16` | setup（`…0000f229`）/ resolve 39 |
| `resolve_d24s8_ubwc` | D24S8 UBWC dst：`FMT6_Z24_UNORM_S8_UINT_AS_R8G8B8A8(0x91)` + `is_src_yuv=1`（BLT `00f89100`），dst info `0x10a0`（flags bit 保留） | setup / resolve 39 |
| `resolve_z24s8_to_s8_fixup` | Z24S8 src → S8 dst：`fixup_dst_format` → `FMT6_A8_UNORM(0x02)` | setup / resolve 39（dst info `00000002`） |
| `resolve_s8_to_z24s8_fixup` | S8 src → Z24S8 dst：`fixup_src_format` → src info `FMT6_A8_UNORM(0x02)` | setup / srccolor 10 / resolve 39 |
| `resolve_d32s8_depth` | D32S8 separate depth pass：src_depth/dst_depth `FMT6_32_FLOAT(0x4a)` + flag 包 | setup / srcdepth 10 / dstdepth 9 / resolve 39 |
| `resolve_d32s8_stencil` | D32S8 separate stencil pass：view info 带 `FLAGS(0x1000)` 被清为 `0x05`；无 flag 包 | setup / srcstencil 6 / dststencil 5 / resolve **31** |
| `resolve_rgba8_srgb` | RGBA8 sRGB：`srgb=1`、ifmt `R2D_UNORM8_SRGB(1)`（BLT `01f03000`）、SP srgb bit（`0000f980`） | setup / resolve 39 |
| `resolve_multilayer_mask` | 4 层 `layer_mask=0b1010`，rect (12,20,100,200)，UBWC dst | resolve **60**（层 1 基址 `0x10100000`、层 3 `0x10300000`，无循环前 coords） |
| `resolve_per_layer_rect` | 2 层 `layer_mask=0`，per-layer rect (0,0,64,64)/(16,32,48,96) | resolve **68**（每层前各有 coords，第二个 DEST_TL `0x00200010`） |
| `unit_coords_no_src` | `r2d_coords(4,8, ~0, …,32,64)` | coords 3（`40850502 00080004 00470023`） |
| `unit_run` | `r2d_run` FD825 | run 2（`702c0001 00000003`） |

### 2.2 VSC 交接续（`evidence/T2-vsc-pred/vsc-pred-golden.txt`，54 行 / 2,850 B，14 用例）

`oracle/vsc_pred_oracle.cpp`（358 行）转写 `tu_cs.h` 谓词/条件执行原语、`tu_lrz_after_bv` / `tu_lrz_clear_resource` / `tu_lrz_before_tiles`、`tu7_set_thread_br_patchpoint(false)` 与 `tu6_tile_render_begin` VSC 块；输入 addrs = `{state 0x040a1080, draw 0x04000000, size 0x040a1000, prim 0x00400000}`、`pipe_count=32`、`fc_iova=0x040a1080`。

| 用例 | 输出（dword） |
|---|---|
| `unit_set_pred_first_tile_true` / `_false` | 4：`70b98003 82000000 00000020 00000020` / 末值 `00000000` |
| `unit_lrz_after_bv` | 5：`70c70002 10080000 00000002 70460001 00000026` |
| `unit_lrz_before_tiles_noimg` / `_img_nocb` | 4：`70b98003 82000000 00000020 00000020` |
| `unit_lrz_before_tiles_img_cb` | 8：上 + `70468003 00080001 040a1080 00000000` |
| `unit_thread_br_patchpoint` | 2：`70970001 08000001` |
| `tile_vsc_hw_nocb_noimg` / `tile_vsc_hw_nocb_img` | 40（save 4 ‖ sync 2 ‖ BV 2 ‖ lrz_after_bv 5 ‖ bv_done 4 ‖ BR 2 ‖ count_op 2 ‖ pseudo 10 ‖ restore 5 ‖ FIRST_TILE 4） |
| `tile_vsc_hw_cb_img` | 44（+ CLEAR_LRZ_RESOURCE 4） |
| `tile_vsc_nohw_nocb_noimg` / `tile_vsc_nohw_cb_img` | 17（save 4 ‖ sync 2 ‖ BR 2 ‖ restore 5 ‖ FIRST_TILE 4）/ 21 |
| `tile_vsc_not_possible_nocb_noimg` / `tile_vsc_not_possible_cb_img` | 6（thread BR\|CB disable 2 ‖ FIRST_TILE 4）/ 10 |

---

## 3. Oracle、测试、变异与接线

- **oracle A**：`evidence/T2-resolve-sysmem/resolve_sysmem_oracle.cpp`（897 行）链接 `oracle/obj/fd6_format_table.o` + `libmesa_util.a`（`fd6_color_format` / `util_format_is_srgb` / `_is_float16` / `_is_pure_uint` / `_is_pure_sint` / `_is_pure_integer` / `_is_float` / `_get_component_bits`），转写 `resolve_sysmem` + `r2d_setup_common` / `r2d_coords` / `r2d_src*` / `r2d_dst*` / `r2d_run`；view dword 由 `TPL1_A2D_SRC_TEXTURE_INFO(A8XX, …)` / `A6XX_RB_A2D_DEST_BUFFER_INFO(…)` 合成。输出 `resolve-sysmem-golden.txt`（`./resolve_sysmem_oracle > resolve-sysmem-golden.txt`）。
- **测试 A**：`cpp/pm4-a825/tests/pm4_a825_resolve_sysmem_test.cpp`（1,180 行，内嵌 golden）：15 用例 **844 项**逐 dword + 长度常量 + 包解码；**143 项**负向/不变量/容量/切段：常量/计数复核（含 FD825 run 真值、eco/quirk 4 种 dword 计数）、6 入口 `NoOpenSegment`、setup 3（rotate 6 拒 / 5 容 / srgb）、coords 13（w/h=0、负坐标、14-bit/17-bit 边界、无源坐标忽略 src_y 等）、src/dst kind 越界各 1、视图校验 16（pitch > 0x1fffff、base/ubwc/depth/stencil 未对齐或 >48-bit、层乘加溢出、layer0 忽略 layer_size、stencil 忽略 ubwc 等）、run 4 分支、组合校验 9（msaa 拒绝、layers 0/65、mask 越过 layers、rects nullptr、kind 3、非活动层坏 rect 忽略 / 活动层坏 rect 拒绝）、容量精确边界（setup 10 in 9/10、coords 8 in 8、no-src 3、src 10 in 9/10、dst 9 in 8/9、run mismatch 8 in 8、resolve 39 in 38/39、stencil resolve 31 in 30/31、composite 39 in 12 原子拒绝）、切段（可切 max 8：coords 8 填满后 run 2 → 8/2；不可切 max 8 复合 39 → `OutOfCapacity`；不可切 max 10：setup 10 后 coords → `UnsplitPass` 留 10 字）；结构不变量（RGB10A2 SP remap、D24S8 is_src_yuv + flags、A8 fixup 双向、stencil 无 flag 包且 FLAGS 清零、sRGB ifmt/SP、multilayer 层基址、per-layer coords）。
- **测试 A 变异**（`evidence/T2-resolve-sysmem/mutation-resolve-sysmem.log`）：24 个定点变异 **24/24 KILLED**（srgb ifmt 丢、SP 10_10_10_2 remap 丢、RB BLT mask 0x7、TPL1 raw_copy true、is_src_yuv 关、DEST_BR 差一、no_src 跳过失效、XMAX 差一、src/dst fixup 丢、depth/stencil 格式覆盖与 FLAGS 清丢失、dst pitch 错、CP_BLIT op 错、quirk WFI 丢、eco 还原值错、首 coords 丢、层掩码反转、src/dst 坐标上界变严格、预算少 1、stencil 源计数错）。
- **oracle B**：`evidence/T2-vsc-pred/vsc_pred_oracle.cpp`（358 行）→ `vsc-pred-golden.txt`（54 行 / 2,850 B，14 用例）。
- **测试 B**：`cpp/pm4-a825/tests/pm4_a825_vsc_pred_test.cpp`（599 行，内嵌 golden）：14 用例 **246 项**逐 dword + 包解码；**101 项**负向/不变量/容量/切段：常量/计数复核（含 `hw 31+5+4=40`、`no-hw 13+4=17` 与 T2.5a 一致性）、5 入口 `NoOpenSegment`、set_pred_bit bit 8 拒/0/7 容 + 掩码值、lrz_before_tiles fc 校验仅 img+cb 生效（4 负 2 正）、组合校验 8（坏 addrs 在 binning_possible 拒/在 not_possible 忽略、pipe_count 0/33 拒/1 容、fc 0 在 img+cb 拒 / img+nocb 与 noimg+cb 忽略）、结构不变量 4（hw 插入 cond+BV done+FIRST_TILE 位置、cb 尾部 CLEAR_LRZ_RESOURCE、not_possible 起始 `08000001`、nohw == T2.5a handoff + FIRST_TILE）、容量精确边界（after_bv 5 in 8、hw 40 in 39/40、hw cb img 44 in 43/44、nohw 17 in 16/17、notpos 6 in 8 且不可切前缀 nop(2)=3 后 `UnsplitPass`）、切段（max 8 可切 pred 4 + after_bv 5 → 4/5；nop(1)=2 + pred 4 后 lrz_before_tiles 4 → 6/4；不可切 after_bv 5 + after_bv 5 → `UnsplitPass`；不可切复合 40 in 8 → `OutOfCapacity`）。
- **测试 B 变异**（`evidence/T2-vsc-pred/mutation-vsc-pred.log`）：18 个定点变异 **18/18 KILLED**（PRED UPDATE SKIP_WAIT_FOR_ME 丢、val=false 仍写 mask、掩码 bit 错、cond 的 PRED_BIT 错、LRZ flush 事件换成 CACHE_INVALIDATE7、cond dwords 字段错、CLEAR_LRZ_RESOURCE 丢、fc hi 错、无图不早退、忽略 use_cb、thread BR patchpoint 丢 CB disable、复合丢 lrz_after_bv、not_possible 分支丢 CB disable、复合丢 use_cb、addrs/fc 校验被绕过、组合预算少 1、BV 线程写成 BR）。
- **接线**：`tools/run_cpp_tests.py` 的 `run_pm4_a825_tests` 追加 `pm4_a825_resolve_sysmem_test`（`ib_writer + resolve_sysmem_emit + test`）与 `pm4_a825_vsc_pred_test`（`ib_writer + vsc_state_emit + test`）两块，`-Wall -Wextra -Werror` + ASan/UBSan；全套 PASS（日志 60 行 / 5,286 B，此前各步测试全部保持 PASS）。
- **求值顺序保证**：每个新入口首行 `if (!writer.segment_open()) return EmitStatus::NoOpenSegment;`；所有校验先于 `ensure_budget`；每个入口/组合一次性预留本调用全部 dword；被拒调用 IB 不变（逐项测试）。

**诚实说明**：两个 oracle 都是 Mesa 算法的带行号转写（resolve_sysmem oracle additionally 链接 Mesa `fd6_format_table.o` 与 `libmesa_util` 现算格式分类），Turnip 主体无法独立链接。它们固定「实现 ↔ Mesa 序列一致」，检验力由 844 + 246 项 dword 检查、143 + 101 项负向/结构/容量/切段检查与 24 + 18 个变异测试佐证，**不能替代** Linux `cffdump` 或真机寄存器回读。

---

## 4. 诚实边界

1. **`resolve_sysmem` 仅 r2d_ops（2D A2D 引擎）**：`dst->image->layout[0].nr_samples > 1` 的 `r3d_ops` 着色器 unresolve 路径未实现（`dst_multisampled=true` 直接 `InvalidArgument`）；`clear=true`/`scissor=true`/`rotate != 0` 字段按 Mesa 形状保留但 `resolve_sysmem` 固定 `aspect=COLOR_BIT, clear=false, blit_param=0, scissor=false`，未对半清/旋转做 golden。
2. **格式映射在调用方**：`pipe_format → (fmt, ifmt, output_ifmt_type, srgb, half_precision)` 与 `format_class`（S8UINT / Z24S8 / Other）由格式表层计算传入，本模块不重复 util_format 表；view dword（`TPL1_A2D_SRC_TEXTURE_INFO/SIZE`、`RB_A2D_DEST_BUFFER_INFO`、各 pitch、base/layer/ubwc/flag、depth/stencil plane 字段）由 T2.1 fdl6 view/layout 层提供，与 T2.5a blit 模块同口径。
3. **CCU 刷新由调用方组合**：`r2d_setup` 在 `!cmd->state.pass` 时调用 `tu_emit_cache_flush_ccu(SYSMEM)`，对应 `sysmem_emit_a825.hpp::emit_a825_sysmem_ccu(prev)`；本模块不内嵌 CCU 状态机；`resolve_sysmem` 组合为**原子单次 `ensure_budget`**（不足即 `OutOfCapacity`，不在内部切段）。
4. **VSC 交接续只覆盖谓词原语 + after_bv/before_tiles + 非 binning 分支**：`tu_lrz_after_bv` 按 Mesa 在 `use_binning` 时无条件发射（由 CB_ENABLED 谓词在运行时决定是否执行），`use_cb` 仅影响 `tu_lrz_before_tiles` 的 `CLEAR_LRZ_RESOURCE`；**未做** LRZ 启用路径（`tu6_emit_lrz_buffer` 非 NULL、`GRAS_LRZ_VIEW_INFO`、`tu6_write_lrz_cntl` fast_clear / gpu_dir_tracking、`LRZ_CLEAR`/`LRZ_FLIP`/`LRZ_FLUSH` 事件、`CP_RESOURCE_LIST`、`tu_lrz_before_sysmem_br` 的 `CP_COND_EXEC`/`CP_MEM_TO_REG` 块）；**未做**并发 binning 握手（`tu7_emit_concurrent_binning_start/_/sysmem/gmem` 的 `CP_MODIFY_TIMESTAMP`、`CP_WAIT_REG_MEM`、`CP_WAIT_TIMESTAMP`、`CP_COND_REG_EXEC(REG_COMPARE)`、`tu_cs_patchable_*`、`CP_THREAD_CONTROL` patchpoint 重定位）；`CP_THREAD_CONTROL(BR \| CONCURRENT_BIN_DISABLE)` 为 patchpoint 原值。
5. **无 store/load 谓词体、无 blit 慢路径、无 MRT/描述符状态、无 `cffdump`/上机**：`CP_COND_REG_EXEC` 包裹 store/load 谓词的括号已由 T2 第七步补齐（`tu_store_gmem_attachment` / `tu_load_gmem_attachment` 信封），但其 **body**（3D store/load 慢路径）仍未实现；`RB_CLEAR_TARGET` 切换 / 3D blit CS、MRT 格式/UBWC 状态与描述符→PM4 接线仍未推进；未产生可执行整 pass 的 IB。

---

## 5. 下一步（T2 续）

1. **LRZ 启用路径**（非 NULL image view）：`tu6_emit_lrz_buffer` 非零 CRB（`GRAS_LRZ_BUFFER_BASE` / `_PITCH` / `GRAS_LRZ_DEPTH_BUFFER_INFO` 等）、`GRAS_LRZ_VIEW_INFO`、`tu6_write_lrz_cntl` 全字段（`fast_clear` / `gpu_dir_tracking` / `lrz_track_quirk`）、`LRZ_CLEAR`/`LRZ_FLIP`/`LRZ_FLUSH`、`CP_RESOURCE_LIST`（LRZ + fast-clear buffer）、`tu_lrz_before_sysmem_br`。
2. **并发 binning 握手**：`tu7_emit_concurrent_binning_start/_/sysmem/gmem`（`CP_MODIFY_TIMESTAMP`、`tu7_write_onchip_timestamp`、`CP_WAIT_TIMESTAMP`、`CP_WAIT_REG_MEM`、`CP_COND_REG_EXEC(REG_COMPARE)` 与 `PRED_TEST` if/else NOP 技巧、`CP_COND_REG_EXEC` 谓词体、patchpoint 记录与重定位）。
3. **store/load 谓词与 blit 慢路径**：`CP_COND_REG_EXEC` 包裹 `FAST_STORE`/`NO_FAST_STORE`、`tu_store_gmem_attachment` 的 `RB_CLEAR_TARGET` 切换 / 3D blit CS。
4. **MRT / 描述符 → PM4 状态接线**（`descriptors_a825` → `RB_MRT_*`、`SP_FS_*`、`TPL1_*`；`ubwc_a825` → 描述符字段）与 `RB_CCU_CNTL`。
5. **`cffdump` 校验 + 真机 `[NM-V2]` 原生栈闭环**（T3 的 `NmV2Device` + 120 Hz GOP）。
