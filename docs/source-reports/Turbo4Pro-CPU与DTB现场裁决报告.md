# REDMI Turbo 4 Pro (SM8735 / onyx) CPU MIDR 与簇拓扑现场裁决报告

> 采集时间：2026-12-28 16:05–16:10 GMT+8
> 设备：`8b882c23`，`25053RT47C` / `onyx`，`Redmi/onyx/onyx:17/CP2A.260605.016/OS4.0.4.0.XOLCNXM:user/release-keys`，KernelSU root (`uid=0(root) context=u:r:ksu:s0`)
> 原始证据：`evidence/Turbo4Pro/cpu/*`、`evidence/Turbo4Pro/dtb/*`（均留原始输出）

---

## 1. 裁决结论（一句话）

**Word 核对表的 CPU MIDR 值错误，簇数正确（4 簇），bugreport 的 MIDR 读数正确且被现场 DTB+sysfs 完全证实**：
Turbo 4 Pro 实为 **1× Cortex-X4 (`0xd82`) + 7× Cortex-A720 (`0xd81`)**，按 EPSS 频率域分成 **4 个域：`2+3+2+1`（cpu0–1 / cpu2–4 / cpu5–6 / cpu7）**，即 Word 所写 `1+3+2+2` 的同一多重集，只是 CPU 编号顺序不同。

---

## 2. 三方证据对质

| 来源 | CPU MIDR | 簇拓扑 | 裁决 |
|---|---|---|---|
| `混合路线核对表_Turbo4Pro.docx` | X4 `0xD47`、A720 `0xD82` | 4 簇 `1+3+2+2` | **MIDR 错**（`0xD82` 实为 X4，非 A720；`0xD47` 非 X4）；簇数 4 与多重集 `{1,2,2,3}` 正确 |
| `bugreport-2026-12-26-160508.zip` → `FS/proc/cpuinfo` | cpu0–6 `0x41/0x0/0xd81/r1`；cpu7 `0x41/0x0/0xd82/r1` | 未给簇 | **MIDR 正确**，现场复测完全一致 |
| **现场 2026-12-28 合并 DTB + sysfs** | `cpuinfo` 同上；DTB 全 8 核 `compatible="qcom,kryo"`（不细分 ARM 核名） | `qcom,cpufreq-epss` 4 个 freq-domain，对应 `2+3+2+1` | **最终权威** |

MIDR 数值的 ARM 官方出处：Linux `arch/arm64/include/asm/cputype.h`（Mark Rutland 2024-06 提交 `arm64: cputype: Add Cortex-X925 definitions` 上下文）：
- `#define ARM_CPU_PART_CORTEX_A720 0xD81`
- `#define ARM_CPU_PART_CORTEX_X4   0xD82`
- `#define ARM_CPU_PART_CORTEX_X925 0xD85`
- `#define ARM_CPU_PART_CORTEX_A725 0xD87`

因此 Word 中的 `A720=0xD82` 恰好把 X4 的 part 号安到了 A720 上，`X4=0xD47` 也是错的。

---

## 3. 逐核实测表（`/proc/cpuinfo` + sysfs + DTB 三表合并）

| 逻辑 CPU | DTB `cpu@N` / MPIDR (`reg`) | MIDR (`implementer:variant:part:r`) | ARM 核 | freq-domain (DTB `qcom,freq-domain`) | `capacity-dmips-mhz` | `cpuinfo_max_freq` | `cpuinfo_min_freq` | `cpu-idle-states` phandle |
|---:|---|---|---|---|---|---|---|---|
| 0 | `cpu@0` / `0x000` | `0x41:0x0:0xd81:r1` | Cortex-A720 | `<7 0>` (domain 0) | `0x400`=1024 | 2,016,000 kHz | 364,800 kHz | `<4 5>` |
| 1 | `cpu@100` / `0x100` | `0x41:0x0:0xd81:r1` | Cortex-A720 | `<7 0>` (domain 0) | `0x400`=1024 | 2,016,000 kHz | 364,800 kHz | `<4 5>` |
| 2 | `cpu@200` / `0x200` | `0x41:0x0:0xd81:r1` | Cortex-A720 | `<7 3>` (domain 3) | `0x400`=1024 | 3,014,400 kHz | 480,000 kHz | `<c d>` |
| 3 | `cpu@300` / `0x300` | `0x41:0x0:0xd81:r1` | Cortex-A720 | `<7 3>` (domain 3) | `0x400`=1024 | 3,014,400 kHz | 480,000 kHz | `<c d>` |
| 4 | `cpu@400` / `0x400` | `0x41:0x0:0xd81:r1` | Cortex-A720 | `<7 3>` (domain 3) | `0x400`=1024 | 3,014,400 kHz | 480,000 kHz | `<c d>` |
| 5 | `cpu@500` / `0x500` | `0x41:0x0:0xd81:r1` | Cortex-A720 | `<7 1>` (domain 1) | `0x400`=1024 | 2,803,200 kHz | 480,000 kHz | `<14 15>` |
| 6 | `cpu@600` / `0x600` | `0x41:0x0:0xd81:r1` | Cortex-A720 | `<7 1>` (domain 1) | `0x400`=1024 | 2,803,200 kHz | 480,000 kHz | `<14 15>` |
| 7 | `cpu@700` / `0x700` | `0x41:0x0:0xd82:r1` | **Cortex-X4** | `<7 2>` (domain 2) | `0x485`=1157 | 3,206,400 kHz | 480,000 kHz | `<1a 1b>` |

