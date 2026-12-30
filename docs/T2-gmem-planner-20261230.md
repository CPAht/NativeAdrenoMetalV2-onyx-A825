# T2 第二步：FD825 GMEM tile / VSC binning planner（Mesa 对拍，2026-12-30）

> 基线：Mesa `85fda3b36405bcaea8bffc64aa4f2651dc90770d`（FD825 `0x44030000`）。对拍源码：`src/freedreno/vulkan/tu_pass.cc`（`tu_gmem_alloc` / `tu_render_pass_gmem_config`）、`src/freedreno/vulkan/tu_util.cc`（tile layout、divide_tile、VSC pipe layout、pipes、binning、`tu_framebuffer_get_tiling_config`）、`src/freedreno/common/fd6_gmem_cache.h` + `freedreno_devices.py:1396-1428`（设备常数）。
> 全部结论来自本机 host 编译与运行；**主机对拍通过 ≠ 真机原生 A825 栈跑通**。本轮未上机、无 `cffdump`。

---

## 0. 结论先行

1. **GMEM 常量同步完成**：`NM_A825_GMEM_USABLE_BYTES` 由旧推算 `0x23B000` 更正为 Mesa FD825 真值 `0xF0000`（983,040 B）；`cpp/pm4-a825/include/pm4_a825/pm4_a825_hw.h`、`tests/pm4_a825_test.cpp`、`rust/metal-plan/src/layout.rs` 三处同步并注明出处；`run_cpp_tests.py` 全套 PASS，`cargo test --workspace` **140 项全 ok**。
2. **`gmem_a825` planner 落地并对拍**：`cpp/pm4-a825/include/pm4_a825/gmem_a825.h`（145 行）+ `src/gmem_a825.cpp`（451 行）完整移植 Mesa `tu_render_pass_gmem_config` + `tu_tiling_config_*`；`tests/pm4_a825_gmem_test.cpp` 对 33 个 FD825 pass golden、**31,943 项检查逐字段一致**，另有负例、helper、carveout 一致性检查与结构不变量。
3. **变异测试证鉴别力**：把 GMEM block 分配的 `& ~(align-1)` 对齐掩码去掉，用例 4 `1280x2772_bgra8_d32s8_msaa4` 立即报 `att1.stoff[layout=0]: got=901120 exp=884736`（rc=1）；记录于 `evidence/T2-gmem-planner/mutation-gmem.log`。
4. **规划内容覆盖**：FULL 与 AVOID_CCU 两个 GMEM layout；附件分配共享（同 cpp / 最接近更大 cpp）；D32S8 独立 stencil 分配（cpp = samples）；`gmem_pixels` 与逐附件 offset；layers>1 的 `tile_align_h` 移位；tile 宽度遍历与最均衡选择；VSC pipe0/pipe_count/32 pipe 配置字（`A6XX_VSC_PIPE_CONFIG_REG_*` + `CP_SET_BIN_DATA5_0_VSC_SIZE`）；`binning_useful/possible`；divisor 2..6 的细分与回退规则。
5. **T2 仍未完成**：planner 只产出数值（tile 尺寸、偏移、pipe 配置），**尚未发射 PM4**（`SET_BIN_SIZE` / `VSC_PIPE_CONFIG` / binning pass / `sysmem_3d` / MSAA/MRT 状态包 / 描述符→state 接线都未做）；未上机、无 `cffdump`。

---

## 1. GMEM 常量同步（T2.2 首项）

| 位置 | 旧值 | 新值 | 依据 |
|---|---|---|---|
| `cpp/pm4-a825/include/pm4_a825/pm4_a825_hw.h` `NM_A825_GMEM_USABLE_BYTES` | `0x0023B000` | `0x000F0000` | `0x260000 − 4×(0x40000 depth CCU + 0x4000 color CCU + 0x6000 VPC pos + 0xC000 VPC attr + 0x6000 VPC bv_pos) = 0xF0000` |
| `cpp/pm4-a825/tests/pm4_a825_test.cpp` | 断言等于 `0x23B000` | 断言等于 `0xF0000` 且等于上述公式 | 同上；防止再漂移 |
| `rust/metal-plan/src/layout.rs` `ADRENO825_GMEM_USABLE_BYTES` + 单测 | `0x0023_B000` | `0x000F_0000` | 注释写明出处与旧值漏算项（4×256 KiB depth CCU 等） |

FD825 常数来自 `fd_dev_info_raw(0x44030000)` 实测（`evidence/T2-a8xx-descriptors/gmem-probe.txt`，本轮补打 `gmem_align=16x4`）：

