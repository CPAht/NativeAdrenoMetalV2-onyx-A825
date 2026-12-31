# T2.9b · patchpoint / control-point 回填（`ib_patchpoint_a825`）+ `IbWriter::patch_u32`

日期：2026-12-31
性质：纯主机、离线、无真机、无 cffdump。范式同前：读 Mesa 逐行转写 → oracle 跑 Mesa 真实字段宏与真实 `pm4_pkt7_hdr` → golden 逐 dword 对拍 → 负向/不变量/容量/切段 → 变异全杀 → 诚实边界。

---

## 1. 为什么这一步非做不可

前面 12 个发射模块有个共同前提：**每个 dword 在发射时就知道真值**。并发 bin（CB）把这个前提打破了一半。

Mesa 在发射时并不知道「这个 command buffer 到底能不能和别的 BV 并发跑」——那要等到 `vkQueueSubmit()` 把若干个 cmdbuf 排到一起才决定。于是 Turnip 的做法是：

1. 发射时先写一个**保守占位值**（`CP_THREAD_CONTROL(BR) | CONCURRENT_BIN_DISABLE`，"别并发"）；
2. 把「这个词在第几个 dword」记进 `cmd->cb_control_points`；
3. `tu_queue_submit()` 里从后往前遍历控制点，按 CB_ENABLED / BARRIER 的先后决定这一处写 `patch_value`（允许并发）、写回 `original_value`（恢复占位）、还是**原样不动**（one-time submit 且无 CB）。

同一套机制还有第二种形状：`tu_cs_patchable_start/end` 用 `CP_NOP` 的**包头**做开关——把包头从 `CP_NOP(0)`（后面 dword 照常执行）改成 `CP_NOP(n)`（后面 n 个 dword 被当 NOP 吃掉），就等于「整段搬出/搬入」。

没有这套东西，本仓就发不出并发 bin 的握手，也就不可能对上 `CP_WAIT_TIMESTAMP` / `CP_WAIT_REG_MEM` 里那些「先占位、提交前填 BO 地址」的形态。这一步的产出物是 `IbWriter::patch_u32()` + `A825ControlPointLog`，也是 T2.10（LRZ）与 T2.9c（并发 bin 握手）共同的地基。

---

## 2. 逐行转写表

| Mesa 出处 | 内容 | 本仓落点 |
|---|---|---|
| `tu_cmd_buffer.cc:458-483` | `tu7_set_thread_br_patchpoint`：`pkt7(CP_THREAD_CONTROL,1)`；`!force_disable_cb` 时登记 `{patchpoint=cs->cur, patch_value=THREAD(BR), original_value=THREAD(BR)\|CONCURRENT_BIN_DISABLE}`；payload 恒发 `THREAD(BR)\|DISABLE` | `emit_a825_thread_br_patchpoint()` |
| `tu_cmd_buffer.cc:466-478` | `tu7_set_thread_both_patchpoint`：同形状，patch 值为 `THREAD(BOTH)` | 同函数可覆盖（`A825Thread` 已参数化，本步只落 BR 这个真实调用点） |
| `tu_cmd_buffer.h:645-658` | `enum tu_cb_control_type {PATCHPOINT, BARRIER, CB_ENABLED}` + `struct tu_cb_control_point {type, patchpoint, patch_value, original_value}` | `A825ControlPointType` / `A825ControlPoint` |
| `tu_cmd_buffer.cc:434-456` | `tu_add_cb_barrier_info`：从尾部 pop 掉最后一个 `CB_ENABLED` 之后的所有控制点（**连 BARRIER 一起 pop**），再 append 一个 BARRIER | `add_cb_barrier_info()` |
| `tu_queue.cc:305-333` | 解析：**倒序**遍历；`CB_ENABLED` → `enable_cb = true`；`BARRIER` → `enable_cb = false`；PATCHPOINT → `enable_cb` 时写 `patch_value`，否则 `!one_time_submit` 时写 `original_value`，否则**不写** | `resolve(writer, enable_cb, one_time_submit)` |
| `tu_cs.h:464-478` | `tu_cs_patchable_start`：`reserve`，写 `CP_NOP(0)` 占位包头，`enable_patch = pkt7_hdr(CP_NOP,0)` | `emit_a825_patchable_start()` |
| `tu_cs.h:480-490` | `tu_cs_patchable_end`：`dwords = cur - header - 1`，`disable_patch = pkt7_hdr(CP_NOP, dwords)`；`!enabled_by_default` 时把占位包头就地改成 `disable_patch` | `emit_a825_patchable_end()` |
| `tu_cs.h:538-542` | `tu7_thread_control` | 复用已有 `emit_a825_thread_control()`（T2.6 已落） |

