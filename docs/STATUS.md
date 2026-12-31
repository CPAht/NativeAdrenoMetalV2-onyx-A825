# NativeAdrenoMetalV2 · onyx / Adreno 825 完整进展台账（截至 2026-12-31）

> 目标机：Redmi Turbo 4 Pro / POCO F7（`onyx`，SM8735，Adreno 825 `0x44030000`，16 GiB，1280×2772@120 Hz），目标系统 iOS 26.6.2 `23G90` / XNU `12377.121.6`，机型伪装 `iPhone18,2`。
> 本文件覆盖 **S0–S7**（`NativeMetal` 适配阶段）、**M0–M9**（工程攻略阶段）、**P0–P4**（UniXNU 对标路线）与 **diag17–diag56** 上机证据。每条结论均指向本仓库内可查的文件；没有真机或主机验证的一律标「未验收」。

---

## 0. 一句话现状

**两条线要分开看，不能混成一个「成功」：**

1. **内核 GPU 线（K90 Annibale GP / `bsd/dev/adreno8`）已在真机跑通桌面与主屏**：`diag35` / `diag36g` / `diag45a` / `diag50` / `diag56` 多轮 RAM-only `fastboot boot` 通过关键判据（`BO_FAIL=0`、`wrc=0`、`didFinishFirstBoot=1`、`smmu_fault=0`），并把零地址解映射、64 位 TLBIVA 高位截断、非 4 KiB 对齐 IB 误判三条致命链修掉。
2. **用户态 `NativeAdrenoMetalV2` 线已真机出现 `[NM-V2 pid=...]` 绘图提交与 `FENCE-DONE`，但 A825 原生发射/传输/扫描输出链路尚未闭环**：`diag50` 有 1039 条 `[NM-V2 pid=...]`、78 条 `FENCE-DONE`，`diag56` 中 Preferences/Maps 等 App 提交 `rc=0` 且完成；**T1（2026-12-30）已解除编译器硬阻塞**：把 AIR 前端与 `--chip-id` 合入 Mesa `85fda3b`（FD825），主机编出 `libair.a` + `libfreedreno_ir3.a` + `ir3_compiler`，`--chip-id 0x44030000` 已把 CoreImage / VideoToolbox 真实 Apple AIR 编成 117 / 516 指令的 A825 IR3（详见 [`T1-mesa-gen8-a825-ir3-20261230.md`](T1-mesa-gen8-a825-ir3-20261230.md)）；但 `cpp/pm4-a825` 仍只有真值壳 + IBWriter + sysmem A2D clear 39 dword 发射器；**T2 第一步（2026-12-30）**已完成 A8XX 描述符打包器（26 tex + 5 buf + 8 sampler 逐比特对拍）与 UBWC5 布局计算器（58 个 FD825 `fdl6_layout_image` 用例 2461 项一致，见 [`T2-a8xx-descriptors-20261230.md`](T2-a8xx-descriptors-20261230.md)）；**T2 第二步（2026-12-30）**已把 GMEM usable 真值统一为 `0xF0000`（C++/Rust/测试）并完成 FD825 GMEM tile / VSC binning planner 主机对拍（33 个 render pass 31,943 项一致 + 变异测试可触发失败，见 [`T2-gmem-planner-20261230.md`](T2-gmem-planner-20261230.md)），**T2 第三步（2026-12-30）**完成 GMEM binning / bin-size / tile-select 的 A8XX PM4 发射（`gmem_emit_a825`：binning pass begin/end、33 dword bin size、window scissor/offset、hw/no-hw tile select、`CP_SET_BIN_DATA5_OFFSET` 含 `ABS_MASK`、蛇形 tile 遍历；7 个 FD825 用例 / 114 份完整 tile dump / 12,095 项逐 dword 对拍 + 7/7 变异被杀，见 [`T2-gmem-emit-20261230.md`](T2-gmem-emit-20261230.md)），**T2 第四步（2026-12-31）**完成 tile begin/end、cond load/store 与 tile_render_end 的 A8XX PM4 发射（`gmem_emit_a825`：`tile_render_begin_regs`/`sysmem_render_begin_regs`、`CP_REG_TEST` load/store 谓词、LRZ NULL buffer CRB 17 dword、`lrz_disable_cntl`、`tile_select_ex`（custom_resolve + cond）、`tile_draw_end`（`RM6_BIN_END_OF_DRAWS` + cond 重发）、`tile_store_begin`（`RM6_BIN_RESOLVE`）、`tile_end`、`tile_render_end`（LRZ FLUSH + onchip reslist overflow 复位 + `CCU_RESOLVE_CLEAN`）；7 个 FD825 用例 / 3,528 项逐 dword 对拍 + 14/14 变异被杀，T2.3 golden 逐字节未变，见 [`T2-gmem-tile-20261231.md`](T2-gmem-tile-20261231.md)），**T2 第五步（上）（2026-12-31）**完成 resolve/store blit 载荷与 VSC state 交接的 A8XX PM4 发射（新增 `blit_emit_a825`：`event_blit_setup` / `event_blit_run` 三形态 / `STORE_AND_CLEAR` 清色块 / `tu6_emit_blit_scissor` / `tu_emit_resolve_group`，13/9/11 dword；`vsc_state_emit_a825`：`CP_REG_TO_MEM` 32 pipe、`CP_WAIT_MEM_WRITES`/`CP_WAIT_FOR_ME`、`CP_THREAD_CONTROL`、`CP_EVENT_WRITE7 INC_BV_COUNT` + `RM7_BIN_VISIBILITY_END`、`CP_BV_BR_COUNT_OPS`、`CP_SET_PSEUDO_REG`、`CP_MEM_TO_SCRATCH_MEM`、`CP_SKIP_IB2_ENABLE_*`、组合 handoff hw 31 / no-hw 13 dword；23 用例 / 363 项逐 dword + 169 项负向/容量/切段，25/25 变异被杀，见 [`T2-resolve-vsc-20261231.md`](T2-resolve-vsc-20261231.md)）；**T2 第五步（下）（2026-12-31）**完成 sysmem 3D 直接渲染框架与 MSAA/MRT 状态接线的 A8XX PM4 发射（新增 `sysmem_emit_a825`：msaa 13 dword、update_msaa、空 render_cntl、sysmem bin-size 33、CCU 切换 29/33/0/6、sysmem_render_begin 95/99/66/72、render_end 13、resolve/unresolve 前导收尾 5/7/5/5/9；26 用例 741 项逐 dword + 178 项负向/容量/切段，27/27 变异被杀，见 [`T2-sysmem-msaa-20261231.md`](T2-sysmem-msaa-20261231.md)）；**T2 第六步（2026-12-31）**落地 `resolve_sysmem` 的 CP_BLIT 载荷（`resolve_sysmem_emit_a825`：A2D setup/coords/src/dst/run 与 resolve 组合，15 用例 844 项 + 143 项负向，24/24 变异被杀）与 VSC 交接续（`vsc_state_emit_a825`：`set_pred_bit`、`lrz_after_bv`、`lrz_before_tiles`、`thread_br_patchpoint`、`tile_render_begin_vsc`，14 用例 246 项 + 101 项负向，18/18 变异被杀，见 [`T2-resolve-sysmem-20261231.md`](T2-resolve-sysmem-20261231.md)）；**T2 第七步（2026-12-31）**落地 GMEM store/load 的 `CP_COND_REG_EXEC` 谓词体与 `FAST_STORE`/`NO_FAST_STORE` 选择（新增 `store_load_pred_emit_a825`：`set_pred_mask` 4 dword、`cond_exec_pred`/`load_store`/`fast_store`/`no_fast_store` 3+body dword、`gmem_store_pred_envelope` 14·11·8·5 dword、`gmem_load_pred_envelope` 9·6 dword；13 用例 153 项逐 dword + 93 项负向/不变量/容量/切段，20/20 变异被杀，见 [`T2-store-load-pred-20261231.md`](T2-store-load-pred-20261231.md)；**T2 第八步（2026-12-31）**落地 A8XX PM4 结构校验器与 A8xx 常量第二来源核对（新增 `ib_validate_a825`：`ib_type4_header`/`ib_type7_header` 编码 + 奇校验位自算、`ib_validate` 解码即重建-比对 + 两遍「先全量校验、再写出」+ `bad_word` 精确定位，语义借同 SoC 同 GPU 的 yupei `AdrenoPM4Plan`（MIT），296 项断言 + 16/16 变异被杀；新增 `tools/crosscheck_a8xx_regs.py` 对撞 Snapintosh `AdrenoA8xxRegs.h`：两边同名的寄存器 378 项、字段 266 项**全一致 0 冲突**，本仓发射器引用的 68 个 A8XX token 全部可解析；外部参考首次 vendor 进 `reference/`（yupei AdrenoPM4 kit + Snapintosh 寄存器头，均 MIT，附 NOTICE），整合台账见 [`2026-12-31-integration-log.md`](2026-12-31-integration-log.md)，校验器见 [`T2-ib-validate-20261231.md`](T2-ib-validate-20261231.md)；**T2 第九步（2026-12-31）**落地 `CP_RESOURCE_LIST`（BV/BR 资源声明，并发 binning 与 LRZ 双缓冲的唯一握手手段）（新增 `resource_list_emit_a825`：1 BV / 0 BV+1 BR 两种形态各 4 payload + `a825_lrz_cb_begin` 的 5/10/15 dword 三连包，flags 按 Mesa 语义放在 BR 计数词里、值词为裸 VA，编码位 62..63；132 项断言 + 18/18 变异被杀，见 [`T2-resource-list-20261231.md`](T2-resource-list-20261231.md)）；同时把 `mutate_*` 脚本改为**临时目录改副本**（原实现就地改工作区、靠 finally 还原，本轮真被截断留在变异态一次））；**T2 第十步（2026-12-31）**落地 patchpoint / control-point 回填（`IbWriter::patch_u32` **只改值不改长度**、跨段绝对下标、回填不要求 segment 开着；新增 `ib_patchpoint_a825`：值词 patch 复刻 `tu7_set_thread_br_patchpoint`（占位 `70970001 08000001` → 允许并发 `70970001 00000001`）、包头 patch 复刻 `tu_cs_patchable_start/end`（`70108003`=`CP_NOP(3)` 吞区域 ↔ `70108000`=开）、解析照 `tu_queue.cc:305-333` 倒序 + `CB_ENABLED`/`BARRIER` 状态机 + one-time 冻结，`add_va_patchpoint` 为本地 64 位扩展（服务 `CP_WAIT_REG_MEM`/`CP_WAIT_TIMESTAMP`）；205 项断言 + 21/21 变异被杀 + "占位再回填"与"直接发真值"逐 dword 等价），见 [`T2-patchpoint-20261231.md`](T2-patchpoint-20261231.md)）；**T2 第十一步（2026-12-31）**落地同步包与队列层回填（新增 `sync_emit_a825`：`CP_WAIT_REG_MEM(6)` 7 dword（POLL_ON_CHIP / POLL_MEMORY 双形态）、`CP_WAIT_TIMESTAMP(3)` 4 dword、`CP_EVENT_WRITE7` on-chip 写 3 dword、`CP_MODIFY_TIMESTAMP(1)` 2 dword，以及"先发占位再登记 Va64 控制点"的 `wait_reg_mem_reloc`；`ib_patchpoint_a825` 补跨 cmdbuf 的 `resolve_queue`（倒序遍历、`SIMULTANEOUS_USE` 整项跳过并断链、`entry_enable_cb` 继承）；`tu_lrz.cc:935-962` 的 27 dword BV 前置块已能整段发出，patchpoint 落绝对下标 22；235 项断言 + 28/28 变异被杀 + 双路径等价），见 [`T2-sync-wait-20261231.md`](T2-sync-wait-20261231.md)）；**T2 第十二步（2026-12-31）**落地 LRZ 启用路径（新增 `lrz_emit_a825`：`GRAS_LRZ_BUFFER_BASE/PITCH/FAST_CLEAR_BUFFER_BASE/DEPTH_BUFFER_INFO/CB_CNTL/SLICE_PITCH` 合成一个 `CP_CONTEXT_REG_BUNCH` 17 dword、`GRAS_LRZ_CNTL`+`GRAS_LRZ_CNTL2` 拆分对 4 dword（`fc_enable`/`disable_on_wrong_dir` 住 CNTL2）、非法 view 禁用 10 dword、`GRAS_LRZ_DEPTH_CLEAR` 2、`LRZ_CLEAR/FLIP_BUFFER/CACHE_FLUSH` 各 2、`tu_lrz_tiling_begin` 主流分支 27 dword；173 项断言 + 31/31 变异被杀 + 9 个 golden 逐 dword + `fc_enable` 单变量对照），见 [`T2-lrz-20261231.md`](T2-lrz-20261231.md)，但 LRZ 启用路径、并发 binning 握手、r3d_ops unresolve、MRT/描述符状态、blit 慢路径（3D store/load + `RB_CLEAR_TARGET` 切换）、120 Hz GOP 对接与真机原生栈仍未做。

