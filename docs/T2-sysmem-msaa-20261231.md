# T2 第五步（下）：FD825 sysmem 3D 直接渲染框架与 MSAA/MRT 状态接线的 PM4 发射（Mesa 对拍，2026-12-31）

> 基线：Mesa `85fda3b36405bcaea8bffc64aa4f2651dc90770d`（FD825 `0x44030000`）。对拍源码：`src/freedreno/vulkan/tu_cmd_buffer.cc`（`tu6_emit_msaa<A8XX>` 1282-1303、`tu6_update_msaa<A8XX>` 1306-1320、`tu6_emit_render_cntl<A8XX>` 1086-1092、`tu6_emit_bin_size<A8XX>` 938-1004、`emit_rb_ccu_cntl<A8XX>` 600-625、`emit_vpc_attr_buf<A8XX>` 580-598、`tu_emit_cache_flush_ccu<A8XX>(TU_CMD_CCU_SYSMEM)` 701-752、`tu_emit_raw_event_write<A7XX+>` 155-189、`tu_set_render_mode<A8XX>` 303-325、`tu6_emit_window_scissor<A8XX>` 1129-1146、`tu6_emit_window_offset<A8XX>` 1148-1163、`tu7_emit_sysmem_render_begin_regs` 1540-1558、`tu6_sysmem_render_begin<A8XX>` 3247-3307、`tu6_sysmem_render_end<A8XX>` 3309-3355、`tu6_emit_sysmem_resolves` 1879-1923、`tu6_emit_sysmem_unresolves` 1926-1966）与 `src/freedreno/vulkan/tu_lrz.cc`（`tu_lrz_sysmem_begin/end` 861-915 → `tu_lrz_tiling_begin/end`，无 LRZ 图路径）；寄存器位域全部取自 pin 的 `adreno_pm4.xml.h` / `a6xx-pack.xml.h` / `a6xx.xml.h` / `a6xx_enums.xml.h`，sysmem CCU/VPC 配置取自链接的 Mesa `fd_dev_info_raw(0x44030000)` + `fd6_calc_gmem_cache_offsets(info, 0x260000, …)`（非硬编码猜测）。
> 全部结论来自本机 host 编译与运行；**主机对拍通过 ≠ 真机原生 A825 栈跑通**。本轮未上机、无 `cffdump`。

---

## 0. 结论先行

1. **sysmem 3D 直接渲染框架落地**：新增 `cpp/pm4-a825/include/pm4_a825/sysmem_emit_a825.hpp`（162 行）与 `src/sysmem_emit_a825.cpp`（416 行）：
   - `emit_a825_sysmem_bin_size`（`tu6_emit_bin_size<A8XX>` 的 sysmem 调用：bin 0×0、`RENDERING_PASS`、`LRZ_FEEDBACK_EARLY_Z_OR_EARLY_Z_LATE_Z`，**33 dword**）；
   - `emit_a825_sysmem_ccu`（`tu_emit_cache_flush_ccu<A8XX>(TU_CMD_CCU_SYSMEM)`：prev=`Gmem` **29** / `Unknown` **33** / `Sysmem` **0** dword；无 VPC 块 `Gmem` **6** dword）；
   - `emit_a825_sysmem_render_begin`（`tu6_sysmem_render_begin<A8XX>`：window scissor 6 + window offset 11 + sysmem bin size 33 + `RB_BUFFER_CNTL`/`RB_CLEAR_TARGET(SYSMEM)` 4 + `CP_SET_MARKER(RM6_DIRECT_RENDER)` 2 + `CP_SKIP_IB2_ENABLE_GLOBAL 0` 2 + CCU 切换 + `CP_SET_VISIBILITY_OVERRIDE 1` 2 + `CP_SET_MODE 0` 2 + GRAS/RB FOVEAT 4 = **95**（prev `Gmem` 含 VPC）/ **99**（prev `Unknown`）/ **66**（prev `Sysmem`）/ **72**（无 VPC 块）dword）；
   - `emit_a825_sysmem_render_end`（`tu6_sysmem_render_end<A8XX>`：`CP_SKIP_IB2_ENABLE_GLOBAL 0` + LRZ 禁用 CNTL 4 + `LRZ_CACHE_FLUSH` 2 + `CP_EVENT_WRITE7(4)` 清 render resource（onchip `TU_ONCHIP_CB_RESLIST_OVERFLOW=5`）= **13 dword**）；
   - `emit_a825_sysmem_resolve_begin`（**5** / 含深度 7 dword）、`emit_a825_sysmem_unresolve_begin`（**5** dword）、`emit_a825_sysmem_unresolve_end`（**5** / 含深度 9 dword）——resolves/unresolves 的 CCU 事件 + `CP_WAIT_FOR_IDLE` 前导/收尾（2D resolve 载荷不在本轮）。
