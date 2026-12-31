// SPDX-License-Identifier: BSD-2-Clause-Patent
// Adreno 825 (0x44030000) sysmem 3D direct-pass framing + MSAA state PM4 emitter implementation.
// Line-by-line port of Mesa 85fda3b36405 tu_cmd_buffer.cc / tu_lrz.cc; see
// sysmem_emit_a825.hpp for the function/line map and scope limits.
#include "pm4_a825/sysmem_emit_a825.hpp"

#include <bit>
#include <utility>

namespace nm::pm4::a825 {

namespace {

constexpr uint32_t kMaxCoord = 0x3FFFu; // 14-bit x/y window/scissor fields

bool valid_fb(uint32_t fb_w, uint32_t fb_h) {
    return fb_w >= 1u && fb_w <= NM_A825_TILE_MAX_W &&
           fb_h >= 1u && fb_h <= NM_A825_TILE_MAX_H;
}

bool valid_vk_samples(uint32_t vk_samples) {
    return vk_samples == 1u || vk_samples == 2u || vk_samples == 4u || vk_samples == 8u;
}

bool valid_ccu_state(A825CcuState prev) {
    const uint32_t v = static_cast<uint32_t>(prev);
    return v <= static_cast<uint32_t>(A825CcuState::Sysmem);
}

// ---- low-level packet helpers --------------------------------------------------------

EmitStatus emit_pkt7_0(IbWriter &w, enum adreno_pm4_type3_packets opcode) {
    return w.pkt7(opcode, nullptr, 0u);
}

EmitStatus emit_pkt7_1(IbWriter &w, enum adreno_pm4_type3_packets opcode, uint32_t value) {
    return w.pkt7(opcode, &value, 1u);
}

// tu_cs_emit_regs(cs, a, b): single pkt4 of 2 dwords; Mesa requires adjacent registers.
EmitStatus emit_regs2(IbWriter &w, const fd_reg_pair &a, const fd_reg_pair &b) {
    if (b.reg != a.reg + 1u) return EmitStatus::InvalidArgument;
    const uint32_t vals[2] = {static_cast<uint32_t>(a.value), static_cast<uint32_t>(b.value)};
    return w.pkt4(a.reg, vals, 2u);
}

// tu_crb(cs, n): CP_CONTEXT_REG_BUNCH with (reg, value) pairs in order.
EmitStatus emit_crb(IbWriter &w, const fd_reg_pair *regs, size_t count) {
    if (count == 0u || count > 13u) return EmitStatus::InvalidArgument;
    std::pair<uint32_t, uint32_t> pairs[13];
    for (size_t i = 0; i < count; ++i) {
        pairs[i] = std::make_pair(regs[i].reg, static_cast<uint32_t>(regs[i].value));
    }
    return w.context_reg_bunch(pairs, count);
}

// tu_cmd_buffer.cc:155-189 tu_emit_raw_event_write<A7XX+>(needs_seqno = false): all events used
// here are needs_seqno == false rows in the freedreno_gpu_event.h A7XX+ table.
EmitStatus emit_event_seq(IbWriter &w, enum vgt_event_type event) {
    const fd_reg_pair r = CP_EVENT_WRITE7_0(.event = event, .write_src = EV_WRITE_USER_32B,
                                            .write_dst = EV_DST_RAM, .write_enabled = false);
    return emit_pkt7_1(w, CP_EVENT_WRITE7, static_cast<uint32_t>(r.value));
}

// tu_cs.h:358-361 tu_cs_emit_wfi
EmitStatus emit_wfi_seq(IbWriter &w) { return emit_pkt7_0(w, CP_WAIT_FOR_IDLE); }

// tu_cmd_buffer.cc:303-325 tu_set_render_mode<A8XX>
EmitStatus emit_set_render_mode_seq(IbWriter &w, enum a6xx_marker mode, bool uses_gmem) {
    const uint32_t v = A8XX_CP_SET_MARKER_0_MODE(mode) |
                       (uses_gmem ? A8XX_CP_SET_MARKER_0_USES_GMEM : 0u);
    return emit_pkt7_1(w, CP_SET_MARKER, v);
}

// tu_cmd_buffer.cc:1129-1146 tu6_emit_window_scissor<A8XX>
EmitStatus emit_window_scissor_seq(IbWriter &w, uint32_t x1, uint32_t y1,
                                   uint32_t x2, uint32_t y2) {
    EmitStatus st = emit_regs2(w, GRAS_SC_WINDOW_SCISSOR_TL(A8XX, .x = x1, .y = y1),
                               GRAS_SC_WINDOW_SCISSOR_BR(A8XX, .x = x2, .y = y2));
    if (st != EmitStatus::Ok) return st;
    return emit_regs2(w, GRAS_A2D_SCISSOR_TL(A8XX, .x = x1, .y = y1),
                      GRAS_A2D_SCISSOR_BR(A8XX, .x = x2, .y = y2));
}

// tu_cmd_buffer.cc:1148-1163 tu6_emit_window_offset<A8XX>
EmitStatus emit_window_offset_seq(IbWriter &w, uint32_t x1, uint32_t y1) {
    const fd_reg_pair regs[5] = {
        A6XX_RB_WINDOW_OFFSET(.x = x1, .y = y1),
        A6XX_RB_RESOLVE_WINDOW_OFFSET(.x = x1, .y = y1),
        SP_WINDOW_OFFSET(A8XX, .x = x1, .y = y1),
        A6XX_TPL1_WINDOW_OFFSET(.x = x1, .y = y1),
        TPL1_A2D_WINDOW_OFFSET(A8XX, .x = x1, .y = y1),
    };
    return emit_crb(w, regs, 5u);
}

// tu_cmd_buffer.cc:938-1004 tu6_emit_bin_size<A8XX> for the sysmem call:
// bin_w = bin_h = 0, RENDERING_PASS, force_lrz_write_dis = !has_lrz_feedback = false,
// lrz_feedback = EARLY_Z_OR_EARLY_Z_LATE_Z (has_lrz_feedback == 1), force_lrz_dis = false.
// The A8XX GRAS_SC_BIN_CNTL/RB_CNTL pack structs have no buffers_location field (Mesa's
// template ignores it for A8XX), so BUFFERS_IN_SYSMEM has no encoding here.
EmitStatus emit_bin_size_sysmem_seq(IbWriter &w) {
    constexpr uint32_t bin_w = 0u;
    constexpr uint32_t bin_h = 0u;
    EmitStatus st = w.reg32(GRAS_SC_BIN_CNTL(A8XX, .binw = bin_w, .binh = bin_h,
                                             .render_mode = RENDERING_PASS,
                                             .lrz_feedback_zmode_mask =
                                                 LRZ_FEEDBACK_EARLY_Z_OR_EARLY_Z_LATE_Z,
                                             .force_lrz_write_dis = false,
                                             .force_lrz_dis = false));
    if (st != EmitStatus::Ok) return st;

    st = w.reg32(RB_CNTL(A8XX, .binw = bin_w, .binh = bin_h,
                         .render_mode = RENDERING_PASS,
                         .lrz_feedback_zmode_mask = LRZ_FEEDBACK_EARLY_Z_OR_EARLY_Z_LATE_Z,
                         .force_lrz_write_dis = false));
    if (st != EmitStatus::Ok) return st;

    fd_reg_pair crb[13];
    crb[0] = TPL1_BIN_SIZE(A8XX, .binw = bin_w, .binh = bin_h);
    crb[1] = TPL1_A2D_BIN_SIZE(A8XX, .binw = bin_w, .binh = bin_h);
    crb[2] = SP_BIN_SIZE(A8XX, .binw = bin_w, .binh = bin_h);
    for (int i = 0; i < 8; ++i) {
        crb[3 + i] = RB_MRT_GMEM_DIMENSION_REG(A8XX, i, .width = bin_w, .height = bin_h);
    }
    crb[11] = RB_DEPTH_GMEM_DIMENSION(A8XX, .width = bin_w, .height = bin_h);
    crb[12] = RB_STENCIL_GMEM_DIMENSION(A8XX, .width = bin_w, .height = bin_h);
    st = emit_crb(w, crb, 13u);
    if (st != EmitStatus::Ok) return st;

    return w.reg32(RB_RESOLVE_CNTL_3(A8XX, .binw = bin_w, .binh = bin_h));
}

// tu_cmd_buffer.cc:1540-1558 tu7_emit_sysmem_render_begin_regs<A8XX>
EmitStatus emit_sysmem_render_begin_regs_seq(IbWriter &w) {
    EmitStatus st = w.reg32(RB_BUFFER_CNTL(A8XX, .z_sysmem = true, .s_sysmem = true,
                                           .rt0_sysmem = true, .rt1_sysmem = true,
                                           .rt2_sysmem = true, .rt3_sysmem = true,
                                           .rt4_sysmem = true, .rt5_sysmem = true,
                                           .rt6_sysmem = true, .rt7_sysmem = true));
    if (st != EmitStatus::Ok) return st;
    return w.reg32(RB_CLEAR_TARGET(A8XX, .clear_mode = CLEAR_MODE_SYSMEM));
}

// tu_cmd_buffer.cc:600-625 emit_rb_ccu_cntl<A8XX> (sysmem)
EmitStatus emit_rb_ccu_cntl_sysmem_seq(IbWriter &w) {
    return w.reg32(RB_CCU_CACHE_CNTL(
        A8XX,
        .depth_cache_size = static_cast<enum a6xx_ccu_cache_size>(kA825SysmemDepthCacheFraction),
        .depth_offset = kA825SysmemDepthCcuOffset,
        .color_cache_size = static_cast<enum a6xx_ccu_cache_size>(kA825SysmemColorCacheFraction),
        .color_offset = kA825SysmemColorCcuOffset));
}

// tu_cmd_buffer.cc:580-598 emit_vpc_attr_buf<A8XX> (sysmem): 9-pair CRB.
EmitStatus emit_vpc_attr_buf_sysmem_seq(IbWriter &w) {
    const fd_reg_pair crb[9] = {
        VPC_ATTR_BUF_GMEM_SIZE(A8XX, .vpc_attr_buf_gmem_size = kA825SysmemVpcAttrBufSize,
                               .unknown = 0u, .dword = 0u),
        VPC_ATTR_BUF_GMEM_BASE(A8XX, .vpc_attr_buf_gmem_base = kA825SysmemVpcAttrBufOffset,
                               .unknown = 0u, .dword = 0u),
        PC_ATTR_BUF_GMEM_SIZE(A8XX, .pc_attr_buf_gmem_size = kA825SysmemVpcAttrBufSize,
                              .unknown = 0u, .dword = 0u),
        VPC_POS_BUF_GMEM_SIZE(A8XX, .vpc_pos_buf_gmem_size = kA825SysmemVpcPosBufSize,
                              .unknown = 0u, .dword = 0u),
        VPC_POS_BUF_GMEM_BASE(A8XX, .vpc_pos_buf_gmem_base = kA825SysmemVpcPosBufOffset,
                              .unknown = 0u, .dword = 0u),
        PC_POS_BUF_GMEM_SIZE(A8XX, .pc_pos_buf_gmem_size = kA825SysmemVpcPosBufSize,
                             .unknown = 0u, .dword = 0u),
        VPC_BV_POS_BUF_GMEM_BASE(A8XX, .vpc_bv_pos_buf_gmem_base = kA825SysmemVpcBvPosBufOffset,
                                 .unknown = 0u, .dword = 0u),
        VPC_BV_POS_BUF_GMEM_SIZE(A8XX, .vpc_bv_pos_buf_gmem_size = kA825SysmemVpcBvPosBufSize,
                                 .unknown = 0u, .dword = 0u),
        PC_BV_POS_BUF_GMEM_SIZE(A8XX, .pc_bv_pos_buf_gmem_size = kA825SysmemVpcBvPosBufSize,
                                .unknown = 0u, .dword = 0u),
    };
    return emit_crb(w, crb, 9u);
}

// tu7_thread_control(cs, CP_SET_THREAD_BOTH) / tu7_set_thread_br_patchpoint(cmd, cs, false)
EmitStatus emit_thread_both_seq(IbWriter &w) {
    return emit_pkt7_1(w, CP_THREAD_CONTROL,
                       static_cast<uint32_t>(CP_THREAD_CONTROL_0_THREAD(CP_SET_THREAD_BOTH)));
}

EmitStatus emit_thread_br_nocb_seq(IbWriter &w) {
    constexpr uint32_t v = static_cast<uint32_t>(CP_THREAD_CONTROL_0_THREAD(CP_SET_THREAD_BR)) |
                           CP_THREAD_CONTROL_0_CONCURRENT_BIN_DISABLE;
    return emit_pkt7_1(w, CP_THREAD_CONTROL, v);
}

// tu_cmd_buffer.cc:701-752 tu_emit_cache_flush_ccu<A8XX>(TU_CMD_CCU_SYSMEM), flush_bits == 0.
// The clean-vs-invalidate selection mirrors the Mesa helper:
//   prev != GMEM -> clean color + depth
//   always       -> invalidate color + depth
// tu_emit_flushes emits the filtered events in freedreno_gpu_event.h order
// (CCU_CLEAN_COLOR, CCU_CLEAN_DEPTH, CCU_INVALIDATE_COLOR, CCU_INVALIDATE_DEPTH).
EmitStatus emit_ccu_sysmem_seq(IbWriter &w, A825CcuState prev, bool has_vpc_attr_buf) {
    if (prev == A825CcuState::Sysmem) return EmitStatus::Ok; // filtered flush_bits == 0

    EmitStatus st = EmitStatus::Ok;
    if (prev != A825CcuState::Gmem) {
        st = emit_event_seq(w, CCU_CLEAN_COLOR);
        if (st != EmitStatus::Ok) return st;
        st = emit_event_seq(w, CCU_CLEAN_DEPTH);
        if (st != EmitStatus::Ok) return st;
    }
    st = emit_event_seq(w, CCU_INVALIDATE_COLOR);
    if (st != EmitStatus::Ok) return st;
    st = emit_event_seq(w, CCU_INVALIDATE_DEPTH);
    if (st != EmitStatus::Ok) return st;

    st = emit_rb_ccu_cntl_sysmem_seq(w);
    if (st != EmitStatus::Ok) return st;

    if (has_vpc_attr_buf) {
        st = emit_thread_both_seq(w);
        if (st != EmitStatus::Ok) return st;
        st = emit_vpc_attr_buf_sysmem_seq(w);
        if (st != EmitStatus::Ok) return st;
        st = emit_thread_br_nocb_seq(w);
        if (st != EmitStatus::Ok) return st;
    }
    return EmitStatus::Ok;
}

// tu_lrz.cc:810-856 tu_lrz_tiling_end<A8XX> / tu6_write_lrz_cntl(.enable = false), no LRZ image.
EmitStatus emit_lrz_disable_cntl_seq(IbWriter &w) {
    EmitStatus st = w.reg32(GRAS_LRZ_CNTL(A8XX, .enable = false));
    if (st != EmitStatus::Ok) return st;
    return w.reg32(GRAS_LRZ_CNTL2(A8XX, .disable_on_wrong_dir = false, .fc_enable = false));
}

} // namespace

// ------------------------------------------------------------------------------------
// public API
// ------------------------------------------------------------------------------------

EmitStatus emit_a825_msaa(IbWriter &writer, uint32_t vk_samples, bool msaa_disable) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    if (!valid_vk_samples(vk_samples)) return EmitStatus::InvalidArgument;
    EmitStatus st = writer.ensure_budget(kA825MsaaDwords);
    if (st != EmitStatus::Ok) return st;

