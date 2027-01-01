# pm4-a825 发射器在 24B119 用户态下的首次真机证据计划（提示词 5）

2027-01-01。目标：让 `source/nativemetal-825/cpp/pm4-a825`（主机侧 A8XX PM4
发射器，T2.1–T2.12 全部对拍 Mesa 85fda3b 成立、变异测试全灭）在 iOS 27.2
24B119 用户态下被调用**一次并留下可归因的证据**。原则：单变量、最小调用、
证据先行；在拿到首条证据前不扩展发射器功能。

## 0. 现状矩阵（先分清三条互不相同的通路）

| 通路 | 状态 | 内容 |
|---|---|---|
| 23G90 真机 NativeAdrenoMetalV2 | 已跑通 | `[NM-V2 pid=...]` 提交 + `FENCE-DONE`，走 **K90 的 `annibalemetal.m` 用户态 + 内核 `adreno8`/`AnnibaleGPU` 通路**，**不含本仓 pm4-a825 发射器**；注意 47d9960 已撤销 FENCE-DONE 作为 S5 验收 |
| 本仓 pm4-a825 发射器 | 仅主机侧 | `cpp/pm4-a825/`（include/src/tests）：描述符打包、UBWC5 布局、GMEM planner、gmem/blit/sysmem/resolve_sysmem/VSC/pred/LRZ 链（T2.19-T2.23 begin/end/errata bypass）、resource-list/patchpoint、IB 校验、**T2.12 描述符→PM4 状态发射（bindless/SP_UPDATE_CNTL/CP_LOAD_STATE6+SS6_BINDLESS）也已主机侧落地**——但全部**真机证据为零** |
| 24B119 硬件事实 | A2 已推进 | A1（3de5687）官方内核 = **Darwin 27.2.0 / xnu-13432.42.3~28 确认**（证伪"=12377"）；A2 第 1-3 步用户态素材侧打通（31 个 arm64e 库 + 7.17 GiB 系统镜像）；第 4 步 v7 loader 已起用户态到 **launchd**，死于 `cc_fips_test(FIPS -74)`（fips26 七块已按 24B119 实测值原地补进 ios 分区，8354036）；v8 loader 的 cluster-type 判死内核（v9 补丁已备）；dd 写 boot_b 触发 ABL "Failed to Find an Operating System"，已回滚 v5 参考线恢复 Android（9988b23） |

关键结论：**"24B119 用户态走到发射器"的必经之路不是 Metal 框架自动分发，而是
把发射器接进 NativeAdrenoMetalV2 插件 → `annibale_transport.rs` 的 NTNL 隧道
（`IOConnectCallStructMethod`，`fClientType=0x4147`，`'NTNL'+method+payload`）
→ AnnibaleGPU kext 提交。** Metal 用户态里没有任何入口会"自然地"调到我们的
发射器——除非我们先在插件层插桩路由。这决定了下面 ① 的选择面。另外首证的
前置闸门是 A2 启动链本身：目前 24B119 死在 launchd 后的 FIPS 自检，用户态
Metal 尚未起——本计划的第 1-2 级门禁（kext 加载 + NTNL probe）可在内核态
先行，第 3 级起全部排在 FIPS 通过之后。

## 1. ① 最有可能首次走到发射器的 Metal 入口

排序按"发射器已完成的发射面 ÷ 所需未发射面的数量"：

1. **`MTLBlitCommandEncoder` 的 copy/fill（首选）**——对应 T2.6
   `resolve_sysmem_emit_a825` 的 2D A2D/`CP_BLIT(BLIT_OP_SCALE)` 载荷（15 用例
   全绿）与 T2.5 sysmem 前后置。它不触发 FDM、不进 GMEM binning、不需要
   描述符状态发射（那是硬缺口）。第一次调用形态：把一张 64×64 BGRA 小纹理
   copy 到另一张同尺寸纹理（或 `fillBuffer`）。
