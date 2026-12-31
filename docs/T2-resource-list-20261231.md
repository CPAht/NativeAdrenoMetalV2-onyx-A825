# T2.9 · `CP_RESOURCE_LIST`（BV/BR 资源声明）+ 变异脚本改为副本模式

日期：2026-12-31
性质：纯主机、离线、无真机、无 cffdump。范式同前：读 Mesa 逐行转写 → oracle 跑 Mesa 真实字段设置函数与 `pm4_pkt7_hdr` → golden 逐 dword 对拍 → 负向/不变量/容量/切段 → 变异全杀 → 诚实边界。

---

## 1. 为什么现在做这个

`CP_RESOURCE_LIST` 是**并发 bin（concurrent binning）与 LRZ 双缓冲的唯一握手手段**：它告诉 CP「这块 BV 要写哪些缓冲」「BR 读的东西别和别人的写撞上」。Mesa 在 `tu_lrz_cb_begin()` 里每个 command buffer 无条件发一条，在 `tu_lrz_clear_resource()` 里配合 `CP_THREAD_CONTROL(BV)` 与 `CP_WAIT_ONCHIP(RESLIST_OVERFLOW, 0)` 再发一条。

本仓 T2.4 已经发射过 `CP_EVENT_WRITE7` 的 on-chip `RESLIST_OVERFLOW` 复位（`TU_ONCHIP_CB_RESLIST_OVERFLOW=5` 已入常量），但**从来没有发射过资源列表本身**——也就是说即使把 LRZ 相关的 event 全发对，CP 侧依然不知道任何 BV/BR 依赖。补上它，LRZ 启用路径（T2.10）才有握手可用。

顺带修掉一个真实的工程隐患：`tools/mutate_*.py` 原来直接改工作区里的源文件、靠 `finally` 还原。本轮真的踩到了——`mutate_resource_list.py` 中途被截断，`src/resource_list_emit_a825.cpp` 被留在变异态（`/* mutated: OVERFLOW dropped */`），编译能过、测试才炸。现在两个变异脚本都改成**在临时目录里改副本**，工作区只读。

---

## 2. 逐行转写表

| Mesa 出处 | 内容 | 本仓落点 |
|---|---|---|
| `tu_lrz.cc:496-500` | `reuse_previous_state` → `pkt7(CP_RESOURCE_LIST,4)`；`emit(1)` BV 计数；`emit_qw(iova \| CP_BV_RESOURCE_0_WRITE)`；`emit(0)` BR 计数 | `emit_a825_resource_list()` 的 BV 分支 |
| `tu_lrz.cc:502-511` | `store` → BV 计数 0；`BR_COUNT(1) \| OVERFLOW \| OVERFLOW_ONCHIP_ADDR(RESLIST_OVERFLOW)`；`emit_qw(iova)` | BR 分支（flags 在**计数词**里，值词是裸 VA） |
| `tu_lrz.cc:513-517` | 无条件 → BV 计数 1；`emit_qw(ENCODING(BV_RES_LRZ) \| fc_iova)`；BR 计数 0 | `emit_a825_lrz_cb_begin()` 的收尾包 |
| `tu_lrz.cc:948-956` | `tu_lrz_clear_resource`：`CP_THREAD_CONTROL(BV)` + `tu7_wait_onchip_val(RESLIST_OVERFLOW,0)` 之后同样的 BR 溢出形态 | 只落资源列表本身；`CP_THREAD_CONTROL` / `CP_WAIT_ONCHIP` 已有模块（T2.5a） |
| `tu_common.h:167-175` | `enum tu_onchip_addr` → `TU_ONCHIP_CB_RESLIST_OVERFLOW = 5` | `A825_ONCHIP_CB_RESLIST_OVERFLOW` |
| `adreno_pm4.xml` | `CP_RESOURCE_LIST = 24`；`CP_BV_RESOURCE_0_WRITE = bit0`；`BASE_ADDR` at shift 1；`ENCODING` at shift 62（`BV_RES_LRZ = 2`）；`BR_0_BR_COUNT` shift 0 / 24 bits；`BR_0_OVERFLOW = bit31`；`BR_0_OVERFLOW_ONCHIP_ADDR` at shift 24 / 3 bits | 直接用生成头里的 `CP_*` 宏，不手抄数值 |

