# T2.17 · A825 LRZ 缓冲布局与 fast-clear 尺寸（`lrz_layout_a825`）

日期：2026-12-31
约束：Mesa pin `85fda3b36405bcaea8bffc64aa4f2651dc90770d`；目标 GPU Adreno 825（`0x44030000`，SM8735 / onyx）。
性质：主机对拍（golden 由独立 Python 复算），**无真机、无 `cffdump`**。所有"一致"只证明**转写一致**，不证明硬件行为。

---

## 1. 为什么这一步是 T2.18 的前置

T2.12 的 `lrz_emit_a825` 已经把 `GRAS_LRZ_BUFFER_BASE / PITCH / FAST_CLEAR_BUFFER_BASE / DEPTH_BUFFER_INFO / CB_CNTL / SLICE_PITCH` 编成一个 17 dword 的 `CP_CONTEXT_REG_BUNCH`，但它的三个尺寸入参（`pitch`、`array_pitch`、`double_buffer_pitch`、`fc_offset`）一直是**调用方自己填的数**——本仓没有任何一处算出这些数。

`tu6_clear_lrz`（`tu_clear_blit.cc:2463-2505`，T2.16 §23 已纠错）要拿这些数去发两次 r2d Z16 清；算错就是**分配少、清多**——踩到相邻 GPU 资源。所以先把布局钉死，再谈清。

## 2. 真值来源（逐行转写清单）

| 规则 | 来源 |
|---|---|
| 块表 `lrz_block_sizes[4][4]` | `src/freedreno/fdl/freedreno_lrz_layout.h:118-131` |
| `blocks_w/blocks_h = ceil((w0+extra)/block)` | 同上 `:133-140` |
| `pitch = align(blocks_w * 8, 64)` | 同上 `:142` |
| `height = num_slices * blocks_h * 16` | 同上 `:143` |
| `slice_pitch = blocks_h * 16 * pitch * 2` | 同上 `:146` |
| `layer_size = slice_pitch * num_slices` | 同上 `:147` |
| `buffer_size = layer_size * array_layers` | 同上 `:148` |
| 缓冲数 `CHIP >= A7XX ? 2 : 1` | `src/freedreno/vulkan/tu_lrz.cc:134-150`（A8XX 走 2） |
| `clear_height = height * array_layers`，`(clear_height-1)>>14 > 0` ⇒ 整张 LRZ 关（total 0） | `freedreno_lrz_layout.h:150-160` |
| FC 1 bit / block：`nblocksx=ceil(ceil(w/8)/16)`、`nblocksy=ceil(ceil(h/8)/4)`、`fc=ceil(nbx*nby/8)*layers`，`>2048` ⇒ 0 | `fdl6_lrz_get_fc_size`，`freedreno_lrz_layout.h:56-75` |
| A8XX FC 重算：`fc_slice_pitch=align(slice_pitch*2/256,256)/8`、`fc_layer_pitch=align(fc_slice_pitch*num_slices,64)`、`fc=fc_layer_pitch*layers`，`>2048` ⇒ 0 | 同上 `:76-100` |
| FC 布局块 32576 B = fc1 4096 + fc2 4096 + metadata 4096 + wrdisbuf 4096 + compmaskidx 16192 | `src/freedreno/common/freedreno_lrz.h:112-190` |
| `lrz_size = buffer_size*2`；`fast_clear \|\| dir_tracking` ⇒ `fc_offset = base + lrz_size`，`lrz_size += 32576` | `tu_lrz.cc:152-170` |
| MSAA 超采样（Mesa `FALLTHROUGH`）：8x=宽×2 高×4、4x=宽×2 高×2、2x=仅高×2 | `freedreno_lrz_layout.h:78-95` |

## 3. 本轮自纠（一次）

**MSAA 超采样初版写错**：我先把 8x 写成"×4/×8"这类直觉值，实际 Mesa 是**只在宽上 ×2、在高上再 ×2（两次）**，4x 是宽 ×2 高 ×2，2x 只有高 ×2。按源码 `FALLTHROUGH` 链逐案改写。之所以必须严格照抄：MSAA 的宽高直接进 1 bit/block 计数，错一档就可能把 `fc_size` 从 0 翻成 2048（`4096x4096 s8` 就是靠这条边界用例把变异杀掉）。

## 4. 落地物