**本仓扩展（不是 Mesa）**：`add_va_patchpoint()` 把 64 位地址记成一个控制点（连续两个 dword）。Mesa 只 patch 单个 `u32`；我们需要把 BO 地址回填进 `CP_WAIT_REG_MEM` / `CP_WAIT_TIMESTAMP` 的 64 位操作数。文档与头注释里都标了 "Local extension (NOT Mesa)"，golden 里也单列一行，不冒充上游出处。

---

## 3. 接口

```cpp
// IbWriter（新增 2 个入口）
uint32_t dword_index() const;                       // 下一个要写的 dword 的绝对下标
EmitStatus patch_u32(uint32_t dword_index, uint32_t value); // 就地改一个已写出的 dword

enum class A825ControlPointType : uint8_t { Patchpoint, Barrier, CbEnabled };
enum class A825PatchShape : uint8_t { ValueWord, PacketHeader, Va64 };

struct A825ControlPoint { type; shape; dword_index; patch_value; original_value; patch_va; original_va; };
struct A825ResolveReport { patched; restored; left_untouched; skipped; };

class A825ControlPointLog {
    EmitStatus add_value_patchpoint(uint32_t dword_index, uint32_t patch_value, uint32_t original_value);
    EmitStatus add_header_patchpoint(uint32_t dword_index, uint32_t patch_value, uint32_t original_value);
    EmitStatus add_va_patchpoint(uint32_t dword_index, uint64_t patch_va, uint64_t original_va);
    EmitStatus add_cb_enabled();  EmitStatus add_barrier();
    void add_cb_barrier_info();
    EmitStatus resolve(IbWriter&, bool enable_cb, bool one_time_submit, A825ResolveReport* = nullptr);
};

struct A825ThreadBrPatchpointPlan { bool force_disable_cb; };
constexpr uint32_t A825_THREAD_BR_PATCHPOINT_DWORDS = 2;
EmitStatus emit_a825_thread_br_patchpoint(IbWriter&, A825ControlPointLog* /*可为 nullptr*/, const A825ThreadBrPatchpointPlan&);

struct A825PatchableRegion { uint32_t header_index; uint32_t reserved_dwords; };
EmitStatus emit_a825_patchable_start(IbWriter&, uint32_t reserved_dwords, A825PatchableRegion&);
EmitStatus emit_a825_patchable_end(IbWriter&, A825ControlPointLog*, const A825PatchableRegion&, bool enabled_by_default);
```

三条关键契约：

1. **`patch_u32` 只改值，不改长度**。`words_.size()` 与 `segments_` 全不动，所以回填不可能让 `words()` / `segments()` 失效，也不可能破坏 `ensure_budget` 记账。
2. **回填不需要开着的 segment**。真正的回填发生在"提交前"，此时 IB 早就写完了；测试里专门有一条 `end_segment()` 之后再 resolve 的用例。
3. **`dword_index` 是跨段的绝对下标**，不是段内偏移。切段后下标继续单调递增（测试用 `max_dwords_per_ib=8` 切一刀，两个控制点分别在 1 和 9）。

拒绝矩阵（每条都有测试）：

| 情形 | 返回 |
|---|---|
| `patch_u32(index ≥ word_count)` | `InvalidArgument`，零写入 |
| 控制点指向已不存在的 dword（resolve 时才知道） | `InvalidArgument` |
| Va64 的高半 dword 越界 | `InvalidArgument`（**低半已经写进去了**，调用方必须当致命错误处理，测试里明确断言了这个"半写"状态） |
| `patchable_start(reserved_dwords = 0)` | `InvalidArgument`，零写入 |
| `patchable_end` 区域为空（`dwords = 0`） | `InvalidArgument`（`CP_NOP(0)` 就是"开"，空区域会让开关两态不可区分） |
| 区域实际 dword 数 > 预留 | `OutOfCapacity` |
| `header_index` 指向未写出的位置 | `InvalidArgument`，零写入 |
| 没有打开的 segment | `NoOpenSegment`，零写入 |

