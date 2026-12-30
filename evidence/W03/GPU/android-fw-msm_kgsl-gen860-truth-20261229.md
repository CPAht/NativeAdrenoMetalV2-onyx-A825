# W03 / GPU — Android 运行时 + 官方固件 + `msm_kgsl.ko` 反汇编真值汇总（2026-12-29）

> 目标：为 onyx（REDMI Turbo 4 Pro，SM8735 / Adreno 825 / chipid 0x44030000 / base 0x3d00000 / IRQ 332,112 / 1280×2772@120Hz）
> 的 HackiOS/XNU GPU 驱动（P3 HFI 取证 + S5 `cpp/pm4-a825` + 后续 S3/S6/S7）提供**设备专属真值**交叉验证。
> 数据来源三类：① 手机 A 槽 Android 运行时只读采集（adb root，未改动任何分区）；② `~/Downloads/onyx_images_OS4.0.4.0.XOLCNXM_17.0` 官方固件解包；
> ③ 手机 `/vendor_dlkm/lib/modules/msm_kgsl.ko` 反汇编（`xcrun llvm-objdump`）。

## 0. 文件清单（本目录下）

| 路径 | 内容 |
|---|---|
| `android-gpu-live-20261229.txt` | 手机 Android 运行时 sysfs / devfreq / debugfs / 模块参数 / 固件 sha256 / dmesg 全量原始输出（113 行） |
| `fw-extract/dtbo/dtbo_0_id0_rev0.dtb`、`dtbo.dts` | 官方 `dtbo.img`（magic 0xd7b7ab1e，1 条目 440477 B，dtc 15162 行）：仅 thermal cooling maps（lbat_0/1/2_gpu、socd_gpu0 → msm_gpu phandle），无 GPU 配置 |
| `fw-extract/vendor_boot/vendor_ramdisk.cpio`、`rd/` | 官方 `vendor_boot.img` v4（page 4096 / header 2128 / vendor_ramdisk_size 37688257 / dtb_size 966906 / bootconfig 204 B / vendor_ramdisk_table 1×108 B）；LZ4 legacy → cpio → 85 MB `rd/`（含 `governor_msm_adreno_tz.ko` 56648 B、`governor_gpubw_mon.ko` 41416 B、msm_drm/gpucc/dispcc 等；**无 msm_kgsl.ko**） |
| `fw-extract/vendor_boot/dtb.img`、`vendor_boot.dts` | 官方 vendor_boot 内嵌 DTB：966906 B，sha256 `752c99e86c76c8d1bdfe1e1ce6a3f5629b0e908464ec72bd01764d80ef12cb9d`，dtc 反编译 24064 行（修正偏移：dtboff = rdoff + align(vsize,4096) = 0x23f3000） |
| `fw-extract/android_modules/{msm_kgsl.ko,governor_msm_adreno_tz.ko,governor_gpubw_mon.ko}` | 手机 `/vendor_dlkm/lib/modules/` 拉取（msm_kgsl.ko 3,225,464 B，ELF64 aarch64 relocatable，not stripped，vermagic `6.6.57-android15-8-4k SMP preempt mod_unload modversions aarch64`，源路径 `../vendor/qcom/opensource/graphics-kernel/adreno_gen8_hfi.c` 等） |

## 1. 官方 DTB vs 手机运行时 DTB（GPU 节点逐行一致）

- 官方 `vendor_boot.dts` 1171 行 `msm_gpu: qcom,kgsl-3d0@3d00000`，与手机 `/sys/firmware` 合并后的 `evidence/Turbo4Pro/dtb/live-merged.dts` 1206 行节点逐行 diff（忽略 phandle）**为空**（各 405 行）。
- 官方固件原文常量（`vendor_boot.dts:1172-1190`）：
  - `compatible = "qcom,adreno-gpu-gen8-6-0", "qcom,kgsl-3d0"`；`qcom,gpu-model = "Adreno825"`；`qcom,chipid = <0x44030000>`
  - `qcom,ubwc-mode = <0x05>`；`qcom,min-access-length = <0x20>`（32）
  - `qcom,bus-table-ddr = <0x00 0xbebc2 0x209a8e 0x50a524 0x5caf6a 0x65ce03 0x7cb163 0xa3140c 0xbdf5c2 0xdbb3e5 0xfbc520 0x11bc718>`（11 档+0）
  - `reg = <0x3d00000 0x40000 0x3d50000 0x10000 0x3d61000 0x3000 0x3d9e000 0x2000 …>`；`interrupts = <0 0x12c 4 0 0x50 4>`（GIC SPI 0x12c=300、0x50=80；Linux/DT irq = SPI+32 → **332 / 112**，与用户给定 IRQ 332/112 一致）
  - `qcom,gpu-pwrlevel-bins` 含 speed-bin 0x00 / 0xd8 / 0xf2 三张表；运行时真读 speed-bin=0xf2(242)，11 档（见 §2）
  - `gmu: qcom,gmu@3d37000`：`qcom,gmu-freq-table = <0x1dcd6500 0x40 0x26be3680 0x80>`（500 MHz/64、650 MHz/128，与 XNU 现有 GMU 3 档表来源一致）

