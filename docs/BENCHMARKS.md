# GitHub 同类项目实证基准（2026-12-30 采集，可复核）

> 采集方式：GitHub REST API（`repos` / `git/trees` / `commits`）+ `raw.githubusercontent.com` 一手 README / patch。
> 所有星标数与推送时间为 **2026-12-30 20:57 CST** 快照；下文所有指标均注明来自该项目 README 或其仓库内文件，非推测。

## 1. 总榜：原生 `NativeAdrenoMetalV2` 做得最成功的项目

| 排名（按综合实证） | 仓库 | Stars / Forks | GPU / SoC / OS | 一手实证高水位 |
|---|---|---|---|---|
| **1（总体最成功）** | [`breezeczz/UniXNU-caihong`](https://github.com/breezeczz/UniXNU-caihong) | **77 / 7**，推送 2026-12-29 | Adreno 750 (`0x43051401`) / SM8650 / macOS 27.3 (`26C62`)，16 KiB 原生页 | `NativeMetal Route 3 v559`（基于 `UniXNU@e839161` PR #457 + `NativeMetal@7634a87` PR #145），Cross-Language LLVM LTO + PAC 审计；**9/9 项真机验收通过**，`239,286` GPU jobs、`187,804` 次 UBWC 检查零错误；CP2077 `44.57 / 31.89 / 63.98 FPS`（1024×724 FSR2 Q3）；3DMark SNL `12.4728 FPS` / WLE `26.6282 FPS`；Geekbench 6 Metal **8/8**、CPU **32/32**；`llama.cpp` Metal `15.00/9.00 t/s`；桌面 144 Hz `144.8/145.0/142.4 fps`；UFS 4.0 持久化双系统；全硬件（音频/相机/Wi-Fi/USB-C DP/温控/电池）均已实机验证 |
| **2（最完整工程体系 + 上游 PR 闭环）** | [`zus12873/unixnu-huanmeng`](https://github.com/zus12873/unixnu-huanmeng) | **71 / 25**，推送 2026-12-27 | Adreno 740 / SM8550 / macOS 27.3 (`26C5035r`) | 硬件验证矩阵覆盖 Boot/16K-4K 混合页表、GPU、Display/DP、CPU、Wi-Fi/AirDrop/AirPlay、输入音频、电源睡眠、Apple ID/App Store；22 个 fork 钉住同一 `cd88dp6-16k` 基线；8 Ready + 5 Draft PR 回灌上游（含 `NativeMetal#81`、`Adreno740#34`）；CP2077 `19.22 Avg FPS`；严格区分 Hardware verified / Host only |
| **3（CI 与独立 bundle 工程化）** | [`TongHuaQWQ/UniXNU-uke-macOS`](https://github.com/TongHuaQWQ/UniXNU-uke-macOS) | **27 / 42**，推送 2026-12-30 | Adreno 732 (`0x43030b00`) / SM7675 / macOS 27.3 | `TongHuaQWQ/NativeMetal@7035cd1`（A732 V3b + PR #102 `ir3_spill` 修复）+ `Adreno740` 16K 4×4K SMMU Slab；Geekbench 6 Metal **10,561**、CPU `1302/3925`；独立 `build-nativemetal-v2.yml` 产出 `NativeAdrenoMetalV2.bundle`（用户态插件不重编 XNU）；~8 分钟零队列 Linux CI；硬件验证 Wi-Fi/BT/键盘/触控板/休眠/SEP |
| **上游主线** | [`UniXNU/NativeMetal`](https://github.com/UniXNU/NativeMetal) | **49 / 68**，HEAD `2ff51c48d9`（2026-12-29） | **仅 Adreno 740/750** | `objc/NativeAdrenoMetalV2` → `cpp/air-to-nir`（AIR 2.9 → NIR → A740 IR3）→ `rust/metal-plan` → `cpp/pm4-a740` → `rust/backend-xnu-adreno`；Mesa pin `85fda3b36405`；最新提交 `#155` A740 barrier coherency、`#153` serial-order，**未见 gen8/A8xx IR3 合入主线** |

## 2. 与本机最接近的 Gen8（A8xx）成功项目

| 仓库 | 硬件 / OS | 关键事实（直接决定本机补齐顺序） |
|---|---|---|
| [`chashaochang/NativeMetal-Adreno830`](https://github.com/chashaochang/NativeMetal-Adreno830) | **Adreno 830 (`0x44050001`) / SM8750 / iOS 26.6.2** | **最接近本机的 Gen8 + iOS 26 标杆**：93 提交，导出 `NativeMetal.patch`（49 文件 / 2.29 MB）+ `Mesa.patch`（22 文件 / 49 KB，覆盖 `freedreno_devices.py`、`ir3_a6xx.c`、`ir3_nir.c`、`ir3_ra.c`、`ir3_sched.c`、`ir3_preamble.c`、`ir3_merge_regs.c` 等）；Wave 5/6/7A/7B/7C 真机通过 Stage-3 `Test1..Test6`、`FAULTS_AFTER=0`、0 崩溃；120 帧游戏（`FPS 120 / 10ms`）真机截图；A/B 优化 `newTexIOS 1087.6→97.1 us/f`、`88.4→110.2 fps`；Linux `arm64e` 交叉构建脚本与 `build_gpu_clean.sh`；干净构建二进制 `15,891,024 B` 与真机在用版尺寸/符号一致（确定性哈希尚未验收） |
| [`wenchen98/Y700-5th-Gen-macOS-NativeMetalV2`](https://github.com/wenchen98/Y700-5th-Gen-macOS-NativeMetalV2) | Adreno 840v2 (`0x44050a31`, gen8_2_1) / SM8850P / macOS 27.3 | `BaldurGpu` + `NativeAdrenoMetal` + `BaldurMetalGL` 实机验证硬件 Metal、1200 MHz/18 OPP DCVS、OpenGL-over-Metal 3D（CorelDRAW 2026 正常渲染）、165 Hz 桌面；UFS 4.1 持久化 APFS 与锁 BL 免解双系统；Wi-Fi 7/BT/DP/VPU 4.0/休眠全链路 |
| [`Aruona/UniXNU-iceland-opd2513-12g`](https://github.com/Aruona/UniXNU-iceland-opd2513-12g) | Adreno 840 (`0x44050a31`) / SM8850P / macOS 27.3 | GPU 标 `device-verified`：Adreno 840 内核驱动 + 纯 `UniXNU/NativeMetal`（`AGXAccelerator`）+ DCVS；DPU 13.0 4 层合成 + UBWC 6.0 直扫 + 60/90/120/144 Hz DFPS |
| [`insen01/yupei-adreno825-metal-build`](https://github.com/insen01/yupei-adreno825-metal-build) | **同 GPU Adreno 825 / SM8735** / iPadOS 27.0.1 | 657 文件，含 `.github/workflows/build-a825-metal.yml`、`patches/mesa/turnip-a825-yupei.patch`、`scripts/data/native-air-compiler-inputs.json`；但其 `drivers/AdrenoMetal/README.md` 明写是 **Deprecated / Legacy Fallback（`metal2vulkan` + Turnip）**，不是「AIR → NIR → IR3 → PM4」零 Vulkan 原生栈。可作同 GPU 的固件/板级交叉参考，**不能当作 NativeMetal V2 成功标杆** |
| [`deanu/NativeMetal-A830`](https://github.com/deanu/NativeMetal-A830) | A830 / erhai | README 基本仍是 A740 原文（实验性用户态），无完整真机验收矩阵 |

## 3. 主线工程契约（`UniXNU/LLM-Docs`）

`native-metal/README.md` 定义 7 项前置工程契约与 120 Hz 三档验收：A 档 avg ≥ 118 FPS、p99 ≤ 12.5 ms；B 档 Liquid Glass avg ≥ 110 FPS；C 档重型 3D 60 Hz 稳 60 FPS；GPU/display PR 在真机自测通过前保持 Draft。这些门槛属于 `sheng` 3048×2032 基线，**onyx 1280×2772@120 Hz 必须先建立自身基线，不直接照搬数字**。

## 4. 本仓库（CPAht/NativeAdrenoMetalV2-onyx-A825）在基准中的位置

- 硬件代际：Adreno 825 (`0x44030000`, gen8.6.0) 与 A830/A840 同属 Gen8，但 GMEM `0x260000`（2432 KiB）、4 CCU / 2 slice、UBWC 5 / swizzle 6、1280×2772@120 Hz 均为 onyx 自身真值。
- 与上述成功项目的差距详见 [`GAP-ANALYSIS.md`](GAP-ANALYSIS.md)；一句话：**内核侧已在真机跑通（基线 23G90）并修掉多条致命链；用户态 `[NM-V2 pid=...]`/`FENCE-DONE` 同样只在 23G90 经 K90 通路取得，且该通路不含本仓 `cpp/pm4-a825` 发射代码；原生 A825 编译链（Mesa gen8 IR3 主机已通）、独立 `pm4-a825` 全量发射器（主机对拍完成，真机未接管）、`AnnibaleTransport` 后端、120 Hz/GOP 对接与持久化/性能验收均未闭环，目标 iOS 27.2 `24B119` 侧尚无任何上机证据**。
- 版本口径：[`TARGET.md`](TARGET.md)。上面所有「真机」指标均来自 **23G90 基线**，不得当作 24B119 的验收。
