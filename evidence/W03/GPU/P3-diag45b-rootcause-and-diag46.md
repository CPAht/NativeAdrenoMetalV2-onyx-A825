# W03 / P3 — diag45b 根因修正 + 外部 API 协同 + diag46 取证内核

日期：2026-12-29
手机：onyx `8b882c23`（当前在 A 槽 Android，boot_completed=1，slot `_a`，未做任何刷写/重启）
外部 API：gpt-6.1-sol @ `https://api.hzapi.vip/v1`（responses，store=false，只读分析）
API 输出：`API-2026-12-29-p3-diag45b-hfi-failure.md`（全文在 `$T/docs/external-api/2026-12-29-api-p3-diag45b-hfi-failure.md`）

## 1. diag45b 真实失败链（修正旧判断：不是 SMMU fault）

日志：`$D/out/logs/diag45b-p3-live-threads-capture-20261229.log`（1,861,661 B，故障窗口字节 750000–782000）

1. GPU 正常渲染约 2.5 min，fence 到 290；EOP（retired）真实停在 **288**（ts 289/290 pid 227 iconservicesagent 在飞，
   IB0=0x1fe820000，旧 handle 497 释放后同毫秒 VA 被 handle 514 复用 ro=1）。
2. `gpuWait(fence=290)` → `annibale_gpu_done()` → `adreno8_bo_ready()`：commands/memory/hwsched 均过，
   **在 `adreno8_hfi_poll()` 失败** → `hfi_failed step=23` → `adreno8_hwsched_memory_failed()` 置
   `memory_failed`（`SECURE_MODE_TRANSLATION_B`）→ `BO_FAIL what=health check: hfi_poll state=1 fault_bits=0x1`
   → `bo_stop from state=1`。`fault_bits=0x1` 只是 memory_failed；`smmu_fault=1` 是 `adreno8_gpu_faulted()`
   含 memory_failed 锁存所致。日志里 `fault 0x1fe820000: IB1 ro BO …` 来自 `adreno8_gpu_hang_dump()` 读
   `CP_IB1_BASE_PIPE` 再经 `adreno8_bo_describe_owner()` 打印，不是 fault 地址。
3. `gpuWait` break → `GPU_REPORT why=faulted last=290 retired=288 smmu_fault=1` → `annibale_gpu_recover()`：
   preflight 过，reset hfi/hwsched/gpu/context/gmu，`step_firmware`/`step_gmu_start`/`step_queues`/`step_tables`
   全过；`adreno8_hwsched_start()` 3×HFI 11 ACK 成功后 `adreno8_hfi_send(14, &handle=0, 1, "HWSCHED core firmware")`
   失败 → `RECOVER_ABORT stage=hwsched_start enabled=1 fault_bits=0x1`。
   （`adreno8_context_reset_for_recovery()` 把 SOP/EOP 写回 `last=290`，故后报 retired=290 是复位伪影。）
4. 53 ms 后另一 `gpuWait` 进 `timeoutLogged`：`[A8-SNAP] reason=wait_timeout fence=290 done=0 last=290 retired=290
   irqs=290 faults=0 … elapsed_ms=386` → `GPU_REPORT why=wait timeout …`。
5. 此后 `gGPUReported=1` / bo FAILED → `napBoAlloc` 全 `kIOReturnNotReady` →
   `[NM-V2 pid=35] newLinearTextureWithDescriptor -> nil (rc=-2 … status -536870184)`、
   backboardd `[Metal] Failed to allocate 1216x2624 surface texture / bindless pool`（恰逢
   `[BootUI] Dismissing boot logo (pid:243)`）→ 打开应用白片永久卡死。

结论：SMMU/BO 不是根因；根因在 **HFI/GMU 层**：`adreno8_hfi_poll()` 为何失败、恢复期 HFI 14 为何失败。
失败瞬间无 live SMMU/context FSR fault（`hwsched_ready` 刚通过）。

## 2. 外部 API（gpt-6.1-sol）给出的思路（已回读，14.5 KB）

1. **hfi_poll 失败点**：确认首个终态是 hfi_poll 谓词（非已锁存 SMMU fault）；具体分支未定，按可能性排序：
   ① `adreno8_hfi_health()`：`GMU_GMU2HOST_INFO` bit15 或 `GMU_FW_INIT_RESULT & GMU_FW_FAILED`；
   ② 队列里的致命 HFI 消息（100/150，全局 GPU hang）；
   ③ `adreno8_queue_read()` 索引/长度损坏或 unexpected response；
   ④ direct-ring ordinary-start 守卫。
   建议：在 `adreno8_hfi_failed()` 之前、`health/pump/poll/send` 每个 false 分支用紧凑 reason code +
   `GMU_GMU2HOST_INFO`/`GMU_FW_INIT_RESULT`/`GMU_HFI_CTRL_STATUS`/队列头 status,r,w,cap/致命消息 ID 长度前 9 word/
   send 的 ID,seq,elapsed,失败类别（入队/泵/超时/负 ACK）走 `annibale_gpu_diag21()` 打到串口；不加任何推测性 MMIO 写。