    // tu_util.h:159-164 tu_msaa_samples: enum a3xx_msaa_samples = log2(vk_samples).
    const auto samples = static_cast<enum a3xx_msaa_samples>(std::countr_zero(vk_samples));
    // tu_cmd_buffer.cc:1289: msaa_disable |= (samples == MSAA_ONE).
    const bool disable = msaa_disable || samples == MSAA_ONE;

    const fd_reg_pair crb[6] = {
        A6XX_TPL1_RAS_MSAA_CNTL(.samples = samples),
        A6XX_TPL1_DEST_MSAA_CNTL(.samples = samples, .msaa_disable = disable),
        GRAS_SC_RAS_MSAA_CNTL(A8XX, .samples = samples),
        GRAS_SC_DEST_MSAA_CNTL(A8XX, .samples = samples, .msaa_disable = disable),
        A6XX_RB_RAS_MSAA_CNTL(.samples = samples),
        A6XX_RB_DEST_MSAA_CNTL(.samples = samples, .msaa_disable = disable),
    };
    return emit_crb(writer, crb, 6u);
}

EmitStatus emit_a825_update_msaa(IbWriter &writer, uint32_t rasterization_samples,
                                 bool msaa_disable) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    // tu_cmd_buffer.cc:1306-1320: samples = rasterization_samples ?: 1.
    uint32_t samples = rasterization_samples;
    if (samples == 0u) samples = 1u;
    return emit_a825_msaa(writer, samples, msaa_disable);
}

