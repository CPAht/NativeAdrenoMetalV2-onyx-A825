# 目标切换审计：从 iOS 26.6.2 `23G90` 切到 **iOS 27.2 `24B119`**

日期：2026-12-31
依据：[`TARGET.md`](TARGET.md)（目标/基线的唯一出处）§3 三档判定（V / B / X）。
触发原因：仓库的归档头把目标写成了 `iOS 26.6.2 23G90 / XNU 12377.121.6`；而项目目标是 **iOS 27.2 `24B119`**。
并且「真机出现过 `[NM-V2] … FENCE-DONE`」被当成了「阶段 5（S5）已验收」——这条引用必须撤掉。

---

## 1. 先说结论

| 问题 | 裁决 |
|---|---|
| 目标版本写错 | 归档头、STATUS、TRUTH、AI-PROMPTS、BENCHMARKS 全部改为「目标 24B119 / 基线 23G90」两栏制，见 §5 |
| `[NM-V2] FENCE-DONE` 能否算 27.2 的阶段 5 验证 | **不能**，而且比「版本不对」更彻底：它跑的不是 S5 的代码，见 §3.5 |
| T2 那 23 步要不要重做 | **不要**。T2 全部是 Mesa pin + Adreno 825 硬件真值的转写，与 iOS 用户态版本无关（V 档），换目标不失效 |
| 什么必须重做 | 全部**上机**证据：内核驱动真机行为、用户态提交通路、显示/GOP/120 Hz。这是 B 档，必须在 24B119 上重取 |
| 内核 12377 要不要换 | 先不换，但要写清它不是「24B119 的内核版本」。同机型参考项目 `defixoff/hakios-onyx-27.2` 也是 `12377.121.6` + 24B119 用户态 |

一句话：**发射器没白干，上机证据要重来。**

---

## 2. 审计范围与取证方式

- 归档头：`README.md:3`（版本行）、`README.md:11`（一句话结论）。
- 阶段台账：`docs/STATUS.md` §0 第 1/2 条、§1.1 S0–S7 矩阵、§1.2 diag 台账。
- 真值表：`docs/TRUTH.md:12`（目标 iOS 行）。
- 差距/基准/提示词：`docs/GAP-ANALYSIS.md`、`docs/BENCHMARKS.md`、`docs/AI-PROMPTS.md`。
- 上机证据：`evidence/W03/GPU/*`、`evidence/W02/GPU/*`、`evidence/onyx-ios26-docs/**`（共 35 个证据目录）。

取证命令（可复核）：

```bash
grep -rl "23G90" evidence/ | wc -l          # → 18   份文件提到基线版本
grep -rl "24B119" evidence/ | wc -l         # → 0    没有任何目标版本的上机证据
grep -rl "Darwin Kernel Version 26\.\|Darwin Kernel Version 27\." evidence/ | wc -l   # → 0
grep -rh "root:xnu" evidence/ | head        # → Darwin 25.6.0 … xnu-12377.121.6-1-gae10a9-dirty
```

**硬事实**：`evidence/` 里所有真机内核串都是 `Darwin Kernel Version 25.6.0 … xnu-12377.121.6`，
即 26.6.2 `23G90` 基线。整个仓库**没有一条** 24B119 的运行日志。所以任何「真机通过」在目标侧都只能是
「未验证」，不存在「已通过但没说版本」的中间地带。

---

## 3. 逐项审计

图例：**V** = 版本无关可直接沿用；**B** = 仅基线成立，目标侧须重取；**X** = 不能计入目标验收。

### 3.1 T0 真机取证（`docs/T0-live-capture-20261230.md`、`evidence/T0-live-20261230/`）

| 资产 | 内容 | 档 | 说明 |
|---|---|---|---|
| `ACTLR=0x32b`、fuse `0xf2`→bin 2 | 从**安卓侧**只读取 | **V** | 读的是 QCOM 的 CPU/GPU 熔丝，与 iOS 无关 |
| GPU OPP 11 档 / 顶 1150 MHz、ACD 编码 | 从 `vendor_boot` DTB 取 | **V** | 硬件描述，随固件包走 |
| GMU 500/650 MHz、`gen8-gmu` 两段寄存器窗 | DTB | **V** | 同上 |
| 面板 1280×2772@120 Hz / DSC v1.2 | DTB | **V** | 同上 |
| `gen80000_{sqe,gmu,aqe}` / `gen80600_gmu` | 安卓 `vendor_a:/firmware` | **V** | 固件二进制，与 iOS 版本无关 |

> T0 是**唯一整段不受目标切换影响**的上机类工作：它采的是安卓侧与硬件，不是 iOS 侧。

### 3.2 T1 编译器（`docs/T1-mesa-gen8-a825-ir3-20261230.md`）

| 资产 | 档 | 说明 |
|---|---|---|
| AIR 前端 + `--chip-id 0x44030000` 合入 Mesa `85fda3b`，主机编出 A825 IR3（117/516 指令） | **V** | 输入是 Apple 的 AIR 中间表示 + 我们的 chip id，输出是 IR3；不依赖跑在哪个 iOS 上 |
| `patches/t1/` 两份补丁、A740 对照 112 指令 | **V** | 同上 |

