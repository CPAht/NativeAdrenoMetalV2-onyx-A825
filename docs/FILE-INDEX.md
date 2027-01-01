# 全量文件索引（逐项可查来源）

> 本索引由目录实扫生成，覆盖本仓库每一个文件。所有文件均来自本机以下原始位置或上游参考仓库，未删改原始证据：

| 本仓目录 | 原始来源 | 说明 |
|---|---|---|
| `source/nativemetal-825/` | `/Users/ht/WorkBuddy/nativemetal-825` | A825 原生 Metal fork 全源码（含未提交 S5 发射器、面板真值、`annibale_transport.rs`） |
| `source/kernel-gpu/` | `/Users/ht/WorkBuddy/2026-12-15-15-38-58/k90-port-ref/hackios-xnu-kernel/xnu/files/` | 当前内核 GPU 源码快照（含 diag46–56 未提交修复） |
| `source/tools/` | `/Users/ht/WorkBuddy/onyx-ios26/tools/` | 构建/抓包/判据/重打包/控制脚本 |
| `source/legacy-adrenometal-plugin/` | `/Users/ht/WorkBuddy/ios-onyx-build/ext/m2v/AdrenoMetal` | **已弃用 m2v/Turnip 插件**，仅作对照，不是 NativeAdrenoMetalV2 |
| `integration/` | `nativemetal-825/rust/backend-xnu-adreno/src/` | `AnnibaleTransport` 传输层实现副本（31/31 离线测试） |
| `reference/hakios-onyx-27.2/` | `https://github.com/defixoff/hakios-onyx-27.2 @ 90766d16` | 同机型 GPU 源码/补丁/构建脚本参考副本（77 文件，见 `NOTICE.md`） |
| `patches/` | 内核树 + `onyx-ios26/patches/kernel/` | `0036` GPU 修复补丁 + `9901` diag46–56 未提交内核差异 |
| `evidence/T0-live-20261230/` | 真机 `8b882c23` adb 只读采集（2026-12-30） | T0 原始输出 35 份：DT/sysfs/nvmem/dmesg/30s 基线，结论见 `docs/T0-live-capture-20261230.md` |
| `evidence/W0`,`W1`,`W02`,`W03` | `/Users/ht/Desktop/适配ios26/evidence/` | 全部 GPU 取证文本、日志、脚本、补丁、DT 文本 |
| `evidence/onyx-ios26-docs/` | `/Users/ht/WorkBuddy/onyx-ios26/docs/` | 全量进展/分析/计划/外脑文档 |
| `evidence/binary-manifest.sha256` | 同上原始树 | **408 个未上传厂商二进制/大日志**的路径、大小与 SHA-256（合规与体积原因） |
| `docs/source-reports/` | `/Users/ht/Desktop/适配ios26/*.md` | 9 份桌面原始总报告全文 |
| `evidence/T1-mesa-gen8-a825/` | Mesa 85fda3b + AIR 前端主机构建（2026-12-30） | T1 A825 sweep 原始日志、`.ir3.bin` 与 A740 对照（16 文件） |
| `evidence/T2-a8xx-descriptors/` | Mesa 85fda3b FD825 源（2026-12-30） | T2 第一步对拍 oracle 源码、golden（描述符/布局/格式/GMEM）与测试日志（12 文件） |
| `evidence/T2-gmem-planner/` | Mesa 85fda3b FD825 源（2026-12-30） | T2 第二步 GMEM tile / VSC binning planner 转写 oracle、golden（33 pass 1382 行）、C++/Rust 测试日志与变异测试记录（5 文件） |
| `evidence/T2-gmem-emit/` | Mesa 85fda3b FD825 源（2026-12-30） | T2 第三步 GMEM binning / bin-size / tile-select 发射转写 oracle、golden（7 用例 1465 行）、C++ 测试日志与 7/7 变异测试记录（4 文件） |
| `evidence/T2-gmem-tile/` | Mesa 85fda3b FD825 源（2026-12-31） | T2 第四步 tile begin/end / cond load-store / tile_render_end 发射转写 oracle（tileend 模式）、golden（7 用例 1765 行）、C++ 测试日志与 14/14 变异测试记录（4 文件） |
| `evidence/T2-resolve-vsc/` | Mesa 85fda3b FD825 源（2026-12-31） | T2 第五步（上）resolve/store blit 载荷 + VSC state 交接转写 oracle、golden（23 用例 122 行）、C++ 测试日志与 25/25 变异测试记录（4 文件） |
| `evidence/T2-sysmem-msaa/` | Mesa 85fda3b FD825 源（2026-12-31） | T2 第五步（下）sysmem 3D 直接渲染框架 + MSAA 状态发射转写 oracle、golden（26 用例 129 行）、C++ 测试日志与 27/27 变异测试记录（4 文件） |
| `evidence/T2-resolve-sysmem/` | Mesa 85fda3b FD825 源（2026-12-31） | T2 第六步 resolve_sysmem CP_BLIT（2D A2D）载荷转写 oracle、golden（15 用例 128 行）、C++ 测试日志与 24/24 变异测试记录（4 文件） |
| `evidence/T2-vsc-pred/` | Mesa 85fda3b FD825 源（2026-12-31） | T2 第六步 VSC 交接续（谓词 / LRZ 钩子 / 非 binning 线程补丁点）转写 oracle、golden（14 用例 54 行）、C++ 测试日志与 18/18 变异测试记录（4 文件） |
| `evidence/T2-store-load-pred/` | Mesa 85fda3b FD825 源（2026-12-31） | T2 第七步 GMEM store/load `CP_COND_REG_EXEC` 谓词体（占位+回填+空体回滚 oracle）、golden（13 用例 40 行）、C++ 测试日志与 20/20 变异测试记录（4 文件） |

## `.` (1 个文件)

- `README.md` — 35,948 B

## `docs` (39 个文件)

- `2026-12-30-defixoff-hakios-onyx-27.2-gpu-analysis.md` — 15,857 B
- `2026-12-31-integration-log.md` — 43,753 B
- `2026-12-31-peer-projects-survey.md` — 15,165 B
- `AI-PROMPTS.md` — 7,696 B
- `BENCHMARKS.md` — 6,779 B
- `FILE-INDEX.md` — 51,339 B
- `FW-onyx-OS4.0.4.0-20261231.md` — 26,779 B
- `GAP-ANALYSIS.md` — 106,903 B
- `STATUS.md` — 54,814 B
- `T0-live-capture-20261230.md` — 9,154 B
- `T1-mesa-gen8-a825-ir3-20261230.md` — 8,125 B
- `T2-a8xx-descriptors-20261230.md` — 15,762 B
- `T2-desc-state-20261231.md` — 11,165 B
- `T2-gmem-emit-20261230.md` — 18,049 B
- `T2-gmem-planner-20261230.md` — 13,926 B
- `T2-gmem-tile-20261231.md` — 18,691 B
- `T2-ib-stats-20261231.md` — 12,969 B
- `T2-ib-validate-20261231.md` — 11,066 B
- `T2-lrz-20261231.md` — 10,962 B
- `T2-lrz-layout-20261231.md` — 9,820 B
- `T2-patchpoint-20261231.md` — 13,654 B
- `T2-resolve-sysmem-20261231.md` — 28,839 B
- `T2-resolve-vsc-20261231.md` — 20,711 B
- `T2-resource-list-20261231.md` — 8,691 B
- `T2-store-load-pred-20261231.md` — 8,174 B
- `T2-sync-wait-20261231.md` — 12,907 B
- `T2-sysmem-msaa-20261231.md` — 24,720 B
- `T2-tex-load-20261231.md` — 10,811 B
- `T2.16-upstream-borrow-20261231.md` — 10,954 B
- `T2.19-r2d-lrz-clear-20261231.md` — 12,617 B
- `T2.20-lrz-begin-20261231.md` — 11,315 B
- `T2.21-lrz-slow-chain-20261231.md` — 4,929 B
- `T2.22-lrz-end-20261231.md` — 8,909 B
- `T2.23-lrz-sysmem-br-20261231.md` — 8,220 B
- `TARGET.md` — 8,844 B
- `TRUTH.md` — 9,595 B
- `UPSTREAM-PR-AUDIT-20261231.md` — 36,574 B
- `iOS-27.2-24B119-audit-20261231.md` — 11,816 B
- `onyx-GPU-bringup-decision-20261231.md` — 7,891 B

## `docs/source-reports` (9 个文件)

- `K90-v0.3.9-iOS26适配与编译全景.md` — 13,733 B
- `K90-v0.3.9-全代码逆向分析报告.md` — 25,665 B
- `Turbo4Pro-CPU与DTB现场裁决报告.md` — 6,824 B
- `Turbo4Pro-NativeMetal-GPU驱动适配分析.md` — 19,995 B
- `Turbo4Pro-NativeMetal-移植工程攻略与进展.md` — 48,281 B
- `Turbo4Pro-三遍验收报告.md` — 15,212 B
- `Turbo4Pro-全硬件与短焦指纹优化方案.md` — 28,373 B
- `Turbo4Pro-混合路线逐项映射与AI提示词.md` — 48,926 B
- `Turbo4Pro-硬件对照表与证据路径清单.md` — 21,355 B

## `evidence` (1 个文件)

- `binary-manifest.sha256` — 73,471 B

