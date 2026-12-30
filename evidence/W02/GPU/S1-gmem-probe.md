# W02 / GPU — S1 补完：XNU 侧 GMEM 窗口「探测先行」真机验证（diag45a）

日期：2026-12-29 10:45 CST
设备：Redmi Turbo 4 Pro (onyx / SM8735 / Adreno 825 / chipid 0x44030000)，RAM-only `fastboot boot`

## 1. 规则校准：gen8 没有 `GMEM_RANGE_MAX`

用户提示词里写「读 `GEN8_UCHE_CCHE_GC_GMEM_RANGE_MIN_LO/HI` 与 `GMEM_RANGE_MAX`」。按 Mesa pin
`85fda3b36405` 的寄存器表（本地：`~/WorkBuddy/nativemetal-825/cpp/pm4-a740/third_party/mesa-registers/xml/adreno/a6xx.xml`）核实：

| 行号 | 定义 | variants |
|---|---|---|
| 1208-1209 | `UCHE_GMEM_RANGE_MIN` / `UCHE_GMEM_RANGE_MAX` (0x0E0B / 0x0E0D) | **A6XX-A7XX** |
| 1226-1227 | `UCHE_CCHE_GC_GMEM_RANGE_MIN` / `UCHE_CCHE_LPAC_GMEM_RANGE_MIN` (0x0f08 / 0x0f0a) | **A8XX-** |
| 4427-4428 | `SP_HLSQ_GC_GMEM_RANGE_MIN` / `SP_HLSQ_LPAC_GMEM_RANGE_MIN` (0xae10 / 0xae12) | **A8XX-** |

结论：A8XX 只有 4 个 `*_GMEM_RANGE_MIN`（64-bit），**不存在** A8XX 的 `GMEM_RANGE_MAX`；
不得虚构该寄存器（攻略文档 §1.2 已注明同一结论）。GMEM 容量只能由外部真值（KGSL `GETPROPERTY`：
`gmem_sizebytes=0x260000` = 2432 KiB、`UCHE_GMEM_VADDR=0x04000000`，见 `W1/GPU/P-GAP-825-寄存器真值报告.md`）
+ XNU 上电后回读 MIN 寄存器交叉校验。

## 2. 本轮内核改动（S1：XNU 探测阶段先读后写，不再无条件写死）

文件（双份同步：`xnu-src/xnu-12377.121.6/bsd/dev/adreno8/adreno8_gpu.c` 与 `xnu/files/bsd/dev/adreno8/adreno8_gpu.c`）
`~/WorkBuddy/2026-12-15-15-38-58/k90-port-ref/hackios-xnu-kernel`：

- `adreno8_gpu.c:472-507` `gpu_register_config()`：在写 GMEM 窗口之前，先读
  `GEN8_UCHE_CCHE_GC_GMEM_RANGE_MIN_LO/HI`、`GEN8_UCHE_CCHE_LPAC_GMEM_RANGE_MIN_LO`、
  `GEN8_SP_HLSQ_GC_GMEM_RANGE_MIN_LO`、`GEN8_SP_HLSQ_LPAC_GMEM_RANGE_MIN_LO` 并打印
  `adreno8: GMEM probe pre: ...`；
  - 若上电残留值落在 `[0x04000000, 0x10000000)` 且 1 MiB 对齐 → 采纳为基址（`GMEM probe adopt ...`）；
  - 否则打印 `GMEM probe use KGSL-verified base 0x04000000 (size 0x260000)`，写
    `UCHE_CCHE_GC_GMEM_RANGE_MIN` 与 `SP_HLSQ_GC_GMEM_RANGE_MIN` 的 LO/HI = 0x04000000/0；
- `adreno8_gpu.c:536` `diag18 A825 TRUTH` 行（原有）继续把回读值与 UBWC/VA/TRAP 一起打印；
- 未改分配器、TLB、UBWC 策略；未写死任何 830 常量（`grep 0xc00000` 在 `bsd/dev/adreno8`、`bsd/dev/annibale` 为 0 命中）。

## 3. 编译与镜像

```
cd ~/WorkBuddy/2026-12-15-15-38-58/k90-port-ref/hackios-xnu-kernel
NO_WIFI=1 MAKE=/usr/bin/make ./xnu26/build-macos.sh      # rc=0, 0 error（日志见 diag45-build.log）
python3 ~/WorkBuddy/onyx-ios26/tools/repack_boot.py \
  --base  …/turbo4pro-ios26/out/boot-ios26-onyx-diag35.r54.img \
  --kernel …/turbo4pro-ios26/out/mach.development.onyx-diag45 \
  --cmdline-file …/onyx-ios26/docs/external-api/2026-12-29-diag37e-cmdline.txt \
  --output …/turbo4pro-ios26/out/boot-ios26-onyx-diag45a.r54.img
```

- kernel `mach.development.onyx-diag45` sha256 `9b9695baa3759b8f80f33b1decae67f24a43c8740364fc3e32bf90671bd26c55`
- image `boot-ios26-onyx-diag45a.r54.img` sha256 `20c4791a24c98cfd7321d36083ba6649dde1938fe06d74f072c91f5888796870`
- cmdline：基线（无 `sensors_onyx`/`mesa_onyx`/`modem` 开关）
- 日志：`…/turbo4pro-ios26/out/logs/diag45a-s1-gmem-probe-capture-20261229.log`
  sha256 `57518fa60f80175a3bb3e7e99e32249552fbb6b96ed2d6958c10d5dc401fb42a`（932,011 B）

## 4. 真机运行日志（三处 GPU bring-up，均为同一结论）

```
1735: adreno8: GMEM probe pre: uche_min=0 (lo=0 hi=0) lpac_min=0 sp_min=0 sp_lpac_min=0
1736: adreno8: GMEM probe use KGSL-verified base 0x04000000 (size 0x260000)
1737: adreno8: diag18 A825 TRUTH va_start=0x100000000 va_size=0x300000000 gmem_base=0x4000000
      gmem_bytes=0x260000 uche_trap_base=0x1fffffffff000 highest_bank_bit=16 ubwc_mode=5
      ubwc_swizzle=6 macrotile_mode=1 MMIO gmem=0x4000000 sp_nc=0x6 tpl1_nc=0x6 gras_nc=…
（5084-5086、6444-6445 重复同一序列）
```

- 上电残留窗口寄存器全 0 →「由 XNU 探测裁定」的结论落为：**无从固件继承，只能采用 KGSL 实测量 0x04000000 / 0x260000**（不是写死猜值）。
- 通过指标：`wrc=0` 82 次；日志末尾 `[BootUI] Cleaning up BKDisplayRenderOverlayAppleLogo`、`[TouchEvents] contact 1 … touching`（SpringBoard 已起、桌面可交互）；无 `SMMU fault`、无 panic；`BO_FAIL/refused/NO_RANGE` 仅 5 条历史计数行。
- 回退开关：`adreno8=0`（`adreno8.c:385`，不解析到非 0 值即不启用 GPU 驱动）；本次改动自身的失败回退为「保留 KGSL 基址分支」——若上电 base 无效即走 `else` 分支写 0x04000000。

## 5. 平台侧复核（同轮重跑，全绿）

- `tools/verify_schemas.py` → PASS（见 `w02-checks.txt`）
- `tools/verify_mesa_pin.py` → PASS: all 11 Mesa XML headers bit-exact reproduced（见 `w02-checks.txt`）
- `cargo test --workspace` → 全部 `ok`（2/29/7/52/4 项等，见 `w02-cargo-test.txt`）