## 2. Android 运行时真值（A 槽 Android，boot_completed=1，serial 8b882c23）

> 原始输出：`android-gpu-live-20261229.txt`。adb 命令：`adb -s 8b882c23 shell "su -c '…'"`（uid=0 context=u:r:ksu:s0）。

### 2.1 频率/功率
- `gpu_model=Adreno825`；`num_pwrlevels=11`；`default_pwrlevel=10`、`min_pwrlevel=10`、`max_pwrlevel=0`、`thermal_pwrlevel=4`
- `gpuclk=264000000`，`max_gpuclk=873000000`（thermal cap 到 pwrlevel 4）
- `gpu_available_frequencies = 1150000000 1100000000 1050000000 937000000 873000000 763000000 688000000 644000000 510000000 362000000 264000000`
- devfreq `3d00000.qcom,kgsl-3d0`：min 264000000 / max 873000000 / governor `msm-adreno-tz`；`kgsl-busmon`：min 264000000 / max 1150000000 / governor `gpubw_mon`
- **对照 XNU**：`bsd/dev/adreno8/adreno8_cx.c:148-161` `adreno8_onyx_speeds[]` 11 档逐项与上表一致（264/362/510/644/688/763/873/937/1050/1100/1150 MHz；qcom,level 0x38/0x40/0x80/0xc0/0xe0/0x100/0x140/0x180/0x190/0x1a0/0x1b0=56..432；bus-freq 1/3/6/6/6/8/10/10/11/11/11）。→ **S0/S1 真值再证**。

### 2.2 特性开关（Android 全开）
- `ifpc=1`，`ifpc_count=0xCBF3E4`；`lpac=1`；`hwcg=1`；`preemption=1`，`preempt_count=0x63B`
- `acd=1`；`bcl=1`；`gmu_ab=1`；`l3_vote=1`；`bus_split=1`；`gpu_llc_slice_enable=1`；`gpuhtw_llc_slice_enable=1`；`lm=0`；`popp=0`；`clx=0`
- `ft_policy=0xC2`、`ft_long_ib_detect=1`、`ft_hang_intr_status=1`、`ft_pagefault_policy=0x0`
- `reset_count=154`、`pagefaults` 全 0、`gpufaults` 全 0（8 个 0）
- debugfs：`preemption/preempt_level=1`、`skipsaverestore=1`、`usesgmem=1`；`gmu_fault_policy=0`
- **对照 XNU**：`bsd/dev/adreno8/adreno8.c:400,402`：`adreno8_gpu8_ifpc` 仅在 boot-arg `adreno8_ifpc=1` 时开，`adreno8_gpu8_preempt` 仅在 `adreno8_preempt=1` 时开；diag45b 真机 cmdline 实测带 `adreno8_floor=1 adreno8_inflight=2 adreno8_keep=1 adreno8_no_thermal=1 adreno8_speed=14`，**未带 ifpc/preempt** → 真机当前 HFI 启动发的是 `{9,0,0}`、`{1,1,0}`、`{16,1,0}`、14、`{2,0,0}`、`{29,1,0}`、10（`adreno8_hwsched.c:139-174`）。与 Android 全开态不同，是候选变量（见 §4）。

### 2.3 固件与内存池（debugfs `globals`）
- dmesg 实际加载：`gen80000_sqe.fw`（/vendor/firmware）、`gen80000_aqe.fw`（/vendor/firmware）、**`gen80600_gmu.bin`**（`adreno-gen8-gmu 3d37000.qcom,gmu`）、`gen80000_zap.mbn`（/odm/firmware）
- 手机 sha256（与 `$D/fw/gpu/*`、`$D/fw/gen80000_zap.mbn` 一致）：
  - `gen80000_sqe.fw` `9c8f009…ad6b5`；`gen80000_aqe.fw` `f04cb97…fed20`；`gen80600_gmu.bin` `75b3282…5a80e`（88964 B）；`gen80000_zap.mbn` `f159b07…89c70`；`gen80000_gmu.bin` `1ad8175…863a5`