**纯离线主机测试通过 ≠ 真机原生 A825 栈跑通；真机 `[NM-V2]` 提交 ≠ A825 原生编译链闭合。**

---

## 1. 已做到（有文件/日志/哈希可复核）

### 1.1 S0–S7 阶段矩阵

| 阶段 | 状态 | 具体内容与本仓库证据 |
|---|---|---|
| **S0 源码与常量基线** | ✅ | `source/nativemetal-825` 完整保留 `feat/adreno825-ios26 @ 85667e3`（基 `19d7e705`）+ 未提交 S5 发射器。`verify_mesa_pin.py` PASS，13 个 Mesa 头 bit-exact（含 T2 新增 `a8xx_descriptors.xml.h` / `a8xx_enums.xml.h`），pin `85fda3b36405`；`cpp/pm4-a740/third_party/mesa-registers/generated/a6xx.xml.h` 含 2319 处 `A8XX_*`。证据 `evidence/W02/GPU/S0-S7-STATUS.md`、`source/nativemetal-825/manifests/mesa_pin.json` |
| **S1 内核 gen8 真值** | ✅ | `adreno8_gpu.c` GMEM probe pre / adopt / KGSL fallback；`annibale_gpu_dispatch.c` 825 / `0x260000` / `0x44030000` / VA 12 GiB / UBWC 5 / BANK 16 / TRAP `0x1fffffffff000`；真机 diag45a 三处 `GMEM probe pre ... =0`→KGSL base、`wrc=0` 82、无 SMMU fault；UBWC_SWIZZLE=6 由 DT `/proc/device-tree/soc/qcom,mdss_mdp@ae00000/qcom,sde-ubwc-swizzle` 证实。证据 `evidence/W02/GPU/S1-gmem-probe.md`、`S7-panel-gop-truth.md` |
| **S2 契约与 schema** | ✅（参数层） | `schema/include/native_metal/resource_contract.h` CHIP_ID/GMEM/UBWC/VA 真值、`schema/rust/src/resource.rs`、`verify_schemas.py` PASS；`cargo test --workspace` 140 项全 ok。GOP 常量是否已入 schema 待与 S4 对齐 |
| **S3 编译器接入** | 🟡 仅识别，**拒绝编译** | `cpp/air-to-nir/src/air_to_nir_cabi.cpp:268-272` 识别 `NM_AIR_CHIP_ADRENO_825` 但拒绝；`cpp/compiler-shim/src/compiler_shim.cpp:315` 识别 `0x44030000`；`air_to_nir_cabi.h:17` 自注 `requires Mesa gen8 IR3 (not in pinned Mesa 85fda3b3)` |
| **S4 规划层移植** | ✅（参数层） | `rust/metal-plan/src/layout.rs:17-38` 825 usable `0xF0000`（T2.2 按 Mesa `fd6_calc_gmem_cache_offsets` 真值同步，取代旧 `0x23B000`）、tile 64×32、4 CCU / 2 slice；A740/750 旧分支仍在，靠 `chip_id` 分派 |
| **S5 新建 `cpp/pm4-a825`** | 🟢 真值壳 + IBWriter + sysmem A2D clear + T2 描述符/UBWC5 布局/GMEM planner | `pm4_a825_hw.h`（含未提交面板时序真值）、`ib_writer_a825.*`、`emitter_a825.*`（39 dword A825 clear，A8XX `0x85xx` bank，拒 A7XX `0x8400`）、`pm4_a825_emitter_test.cpp`（419 行）、`tools/run_cpp_tests.py` 已接线；ASan/UBSan PASS、9 项 ok、0 warning。证据 `evidence/W03/GPU/S5-pm4-a825-emitter.md`。**T2 第一步**：`descriptors_a825.h/.cpp`（202+1132 行，26 tex + 5 buf + 8 sampler + null/UBO/负例 golden 逐比特一致）、`ubwc_a825.h/.cpp`（171+655 行，58 用例 2461 检查一致、120 项格式表实测）、`pm4_a825_descriptors_test.cpp` / `pm4_a825_ubwc_test.cpp`、C11 ABI 检查；证据 `evidence/T2-a8xx-descriptors/`。**T2 第二步**：`gmem_a825.h/.cpp`（145+451 行，FD825 `tu_render_pass_gmem_config` + `tu_tiling_config_update_tile_layout` + `update_pipe_layout`/`update_pipes` 逐行转写，2 layout × 6 divisor × 32 pipe）、`pm4_a825_gmem_test.cpp`（golden 33 pass 31,943 项 + 负例/不变量）、GMEM usable 常量 `0xF0000` 同步；证据 `evidence/T2-gmem-planner/`。**T2 第三步**：`gmem_emit_a825.h/.cpp`（145+497 行，binning pass begin 66 dword / end `15+18×used`、bin size 33 dword、window scissor/offset、tile select hw 67 / no-hw 62 dword、VSC pipe 表、overflow test、蛇形 tile 遍历）、`pm4_a825_gmem_emit_test.cpp`（2,096 行，内嵌 1,465 行 golden，7 用例 / 114 份完整 tile dump / 12,095 项逐 dword + 负例/不变量/分段）、7/7 变异被杀；证据 `evidence/T2-gmem-emit/`。**T2 第四步**：`gmem_emit_a825.h/.cpp` 扩至 224+700 行（tile render begin/sysmem begin、`CP_REG_TEST` cond load/store、LRZ NULL CRB 17 dword、LRZ 禁用 CNTL、`tile_select_ex` hw 73 / no-hw 68、`tile_draw_end` hw 4 / no-hw 2、`tile_store_begin` 2、`tile_end` 3、`tile_render_end` 13）、`pm4_a825_gmem_tile_test.cpp`（2,383 行，内嵌 1,765 行 golden，7 用例 16 小节 / 3,528 项逐 dword + 结构不变量/负例/分段）、14/14 变异被杀；证据 `evidence/T2-gmem-tile/`。**T2 第五步（上）**：`blit_emit_a825.h/.cpp`（125+220 行，`blit_setup` 6 / `clear_color` 5 / `scissor` 3 / `blit_dst` 13·9·11 / `group_end` 2 dword）、`vsc_state_emit_a825.h/.cpp`（130+209 行，save 4 / sync 2 / thread 2 / bv_done 4 / count_op 2 / pseudo 10 / restore 5 / skip_ib2 2 dword、组合 handoff hw 31 / no-hw 13）、`pm4_a825_blit_vsc_test.cpp`（947 行，内嵌 122 行 golden，23 用例 / 363 项逐 dword + 169 项负向/不变量/容量/切段）、25/25 变异被杀；证据 `evidence/T2-resolve-vsc/`。**T2 第五步（下）**：`sysmem_emit_a825.h/.cpp`（162+416 行，msaa 13 / update_msaa 13 / render_cntl 0 / sysmem bin-size 33 / ccu 29·33·0·6 / sysmem_render_begin 95·99·66·72 / render_end 13 / resolve_begin 5·7 / unresolve_begin 5 / unresolve_end 5·9 dword）、`pm4_a825_sysmem_msaa_test.cpp`（947 行，内嵌 129 行 golden，26 用例 / 741 项逐 dword + 178 项负向/不变量/容量/切段）、27/27 变异被杀；证据 `evidence/T2-sysmem-msaa/`。**T2 第六步**：`resolve_sysmem_emit_a825.h/.cpp`（213+569 行，setup 10 / coords 3·5 / src color·depth 10 · stencil 6 / dst color·depth 9 · stencil 5 / run 2 / resolve 组合 39·31·60·68 dword）、`pm4_a825_resolve_sysmem_test.cpp`（1,180 行，内嵌 128 行 golden，15 用例 / 844 项逐 dword + 143 项负向/不变量/容量/切段）、24/24 变异被杀；`vsc_state_emit_a825.h/.cpp` 扩至 206+339 行（`set_pred_bit` 4 / `lrz_after_bv` 5 / `lrz_before_tiles` 4·8 / `thread_br_patchpoint` 2 / `tile_render_begin_vsc` 40·44·17·21·6·10 dword）、`pm4_a825_vsc_pred_test.cpp`（599 行，内嵌 54 行 golden，14 用例 / 246 项逐 dword + 101 项负向/不变量/容量/切段）、18/18 变异被杀；证据 `evidence/T2-resolve-sysmem/`、`evidence/T2-vsc-pred/`。**T2 第七步**：`store_load_pred_emit_a825.h/.cpp`（153+164 行，`set_pred_mask` 4 / `cond_exec_pred`·`load_store`·`fast_store`·`no_fast_store` 3+body / `gmem_store_pred_envelope` 14·11·8·5 / `gmem_load_pred_envelope` 9·6 dword，body 由调用方给并按 dword delta 校验）、`pm4_a825_store_load_pred_test.cpp`（647 行，内嵌 40 行 golden，13 用例 / 153 项逐 dword + 93 项负向/不变量/容量/切段）、`tools/mutate_store_load_pred.py`（20 个定点变异 20/20 被杀）；**T2 第八步**：`ib_validate_a825.h/.cpp`（63+110 行，`ib_type4_header`/`ib_type7_header` 编码 + 奇校验位自算 + 三个拒绝域、`ib_validate` 5 值状态 / 两遍纪律 / `bad_word` 精确定位 / 拒绝不写输出 / 输入不可变、减法形式截断检查）、`pm4_a825_ib_validate_test.cpp`（296 项断言，含直接解析 Mesa golden 片段 `70b98003 …`/`70c70002 …` 与自产信封互验）、`tools/mutate_ib_validate.py`（16/16 被杀，变异过程中补出 `bad_word` 断言的测试漏洞）、`tools/crosscheck_a8xx_regs.py`（对撞 Snapintosh `AdrenoA8xxRegs.h`：378 寄存器 + 266 字段 0 冲突、68 个自用 token 全解析）、`reference/{yupei-adreno825-metal-build,snapintosh-adreno-a8xx-regs}/`（MIT，附 NOTICE）、**T2 第九步**：`resource_list_emit_a825.h/.cpp`（`CP_RESOURCE_LIST` = opcode 24，1 BV / 0 BV+1 BR 两形态各 4 payload + 计数词/值词分工、`ENCODING` 62..63、`BR_0_OVERFLOW` bit31 / `ONCHIP_ADDR` 24..26；`emit_a825_lrz_cb_begin` 三连包 5/10/15 dword；拒绝矩阵 9 条且拒绝零写入）、`pm4_a825_resource_list_test.cpp`（132 项断言，含 5 个 Mesa golden 用例与 `ib_validate` 互验）、`tools/mutate_resource_list.py`（18/18 被杀）；oracle `evidence/T2-resource-list/resource_list_oracle.cpp` 跑 Mesa 真实字段宏与 `pm4_pkt7_hdr`；**T2 第十步**：`ib_patchpoint_a825.h/.cpp`（`IbWriter::patch_u32` + `A825ControlPointLog`：值词 / `PacketHeader` / Va64 三形状，`add_cb_barrier_info` 的 pop 语义，`resolve` 倒序状态机；`emit_a825_thread_br_patchpoint` 2 dword、`emit_a825_patchable_start/end` 的 `CP_NOP` 包头开关）、`pm4_a825_patchpoint_test.cpp`（205 项断言）、`tools/mutate_patchpoint.py`（21/21 被杀）；oracle `evidence/T2-patchpoint/patchpoint_oracle.cpp`；证据 `evidence/T2-patchpoint/`、`evidence/T2-resource-list/`。**T2 第十一步**：`sync_emit_a825.h/.cpp`（6 入口 + 4 长度常量：`wait_reg_mem` 7 dword 双 poll 形态 / `wait_onchip_ts` 4 / `write_onchip_ts` 3 / `modify_timestamp` 2 / `wait_reg_mem_reloc` 占位 + Va64 控制点）、`ib_patchpoint_a825` 续扩（`A825QueueResolveItem`/`A825QueueResolveReport`/`resolve_queue` 跨 cmdbuf 倒序 + `SIMULTANEOUS_USE` 断链 + `entry_enable_cb` 继承）、`pm4_a825_sync_test.cpp`（235 项断言，含 27 dword LRZ BV 前置块与 4 个队列用例）、`tools/mutate_sync.py`（28/28 被杀）；oracle `evidence/T2-sync-wait/sync_oracle.cpp`；证据 `evidence/T2-sync-wait/`。**T2 第十二步**：`lrz_emit_a825.h/.cpp`（9 入口 + 8 长度常量：buffer 17 / CNTL 4 / view 2 / event 2 / depth_clear 2 / clear+flush 4 / disable 10 / tiling_begin 27）、`pm4_a825_lrz_test.cpp`（173 项断言）、`tools/mutate_lrz.py`（31/31 被杀，cpp + header 副本同时可变异）；oracle `evidence/T2-lrz/lrz_oracle.cpp`；证据 `evidence/T2-lrz/` |
| **S6 iOS26 前端/后端对接** | 🟡 走 K90 路线 + `AnnibaleTransport` 未实现 | 真机使用 K90 `annibalemetal.m`（`_MTLDevice` + `initWithAcceleratorPort:` + AnnibaleGPU MSM-shaped）+ `bsd/dev/adreno8`，不是 S3–S5 原生链；`rust/backend-xnu-adreno/src/annibale.rs`（157 行）仅 ABI 映射表 |
| **S7 系统级验收** | 🟡 部分 | `diag45a`/`diag50`/`diag56`：`BKDisplayRenderOverlayAppleLogo` 清理、`[TouchEvents]`、桌面显示、Preferences/Maps 等 App 提交与 `FENCE-DONE`；面板真值已取全（见 `S7-panel-gop-truth.md`）；但 120 Hz/LHBM/GOP 未对接，无帧率/温度留证，应用切换/白片/锁竞争未闭环 |

