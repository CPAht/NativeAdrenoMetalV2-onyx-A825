# T2 第五步（上）：FD825 resolve/store blit 载荷与 VSC state 交接的 PM4 发射（Mesa 对拍，2026-12-31）

> 基线：Mesa `85fda3b36405bcaea8bffc64aa4f2651dc90770d`（FD825 `0x44030000`）。对拍源码：`src/freedreno/vulkan/tu_clear_blit.cc`（`event_blit_setup` 2282-2315、`event_blit_run` 2341-2390、`tu_emit_blit` 的 `BLIT_EVENT_STORE_AND_CLEAR` 清色块 5504-5506、`tu_emit_resolve_group` 4090-4105）、`tu_image.cc`（`tu_layer_address` / `tu_layer_flag_address` / `tu_cs_image_ref_2d<A7XX+>` / `tu_cs_image_flag_ref` 144-169）、`tu_cmd_buffer.cc`（`tu6_emit_blit_scissor` 1095-1127、`tu_emit_vsc` 283-303、`tu_emit_vis_stream_patchpoint` 261-274、`CP_SKIP_IB2_ENABLE_*` 3585-3590、非 bin 全可见 3594-3605、`tu6_tile_render_begin` VSC state 交接 3611-3668）、`tu_util.h`（`tu_msaa_samples` 159）与 `src/freedreno/common/freedreno_gpu_event.h` 的 A7XX+ 事件表；寄存器位域全部取自 pin 的 `adreno_pm4.xml.h` / `a6xx-pack.xml.h` / `a6xx.xml.h` / `a6xx_enums.xml.h`。
> 全部结论来自本机 host 编译与运行；**主机对拍通过 ≠ 真机原生 A825 栈跑通**。本轮未上机、无 `cffdump`。

---

## 0. 结论先行