```text
chip=8 num_ccu=4 num_slices=2 tile_align=64x32 tile_max=16384x16384 vsc=32 cs_shared=32768 gmem_align=16x4
props: sysmem cc=131072 dc=262144 attr=131072 pos=49152 bvpos=24576
props: gmem   cc=16384  dc=262144 attr=49152  pos=24576 bvpos=24576 frac c=3 d=0
gmem=2490368 -> usable_gmem=983040 (0xf0000)
  gmem:   depth_ccu_off=983040  color_ccu_off=2031616 vpc_pos_off=2097152/24576 vpc_attr_off=2195456/49152 vpc_bvpos_off=2392064/24576 dcsz=262144 ccsz=16384
  sysmem: depth_ccu_off=98304   color_ccu_off=1146880 vpc_pos_off=1671168/49152 vpc_attr_off=1867776/131072 vpc_bvpos_off=2392064/24576 dcsz=262144 ccsz=131072
```

同步后的门禁：

- `python3 tools/run_cpp_tests.py` → 全 PASS（a740 / compiler_shim / a825 hw / emitter / descriptors / ubwc / gmem / C11 ABI；日志 `evidence/T2-gmem-planner/run_cpp_tests.log`）
- `cargo test --workspace --offline` → **140 passed**（backend-linux-msm 2、backend-xnu-adreno 29、harness-host 7、metal-plan 52、native-metal-schema 4、native-metal-v2-ffi 44、runner-tablet 2；日志 `evidence/T2-gmem-planner/cargo-test.log`）
- `verify_rust_cpp_e2e.py` 仍因本机无 `cffdump` 报错（既有限制，未伪报 PASS）

---

## 2. Planner 算法与 Mesa 对应

| Mesa 函数（85fda3b） | `gmem_a825.cpp` 对应 | 说明 |
|---|---|---|
| `tu_pass.cc:732-758 tu_gmem_alloc` | `plan_gmem_alloc` | 跨 subpass 范围不重叠时共享分配：优先同 cpp，否则最接近的更大 cpp，扩展 subpass 范围 |
| `tu_pass.cc:772-899 tu_render_pass_gmem_config` | `compute_gmem_config` | 两 layout（FULL/AVOID_CCU）循环；D32S8 追加 stencil 分配（cpp = samples）；`gmem_size = FULL ? usable_gmem : color_ccu_offset`；`gmem_align = 8×64×32 = 0x4000`；按 cpp 比例分块并 `align = max(1, cpp>>3)` 对齐；`pixels = min(nblocks×gmem_align/cpp)`；不可行 → `gmem_pixels = 0` |
| `tu_util.cc:228-355 tu_tiling_config_update_tile_layout` | `update_tile_layout` | layers>1 且 `min_layer_stride = 32×64×min_cpp` 非 4 KiB 对齐时把 `tile_align_h` 左移；宽度从 `tile_align_w` 步进到 `min(tile_max_w, align_npot(w, tile_align_w))`；`height = gmem_pixels/(width×layers)` 截到 `min(tile_max_h, align(h, tile_align_h))` 并向下对齐；tile 数最少优先、并列取更方正者；再按 tile 数回算均衡高度 |
| `tu_util.cc:358-367 is_hw_binning_possible` | `is_hw_binning_possible` | `pipe0.w × pipe0.h <= 32` |
| `tu_util.cc:369-412 tu_tiling_config_divide_tile` | `divide_tile` | divisor 2..6 从 **level-1 base** 细分，clamp 到对齐下限（宽度向下 npot 对齐、高度向下 pot 对齐），重算 tile_count |
| `tu_util.cc:414-461 tu_tiling_config_update_pipe_layout` | `update_pipe_layout` | 从 `pipe0 = 1×1` 开始，`pipe_count` 乘积 > 32 时交替增大 `pipe0.w` / `pipe0.h`；`used_pipes = pipe_count_w × pipe_count_h` |
| `tu_util.cc:463-504 tu_tiling_config_update_pipes` | `update_pipes` | 每 pipe 写 `A6XX_VSC_PIPE_CONFIG_REG_X/Y/W/H` 与 `CP_SET_BIN_DATA5_0_VSC_SIZE(pipe_w×pipe_h)`（末列/末行取 `last_pipe`）；尾后 `pipe_config` 清零；`!binning_possible` 直接返回（保留从 base 继承的旧配置，行为与 Mesa 一致） |
| `tu_util.cc:506-516 tu_tiling_config_update_binning` | `update_binning` | `binning_useful = tiles > 2` |
| `tu_util.cc:517-590 init/get_tiling_config` | `init_tiling` / `ensure_divisors` | divisor 2..6 逐层：细分 → pipe/binning → 若 `!possible` 或 `binning_useful && !binning_possible` 或 `tiles > 100` 则回退到上一层 |

FD825 下的关键数值（golden 实例，`evidence/T2-gmem-planner/gmem-planner-golden.txt`）：

