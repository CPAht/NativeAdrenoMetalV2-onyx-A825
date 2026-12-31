# T2 第七步：GMEM load/store 的 `CP_COND_REG_EXEC` 谓词体 + `FAST_STORE`/`NO_FAST_STORE` 选择（主机对拍）

> 目标机：onyx / SM8735 / Adreno 825 `0x44030000`（FD825）。
> 参考实现：Mesa `85fda3b36405` Turnip `src/freedreno/vulkan`。
> 本步结论：`tu_store_gmem_attachment`（A7XX+ 快路径）与 `tu_load_gmem_attachment` 的谓词括号、以及每 tile 选择 `FAST_STORE`/`NO_FAST_STORE` 的 `CP_REG_TEST`，已按位落实为 `store_load_pred_emit_a825`，并有「跑 Mesa 真实 placeholder+patch+空体回滚」的 oracle 逐字节对拍。
> **主机对拍通过 ≠ 真机跑通**；本步不含任何真机证据。

---

## 1. 为什么要这一步

T2 第四步（`docs/T2-gmem-tile-20261231.md`）已经发了 tile 级的 `CP_REG_TEST`（`emit_a825_cond_for_load_stores`），T2 第六步（`docs/T2-resolve-sysmem-20261231.md`）发了 `CP_REG_TEST` 的**生产端**（`tu7_set_pred_bit`）。缺的是**消费端**：把 GMEM 的 store / load blit 真正放进 `CP_COND_REG_EXEC` 谓词体里。缺了它，FDM（flexible dynamic mapping）路径下「快路径对齐的 tile 走 2D store、其余走 3D store」这件事在 IB 里根本没有分叉——快路径与慢路径会同时无条件执行，把 attachment 写两遍。

Mesa 的真实结构（`tu_clear_blit.cc:6255-6410`，A7XX+）：

```
[cond_store: PRED_TEST{                    // tu_begin_load_store_cond_exec(load=false)
   [has_fdm: FAST_STORE{ 2D store }]        // 对齐 tile
   [has_fdm: NO_FAST_STORE{ 3D store }]     // 未对齐 / 分辨率不匹配 tile
}]
```

两条路径**都写进同一条 IB**，由 `CP_REG_TEST` 在运行时按 tile 选一条——不是靠 CP 分支指令。这一点与「分两条 IB」的直觉不同，必须在发射器里如实建模。

## 2. 逐行转写

| Mesa 位置 | 行为 | 本仓实现 | dword |
|---|---|---|---|
| `tu_cs.h:496-521` `tu_cond_exec_start` | `pkt7(CP_COND_REG_EXEC,2)[cond, DWORDS=占位]` | `seq_cond_exec_pred`：DWORDS 由调用方一次算准，不写占位 | 3 = hdr + flags + dwords |
| `tu_cs.h:521-534` `tu_cond_exec_end` | `len = cur - dwords_idx - 1`；`len == 0` → 回退 3 dword 丢掉整包 | `a825_cond_exec_dwords(0) == 0`：空体直接不发，`Ok` 且 0 dword | 0 |
| `tu_cs.h:545-552` `tu7_set_pred_mask` | `CP_REG_TEST(3)[PRED_UPDATE\|SKIP_WAIT_FOR_ME, mask, val]` | `emit_a825_set_pred_mask` | 4 |
| `tu_cmd_buffer.cc:1828-1833` | 每 tile 一次 `CP_REG_TEST` 同时设 FAST / NO_FAST 位对 | 见下方「选择器」 | 4 |
| `tu_clear_blit.cc:5694-5721` `tu_begin/end_load_store_cond_exec` | `MODE(PRED_TEST)`，`PRED_BIT` 留 0 = `TU_PREDICATE_LOAD_STORE` | `emit_a825_cond_exec_load_store`（load / store 同字节；`load` 只影响 debug 探针） | 3 + body |
| `tu_common.h:152-161` | `LOAD_STORE=0`、`CB_ENABLED=2`、`FIRST_TILE=5`、`FAST_STORE=6`、`NO_FAST_STORE=7` | 复用 `A825PredicateBit`（T2.6 已建） | — |
| `tu_clear_blit.cc:6275-6301` | 快路径 `PRED_BIT(FAST_STORE)`；慢路径 `PRED_BIT(NO_FAST_STORE)` | `emit_a825_cond_exec_fast_store` / `_no_fast_store` | 3 + body |
| `tu_clear_blit.cc:6265-6410` | `use_fast_path && !fast_path_conditional` → 快路径后**直接 return**，慢路径不发 | 计划的 `InvalidArgument`：`slow_body_dwords != 0` 且 `!fast_path_conditional` | — |
| `tu_clear_blit.cc:6332` `assert(gmem_layout == AVOID_CCU)` | FDM 下 GMEM 布局必须是 AVOID_CCU | 计划字段 `gmem_layout_avoid_ccu`，不满足即 `InvalidArgument` | — |
| `tu_clear_blit.cc:5747-5800` | load 侧只有 `PRED_TEST` 外层，没有 fast/slow 分叉 | `emit_a825_gmem_load_pred_envelope` | 3 + body / body |

### 选择器（与 T2.4 的 `emit_a825_cond_for_load_stores` 分工）

- T2.4 的 `CP_REG_TEST` 用的是 **scratch-mem 源**，管的是「这条 IB 要不要做 load/store」；
- 本步的 `emit_a825_set_pred_mask(0xC0, 0x40 | 0x80)` 用的是 **PRED_UPDATE 直接改谓词寄存器**，管的是「同一 tile 的快 / 慢 store 谁生效」。