1. **resolve/store blit 载荷落地**：新增 `cpp/pm4-a825/include/pm4_a825/blit_emit_a825.hpp`（125 行）与 `src/blit_emit_a825.cpp`（220 行）：`emit_a825_blit_setup`（`event_blit_setup`，6 dword：`RB_RESOLVE_GMEM_BUFFER_INFO(samples=log2)`、`RB_RESOLVE_CNTL_0=0`、`RB_RESOLVE_OPERATION(type/sample_0/depth/clear_mask/buffer_id)`）、`emit_a825_blit_clear_color`（`STORE_AND_CLEAR` 清色块，5 dword pkt4 `RB_RESOLVE_CLEAR_COLOR_DW0..3`）、`emit_a825_blit_scissor`（`tu6_emit_blit_scissor`，空矩形不发，否则 3 dword `RB_RESOLVE_CNTL_1`+`_2` 相邻 pkt4 对，`align` 按 `ALIGN_POT` 展开并处理 14-bit 边界）、`emit_a825_blit_dst`（`event_blit_run`：彩色/D32S8 深度/D32S8 单独模板三形态，`RB_RESOLVE_SYSTEM_BUFFER_INFO`(4 值) + 可选 `RB_RESOLVE_SYSTEM_FLAG_BUFFER_BASE`(3 值) + 可选 `RB_RESOLVE_GMEM_BUFFER_BASE` + `CP_EVENT_WRITE7(CCU_RESOLVE)`；13 / 9 / 11 dword）、`emit_a825_resolve_group_end`（`CP_EVENT_WRITE7(CCU_END_RESOLVE_GROUP)`，2 dword）。
2. **VSC state 交接落地**：新增 `include/pm4_a825/vsc_state_emit_a825.hpp`（130 行）与 `src/vsc_state_emit_a825.cpp`（209 行）：`emit_a825_vsc_mark_all_visible`（非 bin 全可见 `VSC_CHANNEL_VISIBILITY(0)` pkt4 `1+pipe_count` dword）、`emit_a825_vsc_state_save`（`CP_REG_TO_MEM` 4 dword：`VSC_CHANNEL_VISIBILITY(0) | CNT(32)` + qw state IOVA）、`emit_a825_vsc_sync`（`CP_WAIT_MEM_WRITES` + `CP_WAIT_FOR_ME`）、`emit_a825_thread_control`（`CP_THREAD_CONTROL` BR/BV/BOTH + `CONCURRENT_BIN_DISABLE` bit27）、`emit_a825_bv_done_event`（`CP_EVENT_WRITE7(DUMMY_EVENT|INC_BV_COUNT)` + `CP_SET_MARKER(RM7_BIN_VISIBILITY_END)`，4 dword）、`emit_a825_bv_br_count_op`（`CP_BV_BR_COUNT_OPS` 4 值）、`emit_a825_vsc_emit_pseudo`（`CP_SET_PSEUDO_REG` 10 dword：`VSC_PIPE_DATA_DRAW_BASE`/`VSC_SIZE_BASE`/`VSC_PIPE_DATA_PRIM_BASE` 各 (pseudo, lo, hi)）、`emit_a825_vsc_state_restore`（`CP_MEM_TO_SCRATCH_MEM` 5 dword：count, offset, qw state）、`emit_a825_skip_ib2`（`CP_SKIP_IB2_ENABLE_GLOBAL/LOCAL` 1 值 0/1）、`emit_a825_vsc_state_handoff`（`tu6_tile_render_begin` 组合：hw binning **31 dword** / 非 bin **13 dword**）。
3. **golden 逐 dword 对拍**：`tests/pm4_a825_blit_vsc_test.cpp`（947 行，内嵌 122 行 / 4,546 B `resolve-vsc-golden.txt`）覆盖 6 个 blit 用例（`store_rgba8_msaa1`、`resolve_rgba8_msaa4_layer1`、`store_and_clear_rgba8`、`store_d32s8_depth`、`store_d32s8_stencil`、`resolve_to_sysmem_texture`，每例 `clearcolor`/`blitsetup`/`scissor`/`blitdst`/`group` 五小节）+ 15 个单元用例 + 2 个组合用例，共 **23 用例 / 363 项检查**，全部逐 dword 比对并经 `pkt_is_type4`/`pkt_is_type7` 独立解码；另有与 golden 无关的 **169 项负向/不变量/容量/切段检查**。
4. **变异测试证鉴别力**：25 个定点变异 **25/25 KILLED**（`evidence/T2-resolve-vsc/mutation-blit-vsc.log`，3,174 B）：samples 不做 log2、`sample_0` 丢 depth/stencil、清色 pkt4 count 4→3、scissor align 分支跳过、`x2` 向下取整、D32S8 深度格式写成 `FMT6_8_UINT`、单独模板 pitch 用 `depth_pitch`、层地址忽略 `layer`、flag 地址忽略 `layer`、flag pitch 多移 4 位、color pitch 双移 6 位、gmem offset +1、flag 包省略、`CCU_RESOLVE→CCU_RESOLVE_CLEAN`、`CCU_END_RESOLVE_GROUP→CCU_RESOLVE`、`CP_REG_TO_MEM` CNT 32→16、`WAIT_MEM_WRITES`/`WAIT_FOR_ME` 互换、handoff BV 线程写成 BR、BV done 丢 `INC_BV_COUNT`、marker `RM7_BIN_VISIBILITY_END→RM6_BIN_VISIBILITY`、count op `BR_WAIT_FOR_BV→BV_WAIT_FOR_BR`、pseudo `VSC_SIZE_BASE→VSC_PIPE_DATA_DRAW_BASE`、restore offset 0→8、`skip_ib2` local/global 互换、handoff 漏 BV 段。
5. **T2 仍未完成**：`sysmem_3d`、MSAA/MRT 状态接线（本轮之后继续）、LRZ 启用路径（非 NULL view）、blit 2D/3D 慢路径（`tu_store_gmem_attachment` 的 `RB_CLEAR_TARGET` 切换 / `CP_BLIT` / 3D blit CS）、`CP_COND_REG_EXEC` 谓词（store fast/no-fast/cond store、`tu_lrz_after_bv`/`tu_lrz_before_tiles`）、并发 binning 握手、FDM、描述符→PM4 状态接线、`cffdump` 与真机（§4）。

---

## 1. Mesa 函数映射与 A8XX 真值

### 1.1 resolve / store blit（`blit_emit_a825.cpp`）