2. **MSAA / MRT 状态接线落地**（同文件）：
   - `emit_a825_msaa`（`tu6_emit_msaa<A8XX>`：`CP_CONTEXT_REG_BUNCH` 6 对 TPL1/GRAS/RB 的 `RAS_MSAA_CNTL` + `DEST_MSAA_CNTL`，**13 dword**；`samples = log2(vk_samples)`，即 1→0 / 2→1 / 4→2 / 8→3；`msaa_disable |= (samples == MSAA_ONE)`，1× 恒置 DEST disable bit）；
   - `emit_a825_update_msaa`（`tu6_update_msaa<A8XX>`：`rasterization_samples == 0 → 1` 后同上，**13 dword**）；
   - `emit_a825_render_cntl`（`tu6_emit_render_cntl<A8XX>`：**空特化，0 dword**，保留 `NoOpenSegment` 契约）。
   - MRT 侧本轮接的是 MSAA 的 DEST/RAS 状态与 sysmem bin-size 的 `RB_MRT_GMEM_DIMENSION 0..7` CRB 项（全 0）；MRT UBWC 标志/格式状态（`descriptors_a825` → `RB_MRT_*`）属描述符→PM4 状态接线，仍未做（§4）。
3. **golden 逐 dword 对拍**：`tests/pm4_a825_sysmem_msaa_test.cpp`（947 行，内嵌 129 行 / 8,017 B `sysmem3d-golden.txt`）覆盖 **26 个用例 / 741 项检查**：8 个 MSAA 用例、2 个 `render_cntl` 空用例、1 个 sysmem bin size、4 个 CCU 切换、4 个 sysmem render begin、1 个 render end、5 个 resolve/unresolve 前导收尾、1 个 begin‖end 组合；每例逐 dword 比对并经 `pkt_is_type4`/`pkt_is_type7` 独立解码。另有 **178 项负向/不变量/容量/切段检查**。
4. **变异测试证鉴别力**：**27/27 KILLED**（`evidence/T2-sysmem-msaa/mutation-sysmem-msaa.log`，29 行 / 2,826 B）：log2 偏移、1× 未强制 disable、GRAS DEST disable 丢、update_msaa 0→2×、GRAS/RB bin-size render mode 或 LRZ feedback 改值、prev=Gmem 仍 clean、prev=Sysmem 不早退、CCU clean/invalidate 顺序、CCU 颜色/深度偏移互换、VPC attr CRB 少一对、VPC pos base 偏移错、BR 线程丢 `CONCURRENT_BIN_DISABLE`、`RM6_DIRECT_RENDER` 带 `USES_GMEM`、skip IB2 发 1、RB FOVEAT 省略、`RB_CLEAR_TARGET` 用 GMEM、scissor x2 差一、render end 丢 `CLEAR_RENDER_RESOURCE`、onchip 地址 5→4、resolve ds 条件取反、unresolve_end ds 顺序互换、begin 的 VPC 标志写死 true、begin `ensure_budget` 少留 1 dword、MSAA 校验放行 3、`render_cntl` 不检查开段。
5. **T2 仍未完成**：LRZ 启用路径（非 NULL view）、`resolve_sysmem` 的 2D copy 载荷、`CP_COND_REG_EXEC` 谓词（store fast/no-fast/cond store、`tu_lrz_after_bv`、`tu_lrz_before_tiles`）、blit 2D/3D 慢路径（`RB_CLEAR_TARGET` 切换 / `CP_BLIT` / 3D blit CS）、并发 binning 握手（`tu7_emit_concurrent_binning_*`）、FDM / subsampled metadata、autotune 回调、描述符→PM4 状态（含 MRT 格式/UBWC 标志）、`cffdump` 与真机（§4）。

---

## 1. Mesa 函数映射与 A8XX 真值

### 1.1 MSAA / render cntl（`sysmem_emit_a825.cpp`）

