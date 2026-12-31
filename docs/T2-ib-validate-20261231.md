# T2.8 · 结构校验器（`ib_validate_a825`）+ A8xx 第二来源常量核对

日期：2026-12-31
性质：**纯主机、离线、无真机、无 cffdump**。验证方式仍是本仓固定范式：借上游语义 → 逐行转写 → golden/oacle 对拍 → 每 dword 断言 → 变异全杀 → 诚实边界。

---

## 1. 动机：为什么发射器齐了还需要一个校验器

到 T2.7 为止 `cpp/pm4-a825` 已有 11 个发射模块，每个模块自带"golden 逐 dword 对拍"。这只证明**在已知用例上输出和 Mesa 一致**，不证明"调用方拼出来的整条 IB 是合法 PM4"。真实风险是三类，现有测试都看不到：

1. **拼接错位**：调用方把两个模块的输出接起来时少写/多写一个 dword，逐 dword 对比各自模块不会失败，但整条 IB 后续全部错位。
2. **声明与实际不符**：某包头的 `count` 字段比实际 body 大，硬件会吃掉后面那条命令当 payload —— 这类错误在 golden 对比中表现为"两条 golden 都对"，只有把整条 IB 从头解析才能发现。
3. **奇偶校验位被误清**：PM4 每个包头都有 2 个奇校验位（type7 的 bit15/bit23，type4 的 bit7/bit27），手工拼包头极易漏。

上游 `insen01/yupei-adreno825-metal-build` 的 `kits/AdrenoPM4`（MIT，同 SoC SM8735 / 同 GPU A825，2026-12-30 更新）给了一个现成答案：`AdrenoPM4Plan` 结构 + 一套"**先按包头重建、再和原词比对**"的解码器，以及"**先整体验证、再写出结果**"的两遍式纪律（`validate → stage_relocate → submit`）。本仓只借这两条语义，不搬它的代码结构（它是 C + 自带 arena，我们是 C++20 + `std::vector` 无关）。

同日 Snapintosh 公布的 `AdrenoA8xxRegs.h`（562 KB / 8,763 行）让我们可以做**第二来源常量核对**：与本仓 pin 的 Mesa 生成头逐字段对撞，用来抓拼写/偏移漂移。

---

## 2. 逐行转写表：借了什么、没借什么

| 借来的语义 | 上游出处 | 本仓落点 | 差异（诚实记录） |
|---|---|---|---|
| 解码即重建：从包头取出 (type, id, count)，用**同一套编码函数**重建包头，与原词逐位比较，不等即非法 | `AdrenoPM4.c` `AdrenoPM4Plan` 校验路径 | `ib_validate_a825.cpp:decode()`：type4 走 `ib_type4_header(id,count) != word`、type7 走 `ib_type7_header(id,count) != word` | 上游返回 bool；本仓返回带 `bad_word` 的 5 值状态枚举，便于定位 |
| 两遍纪律：第一遍只校验并计数，第二遍才写输出 | 同上 `validate` → `submit` 分离 | `ib_validate()` pass1（校验/计数/容量）→ pass2（写 `IbPacket[]`） | 上游用两个函数；本仓一个函数内两遍，避免调用方忘记先验证 |
| type4 合法域：`reg ≤ 0x3ffff`、`1 ≤ count ≤ 127`、寄存器序列不得回绕 | 同上 | `ib_type4_header()` 三条前置 | 回绕检查是上游没显式做的，本仓补上（`count-1 > 0x3ffff-reg` 拒绝） |
| type7 合法域：`opcode ≤ 127`、`count ≤ 0x3fff` | 同上 | `ib_type7_header()` | 同一套 `return 0` 表示"不可编码"，不返回半成品包头 |
| 包头奇偶：两段字段各自 popcount 为奇 | Mesa `adreno_pm4.xml` `pkt7`/`pkt4` 生成规则 | `odd_bit()`（Brian Kernighan 消位法）+ 4 个校验位 | 上游直接抄常量；本仓是**算出**来的，因此变异测试能逐位打掉 |
| **没借**：Arena/Bump 分配、`AdrenoPM4Plan` 的 C 结构体布局、relocation 表、`submit` 的 KMD 交接 | `AdrenoPM4.c`、`compat/adreno-ib-command/{stage_relocate,submit}.c` | 无 | relocation / `CP_RESOURCE_LIST` 留到 T2.9（见 §6） |