### 1.2 上机真机台账（关键 diag）

| 轮次 | 结果 | 关键实证 |
|---|---|---|
| `diag17`–`diag21` | 从首帧停止推进到 Metal 可用 | 16 KiB 内核页 / 4 KiB BO 对齐修复；`diag19`/`diag20-a` `wrc=0`；`diag20b`/`diag21` 暴露竞态链 `napSubmit fence=0 → ring full → RECOVER_ABORT hwsched_start` |
| `diag23` | USBCDC 控制通道 | SXNU1 `STATUS`/`SHELL`/`REBOOT`；`tools/sxnu_control.py` |
| `diag26` | SMMU 竞态单跑 PASS | 偶发 `fsr=0x8` 未归因，未改 TLB 策略 |
| **`diag35` / `diag36g`** | **PASS（GPU 零地址解映射修复）** | `BO_FAIL=0`、`wrc=0` 83/77、`didFinishFirstBoot=1`；根因 `AnnibaleGPUMemory.inc reap()` 对 `address=0` 无条件解映射 + `adreno8_bo.c` 缺 `if (address == 0) return true;`；补丁 `patches/0036-*.patch` |
| `diag36/a–e` | 0 字节 | 已排除 cmdline 长度/打包；归因各驱动开关，非 GPU fault |
| `diag42a` | cmdline NUL 修复基线 | `loader payload_text()` 要求 cmdline 内含 NUL；`source/tools/repack_boot.py` |
| `diag45b`–`diag48` | HFI/BO 生命周期取证 | Android gen8.6.0 HFI 队列与 XNU bit 级同构；诊断内核只读快照 + 128 项 BO 事件 ring；diag47 真机未复现 P3，HFI 启动 9 条全 ACK |
| **`diag49` → `diag50`** | **SMMU 权限故障根因与修复 PASS** | `adreno8_smmu.c:1228` `~SMMU_GRANULE_MASK` 32 位提升导致 64 位 VA 高位截断；改 `~(uint64_t)SMMU_GRANULE_MASK` + release guard PTE 后 `adreno8_space_publish_range`；diag50 真机 `smmu_fault=0`、`A8-SNAP=0`、`[NM-V2]` 1039 条、`FENCE-DONE` 78 条、Preferences `responds=1`；日志 `evidence/W03/GPU/diag50-20261229.log` |
| **`diag55` → `diag56`** | **`IB unmapped` 根因与修复 PASS** | `adreno8_bo_mapped()` 误用页对齐 `bo_range()` 检查非 4 KiB 偏移 IB；改逐真实触及页检查 + `IB unaligned start ... ok` 诊断；diag56 真机 8 次非对齐 IB 被接受、`context_fail=0`、`GPU_REPORT=0`、`Failed to allocate MTLTexture=0`；Maps `rp=1206x2622` `FENCE-DONE ms=5.62`；日志在仓库外 `$K/out/logs/diag56-20261229.log`，结论 `evidence/W03/GPU/P3-diag56-ib-unaligned-fix-20261229.md` |