EmitStatus emit_a825_render_cntl(IbWriter &writer) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    // tu_cmd_buffer.cc:1086-1092: tu6_emit_render_cntl<A8XX> is an empty specialization.
    return EmitStatus::Ok;
}

EmitStatus emit_a825_sysmem_bin_size(IbWriter &writer) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    EmitStatus st = writer.ensure_budget(kA825SysmemBinSizeDwords);
    if (st != EmitStatus::Ok) return st;
    return emit_bin_size_sysmem_seq(writer);
}

EmitStatus emit_a825_sysmem_ccu(IbWriter &writer, A825CcuState prev, bool has_vpc_attr_buf) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    if (!valid_ccu_state(prev)) return EmitStatus::InvalidArgument;
    const uint32_t dwords = a825_sysmem_ccu_dwords(prev, has_vpc_attr_buf);
    if (dwords != 0u) {
        const EmitStatus st = writer.ensure_budget(dwords);
        if (st != EmitStatus::Ok) return st;
    }
    return emit_ccu_sysmem_seq(writer, prev, has_vpc_attr_buf);
}

EmitStatus emit_a825_sysmem_render_begin(IbWriter &writer, uint32_t fb_w, uint32_t fb_h,
                                         A825CcuState prev_ccu, bool has_vpc_attr_buf) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    if (!valid_fb(fb_w, fb_h)) return EmitStatus::InvalidArgument;
    if (fb_w - 1u > kMaxCoord || fb_h - 1u > kMaxCoord) return EmitStatus::InvalidArgument;
    if (!valid_ccu_state(prev_ccu)) return EmitStatus::InvalidArgument;
    const uint32_t dwords = a825_sysmem_render_begin_dwords(prev_ccu, has_vpc_attr_buf);
    EmitStatus st = writer.ensure_budget(dwords);
    if (st != EmitStatus::Ok) return st;

    // tu_cmd_buffer.cc:3247-3307 tu6_sysmem_render_begin<A8XX> (no FDM, no LRZ image,
    // use_cb == false). tu_lrz_sysmem_begin -> tu_lrz_tiling_begin without an LRZ image view
    // emits nothing.
    const uint32_t x2 = fb_w - 1u;
    const uint32_t y2 = fb_h - 1u;
    st = emit_window_scissor_seq(writer, 0u, 0u, x2, y2);
    if (st != EmitStatus::Ok) return st;
    st = emit_window_offset_seq(writer, 0u, 0u);
    if (st != EmitStatus::Ok) return st;
    st = emit_bin_size_sysmem_seq(writer);
    if (st != EmitStatus::Ok) return st;
    st = emit_sysmem_render_begin_regs_seq(writer);
    if (st != EmitStatus::Ok) return st;
    st = emit_set_render_mode_seq(writer, RM6_DIRECT_RENDER, false);
    if (st != EmitStatus::Ok) return st;
    st = emit_pkt7_1(writer, CP_SKIP_IB2_ENABLE_GLOBAL, 0x0u);
    if (st != EmitStatus::Ok) return st;
    st = emit_ccu_sysmem_seq(writer, prev_ccu, has_vpc_attr_buf);
    if (st != EmitStatus::Ok) return st;
    st = emit_pkt7_1(writer, CP_SET_VISIBILITY_OVERRIDE, 0x1u);
    if (st != EmitStatus::Ok) return st;
    st = emit_pkt7_1(writer, CP_SET_MODE, 0x0u);
    if (st != EmitStatus::Ok) return st;
    // else-if (props.has_hw_bin_scaling): FD825 has_hw_bin_scaling == 1.
    st = writer.reg32(GRAS_BIN_FOVEAT(A8XX, .binscaleen = false));
    if (st != EmitStatus::Ok) return st;
    return writer.reg32(RB_BIN_FOVEAT(A8XX, .binscaleen = false));
}