## `evidence/A1-24B119` (2 个文件)

- `kernel-version-truth.txt` — 4,096 B
- `userland-truth.txt` — 4,089 B

## `evidence/A2-24B119` (8 个文件)

- `boot-b-v3-attempt-and-rollback.md` — 5,727 B
- `boot-image.txt` — 8,267 B
- `boot-log-v2.md` — 14,610 B
- `dualboot-geometry-and-var-240g.md` — 4,980 B
- `loader-v9-remove-cluster-type.patch` — 3,188 B
- `root-build.txt` — 6,556 B
- `system-image.txt` — 5,113 B
- `var-apfs-240g.tmpl` — 1,339,464 B

## `evidence/FW-onyx-OS4.0.4.0` (11 个文件)

- `erofs-partitions.txt` — 4,763 B
- `fw-manifest.txt` — 2,525 B
- `gpu-dtb-truth.txt` — 2,986 B
- `kgsl-gen8-functions.txt` — 9,808 B
- `kgsl-symbols.txt` — 2,607 B
- `lun-partitions.txt` — 13,956 B
- `panel-o10u.txt` — 71,437 B
- `super-partitions.txt` — 1,733 B
- `vendor-dlkm-modules.txt` — 6,718 B
- `vendor-ramdisk-gpu.txt` — 383 B
- `zap-compare.txt` — 3,352 B

## `evidence/T0-live-20261230` (36 个文件)

- `00-id.txt` — 290 B
- `01-getprop.txt` — 137,776 B
- `02-kgsl.txt` — 4,436 B
- `03-dt-gpu.txt` — 594 B
- `04-firmware.txt` — 4,813 B
- `05-irq.txt` — 188 B
- `06-dt-find.txt` — 0 B
- `07-dt-root.txt` — 1,153 B
- `08-kgsl-extra.txt` — 780 B
- `09-display-id.txt` — 108 B
- `10-dumpsys-display.txt` — 97,173 B
- `11-gpu-hal.txt` — 755 B
- `12-soc-nodes.txt` — 654 B
- `13-gpu-node-paths.txt` — 396 B
- `14-mem-cmdline.txt` — 2,256 B
- `15-dmesg-gpu.txt` — 11,059 B
- `16-dt-kgsl3d0.txt` — 2,126 B
- `17-dt-gmu-smmu.txt` — 3,205 B
- `18-debugfs-socinfo.txt` — 275 B
- `19-odm-firmware.txt` — 250 B
- `20-qfprom.txt` — 991 B
- `21-nvmem.txt` — 2,165 B
- `22-gpu-subnodes.txt` — 2,503 B
- `23-gpu-hal-version.txt` — 7,288 B
- `24-speed-bin.txt` — 846 B
- `25-pwrlevels-mempools.txt` — 3,523 B
- `26-speed-bin-fuse.txt` — 206 B
- `27-pwrlevels-detail.txt` — 6,571 B
- `28-mempools-45.txt` — 464 B
- `29-sf-layers.txt` — 3,819 B
- `30-latency-probe.txt` — 22 B
- `31-frame-probe.txt` — 1,875 B
- `32-30s-kgsl.csv` — 1,290 B
- `33-gfxinfo-framestats.txt` — 0 B
- `34-gpu-work.txt` — 114 B
- `35-interrupts.txt` — 121 B

## `evidence/T1-mesa-gen8-a825` (16 个文件)

- `a740-CoreImage.err` — 0 B
- `a740-CoreImage.ir3.bin` — 896 B
- `a740-CoreImage.log` — 8,071 B
- `a825-CoreImage.err` — 0 B
- `a825-CoreImage.ir3.bin` — 896 B
- `a825-CoreImage.log` — 8,071 B
- `a825-ImageIO.err` — 176 B
- `a825-ImageIO.log` — 0 B
- `a825-SceneKit.err` — 120 B
- `a825-SceneKit.log` — 0 B
- `a825-SwiftUI.err` — 179 B
- `a825-SwiftUI.log` — 0 B
- `a825-VideoToolbox.err` — 0 B
- `a825-VideoToolbox.ir3.bin` — 4,096 B
- `a825-VideoToolbox.log` — 126,696 B
- `a825-sweep.txt` — 1,393 B

## `evidence/T2-a8xx-descriptors` (12 个文件)

- `build.sh` — 4,482 B
- `format-props.txt` — 11,894 B
- `format_probe.cpp` — 8,412 B
- `gmem-probe.txt` — 1,014 B
- `gmem_probe.cpp` — 2,455 B
- `layout-golden.txt` — 23,775 B
- `layout_oracle.cpp` — 9,436 B
- `oracle-golden.txt` — 9,117 B
- `oracle.cpp` — 10,025 B
- `run_cpp_tests.log` — 4,240 B
- `sampler_oracle.cpp` — 4,271 B
- `verify_mesa_pin.log` — 111 B

## `evidence/T2-desc-state` (4 个文件)

- `desc-state-golden.txt` — 921 B
- `desc_state_oracle.cpp` — 7,215 B
- `mutation-desc-state.log` — 1,160 B
- `run_cpp_tests.log` — 5,883 B

## `evidence/T2-emit-order` (2 个文件)

- `mutation-emit-order.log` — 617 B
- `run_cpp_tests-full.log` — 5,964 B

## `evidence/T2-gmem-emit` (4 个文件)

- `gmem-emit-golden.txt` — 121,539 B
- `gmem_emit_oracle.cpp` — 25,557 B
- `mutation-gmem-emit.log` — 768 B
- `run_cpp_tests.log` — 4,560 B

## `evidence/T2-gmem-planner` (5 个文件)

- `cargo-test.log` — 30,602 B
- `gmem-planner-golden.txt` — 192,022 B
- `gmem_oracle.cpp` — 23,326 B
- `mutation-gmem.log` — 514 B
- `run_cpp_tests.log` — 4,398 B

## `evidence/T2-gmem-tile` (4 个文件)

- `gmem-tileend-golden.txt` — 139,918 B
- `gmem_emit_oracle.cpp` — 34,016 B
- `mutation-gmem-tile.log` — 1,581 B
- `run_cpp_tests.log` — 4,697 B

## `evidence/T2-ib-stats` (3 个文件)

- `ib-stats-baseline.txt` — 31,357 B
- `mutation-ib-stats.log` — 1,080 B
- `run_cpp_tests.log` — 5,848 B

## `evidence/T2-ib-validate` (2 个文件)

- `mutation-ib-validate.log` — 634 B
- `run_cpp_tests.log` — 5,519 B

## `evidence/T2-lrz` (4 个文件)

- `lrz-golden.txt` — 1,300 B
- `lrz_oracle.cpp` — 9,208 B
- `mutation-lrz.log` — 1,145 B
- `run_cpp_tests.log` — 5,670 B

## `evidence/T2-lrz-begin` (3 个文件)

- `lrz_begin_oracle.cpp` — 16,814 B
- `mutations.txt` — 1,129 B
- `oracle-output.txt` — 3,756 B

## `evidence/T2-lrz-end` (3 个文件)

- `lrz_end_oracle.cpp` — 8,230 B
- `mutations.txt` — 1,148 B
- `oracle-output.txt` — 3,072 B

## `evidence/T2-lrz-layout` (5 个文件)

- `fc-count-equivalence.txt` — 550 B
- `lrz-layout-golden.txt` — 5,458 B
- `lrz_layout_oracle.py` — 2,244 B
- `mutation-lrz-layout.log` — 805 B
- `run_cpp_tests.log` — 6,004 B

## `evidence/T2-mesa-ir3-opt` (1 个文件)

- `apply-build.log` — 1,022 B

## `evidence/T2-patchpoint` (4 个文件)

- `mutation-patchpoint.log` — 915 B
- `patchpoint-golden.txt` — 2,170 B
- `patchpoint_oracle.cpp` — 11,283 B
- `run_cpp_tests.log` — 5,599 B

## `evidence/T2-r2d-clear` (3 个文件)

- `mutations.txt` — 886 B
- `oracle-output.txt` — 2,684 B
- `r2d_oracle.cpp` — 8,502 B

## `evidence/T2-resolve-sysmem` (4 个文件)

- `mutation-resolve-sysmem.log` — 2,625 B
- `resolve-sysmem-golden.txt` — 8,176 B
- `resolve_sysmem_oracle.cpp` — 34,487 B
- `run_cpp_tests.log` — 5,286 B

## `evidence/T2-resolve-vsc` (4 个文件)

- `mutation-blit-vsc.log` — 3,174 B
- `resolve-vsc-golden.txt` — 4,546 B
- `resolve_vsc_oracle.cpp` — 21,259 B
- `run_cpp_tests.log` — 4,854 B

## `evidence/T2-resource-list` (4 个文件)

- `mutation-resource-list.log` — 699 B
- `resource-list-golden.txt` — 590 B
- `resource_list_oracle.cpp` — 5,281 B
- `run_cpp_tests.log` — 5,564 B

## `evidence/T2-store-load-pred` (4 个文件)

- `mutation-store-load-pred.log` — 2,083 B
- `run_cpp_tests.log` — 5,469 B
- `store-load-pred-golden.txt` — 1,914 B
- `store_load_pred_oracle.cpp` — 10,663 B

## `evidence/T2-sync-wait` (4 个文件)