- debugfs `globals`（KGSL 分配池）：memstore 32768、ucode 114688 + 28672、capturescript 204800、capturescript_regs 819200、powerup_register_list 4096、GMU SCRATCH 4096、GMU KERNEL/USER PROFILING 4096、GMU RB ×5 各 32768、GMU SMMU INFO 4096、GMU CSW PRIV NON SECURE 11321344、GMU CSW PRIV SECURE 11321344、GMU CSW COUNTER 16384、GMU PREEMPTION 4096、GMU AQE BUFFER 16384
- snapshot：`ctxt_record_size=147456`、`gpu_client_pf=1`、`dump_all_ibs=N`、`coop_reset=0`、`break_isdb=0`
- 模块参数：`/sys/module/msm_kgsl/parameters/{gpu_sku_override=4294967295, gpu_speed_bin_override=4294967295, preempt_enable=N}`

## 3. `msm_kgsl.ko` 反汇编真值（gen8.6.0 / Adreno 825）

> 工具：`xcrun llvm-nm -S --defined-only` + `xcrun llvm-objdump -d` + 自写 `/tmp/ko_dump.py`、`/tmp/ko_dis.py`（rela 符号注释）。原始 `.rodata` 字节中指针字段为 0（由 `.rela.rodata` 重定位补全）。
> 关键符号地址：`adreno_gpu_core_gen8_6_0` `.rodata@0xff20`（0x100 B）；`gen8_hfi_*` 位于 `.text@0x5bc98..0x5d500`；`gen8_hfi_queue_write@0x5bc98`；`gen8_hfi_cmdq_write@0x5be7c`；`gen8_hfi_fault_snapshot@0x5c480`；`gen8_hfi_send_cmd_wait_inline@0x5c4c8`；`gen8_hfi_send_core_fw_start@0x5c4f0`；`gen8_hfi_send_generic_req_v5@0x5c5b8`；`gen8_hfi_send_feature_ctrl@0x5c6f0`；`gen8_hfi_send_bcl_feature_ctrl@0x5cc54`；`gen8_hfi_send_acd_feature_ctrl@0x5ced8`；`gen8_hfi_send_ifpc_feature_ctrl@0x5d0a4`；`gen8_hfi_start@0x5d3f4`；`hfi_feature_to_string@0x88c`。

### 3.1 `adreno_gpu_core_gen8_6_0`（`.rodata` 0xff20，原始 qword）
```
0000: ffffffff00080600   (+0x00：gen 号 0x080600=gen8.6.0；高 32=0xffffffff)
0018: ->+27396            (+0x18：指针/偏移)
0020: 0x000c79c6
0028: ->adreno_gen8_hwsched_gpudev
0030: ->adreno_gen8_perfcounters
0038: 0x04000000          (+0x38：gmem base = 64 MiB)
0040: 0x000260000         (+0x40：gmem size = 2,490,368 B = 2432 KiB = 0x260000)
0048: 0x0080000000000020  (+0x48 低 32 = 0x20：min_access_length = 32 B)
0050: 4                   (+0x50：4 = CCU 数；+0x58=0 未观测到 slice 字段，slice=2 依据真机 probe/pm4_a825_hw.h)
0088: 3                   (+0x88：3 = ? 数量常量，命名未定)
0098: 0x00cfffff00000005  (+0x98 低 32 = 0x5：UBWC version 5)
00b0: 0x0034b000          (+0xb0：? 3440640 B 捕获/调试区大小)
00b8: 0x10                (+0xb8：highest_bank_bit = 16)
00c0: ->gen8_6_0_snapshot_block_list
00c8: 0x0bebc200          (+0xc8：0x0bebc200 = 200 MHz? 或频率常量)
00d0: 0x0000000100000001  (+0xd0 = 1,1)
00e0: 0x00a3140c          (+0xe0：0xa3140c = DDR bus 表第 8 档带宽，同 DT bus-table-ddr)
00e8: 0x00001a9000000000
```
与既有真值逐项吻合：**gmem base 0x04000000 / size 0x260000 / UBWC 5 / bank 16 / min_access 32 / 4 CCU**（slice=2 不在该结构可观测偏移内，依据真机 probe 与 `pm4_a825_hw.h`）（`pm4_a825_hw.h`、`resource_contract.h`、真机 diag45a 日志）。补充：官方 DT `qcom,ubwc-mode=5`、`qcom,min-access-length=0x20` 为固件级原文依据。

