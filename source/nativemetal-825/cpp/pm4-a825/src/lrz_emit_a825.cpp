// SPDX-License-Identifier: BSD-2-Clause-Patent
// A825 LRZ enable path. See lrz_emit_a825.hpp for the Mesa line map and the honest boundary.
#include "pm4_a825/lrz_emit_a825.hpp"

#include "pm4_a825/mesa_a825_regs.hpp"
#include "pm4_a825/pm4_a825_hw.h"

namespace nm::pm4::a825 {

namespace {

// A825LrzDir mirrors enum a6xx_lrz_dir_status (a6xx.xml.h:95-97). If Mesa renumbers it, these
// fail at compile time instead of silently writing a wrong direction.
static_assert(static_cast<uint32_t>(A825LrzDir::Le) == LRZ_DIR_LE, "LRZ_DIR_LE drift");
static_assert(static_cast<uint32_t>(A825LrzDir::Ge) == LRZ_DIR_GE, "LRZ_DIR_GE drift");
static_assert(static_cast<uint32_t>(A825LrzDir::Invalid) == LRZ_DIR_INVALID, "LRZ_DIR_INVALID drift");

bool view_fields_fit(const A825LrzViewInfoPlan &plan) {
    return plan.base_layer <= kA825LrzViewFieldMax && plan.layer_count <= kA825LrzViewFieldMax &&
           plan.base_mip_level <= kA825LrzViewMipMax;
}

bool cntl_fields_fit(const A825LrzCntlPlan &plan) {
    return static_cast<uint32_t>(plan.dir) <= 3u && plan.z_func <= 7u;
}

// enum a6xx_depth_format is 3 bits (GRAS_LRZ_DEPTH_BUFFER_INFO.depth_format, a6xx-pack.xml.h:46541).
bool depth_format_fits(const A825LrzBufferPlan &plan) {
    return plan.depth_format <= 7u;
}

uint32_t lrz_event_raw(A825LrzEvent event) {
    switch (event) {
    case A825LrzEvent::Clear:
        return LRZ_CLEAR;
    case A825LrzEvent::Flip:
        return LRZ_FLIP_BUFFER;
    case A825LrzEvent::CacheFlush:
        return LRZ_CACHE_FLUSH;
    case A825LrzEvent::CacheClean:
        return CACHE_CLEAN;
    }
    return 0xFFFFFFFFu; // unreachable for a valid enum
}

// tu_cmd_buffer.cc:165-186 tu_emit_raw_event_write<A7XX-> (needs_seqno = false for all three).
EmitStatus emit_event_seq(IbWriter &writer, A825LrzEvent event) {
    const uint32_t body[1] = {
        CP_EVENT_WRITE7_0_EVENT(static_cast<vgt_event_type>(lrz_event_raw(event))) |
            CP_EVENT_WRITE7_0_WRITE_SRC(EV_WRITE_USER_32B) |
            CP_EVENT_WRITE7_0_WRITE_DST(EV_DST_RAM),
    };
    return writer.pkt7(CP_EVENT_WRITE7, body, 1u);
}

} // namespace

EmitStatus emit_a825_lrz_cntl(IbWriter &writer, const A825LrzCntlPlan &plan) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    if (!cntl_fields_fit(plan)) return EmitStatus::InvalidArgument;
    // tu_lrz.cc:174-196: on A7XX+ the two "wrong direction / fast clear" bits live in
    // GRAS_LRZ_CNTL2, and CNTL is emitted with them cleared.
    const fd_reg_pair cntl =
        GRAS_LRZ_CNTL(A8XX, .enable = plan.enable, .lrz_write = plan.lrz_write,
                      .z_write_enable = plan.z_write_enable,
                      .z_bounds_enable = plan.z_bounds_enable,
                      .dir = static_cast<a6xx_lrz_dir_status>(plan.dir),
                      .dir_write = plan.dir_write,
                      .z_func = static_cast<adreno_compare_func>(plan.z_func));
    const fd_reg_pair cntl2 = GRAS_LRZ_CNTL2(A8XX, .disable_on_wrong_dir = plan.disable_on_wrong_dir,
                                             .fc_enable = plan.fc_enable);
    EmitStatus st = writer.ensure_budget(kA825LrzCntlDwords);
    if (st != EmitStatus::Ok) return st;
    st = writer.reg32(cntl);
    if (st != EmitStatus::Ok) return st;
    return writer.reg32(cntl2);
}

EmitStatus emit_a825_lrz_view_info(IbWriter &writer, const A825LrzViewInfoPlan &plan) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    if (!view_fields_fit(plan)) return EmitStatus::InvalidArgument;
    const fd_reg_pair info = A6XX_GRAS_LRZ_VIEW_INFO(.base_layer = plan.base_layer,
                                                     .layer_count = plan.layer_count,
                                                     .base_mip_level = plan.base_mip_level);
    return writer.reg32(info);
}

EmitStatus emit_a825_lrz_view_info_invalid(IbWriter &writer) {
    A825LrzViewInfoPlan plan;
    plan.base_layer = kA825LrzViewFieldMax;
    plan.layer_count = kA825LrzViewFieldMax;
    plan.base_mip_level = kA825LrzViewMipMax;
    return emit_a825_lrz_view_info(writer, plan);
}

