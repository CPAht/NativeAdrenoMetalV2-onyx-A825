// SPDX-License-Identifier: BSD-2-Clause-Patent
#include "pm4_a825/lrz_begin_a825.hpp"

#include "pm4_a825/r2d_clear_a825.hpp"
#include "pm4_a825/resource_list_emit_a825.hpp"
#include "pm4_a825/store_load_pred_emit_a825.hpp"
#include "pm4_a825/vsc_state_emit_a825.hpp"

namespace nm::pm4::a825 {
namespace {

bool is_aligned4(uint64_t v) { return (v & 3u) == 0u; }

// tu_lrz_cb_begin: the three CP_RESOURCE_LIST packets it can emit, in its own order.
uint32_t cb_begin_count(const A825LrzBeginPlan &plan) {
    return (plan.reuse_previous_state ? 1u : 0u) + (plan.store ? 1u : 0u) + 1u;
}

// The tail every valid branch shares: view info (dir tracking only) + CNTL + DEPTH_CLEAR + event.
uint32_t enable_tail_dwords(const A825LrzBeginPlan &plan) {
    return (plan.gpu_dir_tracking ? kA825LrzViewInfoDwords : 0u) + kA825LrzCntlDwords +
           kA825LrzDepthClearDwords + kA825LrzEventDwords;
}

EmitStatus flip_body(IbWriter &writer, void * /*ctx*/) {
    return emit_a825_lrz_event(writer, A825LrzEvent::Flip);
}

EmitStatus push_step(A825LrzBeginTrace *trace, A825LrzBeginStep step) {
    if (!trace) return EmitStatus::Ok;
    if (trace->count >= sizeof(trace->steps) / sizeof(trace->steps[0])) {
        return EmitStatus::InvalidArgument;
    }
    trace->steps[trace->count++] = step;
    return EmitStatus::Ok;
}

// r2d setup for R32_UINT: fmt FMT6_32_UINT, ifmt R2D_INT32 (pure integer, 32-bit red channel),
// output type UINT (util_format_is_pure_uint). Mesa's format_to_ifmt and the output-type selection
// disagree on int vs uint on purpose; both are transcribed as they are.
A825R2dSetup dirty_fc_setup() {
    A825R2dSetup s;
    s.color_format = FMT6_32_UINT;
    s.ifmt = R2D_INT32;
    s.ifmt_type = OUTPUT_IFMT_2D_UINT;
    s.rotate = ROTATE_0;
    s.solid_color = true;
    s.scissor = false;
    s.is_src_yuv = false;
    s.srgb = false;
    s.half_precision = false;
    s.mask = 0xFu;
    return s;
}

A825R2dDst dirty_fc_dst(uint64_t base) {
    A825R2dDst d;
    d.color_format = FMT6_32_UINT;
    d.color_swap = WZYX;
    d.srgb = false;
    d.base = base;
    d.pitch_bytes = kA825LrzFcPitchBytes;
    return d;
}

A825R2dRect dirty_fc_rect() {
    A825R2dRect r;
    r.x0 = 0;
    r.y0 = 0;
    r.x1 = kA825LrzFcWidthDwords - 1u;
    r.y1 = 0;
    return r;
}

} // namespace

const char *a825_lrz_begin_step_name(A825LrzBeginStep step) {
    switch (step) {
    case A825LrzBeginStep::ResourceList: return "ResourceList";
    case A825LrzBeginStep::LrzBuffer: return "LrzBuffer";
    case A825LrzBeginStep::LrzFlip: return "LrzFlip";
    case A825LrzBeginStep::ViewInfo: return "ViewInfo";
    case A825LrzBeginStep::DisableView: return "DisableView";
    case A825LrzBeginStep::ViewInfoZero: return "ViewInfoZero";
    case A825LrzBeginStep::LrzCntl: return "LrzCntl";
    case A825LrzBeginStep::DepthClear: return "DepthClear";
    case A825LrzBeginStep::ClearEvent: return "ClearEvent";
    case A825LrzBeginStep::SlowClear: return "SlowClear";
    case A825LrzBeginStep::DirtyFc: return "DirtyFc";
    }
    return "?";
}

const char *a825_lrz_begin_finding_name(A825LrzBeginFinding finding) {
    switch (finding) {
    case A825LrzBeginFinding::None: return "None";
    case A825LrzBeginFinding::MissingBufferSetup: return "MissingBufferSetup";
    case A825LrzBeginFinding::SlowClearWithFcEnable: return "SlowClearWithFcEnable";
    case A825LrzBeginFinding::SlowClearBeforeClearEvent: return "SlowClearBeforeClearEvent";
    case A825LrzBeginFinding::DirtyFcWithoutSlowClear: return "DirtyFcWithoutSlowClear";
    case A825LrzBeginFinding::FlipAfterEnable: return "FlipAfterEnable";
    case A825LrzBeginFinding::ResourceListAfterBody: return "ResourceListAfterBody";
    case A825LrzBeginFinding::DisableWithoutZeroView: return "DisableWithoutZeroView";
    case A825LrzBeginFinding::DisableAndEnable: return "DisableAndEnable";
    }
    return "?";
}

// Every finding here is fatal: each one describes a sequence that cannot produce the LRZ state its
// author asked for. There is no "wasted but correct" case in this chain (unlike the FS-load lint).
bool a825_lrz_begin_finding_is_fatal(A825LrzBeginFinding finding) {
    return finding != A825LrzBeginFinding::None;
}

A825LrzBeginReport a825_check_lrz_begin_order(const A825LrzBeginStep *steps, std::size_t count,
                                              bool fc_enable) {
    A825LrzBeginReport report;
    if (!steps || count == 0) return report;
    report.steps = static_cast<uint32_t>(count);

    auto note = [&report](A825LrzBeginFinding finding, std::size_t index) {
        report.fatal++;
        if (report.first_finding == A825LrzBeginFinding::None) {
            report.first_finding = finding;
            report.first_index = index;
        }
    };

    bool saw_buffer = false;
    bool saw_flip = false;
    bool saw_cntl = false;
    bool saw_clear_event = false;
    bool saw_slow_clear = false;
    bool saw_disable = false;
    bool saw_zero_view = false;
    bool saw_enable_tail = false;
    std::size_t last_resource_list = 0;

    for (std::size_t i = 0; i < count; i++) {
        switch (steps[i]) {
        case A825LrzBeginStep::ResourceList:
            last_resource_list = i;
            break;
        case A825LrzBeginStep::LrzBuffer:
            saw_buffer = true;
            break;
        case A825LrzBeginStep::LrzFlip:
            saw_flip = true;
            break;
        case A825LrzBeginStep::ViewInfo:
        case A825LrzBeginStep::LrzCntl:
        case A825LrzBeginStep::DepthClear:
        case A825LrzBeginStep::ClearEvent:
        case A825LrzBeginStep::SlowClear:
        case A825LrzBeginStep::DirtyFc:
            if (!saw_buffer) note(A825LrzBeginFinding::MissingBufferSetup, i);
            if (steps[i] == A825LrzBeginStep::LrzCntl) {
                saw_cntl = true;
                saw_enable_tail = true;
                if (saw_disable) note(A825LrzBeginFinding::DisableAndEnable, i);
                if (!saw_flip && saw_buffer) {
                    // No flip before CNTL. Only a violation when this trace is the non-reuse branch;
                    // the reuse branch never reaches CNTL (it returns after ViewInfo), so a CNTL here
                    // means the flip was dropped.
                    note(A825LrzBeginFinding::FlipAfterEnable, i);
                }
            }
            if (steps[i] == A825LrzBeginStep::ViewInfo && saw_disable) {
                note(A825LrzBeginFinding::DisableAndEnable, i);
            }
            if (steps[i] == A825LrzBeginStep::ClearEvent) saw_clear_event = true;
            if (steps[i] == A825LrzBeginStep::SlowClear) {
                if (fc_enable) note(A825LrzBeginFinding::SlowClearWithFcEnable, i);
                // Mesa only writes FD_LRZ_CLEAR inside the (fast_clear || gpu_dir_tracking) tail, and
                // the slow clear runs when that tail was skipped entirely - so the event is required
                // only when the CNTL was emitted (tu_lrz.cc:573-597).
                if (saw_cntl && !saw_clear_event) {
                    note(A825LrzBeginFinding::SlowClearBeforeClearEvent, i);
                }
                saw_slow_clear = true;
            }
            if (steps[i] == A825LrzBeginStep::DirtyFc && !saw_slow_clear) {
                note(A825LrzBeginFinding::DirtyFcWithoutSlowClear, i);
            }
            break;
        case A825LrzBeginStep::DisableView:
            saw_disable = true;
            break;
        case A825LrzBeginStep::ViewInfoZero:
            saw_zero_view = true;
            break;
        }
    }

    if (saw_disable && !saw_zero_view) {
        note(A825LrzBeginFinding::DisableWithoutZeroView, count - 1);
    }
    (void)saw_enable_tail;
    if (last_resource_list > 0 && last_resource_list >= count) {
        note(A825LrzBeginFinding::ResourceListAfterBody, last_resource_list);
    }
    for (std::size_t i = 0; i < count; i++) {
        if (steps[i] == A825LrzBeginStep::ResourceList && saw_buffer) {
            // a resource list after the LRZ body is L6
            bool buffer_before = false;
            for (std::size_t j = 0; j < i; j++) {
                if (steps[j] == A825LrzBeginStep::LrzBuffer) buffer_before = true;
            }
            if (buffer_before) note(A825LrzBeginFinding::ResourceListAfterBody, i);
        }
    }
    return report;
}

EmitStatus emit_a825_dirty_lrz_fc(IbWriter &writer, uint64_t fc_iova, bool has_bidir) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    if (!is_aligned4(fc_iova)) return EmitStatus::InvalidArgument;