> 上述内核改动以 `patches/9901-onyx-gpu-diag46-56-uncommitted.patch` 与 `source/kernel-gpu/` 当前源码快照完整收录；其中 diag50/diag56 修复**尚未提交到内核 git 仓库**，本归档是它们第一次完整进入版本控制。

### 1.3 真值采集

- `P-GAP-825-寄存器真值报告.md`：Android KGSL UAPI 读回（GMEM、UBWC、HIGHEST_BANK_BIT、MIN_ACCESS_LENGTH 等）；`evidence/W1/GPU/kgsl-properties.txt`、`kgsl_probe.S`、`freedreno_devices.py`。
- `S7-panel-gop-truth.md`：面板 `o10u_42_02_0a_dsc_vid`、1280×2772、htotal 1370/vtotal 2848、pclk 468.2112 MHz、DSR clock `0x42385cb0`、DSC 640×12 bpp8 bpc10、stride 5120、UBWC swizzle 6、11 档频点 264–1150 MHz。
- `android-fw-msm_kgsl-gen860-truth-20261229.md`：官方 vendor_boot DTB 与 live DTB 逐行一致、`adreno_gpu_core_gen8_6_0` 字段复核、HFI feature ID 表与 XNU boot 序列差异。

---

## 2. 未做到 / 只做到一半（诚实边界）

