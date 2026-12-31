# onyx GPU 上电决策：zap 的真实来源，与 GMU/HFI 的启动次序

- 日期：2026-12-31
- 适用：Redmi Turbo 4 Pro / onyx / SM8735 / Adreno 825（`chip_id 0x44030000`，`gen8.6.0`）
- 证据：`evidence/FW-onyx-OS4.0.4.0/{zap-compare.txt,kgsl-symbols.txt,kgsl-gen8-functions.txt,fw-manifest.txt}`
- 结论先行：**zap 不需要改驱动去读 odm 分区**；odm 的 `gen80000_zap.mbn` 要在 **userland 构建期** 进 `fw/`。
  GMU/HFI 现有次序与厂商符号暴露出的模型不冲突，要改的只有「zap 的位置」和「签名文件必须用本机原件」两处。

---

## 1. zap：从 odm 到驱动的完整链路（已定，已落地）

### 1.1 驱动侧读的不是 UFS 分区，而是打包进 APFS 的 `fw/`

`bsd/dev/adreno8/adreno8_zap.c:141`

```c
data = annibale_image_file("fw", "gen80000_zap.mbn", &size, &disk);
```

`annibale_image_file()`（`bsd/dev/annibale/annibale_image.c:167`）先 `disk=1` 再 `disk=0`，逐个
`mdevlookup(disk)` → `mdevgetkernelrange()` → `apfs_file(base, dir="fw", name)`，也就是从 **md1（ramdisk）
/ md0（flashboot.apfs）这两块 APFS 卷里的 `fw/` 目录**读文件，能原地映射就直接返回指针，否则拷到内核堆。

⇒ 驱动侧**不存在**「去 vendor/odm 分区找文件」这件事：它只有一个目录名 `fw`。
所以「odm 来源」只能在构建期解决。

### 1.2 构建期链路（已核对到具体行）

| 步骤 | 位置 | 事实 |
|---|---|---|
| 源 | `turbo4pro-port/onyx/fw-gpu/` | 5 个文件：`gen80000_{sqe.fw,aqe.fw,gmu.bin,zap.mbn}` + `gen80600_gmu.bin` |
| 拷贝 | `hackios-xnu-userland/userland/build.sh:420` | `cp ../fw-gpu/* root/fw/` |
| 进卷 | 同 `build.sh` 打 `flashboot.apfs` | `root/fw/*` 落在 md0 的 `/fw/` |
| 读回 | `adreno8_zap.c:141` | 校验规则见 §1.3 |

### 1.3 驱动接受的格式（`adreno8_zap_parse()`，已用 Python 逐条复刻到 `tools/fw/zap_check.py`）

- ELF32-LE，`e_ehsize=52`、`e_phentsize=32`、`e_version=1`，`2 ≤ phnum ≤ 32`；
- 程序头 0：`type != 1` 且 `p_offset == 0`，`p_filesz` 就是「元数据长度」（要 ≥ 头表末尾、≤ 文件大小）；
- 其余程序头：`flags & 0x07000000 == 0x02000000` 的是 **hash/签名段**（只能一个）；
  `type == 1 && memsz > 0` 且带 `0x08000000` 的是可加载段；
- 收尾：`minimum` 4 KiB 对齐、`metadata ≤ 4096 B`、`hash ≤ 4096 - metadata`、`memory_size ≤ 0x2000`。

### 1.4 实测：本机 odm 的 zap 与原先打包那份「代码相同、签名不同」

| 文件 | 大小 | sha256 | metadata | 代码段 | hash 段 |
|---|---|---|---|---|---|
| `odm_a:/firmware/gen80000_zap.mbn` | 12,088 | `f159b075…` | 148 B | 948 B @4096 | 3,896 B @8192 |
| 旧 `fw-gpu/gen80000_zap.mbn`（k90 来源） | 12,088 | `288c7f33…` | 148 B | 948 B | 3,896 B |
| `vendor_a:/firmware/gen70900_zap.mbn` | 12,088 | `4ee516f1…` | 148 B | **1072 B** | 3,896 B |
| `vendor_a:/firmware/gen70e00_zap.mbn` | 12,088 | `2b810117…` | 148 B | **1948 B** | 3,896 B |

逐字节差（以 odm gen8 为基准）：

- 对旧打包那份：**总共 96 B，全部落在 3,896 B 的 hash 段**（头 0 B、代码段 0 B）⇒ 同代、不同签名；
- 对 gen70900：3,040 B（头 4、代码 664、hash 2,288）；对 gen70e00：3,632 B（头 4、代码 752、hash 2,289）
  ⇒ 跨代连代码段长度都不同。

两侧都通过 `zap_check.py`（`ACCEPT`）。也就是说：**解析层无法区分签名对错**，签名由 TZ 的 PAS 校验，
错了只会在 `PAS 0x42000205` 那一步返回非 0。历史 run 里没打通过这一步，不能排除就是签名不对。

### 1.5 已做的动作

```
turbo4pro-port/onyx/fw-gpu/gen80000_zap.mbn            ← 换成 odm_a 原件（f159b075…）
turbo4pro-port/onyx/fw-gpu/gen80000_zap.mbn.k90orig-20261231  ← 旧件留档（288c7f33…）
```