- `mutation-sync.log` — 1,027 B
- `run_cpp_tests.log` — 5,633 B
- `sync-golden.txt` — 2,237 B
- `sync_oracle.cpp` — 12,292 B

## `evidence/T2-sysmem-br` (5 个文件)

- `fc_layout_offsets_a7xx_proof.cpp` — 1,372 B
- `fc_layout_offsets_a8xx.cpp` — 1,721 B
- `mutations.txt` — 9,428 B
- `oracle-output.txt` — 2,098 B
- `sysmem_br_oracle.cpp` — 6,670 B

## `evidence/T2-sysmem-msaa` (4 个文件)

- `mutation-sysmem-msaa.log` — 2,826 B
- `run_cpp_tests.log` — 4,992 B
- `sysmem3d-golden.txt` — 8,017 B
- `sysmem_oracle.cpp` — 21,523 B

## `evidence/T2-tex-load` (4 个文件)

- `mutation-tex-load.log` — 1,659 B
- `run_cpp_tests.log` — 5,930 B
- `tex-load-golden.txt` — 1,845 B
- `tex_load_oracle.cpp` — 17,905 B

## `evidence/T2-upstream-a8xx-probe` (1 个文件)

- `probe.log` — 742 B

## `evidence/T2-upstream-sync` (2 个文件)

- `run_cpp_tests-full.log` — 5,923 B
- `sync-run.log` — 3,533 B

## `evidence/T2-vsc-pred` (4 个文件)

- `mutation-vsc-pred.log` — 2,031 B
- `run_cpp_tests.log` — 5,286 B
- `vsc-pred-golden.txt` — 2,850 B
- `vsc_pred_oracle.cpp` — 11,269 B

## `evidence/T2.8-reg-crosscheck` (1 个文件)

- `a8xx-reg-crosscheck.txt` — 1,027 B

## `evidence/W0/GPU` (1 个文件)

- `m0-baseline.txt` — 8,456 B

## `evidence/W02/GPU` (7 个文件)

- `S0-S7-STATUS.md` — 8,003 B
- `S1-gmem-probe.md` — 5,029 B
- `S7-panel-gop-truth.md` — 3,694 B
- `android-probe-20261229.txt` — 8,246 B
- `diag45-build.log` — 3,378 B
- `w02-cargo-test.txt` — 1,316 B
- `w02-checks.txt` — 512 B

## `evidence/W03/GPU` (37 个文件)

- `API-2026-12-29-p3-diag45b-hfi-failure.md` — 14,530 B
- `API-2026-12-29-p3-diag46-android-gen860-hfi.md` — 16,518 B
- `API-2026-12-29-p3-diag47-gemini.md` — 9,352 B
- `API-2026-12-29-p3-diag48-fault-gemini.txt` — 6,383 B
- `API-2026-12-29-p3-diag48-live-gemini-p2.md` — 6,850 B
- `API-2026-12-29-p3-diag48-live-gemini.md` — 5,064 B
- `API-2026-12-29-p3-diag48-review-gemini.md` — 3,960 B
- `API-2026-12-29-p3-diag49-fault-gemini.txt` — 12,681 B
- `P3-diag45b-rootcause-and-diag46.md` — 8,010 B
- `P3-diag47-live-no-repro-and-diag48.md` — 10,748 B
- `P3-diag47-readonly-snapshot.md` — 5,266 B
- `P3-diag48-live-20261229.md` — 7,858 B
- `P3-diag48-smmu-fault-20261229.md` — 4,072 B
- `P3-diag49-build-20261229.md` — 4,128 B
- `P3-diag49-smmu-permission-fault-20261229.md` — 3,403 B
- `P3-diag50-tlbiva-fix-20261229.md` — 4,985 B
- `P3-diag56-ib-unaligned-fix-20261229.md` — 4,180 B
- `S5-pm4-a825-emitter.md` — 5,016 B
- `S5-w03-tests.log` — 1,791 B
- `android-fw-msm_kgsl-gen860-truth-20261229.md` — 15,618 B
- `android-gpu-live-20261229.txt` — 5,433 B
- `cmdline-diag48-tlbiva0.txt` — 682 B
- `cmdline-diag48.txt` — 665 B
- `diag46-build.log` — 6,500 B
- `diag47-build.log` — 6,489 B
- `diag48-build.log` — 31,472 B
- `diag48-patch.py` — 8,192 B
- `diag49-20261229.log` — 1,269,140 B
- `diag49-build-20261229.log` — 143,914 B
- `diag49-capture-20261229.out` — 413 B
- `diag49-fault-evidence-extract-20261229.txt` — 2,906 B
- `diag50-20261229.log` — 697,941 B
- `diag50-build-20261229.log` — 120,661 B
- `diag50-capture-20261229.out` — 411 B
- `diag50-key-evidence-extract-20261229.txt` — 1,966 B
- `prompt-2026-12-29-p3-diag48-fault.txt` — 6,080 B
- `prompt-2026-12-29-p3-diag49-fault.txt` — 3,676 B

## `evidence/W03/GPU/fw-extract/dtbo` (2 个文件)

- `dtbo.dts` — 787,562 B
- `dtbo_0_id0_rev0.dtb` — 440,477 B

## `evidence/W03/GPU/fw-extract/vendor_boot` (2 个文件)

- `bootconfig.txt` — 204 B
- `vendor_boot.dts` — 643,428 B

## `evidence/W1/GPU` (13 个文件)

- `.DS_Store` — 6,148 B
- `P-GAP-825-寄存器真值报告.md` — 6,095 B
- `dmesg.txt` — 2,116,810 B
- `firmware-list.txt` — 319 B
- `firmware-sha256.txt` — 395 B
- `freedreno_devices.py` — 65,320 B
- `getprop.txt` — 138,752 B
- `kgsl-properties.txt` — 3,841 B
- `kgsl_probe.S` — 1,731 B
- `kgsl_probe_result.bin` — 6,048 B
- `m1-adreno825-kernel.patch` — 6,000 B
- `m2-m6-build-validation.txt` — 3,726 B
- `msm_kgsl.h.dl` — 72,645 B

## `evidence/W1/GPU/debugfs` (2 个文件)

- `events.txt` — 1,072 B
- `globals.txt` — 1,487 B

## `evidence/W1/GPU/sysfs` (2 个文件)

- `all-sysfs.txt` — 3,555 B
- `list.txt` — 4,033 B

## `evidence/W1/GPU/vendor-libs` (4 个文件)

- `libEGL_adreno.so` — 83,960 B
- `libadreno_utils.so` — 134,224 B
- `libar-gsl.so` — 284,472 B
- `libgsl.so` — 2,284,152 B

## `evidence/onyx-ios26-docs` (3 个文件)

- `README.md` — 9,252 B
- `development.md` — 4,366 B
- `user-guide.md` — 4,816 B

## `evidence/onyx-ios26-docs/analysis` (29 个文件)

- `2026-12-20-reference-project-mechanism.md` — 17,642 B
- `2026-12-21-abc-three-routes.md` — 6,561 B
- `2026-12-21-adaptation-plan.md` — 9,095 B
- `2026-12-21-display-chain.md` — 12,697 B
- `2026-12-21-dual-kernel-decision.md` — 11,193 B
- `2026-12-21-gpu-first-frame-stop.md` — 9,263 B
- `2026-12-21-gpu-step1-wild-address.md` — 9,508 B
- `2026-12-21-hardware-audit.md` — 14,636 B
- `2026-12-21-source-pixel-compositing.md` — 10,566 B
- `2026-12-28-16k-page-bo-map.md` — 6,046 B
- `2026-12-28-a8xx-descriptor-layout.md` — 3,562 B
- `2026-12-28-b3-audio-sia-aw882-truth.md` — 2,840 B
- `2026-12-28-b4-sensors-onyx-plan.md` — 4,199 B
- `2026-12-28-b4-sensors-onyx-truth.md` — 13,015 B
- `2026-12-28-b5-gf-auth-payload-template.md` — 11,229 B
- `2026-12-28-b5-gf-template-binary-layout.md` — 8,495 B
- `2026-12-28-b5-gfonyx-keystore-signing.md` — 9,478 B
- `2026-12-28-b5-gfonyx-ta-protocol.md` — 11,861 B
- `2026-12-28-b5-ios-uid122-apploader-chain.md` — 7,465 B
- `2026-12-28-b5-qtee-apploader-spi-truth.md` — 11,193 B
- `2026-12-28-b6-wcn7750-truth-gaps.md` — 7,220 B
- `2026-12-28-b8-camera-register-truth.md` — 10,451 B
- `2026-12-28-b8-camera-sensormodule-truth.md` — 2,911 B
- `2026-12-28-k90-v039-codebase-review.md` — 11,227 B
- `2026-12-28-live-android-capture-truth.md` — 8,433 B
- `2026-12-28-lrz-base.md` — 1,910 B
- `2026-12-29-aw8697-i2c-step-diagnosis-and-screen.md` — 9,385 B
- `2026-12-29-gpu-unmap-range-rootcause.md` — 6,495 B
- `2026-12-30-onyx-goodix-fod-forensics.md` — 5,853 B

## `evidence/onyx-ios26-docs/backlog` (1 个文件)

- `README.md` — 4,100 B

## `evidence/onyx-ios26-docs/contracts` (2 个文件)