### 3.2 HFI 队列布局 & 门铃（gen8.6.0 实现）
`gen8_hfi_queue_write(dev, queue, msg, dwords)`（0x5bc98，`queue<0x12` 检查；dwords 必须 4 的倍数? `tst w3,#3`）：
- 队列表基址 `[dev-0x1440]`；第 q 个队列头 `base + 0x30*q`（`umaddl x8, w1, 0x30, x12`）
- 状态字 `[head+0x18]` 非 0 才可用（`ldr w8,[x8,#0x18]` → `cbz` 返回 -22）
- 容量 `[head+0x24]`；读指针 `[head+0x40]`；写指针 `[head+0x44]`
- 环形数据区 `base + (0x350 | q<<12)`（queue0=0x350、queue1=0x1350、queue2=0x2350，各 4 KiB=1024 dword），空位填 `0xfafafafa`（`mov w13,#0xfafa; movk ...`）
- `gen8_hfi_cmdq_write`（0x5be7c）：写 queue 0 后，若成功则 `kgsl_regmap_write(dev+0x1778, 1, 0x1f994, 1)` → **门铃寄存器偏移 0x1f994**
- **对照 XNU**（`adreno8_wire_private.h:104-129` + `adreno8_hfi.c:42,73,93`）：`ADRENO8_HFI_HEADER(q)=6+12q`（dword）= 24+48q 字节（0x18+0x30q ✓ 与 Android 完全同构）；`header+12`=容量、`header+40`=读、`header+44`=写（对应 +0x24/+0x40/+0x44 ✓）；queue 缓冲区 1024 dword，空位 `0xfafafafa` ✓；`GMU_HOST2GMU_SET=GMU(0x1f994)`（`adreno8_private.h:176`）✓。→ **XNU HFI 队列/门铃实现与 gen8.6.0 Android 驱动 bit 级一致**，不是 P3 的格式错误。

### 3.3 HFI 14 core firmware start（与 XNU 一致）
`gen8_hfi_send_core_fw_start`（0x5c4f0，0xc4 B）：栈上构造 `{u32 0x0e, u32 0}`（8 B）→ `gen8_hfi_send_cmd_wait_inline(dev, payload, 8, &result)`；失败 `_dev_err` + `gmu_core_fault_snapshot(dev, 6)` + 返回 -22。
- **对照 XNU**（`adreno8_hwsched.c:161`）：`adreno8_hfi_send(14, &handle /*0*/, 1, "HWSCHED core firmware")` → 同 payload `{14,0}`。✓
- 说明 diag45b 恢复期 HFI 14 失败不是 payload/ID 写错，而是 GMU 侧对 14 的响应/状态异常（`diag46` 的 `hfi_send` reason 将定位）。

### 3.4 HFI feature ID 真值表（`hfi_feature_to_string` @0x88c，索引 1..29）
| ID | 名 | ID | 名 | ID | 名 |
|---|---|---|---|---|---|
| 1 | HWSCHED | 2 | PREEMPTION | 7 | LM |
| 9 | IFPC | 11 | BCL | 12 | ACD |
| 16 | KPROF | 17 | BAIL_OUT_TIMER | 18 | GMU_STATS |
| 21 | CLX | 23 | LSR | 24 | LPAC |
| 25 | HW_FENCE | 26 | PERF_NORETAIN | 27 | DMS |
| 29 | AQE | | | | |

（其余 3/4/5/6/8/10/13/14/15/19/20/22/28 在该表为 `"unknown"`。）

### 3.5 Android `gen8_hfi_start`（0x5d3f4，0x268 B）与 XNU 启动序列差异
Android 观测顺序：
1. `gen8_hfi_send_gpu_perf_table`（HFI 15，gen8 性能表）
2. `gen8_hfi_send_cmd_wait_inline(dev, dev-0x1438, 0x280 /*640 B*/, result)`（大块 inline 配置，未完全解码）
3. `gen8_hfi_send_acd_feature_ctrl`（0x5ced8）：若 `[dev+0x3421]` 则发 feature 12（ACD）val=1 → 再发 276 B（0x114）结构（`dev-0x11b8` 缓冲）via `cmd_wait_inline`；后随 `{0x0d, 0x70, 0x2c…}` 等
4. 若 `[dev+0x3425]` 非 0 → `gen8_hfi_send_generic_req_v5` 发 16 B `{0x0b, 0x0b, 1, [dev+0x3a00]}`（=feature 11 BCL，val=1）
5. `gen8_hfi_send_clx_feature_ctrl`（feature 21 CLX）
6. `gen8_hfi_send_ifpc_feature_ctrl`（0x5d0a4）：若 `[dev-0x107c]==3` → feature 9 IFPC，val=1，**param=`[dev+0x3a2c]`**
7. `gen8_hfi_send_core_fw_start`（HFI 14 `{14,0}`）
8. `kgsl_pwrctrl_setup_default_votes`