驱动代码**不改**。理由：改成分区读取要多一套 UFS/EROFS 读取栈，而构建期放文件是零成本且可审计；
再加一条构建期断言（sha256 == `f159b075…`）就足以防止回退。

### 1.6 剩下要证的

- `PAS 0x42000201/0x42000202/0x42000205` 三条命令在 onyx 上是否都返回 0（真机日志才能回答）；
- 若被拒，下一步退路是核对 `ADRENO8_ZAP_BASE = 0x9b09a000` 是否与 DTB 的 `gpu_microcode_region@94e9a000`
  + `zap-shader` 的 `memory-region` 一致（DTB 里区间 8 KiB，驱动按 `0x2000` 起映射，需要逐字对齐确认）。

---

## 2. GMU/HFI：现有次序 vs 厂商符号暴露出的模型

### 2.1 我们驱动的 23 步（`adreno8.c:374-379`）

```
outside → gpucc → cx_power → cx_awake → clocks → first_words → gmu_memory → smmu_read
→ gmu_space → firmware → gmu_start → queues → tables → core_start → gx_power
→ gpu_memory_verify → gpu_cp_init → zap → secure_exit → scratch_test → last_look
→ context_test → service
```

### 2.2 厂商侧（`msm_kgsl.ko` 真实符号表，见 `kgsl-gen8-functions.txt`）

| kgsl 函数 | 大小 | 对应我们哪一步 |
|---|---|---|
| `gen8_gmu_probe` | 1,468 B | `gpucc → … → gmu_space`（DTCM 读写、log/HFI 两块保留区） |
| `gen8_gmu_parse_fw` / `gen8_gmu_load_fw` | 740 / 588 B | `firmware` |
| `gen8_gmu_oob_set` | 572 B | `gx_power`（GX 关时的带外唤醒） |
| `gen8_hfi_start` | 616 B | `gmu_start` + `queues` |
| `gen8_hwsched_hfi_start` | 1,420 B | `queues` 之后的 hwsched 侧握手（我们只做了 shim） |
| `gen8_hwsched_boot_gpu` | 1,064 B | `core_start → gpu_cp_init` |
| `gen8_hwsched_process_msgq` | 9,504 B | 我们的 `adreno8_hfi_pump/step_queues`（消息面） |
| `gen8_start` | 4,916 B | 整个 `adreno8_step_service` 之后的上层 |
| `gen8_ringbuffer_submitcmd` | 3,360 B | 我们现在的提交路径（RB 直提） |
| `gen8_hwsched_submit_drawobj` | 1,784 B | 安卓现役提交路径（hwsched） |
| `gen8_preemption_{init,start,callback,schedule,trigger}` | 676/564/560/584/1,124 | 我们没有 |

三点可以直接下的判断：

1. **两条提交路径在 gen8 里都还在**（`ringbuffer_submitcmd` 与 `hwsched_submit_drawobj` 并存），
   所以我们现在走 RB 直提不是死路，出首帧不需要先补 hwsched。
2. **HFI 是必须的**：`gen8_hfi_*` 一整套（queue read/send、send gpu perf table、hfi_start）说明 GMU 的
   时钟/带宽投票、perf 表下发全走 HFI；我们 `adreno8_hfi.c`（1,079 行）已有队列头/读写/中断/pump/投票，这条线是对的。
3. **`gen8_gmu_oob_set` 的存在**说明 GX 断电时 GMU 需要带外唤醒，这与我们 `gx_power` 步对应。

### 2.3 唯一要调整的地方：zap 的位置

我们现在的次序是 `gpu_cp_init → zap → secure_exit`，即**先把 CP 拉起来，再申请 PAS 保护内存**。
从符号面看不出 kgsl 的调用顺序（只有函数集合），但从 PAS 的语义看，先让 CP 起来再保护它要用的区间，
会让「保护」与「首次访问」谁先发生变成不确定事件。因此决策：

- **保持代码现状不改**（不在没有真机证据时改启动次序，避免把已通过的前 17 步弄乱）；
- 在 `ADRENO8_ZAP_BASE` 与 DTB 微码区对齐核对完成、且真机 PAS 三条命令有日志之后，
  再决定是否把 `zap` 提前到 `firmware` 之前（作为一个**单变量** A/B，配 `EXTRA` 启动参数开关）。

### 2.4 明确的待验证清单

1. 真机 `PAS 13` 三条命令返回值（`0x42000201 / 0x42000202 / 0x42000205`）。
2. `gen80600_gmu.bin` 与我们的 HFI 版本号协商：run93 用 `gen80000_gmu.bin` 时 GMU 回 `HFI fatal 100 / 0x3ec`，
   现在包里两份都有，需确认打包取的是 `gen80600`（`build.sh:420` 会一起拷进 `fw/`，运行时优先 80600）。
3. HFI `INTID = 32 + 0x130` 与 DTB `kgsl_3d0_irq` 的对应关系（中断没到就是死等，n=1 复现过）。
