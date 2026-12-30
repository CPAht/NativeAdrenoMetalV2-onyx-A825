# P3 diag50：SMMU TLBIVA 高位截断修复 + guard PTE 释放同步（2026-12-29）

## 1. 根因（与 diag49 证据闭环）
- diag49 日志：`smmu_fault ctx=0 fsr=0x8 far=0x17f890800`，当前 leaf PTE 为 RW、非 guard、非 EXTERNAL。
- BO 事件：同 IOVA `0x17f890000` 旧 RO BO 144KB `released_ms=3` 后 1ms 被新 RW BO 112KB 复用并 commit 成功，GPU 命令流 `ts1838_ib0` 引用 `0x1_7f890000`；旧只读 TLB 翻译未失效导致 permission fault。
- 根因在 `adreno8_smmu.c:1228-1229`：`SMMU_GRANULE_MASK` 为 32 位，`~SMMU_GRANULE_MASK` 提升到 `uint64_t` 高 32 位全 0；`va=0x17f890000` 被算成 `start=0x7f890000`，逐页 `TLBIVA` 发到错误低 4GB IOVA。
- K90 v0.3.9 对照：`/Users/ht/WorkBuddy/k90-825/xnu/files/bsd/dev/adreno8/adreno8_smmu.c:1181-1183` 已用 `~(uint64_t)SMMU_GRANULE_MASK`；`adreno8_bo.c:787-791` 在 release 清 guard PTE 后调用 `adreno8_space_publish_range(address+size, 4096)`。
- Gemini 协同：`prompt-2026-12-29-p3-diag49-fault.txt` → `API-2026-12-29-p3-diag49-fault-gemini.txt`（`gemini-4-hydrogen`），确认掩码截断是 P0 主因，建议同时修 guard PTE publish，保持 `adreno8_tlbiva=1`。

## 2. 修改源码（canonical `$K/xnu/files/bsd/dev/adreno8/`，编译时复制到 xnu-src）
- `adreno8_smmu.c:1225-1252` `adreno8_smmu_tlb_invalidate_range()`
  - `start = va & ~(uint64_t)SMMU_GRANULE_MASK`（1230）
  - `end = (va + size + SMMU_GRANULE - 1) & ~(uint64_t)SMMU_GRANULE_MASK`（1231）
  - 新增前 3 次高 VA 范围诊断 `tlbiva range va=... start=... end=... pages=...`（1232-1239）
  - 保留 `adreno8_tlb_by_address=1`，<=64 页走逐页 TLBIVA，否则 `space_sync`
- `adreno8_bo.c:1076-1098` `adreno8_bo_release()`
  - 保持 onyx 语义：只有 `guard != NULL && *guard == bo_guard_pte` 才清零（1088）
  - 清零后新增 `adreno8_space_publish_range(&adreno8_gpu_space, address + size, SMMU_GRANULE)`，失败 `bo_fail("release TLB synchronization")`（1090-1091）
- 未改动任何 825 硬件真值（GMEM 2432KiB/4 CCU/2 slice/UBWC5/1280x2772 GOP 保持由 probe 裁定）；未引入 740/830 常量。

## 3. 构建与镜像
- 编译命令：`cd $K && ./xnu26/build-macos.sh > /tmp/build-diag50.out 2>&1`
- 结果：`BUILD_RC=0`；日志归档 `diag50-build-20261229.log`（仅有既有警告）。
- 内核：`out/mach.development.onyx-diag50` 22,354,368 B，sha256 `09e878b9c3f2ac8a83e26cb95797bf0cb3cf634f5079b6e0145e5dab55e3ee03`
- 启动镜像：`out/boot-ios26-onyx-diag50.r54.img` 100,663,296 B，sha256 `19b9632a0e540e95c1673763c8baeaaac10cd5f7b7a7cc026e54c1e8830c88aa`
- 打包：`python3 tools/repack_boot.py --base out/boot-ios26-onyx-diag48.r54.img --kernel out/mach.development.onyx-diag50 --output out/boot-ios26-onyx-diag50.r54.img`（沿用 diag48 665B cmdline + NUL，未加 tlbiva=0）

## 4. 真机 RAM-only 运行结果（diag50）
- 启动：`13:15:15 fastboot boot rc=0`；`13:15:34` CDC 端口枚举；日志 `out/logs/diag50-20261229.log`（697,941 B，归档 `evidence/W03/GPU/diag50-20261229.log`）；`13:20:55` capture 结束；随后 adb `8b882c23` 已回 Android。
- 64 位 VA 证据（说明高位已保留）：
  - `tlbiva range va=0x13ff80000 start=0x13ff80000 end=0x13ffb9000 pages=57`
  - `tlbiva range va=0x13ff40000 start=0x13ff40000 end=0x13ff79000 pages=57`
  - `tlbiva range va=0x13ffbc000 start=0x13ffbc000 end=0x13ffc0000 pages=4`
- 无故障：`smmu_fault` 0 次、`A8-SNAP` 0 次、`GPU_REPORT why=faulted` 0 次、`Failed to allocate MTLTexture` 0 次、`nm_v2_batch_commit failed` 0 次、TLB sync timeout 0 次。
- GPU 实际工作：`[NM-V2 pid=...]` 1039 条、`FENCE-DONE` 78 条；pid 27/35/127/246/273 均有 draw/dispatch；例：`[NM-V2 pid=273] FENCE-DONE #11 fence=34 ... ms=2.09 draws=9`。
- 同 VA 权限升级复用验证：`bo map handle 335 4194304 bytes at 0x181e00000 ro=1` → `bo map handle 360 12582912 bytes at 0x181e00000 ro=0`，未再触发 SMMU fault。
- Preferences：`openapp27 t=95 workspace=... responds=1 bundle=com.apple.Preferences`；`annibale: Preferences: started as uid 501`（pid 305）。
- 本次运行异常点（与 GPU fault 分开）：日志在 t≈110s / 697,941 B 处停止增长（末尾为 `aonsensed[311] triggered unnest ...` 截断），但内核随后仍完成 `annibale_auto_reboot=300` 并回到 Android；无 panic/SMMU/BO_FAIL 记录。更像 USB CDC 日志输出停滞或应用启动后锁/竞争，需下一轮定位，不是 diag49 的 SMMU permission fault。

## 5. 回退开关
- 保留 `adreno8_tlbiva` 默认为 1；**不要**再使用 `adreno8_tlbiva=0`（上次无 USB 日志，Gemini 亦建议保持 1）。
- 本次修复无独立 boot-arg 开关；回退镜像：`out/boot-ios26-onyx-diag45a.r54.img`（已测基准）或 `out/boot-ios26-onyx-diag49.r54.img`（复现旧 fault 用）。
- 证据归档：`diag50-20261229.log`、`diag50-capture-20261229.out`、`diag50-build-20261229.log`、`diag50-key-evidence-extract-20261229.txt`。