- `README.md` — 1,805 B
- `numbers.toml` — 1,105 B

## `evidence/onyx-ios26-docs/external-api` (43 个文件)

- `2026-12-29-api-b3-b2-analysis.md` — 5,317 B
- `2026-12-29-api-diag37-zero-bytes-confounding.md` — 14,087 B
- `2026-12-29-api-gpu-rootcause-plan.md` — 7,675 B
- `2026-12-29-api-merged-arm-zero-bytes.md` — 15,279 B
- `2026-12-29-api-p3-diag45b-hfi-failure.md` — 14,530 B
- `2026-12-29-api-p3-diag46-android-gen860-hfi.md` — 16,518 B
- `2026-12-29-api-p3-diag47-gemini.md` — 9,352 B
- `2026-12-29-api-p3-diag48-review-gemini.md` — 3,960 B
- `2026-12-29-api-p3-whitecard.md` — 13,418 B
- `2026-12-29-api-sensors-onyx-reset-and-modem-gate.md` — 16,339 B
- `2026-12-29-b3-b2-evidence-packet.txt` — 9,745 B
- `2026-12-29-diag36-cmdline.txt` — 715 B
- `2026-12-29-diag36a-cmdline.txt` — 681 B
- `2026-12-29-diag36b-cmdline.txt` — 692 B
- `2026-12-29-diag36c-cmdline.txt` — 674 B
- `2026-12-29-diag36d-cmdline.txt` — 681 B
- `2026-12-29-diag36e-cmdline.txt` — 595 B
- `2026-12-29-diag36g-cmdline.txt` — 674 B
- `2026-12-29-diag37e-cmdline.txt` — 665 B
- `2026-12-29-diag37f-cmdline.txt` — 681 B
- `2026-12-29-diag37g-cmdline.txt` — 680 B
- `2026-12-29-diag37h-cmdline.txt` — 646 B
- `2026-12-29-diag37i-cmdline.txt` — 665 B
- `2026-12-29-diag37j-cmdline.txt` — 653 B
- `2026-12-29-diag37k-cmdline.txt` — 664 B
- `2026-12-29-diag37l-cmdline.txt` — 646 B
- `2026-12-29-diag37m-cmdline.txt` — 687 B
- `2026-12-29-diag38a-cmdline.txt` — 710 B
- `2026-12-29-diag38b-cmdline.txt` — 707 B
- `2026-12-29-diag38c-cmdline.txt` — 673 B
- `2026-12-29-diag39a-cmdline.txt` — 710 B
- `2026-12-29-diag39b-cmdline.txt` — 707 B
- `2026-12-29-diag39c-cmdline.txt` — 673 B
- `2026-12-29-diag39d-cmdline.txt` — 688 B
- `2026-12-29-diag40a-cmdline.txt` — 710 B
- `2026-12-29-diag41a-cmdline.txt` — 710 B
- `2026-12-29-diag42a-cmdline.txt` — 710 B
- `2026-12-29-diag43a-cmdline.txt` — 700 B
- `2026-12-29-diag44a-cmdline.txt` — 700 B
- `2026-12-29-diag44b-cmdline.txt` — 700 B
- `2026-12-29-diag44c-cmdline.txt` — 700 B
- `2026-12-29-github-gpu-research.md` — 7,968 B
- `2026-12-29-gpu-evidence-packet.txt` — 24,270 B

## `evidence/onyx-ios26-docs/plan` (12 个文件)

- `2026-12-28-b5-ios-uid122-implementation-plan.md` — 18,370 B
- `2026-12-28-k90-route-peripheral-plan.md` — 12,852 B
- `2026-12-28-roadmap.md` — 3,040 B
- `2026-12-29-unixnu-adaptation-ai-prompts.md` — 8,566 B
- `2026-12-29-unixnu-native-metal-adaptation-plan.md` — 23,756 B
- `2026-12-30-onyx-fingerprint-keymint-plan.md` — 4,621 B
- `architecture.md` — 7,824 B
- `bringup-playbook.md` — 16,852 B
- `debugging-and-collaboration.md` — 3,462 B
- `device-test-playbook.md` — 2,753 B
- `dual-boot-setup.md` — 3,161 B
- `uboot-boot-shell.md` — 22,959 B

## `evidence/onyx-ios26-docs/progress` (28 个文件)

- `2026-12-21-ram-only-bringup.md` — 2,147 B
- `2026-12-21-signature-bypass.md` — 7,315 B
- `2026-12-21-status-snapshot.md` — 4,465 B
- `2026-12-24-partition-and-userland.md` — 2,387 B
- `2026-12-28-b1-b9-offline-audit.md` — 6,028 B
- `2026-12-28-b2-backlight-onyx-range.md` — 2,789 B
- `2026-12-28-b2-torch-onyx-truth.md` — 3,477 B
- `2026-12-28-b3-aw8697-driver.md` — 4,087 B
- `2026-12-28-b3-aw8697-ios-actuator-contract.md` — 2,826 B
- `2026-12-28-b4-sensors-onyx-driver.md` — 7,025 B
- `2026-12-28-b5-fingerprint-onyx-abi.md` — 15,482 B
- `2026-12-28-b6-bt-firmware-correction.md` — 3,243 B
- `2026-12-28-b7-modem-onyx-pas.md` — 3,984 B
- `2026-12-28-diag14-16-springboard-draw.md` — 2,470 B
- `2026-12-28-diag17-16k-page-fix.md` — 4,065 B
- `2026-12-28-diag17-ondevice-verification.md` — 4,538 B
- `2026-12-28-diag18-gpu-stop-rootcause.md` — 3,579 B
- `2026-12-28-diag19-diag20-metal-unblocked.md` — 6,729 B
- `2026-12-28-diag20b-diag21-fault-chain.md` — 8,317 B
- `2026-12-28-diag23-usb-control-shell.md` — 5,564 B
- `2026-12-28-diag23a-smmu-pf-diag24.md` — 6,344 B
- `2026-12-28-diag24-smmu-pf-bo-attribution-diag25.md` — 12,099 B
- `2026-12-29-b3-step-diagnosis-and-diag26-rerun.md` — 6,196 B
- `2026-12-29-github-merge-and-desktop-bundle.md` — 3,289 B
- `2026-12-29-gpu-ab-and-b2-b3-ondevice.md` — 5,856 B
- `2026-12-29-gpu-fix-api-github-merged-test.md` — 10,190 B
- `2026-12-29-unmap-range-and-b3-probe.md` — 5,451 B
- `2026-12-30-persistent-dualboot-v7-and-peripheral-status.md` — 9,171 B

## `integration` (1 个文件)

- `annibale_transport.rs` — 8,867 B

## `patches` (2 个文件)

- `0036-onyx-stop-zero-address-reap-unmap-from-killing-BO-st.patch` — 4,029 B
- `9901-onyx-gpu-diag46-56-uncommitted.patch` — 49,722 B

## `patches/t1` (2 个文件)

- `0001-mesa85fda3b-air-a825-ir3.patch` — 875,850 B
- `0002-native-a825-compiler-dispatch.patch` — 3,329 B

## `reference/hakios-onyx-27.2` (1 个文件)

- `NOTICE.md` — 1,409 B

## `reference/hakios-onyx-27.2/Documentation` (2 个文件)

- `metal-glass.md` — 44,383 B
- `metal-plugin.md` — 13,680 B

## `reference/hakios-onyx-27.2/components/metal/plugin` (2 个文件)

- `Makefile` — 8,330 B
- `NOTICE` — 2,298 B

## `reference/hakios-onyx-27.2/components/metal/plugin/include/hakios-metal` (12 个文件)

- `a6xx.hpp` — 376,865 B
- `command.hpp` — 45,189 B
- `compiler.hpp` — 16,300 B
- `compute.hpp` — 12,755 B
- `fake_gpu.hpp` — 27,057 B
- `gpu.hpp` — 11,302 B
- `hakios_metal.h` — 57,217 B
- `kernel.hpp` — 13,117 B
- `metallib.hpp` — 2,595 B
- `pm4.hpp` — 5,670 B
- `render.hpp` — 54,778 B
- `texture.hpp` — 29,767 B

## `reference/hakios-onyx-27.2/components/metal/plugin/plugin` (1 个文件)

- `HakiosMetal.plist` — 814 B

## `reference/hakios-onyx-27.2/components/metal/plugin/src` (2 个文件)

- `compiler.cpp` — 129,760 B
- `iokit_transport.cpp` — 3,145 B

## `reference/hakios-onyx-27.2/components/metal/plugin/tools` (2 个文件)

- `compiler.mk` — 6,351 B
- `mk-mesa-host.sh` — 4,585 B

## `reference/hakios-onyx-27.2/devices/onyx` (5 个文件)

- `README.md` — 6,019 B
- `device.conf` — 1,730 B
- `metal.args` — 451 B
- `pull-soc.sh` — 1,472 B
- `soc.args` — 451 B

## `reference/hakios-onyx-27.2/devices/onyx/configs` (2 个文件)

- `onyx.config` — 1,254 B
- `onyx_defconfig` — 192 B

## `reference/hakios-onyx-27.2/devices/onyx/prebuilt` (1 个文件)

- `mkbootimg.py` — 27,032 B

## `reference/hakios-onyx-27.2/devices/onyx/soc` (1 个文件)

- `soc.conf` — 172 B