**为什么这套解码值得信**：重建-比对是"编码器自己是唯一真值"的自校验——任何一位被改写（包括我们不认识的保留位）都会让重建结果不等，因此它不需要我们知道每个保留位该填什么。代价是它**不能**发现"编码器本身对硬件理解错"的问题，这类只能靠 T4 真机。

---

## 3. 接口与 dword 预算

```cpp
enum class IbValidateStatus { Ok, InvalidArgument, InvalidHeader, Truncated, Capacity };
struct IbPacket { std::size_t header_word; uint32_t type; uint32_t identifier; uint32_t payload_words; };
struct IbValidateResult { IbValidateStatus status; std::size_t packets; std::size_t bad_word; };

uint32_t ib_type4_header(uint32_t reg, uint32_t count);   // 0 = 不可编码
uint32_t ib_type7_header(uint32_t opcode, uint32_t count); // 0 = 不可编码
IbValidateResult ib_validate(const uint32_t *words, std::size_t word_count,
                             IbPacket *out, std::size_t capacity);
const char *ib_validate_status_name(IbValidateStatus);
```

不变量（测试逐条钉死）：

- **拒绝即不写**：`Capacity` / `InvalidHeader` / `Truncated` / `InvalidArgument` 返回时 `out[]` 一个字节都不动（测试用哨兵 `0xdeadbeef` 验证）。
- **输入不可变**：`ib_validate` 不写 `words`（测试前后 `memcmp`）。
- **`bad_word` 精确**：报错时给出**出错的那个包头词**的下标，而不是 0；`Truncated` 报"声明 count 超界的那个包头"。
- **容量语义**：`capacity` 是"能容纳的包数"，`packets > capacity` → `Capacity`；`capacity != 0 && out == nullptr` → `InvalidArgument`；`out == nullptr && capacity == 0` 仍会做完整校验，只是必然 `Capacity`（除非空流）。
- **溢出安全**：截断检查写成减法形式 `payload_words > word_count - at - 1`，`at` 与 `payload_words` 都来自不可信输入，乘法/加法形式会溢出。

---

## 4. 验证

| 项 | 结果 | 证据 |
|---|---|---|
| 单元测试 | **296 项检查全 PASS**（ASan+UBSan `-Werror`） | `evidence/T2-ib-validate/run_cpp_tests.log` 末行 |
| 覆盖的语义 | 包头编码/拒绝矩阵（5 reg × 4 count + 5 opcode × 4 count）；奇偶位逐段 popcount；解码重建比对（type7 数位翻转、opcode 奇偶翻转、type4 寄存器奇偶翻转、未知 type=5）；`bad_word` 精确性（错在第 1 词）；截断（type4 声明 3 值只给 2 值、type7 声明 1 值 0 payload）；容量不动输出；空流的合法与非法两种；输入不可变；状态名稳定性 | `cpp/pm4-a825/tests/pm4_a825_ib_validate_test.cpp` |
| **Mesa 字节反证** | 直接吃 golden 里由 Mesa 生成的片段：`70b98003 82000000 000000c0 00000040`（`CP_REG_TEST`）解析为 1 包 / id `0x39` / payload 3；`70c70002 10080000 00000002 70460001 00000026`（`unit_lrz_after_bv`）解析为 2 包 / `0x47` + `0x46` | 同上 `test_mesa_golden_fragments()`；片段原文取自 `evidence/T2-store-load-pred/store-load-pred-golden.txt`、`evidence/T2-vsc-pred/vsc-pred-golden.txt` |
| **自产 IB 互验** | `set_pred_mask` 单包；store 信封 `LOAD_STORE + FAST_STORE + NO_FAST_STORE` 三个括号包 + 5 个 filler 包 = 8 包，且 dword 数与 `a825_gmem_store_pred_dwords()` 一致；load 信封 1+6 包 | 同上 `test_emitted_streams_validate()` |
| 变异测试 | **16/16 KILLED** | `evidence/T2-ib-validate/mutation-ib-validate.log`；`source/nativemetal-825/tools/mutate_ib_validate.py` |
| 全套回归 | 11 个 pm4-a825 测试程序全 PASS | `evidence/T2-ib-validate/run_cpp_tests.log` |

变异清单（每个都打掉一个具体决策）：type4 count/reg 上界、寄存器回绕检查、type4 两个奇偶位、type7 count/opcode 上界、type7 两个奇偶位、type4/type7 重建比对、未知 type 放行、截断边界（`>` 改 `>`=）、容量边界（`>` 改 `>=`）、空指针放行、`bad_word` 退化成 0。

