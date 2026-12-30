# P3 diag56：`IB unmapped` 根因是 `adreno8_bo_mapped()` 误用页对齐 `bo_range()`（2026-12-29）

## 结论
diag55 首次抓到的 GPU 故障链
`context_fail what=IB unmapped` → `GPU_REPORT why=the ring is full ... smmu_fault=1` → `BO_ALLOC not-ready` → `Failed to allocate MTLTexture`
**不是 BO 提前释放，也不是 SMMU 硬件 fault**，而是 onyx 的 `adreno8_bo_mapped()` 把 IB 起始地址按 4 KiB 页对齐检查：

```c
size = round_up(size, 4096);
if (bo_state != BO_ENABLED || !bo_range(address, size)) return false;
```

而 `bo_range()` 要求 `((address | size) & 0xfff) == 0`。NativeMetal 的 IB 从池里按非 4 KiB 偏移切出（`adreno8_context_submit_slot` 只要求 4 字节对齐），于是 PTE 明明全部有效，却被 `bo_range()` 直接判 false → `IB unmapped`。

## 修复
文件：`$K/xnu/files/bsd/dev/adreno8/adreno8_bo.c` 的 `adreno8_bo_mapped()`：
- 不再对 `address` 本身调用页对齐 `bo_range()`；
- 改为 `first = address & ~0xfff`、`last = round_up(address + size, 4096)`，只检查 `[first, last)` 内的每个真实触及页；
- 保留 `bo_state == BO_ENABLED`、`ADRENO8_GPU_BO_START/END` 边界和溢出检查；
- 前 8 次遇到非页对齐 IB 时打印 `IB unaligned start ib=... words=... ok`（`annibale_gpu_diag21`，IOLog）。

同时在 `adreno8_context.c` 的 IB 拒绝分支保留更详细的 IOLog：
`IB-CHECK reject ... aligned=%u bo_enabled=%d bad_page=... pte=... guard=... why=1..5`
并只在 `why != 0` 时调用 `adreno8_bo_describe_fault()`。

## diag56 真机证据
- kernel：`out/mach.development.onyx-diag56` sha256 `019979a6c2ed0c235249f9d6a84a7c299233a0881fa588380ad025c335d577dc`
- boot：`out/boot-ios26-onyx-diag56.r54.img` sha256 `725601c2f8d3e35a03fc03c848546bc396539ecdbd0c133334d19f6f7815537b`
- 日志：`out/logs/diag56-20261229.log`（1.93 MB）
- 控制记录：`out/logs/diag56-control-20261229.txt`

关键行：
1. 实际出现 8 次非页对齐 IB，并被修复后的检查接受：
   ```
   AnnibaleGPU[diag21]: IB unaligned start ib=0x106221c80 words=1213 ok
   AnnibaleGPU[diag21]: IB unaligned start ib=0x106213240 words=2362 ok
   AnnibaleGPU[diag21]: IB unaligned start ib=0x106211580 words=1898 ok
   AnnibaleGPU[diag21]: IB unaligned start ib=0x106211a40 words=2554 ok
   AnnibaleGPU[diag21]: IB unaligned start ib=0x106211480 words=1213 ok
   AnnibaleGPU[diag21]: IB unaligned start ib=0x106211580 words=2362 ok
   AnnibaleGPU[diag21]: IB unaligned start ib=0x106201140 words=18398 ok
   AnnibaleGPU[diag21]: IB unaligned start ib=0x106211a40 words=1324 ok
   ```
   → 直接证明 `bo_range()` 页对齐要求就是 diag55 `IB unmapped` 的来源。

2. 整轮日志中：
   - `context_fail`：0 次
   - `GPU_REPORT`：0 次
   - `IB-CHECK reject`：0 次
   - `Failed to allocate MTLTexture`：0 次

3. 修复后应用提交正常：
   - Preferences(pid=271)：启动后 4 次提交全部 `rc=0` 且 `FENCE-DONE`（256x256，设置图标纹理；diag54 同形态）。
   - Maps(pid=325)：首次提交即 `rc=0 fence=8191 draws=6 rp=1206x2622(mrt=1,lay=1)`，`FENCE-DONE ms=5.62`；后续 `#2` 全屏、`#3/#4` 900x900 均完成。
   - 用户手动切换 TrollStore / Photos / FaceTime / MobileCal / Maps 期间 GPU 未再失败。
   - 自动 300 s 走 `MACH Reboot` 并成功回到 Android（ADB 可见）。

## 仍未闭环/后续观察
- Settings 主界面仍只看到 256x256 图标纹理提交（与 diag54 相同），尚未观察到 1206x2622 的 Settings 主页面提交；下次运行需要给 Settings 更长停留时间（用户多次快速切换），确认 P3 “点设置卡住”是否只剩 FrontBoard/场景切换一侧的问题。
- 日志仍有 `NO_RANGE reserve` / `bo map ... refused (2)`（diag56 104 次 refused，diag54 40 次）：用户态 IOVA 分配器与内核延迟释放/guard 表的冲突，可能是下一个需要修的稳定性问题。
- diag56 的 IB 诊断 `IB-CHECK reject` 与 `adreno8_bo_describe_fault` 保留，若再出现可直接定位到 bad page/PTE/BO 历史。
- 源码改动仍在 `$K/xnu/files/bsd/dev/adreno8/{adreno8_bo.c,adreno8_context.c}` 工作树，未提交到仓库。