| Mesa 85fda3b 函数（行号） | `blit_emit_a825.cpp` | A8XX 寄存器 / 包与要点 |
|---|---|---|
| `event_blit_setup`（tu_clear_blit.cc:2282-2315） | `emit_a825_blit_setup` | 6 dword：pkt4 `REG_A6XX_RB_RESOLVE_GMEM_BUFFER_INFO(0x88d5)` cnt=1，`.samples = tu_msaa_samples(samples) = log2(samples)`（`a3xx_msaa_samples`：1→0、4→2（`0x10` = 2<<3）、8→3）；pkt4 `REG_A6XX_RB_RESOLVE_CNTL_0(0x88d0)` = 0；pkt4 `REG_A6XX_RB_RESOLVE_OPERATION(0x88e3)`：`type` Store=0/StoreAndClear=1/Clear=2/Load=3、`sample_0 = is_int \|\| is_depth_or_stencil`、`depth = is_depth_or_stencil`、`clear_mask` 4 bit、`buffer_id` 4 bit（深度 0x8、模板 0x9、color = id % 8） |
| `tu_emit_blit` 的 `BLIT_EVENT_STORE_AND_CLEAR` 清色块（tu_clear_blit.cc:5504-5506） | `emit_a825_blit_clear_color` | 5 dword：pkt4 `REG_A6XX_RB_RESOLVE_CLEAR_COLOR_DW0(0x88df)` cnt=4，写 4 个 clear color dword；在 `setup` **之前**发（Mesa 顺序） |
| `tu6_emit_blit_scissor`（tu_cmd_buffer.cc:1095-1127） | `emit_a825_blit_scissor` | 空矩形（`w==0 \|\| h==0`）不发（返回 Ok）；否则 3 dword：`RB_RESOLVE_CNTL_1(.x=x1,.y=y1)` 与 `_2(.x=x2,.y=y2)` 同一相邻 pkt4（`b.reg == a.reg+1`）；`align` 时 `x1 &= ~(align_w-1)`、`y1 &= ~(align_h-1)`、`x2 = ALIGN_POT(x2+1, align_w)-1`、`y2 = ALIGN_POT(y2+1, align_h)-1`（FD825 gmem_align 64×32）；坐标 14-bit 上限 `0x3FFF` |
| `event_blit_run`（tu_clear_blit.cc:2341-2390）+ `tu_layer_address` / `tu_cs_image_ref_2d<A7XX+>` / `tu_cs_image_flag_ref`（tu_image.cc:144-169） | `emit_a825_blit_dst` | **彩色**（含 D32S8 深度 `separate_stencil=false`）：pkt4 `RB_RESOLVE_SYSTEM_BUFFER_INFO(0x88d7)` cnt=4 = {view.info, base_lo, base_hi, `RB_A2D_DEST_BUFFER_PITCH(.rb_a2d_dest_buffer_pitch=pitch)`（pack 内 `>>6`）}；`pkt4 RB_RESOLVE_SYSTEM_FLAG_BUFFER_BASE(0x88dc)` cnt=3 = {ubwc_lo, ubwc_hi, flag_pitch}；`pkt4 RG_A6XX_RB_RESOLVE_GMEM_BUFFER_BASE(0x88d6)` = gmem offset（仅 `att != NULL`）；`CP_EVENT_WRITE7` 1 值 `CCU_RESOLVE=30`（raw，needs_seqno=false）。基址 = `base + layer_size*layer`，flag = `ubwc + ubwc_layer_size*layer`；pitch 64 字节对齐且 ≤ `0x3FFFFF`；地址按 48-bit VA、4 字节对齐校验并做乘法溢出检查。<br>**D32S8 深度**：info 的 COLOR_FORMAT 字段覆盖为 `FMT6_32_FLOAT`（0x2500），地址/pitch 用 `depth_addr`/`depth_pitch`，flag 包同彩色。<br>**D32S8 单独模板**（`separate_stencil=true`）：COLOR_FORMAT 覆盖为 `FMT6_8_UINT`（0x280）并清 `RB_RESOLVE_SYSTEM_BUFFER_INFO_FLAGS`(bit2)，地址用 `stencil_addr`，pitch 用 `RB_RESOLVE_SYSTEM_BUFFER_PITCH(.rb_resolve_system_buffer_pitch=stencil_pitch)`(0x88da)，**不发 flag 包**，gmem 包照发（offset 为 stencil offset）。<br>长度：彩色/深度含 att=**13**、stencil 含 att=**9**、彩色无 att（sysmem texture resolve）=**11** |
| `tu_emit_resolve_group`（tu_clear_blit.cc:4090-4105，非 A6XX 且 `pending_resolves`） | `emit_a825_resolve_group_end` | 2 dword：`CP_EVENT_WRITE7` 1 值 `CCU_END_RESOLVE_GROUP=31`（raw） |