2. **单三角形 `MTLRenderCommandEncoder` draw + loadOp=Clear（次选）**——对应
   T2.5 `sysmem_emit_a825`（render begin/end、MSAA、CCU 切换已发射）。T2.12
   的描述符→PM4 状态发射也已主机侧落地，bind 资源不再必然踩"未发射"——但
   该路径同样从未上机，所以 draw 仍排在 blit 证据之后做单变量验证。
3. **不选**：FDM/GMEM binning 全路径（LRZ 启用路径、并发 binning 握手是硬缺
   口，走非 binning/`sysmem` 形态绕开）、compute dispatch（描述符缺口同上）、
   任何 MRT/MSAA 组合（状态接线虽发射但依赖描述符）。

插桩位置：NativeAdrenoMetalV2 插件的 encoder/commit 层加一个编译期开关
（`PM4_A825_EMIT=1`）：命中 blit copy/fill 时改调 `cpp/pm4-a825` 编出的静态库
（FFI/C ABI），产出 IB 提交进 NTNL 隧道；开关关闭时走原 K90 通路。这样两条
通路在同一 build 里可切换，单变量可归因。

## 2. ② 真机日志中区分「pm4-a825 被调用」vs「K90 通路被调用」

至少三个可观测信号，前两个独立成立即可定案：

1. **日志前缀 + IB 尺寸指纹**：发射器首次调用处打一条专属横幅，例如
   `[NM-V2-A825-EMIT pid=%d ib=%llu dwords=%u]`，而 K90 通路沿用现有
   `[NM-V2 pid=...]` 前缀（diag50：1039 条）。同一提交里 K90 通路不会出现
   `A825-EMIT` 字样。注意：kext dmesg 侧不要动——保持内核日志零改动，证据
   全部在用户态日志 + IB dump，kext 改动留给 ③。
2. **提交的 PM4 packet 类型（决定性信号）**：发射器产出的 IB 含 K90/a7xx
   通路**从不发射**的 A8XX 包——`CP_RESOURCE_LIST`（BV/BR 资源声明）、
   `CP_COND_REG_EXEC`（谓词体）、`CP_SET_BIN_DATA5_OFFSET`+`ABS_MASK`、
   `CP_THREAD_CONTROL`、`CP_EVENT_WRITE7`+`INC_BV_COUNT`、`CP_BV_BR_COUNT_OPS`、
   `CP_SET_PSEUDO_REG`、`CP_SKIP_IB2_ENABLE_*`。验证方式：用内核 ring/IB dump
   （`source/tools/capture`/`check-capture` 已有通道）取回提交的 IB，喂给本仓
   `ib_validate_a825`（T2.8 的重建-比对解码器）——它能重建-比对这些包并给出
   `bad_word` 定位；K90 通路的 IB 过不了这套断言。**这一条同时验证"IB 确实
   来自发射器"和"IB 结构对 A8XX 合法"两件事。**
3. **fence/同步路径差异（辅助）**：发射器 IB 前置 `CP_WAIT_MEM_WRITES` +
   `CP_WAIT_FOR_ME`、VSC 交接含 `INC_BV_COUNT` 计数握手；K90 通路的
   `FENCE-DONE` 时序里没有这套等待序列。对比同一 workload 两条通路的
   fence-done 时序与 CP 序号差即可区分。

## 3. ③ ABI 错配的第一个失败信号（按时间顺序，不是并列）

按执行顺序排列，**第一个可观测的失败信号是 IOReturn 错误码，不是 fence 超时
也不是 IB 解析失败**：

1. **kext 加载/匹配失败（boot 日志）**：AnnibaleGPU 按 12377 树写的
   `IOService` 发布链在 13432 内核上可能直接 link/加载失败（kmod 版本、
   IOKit 符号）。日志形态：OSKext load error / 无 `AnnibaleGPU` 服务发布。
   若连服务都不发布，后面全部免谈——这是 0 号信号。