| 文件 | 内容 |
|---|---|
| `cpp/pm4-a825/include/pm4_a825/lrz_layout_a825.hpp` | `A825LrzLayoutParams`（`width0/height0/extra_width/extra_height/array_layers/samples/num_slices/enable_lrz_fast_clear/has_lrz_dir_tracking/base_offset`）、`A825LrzLayout`（`pitch/height/slice_pitch/layer_size/buffer_size/buffer_count/fc_size/fc_offset/total_size/clear_height`）、`A825LrzLayoutStatus{Ok,InvalidArgument,TooTallToClear}`、常量 `kA825LrzFcSizeLimit=2048`、`kA825LrzFcLayoutBytes=32576`、`kA825LrzBufferCount=2`、`kA825LrzMaxClearHeight=16384`、`kA825LrzPerSliceBlock{Width,Height}InTiles=8/16`、`a825_lrz_block()`、`a825_lrz_layout()` |
| `cpp/pm4-a825/src/lrz_layout_a825.cpp` | 全纯函数实现 + 9 条拒绝（`nullptr`/`w0==0`/`h0==0`/`layers==0`/`samples∉{1,2,4,8}`/`num_slices∉[1,4]`/extent 溢出） |
| `cpp/pm4-a825/tests/pm4_a825_lrz_layout_test.cpp` | **191 项断言**：13 组 golden（含 `tootall`、`fc=0` 两例）、块表逐行、extent 边界（`1024` vs `1025`）、FC 关闭/目录追踪/base_offset 三态、9 条拒绝 + "拒绝不写输出" |
| `tools/mutate_lrz_layout.py` | **20/20 killable 变异 KILLED + 1 等价证明** |
| `tools/run_cpp_tests.py` | 门控接入（a825 块内按 `src/lrz_layout_a825.cpp` 存在与否自门控），全套 **58 项 PASS exit 0** |
| `evidence/T2-lrz-layout/lrz_layout_oracle.py` | 独立 Python 复算（golden 的唯一来源） |
| `evidence/T2-lrz-layout/lrz-layout-golden.txt` | 13 + 3 组 golden 打印，含 `fc_slice_pitch`/`base_count` 中间量 |
| `evidence/T2-lrz-layout/fc-count-equivalence.txt` | 等价性扫描：`2,097,152` 点，0 分歧 |
| `evidence/T2-lrz-layout/{mutation-lrz-layout.log,run_cpp_tests.log}` | 变异与全套日志 |

## 5. golden（选取，单位字节）

| 用例 | pitch | height | slice_pitch | buffer_size | fc | fc_offset | total | clear_h |
|---|---|---|---|---|---|---|---|---|
| 1080×2400 s1 L1 sl2 | 128 | 608 | 77824 | 155648 | 192 | 311296 | 343872 | 608 |
| 1920×1080 s1 L1 sl2 | 128 | 288 | 36864 | 73728 | 128 | 147456 | 180032 | 288 |
| 2560×1440 s1 L6 sl2 | 192 | 384 | 73728 | 884736 | 1152 | 1769472 | 1802048 | 2304 |
| 1080×2400 s4 L1 sl2 | 192 | 1216 | 233472 | 466944 | 512 | 933888 | 966464 | 1216 |
| 1080×2400 s2 L1 sl2 | 128 | 1216 | 155648 | 311296 | 320 | 622592 | 655168 | 1216 |
| 1080×2400 s8 L1 sl2 | 192 | 2400 | 460800 | 921600 | 960 | 1843200 | 1875776 | 2400 |
| 4096×4096 s8 L1 sl2 | 512 | 4096 | 2097152 | 4194304 | **0** | 8388608 | 8421184 | 4096 |
| 1024×4608 s1 L1 sl3 | 64 | 1728 | 73728 | 221184 | 320 | 442368 | 474944 | 1728 |
| 8192×8192 s1 L2 sl2 | 512 | 2048 | 1048576 | 4194304 | **0** | 8388608 | 8421184 | 4096 |
| 4096×16384 s1 L1 sl2 | 256 | 4096 | 1048576 | 2097152 | 2048 | 4194304 | 4226880 | 4096 |
| 8192×8192 s1 L9 sl2 | — | — | — | — | — | — | **0（too tall）** | 18432 |
| 1000×1000 s1 L1 sl2 extra(64,32) | 128 | 288 | 36864 | 73728 | 128 | 147456 | 180032 | 288 |

`clear_h <= 16384` 这条件对应 Mesa 的 `(clear_height-1)>>14`——**超了就不开 LRZ**，因为 `GRAS_LRZ_DEPTH_CLEAR` 的清除是"一次清整张"，硬件字段宽度吃不下更高的图。8192×8192 的 9 层正好越过这条线（18432），8 层正好在线上（16384），两个都进了测试。

