# 上游 `UniXNU/NativeMetal` 全部 PR + 最新分支审计（2026-12-31）

对象：`https://github.com/UniXNU/NativeMetal`（BSD-2-Clause-Patent，本仓 `source/nativemetal-825` 的父项目）。
本文回答一个问题：**这 154 个 PR 与作者最近直接推的分支里，哪些东西我们 A825 / onyx 线现在就该拿、哪些只能借机制、哪些不能碰。**

采集方式（可复核）：`git ls-remote` 取全部 ref（28 分支 + 154 个 PR head），`git clone --filter=blob:none`
取历史、`--depth 1` 取 main 内容做逐文件对撞，PR 元信息走 REST `pulls?state=all`。**未使用任何推测**；
每个结论都指向本机可复查的 commit/文件。

- 上游 `main` tip：`2ff51c4`（2026-12-30，merge #155）
- 近 30 天合并节奏：`#138 #140 #144 #145 #153 #155` 等仍在动，`pm4-a740` 与 `objc` 是主战场
- 本仓 vendored 树与 main 的差异：**15 个文件不同**（其中 2 个是我们落后）+ 我们独有的
  `cpp/pm4-a825`、`a8xx_{descriptors,enums}.xml.h`、`tools/mutate_*.py`、`rust/backend-xnu-adreno/src/annibale.rs`

---

## 1. 一句话结论

**A 档（现在就动）6 项**：`#155` / `#153`（我们 vendored 的 `emitter.cpp`+`ib_writer.cpp` 停在它们之前）、
`#33`（`SP_UPDATE_CNTL(.fs_state)` 会**丢弃**排队中的 `SB6_FS_TEX`，这条直接改我们 T2.12 的发射顺序）、
`#154`（Mesa pin 与我们**完全相同**的 ir3 补丁）、`#141` / `#99`（A8XX/A840 的**第二实现**，用来交叉校验
`pm4-a825`，而不是照抄）。

**B 档（借机制、重算真值）**：`#142` GMEM clear UBWC 默认、`#147` TILE6_3 mip / iOS Shared RT UBWC、
`#148` A732 的 tile-end WFI / empty-tile skip / early_preamble / 8×1M LRZ、`#152` AirMemCache LRU、
`#149` plan O(1) hoist、`#157` graphics 常量文件分区。

**C 档（负向知识，别踩）**：`#126`（**不要发明墙钟超时**，用指令数上限+慢启动阈值）、`#125→#127`
（不要 CPU 侧 YCbCr→BGRA 影子转换，走 GPU CSC）、PR69 里被明确排除的 `767abf6`
（`__ARM_RANGE_TLBI__` / `CTR_EL0.DIC/IDC` / `inject.conf` 里的 `#` 注释 → SpringBoard spinner 卡死）。

**最新作者上传（未开 PR）**：`rpone` 的 `night/*` 共 20 条、最新 `night/{surface-keep,integration,tile-debug}`
推于**今天（12-31）**，主题是 YCbCr/planar/packed 格式与 tile 调试 —— 是我们的 iOS 照片/相机显示方向，
但**在研、无 PR、无描述，只能当线索不能当结论**。

---

## 2. 全量清单（154 条，含自动分档）

分档规则（机械可复核）：标题命中 `a8xx|a830|a840|gen-8|iceland|sm8750|sm8850|adreno 8` → **A**；
命中 `pm4|air-to-nir|ir3|objc|cache|plan|vsc|ubwc|gmem|lrz|ycbcr|sampler|sync|barrier` → **B**；其余 **C**。
A 档只是"同代/同层"，是否真能用见 §3 逐项裁决。