| Mesa 85fda3b 函数（行号） | 实现函数 | A8XX 包与要点 |
|---|---|---|
| `tu6_emit_msaa<A8XX>`（tu_cmd_buffer.cc:1282-1303） | `emit_a825_msaa(writer, vk_samples, msaa_disable)` | **13 dword**：`CP_CONTEXT_REG_BUNCH`(0xdc) cnt=12（`70dc800c`）+ 6 对 (reg, value)：`A6XX_TPL1_RAS_MSAA_CNTL` **0xb300** = samples、`A6XX_TPL1_DEST_MSAA_CNTL` **0xb301** = samples \| (disable<<2)、`GRAS_SC_RAS_MSAA_CNTL(A8XX)` **0x8232** = samples、`GRAS_SC_DEST_MSAA_CNTL(A8XX)` **0x8233** = samples \| (disable<<2)、`A6XX_RB_RAS_MSAA_CNTL` **0x8802** = samples、`A6XX_RB_DEST_MSAA_CNTL` **0x8803** = samples \| (disable<<2)。`samples = tu_msaa_samples(vk_samples) = __builtin_ctz(vk_samples)`（`enum a3xx_msaa_samples`：MSAA_ONE=0、TWO=1、FOUR=2、EIGHT=3）；`msaa_disable = msaa_disable \|\| (samples == MSAA_ONE)`。合法 `vk_samples` 仅 1/2/4/8（与 `tu_msaa_samples` 的 popcount==1 断言等价），其余 `InvalidArgument` |
| `tu6_update_msaa<A8XX>`（1306-1320） | `emit_a825_update_msaa(writer, rasterization_samples, msaa_disable)` | `samples = rasterization_samples ?: 1`，再按 `tu6_emit_msaa` 发 13 dword（`rasterization_samples == 0` → 1× 序列，DEST 强制 disable） |
| `tu6_emit_render_cntl<A8XX>`（1086-1092） | `emit_a825_render_cntl(writer)` | **空特化**：0 dword，返回 `Ok`（仍要求开段，否则 `NoOpenSegment`） |

### 1.2 sysmem 3D 直接渲染（`sysmem_emit_a825.cpp`）