> 变异过程中发现**测试本身的漏洞**：M16（`bad_word` 退化为 0）第一次是 SURVIVED——原有测试只在 `bad_word` 应为 0 的用例上断言，从没要求"错在第 N 词时报 N"。补了 `late_bad` 用例（第 0 词合法、第 1 词奇偶位翻转，断言 `bad_word == 1`）之后才 KILLED。这条记在案：**变异测试杀不掉的，常常是测试的断言太软，不是实现太对**。

---

## 5. A8xx 第二来源常量核对

脚本：`tools/crosscheck_a8xx_regs.py`，报告：`evidence/T2.8-reg-crosscheck/a8xx-reg-crosscheck.txt`。

| 比对对象 | 结果 |
|---|---|
| 寄存器偏移（两边都有名字的） | **378 项一致 / 0 项冲突** |
| 字段 MASK/SHIFT/WIDTH（两边都有名字的） | **266 项一致 / 0 项冲突** |
| 单边存在（Snapintosh 独有） | 寄存器 4,876、字段 2,905 —— 均**未验证**，不计入一致 |
| **本仓发射器实际引用的 A8XX token** | 68 个，**全部**能在本仓 pin 的 Mesa 头里解析（0 个未解析），其中 4 个同时出现在 Snapintosh 头里且一致 |

名字映射（三家写法不同，脚本里已归一）：Mesa `#define REG_A8XX_X __FD_DEPRECATED 0x08500` / `#define A8XX_X 0x08500` / 枚举 `A8XX_SWIZ_ONE = 2,` / 字段设置函数 `static inline uint32_t A8XX_TEX_SAMP_0_LOD_BIAS(float)`；Snapintosh `#define A8XX_REG_X 0x08500u` / `#define A8XX_REG_X__F__MASK`。

**诚实边界**：Snapintosh 的头文件自己写着"generated from Mesa's freedreno register database"。所以 378+266 项一致证明的是**没有转写漂移**，不是"两个独立来源互相确认"。它的真正价值在于：① 它把 A8XX 域铺得比我们 pin 的 XML 更全（4,876 个我们这边没有的寄存器名），后续做 LRZ / `CP_RESOURCE_LIST` 时可以当查表用；② 万一以后升级 Mesa pin，这份报告能立刻显示哪些常量变了。

---

## 6. 与 T2 剩余缺口的关系（下一步 T2.9）

结构校验器解决的是"IB 拼错"，**不解决**下面这些仍然缺的东西，别混淆：

1. **patchpoint 重定位 + `CP_RESOURCE_LIST`**：并发 binning 需要先发射占位、再回填 BO 地址；`ib_validate` 只校验不改写。需要借 `compat/adreno-ib-command/stage_relocate.c` 的"记录 patchpoint 偏移 → 提交前统一回填"结构，落成 `ib_patchpoint_a825`。
2. **LRZ 启用路径**（非 NULL image view）：buffer/view/CNTL/fast-clear/`CP_RESOURCE_LIST`/`LRZ_CLEAR`/`LRZ_FLIP`/`tu_lrz_before_sysmem_br`。
3. **慢路径 3D store/load + `RB_CLEAR_TARGET` 切换**、`r3d_ops` unresolve（`dst_msaa>1`）、MRT/描述符→PM4 状态表。
4. **真机**：以上全部仍是主机侧；FPS/p99/长稳属 T4。

---

## 7. 复现

```bash
# 1) 单测（ASan/UBSan）
cd source/nativemetal-825
g++ -std=c++20 -Wall -Wextra -Werror -fsanitize=address,undefined \
  -I schema/include -I cpp/pm4-a825/include \
  -I cpp/pm4-a740/third_party/mesa-registers/generated \
  cpp/pm4-a825/src/ib_writer_a825.cpp cpp/pm4-a825/src/ib_validate_a825.cpp \
  cpp/pm4-a825/src/store_load_pred_emit_a825.cpp cpp/pm4-a825/src/vsc_state_emit_a825.cpp \
  cpp/pm4-a825/tests/pm4_a825_ib_validate_test.cpp -o /tmp/ibv && /tmp/ibv
# 2) 变异（16 个，期望全 KILLED）
python3 tools/mutate_ib_validate.py
# 3) 全套回归
cd ../.. && python3 source/nativemetal-825/tools/run_cpp_tests.py
# 4) 第二来源常量核对
python3 tools/crosscheck_a8xx_regs.py --out evidence/T2.8-reg-crosscheck/a8xx-reg-crosscheck.txt
```