| PR | 状态 | 作者 | 标题 | 自动档 |
|---|---|---|---|---|
| #164 | OPEN | wf1nder | Fixes found while porting to Adreno 690 | C |
| #163 | OPEN | InSnh-Gd | perf(air-to-nir): propagate struct alignment, vectorize 4B-aligned memset, and simplify fast_pow/atan2 | B |
| #162 | OPEN | InSnh-Gd | air-to-nir: fix bitcode alignment UB, frontend correctness issues, and missing MSL intrinsics | B |
| #160 | OPEN | DinnerABC | fix(air-to-nir): guard nullable atomics and lower private RMW and compare-exchange | B |
| #159 | OPEN | DinnerABC | feat(air-to-nir): lower clamped and unclamped fragment texture LOD queries | B |
| #158 | OPEN | DinnerABC | fix(objc): propagate sampler descriptor LOD bias to Adreno states | B |
| #157 | OPEN | zus12873 | fix(air-to-nir): partition graphics constant file on ir3_nosalu compilers | B |
| #156 | OPEN | breezeczz | feat(v2): support Apple packed 10-bit YCbCr ('p420'/'pf20') and extended YCbCr MTLPixelFormats | B |
| #155 | MERGED | zus12873 | fix(pm4-a740): restore texture and SYSMEM clear coherency on A740 | B |
| #154 | OPEN | ye3912 | perf(ir3,cache): generic Mesa 85fda ir3 patch & async no-fsync disk cache | B |
| #153 | MERGED | zus12873 | fix(a740): order serial buffer writes and overlapping GMEM framebuffer fetches | B |
| #152 | OPEN | Kerfand | perf(objc): add bounded in-memory NMV2AirMemCache (IR3 LRU) for sandboxed processes | B |
| #149 | OPEN | Kerfand | perf(metal-plan): O(1) pass hoist first-slot table and narrow Clean-state cache maintenance | B |
| #148 | OPEN | TongHuaQWQ | erf(a732): Adreno 732 (0x43030b00) HW-VSC (8 MiB), Binning VS, Empty-Tile Skip, Per-Draw SDS & Bpp-aware CCU | B |
| #147 | OPEN | Kerfand | perf(objc): enable TILE6_3 mipmaps, Shared SR tiling, and iOS Shared RT UBWC on Adreno 740 | B |
| #146 | OPEN | 7HE-W0R1D | fix(objc): copy unaligned sub-rects between private linear textures | B |
| #145 | MERGED | breezeczz | fix(v2): protect live UBWC4/XR10 companion publishers & guard linear anchor hotpath | B |
| #144 | MERGED | breezeczz | feat(v2,pm4,air,metal-plan): macOS YCbCr/XR10/UBWC fixes and A750 performance optimizations | B |
| #143 | OPEN | Chengdong-Yu | feat(v2): add opt-in env overrides for owned BO pool limits | C |
| #142 | OPEN | Kerfand | perf(pm4-a740): enable on-chip GMEM clear UBWC by default (env-overridable) | B |
| #141 | OPEN | zhangxucheng018 | adreno840: iceland/a840-main updates (PM4 emitter, IB writer, NativeAdrenoMetalV2) | A |
| #140 | MERGED | zus12873 | fix(v2): handle canceled display scanout waits and harden UBWC companion lifecycle | B |
| #139 | OPEN | Kerfand | fix(objc): advertise Apple4..7 and Metal3 to iOS WebKit.GPU/ANGLE/WebGPU | B |
| #138 | MERGED | Kerfand | perf(pm4-a740): promote VSC-eligible multi-draw tiled/UBWC passes to on-chip GMEM on Adreno 740 | B |
| #137 | MERGED | rponeawa | feat(ycbcr,air,cache): merge verified Turnip YCbCr CSC, iOS 27 shaders, UBWC4 unpair, and unified air-v3 + pso-v1 cache | B |
| #136 | CLOSED | ivkiwi | pm4-a740: defer the 512-word scratch reserve until the first draw-state group | B |
| #134 | CLOSED | Kerfand | perf(air-to-nir): route FMA-heavy Adreno 740/750 compute shaders to VALU (ir3_nosalu) | B |
| #131 | MERGED | rponeawa | revert: restore main to 349bfcf to isolate fuxi changes from UniXNU-sheng | C |
| #130 | CLOSED | rponeawa | fix(air): use nir_fmad and fmul+frcp in compile_ycbcr_csc_cs | B |
| #129 | MERGED | rponeawa | feat(ycbcr): pure-GPU Mesa Turnip-standard 2-plane YCbCr->BGRA8 CSC | B |
| #128 | MERGED | rponeawa | fix(objc): use com.apple.<progname>/com.apple.metalfe and per-euid /var/tmp cache on iOS | B |
| #127 | MERGED | rponeawa | fix(objc): revert CPU YCbCr->BGRA8 shadow conversion from #125 | B |
| #126 | MERGED | rponeawa | fix(air): revert invented wall-clock retry timeout from #124 | C |
| #125 | MERGED | rponeawa | fix(objc): convert bi-planar YCbCr IOSurfaces to BGRA8 via CSC shadow | B |
| #124 | MERGED | rponeawa | fix(air): bound speculative ir3 compile retries and skip no-op fallbacks | B |
| #123 | MERGED | rponeawa | fix(objc): reject bi-planar YCbCr IOSurface textures without CSC (#116) | B |
| #122 | OPEN | Weverses | fix(air): reject infeasible workgroup barriers without exiting the Metal client | B |
| #121 | OPEN | Weverses | fix(air): wrong code for arithmetic on simdgroup_matrix elements | C |
| #119 | OPEN | snwct | feat: add MTLBinaryArchive support for Adreno 740, 750, and 830 | C |
| #118 | OPEN | Tinnci | fix(objc): stop auto-committing in waitUntil* and guard post-seal addCompletedHandler: | B |
| #117 | OPEN | nwjq | fix(air-cache): retain completed macOS shader cache writes on fsync EPERM | B |
| #115 | MERGED | rponeawa | fix(air-cache): prefer bundle/tmp caches and skip F_FULLFSYNC on iOS | B |
| #114 | MERGED | rponeawa | fix(air-cache): stat existing dirs before mkdir to avoid iOS Seatbelt denials | B |
| #113 | MERGED | Jelly10086 | ci: run native-metal-macos only on manual workflow_dispatch | C |
| #112 | MERGED | Jelly10086 | fix(objc): remove unused nm_v2_scheduled_present_enabled helper | B |
| #111 | MERGED | rponeawa | feat(pacing): default-enable ca-triple-buffer unless ca-triple-buffer=0 | C |
| #110 | OPEN | daggeryu | fix(vertex): preserve floating input conversion for integer storage | C |
| #109 | MERGED | Jelly10086 | ci: add PR guard and Linux/macOS check workflow | C |
| #108 | OPEN | BapiGso | fix(air): give compute kernels 32-lane SIMD-groups, as MPS expects | C |
| #107 | CLOSED | snwct | feat: add MTLBinaryArchive support for Adreno 740, 750, and 830 | C |
| #106 | CLOSED | snwct | feat(a830): [1/5] NmGpuProfile decoupling, Mesa 6faf5977 pin, and Gen8 IR3 compiler support | A |
| #105 | CLOSED | snwct | fix(air-to-nir,pm4-a740,objc): set VFD FLOAT conversion for integer vertex formats bound to float/half VS inputs | B |
| #104 | CLOSED | snwct | feat(a830): add Adreno 830 (Gen8 / SM8750) backend, compiler, GMEM/UBWC 5.0, desktop support & Metal 3.0 atomic_float | A |
| #103 | CLOSED | snwct | feat(air-to-nir): lower Metal 3.0 32-bit atomic_float fadd/fmin/fmax to bitwise cmpxchg CAS loops | B |
| #102 | CLOSED | snwct | fix(compiler,xnu-adreno): sparse ir3_spill distances, large-shader compile budget, sandbox-safe cache fsync, and kIOReturnBusy submit retry | B |
| #100 | CLOSED | breezeczz | perf(compute,metal-plan): 256 MiB SSBO threshold, RO GlobalAddr ACCESS_CAN_REORDER & O(1) batch_builder lookups | B |
| #99 | OPEN | BapiGso | feat(a830): Adreno 830 chip id, gen-8 compiler gate, a8xx headers, chip-templated pm4 emitter (#93 2/9) | A |
| #98 | OPEN | BapiGso | fix(pm4,objc): accept BRANCHSTACK 64, lazy library prototypes keeping UBO spec metadata, drop unused wrapper (#93 1/9) | B |
| #97 | CLOSED | deanu | feat(a830): complete Adreno 830 (SM8750) port, A8XX PM4/UBWC/VSC/FBF & performance optimizations | A |
| #96 | MERGED | rponeawa | feat(compiler): enable Turnip/Metal-aligned parallel shader compilation | C |
| #95 | MERGED | breezeczz | NativeMetal: RW buffer coherence fix, A750 perf/LTO recovery, GPU A2D rotation & iOS/WindowServer fixes | C |
| #94 | CLOSED | xiexinhua2006 | Native Metal: support mip-level stores to multiple compute textures | C |
| #93 | CLOSED | BapiGso | feat(a830): Adreno 830 (SM8750) support: A8XX PM4 emitter, Sm8750Gpu direct transport, Linux RAM lab | A |
| #92 | OPEN | filipnavara | fix(pm4-a740): drop colour writes to attachments the render pass leaves nil | B |
| #91 | OPEN | TongHuaQWQ | feat(a732): add Qualcomm SM7675 Adreno 732 (0x43030b00) support & UBWC-UCHE/GMEM policy parity | B |
| #89 | OPEN | meqinxi-hub | fix(objc): avoid @try/@finally in NMV2ParallelRenderCommandEncoder under -fno-objc-exceptions | B |
| #88 | MERGED | rponeawa | fix(command-buffer): replace @try/@finally with RAII guard for -fno-objc-exceptions | B |
| #87 | MERGED | rponeawa | fix(command-buffer): preserve open pass on commit and synchronize active encoders | B |
| #86 | OPEN | zus12873 | fix(objc): copy _uboSpec*/_binningVariant* in function clone and align BC1-BC7 host test | B |
| #85 | MERGED | rponeawa | fix(ubwc): sync NM_A740_UBWC_UNCOMPRESSED_BYTE to 0x1F | B |
| #84 | MERGED | breezeczz | NativeMetal: PR #76/#78/#79/#82 fixes + A750/A740 performance & correctness improvements | C |
| #83 | OPEN | zus12873 | fix(a740,air,pm4,objc): defensive Tier-2 bindless, preamble ldg, sub-16x16 LRZ, atomic coherency, and argbuf CPU sync guards | B |
| #82 | MERGED | rponeawa | Enable SM8550 DPU 9.0 UBWC 4.0 scanout companion negotiation | B |
| #81 | MERGED | zus12873 | fix(a740,air,pm4,objc): >255B MTLB names, Metal 3 indirect argbuf, FP16 FTZ widening, VFX/Weather & Tier-2 correctness | B |
| #80 | MERGED | rponeawa | pm4-a740,objc: refresh GRAS_CL_ARRAY_SIZE on SYSMEM fast path and reuse _deviceState | B |
| #79 | MERGED | rponeawa | objc,rust: decouple WS async finish hook from ca-free-wakeup and raise WS pool caps | B |
| #78 | MERGED | rponeawa | feat: port AIR-to-NIR v6, PM4/Rust, and Objective-C frontend optimizations | B |
| #77 | MERGED | rponeawa | docs: make README concise and aligned with NativeMetal mainline | C |
| #76 | MERGED | rponeawa | feat(ios,a740): enable iOS/iPadOS 27 target, backboardd pacing, WFI tracking and arm64e PAC tool | C |
| #75 | MERGED | breezeczz | NativeMetal: 120Hz WindowServer RT commit offload, TILE6_3 small heap RTs, and heap alloc fast-path | C |
| #74 | MERGED | breezeczz | NativeMetal: Dual-chip A740/A750 perf opts, concurrent binning, unlocked submit, PRI 48R executor & lazy MTLHeap UBWC4 fix | B |
| #73 | MERGED | zus12873 | perf(a740,air,objc): A740 1x SYSMEM/barrier/VSC/LRZ perf, IOSurface aliasClass deadlock fix, and AIR VideoProcessing (stacked on #71) | B |
| #72 | MERGED | Jelly10086 | license: Adopt BSD-2-Clause-Patent matching UniXNU | C |
| #71 | MERGED | breezeczz | NativeMetal: FramePacing HUD, ETC2/ASTC/PVRTC1, GMEM+VSC LRZ, Turnip SYSMEM FastSync, NIR undef-phi fix & planner opts | B |
| #70 | MERGED | Jelly10086 | NativeMetal: coherent/WC IOSurface fast paths, inline GL commits, and HazardTracker/ObjC CPU optimizations (stacked on #69) | B |
| #69 | MERGED | breezeczz | NativeMetal: Adreno 750 optimizations, AIR-to-NIR & dynamic multi-slot threadgroup fixes | B |
| #68 | MERGED | Allenwdk | NativeMetal: implement low-overhead hardware occlusion queries | C |
| #67 | MERGED | Allenwdk | Add iPadOS OpenGL ES (AppleMetalGLRenderer) support | C |
| #66 | MERGED | Jelly10086 | NativeMetal: A740 R1–R16 stability, v25 shader pack, OpenGL-over-Metal bridge, and MC/desktop perf | C |
| #65 | MERGED | Allenwdk | feat(argbuf): implement Tier-2 MTLArgumentEncoder and AIR argument-buffer layout inspection | C |
| #64 | MERGED | zus12873 | feat(a740,air,objc): A740 & CP2077 fixes on 2077 (Tier-2 GlobalAddr, FP16 derivs, D/S blits, clone/lock fixes) | B |
| #63 | MERGED | zus12873 | feat(objc,tests,tools): macOS 27 ObjC++ runtime fixes, concurrency perf, host test harness, and nm-gpubench | B |
| #62 | MERGED | zus12873 | feat(pm4,plan,rust): macOS 27 desktop fixes (FS prefetch, BC1-BC7, 4:2:2, IB1 clean), perf, Method 21, and emit replay | B |
| #61 | MERGED | zus12873 | feat(air-to-nir): macOS 27 compiler fixes, indirect local array lowering, reflection C-ABI, and RO SSBO reorder | B |
| #60 | CLOSED | zus12873 | feat(backend): submit manifests through Adreno740 Method 21 when offered | C |
| #59 | CLOSED | zus12873 | perf(plan,ffi): keep op payloads in reusable plan arenas and pool command plans | B |
| #58 | CLOSED | zus12873 | perf(objc): run WindowServer submit and completion work on real-time threads | B |
| #57 | CLOSED | zus12873 | perf(objc): run async shader compiles at the caller's QoS | B |
| #56 | CLOSED | zus12873 | perf(objc): run AIR compiles under their own lock, not the device-state lock | B |
| #55 | CLOSED | zus12873 | perf(objc): range-check bytesNoCopy anchors before loading their weak owner | B |
| #54 | CLOSED | zus12873 | fix(objc): link Core Image filter functions in the driver (MTLCompiler request 5) | B |
| #53 | CLOSED | zus12873 | feat(air-to-nir,objc): report pipeline and function reflection | B |
| #52 | CLOSED | zus12873 | fix(objc): size graphics bindless slices to cover reflected slots | B |
| #51 | CLOSED | zus12873 | feat(objc): support shared texture handles | B |
| #50 | CLOSED | zus12873 | perf(objc): reuse a library's compiled specializations in memory | B |
| #49 | CLOSED | zus12873 | fix(objc): link functions from preloaded and compile-option libraries | B |
| #48 | CLOSED | zus12873 | fix(objc): collect MTLLinkedFunctions.groups and deduplicate linked functions | B |
| #47 | CLOSED | zus12873 | feat(objc): log driver refusals under org.unixnu.nativemetal, once per cause | B |
| #46 | CLOSED | zus12873 | fix(objc): answer the Metal selectors macOS 27 clients call unconditionally | B |
| #45 | CLOSED | zus12873 | test(objc): add a host ObjC++ runtime test harness on a mock FFI | B |
| #44 | CLOSED | zus12873 | perf(air-to-nir): let read-only buffer loads reorder so ir3 can preload them | B |
| #43 | CLOSED | zus12873 | fix(air-to-nir): support resource array arguments and keep texture pointer provenance | B |
| #42 | CLOSED | zus12873 | feat(air-to-nir): precompile FC-specialized variants from a manifest and log them opt-in | B |
| #41 | CLOSED | zus12873 | fix(air-to-nir): prune function-constant-dead blocks with SCCP before CFG lowering | B |
| #40 | CLOSED | zus12873 | fix(air-to-nir): resolve visible functions from sibling MTLB entries and mangled names | B |
| #39 | CLOSED | zus12873 | perf(pm4-a740): check IB capacity once per packet | B |
| #38 | CLOSED | zus12873 | perf(pm4-a740): index per-segment BO refs and pass-level BO sets | B |
| #37 | CLOSED | zus12873 | perf(pm4-a740): clip GMEM load/store to the scissor union and skip tiles outside it | B |
| #36 | CLOSED | zus12873 | perf(plan): render single-draw Load+Store passes in SYSMEM | B |
| #35 | CLOSED | zus12873 | perf(plan,pm4-a740): store unaligned 1x colour attachments with exact-rect CP_BLIT | B |
| #34 | CLOSED | zus12873 | feat(schema,plan,pm4): add B5G6R5, A1BGR5, ABGR4 and BGR5A1 pixel formats; pack RGB9E5 and SNORM16 clears | B |
| #33 | CLOSED | zus12873 | fix(pm4-a740): load SB6_FS_TEX after each framebuffer-fetch SP_UPDATE_CNTL | B |
| #32 | CLOSED | zus12873 | test(air-to-nir): expect a constant-null load to lower to zero | B |
| #31 | CLOSED | zus12873 | build(pm4-a740): allow building the emitter with -fno-exceptions | B |
| #30 | MERGED | breezeczz | AAA / Adreno 750 bringup: Metal Tier 2 bindless, BC1-BC7, Sysmem LRZ, forwarding hazard fix, and memory stability | B |
| #29 | CLOSED | zus12873 | feat(pm4,ffi,tools): report which check failed an emit, dump failing batches, and replay them on the host | B |
| #28 | CLOSED | zus12873 | feat(ffi,objc,tools): opt-in real GPU command-buffer timestamps and the nm-gpubench benchmark | B |
| #27 | CLOSED | zus12873 | fix(objc): reuse one IOSurfaceSharedEventListener per MTLSharedEventListener | B |
| #26 | CLOSED | zus12873 | fix(pm4-a740): sRGB-encode R8/RG8 sRGB GMEM clears and pack NaN clear components as 0 | B |
| #25 | CLOSED | zus12873 | fix(objc): reject unmapped pixel formats at texture creation | B |
| #24 | CLOSED | zus12873 | fix(objc): publish cached texture descriptors without a data race | B |
| #23 | CLOSED | zus12873 | fix(objc): re-bind vertex buffers when cull, winding or fill mode re-emits pipeline state | B |
| #22 | CLOSED | zus12873 | fix(objc): treat write declarations on GPU read-only resources as reads | B |
| #21 | CLOSED | zus12873 | fix(backend,objc): re-initialize recycled owned-pool textures like fresh BOs | B |
| #20 | CLOSED | zus12873 | fix(pm4-a740): accept stride*height array pitch on single-layer UBWC/tiled texture views | B |
| #19 | MERGED | breezeczz | Metal 3 / Cyberpunk 2077 enablement on Adreno 740/750 + heap hazard & desktop rendering fixes | C |
| #18 | MERGED | zus12873 | fix(objc,plan,ffi): pad owned linear RT height, add deferred store actions, and broaden cache fallback | B |
| #17 | MERGED | zus12873 | feat(air-to-nir,objc): support air.get_num_samples with per-sample-count specialization | B |
| #16 | MERGED | zus12873 | fix(pm4,objc): program VFD_DEST_CNTL writemask from shader input compmask | B |
| #15 | MERGED | zus12873 | fix(air-to-nir): route large constant buffers to SSBO, add fmedian3, and fix pointer tracking | B |
| #14 | MERGED | zus12873 | fix(pm4,plan): compute dynamic A740 guardband and align A8_UNORM A2D clear | B |
| #13 | MERGED | zus12873 | fix(pm4,plan,ffi): keep unpadded linear MSAA resolves in GMEM and report sysmem MSAA refusal reasons | B |
| #12 | MERGED | zus12873 | fix(pm4,plan): serialize overlapping primitives in passes that read their attachments | B |
| #11 | MERGED | breezeczz | feat: Adreno 750 (0x43051401) support, rendering fixes, and macOS desktop compatibility | C |
| #10 | MERGED | breezeczz | perf: reduce Metal frontend, bindless, and PM4 commit CPU overhead | B |
| #9 | MERGED | zus12873 | feat(objc): implement Metal 3 dynamic vertex attribute stride | B |
| #8 | MERGED | zus12873 | fix(objc): signal encoded events when a command buffer fails | B |
| #7 | MERGED | zus12873 | fix(objc): accept render pipelines with colour attachments and no fragment function | B |
| #6 | MERGED | zus12873 | feat(objc): support sub-rect copies between tiled/UBWC textures | B |
| #5 | MERGED | zus12873 | fix(objc): honour per-binding sampler LOD clamps and bias | B |
| #4 | MERGED | zus12873 | fix(objc): fill unaligned constant-buffer staging at commit, not at encode | B |
| #3 | MERGED | zus12873 | fix(objc): accept unaligned pointers and lengths in newBufferWithBytesNoCopy | B |
| #2 | MERGED | zus12873 | fix(objc): advertise framebuffer read and programmable blending | B |
| #1 | MERGED | zus12873 | fix(pm4,plan): disable 8-bpp single-plane UBWC on Adreno 740 | B |