**包形态**（Mesa 恒声明 `count = 4`，故包恒 5 dword，两种形态互斥且刚好填满 4 个 payload）：

```
1 BV, 0 BR: 70980004 | bv_count=1 | bv.lo | bv.hi | br_count=0
0 BV, 1 BR: 70980004 | bv_count=0 | br_count|OVERFLOW|ONCHIP | br.lo | br.hi
```

**没借的**：`CP_THREAD_CONTROL`、`CP_MODIFY_TIMESTAMP`、`CP_WAIT_ONCHIP_*`、`tu7_set_thread_br_patchpoint`——这些要么已有发射器，要么属 patchpoint 重定位（T2.9b，见 §6）。

---

## 3. 接口

```cpp
enum class A825BvEncoding : uint8_t { Direct=0, IndirectRead=1, Lrz=2, IndirectWrite=3 };
struct A825BvResource { uint64_t iova; bool write; A825BvEncoding encoding; };
struct A825BrResource { uint64_t iova; };
struct A825ResourceListPlan {
    const A825BvResource *bv; uint32_t bv_count;
    const A825BrResource *br; uint32_t br_count;
    bool br_overflow; bool br_overflow_onchip; uint32_t br_overflow_onchip_addr;
};
constexpr uint32_t A825_RESOURCE_LIST_PAYLOAD_DWORDS = 4;
uint32_t a825_resource_list_dwords(const A825ResourceListPlan&);            // 恒 4
EmitStatus emit_a825_resource_list(IbWriter&, const A825ResourceListPlan&);

struct A825LrzCbBeginPlan { bool reuse_previous_state, store; uint64_t lrz_iova, fc_iova; };
uint32_t a825_lrz_cb_begin_dwords(const A825LrzCbBeginPlan&);              // 5 / 10 / 15
EmitStatus emit_a825_lrz_cb_begin(IbWriter&, const A825LrzCbBeginPlan&);
```

拒绝矩阵（每条都有测试，且**拒绝时不写一个 dword**）：

- `bv_count + br_count != 1` → `InvalidArgument`（Mesa 只会发"恰好一个资源"的形态；更宽的列表需要别的 declared count，pin 的 Mesa 里没有任何证据说明硬件怎么处理，所以拒绝而不是猜）。
- `bv_count > 1 || br_count > 1`、指针为空但计数非 0。
- BV 的 `iova` 奇数（bit0 是 WRITE 标志）或 `≥ 2^62`（会撞 `ENCODING` 两位）。
- BR 的 `iova` 非 4 字节对齐（本地安全约束，不是 Mesa 语义）。
- `onchip` 但没有 `overflow`；`onchip_addr > 7`（3 位字段）。

---

## 4. 验证

| 项 | 结果 |
|---|---|
| golden（oracle 产出，Mesa 真实宏 + `pm4_pkt7_hdr`） | 5 个用例逐 dword 一致：`cb_begin` 复用态 / `store` 溢出态 / BV LRZ 编码态 / 高位地址（`0x3fffff000` 落 HI limb）/ 三包连发 15 dword |
| 断言总数 | **132 项** PASS（ASan+UBSan `-Werror`） |
| 与 `ib_validate` 互验 | 每个发射出的包都过一遍结构校验：type 7、payload 恒 4、整条流可解析 |
| 编码位落地 | 4 个 `A825BvEncoding` 值逐个验证落在 bits 62..63，且 LO limb 地址不被污染 |
| 切段 | `max_dwords_per_ib=12` 时 5 dword 的包必须整包进新段，整条流仍可解析 |
| 容量 | 10 dword 序列对 `max_dwords_per_ib=8` → `OutOfCapacity`，零写入 |
| 不可切段 pass | `UnsplitPass`，且预算是原子的（一个 dword 都没多写） |
| 变异测试 | **18/18 KILLED** |
| 全套回归 | 12 个 pm4-a825 测试程序全 PASS |