| 项 | 当前状态 | 影响 |
|---|---|---|
| **Mesa gen8 IR3 静态库与编译链** | 🟢 **T1 主机完成、真机未验收** | `patches/t1/0001` 把 AIR 前端 + `--chip-id` 合入 Mesa `85fda3b`（FD825）；主机 `libair.a` 301 KB / `libfreedreno_ir3.a` 1.1 MB；A825 真实 AIR 编出 117/516 指令；`air_run` 像素回读与 iOS 侧未做 |
| **`cpp/pm4-a825` 全量发射器** | 🟡 sysmem A2D clear（39 dword）+ IBWriter + 真值壳 + T2 描述符/UBWC5 布局/GMEM planner + binning/bin-size/tile-select + tile begin/end/cond load-store/tile_render_end + resolve/store blit 载荷 + VSC state 交接 + sysmem 3D 直接渲染框架 + MSAA 状态 + resolve_sysmem CP_BLIT（2D A2D）+ VSC 交接续（谓词 / `lrz_after_bv` / `lrz_before_tiles` / 非 binning 线程补丁点）发射（主机对拍） | 缺 LRZ 启用路径（非 NULL 图）、并发 binning 握手、store/load 谓词体、r3d_ops 着色器 unresolve、blit 2D/3D 慢路径（`RB_CLEAR_TARGET` 切换 / 3D blit CS）、MRT/描述符→PM4 状态发射、间接绘制 / per-tile state，无法替代 `cpp/pm4-a740` |
| **A825 描述符与 UBWC5 布局** | 🟢 主机对拍完成（T2 第一步） | `descriptors_a825` 26 tex + 5 buf + 8 sampler golden 逐比特一致；`ubwc_a825` 58 个 FD825 `fdl6_layout_image` 用例 2461 项一致 + 120 项格式表；未上机、无 cffdump；FD825 GMEM usable 已按 `fd6_calc_gmem_cache_offsets` 同步为 `0xF0000`（T2 第二步，C++/Rust/测试三处一致） |
| **A825 GMEM tile / VSC binning planner** | 🟢 主机对拍完成（T2 第二步） | `gmem_a825` 33 个 render pass golden 31,943 项一致（2 layout × 6 divisor × 32 pipe 全字段 + `~0`/1×1 不可行路径 + 共享分配 + D32S8 独立 stencil 分配 + layers 移位）；变异测试去掉 block 掩码即 `FAIL`；只规划不发 PM4、oracle 为算法转写而非链接 Turnip、FDM 未建模（`T2-gmem-planner-20261230.md` §4） |
| **A825 GMEM binning / bin-size / tile-select PM4 发射** | 🟢 主机对拍完成（T2 第三步，只发结构化序列不含 draw/clear/resolve） | `gmem_emit_a825` 对 7 个 FD825 用例（15/20/28/29/32 pipes、缩放 pitch、200 tile、nohw 单 tile）114 份完整 tile dump 逐 dword 一致（12,095 项检查），7/7 变异被杀；oracle 为 `tu_cmd_buffer.cc` A8XX 转写而非链接 Turnip；FDM、`tu6_emit_cond_for_load_stores`、tile begin/end 余项、resolve/store、`sysmem_3d` 未做；未上机、无 cffdump（`T2-gmem-emit-20261230.md` §4） |
| **A825 tile begin/end · cond load/store · tile_render_end PM4 发射** | 🟢 主机对拍完成（T2 第四步，无 resolve/store blit、无 LRZ 启用路径、无 VSC state 交接） | `gmem_emit_a825` 对同一批 7 用例 16 小节逐 dword 一致（3,528 项检查），14/14 变异被杀，T2.3 golden 逐字节未变；oracle 为 `tu_cmd_buffer.cc`/`tu_lrz.cc` A8XX 转写而非链接 Turnip；resolve/store blit、renderpass begin VSC state 交接、LRZ 非 NULL 路径、`CP_SKIP_IB2_*`、FDM、`sysmem_3d` 未做；未上机、无 cffdump（`T2-gmem-tile-20261231.md` §4） |
| **A825 resolve/store blit 载荷 · VSC state 交接 PM4 发射** | 🟢 主机对拍完成（T2 第五步（上），无 2D/3D 慢路径、无谓词、无 LRZ 图与并发 binning 握手） | `blit_emit_a825` + `vsc_state_emit_a825` 对 6 个 blit 用例（每例 5 小节）+ 15 单元 + 2 组合共 23 用例 363 项逐 dword 一致，169 项负向/不变量/容量/切段检查，25/25 变异被杀；oracle 为 `tu_clear_blit.cc`/`tu_image.cc`/`tu_cmd_buffer.cc` A8XX 转写而非链接 Turnip；blit 慢路径、`CP_COND_REG_EXEC` 谓词、`tu_lrz_after_bv`/`tu_lrz_before_tiles`、并发 binning 握手、`sysmem_3d`、MSAA/MRT 未做；未上机、无 cffdump（`T2-resolve-vsc-20261231.md` §4） |
| **A825 sysmem 3D 直接渲染框架 · MSAA 状态 PM4 发射** | 🟢 主机对拍完成（T2 第五步（下），无 FDM/autotune、无 LRZ 启用路径、无 `resolve_sysmem` 2D copy、无 MRT/描述符状态） | `sysmem_emit_a825` 对 26 个用例 741 项逐 dword 一致（MSAA 13 dword ×8、空 render_cntl、sysmem bin size 33、CCU 29/33/0/6、render begin 95/99/66/72、render end 13、resolve/unresolve 5/7/5/5/9、begin‖end 108），178 项负向/不变量/容量/切段检查，27/27 变异被杀；oracle 为 `tu_cmd_buffer.cc`/`tu_lrz.cc` A8XX 转写并链接 `fd_dev_info_raw`/`fd6_calc_gmem_cache_offsets`；仍未上机、无 cffdump（`T2-sysmem-msaa-20261231.md` §4） |
| **A825 resolve_sysmem CP_BLIT 载荷 · VSC 交接续 PM4 发射** | 🟢 主机对拍完成（T2 第六步；仅 r2d_ops 2D A2D，无 r3d_ops、无 LRZ 启用路径、无并发 binning 握手） | `resolve_sysmem_emit_a825` 对 15 用例 844 项逐 dword 一致（setup 10、coords 3·5、src 10·10·6、dst 9·9·5、run 2、resolve 39·31·60·68），143 项负向/不变量/容量/切段，24/24 变异被杀；`vsc_state_emit_a825` 续对 14 用例 246 项逐 dword 一致（`set_pred_bit` 4、`lrz_after_bv` 5、`lrz_before_tiles` 4·8、`thread_br_patchpoint` 2、`tile_render_begin_vsc` 40·44·17·21·6·10），101 项负向/不变量/容量/切段，18/18 变异被杀；oracle 转写 + 链接 `fd6_format_table`/`libmesa_util`；未上机、无 cffdump（`T2-resolve-sysmem-20261231.md` §4） |
| **`MACROTILE_MODE` 真值** | ❌ DT / KGSL 均无对应字段，现按 diag18 固定 1 | 未逐寄存器对照 Mesa a8xx 定义复核，**不猜改** |
| **`rust/backend-xnu-adreno` 的 `AnnibaleTransport`** | ❌ 未实现（只有 `annibale.rs` 157 行 ABI 映射表） | NativeMetal V2 无法直接连 AnnibaleGPU user client |
| **S7 120 Hz / GOP / LHBM 对接** | 🟡 常量真值已入库 `pm4_a825_hw.h`（未提交部分），未接 XNU 显示路径 | 未建立 120 Hz 帧率/撕裂/延迟基线 |
| **120 Hz 三档性能验收** | ❌ 未做 | 无 onyx 自身 FPS / p99 / GPU ms / 温度留证，无 A/B/C 档结论 |
| **持久化启动** | 🟡 另有 v7 双系统记录（`onyx-ios26/docs/progress/2026-12-30-persistent-dualboot-v7-and-peripheral-status.md`），但**不等于原生栈持久启动** | 所有 GPU 真机验证仍是 RAM-only `fastboot boot`，断电回 Android |
| **第三方 App 全量可用性** | 🟡 Preferences/Maps/TrollStore/Photos/FaceTime/MobileCal 有提交与 `FENCE-DONE`；Settings 主页面 1206×2622 提交未观察到，P3 白片/点设置卡住仍属未闭环 | 不能称「日常可用」 |
| **`cffdump` 交叉校验** | ❌ 未做 | S5 39 dword 发射序列仅主机包解码与寄存器真值比对，未做 Mesa 反汇编等价校验 |
| **偶发 SMMU / `NO_RANGE reserve` / 日志停滞** | 🟡 diag26 单跑 PASS 未归因；diag56 有 104 次 `bo map refused (2)`；diag50 t≈110 s 日志停止增长 | 稳定性Remaining风险 |
| **上游 PR 回灌** | ❌ 无 | 与成功项目 `zus12873` / `breezeczz` 的 8+ PR 上游闭环形成明显差距 |