| pass（FULL layout） | gmem_pixels | tile | tiles | pipes | 备注 |
|---|---:|---|---|---|---|
| 1280×2772 RGBA8 | 245,760 | 256×928 | 5×3=15 | pipe0 1×1，15 pipes | 60 blocks×0x4000 = 983,040 B |
| 1280×2772 RGBA8 + D32F | 122,880 | 1280×96 | 1×29=29 | 29 pipes | 两附件各 30 blocks |
| 1280×2772 BGRA8 + D32S8 MSAA4 | 18,432 | 64×288 | 20×10=200 | pipe0 3×3，28 pipes（含 8 个部分 pipe） | stencil 独立 offset 884,736 |
| 1280×2772 8×RGBA32F MSAA4（8 MRT，cpp 64） | **0（不可行）** | `~0×~0` | 1×1 | 0 | FULL 60 blocks 不够；AVOID_CCU（124 blocks）可行：gmem_pixels 2048，offset 0/131072/…/1703936 |
| 1280×2772 全 sysmem 附件 | 1,048,576 | 1280×704 | 1×4 | 4 pipes | Mesa `cpp_total==0` 路径，min_cpp = UINT32_MAX |
| 128×128 R8 layers=6 | 983,040 | 128×128 | 1×1 | 1 pipe | `binning_useful=0`；`min_layer_stride = 32×64×1 = 2048` 非 4K 对齐 → `tile_align_h` 移为 64（见 `1280x2772_r8_layers2_cpp1`） |

**AVOID_CCU 语义按 Mesa 原样**：`gmem_size = config_gmem.color_ccu_offset = 0x1F0000`（124 blocks），比 FULL 的 `usable_gmem 0xF0000`（60 blocks）更大；这是 Mesa `tu_pass.cc:847-848` 的既定行为，不自行「修正」。

接口（C11/C++20 ABI，`pm4_a825_hw.h` 的 FD825 真值被复用并新增 carveout 常量）：

- `nm_a825_plan_gmem(params, out_plan)`：校验 null / 宽高 0 或 >16384 / layers 0 或 >2048 / attachment_count 0 或 >8 / gmem 附件 cpp 0（INVALID_ARGUMENT）、cpp>256 / samples∉{1,2,4,8}（UNSUPPORTED_FEATURE）；sysmem 附件（`in_gmem=0`）按 Mesa 忽略其 cpp/samples；输出 `NmA825GmemPlan`（tile_align_w/h、min_cpp、gmem_align、gmem_align_w/h=16/4、两 layout 的 gmem_pixels/gmem_bytes_used、逐附件 offset 与 stencil offset（-1 表示未分配/布局不可行）、`tiling[2][6]`）。
- `nm_a825_gmem_tiling_for_divisor(plan, layout, divisor)`：越界/空指针返回 NULL。
- `nm_a825_gmem_layout_budget_bytes(layout)`：FULL→`0xF0000`，AVOID_CCU→`0x1F0000`，其他 0。

---

## 3. Oracle 与测试

`oracle/gmem_oracle.cpp`（543 行，`evidence/T2-gmem-planner/gmem_oracle.cpp`）是 Mesa `tu_pass.cc` / `tu_util.cc` 相关函数的逐行转写，设备常数（`tile_align 64×32`、`tile_max 16384`、`num_vsc_pipes 32`、`gmem_align 16×4`、`usable_gmem 0xF0000`、`color_ccu_offset 0x1F0000`）由**链接的 Mesa** `fd_dev_info_raw(0x44030000)` + `fd6_calc_gmem_cache_offsets` 实时给出；VSC 配置字由生成的 `a6xx.xml.h` / `adreno_pm4.xml.h` 宏计算。`oracle/build.sh` 已加入 `gmem_oracle` 构建目标。

**诚实说明**：与描述符/布局 oracle（直接链接 Mesa `fd6_view.cc` / `fd6_layout.c` 目标文件）不同，Turnip 的 `tu_pass.cc` / `tu_util.cc` 依赖完整 Vulkan 运行时，无法抽出单独目标文件在 host 链接；因此 `gmem_oracle.cpp` 是**算法转写**（带 Mesa 行号），设备常数来自真实 Mesa 二进制。它的作用是固定「实现 ↔ Mesa 算法」一致性，检验力由变异测试与 33 个用例的边界覆盖佐证，**不能替代**将来 Linux 侧用 `cffdump` 或真机 `[NM-V2]`/寄存器回读的交叉验证。

测试 `tests/pm4_a825_gmem_test.cpp`（1752 行，内嵌 192 KB golden）：