---

## 3. A 档逐项裁决（含证据与动作）

### 3.1 `#155` MERGED — A740 纹理与 SYSMEM clear 相干性（**我们落后两个文件**）

- commit：`ec29141`（invalidate TPL1/UCHE on shader texture barriers）、`9cb2f08`（default A740 sysmem
  fast clear sync off）；改动 `cpp/pm4-a740/src/{emitter.cpp,ib_writer.cpp}`。
- 机制（两条，都有硬件症状背书）：① shader→shader 纹理屏障只发 `WFI`+`CP_CCHE_INVALIDATE`、
  跳过 `CACHE_CLEAN`+`CACHE_INVALIDATE7`，在 A740 上留下陈旧 TPL1/UCHE 行，WindowServer
  `BlurStateCompute → CASDFLayer` 花屏；② `NM_DIRTY_BLIT_CACHE` 下 fast clear 的
  `CCU_RESOLVE_CLEAN`/`CACHE_CLEAN`/`CACHE_INVALIDATE7` 导致 Chrome 顶栏文字雪花，A740 默认关、
  A750 保持不变、env 可回开。
- 我们实测状态：`diff` 我们的 `ib_writer.cpp` 对 main **只有这一处落后**（我们是变更前的
  `sDisableFastClearSync` 单一 env 判定，没有 `is_a750()` 默认差异）；`emitter.cpp` 同理。
  两文件 grep `a825|onyx` = **0**，无本地改动。
