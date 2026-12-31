// SPDX-License-Identifier: BSD-2-Clause-Patent
// Adreno 825 (onyx / SM8735 / 0x44030000) sysmem 3D direct-pass framing + MSAA state PM4 emitter.
//
// Bit-exact port of Mesa 85fda3b36405 src/freedreno/vulkan (A8XX path, no FDM, no LRZ image
// view, no resolves emitted by the begin/end hooks):
//   tu_cmd_buffer.cc:1282-1303  tu6_emit_msaa<A8XX>              CRB 6 pairs TPL1/GRAS/RB
//   tu_cmd_buffer.cc:1306-1320  tu6_update_msaa<A8XX>            samples == 0 -> 1x
//   tu_cmd_buffer.cc:1086-1092  tu6_emit_render_cntl<A8XX>       empty specialization (0 dwords)
//   tu_cmd_buffer.cc:938-1004   tu6_emit_bin_size<A8XX>          sysmem call: bin 0x0,
//                                                                RENDERING_PASS, LRZ feedback
//                                                                EARLY_Z_OR_EARLY_Z_LATE_Z
//   tu_cmd_buffer.cc:600-625    emit_rb_ccu_cntl<A8XX>           RB_CCU_CACHE_CNTL
//   tu_cmd_buffer.cc:580-598    emit_vpc_attr_buf<A8XX>          CRB 9 pairs (has_gmem_vpc_attr_buf)
//   tu_cmd_buffer.cc:701-752    tu_emit_cache_flush_ccu<A8XX>(SYSMEM) with flush_bits == 0
//   tu_cmd_buffer.cc:155-189    tu_emit_raw_event_write<A7XX+>(needs_seqno = false)
//   tu_cmd_buffer.cc:303-325    tu_set_render_mode<A8XX>
//   tu_cmd_buffer.cc:1129-1146  tu6_emit_window_scissor<A8XX>
//   tu_cmd_buffer.cc:1148-1163  tu6_emit_window_offset<A8XX>
//   tu_cmd_buffer.cc:3247-3307  tu6_sysmem_render_begin<A8XX>    (use_cb == false)
//   tu_cmd_buffer.cc:3309-3355  tu6_sysmem_render_end<A8XX>
//   tu_cmd_buffer.cc:1879-1923  tu6_emit_sysmem_resolves preamble
//   tu_cmd_buffer.cc:1926-1966  tu6_emit_sysmem_unresolves preamble / epilogue
//   tu_lrz.cc:861-915           tu_lrz_sysmem_begin/end (has_lrz_feedback == 1 -> tiling
//                               begin/end; no LRZ image -> begin 0 dwords, end disable + flush)
//
// FD825 device truth (evidence/T2-a8xx-descriptors/gmem-probe.txt, freedreno_devices.py FD825):
//   has_lrz_feedback=1, has_hw_bin_scaling=1, has_gmem_vpc_attr_buf=1;
//   fd6_calc_gmem_cache_offsets(info, 0x260000) sysmem cfg:
//     color_ccu_offset=0x118000 depth_ccu_offset=0x18000 fractions 0/0 (FULL),
//     vpc_attr=0x20000@0x1c8000 vpc_pos=0xc000@0x198000 vpc_bv_pos=0x6000@0x248000.
// All register values are built by the pinned Mesa A8XX pack macros; no A740/A750 or A830
// constant is referenced.
//
// Deliberate scope limits (mirrors docs/T2-sysmem-msaa-20261231.md):
//   * no FDM / subsampled render area patchpoints and no autotune callbacks
//     (tu7_emit_concurrent_binning) -- sysmem direct pass only;
//   * no LRZ image view: tu_lrz_sysmem_begin emits nothing, tu_lrz_sysmem_end emits the
//     NULL-LRZ disable + flush form;
//   * no resolve payloads: tu6_emit_sysmem_resolves / tu6_emit_sysmem_unresolves emit only the
//     preambles/epilogue CCU events + WFI; the 2D copy that performs each resolve
//     (resolve_sysmem in tu_clear_blit.cc) is a later increment;
//   * the CP_THREAD_CONTROL(BR | CONCURRENT_BIN_DISABLE) emitted at the end of the CCU switch
//     is Mesa's pre-patchpoint raw value (tu7_set_thread_br_patchpoint(..., false)); the
//     relocation patch to THREAD(BR) when concurrent binning is enabled is not modeled;
//   * draw IB payloads (MSAA registers other than the 6-pair RAS/DEST bunch, MRT format state,
//     etc.) are the caller's responsibility.
//
// All functions validate every argument and reserve the exact dword count with
// IbWriter::ensure_budget() *before* writing, so a refused call leaves the IB untouched.
#pragma once

#include <cstdint>

