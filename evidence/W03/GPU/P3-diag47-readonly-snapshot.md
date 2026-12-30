# P3 — diag47：在 diag46 上追加的只读 HFI 失败快照 + 发送记录（2026-12-29，未真机启动）

> 依据外部 API（gpt-6.1-sol）对 Android gen8.6.0 真值的复核意见：`API-2026-12-29-p3-diag46-android-gen860-hfi.md` §C1/E
> ——**先保持 diag46 的只读状态机/寄存器写序列不变，只在既有失败点补 GMU 只读寄存器 + 队列头快照 + 现有 HFI 发送的字数/前两字记录，然后真机跑一次拿到首错分类**；不在本轮加入任何新 HFI feature/改启动顺序。

## 改动（仅 `bsd/dev/adreno8/adreno8_hfi.c`，已同步 `$K/xnu/files/bsd/dev/adreno8/adreno8_hfi.c`）

- 新增 `adreno8_hfi_snapshot(tag)`（`adreno8_hfi.c:45-76`）：限 4 次，纯读：
  - GMU 只读字：`GMU_GMU2HOST_INFO(0x1f992)`、`GMU_FW_INIT_RESULT(0x1f81c)`、`GMU_HFI_CTRL_STATUS(0x1f980)`、`GMU_GMU2HOST_MASK(0x1f993)`、`GMU_PWR_CLK_STATUS(0x1f7e8)`、`GMU_RPMH_POWER_STATE(0x1f7e9)`、`GMU_CX_BUSY_STATUS(0x23b0c)`、`GMU_AO_INTERRUPT_STATUS(0x23b05)`、`GMU_AHB_FENCE_STATUS(0x23b13)` → 一行 `AnnibaleGPU[diag21]: hfi_snap fail info=… init=… ctrl=… mask=… pwr=… rpmh=… busy=… ao=… fence=…`
  - 队列头只读：对 q=0/1/2 打 `hfi_snapq fail q=… st=… cap=… rd=… wr=…`（不推进 read 指针，不写 GMU/队列）。
- `adreno8_hfi_failed()`（`adreno8_hfi.c:170`）在既有 `hfi_failed step=…` 后调用 `adreno8_hfi_snapshot("fail")`（`:176`）；其余状态机/寄存器写/恢复顺序与 diag46 相同。
- `adreno8_hfi_send()`（`adreno8_hfi.c:633-638`）：对现有发送 ID 3/10/11/14/15 限 28 行记录 `hfi_tx id=… what=… seq=… n=… p0=… p1=…`（发出前记录，仅参数与入队前 payload）；ID 30（DCVS/speed）不记。注意 API 复核指出 HFI 15/3 已由 `adreno8_step_tables()`（`adreno8_hfi.c:804`，send 15 @`:842`、send 3 @`:887`）发过，并非缺失。

## 编译/打包（离线，BUILD_RC=0，0 error）

```
cd /Users/ht/WorkBuddy/2026-12-15-15-38-58/k90-port-ref/hackios-xnu-kernel
NO_WIFI=1 MAKE=/usr/bin/make ./xnu26/build-macos.sh > /tmp/diag47-build.log 2>&1   # BUILD_RC=0
cp xnu-src/xnu-12377.121.6/BUILD/obj/mach.development.bcm2837 \
   $D/out/mach.development.onyx-diag47         # 22,353,960 B，sha256 3f5660df91ea265f48034d52ee3cc2e261ca18949058789e8b886a20208e9899
python3 $D/tools/repack_boot.py --base $D/out/boot-ios26-onyx-diag45a.r54.img \
   --kernel $D/out/mach.development.onyx-diag47 --output $D/out/boot-ios26-onyx-diag47.r54.img
# 100,663,296 B，kernel_gz=32645766，sha256 3d2e1acb8dea32e1536ef7dd3ec7e681da7c34a3bb9cf364d64de46d27d1c905
# loader/ramdisk/resident/bootlogo/cmdline(666 B) 与 diag45a 相同
```
- 编译日志：`diag47-build.log`（本目录）。
- 符号校验：`xcrun llvm-nm $D/out/mach.development.onyx-diag47 | grep adreno8_hfi_snapshot` → 1 个符号。
- 回退：diag47 相比 diag45a 只多 diag21 打印（只读），无新增 boot-arg 开关；失败可直接回刷 `boot-ios26-onyx-diag45a.r54.img`（已验证能进系统）或 diag46。

## 运行日志预期（拿到真机串口后 grep）

- `AnnibaleGPU[diag21]: hfi_why <why> a=… b=… c=… d=…`（diag46 已有 21 个失败分支）
- `AnnibaleGPU[diag21]: hfi_failed step=<n>`
- `AnnibaleGPU[diag21]: hfi_snap fail info=… init=… ctrl=… mask=… pwr=… rpmh=… busy=… ao=… fence=…`（新增）
- `AnnibaleGPU[diag21]: hfi_snapq fail q=0/1/2 st=… cap=… rd=… wr=…`（新增）
- `AnnibaleGPU[diag21]: hfi_tx id=15/3/11/14/10 what=… seq=… n=… p0=… p1=…`（新增）
- `AnnibaleGPU[diag21]: hfi_send <why> id=… what=… seq=… x=…`（diag46 已有）
- `BO_REL addr=… size=…KB pid=… last=… retired=…` / `BO_REUSE addr=… size=…KB pid=旧->新 last=… retired=…`（diag46 已有）

## 状态

- ✅ 离线编译/打包/符号校验完成；**未做任何真机 fastboot boot 或重启**（遵守当前系统约束：涉及设备重启/自动重启脚本不得执行）。
- ⏳ 等真机启动权限/用户操作后抓 diag21 串口日志；按 API §E 的顺序：先拿 `hfi_why` 首错分支 → 再决定 diag48 是否做单变量 gated feature 实验（`adreno8_ifpc`/`adreno8_preempt` 暂不默认开；ACD/CLX/BCL/LPAC/HW_FENCE/640B inline payload 未解码，不猜）。

---

## 真机运行结果（2026-12-29 11:52–11:54，RAM-only）

- 已按用户授权用 `capture_boot.py` 启动 diag47，日志 `$D/out/logs/diag47-p3-hfi-live-20261229.log`（1,120,552 B），控制台 `$D/out/logs/diag47-capture-console.log`。
- **P3 未复现**：`GPU_REPORT`/`hfi_why`/`hfi_failed`/`hfi_snap`/`hfi_snapq`/`RECOVER`/`A8-SNAP`/`Metal Failed to allocate` 均 0 条；启动 HFI 9 条 unique 全部 ACK；`BO_REL` 125、`BO_REUSE` 15（unique 70/15，全部 last=retired+1，健康运行中也出现）；`tl: split` 1031 条（已定位来源为 `root/bin/input26-service` 二进制），13:02:33 尾部 backboardd 大量 Event enqueue dropped/error 后日志截断；约 168 s 后 USB 端口消失、手机回 A 槽 Android。
- 详细分析、Gemini 协同记录与 diag48（移热路径 BO IOLog→内存 ring + 故障快照统一 dump + hfi_snap_sw + 默认关闭 hfi_tx boot-arg）见 `P3-diag47-live-no-repro-and-diag48.md`。