## `reference/hakios-onyx-27.2/devices/onyx/soc/configs` (1 个文件)

- `sm8735.config` — 111 B

## `reference/hakios-onyx-27.2/devices/onyx/u-boot` (1 个文件)

- `install.env` — 24 B

## `reference/hakios-onyx-27.2/devices/onyx/u-boot/files/board/qualcomm` (1 个文件)

- `hakios-onyx.env` — 688 B

## `reference/hakios-onyx-27.2/devices/onyx/u-boot/files/configs` (1 个文件)

- `hakios_onyx_defconfig` — 1,474 B

## `reference/hakios-onyx-27.2/devices/onyx/u-boot/files/drivers/ufs` (3 个文件)

- `ufs-qcom.c` — 17,467 B
- `ufs-uclass.c` — 63,251 B
- `ufs.h` — 22,411 B

## `reference/hakios-onyx-27.2/devices/onyx/u-boot/files/dts/upstream/src/arm64/qcom` (1 个文件)

- `sm8735-onyx.dts` — 5,628 B

## `reference/hakios-onyx-27.2/drivers/board` (4 个文件)

- `adreno.c` — 209,838 B
- `adreno_a8xx.c` — 128,727 B
- `adreno_a8xx.h` — 3,609 B
- `adreno_profile.h` — 2,921 B

## `reference/hakios-onyx-27.2/drivers/iokit` (1 个文件)

- `BoardGPU.cpp` — 92,707 B

## `reference/hakios-onyx-27.2/external/metal2vulkan` (4 个文件)

- `adrenometal-bfb49d4.patch` — 158,772 B
- `build.sh` — 5,618 B
- `ios16-compat.h` — 495 B
- `metal2vulkan-13d88d6e.patch` — 777,541 B

## `reference/hakios-onyx-27.2/external/osmesa` (1 个文件)

- `build.sh` — 6,005 B

## `reference/hakios-onyx-27.2/external/osmesa/mesa` (6 个文件)

- `air-frontend.patch` — 574 B
- `air-ir3.patch` — 8,463 B
- `freedreno-darwin.patch` — 11,994 B
- `ir3-round-default.patch` — 6,646 B
- `osmesa-es-profile.patch` — 1,279 B
- `zink-hakios.patch` — 4,384 B

## `reference/hakios-onyx-27.2/external/osmesa/mesa/air` (14 个文件)

- `air2nir.c` — 18,284 B
- `air_bitcode.c` — 11,737 B
- `air_bitcode.h` — 3,135 B
- `air_intrinsics.c` — 42,931 B
- `air_layout.c` — 4,567 B
- `air_metallib.c` — 3,698 B
- `air_module.c` — 61,229 B
- `air_module.h` — 11,875 B
- `air_print.c` — 27,381 B
- `air_private.h` — 5,831 B
- `air_run.c` — 55,431 B
- `air_to_nir.c` — 87,617 B
- `meson.build` — 1,393 B
- `nir_air.h` — 5,780 B

## `reference/hakios-onyx-27.2/external/osmesa/mesa/hakios-drm` (2 个文件)

- `hakios.drm.c` — 6,166 B
- `xf86drm.h` — 3,486 B

## `reference/hakios-onyx-27.2/external/turnip` (2 个文件)

- `build.sh` — 6,200 B
- `mesa-85fda3b-popsicle.patch` — 223,588 B

## `reference/hakios-onyx-27.2/kernel` (4 个文件)

- `UPSTREAM` — 402 B
- `assemble.sh` — 4,533 B
- `build.sh` — 16,845 B
- `env.sh` — 2,749 B

## `reference/mesa-85fda-ir3-opt` (2 个文件)

- `NOTICE.md` — 1,602 B
- `mesa-85fda-ir3-opt.patch` — 47,041 B

## `reference/snapintosh-adreno-a8xx-regs` (2 个文件)

- `AdrenoA8xxRegs.h` — 562,265 B
- `NOTICE.md` — 946 B

## `reference/yupei-adreno825-metal-build` (1 个文件)

- `NOTICE.md` — 1,204 B

## `reference/yupei-adreno825-metal-build/kits/AdrenoPM4` (15 个文件)

- `AGENTS.md` — 2,132 B
- `AdrenoConstants.c` — 3,590 B
- `AdrenoConstants.h` — 2,391 B
- `AdrenoPM4.c` — 2,939 B
- `AdrenoPM4.h` — 1,630 B
- `AdrenoRaster.c` — 3,320 B
- `AdrenoRaster.h` — 2,014 B
- `AdrenoShader.c` — 4,250 B
- `AdrenoShader.h` — 2,008 B
- `AdrenoVPC.c` — 6,543 B
- `AdrenoVPC.h` — 1,920 B
- `README.md` — 281 B
- `test_constants.c` — 7,473 B
- `test_pm4.c` — 5,137 B
- `test_vpc.c` — 9,539 B

## `source` (1 个文件)

- `NOTICE.md` — 1,367 B

## `source/kernel-gpu/bsd/dev/adreno8` (27 个文件)

- `adreno8.c` — 24,441 B
- `adreno8_bo.c` — 41,497 B
- `adreno8_bo_private.h` — 4,152 B
- `adreno8_clock.c` — 12,467 B
- `adreno8_clock_private.h` — 754 B
- `adreno8_context.c` — 31,902 B
- `adreno8_context_private.h` — 2,704 B
- `adreno8_cx.c` — 32,694 B
- `adreno8_gmu.c` — 32,007 B
- `adreno8_gpu.c` — 44,870 B
- `adreno8_gpu_private.h` — 23,593 B
- `adreno8_hfi.c` — 53,168 B
- `adreno8_hwsched.c` — 7,425 B
- `adreno8_hwsched_private.h` — 2,692 B
- `adreno8_memory.c` — 20,641 B
- `adreno8_memory_private.h` — 2,869 B
- `adreno8_private.h` — 21,835 B
- `adreno8_rpmh.c` — 13,943 B
- `adreno8_rpmh_private.h` — 1,041 B
- `adreno8_secure.c` — 18,558 B
- `adreno8_secure_private.h` — 2,275 B
- `adreno8_smmu.c` — 51,909 B
- `adreno8_smmu_private.h` — 3,071 B
- `adreno8_translation.c` — 11,609 B
- `adreno8_wire_private.h` — 4,554 B
- `adreno8_zap.c` — 5,976 B
- `adreno8_zap_private.h` — 733 B

## `source/kernel-gpu/bsd/dev/annibale` (1 个文件)

- `annibale_gpu_dispatch.c` — 13,374 B

## `source/kernel-gpu/iokit/Kernel` (3 个文件)

- `AnnibaleGPUMemory.inc` — 38,904 B
- `AnnibaleGPUNative.inc` — 24,560 B
- `MiniIOMobileFramebuffer.cpp` — 53,315 B

## `source/legacy-adrenometal-plugin` (45 个文件)

- `AGENTS.md` — 2,144 B
- `CacheExport.h` — 17,362 B
- `ExceptionDiag.h` — 2,295 B
- `GpuScanoutClient.h` — 7,956 B
- `GpuScanoutPresenter.h` — 12,636 B
- `HostMetalCommandServer.h` — 223 B
- `HostMetalCommandServer.mm` — 59,947 B
- `IOGPUMetalDeviceShim.h` — 13,746 B
- `LICENSE` — 1,081 B
- `NativeAdrenoMetalPlugin.mm` — 63,747 B
- `NativeAdrenoProbeDaemon.cpp` — 1,436 B
- `NativeAdrenoUserTest.h` — 35,158 B
- `NativeBridgeMetalFrontend.h` — 4,774 B
- `NativeBridgeMetalFrontend.mm` — 593,910 B
- `NativeGpuLatency.h` — 1,885 B
- `NativeGpuTrace.h` — 1,808 B
- `NativeIOGPUProviderProbe.cpp` — 3,793 B
- `NativeMetalBridgePhase.h` — 10,579 B
- `NativeOfflineAccelerator.cpp` — 753 B
- `NativeOfflineGPU.cpp` — 21,143 B
- `NativeOsLogExport.mm` — 5,044 B
- `NativeRenderServer.h` — 751 B
- `NativeTurnipSmoke.h` — 35,369 B
- `NativeTurnipSwapTest.h` — 23,676 B
- `OfflineMetalCommandWire.h` — 546 B
- `OfflineMetalDepthStencilWire.h` — 1,191 B
- `OfflineMetalEventWire.h` — 516 B
- `OfflineMetalFenceWire.h` — 663 B
- `OfflineMetalFrontend.mm` — 75,688 B
- `OfflineMetalFunctionWire.h` — 1,362 B
- `OfflineMetalPlugin.mm` — 1,987 B
- `OfflineMetalQueueWire.h` — 420 B
- `OfflineMetalSessionWire.h` — 461 B
- `OfflineMetalSharedEventWire.h` — 893 B
- `OfflineMetalTextureWire.h` — 551 B
- `OfflineMetalVertexWire.h` — 1,848 B
- `OfflineMetalWire.h` — 2,781 B
- `OriginalAcceleratorABI.h` — 1,022 B
- `OriginalGPUProviderABI.h` — 2,698 B
- `PrimeShaders.h` — 32,314 B
- `QueuePriority.h` — 878 B
- `README.md` — 4,673 B
- `RenderWorkerScheduling.h` — 1,540 B
- `SharedShaderCache.h` — 4,612 B
- `ios16-compat-bfb49d4.h` — 722 B