> 但有一条要打个问号（B，非本仓验收项）：**27.2 的 AIR 版本可能与 26.6.2 不同**。T1 证明的是「当前 AIR
> 能被我们编」，不是「24B119 产的 AIR 能被我们编」。这一项已列入 `TARGET.md` §4 G-2，等 24B119 系统卷到手
> 后用真实 `metal` 产物复验。

### 3.3 T2.1 – T2.23 发射器（23 步，`docs/T2*.md`、`evidence/T2-*/`）

| 资产 | 档 | 说明 |
|---|---|---|
| `cpp/pm4-a825` 全部模块（descriptors / ubwc / gmem / blit / vsc / sysmem / resolve / desc_state / tex_load / resource_list / patchpoint / sync / lrz* / r2d / ib_validate / ib_stats / emit_order） | **V** | 全部对齐 Mesa pin `85fda3b` 的 FD825 路径 + Adreno 825 生成寄存器头；数字是「Mesa 会发什么」，与 iOS 用户态无关 |
| 全部 golden + 变异（`tools/mutate_*.py`、`evidence/T2-*/…mutations.txt`） | **V** | 同上 |
| `tools/crosscheck_a8xx_regs.py`（对撞 Snapintosh 寄存器头，0 冲突） | **V** | 第二来源核对寄存器语义 |
| 固件线 `FW*`（分区/EROFS/kgsl 符号/zap 换代/GMU-HFI 决策） | **V** | 读的是安卓整包 |
| `pm4_a740` 上游同步到 `2ff51c4`、`UPSTREAM-PR-AUDIT` | **V** | 上游代码审计 |

> **这是本次审计最重要的正面结论**：T2 的 23 步、以及全部 golden/变异/寄存器对撞，**不因目标切换而失效**。
> 它们验证的是「我们的发射器与 Mesa 逐 dword 一致」，不是「在某个 iOS 上跑通」。目标切换只影响
> 「谁把它喂给硬件、在哪一版用户态里喂」。

### 3.4 S0–S4（基线/参数层）

| 阶段 | 档 | 说明 |
|---|---|---|
| S0 源码与常量基线 | **V** | Mesa pin、13 个 bit-exact 头、`verify_mesa_pin.py` |
| S1 内核 gen8 真值（`annibale_gpu_dispatch.c` 的 825 / VA 12 GiB / UBWC5 / TRAP） | **V**（源码）/ **B**（`diag45a` 的 `GMEM probe` 真机读数） | 源码里的真值来自 DTB+安卓；真机读数取自 23G90 |
| S2 契约与 schema | **V** | 参数契约，`cargo test` 140 ok |
| S3 编译器识别（`air_to_nir_cabi` 拒编译） | **V** | 已被 T1 超越，状态待更新 |
| S4 规划层（`metal-plan` 825 usable `0xF0000`、tile 64×32、4 CCU/2 slice） | **V** | Mesa 真值同步 |

### 3.5 S5 —— 本次要撤掉的那条验收

STATUS §1.1 现在把 S5 记成「🟢 真值壳 + IBWriter + …」，并在 §0 第 2 条用
「`diag50` 有 1039 条 `[NM-V2 pid=...]`、78 条 `FENCE-DONE`；`diag56` 中 Preferences/Maps 提交 `rc=0`」
来支撑。这个支撑**两条都不成立**：

1. **版本不对**（B/X）：那些日志是 23G90，不是 24B119。
2. **链路不对**（决定性，X）：STATUS §1.1 的 S6 行自己写着「真机使用 K90 `annibalemetal.m`（`_MTLDevice` +
   `initWithAcceleratorPort:` + AnnibaleGPU MSM-shaped）+ `bsd/dev/adreno8`，**不是 S3–S5 原生链**」。
   也就是说，`FENCE-DONE` 证明的是「K90 那条已有的 Metal→内核 通路在本机可用」，
   **`cpp/pm4-a825` 的任何一行代码都没有参与那次提交**。

所以正确的记法是：

| 项 | 旧写法 | 新写法 |
|---|---|---|
| S5-a 发射器（主机） | 🟢 | 🟢 **V 档完成**（T2.1–T2.23，62 项门控 PASS） |
| S5-b 发射器上真机 | 🟢（由 FENCE-DONE 支撑） | 🔴 **未开始**。`FENCE-DONE` 是 K90 链路，与本发射器无关 |
| S5 在 24B119 的验收 | 「阶段 5 已验证」 | 🟡 **未验证**，判据见 `TARGET.md` §5 五条 |

### 3.6 S6 / S7

| 阶段 | 档 | 说明 |
|---|---|---|
| S6 iOS 前端/后端对接 | **B** | `AnnibaleTransport` 仅 157 行 ABI 映射表；真机走 K90 的 `annibalemetal.m`。这条通路在 23G90 成立，24B119 需按 G-3 重验 |
| S7 系统级验收（桌面显示、`[TouchEvents]`、App 提交、面板真值） | **B**（显示/触摸类）| 全部 23G90；120 Hz/LHBM/GOP 未对接本身就未完成 |
| S7 的性能/稳定性部分（FPS/p99/温度/soak） | 🔴 从未取过 | GAP 里已写「无 FPS/p99/GPU ms/温度/长时间 soak」 |