    const A825R2dSetup setup = dirty_fc_setup();
    const uint32_t clear[4] = {0xffffffffu, 0u, 0u, 0u};

    EmitStatus st = emit_a825_r2d_setup(writer, setup);
    if (st != EmitStatus::Ok) return st;
    st = emit_a825_r2d_clear_color(writer, clear);
    if (st != EmitStatus::Ok) return st;

    // fc1
    st = emit_a825_r2d_dst_buffer(writer, dirty_fc_dst(fc_iova + kA825LrzFc1Offset));
    if (st != EmitStatus::Ok) return st;
    st = emit_a825_r2d_coords(writer, dirty_fc_rect());
    if (st != EmitStatus::Ok) return st;
    st = emit_a825_r2d_blit(writer, BLIT_OP_SCALE);
    if (st != EmitStatus::Ok) return st;

    if (!has_bidir) return EmitStatus::Ok;

    // fc2: Mesa re-uses the setup it already wrote (`if constexpr (LRZFC::HAS_BIDIR)`), so only
    // dst + coords + CP_BLIT are repeated.
    st = emit_a825_r2d_dst_buffer(writer, dirty_fc_dst(fc_iova + kA825LrzFc2Offset));
    if (st != EmitStatus::Ok) return st;
    st = emit_a825_r2d_coords(writer, dirty_fc_rect());
    if (st != EmitStatus::Ok) return st;
    return emit_a825_r2d_blit(writer, BLIT_OP_SCALE);
}