## `source/legacy-adrenometal-plugin/ShaderCache` (5 个文件)

- `ShaderCacheActivity.h` — 1,582 B
- `ShaderCacheApp.mm` — 8,610 B
- `ShaderCacheRegister.mm` — 2,358 B
- `ShaderCacheState.h` — 2,302 B
- `ShaderCacheWorker.mm` — 5,091 B

## `source/legacy-adrenometal-plugin/bridge` (64 个文件)

- `FrontendChecks.h` — 29,844 B
- `NativeMetalArchive.rs` — 35,264 B
- `NativeMetalBridge.h` — 1,145 B
- `NativeMetalBridge.rs` — 22,624 B
- `NativeMetalBufferArena.rs` — 3,070 B
- `NativeMetalCacheStore.rs` — 9,081 B
- `NativeMetalCapabilities.rs` — 14,134 B
- `NativeMetalHeap.rs` — 11,350 B
- `NativeMetalHostMapping.rs` — 14,522 B
- `NativeMetalLibrary.rs` — 4,449 B
- `NativeMetalObjects.h` — 44,260 B
- `NativeMetalObjects.rs` — 202,930 B
- `NativeMetalOwnership.rs` — 2,488 B
- `NativeMetalPipelines.rs` — 5,629 B
- `NativeMetalPurge.rs` — 26,700 B
- `NativeMetalResources.rs` — 15,742 B
- `NativeMetalSystemCache.rs` — 12,267 B
- `NativeMetalTexture.rs` — 22,031 B
- `NativeMetalTrace.rs` — 2,473 B
- `NativeMetalWait.rs` — 1,575 B
- `NativeMetalYCbCr.rs` — 29,176 B
- `RustPacBoundary.c` — 6,612 B
- `archive_host.mm` — 3,875 B
- `bridge_smoke.cpp` — 1,215 B
- `cache_export_host.cpp` — 4,974 B
- `carenderer_host.mm` — 9,609 B
- `compute_archive_host.mm` — 6,025 B
- `coreimage_host.mm` — 5,441 B
- `dawn_metal_selectors_host.mm` — 44,406 B
- `driver_cache_host.cpp` — 4,163 B
- `frontend_host.mm` — 2,074 B
- `graphics_cache_loader.cpp` — 7,724 B
- `import_count_loader.cpp` — 2,990 B
- `interface_regressions_host.mm` — 20,811 B
- `m48_wave1_host.mm` — 43,333 B
- `nil_args_host.mm` — 2,756 B
- `no_copy_import_host.mm` — 8,365 B
- `pipeline_timing_host.mm` — 7,731 B
- `plugin_sequence_host.mm` — 1,723 B
- `present_host.mm` — 3,727 B
- `priming_cache_host.cpp` — 2,730 B
- `priming_cache_ios.cpp` — 4,008 B
- `priming_cache_loader.cpp` — 4,666 B
- `purge_host.mm` — 40,384 B
- `quartzcore_blur_host.mm` — 15,628 B
- `quartzcore_cache.mm` — 8,984 B
- `quartzcore_cache_ios.cpp` — 9,520 B
- `quartzcore_cache_provisioned_ios.cpp` — 2,288 B
- `queue_priority_host.cpp` — 814 B
- `register_host.mm` — 1,610 B
- `render_worker_scheduling_host.cpp` — 1,416 B
- `resource_lifetime_host.mm` — 12,692 B
- `resource_wait_host.mm` — 8,553 B
- `scanout_host.mm` — 5,103 B
- `scheduled_host.mm` — 8,395 B
- `selector_coverage_host.mm` — 5,167 B
- `surface_flush_host.mm` — 6,329 B
- `surface_import_host.mm` — 11,059 B
- `surface_use_cmdbuf_host.mm` — 50,452 B
- `system_cache_host.mm` — 5,216 B
- `telemetry_host.mm` — 5,418 B
- `uber_diff_host.mm` — 11,951 B
- `wallpaper_freeze_host.mm` — 5,550 B
- `ycbcr_planes_host.mm` — 14,887 B

## `source/legacy-adrenometal-plugin/bridge/licenses/metal2vulkan` (4 个文件)

- `LICENSE` — 1,114 B
- `LICENSE-GPL-2.0` — 17,984 B
- `LICENSE-GPL-3.0` — 35,149 B
- `LICENSE-LGPL-3.0` — 7,652 B

## `source/legacy-adrenometal-plugin/bridge/patches` (15 个文件)

- `0001-runtime-phase1-observation.patch` — 11,414 B
- `0002-runtime-obs5-correlation-and-fusion.patch` — 40,031 B
- `0003-runtime-opt-b1-dynamic-feedback-loop.patch` — 18,809 B
- `0004-runtime-obs3-manifest-and-inv-im.patch` — 81,730 B
- `0005-runtime-opt-fe-state-dedup.patch` — 6,415 B
- `0006-runtime-opt-pf-pass-fusion.patch` — 58,527 B
- `0007-runtime-opt-fb-inpass.patch` — 25,757 B
- `0008-runtime-m4-6-safety-cpuprof-ic3.patch` — 82,860 B
- `0009-runtime-m4-7-cpu-ic3-dontcare.patch` — 78,783 B
- `0010-runtime-m4-8-impw-seed-skip-and-over-gpu-gen.patch` — 30,295 B
- `0011-runtime-m4-8-obs3-fast-reject.patch` — 12,445 B
- `0012-runtime-m6-wired-memory-reclaim.patch` — 33,041 B
- `0013-runtime-m49-over-seed-audit-fixes.patch` — 20,028 B
- `0014-runtime-m65-compact-descriptor-pool-and-slabs.patch` — 8,236 B
- `0096-consumer-worker-start.patch` — 6,206 B

## `source/legacy-adrenometal-plugin/shaders` (8 个文件)

- `scanout_convert.ll` — 7,943 B
- `smoke_fill.comp` — 366 B
- `smoke_swap.vert` — 249 B
- `smoke_swap_fetch.frag` — 363 B
- `smoke_triangle.frag` — 134 B
- `smoke_triangle.vert` — 242 B
- `ycbcr_convert.ll` — 78,291 B
- `ycbcr_convert.metal` — 7,612 B

## `source/legacy-adrenometal-plugin/tools` (11 个文件)

- `MetalVulkanProbe.rs` — 6,504 B
- `audit-runtime-fast-paths.py` — 12,276 B
- `build-shader-cache-app.py` — 3,291 B
- `decode-command-buffer-log.py` — 3,431 B
- `metal-vulkan-probe.lock` — 5,122 B
- `probe-coverage-attachment.json` — 18 B
- `probe-vertex-layout.json` — 306 B
- `replay-renderbox-alpha.mm` — 4,653 B
- `test-command-buffer-monitor.py` — 5,569 B
- `test-shader-cache-activity.mm` — 3,690 B
- `test-surface-retirement-monitor.py` — 4,913 B

## `source/legacy-adrenometal-plugin/tools/gpu-acceptance` (3 个文件)

- `build.py` — 14,776 B
- `lib.rs` — 32,176 B
- `main.c` — 2,354 B

## `source/nativemetal-825` (6 个文件)

- `.gitattributes` — 160 B
- `.gitignore` — 139 B
- `Cargo.lock` — 876 B
- `Cargo.toml` — 364 B
- `LICENSE` — 2,673 B
- `README.md` — 817 B

## `source/nativemetal-825/.cargo` (1 个文件)

- `config.toml` — 118 B

## `source/nativemetal-825/.github/scripts` (1 个文件)

- `pr_guard.py` — 11,368 B

## `source/nativemetal-825/.github/workflows` (1 个文件)

- `pr-checks.yml` — 2,353 B

## `source/nativemetal-825/cpp/air-to-nir` (1 个文件)

- `README.md` — 10,534 B

## `source/nativemetal-825/cpp/air-to-nir/include/air_to_nir` (6 个文件)

- `air_cache_cabi.h` — 5,452 B
- `air_module.hpp` — 12,079 B
- `air_to_nir.hpp` — 8,643 B
- `air_to_nir_cabi.h` — 35,298 B
- `bitcode_reader.hpp` — 760 B
- `mtlb_parser.hpp` — 2,124 B

## `source/nativemetal-825/cpp/air-to-nir/src` (9 个文件)

- `air_cache.cpp` — 61,510 B
- `air_imageblock.inc` — 13,075 B
- `air_metadata.cpp` — 29,093 B
- `air_to_nir.cpp` — 889,586 B
- `air_to_nir_cabi.cpp` — 150,347 B
- `air_to_nir_internal.hpp` — 1,843 B
- `bitcode_reader.cpp` — 102,399 B
- `ir3_pipeline.cpp` — 660,804 B
- `mtlb_parser.cpp` — 18,790 B

## `source/nativemetal-825/cpp/air-to-nir/tests` (6 个文件)

- `cleanroom_sibling_mtlb_fixture.hpp` — 79,550 B
- `reflection_fixture.hpp` — 22,126 B
- `test_air_cache.cpp` — 44,536 B
- `test_air_to_ir3.cpp` — 100,260 B
- `test_air_v6_unit.cpp` — 483,855 B
- `test_corpus_parse.cpp` — 3,604 B