### 1.2 VSC state 交接（`vsc_state_emit_a825.cpp`）

| Mesa 85fda3b 函数（行号） | `vsc_state_emit_a825.cpp` | A8XX 包与要点 |
|---|---|---|
| `tu_cmd_buffer.cc:3585-3590` | `emit_a825_skip_ib2` | 2 dword：`CP_SKIP_IB2_ENABLE_GLOBAL`(29) / `CP_SKIP_IB2_ENABLE_LOCAL`(35)，1 值 0/1 |
| `tu_cmd_buffer.cc:3594-3605`（非 bin 且 `vsc->binning_possible`） | `emit_a825_vsc_mark_all_visible` | pkt4 `REG_A6XX_VSC_CHANNEL_VISIBILITY(0)(0x0c38)` cnt=pipe_count，值全 `~0`；`pipe_count=32` → 33 dword（`400c3820` + 32×`ffffffff`） |
| `tu_emit_vsc` A7XX+ `CP_SET_PSEUDO_REG` 路径（283-303）+ `tu_emit_vis_stream_patchpoint`（261-274） | `emit_a825_vsc_emit_pseudo` | 10 dword：`CP_SET_PSEUDO_REG`(0x56) cnt=9，3 组 (pseudo, lo, hi)：`VSC_PIPE_DATA_DRAW_BASE=8`、`VSC_SIZE_BASE=9`、`VSC_PIPE_DATA_PRIM_BASE=10`。Mesa 以 patchpoint 占位（`0xdeadbeef` qw），本实现由调用方传入解析后的 VSC BO IOVA |
| `tu6_tile_render_begin` VSC state 交接（3611-3668，`use_cb=false`、无 LRZ 图） | `emit_a825_vsc_state_handoff` 及分项函数 | ① `CP_REG_TO_MEM`(0x3e) 3 值：`[CP_REG_TO_MEM_0_REG(VSC_CHANNEL_VISIBILITY(0)) \| CP_REG_TO_MEM_0_CNT(32), lo, hi]`（4 dword，`703e8003 00800c38 <lo> <hi>`）；② `CP_WAIT_MEM_WRITES`(0x12) + `CP_WAIT_FOR_ME`(0x13)（`70928000 70138000`）；③ hw binning：`CP_THREAD_CONTROL`(0x17) BV=2（`70970001 00000002`）→ （跳过 `tu_lrz_after_bv`）→ `CP_EVENT_WRITE7(.event=DUMMY_EVENT=1,.inc_bv_count=true)`（`70460001 00010001`）+ `CP_SET_MARKER` `A8XX(…, RM7_BIN_VISIBILITY_END=15)`（`70e50001 0000000f`）；④ `CP_THREAD_CONTROL` BR=1（`70970001 00000001`）；⑤ hw binning：`CP_BV_BR_COUNT_OPS`(0x1b) `PIPE_BR_WAIT_FOR_BV=3`（`709b0001 00000003`）+ `CP_SET_PSEUDO_REG`；⑥ `CP_MEM_TO_SCRATCH_MEM`(0x49) 4 值 `[count=32, offset=0, state_lo, state_hi]`（`70490004 00000020 00000000 <lo> <hi>`）。组合长度：hw **31** dword（save4+sync2+BV2+bv_done4+BR2+count2+pseudo10+restore5）/ 非 bin **13** dword（save4+sync2+BR2+restore5） |

`CP_THREAD_CONTROL` 载荷 = `THREAD(thread) | [CONCURRENT_BIN_DISABLE(bit27, 0x08000000)]`：BR `00000001`、BV `00000002`、BOTH `00000003`、BR+CB disable `08000001`。`CP_BV_BR_COUNT_OPS` 载荷 = `OP(op)`：`CLEAR_BV_BR=1`、`SET_BR_OFFSET=2`、`PIPE_BR_WAIT_FOR_BV=3`、`PIPE_BV_WAIT_FOR_BR=4`。所有寄存器 dword 由 pin 的 pack 宏（`A6XX_RB_RESOLVE_*`、`A6XX_RB_A2D_DEST_BUFFER_PITCH`、`A6XX_RB_RESOLVE_SYSTEM_BUFFER_PITCH`、`CP_EVENT_WRITE7_0`、`CP_REG_TO_MEM_0_*`、`CP_THREAD_CONTROL_0_*`、`CP_BV_BR_COUNT_OPS_0_OP`、`A6XX_CP_SET_PSEUDO_REG__0_PSEUDO_REG`、`A8XX_CP_SET_MARKER_0_MODE`）计算，未引用 A740/A750/A830 常量。