- **动作**：整文件同步到 main（吃 `#155`+`#153`），跑 `run_cpp_tests.py` 的 `pm4_a740_test` 门控。
  这不改我们的 `pm4-a825`，风险低、收益是上游已验证的相干性语义。

### 3.2 `#153` MERGED — 串行 dispatch 的 buffer 写序 + GMEM 内重叠 FB fetch 定序

- commit：`e162c42`（objc：跨 serial dispatch 给已声明 buffer 排序）、`1a15702`（pm4：GMEM draw 内重叠
  framebuffer fetch 定序）。
- 机制：新增 `may_overlap(record)` —— 用 `primitive/count/instances` 判定"这次 draw 是否可能产生 >1 图元"，
  **只有可能重叠时才发 inter-draw fetch barrier**（单实例全屏三角这类不发）；`fb_overlap` 进入 pass 分析。
- 我们状态：`emitter.cpp` 里**没有** `may_overlap`/`fb_overlap`（§6 的 diff 可见删除块）。A825 上同一
  attachment 被多个 draw 读时的 FB fetch 顺序，正是这类修法；顺带砍掉无谓 barrier。
- **动作**：同 3.1，一次同步两文件即可；A825 侧等 `pm4-a825` 有 FB fetch 路径时照此判定。

### 3.3 `#33` CLOSED — **`SP_UPDATE_CNTL(.fs_state)` 会丢弃排队中的 `SB6_FS_TEX`**

