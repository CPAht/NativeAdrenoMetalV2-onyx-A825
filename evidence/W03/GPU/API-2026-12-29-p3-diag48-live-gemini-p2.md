### 1. 当前判断与根因概率排序

结合“桌面可进、点设置卡死、`Preferences[273]` 已拉起、无 `GPU_REPORT`、App `stderr` 进 `/dev/null`”这几个事实，按概率从高到低排序：

1. **最高概率：Preferences 进程内部卡在早期启动 / Scene Activation / 注入库交互**
   - **证据**：`openapp27` 返回 0 且 `Preferences[273]` 已存在，但无后续渲染推进；同时 `libannibale-sb26.dylib` 和 `libannibale-app.dylib` 均注入了 `Preferences`。如果 dylib constructor 或早期 UIKit/FrontBoard 握手卡死，就会表现为“进程活着、白卡片、不崩溃”。
   - **可证伪点**：用 `annsh` 抓 `Preferences` 线程栈，若主线程停在 `dyld`、`libannibale-*`、或 `FrontBoard`/`UIKit` 的 `mach_msg_trap` 等待上，即可坐实。

2. **次高概率：SpringBoard 侧转场 / Switcher 状态机卡住**
   - **证据**：点击设置前后（13:02:15~13:02:22）出现了 `SBSwitcherViewController` 的 `Unbalanced calls to begin/end appearance transitions` 以及 30 次 `[EventDelivery] cycle detected between [243-9] -> [243-3]`。若 SpringBoard 在等待转场/快照完成时状态机锁死，也会一直停在白卡片。
   - **可证伪点**：抓 `SpringBoard` 线程栈看是否卡在 `SBSwitcher` / `FBApplicationUpdateScenesTransaction`；且 `Preferences` 主线程其实已进入 `CFRunLoopRun` 空闲态。

3. **第三概率：沙盒 App 的 Metal / IOSurface / GPU ABI 路径卡死**
   - **证据**：由于 App 进程 `stderr` 进 `/dev/null`，即便 `Preferences` 在 `AnnibaleGPUUserClient` 同步调用处卡住或静默失败后死循环重试，当前日志也完全不可见。
   - **可证伪点**：`Preferences` 线程栈是否停在 `IOConnectCallMethod` / `Metal` 内部，或内核 ABI 观测是否抓到 pid 273 的异常返回。

---

### 2. 最小观测实验

#### 实验 A：优先用 diag48 原镜像重跑 + `sxnu_control.py SHELL`（零改动，最高优先级）
先确认控制通道是否通畅，复现“点设置卡住”后按顺序执行（命令均 $\le 40$ 字节）：
1. `python3 tools/sxnu_control.py SHELL "ps"` —— 确认控制通道可用，并获取 `SpringBoard` 与 `Preferences` 的真实 PID。
2. `python3 tools/sxnu_control.py SHELL "threads <PreferencesPID>"` —— **最关键**，直接看 Preferences 卡在哪个符号。
3. `python3 tools/sxnu_control.py SHELL "threads <SpringBoardPID>"` —— 看 SpringBoard 主线程是在等 `Preferences` 还是卡在自身转场。
4. `python3 tools/sxnu_control.py SHELL "maps <PreferencesPID>"` —— 确认 `libannibale-sb26.dylib` / `libannibale-app.dylib` 是否已加载。

**判定标准**：
- `Preferences` 主线程停在 `dyld` / `libannibale-*` $\rightarrow$ 注入库死锁/卡死。
- `Preferences` 主线程停在 `mach_msg_trap`（调用栈含 `FrontBoard` / `UIKit`）$\rightarrow$ Scene Activation / 跨进程握手卡住。
- `Preferences` 主线程停在 `IOConnectCallMethod` / `Metal` $\rightarrow$ GPU/IOSurface 路径卡住。
- `Preferences` 主线程已在 `CFRunLoopRun` 空闲，而 `SpringBoard` 卡在 `SBSwitcher` / `Transaction` $\rightarrow$ SpringBoard 转场状态机卡住。

