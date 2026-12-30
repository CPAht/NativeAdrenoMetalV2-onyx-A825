# W03 / P3 — diag47 真机结果（P3 未复现）+ 与 Gemini 协同 + diag48 离线编译

日期：2026-12-29（CST）
设备：onyx `8b882c23`（A 槽 Android 严禁改动；本轮未再执行任何重启/刷写）

## 1. diag47 真机 RAM-only boot 结果

- 命令：`cd $T && ADB=/Users/ht/android-tools/platform-tools/adb FASTBOOT=/Users/ht/android-tools/platform-tools/fastboot python3 tools/capture_boot.py $D/out/boot-ios26-onyx-diag47.r54.img $D/out/logs/diag47-p3-hfi-live-20261229.log 230`
- 控制台：`$D/out/logs/diag47-capture-console.log`（fastboot rc=0 11:51:58；port open 11:52:17；`/dev/cu.usbmodem80101` 11:54:46 `Device not configured`；另一个端口 0 字节；total=1,120,552 B）。
- 日志：`$D/out/logs/diag47-p3-hfi-live-20261229.log`（1,120,552 B；iOS 用户态时间戳 13:00:42.464 → 13:02:33.965792；`panic(`/`reset asked` 0 条）。

### 关键签名（diag45b vs diag47）

| 项 | diag45b（diag45a 内核） | diag47（diag45a+diag46+diag47） |
|---|---|---|
| GPU_REPORT | 2 条（faulted last=290 retired=288；wait timeout last=290） | **0** |
| hfi_why / hfi_failed / hfi_snap / hfi_snapq | 无埋点 | **全部 0** |
| RECOVER / A8-SNAP | RECOVER_ABORT stage=hwsched_start；A8-SNAP wait_timeout fence=290 | **0** |
| `[Metal] Failed to allocate` / `newLinearTexture...nil` | 6992 / 有 | **0 / 0** |
| `Dismissing boot logo` | 13:01:59.797（与首条 GPU_REPORT 同刻） | 0；但 `[BootUI] ... didFinishFirstBoot` 13:01:49.965 |
| `openapp27 openApplicationWithBundleID` | 返回 0（13:02:28 左右，已在 GPU 故障之后） | 返回 0（13:02:27 左右，日志 6 s 后截断） |
| `BO_REL` / `BO_REUSE` | 无埋点 | 125 / 15（CDC 重复流；unique 70 / 15） |
| `tl: split`（input26-service） | 0 | **1031 条**（13:01:51 起约 20 ms 一帧，n→1033） |
| HFI 启动 | 9 条（diag45a 无 hfi_tx） | **9 条 unique 全部 ACK，无 hfi_why/timeout** |

diag47 启动 HFI 9 条（unique）：
`id=15 seq=1 n=49 p0=0 p1=1` → `id=3 seq=2 n=160 p0=0xc p1=1` → `id=11 seq=3 p0=9 p1=0`（IFPC off）→ `id=11 seq=4 p0=1 p1=1` → `id=11 seq=5 p0=0x10 p1=1` → `id=14 seq=6 p0=0 p1=0` → `id=11 seq=7 p0=2 p1=0`（preempt off）→ `id=11 seq=8 p0=0x1d p1=1`（AQE）→ `id=10 seq=9`。`HFI 11 ACK` 共 15 条 = 5×3 重复流，全部 ACK。

### 新事实与解释

1. **GPU 全程健康**：diag47 没有进入 `adreno8_hfi_failed()`，因而没有 `hfi_snap`/`hfi_why`；没有 Metal 分配失败。`BO_REL` 中 `last` 到 606、`retired` 到 605，超过 diag45b 故障时的 290，说明 GPU 执行了更多提交仍健康。
2. **BO_REUSE last=retired+1 是健康常态**：15 条 unique BO_REUSE 全为 `last=retired+1`（453/452、606/605 等），未触发 GPU 故障 → 单纯 BO VA 复用/`last>retired` 不是充分根因，优先级应让位于 HFI 首错分支。
3. **触摸事件洪水**：13:01:51.57 起 `input26-service` 连续上报 `tl: split`（1031 条，约 20 ms 一帧）至 13:02:33；尾部 backboardd 大量 `Event enqueue dropped` / `Event enqueue error:0xe00002e8 type:11`，最后一行 13:02:33.965792 后日志截断。`tl:` trace 来源已定位为 `root/bin/input26-service`（bundle 二进制内含 `tl: split` 字符串）。
4. **P3 未复现的原因候选**（Gemini 4-hydrogen，见 `API-2026-12-29-p3-diag47-gemini.md`）：(a) P3 时序敏感/偶发（高）；(b) diag46 在 BO allocate/release 热路径新增的 64 条 BO_REL + 32 条 BO_REUSE IOLog 经 USB CDC 同步输出，改变了 BO 与 GPU 提交时序（高）；(c) 触摸洪水让 GPU 保持活跃/拖住 SpringBoard（中）；(d) 日志在 Preferences 渲染点后 6 s 被截断（低；diag45b 故障早于 openapp27 返回 0）。
5. **CDC 日志重复**：`init: process 1` 1 次，但 `adreno8: 11: completed` 3 次、`hfi_tx` 36 条=9 unique×4 份；不是多次启动，比较计数时按 unique 计算。
6. 约 fastboot 后 168 s USB 端口消失、手机已回 A 槽 Android（11:57:27 uptime 141.77 s → 约 11:55:05 启动）。按当前系统约束不再查询重启原因/pstore、不做重启相关操作；此现象本身未定因。