2. **恢复是否成立**：现状只做软件/状态复位再 firmware→gmu→queues→tables→hwsched_start（再 gx_power），
   未在 hwsched_start 前做 GX/CX 电源循环；证据不足以判定 SM8735 上必须循环，也不要现在乱改顺序。
   最小低风险：先给 HFI 14 的 `adreno8_hfi_send()` 失败分类（qwrite/timeout/pumpfail/faulted 等）+ 每次恢复阶段前后
   `fault_bits` 进 diag21，再决定要不要照 K90 `adreno8_hfi_quiesce()`/power cycle。
3. **IB BO 生命周期（497→514 同 VA 复用）**：讲得通但未证实。`adreno8_context_submit_slot()` 只校验映射后写
   ctx 队列，不拿 BO 引用；`adreno8_bo_unmap()`/`adreno8_bo_release()` 不等 GPU；安全依赖 `AnnibaleGPUMemory.inc`
   free 路径先等引用该 BO 的所有提交 fence。建议：在 `bo_note_release` 记 `last_submitted` 与观测到的 EOP，
   在 free/submit 路径按 BO/fence 核对；若确认再修 barrier（不要让人从 CP 寄存器猜）。
4. **backport 优先级**：P1 只读诊断（HFI reason + last words/queue snapshot）→ P2 恢复卫生（对比 K90 quiesce，先验证前置）→
   P3 ctx/BO 生命周期 → P4 GMU/PM/clock（暂缓）。

API 未验证项：K90 v0.3.9 源码未随材料提供，故其结论均限定在 onyx 现有代码内。

## 3. 本次落地（diag46，纯只读诊断，不改恢复/电源/队列语义）

源码（`$K/xnu-src/xnu-12377.121.6/bsd/dev/adreno8/`，已同步 `xnu/files/` 镜像）：

- `adreno8_hfi.c:16-37` 新增 `adreno8_hfi_why(why,a,b,c,d)` / `adreno8_hfi_why_send(why,id,what,seq,x)`，
  限流 32 行，`annibale_gpu_diag21()` 输出 `hfi_why <why> a=… b=… c=… d=…` / `hfi_send <why> id=… what=… seq=… x=…`。
- `adreno8_hfi.c:97,112` `q_idx`（queue,status,r|w<<16,cap）/`q_len`（queue,msg0,dwords,used）
- `adreno8_hfi.c:160,165` `gmu_fault`（irq,init,GMU_HFI_CTRL_STATUS,step）/`space_fault`（fault_bits,secure,direct,0）
- `adreno8_hfi.c:418-455,502-540` pump 所有 false 分支：`pump_qcorrupt/pump_short_ack/pump_short_fc/pump_fc_err/
  pump_ack_err/pump_150/pump_150_legacy/pump_133/pump_start_req/pump_start_resp`
- `adreno8_hfi.c:558-570` poll：`poll_ordinary/poll_views/poll_pump`（在 `adreno8_hfi_failed()` 前）
- `adreno8_hfi.c:586-625` send：`ordinary/arg/faulted/qwrite/timeout/pumpfail/fail`（含 id/what/seq/elapsed/fault_bits）
- `adreno8_bo.c:222-223,233-246` `bo_record` 增 `last_at_release`/`retired_at_release`；`bo_note_reserve()` 发现
  同址同大小复用且释放时 `last>retired` 时打 `BO_REUSE addr=… size=…KB pid=旧->新 last=… retired=…`
- `adreno8_bo.c:275-290` `bo_note_release()` 释放时记 `adreno8_context_last()`/`adreno8_context_retired()`，
  前 64 次打 `BO_REL addr=… size=…KB pid=… last=… retired=…`
- `adreno8_bo.c:302-313` `bo_say_record()` 的 printf 与 diag21 行尾追加 `last=%u retired=%u`

编译命令：`cd $K && NO_WIFI=1 MAKE=/usr/bin/make ./xnu26/build-macos.sh`（日志 `diag46-build.log`，BUILD_RC=0，
0 error；产物 `xnu-src/xnu-12377.121.6/BUILD/obj/DEVELOPMENT_ARM64_BCM2837/mach.development.bcm2837` 22,353,864 B，
比 diag45 +216 B）。`llvm-nm` 确认含 `adreno8_hfi_why` 与 `adreno8_hfi_why_send`。

产物：
- `$D/out/mach.development.onyx-diag46`（sha256 `705694c3a7cade64…`）
- `$D/out/boot-ios26-onyx-diag46.r54.img`（100,663,296 B，sha256 `547f3795a04733f2…`，
  由 diag45a 镜像只替换 kernel 重打包，loader/ramdisk/resident/bootlogo/cmdline 未动）

## 4. 运行预期 & 失败回退

- 预期：若白片故障复现，串口日志在 `hfi_failed` 之前应出现 `hfi_why …` / `hfi_send …` 行，直接指认
  `gmu_fault`（GMU 挂）/`pump_150`（GPU hang 消息）/`q_len`/`q_idx`（队列损坏）/`timeout`（HFI 14 无 ACK）等；同时
  `BO_REL`/`BO_REUSE` 行可核对 497→514 的 last/retired 关系。
- 回退开关：`git -C $K checkout -- xnu/files/bsd/dev/adreno8/adreno8_hfi.c xnu/files/bsd/dev/adreno8/adreno8_bo.c`
  （以及 xnu-src 同名文件），重新编译即回到 diag45a 行为；本改动无状态机/寄存器写变化。
- 待做：diag46 真机 RAM-only `fastboot boot` 验证（当前未执行，手机保持 Android/A 槽不动）。