两者都落在 `CP_REG_TEST`，但 `SKIP_WAIT_FOR_ME` 与 `PRED_UPDATE` 组合、mask/val 语义不同，不能互相替代。

## 3. dword 预算

`a825_gmem_store_pred_dwords(plan)` 与 `a825_gmem_load_pred_dwords(plan)` 给出精确值，调用方据此做**单次** `ensure_budget`，一次预留、拒绝即 IB 不变：

| 情形 | 结构 | dword |
|---|---|---|
| `fast_path_conditional` + `cond_store`，快 2 / 慢 3 | `LOAD_STORE{FAST_STORE{2} NO_FAST_STORE{3}}` | 3 + (3+2) + (3+3) = 14 |
| `fast_path_conditional`，无 `cond_store` | `FAST_STORE{2} NO_FAST_STORE{3}` | 11 |
| `!fast_path_conditional` + `cond_store`，快 5 | `LOAD_STORE{5}` | 8 |
| 都没有，快 5 | 裸体 | 5 |
| load + `cond_load`，体 6 | `LOAD_STORE{6}` | 9 |
| load 无 `cond_load`，体 6 | 裸体 | 6 |

不变量：**每层括号 = 3 + 内层全部 dword**；空体 = 0。测试里对 4 种 store 组合逐项验证「emitted == plan dwords == 3×括号数 + body 数」。

## 4. 验证

| 项 | 规模 | 结果 |
|---|---|---|
| oracle `evidence/T2-store-load-pred/store_load_pred_oracle.cpp` | 328 行，实现 Mesa 真实 `tu_cond_exec_start/end`（占位 → 回填 → 空体 `resize(cur-3)`） | 生成 `store-load-pred-golden.txt`（40 行 / 13 用例） |
| golden 对拍 `tests/pm4_a825_store_load_pred_test.cpp` | 647 行，内嵌 golden | **13 用例 / 153 项逐 dword** 全 PASS |
| 负向 / 不变量 / 容量 / 切段 | 同文件 | **93 项** PASS：8 个谓词位、4 组合预算加法、10 类拒绝（零体/24 位溢出/无 open segment/空发射器/AVOID_CCU 违反/慢体越界/null body/超容量/不可分段）、body dword 不符报 `IoError`、`slow_body` 在该路径**不得被调用** |
| 变异测试 `tools/mutate_store_load_pred.py` | 20 个定点变异（谓词位、mask/val 顺序、DWORDS 差一、空体不回滚、外层丢、慢体丢、快括号无条件、早返回删掉、三条校验删掉、body 计数检查删掉、预算少 1、load 谓词丢、plan 公式丢外层） | **20/20 KILLED** |
| 全套 `tools/run_cpp_tests.py` | a740 + compiler_shim + a825 全块 | PASS（`evidence/T2-store-load-pred/run_cpp_tests.log`，62 行） |

oracle 的关键点：它**不**照抄发射器的「预算算准」写法，而是跑 Mesa 的占位+回填+回滚；两边字节相同，才说明「预算是 Mesa 的等价形式」，而不是「两边抄了同一个公式」。

## 5. 诚实边界（本步未做）

- **body 本身不是本模块的产物**：快路径 2D store 仍是 `blit_emit_a825` 的 `event_blit_*` 系列，慢路径 3D store（`store_3d_blit` + `RB_CLEAR_TARGET` 切换 + `RB_CNTL`/`GRAS_SC_BIN_CNTL` 重设）**仍未实现**；load 侧 3D blit（`load_3d_blit`）同样未实现。本模块只保证括号与 dword 账目，body 由调用方给，且会用 dword delta 校验调用方有没有说谎。
- `REG_COMPARE` / `RENDER_MODE` / `THREAD_MODE` 三种 `CP_COND_REG_EXEC` 模式未做（第二 dword 语义不同：`REG1` / mode mask）；并发 binning 握手（`REG_COMPARE` 时间戳）也仍空缺。
- `TU_DEBUG(LOG_SKIP_GMEM_OPS)` 的 `CP_MEM_TO_MEM` 探针（`tu_clear_blit.cc:5694-5721` 内 debug 分支）不发射。
- 未做 `cffdump` 对照、未上机；本步没有任何「GPU 真的按谓词跑了」的证据。
- `RB_CLEAR_TARGET` 在 store 前后的切换（Mesa `tu_clear_blit.cc:5950-5980`）属于慢路径，仍是 T2 欠账。

## 6. 这一步之后还缺什么（T2 剩余）

1. 慢路径 3D store / 3D load 的完整 PM4（含 `RB_CLEAR_TARGET` 切换、`SP_*` 全屏三角形、`RB_CNTL` 重设）。
2. LRZ 启用路径（非 NULL `lrz.image_view`：buffer/view/`GRAS_LRZ_CNTL`/fast-clear/`CP_RESOURCE_LIST`/`LRZ_CLEAR`/`LRZ_FLIP`/`tu_lrz_before_sysmem_br`）。
3. 并发 binning 握手（`tu7_emit_concurrent_binning_start/_sysmem/_gmem` 的 `CP_MODIFY_TIMESTAMP`/`CP_WAIT_TIMESTAMP`/`CP_WAIT_REG_MEM`/`CP_COND_REG_EXEC(REG_COMPARE)`/patchpoint 重定位）。
4. `r3d_ops` 着色器 unresolve（`dst_msaa > 1`）。
5. MRT / 描述符 → PM4 状态接线、`cffdump` 等价校验、`NmV2Device` 接线与 120 Hz GOP（T3）、真机 FPS/p99/长稳（T4）。