---

## 2. Golden 结构与 dword 常量

`oracle/resolve_vsc_oracle.cpp`（559 行，转写自 `tu_clear_blit.cc` / `tu_image.cc` / `tu_cmd_buffer.cc`，输出 `resolve-vsc-golden.txt`，122 行 / 4,546 B）。

**6 个 blit 用例**（`event`=type、`samples`、`separate_stencil`、`buffer_id` 为用例参数；每例 5 小节）：

| 用例 | `clearcolor` | `blitsetup`（6） | `scissor`（0 或 3） | `blitdst` | `group`（2） |
|---|---|---|---|---|---|
| `store_rgba8_msaa1`（event0, 1x） | 0 | `4088d501 00000000 4088d001 00000000 4088e301 00000000` | `4888d102 00000000 007f007f`（128×128） | 13 dword：info `00001800`、base `10000000/0`、pitch `00000004`、flag `11000000/0/00001000`、gmem `00000000`、`70460001 0000001e` | `70460001 0000001f` |
| `resolve_rgba8_msaa4_layer1` | 0 | samples 字段 `00000010`（msaa4 = 2<<3） | `4888d102 00000000 003f003f`（`x=3,y=5,w=61,h=57,align=true` 展开到 0..63） | 13 dword：info `00001817`、layer1 基址/flag 偏移与 pitch `00000008`、gmem `00012340` | 同上 |
| `store_and_clear_rgba8`（event1, buffer_id 2） | 5：`4088df04 3f800000 00000000 40490fdb 7f800000` | `…000020f1`（sample_0+clear_mask+buffer_id） | 0（空矩形） | 13 dword | 同上 |
| `store_d32s8_depth`（buffer_id 8） | 0 | `…0000800c`（depth+sample_0+buffer_id 8） | 3 | 13 dword：info `00002500`（`FMT6_32_FLOAT`）、depth addr/pitch `0000000c`、flag `31000000/0/00003000`、gmem `00004000` | 同上 |
| `store_d32s8_stencil`（separate, buffer_id 9） | 0 | `…0000900c` | 3 | **9 dword**：`4888d704 00000280 32000000 00000000 00000002 4088d601 00008000 70460001 0000001e`（无 flag 包） | 同上 |
| `resolve_to_sysmem_texture`（无 att, buffer_id 1） | 0 | `…00001000` | `4888d102 00000000 007f007f` | **11 dword**：无 gmem 包 | 同上 |

**15 个单元用例**：`unit_markall_pipes32`（33 dword `400c3820`+32×`ffffffff`）、`unit_vsc_save`（`703e8003 00800c38 040a1080 00000000`）、`unit_vsc_sync`（`70928000 70138000`）、`unit_thread_bv`/`br`/`br_nocb`/`both`（`70970001 00000002/00000001/08000001/00000003`）、`unit_bv_done`（`70460001 00010001 70e50001 0000000f`）、`unit_count_br_wait_bv`/`bv_wait_br`（`709b0001 00000003/00000004`）、`unit_vsc_pseudo`（`70d68009 00000008 00408080 00000000 00000009 040a1000 00000000 0000000a 00400000 00000000`）、`unit_vsc_restore`（`70490004 00000020 00000000 040a1080 00000000`）、`unit_skip_global_off`/`global_on`/`local_on`（`709d0001 00000000`/`709d0001 00000001`/`70230001 00000001`）。

**2 个组合用例**：`vsc_handoff_hw_binning`（31 dword = save‖sync‖BV‖bv_done‖BR‖count_op‖pseudo‖restore）、`vsc_handoff_no_binning`（13 dword = save‖sync‖BR‖restore）。

---

## 3. Oracle、测试、变异与接线