## 6. 变异结果（20/20 + 1 等价）

KILLED：块表行索引、样本索引进位、每 slice 块宽/高（8/16）、`pitch` 64 对齐、`slice_pitch` 步长（×2→×4）、`layer_size` 漏乘 slices、缓冲数 2→1、`clear_height` 上限（16384→32768）、FC 上限（2048→4096）、FC 布局块（32576→20480）、FC slice 对齐（256→128）、FC layer 补（64→32）、忽略 `dir_tracking`、忽略 `enable_lrz_fast_clear=false`、too-tall 不 bail、`buffer_size` 漏乘 layers、忽略 `extra_width`、忽略 `extra_height`、extent 溢出检查删除。

**等价（`M12_fc_supersample_8x`，从 `MUTATIONS` 移到 `EQUIVALENT_MUTATIONS`）**：把 8x 的第二次 `*2` 删掉只缩小 1 bit/block 计数；这个计数在结果里的**唯一作用**是过不过 2048 上限，而过了之后 FC 一律被 slice-pitch 推导值替换。扫描 `num_slices 1..4 × samples {1,2,4,8} × w,h 64..8192 step 64 × layers 1..8 = 2,097,152` 点，`fc_size` 分歧 **0**。这条按 T2.12 立的规矩：**等价要说清"为什么等价 + 用什么扫的"，不能默默算过**。

变异过程中补出的两个测试缺口（都是补用例而不是放宽断言）：
1. `4096x4096 s8`：没有这条，8x 的宽高缩放错误不会翻过 2048 上限，`M12` 的邻居们就有活路。
2. `extra_width/extra_height`：原测试一条都不带 extra，导致 `M19/M20` 只靠"溢出检查"被杀。补 `test_extents()` 后 `1000×1000 + (64,32)` 走完整块数，两个变异都真杀。
3. `1024x4608 sl3`：`fc_slice_pitch` 的 256 对齐只有在 slice 数不为 2 时才不会被后续 64 字节补齐吃掉——`M13` 就是靠这条才死。

## 7. 诚实边界

- **无真机**：`pitch/height/fc_size` 全是 Mesa 侧的算术，硬件是否真按这个 extent 清、`GRAS_LRZ_PITCH` 是不是吃 `pitch*2`（`tu_lrz.cc:142` 写 `lrz_pitch * sizeof(uint16_t)`），本仓**没有硬件证据**，只有源码一致。
- **golden 与实现同源**：Python oracle 与 C++ 都出自我对同一批源码的读法，一致只排抄写错误、不排误读。真正的外部核对要等 `cffdump` 或真机。
- **`buffer_count=2` 的依据**是 `tu_lrz.cc:134-150` 的 `CHIP >= A7XX` 分支；A8XX 具体是不是也双缓冲，本仓按"≥A7XX"照抄，**未验证**。
- **`clear_height` 上限 16384** 是 Mesa 自己的保护（注释指向 `GRAS_LRZ_DEPTH_CLEAR` 的字段宽度），本仓照抄为 `TooTallToClear` 并把 `total_size` 归零，**不是**我们选的策略。
- **不覆盖**：`lrz_dir_tracking` 的目录缓冲（`has_lrz_dir_tracking` 只当开关用，不建模其布局）；UBWC/CCU 对 LRZ 的影响；`dirty_lrz_fc`；`tu_lrz_tiling_end` 的 flip。
- **未接线**：本函数目前没有任何调用方——`lrz_emit_a825` 的三个尺寸入参仍是 caller 给。T2.18 才会把 `a825_lrz_layout()` 的输出灌进 `lrz_emit_a825` 与 r2d 清。

## 8. 下一步（T2.18）

`tu6_clear_lrz` 的 r2d 路径（**不是** `blit_emit_a825` 的 r3d/RB_RESOLVE）：`FD_CACHE_CLEAN` → 对 `buffer_count` 个 LRZ 缓冲各一次 `r2d_setup_common` + `r2d_clear_value(0)` + `r2d_coords(extent=lrz_pitch × lrz_height*layers)` + `r2d_dst_buffer(lrz_offset + i*buffer_size, pitch=lrz_pitch*2, PIPE_FORMAT_Z16_UNORM)` + `r2d_run(CP_BLIT/SCALE)` + `r2d_teardown`（`tu_clear_blit.cc:607-756`），收尾 `CCU_CLEAN_COLOR|CACHE_INVALIDATE|WAIT_FOR_IDLE`。T2.17 的输出就是这一串的 `dst` 与 `extent`。