## 2. 与外部 API 协同（Gemini）

- 用户本轮提供 Gemini 配置：`GOOGLE_GEMINI_BASE_URL=https://api.hzapi.vip`、模型 `gemini-2.0-flash`（该代理 `/v1/models` 仅列 `gemini-4-hydrogen`、`gemini-4-neon`；实测 `gemini-2.0-flash` 404 model_not_found，`gemini-4-neon` 524，最终用 **gemini-4-hydrogen** 成功）。
- 第一轮材料 `/tmp/p3-api-mat3/`（摘要、hfi_tx/ACK、BO 生命周期、日志尾部、diag46/47 源码、hwsched 启动序列、diag45b 根因）；输出：`API-2026-12-29-p3-diag47-gemini.md`（9,352 B）。
- 第二轮审查 diag48 实际补丁；输出：`API-2026-12-29-p3-diag48-review-gemini.md`（3,960 B）。
- 同轮旧 GPT 路由（gpt-6.1-sol @ responses）返回 HTTP 404，未产出分析；未伪造其结果。
- Gemini 结论：BO_REUSE 常态削弱 BO 生命周期假说；优先抓 HFI 首错分支；diag48 方案正确——彻底移除 BO 热路径 IOLog，128 项内存 ring（RESERVE/RELEASE 事件），只在故障快照一次性 dump 32 条；hfi_snapshot 增加 hfi_snap_sw；GPU_REPORT 路径调用只读 snapshot；`adreno8_context_retired()` 单次 MMIO 可保留；`snapshot_logs` 4 次合适；hfi_tx 可保留默认关闭。

## 3. diag48 实现（离线编译通过，未真机启动）

修改文件（`$K/xnu/files/bsd/dev/` 为准，build-macos.sh 会自动同步到 xnu-src）：
- `adreno8/adreno8_bo.c:228-319`：
  - 新增 `BO_EVENT_COUNT=128`、`struct bo_event {char op; int pid; uint64_t address,size; uint32_t last,retired;}`、`bo_events[]`、`bo_event_next`、`bo_note_event()`（`:244`）。
  - 新增 `adreno8_bo_dump_recent(unsigned max_n)`（`:257`）：`static bool dumped` 仅一次，打 `bo_recent total=… shown=… ring=128` + 最近 N 条 `bo_recent R/L addr=… size=…KB pid=… last=… retired=…`。
  - `bo_note_reserve()`（`:280`）：删除 diag46 的 4096 项扫描 + BO_REUSE diag21，改为 `bo_note_event('R', …, 0, 0)` + 写 `bo_history`。
  - `bo_note_release()`（`:311` 起）：删除 64 条 BO_REL diag21，改为 `bo_note_event('L', …, r->last_at_release, r->retired_at_release)`（仍采样 `adreno8_context_last()/retired()`）；`bo_say_record()` 的 last/retired 输出保留；`bo_history` 的 last/retired 字段保留。
- `adreno8/adreno8_bo_private.h:53-54`：声明 `void adreno8_bo_dump_recent(unsigned max_n);`。
- `adreno8/adreno8_hfi.c`：
  - `:51-85`：`adreno8_hfi_snapshot()` 在原有 `hfi_snap`（GMU 9 状态字）+ `hfi_snapq`（q0/1/2 头）之后，新增 `hfi_snap_sw <tag> seq=… step=… fault_bits=… secure=… direct=…`（`:75`）并调用 `adreno8_bo_dump_recent(32)`（`:78`）；导出 `adreno8_hfi_diag_snapshot(const char *tag)`（`:82`）。
  - `:645-647`：原 `hfi_tx` 打印改为需 `adreno8_hfi_trace`（默认 0）；`hfi_why`/`hfi_why_send` 仅失败分支调用，限流 32 行保持。
