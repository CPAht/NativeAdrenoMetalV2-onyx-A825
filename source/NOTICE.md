# 源码来源与状态说明

| 目录 | 来源与基线 | 状态 |
|---|---|---|
| `nativemetal-825/` | `/Users/ht/WorkBuddy/nativemetal-825`，分支 `feat/adreno825-ios26` @ `85667e3`（基上游 `UniXNU/NativeMetal@19d7e705`） | 含 **3 个已修改未提交文件**（`pm4_a825_hw.h`、`pm4_a825_test.cpp`、`tools/run_cpp_tests.py`）与 **6 个未跟踪新增文件**（`emitter_a825.hpp/.cpp`、`ib_writer_a825.hpp/.cpp`、`mesa_a825_regs.hpp`、`pm4_a825_emitter_test.cpp`）。其自带 `README.md` 仍是上游 A740 描述，实际 A825 状态请以本仓 `docs/STATUS.md` 为准 |
| `kernel-gpu/` | `/Users/ht/WorkBuddy/2026-12-15-15-38-58/k90-port-ref/hackios-xnu-kernel` 分支 `onyx-port` @ `b2fd8d6` 之后的**未提交工作树** | 含 diag46–56 全部 GPU 改动（`adreno8_*`、`AnnibaleGPUMemory.inc`、`AnnibaleGPUNative.inc`、`MiniIOMobileFramebuffer.cpp`），对应补丁 `../patches/9901-onyx-gpu-diag46-56-uncommitted.patch` |
| `tools/` | `/Users/ht/WorkBuddy/onyx-ios26/tools/` | `build-nativemetal.sh` 依赖的 `build-stage2-ios26-arm64e.sh` 未随源码提供，不可直接一键重建 bundle（见 `docs/STATUS.md` §4） |
| `legacy-adrenometal-plugin/` | `/Users/ht/WorkBuddy/ios-onyx-build/ext/m2v/AdrenoMetal` | **已弃用 `metal2vulkan` + Turnip 路径**，仅作历史对照；不属于零 Vulkan `NativeAdrenoMetalV2` |