#### 实验 B：若控制通道不可用，做 diag49 内核 ABI 观测补丁
如果 `sxnu_control.py` 无响应，值得在内核 `AnnibaleGPUUserClient` 加轻量观测，绕过 App `stderr` 进 `/dev/null` 的盲区：
- **防刷屏策略**：
  - 仅在 `initWithTask` 时为每个新 client 分配 `log_budget = 20`（或仅针对 `Preferences` / 非 `SpringBoard`/`backboardd` 进程）。
  - `napGetDeviceInfo`、`napCreateQueue`、`initWithTask` 必打；`napBoImport`/`Map`/`napSubmit`/`napWaitFence` **仅在 `rc != 0` 或 `log_budget > 0` 时打印**。
- **日志格式**：
  - `[GPU-ABI pid=%d] %s enter`
  - `[GPU-ABI pid=%d] %s rc=0x%x`

#### 实验 C：`inject.conf` 单变量 A/B 的优先级与风险
- **优先级**：放在实验 A 之后（或确认控制通道不通且需要快速排除注入库时）。
- **操作**：临时从 `inject.conf` 的 `libannibale-sb26.dylib` 列表里去掉 `Preferences`（保留 `SpringBoard`）。
- **风险与收益**：风险极低；如果去掉后“卡死”变成“直接闪退”或“正常打开”，就能立刻锁定是 `sb26` 对 `Preferences` 的 hook 导致。

---

### 3. `EventDelivery cycle` 与 `SBSwitcherViewController` 异常分析

- **原因还是表象**：大概率是**转场被中断/重入后的表象**（次生连锁反应），但直接反映了 SpringBoard 视图层级处于不一致状态：
  - `EventDelivery cycle detected between [243-9] -> [243-3]`：SpringBoard 内部两个窗口/layer（context `243-9` 与 `243-3`）在事件路由/hit-test 时形成环路，触发 `TouchDeliveryPolicy` 取消触摸。通常在转场动画未收尾、前后两个 `UIWindow` 层级错乱时出现。
  - `Unbalanced calls to begin/end appearance transitions for <SBSwitcherViewController>`：视图控制器生命周期回调不匹配（如 `viewWillAppear:` 重入或漏调 `viewDidDisappear:`）。
- **若是注入库 hook 导致**：最可能 hook 了 `UIViewController` 的 appearance transition 方法（`viewWillAppear:` / `viewDidDisappear:`）、`SBSwitcherViewController` / `SBFluidSwitcherViewController` 的转场方法，或 `UIWindow` / `UIApplication` 的 `sendEvent:` / `hitTest:withEvent:`。

---

### 4. 分步执行计划

1. **Step 1：用 diag48 原镜像跑一次真机复现 + `sxnu_control.py`**
   - **动作**：进入桌面 $\rightarrow$ 点击“设置”卡住 $\rightarrow$ 立即执行 `SHELL ps`、`SHELL threads <PreferencesPID>`、`SHELL threads <SpringBoardPID>`。
   - **保存证据**：完整的 USBCDC 串口日志 + `sxnu_control.py` 返回的所有线程栈输出。
   - **分支转向**：
     - 控制通道通且抓到线程栈 $\rightarrow$ 按第 2 节判定标准直接定位到具体模块（注入库 / FrontBoard / Metal / SpringBoard）。
     - 控制通道不通 $\rightarrow$ 进入 **Step 2**。

2. **Step 2：控制通道不通时的双线排查（diag49）**
   - **动作**：合入内核 `AnnibaleGPUUserClient` 轻量 ABI 观测补丁（带 `log_budget` 防刷屏），同时可做一轮 `inject.conf` 去掉 `sb26` 对 `Preferences` 注入的 A/B 测试。
   - **保存证据**：diag49 的 USBCDC 内核日志（重点看是否有 `[GPU-ABI pid=...]` 记录以及 `Preferences` 行为是否从“卡死”变为“闪退/正常”）。
   - **分支转向**：
     - 若看到 `Preferences` 进入 `AnnibaleGPUUserClient` 且某接口返回非 0 或有去无回 $\rightarrow$ 聚焦该 GPU ABI 接口。
     - 若完全没进 `AnnibaleGPUUserClient` 且去掉 `sb26` 注入后行为改变 $\rightarrow$ 聚焦 `libannibale-sb26.dylib` 对 `Preferences` 的 hook。