CPufreq policy 交叉核对（`/sys/devices/system/cpu/cpufreq/policy*`）：
- `policy0`: `0 1`，`qcom-cpufreq-hw`，2,016,000 kHz
- `policy2`: `2 3 4`，`qcom-cpufreq-hw`，3,014,400 kHz
- `policy5`: `5 6`，`qcom-cpufreq-hw`，2,803,200 kHz
- `policy7`: `7`，`qcom-cpufreq-hw`，`cpuinfo_max_freq=3,206,400`，`scaling_max_freq=2,956,800`

DTB `cpufreq_hw: qcom,cpufreq-hw`（phandle `<7>`）：
```
compatible = "qcom,cpufreq-epss";
reg = <0x17d91000 0x1000 0x17d92000 0x1000 0x17d93000 0x1000 0x17d94000 0x1000>;
reg-names = "freq-domain0", "freq-domain1", "freq-domain2", "freq-domain3";
interrupts = <0x00 0x1e 0x04  0x00 0x1f 0x04  0x00 0x13 0x04  0x00 0x2e2 0x04>;
```
即 GIC SPI 30 / 31 / 19 / 738 → INTID 62 / 63 / 51 / 770（触发类型 4 = 高电平）。

---

## 4. 对 K90 移植的直接后果（必须改代码，不能沿用）

| 项 | K90 v0.3.9 (`annibale` / SM8750) | Turbo 4 Pro (`onyx` / SM8735) | 移植动作 |
|---|---|---|---|
| `xnuloader/platform_private.h` `core_mpidr` | `{0, 0x100, 0x200, 0x300, 0x400, 0x500, 0x10000, 0x10100}`（Aff2=0 六核 + Aff2=1 两核） | `{0, 0x100, 0x200, 0x300, 0x400, 0x500, 0x600, 0x700}`（全 Aff2=0，Aff1=0..7） | **必改**：`platform_turbo4pro.core_mpidr` 用上列 8 值；`platform_core_index()` 才能正确匹配 |
| `small_cores` | `0x3f`（cpu0–5 中核，cpu6–7 Prime） | **`0x7f`**（cpu0–6 全 A720，仅 cpu7 为 X4） | 按核型设 `0x7f`；`small_cores_after` 建议先设 `0`，避免 `GenericARMPE.cpp:506` 默认 28 秒后才拉起 7 个核 |
| `ANNIBALE_DUAL_CLUSTER` / `annibale_cpu_topology.h` | `ANNIBALE_DUAL_CLUSTER=1`，`annibale_k90_classify_mpidr()` 用 **Aff2∈{0,1}** 分 E/P 两簇 | 8 核 Aff2 全为 0，会被全部判为 E 簇，`dual_class=false` | **禁用 `ANNIBALE_DUAL_CLUSTER`** 或重写分类器为 4 域 / 2 类（A720 7 核 + X4 1 核）；不要硬套 K90 的 `Edge` 矩阵与 `die_cluster_id=Aff2` |
| cpufreq 驱动常量 | `annibale_cpufreq_scmi.inc`（SCMI `0x17b4e000` / doorbell `0x17830000`）与 `annibale_cpufreq_gemnoc.inc`（`0x24100000`） | `qcom,cpufreq-epss`：`0x17d91000..0x17d94000` | **整块重写**为 EPSS 4 域寄存器与频率表；默认 `cpufreq=0`，逐域打开验证 |
| 启动参数 | `cpufreq=1`、`small_cores_after=0`、`ANNIBALE_DUAL_CLUSTER=1` | 新增/调整 `epss_domains=4` 一类门控；先关双簇宏 | 单步 boot-arg 打开，串口与 `/sys` 对照留证 |

> 补充：DTB 中全部 8 个 CPU 节点 `compatible = "qcom,kryo"`、`enable-method = "psci"`，没有 `qcom,cluster-type` 或 `cluster-type` 字符属性，因此不能靠 DTB 字符串区分 E/P，只能靠 MIDR + `qcom,freq-domain` + `capacity-dmips-mhz`。

---

## 5. 合并 DTB 来源与复现命令

实时合并树由内核暴露的 `/sys/firmware/fdt` 直接取（847,177 B），已包含 bootloader 叠加的 dtbo 与运行时更新：

```sh
adb pull /sys/firmware/fdt evidence/Turbo4Pro/dtb/live-merged.dtb
dtc -I dtb -O dts -o evidence/Turbo4Pro/dtb/live-merged.dts evidence/Turbo4Pro/dtb/live-merged.dtb
# 仅有 reg_format 警告（fastrpc compute-cb 的 4 字节 reg），不影响 CPU/外设节点解析
```

DTB 根节点：
```
model = "Qualcomm Technologies, Inc. Onyx based on SM8735";
compatible = "qcom,tuna-mtp", "qcom,tuna", "qcom,tunap-mtp", "qcom,tunap", "qcom,mtp";
qcom,msm-id = <0x2a9 0x10000 0x28f 0x10000>;
qcom,board-id = <0x08 0x00>;
```