| Mesa 85fda3b 函数（行号） | 实现函数 | A8XX 包与要点 |
|---|---|---|
| `tu6_emit_bin_size<A8XX>`（tu_cmd_buffer.cc:938-1004，sysmem 调用） | `emit_a825_sysmem_bin_size` | **33 dword**：`GRAS_SC_BIN_CNTL(A8XX)` 0x8231 = `0x30000000`（binw/binh 0、`RENDERING_PASS`=0 <<11、`force_lrz_write_dis=0`、`lrz_feedback_zmode_mask=EARLY_Z_OR_EARLY_Z_LATE_Z(3)` <<28、`cons_vis_in_binning/force_bi_dir_lrz_disable/bin_vrs_dis/force_lrz_dis=0`）；`RB_CNTL(A8XX)` 0x8800 = `0x30000000`（同 LRZ feedback、`force_lrz_write_dis=0`、`render_mode=0`）；CRB 13 对（`70dc001a`）：`TPL1_BIN_SIZE` 0xb304、`TPL1_A2D_BIN_SIZE` 0xb2d6、`SP_BIN_SIZE` 0xab06、`RB_MRT_GMEM_DIMENSION 0..7` 0x8930-0x8937、`RB_DEPTH_GMEM_DIMENSION` 0x8813、`RB_STENCIL_GMEM_DIMENSION` 0x8814，全部 0；`RB_RESOLVE_CNTL_3(A8XX)` 0x88d3 = 0。**A8XX pack 结构无 `buffers_location` 字段**（被忽略，Mesa 模板对 A8XX 不发 `BUFFERS_IN_SYSMEM` 编码） |
| `emit_rb_ccu_cntl<A8XX>`（600-625，sysmem） | `emit_a825_sysmem_ccu` 内 | pkt4 `RB_CCU_CACHE_CNTL(A8XX)` 0x88e5 = `0x00180118`：`color_offset>>12 = 0x118 << 0`、`color_cache_size FULL(0) << 14`、`depth_offset>>12 = 0x18 << 16`、`depth_cache_size FULL(0) << 30`。配置源：FD825 sysmem `fd6_gmem_config`（`color_ccu_offset=0x118000`、`depth_ccu_offset=0x18000`、fraction 0/0） |
| `emit_vpc_attr_buf<A8XX>`（580-598，`has_gmem_vpc_attr_buf=1`） | `emit_a825_sysmem_ccu` 内 | CRB **9 对**（`70dc8012` + 18 dword）：`VPC_ATTR_BUF_GMEM_SIZE` 0x9314=0x20000、`VPC_ATTR_BUF_GMEM_BASE` 0x9315=0x1c8000、`PC_ATTR_BUF_GMEM_SIZE` 0x9b16=0x20000、`VPC_POS_BUF_GMEM_SIZE` 0x9316=0xc000、`VPC_POS_BUF_GMEM_BASE` 0x9317=0x198000、`PC_POS_BUF_GMEM_SIZE` 0x9b17=0xc000、`VPC_BV_POS_BUF_GMEM_BASE` 0x9319=0x248000、`VPC_BV_POS_BUF_GMEM_SIZE` 0x9318=0x6000、`PC_BV_POS_BUF_GMEM_SIZE` 0x9b18=0x6000 |
| `tu_emit_cache_flush_ccu<A8XX>(TU_CMD_CCU_SYSMEM)`（701-752，`flush_bits==0`） | `emit_a825_sysmem_ccu(writer, prev, has_vpc_attr_buf)` | `prev==Sysmem` → **0 dword**；`prev==Gmem` → `CCU_INVALIDATE_COLOR`(25/0x19) 2 + `CCU_INVALIDATE_DEPTH`(24/0x18) 2 + `RB_CCU_CACHE_CNTL` 2 + `CP_THREAD_CONTROL(BOTH)` 2（`70970001 00000003`）+ VPC CRB 19 + `CP_THREAD_CONTROL(BR \| CONCURRENT_BIN_DISABLE)` 2（`70970001 08000001`，Mesa patchpoint 原值）= **29**（无 VPC 块 **6**）；`prev==Unknown` → 先 `CCU_CLEAN_COLOR`(33/0x21) 2 + `CCU_CLEAN_DEPTH`(32/0x20) 2 再同上 = **33** |
| `tu_emit_raw_event_write<A7XX+>`（155-189，`needs_seqno=false`） | `emit_event_seq` 内 | `CP_EVENT_WRITE7`(0x46) 2 dword：`70460001 <event>`；`CP_EVENT_WRITE7_0(.event, .write_src=EV_WRITE_USER_32B, .write_dst=EV_DST_RAM, .write_enabled=false)`；A7XX+/A8XX 事件表中 `CCU_*`、`CACHE_INVALIDATE7=51(0x33)`、`LRZ_CACHE_FLUSH=38(0x26)` 均为 `needs_seqno=false` 行 |
| `tu_set_render_mode<A8XX>`（303-325） | `emit_set_render_mode_seq` 内 | `CP_SET_MARKER`(0x65) 1 值：`A8XX_CP_SET_MARKER_0_MODE(RM6_DIRECT_RENDER)` \| `[USES_GMEM]` → `70e50001 00000001`（uses_gmem=false） |
| `tu6_emit_window_scissor<A8XX>`（1129-1146） | `emit_window_scissor_seq` 内 | **6 dword**：`GRAS_SC_WINDOW_SCISSOR_TL(A8XX)` 0x8235 / `_BR` 0x8236 同一 pkt4 对（`48823502 00000000 0ad304ff`：x2=1279=0x4ff、y2=2771=0xad3<<16）；`GRAS_A2D_SCISSOR_TL(A8XX)` 0x8507 / `_BR` 0x8508 同一 pkt4 对（`48850702 00000000 0ad304ff`） |
| `tu6_emit_window_offset<A8XX>`（1148-1163） | `emit_window_offset_seq` 内 | **11 dword**：CRB 5 对（`70dc800a`）：`A6XX_RB_WINDOW_OFFSET` 0x8890、`A6XX_RB_RESOLVE_WINDOW_OFFSET` 0x88d4、`SP_WINDOW_OFFSET(A8XX)` 0xab07、`A6XX_TPL1_WINDOW_OFFSET` 0xb307、`TPL1_A2D_WINDOW_OFFSET(A8XX)` 0xb2d1，全 0 |
| `tu7_emit_sysmem_render_begin_regs`（1540-1558） | `emit_sysmem_render_begin_regs_seq` 内 | **4 dword**：`RB_BUFFER_CNTL(A8XX)` 0x8812 = `0x3ff`（`.z_sysmem/.s_sysmem/.rt0_sysmem..rt7_sysmem = true`，pkt4 位域打包，不是裸值 0x3ff）；`RB_CLEAR_TARGET(A8XX)` 0x88e4 = `CLEAR_MODE_SYSMEM(0)` |
| `tu6_sysmem_render_begin<A8XX>`（3247-3307，no FDM / no LRZ 图 / `use_cb=false` / no autotune） | `emit_a825_sysmem_render_begin(writer, fb_w, fb_h, prev_ccu, has_vpc_attr_buf)` | 顺序：window scissor (0,0)-(fb_w-1,fb_h-1) 6 → window offset 0 11 → sysmem bin size 33 → sysmem begin regs 4 → `RM6_DIRECT_RENDER` 2 → `CP_SKIP_IB2_ENABLE_GLOBAL 0` 2 → CCU 切换（29/33/0/6）→ `CP_SET_VISIBILITY_OVERRIDE 1` 2 → `CP_SET_MODE 0` 2 → `GRAS_BIN_FOVEAT(A8XX, .binscaleen=false)` 2（`48820601 00000000`）+ `RB_BIN_FOVEAT(A8XX, .binscaleen=false)` 2（`4888f501 00000000`，`has_hw_bin_scaling=1`）。`tu_lrz_sysmem_begin`（`has_lrz_feedback=1` → `tu_lrz_tiling_begin`，无 LRZ 图）**0 dword**。fb 尺寸 1..16384、scissor BR ≤ 0x3FFF |
| `tu6_sysmem_render_end<A8XX>`（3309-3355，no resolves / no FDM / no autotune） | `emit_a825_sysmem_render_end(writer)` | **13 dword**：`CP_SKIP_IB2_ENABLE_GLOBAL 0` 2 → `tu_lrz_sysmem_end` → `tu_lrz_tiling_end` 无 LRZ 图：`GRAS_LRZ_CNTL(A8XX)` 0x8212=0（`enable=false`）2 + `GRAS_LRZ_CNTL2(A8XX)` 0x810b=0（`disable_on_wrong_dir=false, fc_enable=false`）2 + `LRZ_CACHE_FLUSH`(0x26) 2 → `CP_EVENT_WRITE7`(4) 5 dword：flags `0x09040001`（`DUMMY_EVENT` \| `EV_WRITE_USER_32B` \| `EV_DST_ONCHIP` \| `WRITE_ENABLED` \| `CLEAR_RENDER_RESOURCE=0x40000`，**无** `INC_BR_COUNT`）、onchip 地址 `TU_ONCHIP_CB_RESLIST_OVERFLOW=5`、0、0 |
| `tu6_emit_sysmem_resolves`（1879-1923，`resolve_count>0`） | `emit_a825_sysmem_resolve_begin(writer, resolve_depth_stencil)` | **5 / 7 dword**：`CCU_CLEAN_COLOR`(0x21) 2 [+ `CCU_CLEAN_DEPTH`(0x20) 2]、`CACHE_INVALIDATE7`(0x33) 2、`CP_WAIT_FOR_IDLE`(1 值) `70268000` |
| `tu6_emit_sysmem_unresolves`（1926-1966） | `emit_a825_sysmem_unresolve_begin` / `emit_a825_sysmem_unresolve_end(writer, unresolve_ds)` | 前导 **5**：`CCU_CLEAN_COLOR` 2 + `CACHE_INVALIDATE7` 2 + WFI 1；收尾 **5 / 9**：`CCU_CLEAN_COLOR`(0x21) 2 + `CCU_INVALIDATE_COLOR`(0x19) 2 [+ `CCU_CLEAN_DEPTH`(0x20) 2 + `CCU_INVALIDATE_DEPTH`(0x18) 2] + WFI 1 |