---

## 3. 还缺哪些（按阻塞优先级，可直接作为待办清单）

### P0 — 原生化硬阻塞（不做则 S3–S6 全部无法推进）
1. **可编 gen8 IR3 的 Mesa 构建树**：以 Mesa 26.2.5 `src/freedreno/ir3` gen8 后端替代 pin `85fda3b36405`，静态编译 `libnir.a` / `libir3.a` / `libfreedreno_ir3.a`；参考 `chashaochang/NativeMetal-Adreno830/patches/Mesa.patch` 的 22 文件清单（特别是 `ir3_a6xx.c`、`ir3_nir.c`、`ir3_ra.c`、`ir3_sched.c`、`ir3_preamble.c`、`freedreno_devices.py`），但所有 A825 设备参数必须取本机真值，不抄 A830/A840。
2. **`cpp/air-to-nir/src/ir3_pipeline.cpp` 参数化**：把 `ir3_shader_get_variant(0x43050a01)` 换成按 `NM_AIR_CHIP_ADRENO_825 → 0x44030000` 分派；保留 `HAVE_FUNC_ATTRIBUTE_PACKED=1` ABI 断言与 Format-v3 原子磁盘缓存；先跑 `run_air_tests.py` 全通。
3. **`MACROTILE_MODE` 逐寄存器复核**：从 Android `msm_kgsl.ko` / Mesa `a8xx_825` / live MMIO 找到确定来源后才写常量，否则保持未定义。