---

## 4. 验证

| 项 | 结果 |
|---|---|
| golden（oracle 产出：Mesa 真实宏 + 真实 `pm4_pkt7_hdr`） | 7 个用例：BR patchpoint 占位/允许 CB/恢复/one-time、`force_disable_cb`、patchable 区域默认关、默认开、CB_ENABLED 后 pop、BARRIER 在 CB_ENABLED 之前、Va64 回填 |
| 断言总数 | **205 项** PASS（ASan+UBSan `-Werror`） |
| 关键 golden 值 | 占位 `70970001 08000001`；允许 CB → `70970001 00000001`（CONCURRENT_BIN_DISABLE bit27 清掉）；禁用区域包头 `70108003`（`CP_NOP(3)` 吃掉 3 dword），允许 → `70108000` |
| 与 `ib_validate` 互验 | 占位态、三种 resolve 结果、切段后、Va64 回填后——每个状态都过一次结构校验 |
| 双路径等价 | 「先占位再回填」与「直接发真值」两条路径产出的 IB **逐 dword 完全相同**（用真实的 `CP_RESOURCE_LIST` BV 包做载体） |
| 切段 | `max_dwords_per_ib=8` 时第二个 patchpoint 落进新段，两个控制点下标 1 / 9，命中且都仍在合法 segment 区间内 |
| 变异测试 | **21/21 KILLED**（20 个发射器/写入口变异 + 1 个头文件宽度变异；全部在临时目录改副本，工作区只读） |
| 全套回归 | 13 个 pm4-a825 测试程序全 PASS（`evidence/T2-patchpoint/run_cpp_tests.log`） |

变异清单：占位下标 off-by-one、patch 值不清 CB_DISABLE、original 值丢 CB_DISABLE、force 时仍登记、one-time 分支去掉、patch/original 互换、CB_ENABLED 不置位、BARRIER 不清位、barrier_info 一直 pop 到空、barrier_info 不 append、Va64 高半复用低半、高半不查错、`disable_patch` 声明 0、`enabled_by_default` 忽略、`dwords` off-by-one、超预留放行、0 预留放行、空区域放行、包数统计把 barrier 算成 patchpoint、`patch_u32` 越界不报错、patchpoint 宽度改 1。

### 4.1 两个"变异/对拍抓到我自己"的地方（保留在案）

1. **`resolve()` 少写了两行状态转移**。第一版只把 `CB_ENABLED` / `BARRIER` 记成 `skipped`，忘了在倒序遍历里更新 `enable_cb`。golden 立刻炸：`cb_barrier_resolved` 的第 1 个 dword 该是 `00000001`（允许并发），实际还是 `08000001`（占位）。**这正是 oracle 存在的意义**——逐 dword 对拍抓的是语义，不是编译。
2. **BARRIER 的状态转移一开始没被任何用例覆盖**。补 M08 变异（`BARRIER` 不清 `enable_cb`）时它 SURVIVED，因为所有用例里 BARRIER 都排在最后。补了 oracle case 7（BARRIER 在 CB_ENABLED **之前**：倒序遍历先读到 CB_ENABLED，只开放它后面那个 patchpoint，前面那个必须恢复）之后 M08 才被杀。教训与 T2.8 同族：**变异杀不掉，往往不是实现太狡猾，是测试的排列组合不够。**

### 4.2 一条被删掉的代码

原先在 `emit_a825_thread_br_patchpoint()` 里有个运行时检查：`writer.dword_index() != before + 2` 就报错。对应变异 `M19_region_size_check_dropped` 一开始 SURVIVED——**任何输入都无法让它触发**，因为唯一的被调者 `emit_a825_thread_control()` 恒写 2 dword。结论是把这段删了：一个永远为假的防御检查，比没有检查更糟，因为变异测试永远无法对它施压，它会伪装成"这里已经考虑过了"。这条边界写在这里，避免下次又加回来。

---

## 5. 诚实边界