FD825 设备真值（`evidence/T2-a8xx-descriptors/gmem-probe.txt`、Mesa `freedreno_devices.py` FD825）：`has_lrz_feedback=1`（→ `force_lrz_write_dis=false`、sysmem `lrz_feedback=EARLY_Z_OR_EARLY_Z_LATE_Z`）、`has_hw_bin_scaling=1`（→ 发 GRAS/RB FOVEAT 复位）、`has_gmem_vpc_attr_buf=1`（→ CCU 切换内发线程控制 + VPC attr CRB）；`fd6_calc_gmem_cache_offsets(info, 0x260000, sysmem)` 给出全部 sysmem CCU/VPC 偏移与尺寸（§1.2 表）。全部寄存器 dword 由 pin 的 A8XX pack 宏（`GRAS_SC_BIN_CNTL(A8XX,…)`、`RB_CNTL(A8XX,…)`、`RB_CCU_CACHE_CNTL(A8XX,…)`、`VPC_*_BUF_GMEM_*(A8XX,…)`、`RB_BUFFER_CNTL(A8XX,…)`、`RB_CLEAR_TARGET(A8XX,…)`、`GRAS_BIN_FOVEAT(A8XX,…)`、`RB_BIN_FOVEAT(A8XX,…)`、`CP_EVENT_WRITE7_0(…)`、`CP_THREAD_CONTROL_0_THREAD(…)`、`A8XX_CP_SET_MARKER_0_MODE(…)`、`GRAS_SC/DEST_MSAA_CNTL(A8XX,…)`、`A6XX_TPL1/RB_*MSAA_CNTL(…)`）计算，未引用 A740/A750/A830 常量。

---

## 2. Golden 结构与 dword 常量

`oracle/sysmem_oracle.cpp`（578 行 / 21,523 B，转写自 `tu_cmd_buffer.cc` / `tu_lrz.cc`；设备真值来自链接的 `fd_dev_info_raw(0x44030000)` + `fd6_calc_gmem_cache_offsets(info, 0x260000, …)`），输出 `sysmem3d-golden.txt`（129 行 / 8,017 B，3 行头 + **26 个 `case`**）。