uint32_t a825_lrz_begin_dwords(const A825LrzBeginPlan &plan) {
    if (!plan.has_lrz_image) return 0u;
    A825LrzCbBeginPlan cb;
    cb.reuse_previous_state = plan.reuse_previous_state;
    cb.store = plan.store;
    uint32_t n = a825_lrz_cb_begin_dwords(cb);
    n += kA825LrzBufferDwords;
    if (plan.reuse_previous_state) return n + kA825LrzViewInfoDwords;
    n += a825_cond_exec_dwords(kA825LrzEventDwords); // FD_LRZ_FLIP under CB_ENABLED
    if (!plan.valid_at_start) {
        return n + (plan.gpu_dir_tracking ? kA825LrzDisableViaViewDwords : 0u) +
               kA825LrzViewInfoDwords;
    }
    if (plan.fast_clear || plan.gpu_dir_tracking) n += enable_tail_dwords(plan);
    if (!plan.fast_clear) {
        n += plan.layout.buffer_count * kA825R2dBufferClearDwords;
        if (plan.layout.fc_size > 0u) {
            n += plan.has_bidir ? kA825LrzDirtyFcDwords : kA825LrzDirtyFcNoBidirDwords;
        }
    }
    return n;
}

EmitStatus emit_a825_lrz_begin(IbWriter &writer, const A825LrzBeginPlan &plan,
                               A825LrzBeginTrace *trace) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    if (!plan.has_lrz_image) {
        if (trace) trace->count = 0;
        return EmitStatus::Ok; // Mesa: every entry point of the chain returns early
    }
    if (plan.layout.total_size == 0u || plan.layout.pitch == 0u || plan.layout.height == 0u) {
        return EmitStatus::InvalidArgument;
    }
    if (plan.layout.buffer_count == 0u || plan.layout.buffer_count > kA825LrzBufferCount) {
        return EmitStatus::InvalidArgument;
    }
    if (plan.lrz_iova == 0u || !is_aligned4(plan.lrz_iova)) return EmitStatus::InvalidArgument;
    if (!is_aligned4(plan.lrz_fc_iova)) return EmitStatus::InvalidArgument;
    // tu_lrz.cc:551 `assert(lrz->gpu_dir_tracking)` in the reuse branch: refused, not asserted.
    if (plan.reuse_previous_state && !plan.gpu_dir_tracking) return EmitStatus::InvalidArgument;
    if (plan.depth_format > 7u) return EmitStatus::InvalidArgument;
    if (plan.view.layer_count == 0u || plan.view.layer_count > kA825LrzViewFieldMax ||
        plan.view.base_layer > kA825LrzViewFieldMax ||
        plan.view.base_mip_level > kA825LrzViewMipMax) {
        return EmitStatus::InvalidArgument;
    }
    if (plan.layout.fc_size > 0u && plan.lrz_fc_iova == 0u) return EmitStatus::InvalidArgument;

    const uint32_t total = a825_lrz_begin_dwords(plan);
    const EmitStatus budget = writer.ensure_budget(total);
    if (budget != EmitStatus::Ok) return budget;

    const uint32_t before = writer.word_count();
    EmitStatus st = EmitStatus::Ok;

    // 1. tu_lrz_cb_begin: BV(lrz|WRITE) if reusing, BR(overflow-onchip) if storing, then always
    //    BV(fc|LRZ encoding).
    {
        A825LrzCbBeginPlan cb;
        cb.reuse_previous_state = plan.reuse_previous_state;
        cb.store = plan.store;
        cb.lrz_iova = plan.lrz_iova;
        cb.fc_iova = plan.lrz_fc_iova;
        st = emit_a825_lrz_cb_begin(writer, cb);
        if (st != EmitStatus::Ok) return st;
        for (uint32_t k = 0; k < cb_begin_count(plan); k++) {
            st = push_step(trace, A825LrzBeginStep::ResourceList);
            if (st != EmitStatus::Ok) return st;
        }
    }

    // 2. tu6_emit_lrz_buffer.
    {
        A825LrzBufferPlan buffer;
        buffer.lrz_iova = plan.lrz_iova;
        buffer.pitch = plan.layout.pitch * 2u;
        buffer.array_pitch = plan.layout.layer_size;
        buffer.lrz_fc_iova = plan.lrz_fc_iova;
        buffer.depth_format = plan.depth_format;
        buffer.double_buffer_pitch = plan.layout.buffer_size;
        buffer.slice_pitch = plan.layout.slice_pitch;
        st = emit_a825_lrz_buffer(writer, buffer);
        if (st != EmitStatus::Ok) return st;
        st = push_step(trace, A825LrzBeginStep::LrzBuffer);
        if (st != EmitStatus::Ok) return st;
    }

    // 3. reuse: write the view and stop (no flip, no CNTL).
    if (plan.reuse_previous_state) {
        st = emit_a825_lrz_view_info(writer, plan.view);
        if (st != EmitStatus::Ok) return st;
        st = push_step(trace, A825LrzBeginStep::ViewInfo);
        if (st != EmitStatus::Ok) return st;
        return writer.word_count() - before == total ? EmitStatus::Ok : EmitStatus::IoError;
    }

    // 4. FD_LRZ_FLIP on BV only (predicated on CB_ENABLED).
    st = emit_a825_cond_exec_pred(writer, A825PredicateBit::CbEnabled, kA825LrzEventDwords,
                                  &flip_body, nullptr);
    if (st != EmitStatus::Ok) return st;
    st = push_step(trace, A825LrzBeginStep::LrzFlip);
    if (st != EmitStatus::Ok) return st;

    // 5. invalid at start: disable by writing an invalid depth view, then view 0.
    if (!plan.valid_at_start) {
        if (plan.gpu_dir_tracking) {
            st = emit_a825_disable_lrz_via_depth_view(writer);
            if (st != EmitStatus::Ok) return st;
            st = push_step(trace, A825LrzBeginStep::DisableView);
            if (st != EmitStatus::Ok) return st;
        }
        // tu_lrz.cc:590 writes `.dword = 0`, i.e. every field zero - which is NOT a view plan the
        // T2.18 emitter accepts (it refuses layer_count 0). Emit the raw zero dword instead, so the
        // sequence matches Mesa byte for byte.
        const fd_reg_pair zero_view =
            A6XX_GRAS_LRZ_VIEW_INFO(.base_layer = 0u, .layer_count = 0u, .base_mip_level = 0u);
        st = writer.reg32(zero_view);
        if (st != EmitStatus::Ok) return st;
        st = push_step(trace, A825LrzBeginStep::ViewInfoZero);
        if (st != EmitStatus::Ok) return st;
        return writer.word_count() - before == total ? EmitStatus::Ok : EmitStatus::IoError;
    }

    // 6. the enable tail: view info (dir tracking), CNTL, DEPTH_CLEAR, FD_LRZ_CLEAR.
    if (plan.fast_clear || plan.gpu_dir_tracking) {
        if (plan.gpu_dir_tracking) {
            st = emit_a825_lrz_view_info(writer, plan.view);
            if (st != EmitStatus::Ok) return st;
            st = push_step(trace, A825LrzBeginStep::ViewInfo);
            if (st != EmitStatus::Ok) return st;
        }
        A825LrzCntlPlan cntl;
        cntl.enable = true;
        cntl.fc_enable = plan.fast_clear;
        cntl.disable_on_wrong_dir = plan.gpu_dir_tracking;
        st = emit_a825_lrz_cntl(writer, cntl);
        if (st != EmitStatus::Ok) return st;
        st = push_step(trace, A825LrzBeginStep::LrzCntl);
        if (st != EmitStatus::Ok) return st;

        st = emit_a825_lrz_depth_clear(writer, plan.depth_clear_value);
        if (st != EmitStatus::Ok) return st;
        st = push_step(trace, A825LrzBeginStep::DepthClear);
        if (st != EmitStatus::Ok) return st;

        st = emit_a825_lrz_event(writer, A825LrzEvent::Clear);
        if (st != EmitStatus::Ok) return st;
        st = push_step(trace, A825LrzBeginStep::ClearEvent);
        if (st != EmitStatus::Ok) return st;
    }

    // 7. the slow branch: 2 x r2d Z16 clear of the LRZ buffer, then dirty the FC bitmap.
    if (!plan.fast_clear) {
        A825LrzClear lrz;
        lrz.lrz_va = plan.lrz_iova;
        lrz.lrz_buffer_size = plan.layout.buffer_size;
        lrz.buffers = plan.layout.buffer_count;
        lrz.lrz_pitch = plan.layout.pitch;
        lrz.lrz_height = plan.layout.clear_height;
        lrz.clear[0] = a825_z16_clear_dword(plan.depth_clear_value);
        lrz.clear[1] = 0u;
        lrz.clear[2] = 0u;
        lrz.clear[3] = 0u;
        st = emit_a825_lrz_clear(writer, lrz);
        if (st != EmitStatus::Ok) return st;
        st = push_step(trace, A825LrzBeginStep::SlowClear);
        if (st != EmitStatus::Ok) return st;

        if (plan.layout.fc_size > 0u) {
            st = emit_a825_dirty_lrz_fc(writer, plan.lrz_fc_iova, plan.has_bidir);
            if (st != EmitStatus::Ok) return st;
            st = push_step(trace, A825LrzBeginStep::DirtyFc);
            if (st != EmitStatus::Ok) return st;
        }
    }

    const uint32_t written = writer.word_count() - before;
    if (written != total) return EmitStatus::IoError;
    return EmitStatus::Ok;
}

} // namespace nm::pm4::a825