1. golden 来自我们自己转写的 oracle，跑的是 Mesa 真实字段宏与真实 `pm4_pkt7_hdr`，但**控制点的排列组合是按我们读出来的调用序手抄的**；`cb_control_points` 在 `tu_cmd_buffer.cc` 里有 6 个调用点（`747/2506/2558/3671/10253/10277`）+ `tu_event.cc:178` + `tu_lrz.cc:959` + `tu_query_pool.cc:1165`，本步没有逐一复现它们的**上层决策**（谁在什么条件下 add_cb_enabled / add_barrier），只复现机制本身。
2. `resolve()` 是**单 command buffer 内**的模型。Mesa 真正的 `tu_queue_submit()` 是跨 cmdbuf 倒序遍历、`enable_cb` 在 cmdbuf 之间延续，且 `VK_COMMAND_BUFFER_USAGE_SIMULTANEOUS_USE_BIT` 的 cmdbuf 直接把 `enable_cb` 打成 false 并跳过。本仓目前是"一个 log 对象 = 一个 cmdbuf"，跨 cmdbuf 的组合语义**未建模**（T2.9c 要落队列层时再补）。
3. Va64 是本地扩展，Mesa 无对应物：**没有上游证据**说明硬件/固件接受"两个 dword 操作数在提交前被改写"。它成立的前提是普通内存写入语义，这一条在真机前无法验证。
4. 所有 patchpoint 都**没有在真机上被执行过**。"占位值 / 补丁值长得对" ≠ "CP 真的按补丁值切了并发 bin"。
5. `patch_u32` 没有任何并发保护：它假设"发射完成 → 提交前统一回填"是单线程阶段。多线程命令池下的锁语义未定义。
6. `emit_a825_patchable_end` 的 `reserved_dwords` 是**调用方给的承诺**，不是 writer 记账出来的；给大了不会报错（只是少一次容量检查），给小了才报 `OutOfCapacity`。

---

## 6. 下一步

- **T2.9c 并发 bin 握手**：`CP_WAIT_TIMESTAMP(3)` / `CP_WAIT_REG_MEM(6)` / `CP_MODIFY_TIMESTAMP`，以及 `tu7_wait_onchip_val` 的 `POLL_ON_CHIP` 形态（`tu_cs.h:581-592`）——这几个的 64 位操作数正是 Va64 patchpoint 的真实去处；顺带把 `tu_queue_submit()` 的跨 cmdbuf 解析建模出来（见 §5.2）。
- **T2.10 LRZ 启用路径**：`CP_RESOURCE_LIST`（T2.9 已完成）+ 本步的 patchable 区域拼成 `tu_lrz_before_sysmem_br`。
- 仍未开工：慢路径 3D store/load + `RB_CLEAR_TARGET`、`r3d_ops` unresolve、MRT/描述符→PM4 状态、IB 统计基线、Mesa pin 提升（均见 `GAP-ANALYSIS.md`）。

---

## 7. 复现

```bash
# oracle（用本仓 pin 的 Mesa 生成头）
cd evidence/T2-patchpoint && g++ -std=c++20 -w \
  -I ../../source/nativemetal-825/cpp/pm4-a740/third_party/mesa-registers/generated \
  patchpoint_oracle.cpp -o /tmp/pp_oracle && /tmp/pp_oracle
# 单测
cd ../../source/nativemetal-825 && g++ -std=c++20 -Wall -Wextra -Werror \
  -fsanitize=address,undefined -I schema/include -I cpp/pm4-a825/include \
  -I cpp/pm4-a740/third_party/mesa-registers/generated \
  cpp/pm4-a825/src/ib_writer_a825.cpp cpp/pm4-a825/src/ib_validate_a825.cpp \
  cpp/pm4-a825/src/ib_patchpoint_a825.cpp cpp/pm4-a825/src/vsc_state_emit_a825.cpp \
  cpp/pm4-a825/src/resource_list_emit_a825.cpp \
  cpp/pm4-a825/tests/pm4_a825_patchpoint_test.cpp -o /tmp/ppt && /tmp/ppt
# 变异（21 个，期望全 KILLED；临时目录改副本，不动工作区）
python3 tools/mutate_patchpoint.py
# 全套
cd ../.. && python3 source/nativemetal-825/tools/run_cpp_tests.py
```