**MSAA / render_cntl（10 用例）**

| 用例 | 输入 | 13 dword |
|---|---|---|
| `msaa_1x` | samples=1, disable=false | `70dc800c 0000b300 00000000 0000b301 00000004 00008232 00000000 00008233 00000004 00008802 00000000 00008803 00000004`（DEST 强制 disable） |
| `msaa_2x` | 2, false | 6 对值全 `00000001` |
| `msaa_4x` | 4, false | 6 对值全 `00000002` |
| `msaa_8x` | 8, false | 6 对值全 `00000003` |
| `msaa_4x_disable` | 4, true | RAS=2、DEST=6（`2 \| 4`） |
| `msaa_1x_disable_input` | 1, true | 与 `msaa_1x` 相同（0 / 4） |
| `update_msaa_zero` | rasterization_samples=0 | 等于 `msaa_1x` |
| `update_msaa_4x` | 4 | 等于 `msaa_4x` |
| `render_cntl_binning` / `render_cntl_draw` | `emit_a825_render_cntl` | **0 dword**（`(empty)`） |

**sysmem bin size（1 用例，33 dword）**：`40823101 30000000 48880001 30000000 70dc001a 0000b304 00000000 0000b2d6 00000000 0000ab06 00000000 00008930 00000000 … 00008937 00000000 00008813 00000000 00008814 00000000 4088d301 00000000`。

**CCU 切换（4 用例）**

| 用例 | 长度 | 关键 dword |
|---|---|---|
| `ccu_sysmem_prev_gmem` | 29 | `70460001 00000019 70460001 00000018 4088e501 00180118 70970001 00000003 70dc8012 00009314 00020000 00009315 001c8000 00009b16 00020000 00009316 0000c000 00009317 00198000 00009b17 0000c000 00009319 00248000 00009318 00006000 00009b18 00006000 70970001 08000001` |
| `ccu_sysmem_prev_unknown` | 33 | 前置 `70460001 00000021 70460001 00000020`（clean color/depth）再接上表 |
| `ccu_sysmem_prev_sysmem` | 0 | `(empty)` |
| `ccu_sysmem_prev_gmem_novpc` | 6 | `70460001 00000019 70460001 00000018 4088e501 00180118` |

**sysmem render begin（4 用例）+ end（1）+ 组合（1）**：以 `sysmem_begin_prev_gmem`（95 dword）为例：`48823502 00000000 0ad304ff 48850702 00000000 0ad304ff`（scissor 1280×2772）+ `70dc800a` 5 对 0（window offset）+ 33 dword bin size + `48881201 000003ff 4888e401 00000000`（begin regs）+ `70e50001 00000001`（RM6_DIRECT_RENDER）+ `709d0001 00000000`（skip IB2）+ 29 dword CCU + `70640001 00000001` + `70e30001 00000000` + `48820601 00000000 4888f501 00000000`。`sysmem_begin_prev_unknown` 99、`sysmem_begin_prev_sysmem` 66（无 CCU 事件/线程/CRB）、`sysmem_begin_novpc_prev_gmem` 72（CCU 只 6 dword）。`sysmem_end` 13 dword：`709d0001 00000000 48821201 00000000 40810b01 00000000 70460001 00000026 70460004 09040001 00000005 00000000 00000000`。`sysmem_pass_begin_end_prev_gmem` = begin(95)‖end(13) = 108 dword。

**resolve / unresolve（5 用例）**：`resolve_begin_color` `70460001 00000021 70460001 00000033 70268000`；`resolve_begin_ds` 插 `70460001 00000020`；`unresolve_begin` 同 color 前导；`unresolve_end_color` `70460001 00000021 70460001 00000019 70268000`；`unresolve_end_ds` `70460001 00000021 70460001 00000019 70460001 00000020 70460001 00000018 70268000`。

---

## 3. Oracle、测试、变异与接线