EmitStatus emit_a825_sysmem_render_end(IbWriter &writer) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    EmitStatus st = writer.ensure_budget(kA825SysmemRenderEndDwords);
    if (st != EmitStatus::Ok) return st;

    // tu_cmd_buffer.cc:3309-3355 (no resolves, no FDM, no autotune).
    st = emit_pkt7_1(writer, CP_SKIP_IB2_ENABLE_GLOBAL, 0x0u);
    if (st != EmitStatus::Ok) return st;
    // tu_lrz_sysmem_end -> tu_lrz_tiling_end<A8XX> without an LRZ image view.
    st = emit_lrz_disable_cntl_seq(writer);
    if (st != EmitStatus::Ok) return st;
    // tu_lrz.cc:854-855: FD_LRZ_FLUSH -> LRZ_CACHE_FLUSH (needs_seqno = false).
    st = emit_event_seq(writer, LRZ_CACHE_FLUSH);
    if (st != EmitStatus::Ok) return st;

    // tu_cmd_buffer.cc:3340-3348: CP_EVENT_WRITE7(4) on-chip resource-list overflow reset.
    const fd_reg_pair ev = CP_EVENT_WRITE7_0(.event = DUMMY_EVENT,
                                             .write_src = EV_WRITE_USER_32B,
                                             .write_dst = EV_DST_ONCHIP,
                                             .write_enabled = true);
    const uint32_t flags = static_cast<uint32_t>(ev.value) |
                           CP_EVENT_WRITE7_0_CLEAR_RENDER_RESOURCE;
    // TU_ONCHIP_CB_RESLIST_OVERFLOW == 5 (tu_common.h enum tu_onchip_addr).
    constexpr uint32_t kOnchipCbReslistOverflow = 5u;
    const uint32_t body[4] = {flags, kOnchipCbReslistOverflow, 0u, 0u};
    return writer.pkt7(CP_EVENT_WRITE7, body, 4u);
}