2. **IOReturn 错误码（首次 IOConnect 开隧道或首次提交时）**：`'AG'` 打开或
   `IOConnectCallStructMethod` 返回 `0xE00002C9`（unsupported）/`0xE00002BC`
   （badArgument）等——`nativeAdrenoMethod()` 的 `structureInput` 校验
   （`'NTNL'` + method）或 method 表在两代内核间变了。**这一步先于任何 PM4
   解析**：错误码是结构性的，能在第一个 buffer 提交前就暴露。
3. **IB/命令解析失败**：过了 1-2 才轮到——`ib_validate_a825` 拒绝（用户态，
   `bad_word` 定位）或 kext 侧 `BO_FAIL`/`context_fail`/IB unmapped（diag56
   修过的那类）。这是"发射器输出对不上内核解析器"的信号。
4. **fence 超时**：下游症状，歧义最大（可能是 submit 没到、可能是 GPU 挂了）
   ——永远不要拿它当首判。
5. **SMMU fault / GPU fault**：最后才看（`smmu_fault`/`wrc` 计数，diag 通道
   已有）。

实践含义：上机顺序先做 0 号（kext 加载），再发 probe 包（`method=0xffffffff`，
无 payload，`annibale_transport.rs` 已有），过了再发首个真实 IB。每一级只
前进一级。

## 4. ④ 拿到首条真机证据之前不应继续扩展的功能

冻结清单（对应 README 一句话结论里列的"剩余硬缺口"）：

| 冻结项 | 为什么 |
|---|---|
| LRZ 启用路径扩展（T2.20-T2.23 begin/end 链已主机落地，但从未上机） | 链越长真机失败面越大；先让门禁 3-4（最小 blit IB）过去，LRZ 链作为第二个单变量上机项 |
| 并发 binning 握手（`CP_RESOURCE_LIST` 双缓冲扩展） | T2.9 已发 1BV/1BR 两形态但**从未上机**；它是唯一握手手段，真机行为未知，扩展它等于在未验证地基上加层 |
| blit 2D/3D 慢路径（3D store/load、`RB_CLEAR_TARGET` 切换） | 依赖描述符状态发射；T2.12 虽已主机落地但同样零真机证据，两个未验证层叠一起，失败无法归因 |
| 描述符→PM4 状态发射的**扩展**（新资源类型/新 stage） | T2.12 已发 15 项状态表，但首证（门禁 3-4）还没跑——先把已发射的状态在真机上验一次，再谈扩展 |
| 120 Hz GOP 对接、autotune/FDM、性能类工作 | 与本命题无关的独立变量；单变量原则下先排空 |

一句话理由：**首条证据要回答的唯一问题是"这条提交链路（插件→NTNL→kext→
ring→IB→GPU）对 A8XX 发射器的输出是否成立"**。上表每一项都会往这条链路里加
新的失败面，让任何一次真机失败都无法归因（违反单变量），而且它们全部依赖
"链路已验证"这个尚未成立的前提。

## 5. 上机判定门禁（逐步，每级只前进一级）

1. [ ] kext 在 24B119（13432 内核）加载并发布 `AnnibaleGPU` 服务
2. [ ] NTNL probe（`method=0xffffffff`）往返成功
3. [ ] `PM4_A825_EMIT=1` 下 blit copy 提交，用户态日志出现
       `[NM-V2-A825-EMIT]` 且 `FENCE-DONE rc=0`
4. [ ] IB dump 取回 → `ib_validate_a825` 重建-比对通过，且含 ≥1 个 K90 通路
       不发射的 A8XX 包类型
5. [ ] 同 workload `PM4_A825_EMIT=0` 对照跑一次，确认对照日志/IB 无 A8XX 包
       ——完成②的两组信号留证

5 项全过后，2D clear/copy 的"发射器真机首证"成立，再解锁描述符状态发射。