### 3.7 差距量化与对标数据（`GAP-ANALYSIS.md`、`BENCHMARKS.md`）

| 资产 | 档 | 说明 |
|---|---|---|
| 对标项目的一手指标（CP2077 44.57 FPS、A830 120 FPS 等） | **V** | 别人的数据，与我们的目标版本无关 |
| 我方「真机验收 9/9 → 实际 0/9」那一列 | **B** | 我方列里写的 `diag35/36g/45a/50/56` 全是 23G90 基线，需加基线标注 |
| 「`[NM-V2]` 1039 条 + `FENCE-DONE` 78 条」作为「有功能实证」 | **X** | 同 §3.5：不是本发射器的实证，也不是 24B119 的实证 |

---

## 4. 重做清单（目标侧，按依赖顺序）

| # | 任务 | 判据 | 依赖 |
|---|---|---|---|
| **A1** | 取 24B119 内核标签 + 用户态框架版本（`TARGET.md` G-1/G-2） | 打印出 `Darwin Kernel Version …` 与 `Metal` 版本串，写进 `TRUTH.md` | 24B119 IPSW 或真机 |
| **A2** | 24B119 系统卷 + 数据卷可挂载、可进桌面 | 能重复进桌面 ≥ 5 次（外部前置，不属本仓验收） | A1 |
| **A3** | 旧通路（K90 `annibalemetal.m` + `adreno8`）在 24B119 复现 | `[NM-V2]` 提交 + `FENCE-DONE` 在 24B119 日志里出现 | A2 |
| **A4** | `cpp/pm4-a825` 发射器接管（S5-b） | `TARGET.md` §5 五条同时满足 | A3 + T3（`NmV2Device`） |
| **A5** | 显示链 120 Hz / GOP 对接 | 120 Hz 实刷 + 帧时间留证 | A4 |
| **A6** | 性能/稳定性 | FPS/p99/温度/30 min soak，`gpu_fault_reset=0` | A5 |

**A3 是分水岭**：它证明「换到 24B119 后旧通路还活着」。在 A3 之前，任何关于 24B119 的 GPU 结论都是猜。

---

## 5. 文档改动清单（本轮已改）

| 文件 | 改了什么 |
|---|---|
| `docs/TARGET.md` | **新增**：目标/基线的唯一出处、三档判定、S5 五条判据、G-1..G-4 待取真值 |
| `docs/iOS-27.2-24B119-audit-20261231.md` | **新增**：本文件 |
| `README.md` | 归档头版本行改为「目标 24B119 / 基线 23G90」两栏；一句话结论里的 `FENCE-DONE` 加「基线 + K90 链路」限定，并把「阶段 5 已验证」删掉 |
| `docs/STATUS.md` | §0 增加目标宣告；第 1/2 条加基线限定；S5 行拆成 S5-a / S5-b；S6/S7 行加基线标注 |
| `docs/GAP-ANALYSIS.md` | 新增 §33：目标切换裁决（含 V/B/X 统计与「我方列 0/9」更正） |
| `docs/TRUTH.md` | 「目标 iOS」行拆成目标 + 基线两行，并注明内核标签是构建基线而非 24B119 标签 |
| `docs/BENCHMARKS.md` | 我方指标行加「基线 23G90」 |
| `docs/AI-PROMPTS.md` | 提示词里的目标版本改为 24B119，并要求上机结论必须标版本 |
| `docs/FILE-INDEX.md` | 重新生成 |

**没有改**：`evidence/**`、`docs/T0-*.md`、`docs/T1-*.md`、`docs/T2*.md`。
理由：它们是历史取证与主机对拍的**原始记录**，改它们等于篡改证据。版本判定统一由 `docs/TARGET.md`
与本文覆盖；README/STATUS 在引用处加限定即可。这是有意选择，不是漏改。

---

## 6. 诚实边界

1. **24B119 的内核标签未知**。本仓所有 `xnu-12377.121.6` 都是**构建基线**（与参考项目一致），
   不是从 24B119 kernelcache 读出来的标签。谁把它写成「24B119 的内核版本」，就是在替 Apple 编版本号。
2. **27.2 的 AIR 未经我们之手**。T1 的 117/516 指令是对 26.6.2 的 AIR 做的；27.2 可能换 AIR 版本，
   届时 IR3 指令数会变，`ir3` 侧要复验。
3. **K90 通路在 24B119 是否成立未验**（A3）。27.2 可能改 IOKit 匹配或 `MTLDevice` 家族。
4. **本轮没有碰手机**。所有改动都是文档层面的事实更正；没有刷机、没有上机、没有新日志。
5. **「阶段 5 未验证」不是悲观判断**，只是把「谁跑的、哪一版跑的」写清。发射器侧该有的东西一件没少。