- 33 个 pass 用例 × 2 layout × 6 divisor：每项检查 `possible`、`tile_w/h`、`tile_count_w/h`、`binning_useful/possible`、`pipe0`、`pipe_count`、`used_pipes`、32×`pipe_config`、32×`pipe_sizes`（**逐 32 个入口全比**，能捕获 divisor 细化后从 base 继承的陈旧 pipe 配置），以及 `tile_align_w/min_cpp/gmem_align`、`gmem_pixels`、`gmem_bytes_used`、逐附件 offset/stencil offset；合计 31,943 项。
- 结构不变量：`possible` 时 `tile_w % tile_align_w == 0`、`tile_h % 32 == 0`、`binning_useful == (tiles > 2)`、`used_pipes <= 32`。
- 负例：null/宽高为 0 或越界（16385）/layers 0 或 2049/attachment_count 0 或 9/gmem cpp 0/cpp 257/samples 3、16；sysmem 附件 cpp 0 + samples 3 合法并走 `cpp_total==0` 路径；divisor 查询越界；budget helper；GMEM 与 SYSMEM 五段 carveout 首尾相接的常量一致性断言。
- 用例矩阵覆盖：1280×2772 竖屏（RGBA8 / +D32F / 2 MRT / 4 MRT / MSAA4 / MSAA4+D32F / 8 MRT 不可行 / 混合 gmem+sysmem / layers2、layers6 / R8 cpp1 layers2）、1920×1080、2772×1280 横屏、256×256、64×64、1×1、4096×4096、64×16384、16384×64、512×512 分配共享（同 cpp 与 8→4 cpp 复用）、640×480 R8+D32S8 MSAA2、320×240 3MRT MSAA2、2048×2048 D32S8、全 sysmem（layers1/2）。

---

## 4. 诚实边界

1. **只做规划，不发 PM4**：`gmem_a825` 输出数值计划；`SET_BIN_SIZE` / `VSC_PIPE_CONFIG` / binning pass / `RB_RESOLVE_*` / GMEM store-load 状态包、`sysmem_3d`、MSAA/MRT、描述符→state 接线仍是 T2 余项。`cpp/pm4-a825` 发射器仍停留在 S5 的 39 dword sysmem A2D clear。
2. **Oracle 是转写不是链接**：见 §3；设备常数与 VSC 寄存器宏来自 Mesa，但 tile/pipe 算法本身是转写，需未来 `cffdump`/真机交叉确认。
3. **FDM 不建模**：`has_fdm = 0`、`max_tile_{w,h}_constraint = ~0`（Native Metal 无 Vulkan fragment density map / 无 framebuffer tile 约束 API）。
4. **divisor 懒初始化差异**：Mesa `fb->initd_divisor` 为跨 layout 共享的簿记字段（先请求 layout A 的 divisor 会跳过 layout B 的同层初始化——疑似 Mesa 潜在缺陷）；本实现与 oracle 都按 layout 独立推进，算法逐层一致，文档记录该差异。
5. **空 attachment_count 被拒**：Mesa 对 `attachment_count == 0` 的 pass 走未初始化路径；本 planner 明确返回 INVALID_ARGUMENT（空 pass 不应做 GMEM 规划）。
6. **UBWC5 flag / 布局未与 planner 联动**：`ubwc_a825` 计算的是图像层布局；GMEM tile 预算按 `cpp` 计费（Mesa 同样按 `att->cpp`），尚未把 UBWC meta 开销模型化进 GMEM planner（Mesa 也不在 `gmem_pixels` 里单独计 UBWC flag）。
7. **未上机、无 `cffdump`**：`verify_rust_cpp_e2e.py` 在本机因缺 `cffdump` 失败，不是 PASS。

---

## 5. 下一步（T2 续）

1. **GMEM binning 的 PM4 发射**：把 planner 输出（`tile_w/h`、`pipe_config[]`、`pipe_sizes[]`）接入 A8XX 发射器（binning pass begin/end、`VSC_PIPE_CONFIG`、`SET_BIN_SIZE`、tile begin/end、resolve），寄存器用 pin 的 `a6xx.xml.h`/`a8xx` 生成头，逐字段断言；**（2026-12-30 T2 第三步已完成 binning pass begin/end、`VSC_PIPE_CONFIG`、两种 `SET_BIN_SIZE`、window scissor/offset 与 hw/no-hw tile select，见 [`T2-gmem-emit-20261230.md`](T2-gmem-emit-20261230.md)；tile begin/end 余项与 resolve/store 仍待做）**
2. **`sysmem_3d`**（对照 `cpp/pm4-a740/src/sysmem_3d.cpp` 5335 行，按 A8XX 真值重写）与 **MSAA/MRT** 状态；
3. **描述符 → PM4 state 接线**：把 `descriptors_a825` 的 64B/16B 描述符写入 `SET_*_BUF` / bindless 表，`ubwc_a825` 的输出接描述符布局字段；
4. Linux 侧 `cffdump` 校验 + 真机 `[NM-V2]` 原生栈闭环（T3）。
