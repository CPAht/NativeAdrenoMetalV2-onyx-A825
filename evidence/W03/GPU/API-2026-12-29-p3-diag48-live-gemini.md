基于 diag48 的日志和源码位置，逐项分析如下：

### 1. `reserve-at NO_RANGE why=conflict pte=0x80000bc08e8f47` 的根因判断
**最可能的原因就是：多进程共享同一个全局 GPU VA 空间，而用户态（NativeMetal / NativeAdreno ABI v2）在每个进程内各自维护了固定 IOVA 分配器，导致跨进程地址碰撞。**

判断依据：
- **地址与 PTE 特征**：`want=0x17ff0c000` 处于 6GB 边界向下生长的典型用户态固定地址池区间；`pte=0x80000bc08e8f47` 是一个指向物理页 `0xbc08e8000` 的有效 live PTE（非 guard PTE）。
- **调用路径**：只有 `req->iova != 0` 的映射才会走 `napBoMap` -> `annibale_gpu_address_at()` -> `adreno8_bo_reserve_at()`。
- **日志盲区**：由于 `AnnibaleGPUNative.inc:423` 的节流条件（`fNativeAllocs<=8 || size>=4MB || ro`），之前其它进程（如 `backboardd`、`SpringBoard`）通过同样方式映射的 16KB 固定 IOVA 均被静默，所以日志里看不到是谁先占用了 `0x17ff0c000`。当 `pid 225 (iconservicesagent)` 导入 handle 180（16KB）并请求同一固定地址时，直接在共享页表上撞车。

---

### 2. 它与 P3 及 Preferences (pid 273) 无 `DRAW-IDX` 的关系
- **与 P3 的关系**：diag47 和 diag48 连续两次 P3（`GPU_REPORT` / `hfi_failed` / `hfi_snap`）均为 0，说明 HFI 硬件/固件层面在当前负载下没有崩。`NO_RANGE` 是**独立的跨进程 VA 管理 bug**，并非 HFI 故障的早期表现。
- **为什么 Preferences (pid 273) 没有 `DRAW-IDX`**：
  16KB 是 Metal/Adreno 中非常典型的 **Command Buffer / Ring / Indirect Buffer / Heap Metadata** 大小。Preferences 启动后（`started as uid 501` 确认进程存活），最可能卡在以下两层之一：
  1. **GPU 资源准备层（高概率）**：Preferences 在初始化 `MTLDevice` / `MTLCommandQueue` 或首帧资源时，向内核申请固定 IOVA 映射遭遇 `NO_RANGE`（或等待某个因 `NO_RANGE` 失败的共享服务资源），导致连第一个 `drawIndexedPrimitives` 都没走到。
  2. **合成/IPC 握手层**：卡在等 `backboardd` / `CARenderServer` 的 `IOSurface` 或 `mach_msg` 回传 drawable（屏幕还停在苹果图标也佐证了显示/合成管线末端并未正常刷新）。

---

### 3. 下一次真机诊断与修复建议（按优先级）

1. **优先级 1（只读取证，零行为改变）：解除固定 IOVA 的日志节流 + 打印冲突占有者**
   - 在 `AnnibaleGPUNative.inc` 的 `napBoMap` 中，只要 `req->iova != 0`，**无视 `fNativeAllocs` 和 `size` 节流**，固定打印：`[NAP-FIXMAP] pid=%d handle=%u iova=0x%llx size=%llu`（`unmap` 时若曾是固定 IOVA 也打印）。
   - 在 `adreno8_bo_reserve_at` 触发 `NO_RANGE why=conflict` 时，打印当前调用方 `pid`/进程名，并反查打印占用该 VA 的 `owner_pid`/`owner_handle`（若无反查表，靠上面的 `[NAP-FIXMAP]` 日志也能直接回溯是谁占的）。
2. **优先级 2（最小风险对比实验：排除 IOVA 冲突对 Preferences 的影响）**
   - **不要**急着在内核改多进程独立页表（涉及 TTBR0 切换和跨进程 `IOSurface` 共享，风险太高）。
   - **最低风险方案**：如果用户态 NativeMetal 可改，直接让其传 `iova = 0`（交由内核共享 VA 动态分配）。如果用户态写死了固定 IOVA 且 `napBoMap` 支持写回实际 `iova`，可在内核增加一个 boot-arg 开关：当 `iova != 0` 发生 `NO_RANGE` 时**自动 fallback 到内核动态分配**并写回。
   - **判据**：一旦消除 `NO_RANGE` 冲突后，观察 pid 273 是否开始产生 `DRAW-IDX`。若仍无，则彻底排除 IOVA 冲突，锁定为 App 启动阻塞或 CA/显示管线问题。

---

### 4. 针对“屏幕停在苹果图标 + 日志静默 1m50s 后回 Android”的离线最小埋点
（不改 A 槽、不写死 825 常量）

1. **内核 15 秒低频心跳（区分“系统死锁”与“仅无新日志”）**
   - 在内核加一个 15 秒周期的 timer/thread，打印一行：`[HB] up=%llu draw=%llu disp_commit=%llu`。
   - 如果 13:04:07 之后连 `[HB]` 都没有，说明内核发生了硬死锁/静默复位（watchdog）；如果 `[HB]` 还在跳但 `draw` 不涨，说明用户态卡死。
2. **Display / DPU 实际提交埋点（解释为什么屏幕还是苹果图标）**
   - 在显示驱动向 DPU 提交帧缓冲（framebuffer / layer commit）的通用路径加限频日志（如前 10 次 + 每 120 次打印一次）：`[DISP-COMMIT] pid=%d fb=0x%llx`。
   - 用来确认 `BootUI` dismiss 后，`SpringBoard` 画的帧到底有没有真正送到显示控制器（还是只画在了离屏 buffer 里）。
3. **App 进程 GPU 首帧边界追踪**
   - 对新启动的 App（如 Preferences），在 `IOServiceOpen(AnnibaleGPU)` 和首次 `napBoMap` / 首次提交 command buffer 处打印一条带 `pid` 的日志。这样下次就能一眼看出 pid 273 到底是卡在 **进 Metal 之前（dyld/launchd/UIKit）**，还是卡在 **进 Metal 之后（map/submit）**。