- commit：`8616728`（`cpp/pm4-a740/{emitter.cpp,gmem_a740.cpp,include/ib_writer.hpp,tests}`，+589/-40）。
- 机制（原文注释）："The `SP_UPDATE_CNTL(.fs_state = 1)` written by **every emitted pipeline bind drops a
  `CP_LOAD_STATE6_FRAG(SB6_FS_TEX)` queued before it**"，所以每次 framebuffer-fetch bind **之后**必须重发
  FS tex load；GMEM 录制时记住 body 偏移、按 tile 从 IB1 重发（每次 bind 预算 +12 dword）。
- **为什么这条对我们最值钱**：T2.12 的 `desc_state_a825` 只按"先 load state、再 bind"的顺序组织，
  而这条事实说明**对 FS 状态是反的** —— 先 load 会被 bind 的 `SP_UPDATE_CNTL` 丢掉。我们目前没有 FBF
  路径所以没暴露，但只要接 FBF 或先发 `SP_PS_*` 再 bind，就会静默失效。
- **动作**：写进 GAP 的"发射顺序约束"，并在下一轮 pass 排序里定为 **bind → load(FS)**；
  同时给我们 `desc_state_a825` 的调用契约补一句注释与断言（`SP_UPDATE_CNTL` 之后才允许 FS tex load）。