- `adreno8/adreno8_hwsched_private.h:42`：声明 `adreno8_hfi_diag_snapshot()`。
- `adreno8/adreno8_private.h:304`：`extern bool adreno8_hfi_trace;`。
- `adreno8/adreno8.c:275,405`：定义并 `PE_parse_boot_argn("adreno8_hfi_trace", …)`（默认 0）。
- `annibale/annibale_gpu_dispatch.c:369`：`annibale_gpu_report()` 在 `GPU_REPORT` diag21 之后、轮询 `adreno8_hfi_poll()` 之前调用 `adreno8_hfi_diag_snapshot("report")`，确保首错现场在恢复/轮询改变状态前抓取。

### 编译/打包

```
cd /Users/ht/WorkBuddy/2026-12-15-15-38-58/k90-port-ref/hackios-xnu-kernel
NO_WIFI=1 MAKE=/usr/bin/make ./xnu26/build-macos.sh > /tmp/diag48-build.log 2>&1   # BUILD_RC=0, 0 error
cp xnu-src/xnu-12377.121.6/BUILD/obj/DEVELOPMENT_ARM64_BCM2837/mach.development.bcm2837 $D/out/mach.development.onyx-diag48
python3 $D/tools/repack_boot.py --base $D/out/boot-ios26-onyx-diag45a.r54.img --kernel $D/out/mach.development.onyx-diag48 --output $D/out/boot-ios26-onyx-diag48.r54.img
```

产物：
- `$D/out/mach.development.onyx-diag48`：22,354,104 B，sha256 `45d9da10103ee9114131bcdb0f4696beaaa95985b4897e70b9326c5d859e45d3`；`llvm-nm` 含 `_adreno8_bo_dump_recent`、`_adreno8_hfi_diag_snapshot`；strings 含 `bo_recent`、`hfi_snap_sw`。
- `$D/out/boot-ios26-onyx-diag48.r54.img`：100,663,296 B，kernel_gz=32,645,339，dtb=966,906，sha256 `5c22166691abdac317df83b1b314eed8fff3b3c05346ab5d68cb0aa4f8865041`；cmdline(666 B) 同 diag45a。
- 编译日志：`diag48-build.log`（本目录；0 error）。
- 补丁脚本存档：`diag48-patch.py`（本目录）。

### 失败回退 / 开关

- `adreno8_hfi_trace=1`：可重新打开原 hfi_tx 9 行启动发送跟踪；默认 0，不产生正常路径 IOLog。
- `hfi_why`/`hfi_why_send`/`hfi_snap*`/`bo_recent` 仅在失败/`GPU_REPORT` 路径触发，无法在正常启动关闭；如新内核异常，直接回退已验证镜像 `out/boot-ios26-onyx-diag45a.r54.img`（或 diag47）。
- 旧 diag45a/cmdline 中的 `adreno8_floor=1 adreno8_inflight=2 adreno8_keep=1 adreno8_no_thermal=1 adreno8_speed=14` 继续保留（diag48 打包已继承，未加 `adreno8_ifpc`/`adreno8_preempt`）。

## 4. 下一次真机验证的观察清单（待允许真机启动后执行）

- 命令同 diag47：`capture_boot.py $D/out/boot-ios26-onyx-diag48.r54.img $D/out/logs/diag48-p3-live-YYYYMMDD.log 230`。
- 复现 P3 时 grep：
  - `AnnibaleGPU[diag21]: hfi_why ...`（首个 false 分支：gmu_fault/space_fault/q_idx/q_len/pump_*/poll_*/send_* 等）
  - `hfi_failed step=…` → `hfi_snap fail info=… init=… ctrl=… mask=… pwr=… rpmh=… busy=… ao=… fence=…`
  - `hfi_snapq fail q=0/1/2 st=… cap=… rd=… wr=…`
  - `hfi_snap_sw fail seq=… step=… fault_bits=… secure=… direct=…`
  - `bo_recent …`（32 条最近 BO reserve/release）
  - `GPU_REPORT why=…` 前的 `hfi_snap report …` / `hfi_snapq report …` / `hfi_snap_sw report …`
  - `RECOVER_ABORT`、`[A8-SNAP]`、`[Metal] Failed to allocate`、`newLinearTexture`
- 未复现时观察：`tl: split` 计数、`backboardd Event enqueue error`、是否出现 `hfi_why`/`GPU_REPORT`、日志截断时间点。

## 5. 状态

- ✅ diag47 真机结果分析完成（P3 未复现，无 hfi_why/hfi_failed；BO_REUSE 常态证据）。
- ✅ Gemini 协同两轮完成并落盘（gemini-4-hydrogen）。
- ✅ diag48 离线编译/打包/符号校验完成（未真机启动，未修改 A 槽 Android）。
- ⏳ 待下一轮真机验证（受当前系统约束：本轮未执行重启/刷写/重启原因查询）；若复现，按 hfi_why 首错分支决定 diag49（例如单变量 `adreno8_ifpc=1`/`adreno8_preempt=1` 或恢复顺序/K90 quiesce 对照）。