- **oracle**：`evidence/T2-sysmem-msaa/sysmem_oracle.cpp`（578 行）在 host 上链接 Mesa `freedreno` 公共库（`libfreedreno_common.a` + `libmesa_util.a`），用 `fd_dev_info_raw(0x44030000)` + `fd6_calc_gmem_cache_offsets` 现算 FD825 sysmem 配置，以 pin 的 A8XX pack 宏逐行重放（`o_msaa_samples` 用 `__builtin_ctz` 复现 `tu_msaa_samples`；`o_emit_msaa`/`o_update_msaa`/`o_emit_render_cntl`/`o_emit_bin_size`/`o_emit_rb_ccu_cntl_sysmem`/`o_emit_vpc_attr_buf_sysmem`/`o_cache_flush_ccu_sysmem`/`o_sysmem_render_begin`/`o_lrz_tiling_end_no_image`/`o_sysmem_render_end`/`o_sysmem_resolve_begin`/`o_sysmem_unresolve_begin`/`o_sysmem_unresolve_end`），输出 `sysmem3d-golden.txt`（`./sysmem_oracle > sysmem3d-golden.txt`）。
- **测试**：`cpp/pm4-a825/tests/pm4_a825_sysmem_msaa_test.cpp`（947 行，内嵌 `sysmem3d-golden.txt`）。
  - **逐 dword 对拍（26 用例 / 741 项检查）**：对每个 `case` 逐 dword `expect_vec` + 期望长度常量 `expect_size` + 独立包结构解码（`pkt_is_type4`/`pkt_is_type7`，奇偶/长度越界检查）。
  - **负向 / 不变量 / 容量 / 切段（178 项检查）**：22 个 `constexpr` 常量/计数函数运行时复核（13/0/33/29/33/0/6/66/13/5/7/5/5/9，`a825_sysmem_ccu_dwords` 与 `a825_sysmem_render_begin_dwords` 的 95/99/66/72）+ 5 个 FD825 sysmem 配置常量；10 个入口在无 open segment 时全部 `NoOpenSegment` 且零写入；MSAA 负例 6（samples 0/3/6/16、update 3/16）+ 正例 6（1/2/8、update 0/2/8）；`render_cntl` 0 字成功；CCU 负例 2（prev=3、0xffffffff）+ 正例 3（Gmem/Unknown/Sysmem）；begin 负例 5（fb_w=0、fb_h=0、16385×、16385y、prev=3）+ 正例 2（1×1、16384×16384 边界）；结构不变量 5 组（4×+disable 的 6 对寄存器逐位 2/6/2/6/2/6 与 CRB 头 `…0c`；1× 强制 DEST disable=4；prev Sysmem 无 CCU 事件；prev Unknown 事件顺序 `0x21,0x20,0x19,0x18` 紧接 `4088e501`/`00180118`；render end flags `09040001` 无 `INC_BR_COUNT`、onchip 地址 5）；精确容量边界（msaa 13 in 12 拒/13 容、bin size 33 in 32 拒/33 容、ccu Gmem 29 in 28 拒/29 容、Unknown 33 in 29 拒、novpc 6 in 8 容、begin 95 in 94 拒/95 容、novpc 72 in 72 容、Unknown 99 in 99 容、Sysmem 66 in 66 容、Gmem 95 in 66 拒、end 13 in 12 拒/13 容、resolve ds 7 in 8 容、unresolve_end ds 9 in 8 拒/9 容；被拒调用 IB 不变）；切段/填充边界（`max=8` 下 nop 前缀后 CCU novpc 3/6 可切分、`resolve_begin` 4/5 可切分、`unresolve_end` 4/5 可切分；不可切 pass 内 5+5 → `UnsplitPass` 留 5 字、13+13 → `UnsplitPass` 留 13 字、`begin` 95 > 8 → `OutOfCapacity` 空 IB；`render_cntl` 在满段仍 Ok 0 字）。
  - **变异测试**（`evidence/T2-sysmem-msaa/mutation-sysmem-msaa.log`）：27 个定点变异 **27/27 KILLED**（M01–M04 MSAA、M05–M07 bin size、M10–M14 CCU/VPC/线程、M15–M19 render begin、M20–M21 render end、M22–M23 resolve/unresolve、M24–M25 begin 预算/标志、M26 MSAA 校验、M27 `render_cntl` 开段检查；清单见 §0.4）。
  - **接线**：`tools/run_cpp_tests.py` 的 `run_pm4_a825_tests` 增加 `pm4_a825_sysmem_msaa_test` 块（`ib_writer_a825.cpp + sysmem_emit_a825.cpp + test.cpp`，`-Wall -Wextra -Werror` + ASan/UBSan）；全套 `python3 tools/run_cpp_tests.py` PASS（日志 `evidence/T2-sysmem-msaa/run_cpp_tests.log`，56 行 / 4,992 B；此前各步测试全部保持 PASS）。
  - **求值顺序保证**：每个入口首行 `if (!writer.segment_open()) return EmitStatus::NoOpenSegment;`；所有参数/fb 尺寸/CCU 枚举校验在 `ensure_budget()` **之前**完成；单次调用一次 `ensure_budget` 预留整段 dword 数（`sysmem_ccu` 在 dwords>0 时预留），`ensure_budget` 先于任何写入；被拒调用 IB 不变。