### 3.4 `#154` OPEN — 通用 Mesa `85fda` ir3 补丁 + 异步 no-fsync 磁盘缓存

- commit：`8558ee1`；新增 `patches/mesa-85fda-ir3-opt.patch`（**1261 行**）+ `air_cache.cpp` 19 行 +
  `NativeAdrenoMetalV2.mm` 49 行 + `NativeMetalPsoCache.hpp` 20 行。
- 与我们关系：**同一个 Mesa pin**（我们 `manifests/mesa_pin.json` = `85fda3b36405`，与它标题一致）。
  这是"不需要动 pin 就能吃到的 ir3 优化"，正好对上我们 integration-log 里"先吃 air2ir3 的 4 个补丁、
  再整体升 pin"的两步策略。
- **动作**：把这份 patch 拿到 T1 的 Mesa 树上做 `git apply --check` → 编 `libair.a` + `libfreedreno_ir3.a`
  → 用现有 AIR 样本比 IR3 指令数与耗时（A/B 单变量），不与 pin 升级混在一起。

### 3.5 `#99` OPEN — 把 PM4 发射器**按 Mesa chip variant 模板化**（A7XX / A8XX）+ A830 chip id

- commit：`a7e8a8c`（templating）、`767f5f2`（a830 chip id + gen-8 air-to-nir gate + fail-closed chip check）、
  `bf5c08a`（接受 `BRANCHSTACK` 64）、`6e637b2`（library prototype 按需物化 + 保留 UBO specialization）。
- 架构含义：**上游自己给出的 A8XX 答案是"把 `pm4-a740` 按 chip 模板化"**，不是新建一个 `pm4-a825`
  目录。我们选了新模块（隔离风险、A825 真值独立可测）；短期不改架构，但这份实现是**独立第二实现**，
  可用来交叉校验我们 `pm4-a825` 的包型/字段（与 T2.8 用 Snapintosh 头对撞同一思路，但这次是**同语言同层
  的发射代码**，价值更高）。
- **动作**：拉 `pr99` 分支，抽出它 A8XX 分支的 `A8XX_*` 寄存器/包型清单，与我们 `crosscheck_a8xx_regs.py`
  的 68 个自用 token 做交集比对；只取**差异**，不整包移植。

### 3.6 `#141` OPEN — `adreno840: iceland/a840-main`（PM4 emitter / IB writer / .mm / air-to-nir 多条）

- commit：`5620c19`（PM4 emitter + IB writer + NativeAdrenoMetalV2）、`43139d5`/`7a27929`/`1c6c88a`
  （air-to-nir a840：uniform SSBO ldib 恢复、8 位 SSBO `ldg.u8/stg.u8`、未写 SSBO load 提升为 `isam` L1）、
  `9dd3140`（rust a840：lock-free tunnel import/alloc/submit/poll）、`d51a447`（objc a840 瘦身）。
- 与我们关系：A840 = `0x44050a31`，A825 = `0x44030000`，**同 Gen8 家族**（共享包型、字段布局；差异在
  GMEM 容量 / CCU 数 / UBWC 版本 / 时钟域）。它是我们最省力的"同代对照件"。
- **动作**：只做三件事：① 它 PM4 emitter 里所有 `A8XX_*` 寄存器字面量 vs 我们的生成头（找我们写错/漏写的）；
  ② 它 IB writer 的容量/切段策略 vs 我们 `IbWriter` 的 `ensure_budget`/`UnsplitPass` 契约；③ `air-to-nir`
  的 8 位 SSBO 降级与 `isam` L1 提升是否适用于 A825（需 IR3 侧验证，不能照抄）。

### 3.7 `#142` OPEN — 片上 GMEM clear 走 UBWC 默认开（env 可覆盖）

- commit：`840d656`，`cpp/pm4-a740/src/emitter.cpp` **+6/-1**。机制：A740 上 on-chip GMEM clear 默认启用
  UBWC 压缩路径，`NATIVE_METAL_*` env 可回退。
- 对我们：我们 T2.2/T2.5 的 GMEM clear 也走 UBWC 5 压缩面（`ubwc_flag_va`/`flag_pitch`），这条给出的是
  **默认策略与回退开关的写法**（不是寄存器值）。A825 上是否默认开必须真机验（UBWC5 + 4 CCU）。