- **oracle**：`evidence/T2-resolve-vsc/resolve_vsc_oracle.cpp`（559 行）在 host 上以 pin 的 A6XX/A8XX pack 宏与 `freedreno` 事件/枚举常量重放上述序列；`o_msaa_samples` 用 `__builtin_ctz` 复现 `tu_msaa_samples`，pitch 宏直传字节 pitch（pack 内 `>>6`），地址 ≤48 位、4 字节对齐（`NM_A825_VA_INPUT_BITS=48`）。输出 `resolve-vsc-golden.txt`（`./resolve_vsc_oracle > resolve-vsc-golden.txt`）。
- **测试**：`cpp/pm4-a825/tests/pm4_a825_blit_vsc_test.cpp`（947 行，内嵌 golden）。
  - **逐 dword 对拍（23 用例 / 363 项检查）**：23 个 `case` 行逐小节 `expect_vec` + 独立解码（`pkt_is_type4`/`pkt_is_type7`）；结构断言：D32S8 深度 COLOR_FORMAT 字段 == `0x2500`（保留掩码外位）、单独模板 == `0x280` 且 FLAGS(bit2) 清且第 2 包为 `pm4_pkt4_hdr(REG_A6XX_RB_RESOLVE_GMEM_BUFFER_BASE,1)`、无 att 末尾直接 `CCU_RESOLVE=30`、hw handoff == `save‖sync‖tbv‖bv_done‖tbr‖count‖pseudo‖restore`、no-hw == `save‖sync‖tbr‖restore`。
  - **负向 / 不变量 / 容量 / 切段（169 项检查）**：16 个 `constexpr` 常量运行时复核；15 个入口在无 open segment 时全部 `NoOpenSegment` 且零写入；`blit_setup` 6 负（samples 0/3/16、type 4、clear_mask 0x10、buffer_id 0x10）+ 1 正（samples 8、clear_mask 0xF、buffer_id 0xF）；`clear_color` nullptr；`scissor` 6 负（align 非 2 幂/0、坐标溢出、align 后溢出、空矩形 0×4 / 4×0 / 0×0 返回 Ok 零写入）；`blit_dst` 9 负（separate 非 D32S8、pitch 未对齐/超限、base 超 48 位/非对齐、ubwc 超 48 位、layer 溢出、depth 非对齐、stencil pitch 未对齐）+ 2 正；VSC 19 负 + 2 正（mark_all 0/33、save 0/非对齐/>48 位、thread 0/4、count op 0/5、pseudo 4 个地址分别非法、restore count 0/33 / offset 64 / VA 非对齐、handoff pipe_count 33 / addrs 非法；正例 mark_all 1、handoff valid）；容量：dst 13 in 12 `OutOfCapacity` 且 IB 空、13 in 13 Ok 单段、11 in 11 Ok 且再发 13 被拒保留 11 字、handoff 31 in 30 拒、31 in 31 Ok、13 in 13 Ok、markall 33 in 33 Ok、33 in 32 拒、pseudo 10 in 9 拒 / 10 in 10 Ok；切段：`max=8` 不可切 pass 下 setup 6 后 scissor → `UnsplitPass` 留 6 字单段、可切 `max=10` 下 5+6 → 2 段（5/6，段 1 == 独立 setup）、不可切 save4+restore5 → `UnsplitPass`、`max=8` 下 clear5+group2+group2 → 段 7/2 共 9 字。
  - **变异测试**（`evidence/T2-resolve-vsc/mutation-blit-vsc.log`）：25/25 KILLED（M01–M15 blit、M16–M25 VSC，见 §0.4）。
  - **接线**：`tools/run_cpp_tests.py` 的 `run_pm4_a825_tests` 增加 `pm4_a825_blit_vsc_test` 块（`ib_writer_a825.cpp + blit_emit_a825.cpp + vsc_state_emit_a825.cpp + test.cpp`，`-Wall -Wextra -Werror` + ASan/UBSan）；全套 `python3 tools/run_cpp_tests.py` PASS（日志 `evidence/T2-resolve-vsc/run_cpp_tests.log`，前面各步测试全部保持 PASS）。
  - **求值顺序保证**：每个入口首行 `if (!writer.segment_open()) return EmitStatus::NoOpenSegment;`；所有参数/地址/溢出校验在 `ensure_budget()` **之前**完成，`ensure_budget` 先于任何写入；被拒调用 IB 不变（测试逐项验证）。

**诚实说明**：oracle 是 Mesa 算法的带行号转写（Turnip 依赖完整 Vulkan 运行时，无法单独抽目标链接）。它能固定「实现 ↔ Mesa 序列一致」，检验力由 363 项 dword 检查、169 项负向/结构/容量/切段检查与 25 个变异测试佐证，**不能替代** Linux `cffdump` 或真机寄存器回读。

---

## 4. 诚实边界