**诚实说明**：oracle 是 Mesa 算法的带行号转写（Turnip 依赖完整 Vulkan 运行时，无法单独抽目标链接；但设备 props 与 `fd6_calc_gmem_cache_offsets` 直接链接 Mesa 公共库现算）。它能固定「实现 ↔ Mesa 序列一致」，检验力由 741 项 dword 检查、178 项负向/结构/容量/切段检查与 27 个变异测试佐证，**不能替代** Linux `cffdump` 或真机寄存器回读。

---

## 4. 诚实边界

1. **sysmem 直接渲染仅覆盖无 FDM / 无 LRZ 图 / `use_cb=false` / 无 autotune 路径**：`tu_lrz_sysmem_begin` 不发指令、`tu_lrz_sysmem_end` 走 NULL-LRZ 禁用+FLUSH 形态；未做 `tu7_emit_concurrent_binning_sysmem/gmem`（并发 binning 握手）、`autotune` 回调、`tu_emit_subsampled_metadata`（FDM）。`CP_THREAD_CONTROL(BR \| CONCURRENT_BIN_DISABLE)` 为 Mesa patchpoint 原值，CB 启用后的重定位补丁未建模。
2. **resolve/unresolve 只有 CCU 事件 + WFI 前导/收尾**：`resolve_sysmem`（`tu_clear_blit.cc:3959-4027`，`CP_BLIT`/`tu6_emit_blit` 的 2D copy 及其 `RB_A2D_*`/`CP_BLIT` 载荷）未转写；`tu6_sysmem_render_end` 传入的 resolves 回调体未发射，本模块只提供前导/收尾（由调用方决定是否穿插 2D copy）。
3. **MSAA/MRT 仅状态子集**：MSAA 只做 `tu6_emit_msaa`/`tu6_update_msaa` 的 6 对 RAS/DEST 寄存器与 `tu6_emit_render_cntl` 空特化；MSAA sample position/`RB_MSAA_SAMPLE_POS_CNTL`、MRT 格式/UBWC 标志/`RB_MRT_*` 描述符字段（`descriptors_a825` → PM4）、`RB_CCU_CNTL` 非 A8XX 形态、blend/ROP/color mask 等 draw state 未做；`RB_MRT_GMEM_DIMENSION 0..7` 仅在 sysmem bin-size 中按 Mesa 恒发全 0。
4. **无 `CP_COND_REG_EXEC` 谓词、无 blit 2D/3D 慢路径、无描述符→PM4 状态接线、无 `cffdump`/上机**：store fast/no-fast/cond store、`tu_lrz_after_bv`、`tu_lrz_before_tiles`、`tu_store_gmem_attachment` 的 `RB_CLEAR_TARGET` 切换 / `CP_BLIT` / 3D blit CS、间接绘制、`cffdump` 等价校验与真机原生栈闭环均未推进。

---

## 5. 下一步（T2 续）

1. **LRZ 启用路径**（非 NULL view）：`tu6_emit_lrz_buffer` 非零 CRB、`tu_lrz_tiling_begin/end` 的 `GRAS_LRZ_CNTL` 全字段、`LRZ_FEEDBACK`。`tu_lrz_after_bv`/`tu_lrz_before_tiles` 的 `CP_COND_REG_EXEC` 谓词与 `FIRST_TILE`/`CLEAR_LRZ_RESOURCE` 钩子已由 T2 第六步落地（见 [`T2-resolve-sysmem-20261231.md`](T2-resolve-sysmem-20261231.md)）；仍缺非 NULL LRZ 图的 buffer/view/CNTL/资源表。
2. **sysmem resolve 载荷**：`resolve_sysmem` 的 `CP_BLIT` 2D A2D 载荷（r2d_ops）已由 T2 第六步落地（`resolve_sysmem_emit_a825`：setup/coords/src/dst/run，见 [`T2-resolve-sysmem-20261231.md`](T2-resolve-sysmem-20261231.md)）；仍缺 `r3d_ops` 着色器 unresolve 与 store fast/no-fast 谓词。
3. **MRT / 描述符 → PM4 状态接线**：`descriptors_a825` 输出驱动 `RB_MRT_*`、`SP_FS_*`、`TPL1_*` 状态；MRT UBWC 标志与多点采样格式；`RB_CCU_CNTL`。
4. **blit 2D/3D 慢路径**（`tu_store_gmem_attachment` 的 `RB_CLEAR_TARGET` 切换、`CP_BLIT`、3D blit CS、`tu6_emit_blit_consts_load`）、并发 binning 握手、FDM（若后续需要）。
5. **`cffdump` 校验 + 真机 `[NM-V2]` 原生栈闭环**（T3 的 `NmV2Device` + 120 Hz GOP）。