- **动作**：借"env 可覆盖的默认值三元组"这个工程写法到我们 `gmem_emit_a825`/`blit_emit_a825` 的 clear 选择；
  默认值保持我们自己的保守选择。

### 3.8 `#147` OPEN — TILE6_3 mipmaps + Shared SR tiling + iOS Shared RT UBWC

- commit：`5a32cad`，`objc/NativeAdrenoMetalV2.mm` **+9/-4**。三件事都是"开关 + 前置条件"，不是寄存器。
- 对我们：**TILE6_3 是 A8XX 的 mip 布局**，我们 T2.1 的 `tile_all`/`min_line_offset`/`mip_levels<=15`
  就是为它准备的；iOS Shared RT UBWC 与我们 iOS 平台（`MTLStorageModeShared` + UBWC 压缩 RT）直接相关。
- **动作**：读它的前置条件（哪些 pixel format / 哪些 heap 类型才允许），搬到我们描述符层的 `tile_all`
  使用条件里，并补一条"iOS shared RT + UBWC 需真机验"的边界。

### 3.9 `#148` OPEN — A732 的五个机制（`8 MiB HW-VSC` / Binning VS / Empty-Tile Skip / Per-Draw SDS / Bpp-aware CCU）+ v2 specialization

- commits：`7035cd1`、`5b7c5af`（tile-end WFI、CS UBWC/TILE6_3、Compute `early_preamble`、8×1M LRZ、
  short present、FB-fetch SYSMEM）、`309985b`（A732 五点特化）、`ec2d4d2`/`4598e64`/`cc42cc1`（clear-sync
  与 CCU 失效按 dirty domain 门控）。
- 与我们关系：A732 是 A7XX，**寄存器值不可抄**，但六个机制在 A825 上都存在：`tile-end WFI`（我们的
  `gmem_emit_a825::tile_end`）、empty-tile skip（bin 内空 tile 不展开）、`early_preamble`（IR3 反射位，
  我们 T1 已有 `NM_AIR_REFL_EARLY_PREAMBLE`）、8×1M LRZ（我们 `lrz_emit_a825` 的 buffer/pitch 计算）、
  CCU 按 bpp 选择（我们 T2.5 的 `ccu` 29/33/0/6）、clear-sync 按 dirty domain 门控（我们
  `ibr` 的 `emit_a740_sysmem_clear_sync(color,ds)` 目前是布尔对）。
- **动作**：把"按 dirty domain 门控"这条从它的三 commit 里抽出来，我们 A825 上重算域位；其余机制逐条
  登记为"机制已知、真值待算"，不抄值。

### 3.10 `#152` / `#149` — 用户态缓存的偷法

- `#152` `a8456be`：`NativeAdrenoMetalV2.mm` +94/-6，**512 条 / 16 MiB 进程内 IR3 LRU**（`NMV2AirMemCache`），
  针对沙箱进程（缓存目录写不进去的场景）。
- `#149` `fbb7a7d`：`rust/metal-plan/src/{batch_builder.rs,sync.rs}` +29/-7，pass hoist 首槽位表 O(1) +
  收窄 Clean-state 缓存维护。
- 对我们：这两条都是"纯 CPU 侧、与芯片无关"的收益，且我们的 `air_cache.cpp`/`metal-plan` 是同一份代码。
- **动作**：`#149` 可直接同步（Rust，无芯片耦合）；`#152` 需我们先有 iOS 沙箱场景（我们 iOS 线正在做）
  再评估 —— 注意 `#117`（iOS `fsync` EPERM 保留已写缓存）与它是同一问题的两面。

### 3.11 `#157` / `#134` / `#163` / `#162` / `#159` / `#158` — air-to-nir 与 sampler 细节

- `#157` `455b302`：`ir3_nosalu` 编译器上**图形常量文件分区**（`air_to_nir_cabi.cpp` 2 行 + 测试 42 行）。
- `#158`（OPEN）：把**每 binding 的 sampler LOD bias 传播**到 Adreno 状态 —— 注意我们自己 `descriptors_a825`
  的 `lod_bias` 来自 `NmA825SamplerDescParams.lod_bias`（per-sampler），与"per-binding 覆盖"是两层，
  接的时候别写反。
- 这些是编译器层，与 `pm4-a825` 无直接冲突；**动作**：只登记，等 T1 复现脚本扩成 A/B 后再吃。

### 3.12 `#76` / `#114` / `#115` / `#117` / `#128` — iOS 线（我们另一条主线）

- `#76` `55f0b06`（MERGED）：enable iOS/iPadOS 27 target、`backboardd` pacing、WFI tracking、arm64e。
- `#128` `01a5729`：缓存目录改 `com.apple.<progname>/com.apple.metalfe` + per-euid `/var/tmp`（iOS）。
- `#114` `829066f` 类：`stat` 现有目录再 `mkdir`，避免 **iOS Seatbelt 拒绝**。
- `#115`：优先 bundle/tmp 缓存，iOS 上**跳过 `F_FULLFSYNC`**。
- `#117`（OPEN）：`fsync` `EPERM` 时**保留**已完成的 macOS 缓存写。
- 对我们的直接价值：我们 iOS 侧"用户态起来了但缓存/权限链不对"的常见症状（沙箱拒绝、fsync EPERM、
  缓存落在不可写目录）全部在这五条里被点名；而且它们都是**纯用户态代码**，不依赖 A825 真值。
- **动作**：这五条作为我们 iOS 线"缓存与权限"清单逐条对照；`#114`/`#115` 的写法几乎可以照搬。

---

## 4. 负向知识（明确别踩，附出处）