## `source/nativemetal-825/cpp/air-to-nir/tools` (5 个文件)

- `check_arm64e_vm.py` — 4,661 B
- `nm_air_precompile.cpp` — 23,748 B
- `pack_air_cache.py` — 2,856 B
- `precompile_corpus.py` — 12,011 B
- `run_air_tests.py` — 19,122 B

## `source/nativemetal-825/cpp/compiler-shim` (1 个文件)

- `README.md` — 325 B

## `source/nativemetal-825/cpp/compiler-shim/include/compiler_shim` (1 个文件)

- `compiler_shim_cabi.h` — 4,160 B

## `source/nativemetal-825/cpp/compiler-shim/src` (1 个文件)

- `compiler_shim.cpp` — 19,523 B

## `source/nativemetal-825/cpp/compiler-shim/tests` (1 个文件)

- `compiler_shim_test.cpp` — 4,164 B

## `source/nativemetal-825/cpp/pm4-a740` (1 个文件)

- `README.md` — 655 B

## `source/nativemetal-825/cpp/pm4-a740/include/pm4_a740` (7 个文件)

- `descriptors_a740.h` — 10,533 B
- `fail_site.hpp` — 1,485 B
- `gmem_a740.h` — 8,339 B
- `ib_writer.hpp` — 63,895 B
- `mesa_a740_regs.hpp` — 1,532 B
- `pm4_a740_cabi.h` — 14,527 B
- `ubwc_a740.h` — 8,927 B

## `source/nativemetal-825/cpp/pm4-a740/src` (6 个文件)

- `descriptors_a740.cpp` — 64,395 B
- `emitter.cpp` — 715,917 B
- `gmem_a740.cpp` — 183,725 B
- `ib_writer.cpp` — 133,621 B
- `sysmem_3d.cpp` — 255,969 B
- `ubwc_a740.cpp` — 37,368 B

## `source/nativemetal-825/cpp/pm4-a740/tests` (2 个文件)

- `pm4_a740_test.cpp` — 936,007 B
- `pm4_batch_to_rd.cpp` — 1,712 B

## `source/nativemetal-825/cpp/pm4-a740/third_party/mesa-registers/generated` (14 个文件)

- `a6xx-pack.xml.h` — 1,867,570 B
- `a6xx.xml.h` — 623,896 B
- `a6xx_descriptors.xml.h` — 17,962 B
- `a6xx_enums.xml.h` — 8,411 B
- `a7xx_enums.xml.h` — 6,146 B
- `a7xx_perfcntrs.xml.h` — 39,321 B
- `a8xx_descriptors.xml.h` — 18,467 B
- `a8xx_enums.xml.h` — 9,840 B
- `adreno-pm4-pack.xml.h` — 212,604 B
- `adreno_common.xml.h` — 17,759 B
- `adreno_control_regs.xml.h` — 37,478 B
- `adreno_pipe_regs.xml.h` — 5,928 B
- `adreno_pm4.xml.h` — 113,241 B
- `freedreno_pm4.h` — 3,739 B

## `source/nativemetal-825/cpp/pm4-a740/third_party/mesa-registers/xml` (4 个文件)

- `adreno.xml` — 604 B
- `freedreno_copyright.xml` — 1,582 B
- `gen_header.py` — 42,047 B
- `rules-fd.xsd` — 12,463 B

## `source/nativemetal-825/cpp/pm4-a740/third_party/mesa-registers/xml/adreno` (15 个文件)

- `a6xx.xml` — 281,090 B
- `a6xx_descriptors.xml` — 8,874 B
- `a6xx_enums.xml` — 17,237 B
- `a6xx_gmu.xml` — 14,766 B
- `a6xx_perfcntrs.xml` — 31,055 B
- `a7xx_enums.xml` — 10,053 B
- `a7xx_perfcntrs.xml` — 59,576 B
- `a8xx_descriptors.xml` — 8,703 B
- `a8xx_enums.xml` — 15,388 B
- `a8xx_perfcntrs.xml` — 115,927 B
- `adreno_common.xml` — 17,188 B
- `adreno_control_regs.xml` — 21,969 B
- `adreno_pipe_regs.xml` — 5,490 B
- `adreno_pm4.xml` — 94,755 B
- `ocmem.xml` — 1,783 B

## `source/nativemetal-825/cpp/pm4-a825/include/pm4_a825` (28 个文件)

- `blit_emit_a825.hpp` — 6,943 B
- `desc_state_a825.hpp` — 8,214 B
- `descriptors_a825.h` — 9,977 B
- `emit_order_a825.hpp` — 3,954 B
- `emitter_a825.hpp` — 2,696 B
- `fail_site.hpp` — 1,394 B
- `gmem_a825.h` — 8,153 B
- `gmem_emit_a825.hpp` — 13,503 B
- `ib_patchpoint_a825.hpp` — 7,884 B
- `ib_stats_a825.hpp` — 6,486 B
- `ib_validate_a825.hpp` — 2,829 B
- `ib_writer_a825.hpp` — 5,929 B
- `lrz_begin_a825.hpp` — 8,102 B
- `lrz_emit_a825.hpp` — 5,656 B
- `lrz_end_a825.hpp` — 6,517 B
- `lrz_layout_a825.hpp` — 6,536 B
- `lrz_sysmem_br_a825.hpp` — 7,358 B
- `mesa_a825_regs.hpp` — 2,702 B
- `pm4_a825_hw.h` — 4,493 B
- `r2d_clear_a825.hpp` — 7,801 B
- `resolve_sysmem_emit_a825.hpp` — 11,382 B
- `resource_list_emit_a825.hpp` — 4,269 B
- `store_load_pred_emit_a825.hpp` — 8,618 B
- `sync_emit_a825.hpp` — 5,498 B
- `sysmem_emit_a825.hpp` — 10,185 B
- `tex_load_a825.hpp` — 10,787 B
- `ubwc_a825.h` — 9,149 B
- `vsc_state_emit_a825.hpp` — 11,275 B

## `source/nativemetal-825/cpp/pm4-a825/src` (26 个文件)

- `blit_emit_a825.cpp` — 10,285 B
- `desc_state_a825.cpp` — 7,765 B
- `descriptors_a825.cpp` — 45,991 B
- `emit_order_a825.cpp` — 4,091 B
- `emitter_a825.cpp` — 7,286 B
- `gmem_a825.cpp` — 18,289 B
- `gmem_emit_a825.cpp` — 35,161 B
- `ib_patchpoint_a825.cpp` — 9,440 B
- `ib_stats_a825.cpp` — 16,368 B
- `ib_validate_a825.cpp` — 3,968 B
- `ib_writer_a825.cpp` — 11,319 B
- `lrz_begin_a825.cpp` — 17,778 B
- `lrz_emit_a825.cpp` — 9,118 B
- `lrz_end_a825.cpp` — 11,360 B
- `lrz_layout_a825.cpp` — 6,113 B
- `lrz_sysmem_br_a825.cpp` — 12,969 B
- `pm4_a825_chip.cpp` — 1,629 B
- `r2d_clear_a825.cpp` — 9,691 B
- `resolve_sysmem_emit_a825.cpp` — 25,344 B
- `resource_list_emit_a825.cpp` — 5,769 B
- `store_load_pred_emit_a825.cpp` — 8,362 B
- `sync_emit_a825.cpp` — 5,688 B
- `sysmem_emit_a825.cpp` — 19,916 B
- `tex_load_a825.cpp` — 15,632 B
- `ubwc_a825.cpp` — 25,034 B
- `vsc_state_emit_a825.cpp` — 15,371 B

## `source/nativemetal-825/cpp/pm4-a825/tests` (31 个文件)

- `lrz_begin_golden_a825.hpp` — 3,756 B
- `lrz_end_golden_a825.hpp` — 3,072 B
- `lrz_sysmem_br_golden_a825.hpp` — 2,098 B
- `pm4_a825_blit_vsc_test.cpp` — 48,009 B
- `pm4_a825_desc_state_test.cpp` — 20,156 B
- `pm4_a825_descriptors_test.cpp` — 34,946 B
- `pm4_a825_emit_order_test.cpp` — 9,576 B
- `pm4_a825_emitter_test.cpp` — 18,143 B
- `pm4_a825_gmem_emit_test.cpp` — 149,296 B
- `pm4_a825_gmem_test.cpp` — 209,764 B
- `pm4_a825_gmem_tile_test.cpp` — 168,597 B
- `pm4_a825_ib_stats_probe.cpp` — 2,479 B
- `pm4_a825_ib_stats_test.cpp` — 23,449 B
- `pm4_a825_ib_validate_test.cpp` — 13,389 B
- `pm4_a825_lrz_begin_test.cpp` — 24,656 B
- `pm4_a825_lrz_end_test.cpp` — 15,826 B
- `pm4_a825_lrz_layout_test.cpp` — 12,228 B
- `pm4_a825_lrz_sysmem_br_test.cpp` — 21,036 B
- `pm4_a825_lrz_test.cpp` — 14,202 B
- `pm4_a825_patchpoint_test.cpp` — 21,275 B
- `pm4_a825_r2d_clear_test.cpp` — 12,247 B
- `pm4_a825_resolve_sysmem_test.cpp` — 62,850 B
- `pm4_a825_resource_list_test.cpp` — 14,656 B
- `pm4_a825_store_load_pred_test.cpp` — 28,340 B
- `pm4_a825_sync_test.cpp` — 22,310 B
- `pm4_a825_sysmem_msaa_test.cpp` — 49,199 B
- `pm4_a825_test.cpp` — 3,002 B
- `pm4_a825_tex_load_test.cpp` — 28,369 B
- `pm4_a825_ubwc_test.cpp` — 49,346 B
- `pm4_a825_vsc_pred_test.cpp` — 29,917 B
- `r2d_clear_golden_a825.hpp` — 2,684 B

