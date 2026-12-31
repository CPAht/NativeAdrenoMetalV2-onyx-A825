// SPDX-License-Identifier: BSD-2-Clause-Patent
// Adreno 825 (0x44030000) resolve / store blit PM4 emitter implementation.
// Line-by-line port of Mesa 85fda3b36405 tu_clear_blit.cc / tu_image.cc / tu_cmd_buffer.cc;
// see blit_emit_a825.hpp for the function/line map and scope limits.
#include "pm4_a825/blit_emit_a825.hpp"

#include <bit>

namespace nm::pm4::a825 {

namespace {

constexpr uint32_t kMaxCoord = 0x3FFFu;   // 14-bit x/y fields in RB_RESOLVE_CNTL_1/2
constexpr uint32_t kMaxPitch = 0x3FFFFFu; // (pitch >> 6) must fit 16 bits in the pack macro

bool valid_va(uint64_t va) {
    return (va >> NM_A825_VA_INPUT_BITS) == 0u && (va & 3u) == 0u;
}

bool valid_pitch(uint32_t pitch) {
    return (pitch & 63u) == 0u && pitch <= kMaxPitch;
}

bool valid_samples(uint32_t samples) {
    return samples == 1u || samples == 2u || samples == 4u || samples == 8u;
}

EmitStatus emit_pkt7_1(IbWriter &w, enum adreno_pm4_type3_packets opcode, uint32_t value) {
    return w.pkt7(opcode, &value, 1u);
}

// tu_emit_raw_event_write<A7XX+> with needs_seqno = false (freedreno_gpu_event.h A7XX+
// rows: CCU_RESOLVE and CCU_END_RESOLVE_GROUP both map to {raw_event, false}).
EmitStatus emit_event_seq(IbWriter &w, enum vgt_event_type event) {
    const fd_reg_pair r = CP_EVENT_WRITE7_0(.event = event, .write_src = EV_WRITE_USER_32B,
                                            .write_dst = EV_DST_RAM, .write_enabled = false);
    return emit_pkt7_1(w, CP_EVENT_WRITE7, static_cast<uint32_t>(r.value));
}

// tu_image.h tu_fdl_view_depth / tu_fdl_view_stencil: pkt_field_set(COLOR_FORMAT, ...).
uint32_t set_resolve_color_format(uint32_t info, enum a6xx_format fmt) {
    return (info & ~A6XX_RB_RESOLVE_SYSTEM_BUFFER_INFO_COLOR_FORMAT__MASK) |
           A6XX_RB_RESOLVE_SYSTEM_BUFFER_INFO_COLOR_FORMAT(fmt);
}

} // namespace

// tu_clear_blit.cc:2282-2315 event_blit_setup.
EmitStatus emit_a825_blit_setup(IbWriter &writer, const A825BlitSetup &setup) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    const uint32_t type = static_cast<uint32_t>(setup.type);
    if (!valid_samples(setup.samples)) return EmitStatus::InvalidArgument;
    if (type > static_cast<uint32_t>(A825BlitEvent::Load)) return EmitStatus::InvalidArgument;
    if (setup.clear_mask > 0xFu) return EmitStatus::InvalidArgument;
    if (setup.buffer_id > 0xFu) return EmitStatus::InvalidArgument;

    EmitStatus st = writer.ensure_budget(kA825BlitSetupDwords);
    if (st != EmitStatus::Ok) return st;

    const auto msaa = static_cast<enum a3xx_msaa_samples>(std::countr_zero(setup.samples));
    st = writer.reg32(A6XX_RB_RESOLVE_GMEM_BUFFER_INFO(.samples = msaa, .dword = 0u, .unknown = 0u));
    if (st != EmitStatus::Ok) return st;

    // tu_cs_emit_pkt4(cs, REG_A6XX_RB_RESOLVE_CNTL_0, 1); tu_cs_emit(cs, 0);
    const uint32_t zero = 0u;
    st = writer.pkt4(REG_A6XX_RB_RESOLVE_CNTL_0, &zero, 1u);
    if (st != EmitStatus::Ok) return st;

    return writer.reg32(A6XX_RB_RESOLVE_OPERATION(
        .type = static_cast<enum a6xx_blit_event_type>(type),
        .sample_0 = setup.is_int || setup.is_depth_or_stencil,
        .depth = setup.is_depth_or_stencil,
        .clear_mask = setup.clear_mask,
        .buffer_id = setup.buffer_id));
}