1. **仅 blit-event fast path**：`event_blit_setup`/`event_blit_run` 的 gmem→sysmem 以及 sysmem→sysmem texture resolve；**未做** 2D/3D 慢路径（`tu_store_gmem_attachment` 的 `RB_CLEAR_TARGET` GMEM/SYSMEM 切换、`CP_BLIT`/3D blit CS、`tu6_emit_blit_consts_load`、render feedback loop 副本），也未做 `RM6_BIN_RESOLVE`→`RM6_BIN_RENDER_END` 之间的 store blit 调度。view dword（`RB_RESOLVE_SYSTEM_BUFFER_INFO`、pitch、flag pitch）由调用方按 `ubwc_a825`/`descriptors_a825` 计算后传入，与本轮发射器解耦。
2. **无 FDM / 无谓词**：`tu_create_fdm_bin_patchpoint`、subsampled render area、`CP_COND_REG_EXEC`（`TU_PREDICATE_FAST_STORE`/`NO_FAST_STORE`、store fast/no-fast/cond store、load/store 谓词）未实现；`RB_RESOLVE_OPERATION.clear_mask` 由调用方按 `aspect_write_mask_generic_clear` 计算传入。
3. **VSC state 交接仅 `use_cb=false` 且无 LRZ 图**：未做并发 binning 握手 patchpoint（`tu7_emit_concurrent_binning_gmem/sysmem`）、`tu_lrz_after_bv`（`CP_COND_REG_EXEC(PRED_TEST, TU_PREDICATE_CB_ENABLED)` 包裹的 `LRZ_CACHE_FLUSH`）、`tu_lrz_before_tiles` 的 `FIRST_TILE` 谓词、`CP_RESOURCE_LIST`、`CP_MODIFY_TIMESTAMP`；`CP_SET_PSEUDO_REG` 的 VSC BO 偏移在 Mesa 是 patchpoint（占位 `0xdeadbeef`），本实现由调用方传入已解析的 IOVA；`CP_SKIP_IB2_ENABLE_*` 为独立入口（Mesa 在 renderpass begin 更早位置调用，未并入 `vsc_state_handoff` 组合）。
4. **`tu_emit_vsc` 的 visibility override**：`CP_SET_VISIBILITY_OVERRIDE` / `CP_SET_MODE` 位于 Mesa 的 binning pass / tile select，由 `gmem_emit_a825` 已发射，不在本模块。
5. **Oracle 是转写不是链接，且未上机、无 `cffdump`**：未产生可执行整 pass 的 IB；`sysmem_3d`、MSAA/MRT、LRZ 启用路径、描述符→PM4 状态、真机原生栈闭环均未推进。

---

## 5. 下一步（T2 续）

1. **`sysmem_3d`**：`tu6_sysmem_render_begin`/`end` 余项（复用 `gmem_emit_a825` 的 `emit_a825_sysmem_render_begin_regs`；window scissor/offset、sysmem bin_size（`RENDERING_PASS`/tile 0×0/`SYSMEM`/`lrz_feedback`）、`RM6_DIRECT_RENDER`、`CP_SET_VISIBILITY_OVERRIDE 1`、`CP_SET_MODE 0`、FOVEAT 复位、`CP_SKIP_IB2_ENABLE_GLOBAL 0`、`tu_emit_cache_flush_ccu(TU_CMD_CCU_SYSMEM)`、sysmem resolves/unresolves、`CP_EVENT_WRITE7(CLEAR_RENDER_RESOURCE…)`）。
2. **MSAA / MRT 状态接线**：`tu6_emit_msaa` CRB 6 对 TPL1/GRAS/RB 的 `DEST_MSAA_CNTL`/`RAS_*`、`tu6_update_msaa`/`msaa_disable`、MRT UBWC 标志在 A7XX+ 的接线、`RB_CCU_CNTL`/`RB_CCU_CACHE_CNTL`、`RB_RENDER_CNTL` A7XX+ 空实现路径。
3. **LRZ 启用路径**（非 NULL view）与 `CP_COND_REG_EXEC` 谓词（store/load、`tu_lrz_after_bv`、`tu_lrz_before_tiles`）。
4. **描述符 → PM4 状态接线**（`descriptors_a825` → `SET_*_BUF` / bindless，`ubwc_a825` → 描述符字段）。
5. **`cffdump` 校验 + 真机 `[NM-V2]` 原生栈闭环**（T3 的 `NmV2Device` + 120 Hz GOP）。
