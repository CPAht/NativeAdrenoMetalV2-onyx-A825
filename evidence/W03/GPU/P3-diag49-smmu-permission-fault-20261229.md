# P3 diag49 SMMU permission fault 定位与 Gemini 协同（2026-12-29）

## 1. 真机故障证据（diag49）
- 日志：`out/logs/diag49-20261229.log`（1,269,140 B，归档 `evidence/W03/GPU/diag49-20261229.log`）
- 抓取：`13:04:11 fastboot boot OK`，`13:04:29 /dev/cu.usbmodem80101` 枚举，`13:09:51` 收尾。
- 首条 fault：
  `smmu_fault ctx=0 fsr=0x8 far=0x17f890800 fsynr0=0x50013 fsynr1=0x4 sctlr=0x27 leaf_pte=0x80000bfccc8f47 guard_pte=0xe00008d4970ec3 is_guard=0 is_external=0`
  - FSR=0x8：SMMU permission fault；当前 leaf PTE 为 RW、非 guard、非 EXTERNAL。
- 地址所有者/复用时间线：
  - 旧 `ro BO 0x17f890000+0x24000`（144KB，pid244 SpringBoard），`released_ms=3`，`last=retired=1837`。
  - 旧 RO BO 释放 1ms 后，同 IOVA 新 `rw BO 0x17f890000+0x1c000`（112KB，pid244）reserved/mapped/commit 成功（`tag=0x2`，含新 guard 共 116KB）。
  - `ts1838_ib0` 命中 `0x7f890000`，邻域为 `0x1_7f890000` 64 位地址；`GPU_REPORT why=faulted last=1838 retired=1837`、`A8-SNAP wait_timeout fence=1838`。
- 结论：旧只读映射释放后同 IOVA 改为读写，SMMU 仍命中旧只读 TLB 翻译，触发 `FSR=0x8`。

## 2. 根因（与 K90 v0.3.9 对照）
- `$K/xnu/files/bsd/dev/adreno8/adreno8_smmu.c:1228-1229`（diag49 时）：
  ```c
  uint64_t start = va & ~SMMU_GRANULE_MASK;
  uint64_t end = (va + size + SMMU_GRANULE - 1) & ~SMMU_GRANULE_MASK;
  ```
  `SMMU_GRANULE=4096u`，`~SMMU_GRANULE_MASK` 是 32 位 `0xfffff000`，提升到 `uint64_t` 高 32 位为 0。
  `va=0x17f890000,size=0x24000` 时算成 `start=0x7f890000,end=0x7f8b3000`，逐页 `TLBIVA` 全部写到错误 IOVA（丢失 `0x100000000` 高位），真实 `0x17f890000` 旧 TLB 从未失效。
- K90 v0.3.9 对照 `/Users/ht/WorkBuddy/k90-825/xnu/files/bsd/dev/adreno8/adreno8_smmu.c:1181-1183` 已修为 `~(uint64_t)SMMU_GRANULE_MASK`，并注释“mask is 32 bits wide: inverted as it is, it takes the upper half of the address away”。
- 另有 K90 `adreno8_bo.c:787-791` 在 `adreno8_bo_release()` 清 guard PTE 后调用 `adreno8_space_publish_range(address+size, 4096)`，避免旧 guard 只读翻译在 VA 复用后触发同样权限 fault；onyx 当时只 `*guard=0`，未 publish。

## 3. Gemini 协同
- 请求：`prompt-2026-12-29-p3-diag49-fault.txt`（3,676 B）
- 模型/端点：`gemini-4-hydrogen` @ `https://api.hzapi.vip/v1/chat/completions`（stream）
- 输出：`API-2026-12-29-p3-diag49-fault-gemini.txt`（12,681 B）
- 关键结论：
  1. 32 位掩码截断足以解释本次 `0x17f890800` permission fault，列 P0 主因。
  2. `bo_release` 缺 guard `publish_range` 必须一起修；保持 onyx“相邻 client-chosen BO 占用 guard 则不动”语义，仅在 `*guard == bo_guard_pte` 时清 0 + publish。
  3. 保持 `adreno8_tlbiva=1`，不要用 `adreno8_tlbiva=0` 做回退（此前 340s 无 USB 日志回 Android，提示 `space_sync` 全上下文路径仍需专项审计）。
  4. 建议 diag50 日志检查 `tlbiva range` 的 64 位 start 高位保留，真机验证进桌面→设置→子页面无 fault/白卡片。

## 4. 证据归档
- `diag49-20261229.log`、`diag49-capture-20261229.out`、`diag49-fault-evidence-extract-20261229.txt`
- `prompt-2026-12-29-p3-diag49-fault.txt`、`API-2026-12-29-p3-diag49-fault-gemini.txt`
- `P3-diag49-build-20261229.md`（diag49 构建与 A/B 状态更新见该文件）