变异清单：BV 计数改字面量、WRITE 位、ENCODING 位、BV 双 limb 互换、BR 计数域归零、OVERFLOW 位、ONCHIP 域、BR 双 limb 互换、形态互斥检查放宽、奇数地址放行、2^62 上界去掉、BR 对齐去掉、onchip-无-overflow 放行、3 位字段不设限、opcode 改 25、payload 尺寸改 3、`cb_begin` 里 LRZ 编码降成 Direct、`cb_begin` 里 WRITE 位去掉。

---

## 5. 诚实边界

1. golden 来自**我们转写的 oracle**，它跑的是 Mesa 的真实字段宏与真实 `pm4_pkt7_hdr`，但**遍历顺序/组合**是按 `tu_lrz.cc` 的调用序手抄的；若 Mesa 在别处还有别的 `CP_RESOURCE_LIST` 形态（目前只检索到 `tu_lrz.cc` 三处 + `compat/adreno-ib-command`），本仓不覆盖。
2. 没有任何一条资源列表在真机上被执行过。"五个 dword 长得对" ≠ "CP 真的据此建立了依赖"。
3. `BV_RES_DIRECT/INDIRECT_READ/INDIRECT_WRITE` 三个编码值只做了位域正确性验证，Mesa 在我们跟着走的这条路径里只用到 `LRZ`，其余三个的硬件行为**没有任何证据**。
4. 资源列表的容量/溢出语义（BR 计数上限、多资源并行）未验证，故拒绝更宽形态。

---

## 6. 下一步（T2.9b）

`CP_RESOURCE_LIST` 的地址在 Mesa 里是**发射时就已知的 iova**（LRZ buffer 的 BO 早于 IB 提交分配），所以本步不涉及回填。真正需要回填的是：

- `tu7_set_thread_br_patchpoint` / `thread_br_patchpoint`：`CP_MODIFY_TIMESTAMP` + patchpoint 结构；
- 并发 binning 的 `CP_WAIT_TIMESTAMP` / `CP_WAIT_REG_MEM` 与 BO 地址占位回填。

这些需要给 `IbWriter` 增加"按 dword 下标回填 64 位值"的能力并保留 segment 归属，计划落在 `ib_patchpoint_a825`（占位 → 记录偏移 → 提交前统一回填，回填后仍须 `ib_validate` Ok）。这一步才真正用得上 T2.8 的校验器：**回填前后都能验证**。

---

## 7. 复现

```bash
# oracle（需要本仓 pin 的 Mesa 生成头）
cd evidence/T2-resource-list && g++ -std=c++20 -w \
  -I ../../source/nativemetal-825/cpp/pm4-a740/third_party/mesa-registers/generated \
  resource_list_oracle.cpp -o /tmp/rl_oracle && /tmp/rl_oracle
# 单测
cd ../../source/nativemetal-825 && g++ -std=c++20 -Wall -Wextra -Werror \
  -fsanitize=address,undefined -I schema/include -I cpp/pm4-a825/include \
  -I cpp/pm4-a740/third_party/mesa-registers/generated \
  cpp/pm4-a825/src/ib_writer_a825.cpp cpp/pm4-a825/src/ib_validate_a825.cpp \
  cpp/pm4-a825/src/resource_list_emit_a825.cpp \
  cpp/pm4-a825/tests/pm4_a825_resource_list_test.cpp -o /tmp/rl && /tmp/rl
# 变异（18 个，期望全 KILLED；在临时目录改副本，不动工作区）
python3 tools/mutate_resource_list.py
# 全套
cd ../.. && python3 source/nativemetal-825/tools/run_cpp_tests.py
```
