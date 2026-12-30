# 参考源码来源与许可说明

本目录收录 `https://github.com/defixoff/hakios-onyx-27.2` HEAD `90766d16d6`（2026-12-28）的 GPU 相关源码、补丁与构建脚本，仅作分析与移植参考，**不是本项目的运行代码**。

| 目录 | 上游路径 | 许可/出处（按上游声明） |
|---|---|---|
| `drivers/`, `kernel/`, `devices/` | 同名路径 | HakiOS / `hakios-xnu-kernel`（Apple XNU APSL 2.0 及上游自有代码），`adreno_a8xx.c` 硬件常量取自 Linux `a8xx_gpu.c`/`a6xx_gmu.c`/`a6xx.xml` |
| `components/metal/plugin/` | 同名路径 | `hakios-metal` MIT；PM4/寄存器/描述符数值取自 Mesa（MIT，见其 `NOTICE`） |
| `external/osmesa/mesa/` | 同名路径 | Mesa 25.0.7（MIT）补丁与 AIR 前端（上游 HakiOS 的 `tools/mesa/air`） |
| `external/turnip/`, `external/metal2vulkan/` | 同名路径 | Mesa `85fda3b`（MIT）、`UniXNU/AdrenoMetal bfb49d4`（MIT）、`steelbrain/metal2vulkan 13d88d6e`（GPL-2.0-or-later / LGPL-3.0-or-later） |
| `Documentation/` | 同名路径 | 上游实测文档 |

未收录：`devices/onyx/prebuilt/device-tree.dtb`（厂商 DTB 二进制，原件保留在 `/Users/ht/Desktop/适配ios26/evidence/`，本仓 `evidence/binary-manifest.sha256` 登记 SHA-256）。

分析结论见 [`docs/2026-12-30-defixoff-hakios-onyx-27.2-gpu-analysis.md`](../docs/2026-12-30-defixoff-hakios-onyx-27.2-gpu-analysis.md)。