EmitStatus emit_a825_lrz_buffer(IbWriter &writer, const A825LrzBufferPlan &plan) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    if (!depth_format_fits(plan)) return EmitStatus::InvalidArgument;
    // tu_lrz.cc:113-160 tu6_emit_lrz_buffer<A8XX>: the same eight (reg,value) pairs are emitted for
    // a real image and for the null image (the null branch is the same registers, all zero).
    const fd_reg_pair base[2] = {GRAS_LRZ_BUFFER_BASE(A8XX, .qword = plan.lrz_iova)};
    const fd_reg_pair fc[2] = {A6XX_GRAS_LRZ_FAST_CLEAR_BUFFER_BASE(.qword = plan.lrz_fc_iova)};
    if (base[0].reg == 0u || base[1].reg != 0u || !base[0].is_address) {
        return EmitStatus::InvalidArgument;
    }
    if (fc[0].reg == 0u || fc[1].reg != 0u || !fc[0].is_address) {
        return EmitStatus::InvalidArgument;
    }
    const fd_reg_pair pitch =
        GRAS_LRZ_BUFFER_PITCH(A8XX, .pitch = plan.pitch, .array_pitch = plan.array_pitch);
    const fd_reg_pair depth = GRAS_LRZ_DEPTH_BUFFER_INFO(
        A8XX, .depth_format = static_cast<a6xx_depth_format>(plan.depth_format));
    const fd_reg_pair cb = GRAS_LRZ_CB_CNTL(A8XX, .double_buffer_pitch = plan.double_buffer_pitch);
    const fd_reg_pair slice =
        GRAS_LRZ_BUFFER_SLICE_PITCH(A8XX, .dword = plan.slice_pitch);
    if (pitch.reg == 0u || depth.reg == 0u || cb.reg == 0u || slice.reg == 0u) {
        return EmitStatus::InvalidArgument;
    }

    std::pair<uint32_t, uint32_t> pairs[8];
    pairs[0] = std::make_pair(base[0].reg, static_cast<uint32_t>(base[0].value));
    pairs[1] = std::make_pair(base[0].reg + 1u, static_cast<uint32_t>(base[0].value >> 32));
    pairs[2] = std::make_pair(pitch.reg, static_cast<uint32_t>(pitch.value));
    pairs[3] = std::make_pair(fc[0].reg, static_cast<uint32_t>(fc[0].value));
    pairs[4] = std::make_pair(fc[0].reg + 1u, static_cast<uint32_t>(fc[0].value >> 32));
    pairs[5] = std::make_pair(depth.reg, static_cast<uint32_t>(depth.value));
    pairs[6] = std::make_pair(cb.reg, static_cast<uint32_t>(cb.value));
    pairs[7] = std::make_pair(slice.reg, static_cast<uint32_t>(slice.value));
    return writer.context_reg_bunch(pairs, 8u);
}

EmitStatus emit_a825_lrz_event(IbWriter &writer, A825LrzEvent event) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    if (event != A825LrzEvent::Clear && event != A825LrzEvent::Flip &&
        event != A825LrzEvent::CacheFlush && event != A825LrzEvent::CacheClean) {
        return EmitStatus::InvalidArgument;
    }
    return emit_event_seq(writer, event);
}

EmitStatus emit_a825_lrz_depth_clear(IbWriter &writer, float depth_clear_value) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    const fd_reg_pair clear = GRAS_LRZ_DEPTH_CLEAR(A8XX, .gras_lrz_depth_clear = depth_clear_value);
    return writer.reg32(clear);
}

EmitStatus emit_a825_lrz_clear_then_flush(IbWriter &writer) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    EmitStatus st = writer.ensure_budget(kA825LrzClearFlushDwords);
    if (st != EmitStatus::Ok) return st;
    st = emit_event_seq(writer, A825LrzEvent::Clear);
    if (st != EmitStatus::Ok) return st;
    return emit_event_seq(writer, A825LrzEvent::CacheFlush);
}

EmitStatus emit_a825_disable_lrz_via_depth_view(IbWriter &writer) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    EmitStatus st = writer.ensure_budget(kA825LrzDisableViaViewDwords);
    if (st != EmitStatus::Ok) return st;
    // tu_lrz.cc:197-215, in this exact order: invalid view, then CNTL(enable, disable_on_wrong_dir),
    // then LRZ_CLEAR and LRZ_FLUSH.
    st = emit_a825_lrz_view_info_invalid(writer);
    if (st != EmitStatus::Ok) return st;
    A825LrzCntlPlan cntl;
    cntl.enable = true;
    cntl.disable_on_wrong_dir = true;
    st = emit_a825_lrz_cntl(writer, cntl);
    if (st != EmitStatus::Ok) return st;
    return emit_a825_lrz_clear_then_flush(writer);
}

EmitStatus emit_a825_lrz_tiling_begin(IbWriter &writer, const A825LrzViewInfoPlan &view,
                                      const A825LrzCntlPlan &cntl,
                                      const A825LrzBufferPlan &buffer, float depth_clear_value) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    EmitStatus st = writer.ensure_budget(kA825LrzTilingBeginDwords);
    if (st != EmitStatus::Ok) return st;
    // tu_lrz.cc:534-600, the fast_clear + gpu_dir_tracking path: the buffer descriptor comes first,
    // then the view, the CNTL pair, the depth clear value and finally LRZ_CLEAR.
    st = emit_a825_lrz_buffer(writer, buffer);
    if (st != EmitStatus::Ok) return st;
    st = emit_a825_lrz_view_info(writer, view);
    if (st != EmitStatus::Ok) return st;
    st = emit_a825_lrz_cntl(writer, cntl);
    if (st != EmitStatus::Ok) return st;
    st = emit_a825_lrz_depth_clear(writer, depth_clear_value);
    if (st != EmitStatus::Ok) return st;
    return emit_a825_lrz_event(writer, A825LrzEvent::Clear);
}

} // namespace nm::pm4::a825
