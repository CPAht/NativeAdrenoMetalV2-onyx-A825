# 参考源码来源与许可说明（yupei AdrenoPM4 kit）

本目录收录 `https://github.com/insen01/yupei-adreno825-metal-build` 的 `kits/AdrenoPM4/` 全部 `.c` / `.h` / `README.md` / `AGENTS.md`，**仅作分析与语义比对参考，不参与本仓库任何编译或测试目标**。

| 项 | 内容 |
|---|---|
| 上游 | `insen01/yupei-adreno825-metal-build`，`main` @ 2026-12-31 抓取（该仓 2026-12-30 有更新） |
| 上游定位 | "Adreno 825（Xiaomi Pad 8 / SM8735）UniXNU iPadOS 27 Metal 3D userspace build" |
| 与本机关系 | **同 SoC（SM8735）同 GPU（Adreno 825 `0x44030000`）**，是当前已知唯一另一份 A825 原生 PM4 发射/校验实现 |
| 许可 | MIT，见上游 `kits/AdrenoPM4/LICENSE`（未随件收录，若分发本目录请一并取回该文件） |
| 未收录 | `drivers/AdrenoMetal/NativeBridgeMetalFrontend.mm`（488 KB）、`prebuilt/`（约 2.1 GB）、Mesa 全树补丁（`patches/mesa/*`）——需要时按上游 URL 现取 |

借用的具体语义与没借的部分见 [`docs/2026-12-31-integration-log.md`](../../docs/2026-12-31-integration-log.md) 与 [`docs/T2-ib-validate-20261231.md`](../../docs/T2-ib-validate-20261231.md) §2。