## `source/nativemetal-825/manifests` (3 个文件)

- `mesa_pin.json` — 6,665 B
- `rd_170_manifest.json` — 240,750 B
- `xnu_mesa_audit.json` — 5,571 B

## `source/nativemetal-825/objc/NativeAdrenoMetalV2` (6 个文件)

- `NativeAdrenoMetalV2.mm` — 2,750,345 B
- `NativeMetalPsoCache.hpp` — 35,530 B
- `NativeMetalV2FFI.h` — 78,293 B
- `NativeMetalXR10.h` — 1,898 B
- `README.md` — 513 B
- `RustPacBoundary.c` — 3,717 B

## `source/nativemetal-825/objc/NativeAdrenoMetalV2/tests` (2 个文件)

- `nmv2_objc_runtime_test.mm` — 485,247 B
- `nmv2_round2_perf_host_test.mm` — 27,408 B

## `source/nativemetal-825/rust/backend-linux-msm` (1 个文件)

- `Cargo.toml` — 308 B

## `source/nativemetal-825/rust/backend-linux-msm/src` (3 个文件)

- `ioctl.rs` — 9,560 B
- `lib.rs` — 36,657 B
- `sysfs.rs` — 3,782 B

## `source/nativemetal-825/rust/backend-xnu-adreno` (1 个文件)

- `Cargo.toml` — 322 B

## `source/nativemetal-825/rust/backend-xnu-adreno/src` (4 个文件)

- `abi.rs` — 20,294 B
- `annibale.rs` — 5,999 B
- `lib.rs` — 386,281 B
- `transport.rs` — 104,355 B

## `source/nativemetal-825/rust/harness-host` (2 个文件)

- `Cargo.toml` — 351 B
- `build.rs` — 3,069 B

## `source/nativemetal-825/rust/harness-host/assets/frame2_v6` (5 个文件)

- `f2_cs_long_instrlen_gt127.ir3.bin` — 24,704 B
- `f2_fs_full16_thread64.ir3.bin` — 1,280 B
- `f2_fs_pvtmem_spill.ir3.bin` — 1,152 B
- `f2_v6_fs_pntc.ir3.bin` — 128 B
- `f2_v6_vs_pntc.ir3.bin` — 128 B

## `source/nativemetal-825/rust/harness-host/assets/frame2_v8` (2 个文件)

- `f2_v8_fs_half4_io.ir3.bin` — 128 B
- `f2_v8_vs_half4_io.ir3.bin` — 128 B

## `source/nativemetal-825/rust/harness-host/assets/frame2_v9` (1 个文件)

- `f2_v9_cs_ssbo8.ir3.bin` — 640 B

## `source/nativemetal-825/rust/harness-host/src` (8 个文件)

- `lib.rs` — 7,761 B
- `main.rs` — 5,246 B
- `report.rs` — 5,373 B
- `rpc_client.rs` — 19,303 B
- `sha256.rs` — 5,902 B
- `smoke_3d.rs` — 73,096 B
- `smoke_frame2.rs` — 105,852 B
- `tiers.rs` — 14,710 B

## `source/nativemetal-825/rust/metal-plan` (1 个文件)

- `Cargo.toml` — 281 B

## `source/nativemetal-825/rust/metal-plan/examples` (7 个文件)

- `emit_gmem_3d_batch.rs` — 8,336 B
- `emit_layer6_7_batch.rs` — 12,133 B
- `emit_layer8a_batch.rs` — 11,293 B
- `emit_msaa4x_vp16_batch.rs` — 11,808 B
- `emit_sample_batch.rs` — 5,477 B
- `emit_sysmem_3d_batch.rs` — 7,381 B
- `emit_ubwc4_batch.rs` — 9,824 B

## `source/nativemetal-825/rust/metal-plan/src` (6 个文件)

- `batch_builder.rs` — 591,543 B
- `layout.rs` — 74,722 B
- `lib.rs` — 278,810 B
- `render_pass.rs` — 17,006 B
- `resource.rs` — 94,403 B
- `sync.rs` — 56,446 B

## `source/nativemetal-825/rust/native-metal-v2-ffi` (1 个文件)

- `Cargo.toml` — 752 B

## `source/nativemetal-825/rust/native-metal-v2-ffi/src` (1 个文件)

- `lib.rs` — 926,494 B

## `source/nativemetal-825/rust/runner-tablet` (1 个文件)

- `Cargo.toml` — 419 B

## `source/nativemetal-825/rust/runner-tablet/src` (1 个文件)

- `main.rs` — 57,955 B

## `source/nativemetal-825/schema` (4 个文件)

- `command_batch.schema` — 22,265 B
- `fence_contract.schema` — 2,075 B
- `resource_contract.schema` — 8,512 B
- `rpc_protocol.schema` — 6,972 B

## `source/nativemetal-825/schema/include/native_metal` (4 个文件)

- `command_batch.h` — 44,633 B
- `fence_contract.h` — 2,403 B
- `resource_contract.h` — 12,638 B
- `rpc_protocol.h` — 7,474 B

## `source/nativemetal-825/schema/rust` (1 个文件)

- `Cargo.toml` — 224 B

## `source/nativemetal-825/schema/rust/src` (5 个文件)

- `command_batch.rs` — 47,580 B
- `fence.rs` — 2,631 B
- `lib.rs` — 1,729 B
- `resource.rs` — 9,835 B
- `rpc.rs` — 9,502 B

## `source/nativemetal-825/schema/tests` (1 个文件)

- `schema_layout_test.cpp` — 14,690 B

## `source/nativemetal-825/tools` (23 个文件)

- `generate_rd_manifest.py` — 16,146 B
- `ib_stats_baseline.py` — 11,603 B
- `mutate_desc_state.py` — 11,687 B
- `mutate_emit_order.py` — 5,465 B
- `mutate_ib_stats.py` — 10,806 B
- `mutate_ib_validate.py` — 6,429 B
- `mutate_lrz.py` — 10,453 B
- `mutate_lrz_begin.py` — 8,597 B
- `mutate_lrz_end.py` — 11,086 B
- `mutate_lrz_layout.py` — 6,902 B
- `mutate_lrz_sysmem_br.py` — 18,508 B
- `mutate_patchpoint.py` — 8,706 B
- `mutate_r2d_clear.py` — 7,783 B
- `mutate_resource_list.py` — 6,739 B
- `mutate_store_load_pred.py` — 7,215 B
- `mutate_sync.py` — 8,791 B
- `mutate_tex_load.py` — 16,368 B
- `run_cpp_tests.py` — 51,545 B
- `run_objc_tests.py` — 7,688 B
- `rust_arm64e_pac.cpp` — 5,798 B
- `verify_mesa_pin.py` — 4,727 B
- `verify_rust_cpp_e2e.py` — 17,435 B
- `verify_schemas.py` — 4,926 B

## `source/nativemetal-825/tools/nm-a740-vsc-smoke` (2 个文件)

- `build.sh` — 733 B
- `nm_a740_vsc_smoke.mm` — 48,521 B

## `source/nativemetal-825/tools/nm-emit-replay` (3 个文件)

- `.gitignore` — 6 B
- `build.sh` — 755 B
- `replay_emit_dump.cpp` — 3,482 B

## `source/nativemetal-825/tools/nm-gpubench` (6 个文件)

- `.gitignore` — 6 B
- `README.md` — 6,021 B
- `build.sh` — 800 B
- `compare.py` — 5,243 B
- `nm_gpubench.mm` — 70,330 B
- `remote_gpubench_runner.sh` — 1,160 B

## `source/tools` (7 个文件)

- `build-nativemetal.sh` — 1,748 B
- `capture_boot.py` — 4,026 B
- `check_capture.py` — 4,867 B
- `diag_p3_live.py` — 8,742 B
- `p3_watch.py` — 11,034 B
- `repack_boot.py` — 5,522 B
- `sxnu_control.py` — 4,014 B

## `tools` (2 个文件)

- `crosscheck_a8xx_regs.py` — 8,624 B
- `gen_file_index.py` — 2,879 B

## `tools/fw` (12 个文件)

- `README.md` — 3,969 B
- `dtb_gpu_truth.py` — 1,610 B
- `dtb_node.py` — 1,034 B
- `erofs_asset_manifest.py` — 1,142 B
- `erofs_restore.py` — 1,936 B
- `erofs_walk.py` — 4,482 B
- `fdt_probe.py` — 5,384 B
- `kgsl_symtab.py` — 9,563 B
- `lp_probe.py` — 6,666 B
- `lz4legacy_cpio.py` — 3,585 B
- `rawprogram_table.py` — 1,571 B
- `zap_check.py` — 5,607 B

---

**合计：1000 个文件**（不含 `.git`）。