### P1 — A825 原生 PM4 与规划层闭环
4. **`cpp/pm4-a825` 补齐**：GMEM binning / tile begin-end / resolve-store fast path / VSC 交接与谓词 / sysmem 3D 框架 / MSAA 6 对状态 / resolve_sysmem 2D CP_BLIT 已发射；仍缺 LRZ 启用路径（非 NULL 图）、并发 binning 握手、store/load 谓词体、r3d_ops 着色器 unresolve、blit 慢路径与 `RB_CLEAR_TARGET` 切换、多 MRT 与描述符→PM4 状态发射、间接绘制、per-tile state；用 `cffdump` 与主机测试双向校验。
5. **`rust/metal-plan` 移除 740/750 旧分支硬编码**，所有页长/对齐一律 PAGE_SIZE / `NM_A825_*`。
6. **`verify_rust_cpp_e2e.py` + `cargo test --workspace` + `run_cpp_tests.py` 五件套全 PASS**（当前只有部分通过）。

### P2 — 前端与内核 ABI 对接
7. **实现 `AnnibaleTransport`（21 方法）**：把 `backend-xnu-adreno` 的 `NativeAdrenoABI v2` / `Method 21 SubmitManifestFlex` 映射到已真机验证的 AnnibaleGPU user client；或反过来评估内核侧 ABI 等价替换（仅在寄存器/GMU/HFI/SMMU 全对齐后，且保留 `diag35`/`diag50`/`diag56` 零容忍门禁）。
8. **120 Hz GOP/扫描输出对接**：把 `pm4_a825_hw.h` 中已取真值的 htotal/vtotal/pclk/DSC/stride 接到 XNU 显示路径与 `GopFramebuffer` 语义；核对 UBWC5 swizzle 6 伴随面生命周期（对标 `breezeczz` 的 UBWC4 companion publisher 保护思路，参数按 UBWC5 重取）。