| 项 | 出处 | 结论 |
|---|---|---|
| 发明墙钟超时来兜 ir3 重试 | `#124` → **被 `#126` revert** | 正确做法是 `#124` 的另一半：**指令数上限**（`set_retry_instruction_limit`）+ 慢启动阈值（初始编译 >100 ms 就不重试）+ 总预算 1000 ms |
| CPU 侧把 bi-planar YCbCr 转成 BGRA 影子纹理 | `#125` → **被 `#127` revert** | 走 GPU CSC（`#129`/`#137`），CPU 转换在 iOS 上是活锁与掉帧来源 |
| `__ARM_RANGE_TLBI__` / `CTR_EL0.DIC/IDC` / `inject.conf` 里写 `#` 注释 | PR69 正文明确排除 `767abf6` | 三者任一都会让 SpringBoard spinner 卡死；我们 iOS 线不得引入 |
| 用"整分支强合"解决冲突 | `#131`（把 main 恢复到 `349bfcf` 隔离 fuxi 改动） | 上游自己也选择"拆小 PR + 逐个 cherry-pick"，与我们 integration-log 的口径一致 |
| 就地把工作区当变异实验场 | `#29`（emit 失败定位/重放）+ 我们 T2.9 的教训 | 已在 `mutate_*.py` 固化为"临时目录改副本" |

---

## 5. 最新作者上传（未开 PR 的分支）

`rpone`（即 `#129/#137/#128/#124/#123/#115/#114/#111/#96/#88/#87/#85/#80/#79/#78/#77/#76` 的作者，
上游最高产的一条线）单独推了 20 条 `night/*`：

| 日期 | 分支 | 主题（从分支名可读出的） |
|---|---|---|
| 12-31 | `night/surface-keep`、`night/integration`、`night/tile-debug` | IOSurface 保活 / 整合 / tile 调试 |
| 12-30 | `night/photo-gather`、`photo-black`、`photo-ycc`、`playback-order`、`format-alias` | 照片黑图 / YCbCr / 播放顺序 / 格式别名 |
| 12-29 | `night/shader-cache`、`video-preview`、`packed-r10`、`packed-planar`、`espresso-gpu`、`planar-targets`、`gpu-turnip`、`gpu-prs`、`idle-power(-on-100be55)` | 着色器缓存 / 视频预览 / packed 10-bit / 平面目标 / Espresso / 空闲功耗 |

**裁决**：这些是**在研线，没有 PR 描述、没有评审、可能明天就被 rebase 或丢弃**。我们只做两件事：
① 用分支名当"上游正在打哪些仗"的雷达（照片黑图/YCbCr 平面/packed 10-bit/空闲功耗 —— 正好是我们 iOS
侧未来要踩的坑）；② 需要时拉单条分支**只读 diff**，绝不整分支合入（无描述 = 不知道它在修什么，
拿不到"它验证了什么"）。

---

## 6. 我们 vendored 树与 main 的实际漂移（可复核）

`diff -rq --exclude=.git --exclude=target --exclude=BUILD UnXmain source/nativemetal-825` → **31 行**，去掉我们
独有的新增项后，实质差异只有：

| 文件 | 谁更新 | 处置 |
|---|---|---|
| `cpp/pm4-a740/src/emitter.cpp` | **上游**（`#153` `may_overlap`/`fb_overlap`） | 同步（§3.1/3.2） |
| `cpp/pm4-a740/src/ib_writer.cpp` | **上游**（`#155` fast clear / CS-TEX 默认策略） | 同步 |
| `cpp/pm4-a740/tests/pm4_a740_test.cpp` | 上游 | 随上两文件同步 |
| `objc/.../NativeAdrenoMetalV2.mm`、`tests/nmv2_objc_runtime_test.mm` | 上游 | 不同步（我们 `objc` 层未接真机原生链） |
| `cpp/air-to-nir/{include,src}/air_to_nir_cabi.*`、`compiler-shim.cpp`、`rust/backend-xnu-adreno/src/lib.rs`、`rust/metal-plan/src/layout.rs`、`schema/*`、`tools/{run_cpp_tests,verify_mesa_pin}.py` | **双向**（我们为了 A825 改过 schema/chip 门控/测试编排） | **不动**，只按单个 PR 打点 |
| 我们独有 | — | `cpp/pm4-a825/*`（T2 全部）、`a8xx_{descriptors,enums}.xml.h`、`tools/mutate_*.py`、`rust/.../annibale.rs`、`tools/ib_stats_baseline.py` |
| 上游独有 | — | `linux-busybox/`（与我们无关） |

---

## 7. 下一轮建议（按性价比排序）

1. **同步 `pm4-a740` 的 `emitter.cpp` + `ib_writer.cpp` + 测试**（吃 `#155`+`#153`），跑 `pm4_a740_test`
   门控 —— 纯上游已验证代码，零设计成本。
2. **把 `#33` 的 `SP_UPDATE_CNTL(.fs_state)` 丢弃 `SB6_FS_TEX` 事实写进本仓契约**：`GAP-ANALYSIS.md` 新增
   一条"发射顺序约束"，并在 `desc_state_a825` 的调用契约里加注释/断言。
3. **`#154` 的 `mesa-85fda-ir3-opt.patch` 在 T1 树上 `apply --check` + 编译 + A/B**（同 pin，不牵动 goldens）。
4. **`#141` + `#99` 做 A8XX 第二实现对撞**：只抽 `A8XX_*` 字面量与包型差异，与我们 68 个自用 token 比。
5. `#149` 直接同步 metal-plan；`#152` 与 `#117` 合起来作为 iOS 缓存方案评估。
6. `#142`/`#147`/`#148` 的机制登记进 GAP，真值（A825）留待 T3 真机。

> 边界：本文的分档是**机械规则**（标题关键词），A 档不等于"能用"，B 档也不等于"不能用"；每条的裁决见
> §3/§4 的具体依据。所有"上游已验证"字样只表示**它有真机/评审背书**，不代表在我们的 A825 上成立。