#include "pm4_a825/ib_writer_a825.hpp"

namespace nm::pm4::a825 {

// Exact dword counts of each emitted sequence (segment preamble excluded).
constexpr uint32_t kA825MsaaDwords = 13u;                      // CRB 6 pairs
constexpr uint32_t kA825RenderCntlDwords = 0u;                 // A8XX empty specialization
constexpr uint32_t kA825SysmemBinSizeDwords = 33u;             // 2 + 2 + 27 (CRB 13) + 2
constexpr uint32_t kA825SysmemCcuPrevGmemDwords = 29u;         // 4 events + cntl 2 + thread 2 + CRB 19 + thread 2
constexpr uint32_t kA825SysmemCcuPrevUnknownDwords = 33u;      // + clean color/depth (4)
constexpr uint32_t kA825SysmemCcuPrevSysmemDwords = 0u;        // already SYSMEM
constexpr uint32_t kA825SysmemCcuPrevGmemNoVpcDwords = 6u;     // 4 events + cntl 2
// window scissor 6 + window offset 11 + bin size 33 + begin regs 4 + set render mode 2 +
// skip IB2 2 + visibility override 2 + set mode 2 + FOVEAT 4 = 66, plus the CCU switch block.
constexpr uint32_t kA825SysmemRenderBeginBaseDwords = 66u;
constexpr uint32_t kA825SysmemRenderEndDwords = 13u;           // skip 2 + lrz_dis 4 + flush 2 + reslist 5
constexpr uint32_t kA825SysmemResolveBeginColorDwords = 5u;    // clean color + invalidate7 + WFI
constexpr uint32_t kA825SysmemResolveBeginDsDwords = 7u;       // + clean depth
constexpr uint32_t kA825SysmemUnresolveBeginDwords = 5u;       // clean color + invalidate7 + WFI
constexpr uint32_t kA825SysmemUnresolveEndColorDwords = 5u;    // clean color + inv color + WFI
constexpr uint32_t kA825SysmemUnresolveEndDsDwords = 9u;       // + clean depth + inv depth

// Mesa tu_cmd.h enum tu_cmd_ccu_state (TU_CMD_CCU_UNKNOWN == 0 from calloc).
enum class A825CcuState : uint32_t {
    Unknown = 0,
    Gmem = 1,
    Sysmem = 2,
};

// FD825 sysmem (fd6_gmem_config for sysmem use, sizeof(gmem) == 0x260000).
// Source: Mesa fd6_calc_gmem_cache_offsets() gen8 branch + freedreno_devices.py FD825.
constexpr uint32_t kA825SysmemColorCcuOffset = 0x118000u;
constexpr uint32_t kA825SysmemDepthCcuOffset = 0x18000u;
constexpr uint32_t kA825SysmemColorCacheFraction = 0u; // CCU_CACHE_SIZE_FULL
constexpr uint32_t kA825SysmemDepthCacheFraction = 0u; // CCU_CACHE_SIZE_FULL
constexpr uint32_t kA825SysmemVpcAttrBufOffset = 0x1C8000u;
constexpr uint32_t kA825SysmemVpcAttrBufSize = 0x20000u;
constexpr uint32_t kA825SysmemVpcPosBufOffset = 0x198000u;
constexpr uint32_t kA825SysmemVpcPosBufSize = 0xC000u;
constexpr uint32_t kA825SysmemVpcBvPosBufOffset = 0x248000u;
constexpr uint32_t kA825SysmemVpcBvPosBufSize = 0x6000u;

// CCU switch dword count for the requested previous state / VPC attr-buf block gate:
// events (4 for Gmem, 8 for Unknown) + RB_CCU_CACHE_CNTL (2) + VPC block (2 + 19 + 2 = 23).
inline constexpr uint32_t a825_sysmem_ccu_dwords(A825CcuState prev, bool has_vpc_attr_buf) {
    return prev == A825CcuState::Sysmem
               ? 0u
               : (prev == A825CcuState::Gmem ? 4u : 8u) + 2u +
                     (has_vpc_attr_buf ? 23u : 0u);
}

// Full tu6_sysmem_render_begin dword count (66 + CCU switch).
inline constexpr uint32_t a825_sysmem_render_begin_dwords(A825CcuState prev, bool has_vpc_attr_buf) {
    return kA825SysmemRenderBeginBaseDwords + a825_sysmem_ccu_dwords(prev, has_vpc_attr_buf);
}

// tu6_emit_msaa<A8XX>: vk_samples is a Vulkan VkSampleCountFlagBits count (1, 2, 4 or 8),
// converted to log2 samples (a3xx_msaa_samples); msaa_disable is ORed with samples == 1.
// 13 dwords: CP_CONTEXT_REG_BUNCH with TPL1 RAS/DEST, GRAS SC RAS/DEST, RB RAS/DEST.
EmitStatus emit_a825_msaa(IbWriter &writer, uint32_t vk_samples, bool msaa_disable);

// tu6_update_msaa<A8XX>: rasterization_samples == 0 falls back to 1x, then emit_a825_msaa.
EmitStatus emit_a825_update_msaa(IbWriter &writer, uint32_t rasterization_samples,
                                 bool msaa_disable);

// tu6_emit_render_cntl<A8XX>: empty specialization, emits 0 dwords (returns Ok).
EmitStatus emit_a825_render_cntl(IbWriter &writer);

// tu6_emit_bin_size(A8XX) as called by tu6_sysmem_render_begin: bin 0x0, RENDERING_PASS,
// force_lrz_write_dis = !has_lrz_feedback = false, lrz_feedback EARLY_Z_OR_EARLY_Z_LATE_Z,
// force_lrz_dis = false. 33 dwords.
EmitStatus emit_a825_sysmem_bin_size(IbWriter &writer);

// tu_emit_cache_flush_ccu<A8XX>(TU_CMD_CCU_SYSMEM) with pending flush_bits == 0
// (event numbers: CCU_CLEAN_COLOR=33/0x21, CCU_CLEAN_DEPTH=32/0x20,
//  CCU_INVALIDATE_COLOR=25/0x19, CCU_INVALIDATE_DEPTH=24/0x18):
//   prev == Sysmem -> 0 dwords (Ok);
//   prev == Gmem   -> CCU_INVALIDATE_COLOR, CCU_INVALIDATE_DEPTH, RB_CCU_CACHE_CNTL,
//                     then (if has_vpc_attr_buf) CP_THREAD_CONTROL(BOTH) + VPC attr CRB 18
//                     dwords + CP_THREAD_CONTROL(BR | CONCURRENT_BIN_DISABLE) = 29
//                     (6 without the VPC block);
//   prev == Unknown -> CCU_CLEAN_COLOR, CCU_CLEAN_DEPTH first, then as Gmem = 33.
// has_vpc_attr_buf is the has_gmem_vpc_attr_buf gate (always true on FD825; exposed so the
// no-VPC variant is testable byte-for-byte).
EmitStatus emit_a825_sysmem_ccu(IbWriter &writer, A825CcuState prev, bool has_vpc_attr_buf = true);

// tu6_sysmem_render_begin<A8XX>: window scissor (0,0)-(fb_w-1,fb_h-1), window offset 0,
// sysmem bin size, RB_BUFFER_CNTL(all sysmem) + RB_CLEAR_TARGET(SYSMEM), CP_SET_MARKER
// RM6_DIRECT_RENDER, CP_SKIP_IB2_ENABLE_GLOBAL 0, CCU switch to SYSMEM, visibility override 1,
// CP_SET_MODE 0, GRAS/RB FOVEAT(binscaleen=false). fb_w/fb_h in 1..16384.
EmitStatus emit_a825_sysmem_render_begin(IbWriter &writer, uint32_t fb_w, uint32_t fb_h,
                                         A825CcuState prev_ccu, bool has_vpc_attr_buf = true);

// tu6_sysmem_render_end<A8XX>: CP_SKIP_IB2_ENABLE_GLOBAL 0, LRZ disable cntl + LRZ_CACHE_FLUSH,
// CP_EVENT_WRITE7(4) clear render resource at on-chip TU_ONCHIP_CB_RESLIST_OVERFLOW (5). 13 dwords.
EmitStatus emit_a825_sysmem_render_end(IbWriter &writer);

// tu6_emit_sysmem_resolves preamble (resolve_count > 0): CCU_CLEAN_COLOR [+ CCU_CLEAN_DEPTH],
// CACHE_INVALIDATE7, CP_WAIT_FOR_IDLE. 5 / 7 dwords.
EmitStatus emit_a825_sysmem_resolve_begin(IbWriter &writer, bool resolve_depth_stencil);

// tu6_emit_sysmem_unresolves preamble: CCU_CLEAN_COLOR, CACHE_INVALIDATE7, CP_WAIT_FOR_IDLE. 5.
EmitStatus emit_a825_sysmem_unresolve_begin(IbWriter &writer);

// tu6_emit_sysmem_unresolves epilogue: CCU_CLEAN_COLOR, CCU_INVALIDATE_COLOR
// [+ CCU_CLEAN_DEPTH, CCU_INVALIDATE_DEPTH], CP_WAIT_FOR_IDLE. 5 / 9 dwords.
EmitStatus emit_a825_sysmem_unresolve_end(IbWriter &writer, bool unresolve_ds);

} // namespace nm::pm4::a825