### P3 — 系统级验收与工程化
9. **独立 `NativeAdrenoMetalV2.bundle` 构建与部署链**：参照 `TongHuaQWQ` 解耦 workflow（bundle 与内核分别构建、CDHash/trust-registry 管理、可回退），替换目前 `tools/build-nativemetal.sh` 依赖的 `build-stage2-ios26-arm64e.sh`（本机**不存在**该脚本，见下）。
10. **统一帧诊断时间线**：USBCDC 上落 `gpu-trace` / `gpu-perf` 等价事件，建立 onyx 1280×2772@120 Hz 基线后再谈 A/B/C 三档门槛。
11. **稳定性收尾**：`NO_RANGE reserve` / `bo map refused (2)`、偶发 SMMU `fsr=0x8`、diag50 t≈110 s 日志停滞、Settings 主页面提交缺失。

### P4 — 合规与上游化
12. 严格不提交 Apple IPSW / 厂商固件 / 签名 blob（本仓已剔除 408 个厂商二进制并留 SHA-256 索引）；原生 A825 改动稳定后按 `zus12873` 模式拆 PR 回灌上游。

---

## 4. 关于 `tools/build-nativemetal.sh` 的重要说明

`source/tools/build-nativemetal.sh` 来自 `onyx-ios26`，其第 14 行要求源树内含 `build-stage2-ios26-arm64e.sh` 并产出 `build-onyx-a825-ios26-arm64e/NativeAdrenoMetalV2.dylib`。**本机全盘未找到 `build-stage2-ios26-arm64e.sh` 或任何 `NativeAdrenoMetalV2.dylib` 构建产物**。因此：
- 本仓库提供的是**完整源码 + 测试与配置**，不是「一条命令即可复现 bundle」的交付；
- 真机 `[NM-V2 pid=...]` 日志来自此前已部署到设备侧的运行态二进制，其干净重建路径需要按 P3-9 补齐（可复用 `chashaochang/NativeMetal-Adreno830/tools/build_gpu_clean.sh` 的 Linux `arm64e` 交叉模板 + Apple iPhoneOS SDK + Mesa gen8 静态库 + Rust `arm64e` target）。

---

## 5. 不可直接照搬的项（证据裁决）

| 项 | 裁决 |
|---|---|
| A740 / A830 / A840 的 PM4、GMEM、UBWC 版本与描述符 | ❌ 不可抄；A825 = GMEM `0x260000` / 4 CCU / 2 slice / UBWC 5 / swizzle 6 |
| `sheng` 3048×2032@120 Hz 的 FPS 门槛 | ❌ 不可照搬；onyx 为 1280×2772@120 Hz，需自建基线 |
| `Firef1yfly/UniXNU-onyx` 的 GPU 实现 | ❌ 无 GPU 跑通记录，仅借 `text_offset=0` 板级事实 |
| `insen01/yupei-adreno825-metal-build` 的 `turnip-a825-yupei.patch` | ⚠️ 同 GPU 但走 `metal2vulkan`+Turnip，是上游明标弃用路径，仅作固件/板级交叉参考 |
| K90 `ANNIBALE_DUAL_CLUSTER` / SCMI / GEMNOC | ❌ onyx CPU 拓扑不同（EPSS 2+3+2+1），不可用 |
| 任何无来源的 TLMM/PMIC/GPIO 写入 | ❌ 禁止；B3 `addr_w 0xb4` NACK 仍待供电轨与波形实测 |

---

详见 [`GAP-ANALYSIS.md`](GAP-ANALYSIS.md)、[`TRUTH.md`](TRUTH.md)、[`BENCHMARKS.md`](BENCHMARKS.md)、[`FILE-INDEX.md`](FILE-INDEX.md)。
