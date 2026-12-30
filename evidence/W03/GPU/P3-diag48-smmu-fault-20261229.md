# P3 diag48 第二轮真机：首次完整 SMMU permission fault 链（2026-12-29）

## 结论
- 现象：iOS 26 桌面已进；`openapp27`（rc.jobs 第 5 行）启动 Preferences（pid 273）约 8 线程全 wait；随后用户点击设置触发转场，GPU 报 **SMMU permission fault（FSR=0x8）**，之后 GPU 提交闭环失败，出现 `[Metal] Failed to allocate MTLTexture` / `nm_v2_batch_commit failed`（连锁结果，不是首因）。
- 首因现场（USB 日志，非 printf）：
  - `[A8-SNAP] reason=wait_timeout fence=1299 done=0 last=1299 retired=1299 irqs=1302 faults=0 prog=0 sig=0 elapsed_ms=142`
  - `GPU_REPORT why=wait timeout last=1299 retired=1299 smmu_fault=1`
  - `BO_FAIL smmu gpu ctx=0 fsr=0x8 far=0x1:0xffe48280 fsynr0=0x50013 fsynr1=0x4 sctlr=0x27`
  - `GPU_REPORT why=faulted last=1299 retired=1298 smmu_fault=1`
  - `hfi_failed step=23`；`RECOVER_ABORT stage=hwsched_start`
  - `fault 0x1ffe48280: ...`；`page pte now 0x80000beecf4f47`
- FAR = `0x1ffe48280`；该页在 fault 时刻属于 `0x1ffe48000..0x1ffe50000`，命中刚 reserve 的 32KB BO（handle 669，pid=227 iconservicesagent）内偏移 `+0x280`；相邻 288KB BO（handle 656）尾正好在 `0x1ffe48000`，再往前 0x280。
- BO 时序：
  - 故障页曾被旧 64KB BO（0x1ffe40000+0x10000，reserved 2212ms/released 2095ms ago，last=937 retired=937）覆盖，已释放；
  - 曾被旧 32KB BO（0x1ffe48000+0x8000，reserved 1234ms/released 276ms ago，last=1254 retired=1254）覆盖，已释放；
  - 新 32KB handle 669 在 fault 检出前 3ms 才 reserve（reserved_ms=3），288KB handle 656 在 69ms 前 reserve；新 BO 的 `last=0 retired=0`，即尚无提交引用它。
  - `ts1299` 提交为 `ctx 1 ts 1299 pid 227 count 1 ib0 0x1fd1e0000+0x1fe3 ib_last 0x1fd1e0000`，早于等待开始；`gpuWait` 的 `elapsed_ms=142` 是等待 fence=1299 的时长。
  - `bo_recent total=3031 shown=32 ring=128`，历史 ring 未溢出，holder 列表可信。
- 机理判断（与 Gemini 协同一致）：
  1. SMMU-500 的 64-bit `TLBIVA = (context&0xff)<<48 | addr>>12`、TLBSYNC/TLBSTATUS 时序本身与 Linux arm-smmu 一致。
  2. `adreno8_bo_reserve_at()` 在 `adreno8_bo.c:511` 允许复用 `bo_guard_pte` 槽位（前一个 BO 的 guard 页被后一个 BO 的首 4KB 复用），存在“先写 PTE 覆盖 guard、随后统一 publish/TLB 失效”的窗口；FSR=0x8（Permission Fault）说明故障瞬间 GPU/TLB 视角该页仍为只读（高度指向 guard PTE），不是 Translation Fault。
  3. 也可能是真正野写/stale bindless：旧 64KB/32KB BO 都已释放，新句柄尚未提交；需 diag49 时间线 + IB 扫描 + fault 时刻 PTE 区分。
  4. `printf` 在运行期不进 USB 日志：`adreno8: hang` / `leaf PTE` / `bo_dump_words` 均不可见，只有 diag21（IOLog）行可见；diag49 改为 diag21。

## 关键日志与路径
- 完整日志：`out/logs/diag48-rerun-20261229.log`（6,218,719 B）
- 归档快照：`/Users/ht/Desktop/适配ios26/evidence/W03/GPU/diag48-rerun-20261229-snapshot.log`
- 控制交互：`out/logs/diag48-rerun-control-20261229.txt`
- 关键行检索关键词：`GPU_REPORT`、`BO_FAIL smmu`、`0x1ffe48280`、`bo import`、`bo_recent`、`submit ctx 1 ts 1299`

## Gemini 协同
- 模型 `gemini-4-hydrogen` 流式接口（base `https://api.hzapi.vip`），成功输出归档：
  - `API-2026-12-29-p3-diag48-fault-gemini.txt`（6383 B）
  - prompt：`prompt-2026-12-29-p3-diag48-fault.txt`
- 采用其建议：diag49 把 fault 寄存器/leaf PTE 走 diag21；记录 R/M/C/T/L 时间戳与 guard_reuse tag；扫 ts1299/ts1298 IB 是否含故障 VA/页低字；hang dump 打 BR IB1 base/rem/init 与故障点附近 PM4 dword。
- 未采用其“立即对旧 guard 页预失效”补丁作为本轮主改动：先拿到 diag49 时间线，再决定预失效或禁复用（后者可能破坏 client-chosen IOVA 打包，导致 NO_RANGE）。

## 备注
- Gemini 把 pid 227 误称 backboardd；实测 pid 227 = `iconservicesagent`，backboardd = 35，SpringBoard = 240，Preferences = 273。