XNU 当前（`adreno8_hwsched.c:137-174`，diag45b cmdline 无 ifpc/preempt）：`HFI 11 {9,0,0}` → `{1,1,0}` → `{16,1,0}` → `HFI 14 {0}` → `HFI 11 {2,0,0}` → `{29,1,0}` → `HFI 10 START`。
- **更正（外部 API 复核）**：GPU 性能表 HFI 15 与带宽表 HFI 3 **并非缺失**——XNU 在 `adreno8_hfi.c` `adreno8_step_tables()`（HFI step 13，约 765-848 行：`send(15, …)` @约 803、`send(3, …)` @约 848）已在 HWSCHED 启动前发送。表内容是否逐字段同 Android 未对照（候选，需 payload 对比）。
- 共有：feature 1/2/9/16/29 + 14 + 10（ID 映射全部对得上）。
- **Android 额外在 `gen8_hfi_start` 发的**：640 B inline 配置、ACD(12)+276 B struct、CLX(21)、BCL(11)、IFPC 的 param、以及顺序上 ACD/CLX/IFPC 在 core_fw_start 之前；XNU 的 `{29,1,0}`（AQE）在 core_fw_start 之后。API 判定这些只是候选差异，不能凭猜测补发（详见 `API-2026-12-29-p3-diag46-android-gen860-hfi.md` §B/C）。
- 以上差异是否与 P3（正常 2.5 min 后 `hfi_poll` 失败 + 恢复期 14 失败）相关**尚未定论**，已提交外部 API（gpt-6.1-sol）分析；diag46 先作为只读取证不改序列，任何 feature 追加都以 diag46 日志 + API 结论为前提，且必须保留回退开关（boot-arg）。

## 4. 对四条硬纪律的交叉核对

1. **825 不套 740/K90 常量**：gmem 0x260000、4 CCU、2 slice、UBWC 5、bank 16、min_access 32 有官方 DT（`qcom,ubwc-mode=5`、`qcom,min-access-length=0x20`）+ Android 运行时（`gpu_model=Adreno825`）+ `adreno_gpu_core_gen8_6_0` + 真机 probe 四重一致；`cpp/pm4-a825/include/pm4_a825/pm4_a825_hw.h` 现有常量与之一致，无需采用 740 的 3 MiB/96×32/3048×2032 或 K90 12 MiB/6 CCU/3 slice。
2. **GMEM 由 XNU 探测**：`adreno8_gpu.c:472-507` GMEM probe（读 `GEN8_UCHE_CCHE_GC_GMEM_RANGE_MIN_LO/HI/MAX`）为运行时唯一裁定路径；本轮 Android 值只作为对照真值写证据，不进驱动写死。
3. **iOS26 前端**：继续用 K90 `annibalemetal.m` `_MTLDevice + initWithAcceleratorPort: + AnnibaleGPU(MSM-shaped)`；`msm_kgsl.ko` 只读反汇编，不引入 IOGPUMetalDevice/0x4147。
4. **零 Vulkan/Turnip/libLLVM**：本轮无任何第三方图形栈引入；`msm_kgsl.ko` 仅做离线反汇编取证。

## 5. 下一步（待执行/待真机）

- **P3**：diag46（`out/boot-ios26-onyx-diag46.r54.img`）与在其上追加只读快照的 diag47（`out/boot-ios26-onyx-diag47.r54.img`，见 `P3-diag47-readonly-snapshot.md`）均已离线编好；外部 API（`API-2026-12-29-p3-diag46-android-gen860-hfi.md`）意见：**先真机跑一次 diag46/diag47 拿到 `hfi_why` 首错分类，再决定 diag48 是否加 feature/改顺序**；新增消息默认必须 boot-arg gated 且单变量测试（`adreno8_ifpc`/`adreno8_preempt` 已有开关，暂不默认开；ACD/CLX/BCL/LPAC/HW_FENCE/640B inline payload 未完整解码，不能猜）。
- **S5/S7**：`pm4_a825_hw.h` 的 `NUM_CCU=4 / NUM_SLICES=2 / UBWC_VERSION=5 / TILE_ALIGN=64×32 / GOP 1280×2772` 与本轮真值无冲突；`MACROTILE_MODE` 仍待寄存器级复核。
- `super.img` 未解包（暂不影响 GPU；S3 Mesa gen8 源码树仍缺，另议）。