// tu_clear_blit.cc:5504-5506: RB_RESOLVE_CLEAR_COLOR_DW0..3 (4-dword pkt4).
EmitStatus emit_a825_blit_clear_color(IbWriter &writer, const uint32_t values[4]) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    if (!values) return EmitStatus::InvalidArgument;
    EmitStatus st = writer.ensure_budget(kA825BlitClearColorDwords);
    if (st != EmitStatus::Ok) return st;
    return writer.pkt4(REG_A6XX_RB_RESOLVE_CLEAR_COLOR_DW0, values, 4u);
}

// tu_cmd_buffer.cc:1095-1127 tu6_emit_blit_scissor.
EmitStatus emit_a825_blit_scissor(IbWriter &writer, uint32_t gmem_align_w, uint32_t gmem_align_h,
                                  uint32_t x, uint32_t y, uint32_t w, uint32_t h, bool align) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    if (gmem_align_w == 0u || (gmem_align_w & (gmem_align_w - 1u)) != 0u ||
        gmem_align_h == 0u || (gmem_align_h & (gmem_align_h - 1u)) != 0u) {
        return EmitStatus::InvalidArgument;
    }
    // Empty render area: tu6_emit_blit_scissor returns without emitting (Mesa comment:
    // empty render areas are forced to the sysmem path by use_sysmem_rendering()).
    if (w == 0u || h == 0u) return EmitStatus::Ok;
    if (x > kMaxCoord || y > kMaxCoord || x + w - 1u > kMaxCoord || y + h - 1u > kMaxCoord) {
        return EmitStatus::InvalidArgument;
    }

    uint32_t x1 = x, y1 = y;
    uint32_t x2 = x1 + w - 1u, y2 = y1 + h - 1u;
    if (align) {
        x1 &= ~(gmem_align_w - 1u);
        y1 &= ~(gmem_align_h - 1u);
        x2 = ((x2 + 1u + gmem_align_w - 1u) & ~(gmem_align_w - 1u)) - 1u;
        y2 = ((y2 + 1u + gmem_align_h - 1u) & ~(gmem_align_h - 1u)) - 1u;
    }
    if (x2 > kMaxCoord || y2 > kMaxCoord) return EmitStatus::InvalidArgument;

    const fd_reg_pair a = A6XX_RB_RESOLVE_CNTL_1(.x = x1, .y = y1);
    const fd_reg_pair b = A6XX_RB_RESOLVE_CNTL_2(.x = x2, .y = y2);
    if (b.reg != a.reg + 1u) return EmitStatus::InvalidArgument;

    EmitStatus st = writer.ensure_budget(kA825BlitScissorDwords);
    if (st != EmitStatus::Ok) return st;
    const uint32_t vals[2] = {static_cast<uint32_t>(a.value), static_cast<uint32_t>(b.value)};
    return writer.pkt4(a.reg, vals, 2u);
}