EmitStatus emit_a825_sysmem_resolve_begin(IbWriter &writer, bool resolve_depth_stencil) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    const uint32_t dwords = resolve_depth_stencil ? kA825SysmemResolveBeginDsDwords
                                                  : kA825SysmemResolveBeginColorDwords;
    EmitStatus st = writer.ensure_budget(dwords);
    if (st != EmitStatus::Ok) return st;

    // tu_cmd_buffer.cc:1879-1923 tu6_emit_sysmem_resolves preamble.
    st = emit_event_seq(writer, CCU_CLEAN_COLOR);
    if (st != EmitStatus::Ok) return st;
    if (resolve_depth_stencil) {
        st = emit_event_seq(writer, CCU_CLEAN_DEPTH);
        if (st != EmitStatus::Ok) return st;
    }
    st = emit_event_seq(writer, CACHE_INVALIDATE7);
    if (st != EmitStatus::Ok) return st;
    return emit_wfi_seq(writer);
}

EmitStatus emit_a825_sysmem_unresolve_begin(IbWriter &writer) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    EmitStatus st = writer.ensure_budget(kA825SysmemUnresolveBeginDwords);
    if (st != EmitStatus::Ok) return st;

    // tu_cmd_buffer.cc:1926-1940 tu6_emit_sysmem_unresolves preamble.
    st = emit_event_seq(writer, CCU_CLEAN_COLOR);
    if (st != EmitStatus::Ok) return st;
    st = emit_event_seq(writer, CACHE_INVALIDATE7);
    if (st != EmitStatus::Ok) return st;
    return emit_wfi_seq(writer);
}

EmitStatus emit_a825_sysmem_unresolve_end(IbWriter &writer, bool unresolve_ds) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    const uint32_t dwords = unresolve_ds ? kA825SysmemUnresolveEndDsDwords
                                         : kA825SysmemUnresolveEndColorDwords;
    EmitStatus st = writer.ensure_budget(dwords);
    if (st != EmitStatus::Ok) return st;

    // tu_cmd_buffer.cc:1941-1966 tu6_emit_sysmem_unresolves epilogue: clean color, invalidate
    // color, [clean depth, invalidate depth when the unresolve has depth/stencil], WFI.
    st = emit_event_seq(writer, CCU_CLEAN_COLOR);
    if (st != EmitStatus::Ok) return st;
    st = emit_event_seq(writer, CCU_INVALIDATE_COLOR);
    if (st != EmitStatus::Ok) return st;
    if (unresolve_ds) {
        st = emit_event_seq(writer, CCU_CLEAN_DEPTH);
        if (st != EmitStatus::Ok) return st;
        st = emit_event_seq(writer, CCU_INVALIDATE_DEPTH);
        if (st != EmitStatus::Ok) return st;
    }
    return emit_wfi_seq(writer);
}

} // namespace nm::pm4::a825