// tu_clear_blit.cc:2341-2390 event_blit_run + tu_image.cc:153-169 tu_cs_image_ref_2d /
// tu_cs_image_flag_ref.
EmitStatus emit_a825_blit_dst(IbWriter &writer, const A825BlitDstView &view, uint32_t layer,
                              bool separate_stencil, const A825BlitGmemBase &gmem) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    if (separate_stencil && !view.is_d32s8) return EmitStatus::InvalidArgument;

    // ---- validate + precompute everything before ensure_budget() ---------------------
    uint32_t info_vals[4];
    uint32_t fvals[3] = {0u, 0u, 0u};
    const bool emit_flag = !view.is_d32s8 || !separate_stencil;

    if (view.is_d32s8) {
        if (!separate_stencil) {
            // tu_fdl_view_depth(view, RB_RESOLVE_SYSTEM_BUFFER_INFO) + depth addr/pitch + flag ref
            if (!valid_va(view.depth_addr) || !valid_pitch(view.depth_pitch) ||
                !valid_va(view.ubwc_addr) || !valid_va(view.ubwc_layer_size)) {
                return EmitStatus::InvalidArgument;
            }
            info_vals[0] = set_resolve_color_format(view.system_buffer_info, FMT6_32_FLOAT);
            info_vals[1] = static_cast<uint32_t>(view.depth_addr);
            info_vals[2] = static_cast<uint32_t>(view.depth_addr >> 32);
            info_vals[3] =
                static_cast<uint32_t>(A6XX_RB_A2D_DEST_BUFFER_PITCH(.rb_a2d_dest_buffer_pitch = view.depth_pitch, .dword = 0u, .unknown = 0u).value);
        } else {
            // tu_fdl_view_stencil(...) & ~FLAGS + stencil addr + RB_RESOLVE_SYSTEM_BUFFER_PITCH
            if (!valid_va(view.stencil_addr) || !valid_pitch(view.stencil_pitch)) {
                return EmitStatus::InvalidArgument;
            }
            info_vals[0] = set_resolve_color_format(view.system_buffer_info, FMT6_8_UINT) &
                           ~A6XX_RB_RESOLVE_SYSTEM_BUFFER_INFO_FLAGS;
            info_vals[1] = static_cast<uint32_t>(view.stencil_addr);
            info_vals[2] = static_cast<uint32_t>(view.stencil_addr >> 32);
            info_vals[3] = static_cast<uint32_t>(
                A6XX_RB_RESOLVE_SYSTEM_BUFFER_PITCH(.rb_resolve_system_buffer_pitch = view.stencil_pitch, .dword = 0u, .unknown = 0u).value);
        }
    } else {
        if (!valid_va(view.base_addr) || !valid_va(view.layer_size) ||
            !valid_pitch(view.pitch)) {
            return EmitStatus::InvalidArgument;
        }
        if (layer != 0u && view.layer_size > (UINT64_MAX - view.base_addr) / layer) {
            return EmitStatus::InvalidArgument;
        }
        const uint64_t addr = view.base_addr + view.layer_size * layer;
        if (!valid_va(addr)) return EmitStatus::InvalidArgument;
        info_vals[0] = view.system_buffer_info;
        info_vals[1] = static_cast<uint32_t>(addr);
        info_vals[2] = static_cast<uint32_t>(addr >> 32);
        info_vals[3] = static_cast<uint32_t>(A6XX_RB_A2D_DEST_BUFFER_PITCH(.rb_a2d_dest_buffer_pitch = view.pitch, .dword = 0u, .unknown = 0u).value);
    }

    if (emit_flag) {
        if (!valid_va(view.ubwc_addr) || !valid_va(view.ubwc_layer_size)) {
            return EmitStatus::InvalidArgument;
        }
        if (layer != 0u &&
            view.ubwc_layer_size > (UINT64_MAX - view.ubwc_addr) / layer) {
            return EmitStatus::InvalidArgument;
        }
        const uint64_t faddr = view.ubwc_addr + view.ubwc_layer_size * layer;
        if (!valid_va(faddr)) return EmitStatus::InvalidArgument;
        fvals[0] = static_cast<uint32_t>(faddr);
        fvals[1] = static_cast<uint32_t>(faddr >> 32);
        fvals[2] = view.flag_pitch;
    }

    uint32_t dwords = kA825BlitDstBaseDwords;
    if (emit_flag) dwords += kA825BlitDstFlagDwords;
    if (gmem.present) dwords += kA825BlitDstGmemDwords;

    EmitStatus st = writer.ensure_budget(dwords);
    if (st != EmitStatus::Ok) return st;

    st = writer.pkt4(REG_A6XX_RB_RESOLVE_SYSTEM_BUFFER_INFO, info_vals, 4u);
    if (st != EmitStatus::Ok) return st;

    if (emit_flag) {
        st = writer.pkt4(REG_A6XX_RB_RESOLVE_SYSTEM_FLAG_BUFFER_BASE, fvals, 3u);
        if (st != EmitStatus::Ok) return st;
    }

    if (gmem.present) {
        st = writer.reg32(A6XX_RB_RESOLVE_GMEM_BUFFER_BASE(.dword = gmem.offset));
        if (st != EmitStatus::Ok) return st;
    }

    // tu_emit_event_write<A7XX>(cmd, cs, FD_CCU_RESOLVE) -> raw CCU_RESOLVE event.
    return emit_event_seq(writer, CCU_RESOLVE);
}

// tu_clear_blit.cc:4090-4105 tu_emit_resolve_group (CHIP != A6XX, pending_resolves).
EmitStatus emit_a825_resolve_group_end(IbWriter &writer) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    EmitStatus st = writer.ensure_budget(kA825ResolveGroupEndDwords);
    if (st != EmitStatus::Ok) return st;
    return emit_event_seq(writer, CCU_END_RESOLVE_GROUP);
}

} // namespace nm::pm4::a825
