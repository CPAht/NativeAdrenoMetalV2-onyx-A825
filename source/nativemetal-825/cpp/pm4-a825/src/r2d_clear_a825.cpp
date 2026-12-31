// SPDX-License-Identifier: BSD-2-Clause-Patent
// Adreno 825 (0x44030000) r2d buffer-clear emitter implementation.
// See r2d_clear_a825.hpp for the Mesa line map and the deliberate scope limits.
#include "pm4_a825/r2d_clear_a825.hpp"

#include <cmath>

namespace nm::pm4::a825 {

namespace {

constexpr uint64_t kVaInputBits = 49u; // NM_A825_VA_INPUT_BITS mirrors blit_emit_a825

bool va_ok(uint64_t va) {
    return (va >> kVaInputBits) == 0u && (va & 3u) == 0u;
}

bool setup_ok(const A825R2dSetup &s) {
    if (s.color_format > kA825R2dMaxFormat) return false;
    if (s.ifmt > 7u) return false;       // R2D_UNORM8(0)..R2D_INT32(7), 3-bit field
    if (s.ifmt_type > 2u) return false;  // FLOAT/UINT/SINT
    if (s.mask > 0xFu) return false;
    if (s.rotate > 7u) return false;     // 3-bit field
    return true;
}

bool dst_ok(const A825R2dDst &d) {
    if (d.color_format > kA825R2dMaxFormat) return false;
    if (d.color_swap > kA825R2dMaxSwap) return false;
    if (d.pitch_bytes > kA825R2dMaxPitch) return false;
    return va_ok(d.base);
}

bool rect_ok(const A825R2dRect &r) {
    if (r.x0 > r.x1 || r.y0 > r.y1) return false; // inverted rect
    if (r.x1 > kA825R2dMaxCoord || r.y1 > kA825R2dMaxCoord) return false;
    return true;
}

EmitStatus emit_reg_pair(IbWriter &w, const fd_reg_pair &r) {
    return w.reg32(r);
}

} // namespace

float a825_quantize_unorm16(float v) {
    if (!(v > 0.0f)) return 0.0f;   // also catches NaN
    const float m = 65535.0f;
    float q = std::nearbyint(v * m);
    if (q > m) q = m;
    return q / m;
}

uint32_t a825_z16_clear_dword(float depth) {
    return fui(a825_quantize_unorm16(depth));
}

EmitStatus emit_a825_r2d_setup(IbWriter &writer, const A825R2dSetup &setup) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    if (!setup_ok(setup)) return EmitStatus::InvalidArgument;

    EmitStatus st = writer.ensure_budget(kA825R2dSetupDwords);
    if (st != EmitStatus::Ok) return st;

    // RB_A2D_PIXEL_CNTL: DISABLED unless the caller asked for the D24S8 partial-clear blend.
    struct A6XX_RB_A2D_PIXEL_CNTL pc{};
    pc.pixel_op = PIXEL_OP_DISABLED;
    pc.color_src_factor = FACTOR_ZERO;
    pc.color_dst_factor = FACTOR_ZERO;
    pc.alpha_src_factor = FACTOR_ZERO;
    pc.alpha_dst_factor = FACTOR_ZERO;
    st = emit_reg_pair(writer, pack_A6XX_RB_A2D_PIXEL_CNTL(pc));
    if (st != EmitStatus::Ok) return st;

    // RB_A2D_BLT_CNTL (0x8c00) and GRAS_A2D_BLT_CNTL (0x8500) carry the same bit layout.
    struct A6XX_RB_A2D_BLT_CNTL rb{};
    rb.rotate = static_cast<enum a6xx_rotation>(setup.rotate);
    rb.solid_color = setup.solid_color;
    rb.color_format = static_cast<enum a6xx_format>(setup.color_format);
    rb.scissor = setup.scissor;
    rb.is_src_yuv = setup.is_src_yuv;
    rb.mask = setup.mask;
    rb.ifmt = static_cast<enum a6xx_2d_ifmt>(setup.ifmt);
    const fd_reg_pair rb_pair = pack_A6XX_RB_A2D_BLT_CNTL(rb);
    st = emit_reg_pair(writer, rb_pair);
    if (st != EmitStatus::Ok) return st;

    struct __GRAS_A2D_BLT_CNTL gr{};
    gr.rotate = static_cast<enum a6xx_rotation>(setup.rotate);
    gr.solid_color = setup.solid_color;
    gr.color_format = static_cast<enum a6xx_format>(setup.color_format);
    gr.scissor = setup.scissor;
    gr.is_src_yuv = setup.is_src_yuv;
    gr.mask = setup.mask;
    gr.ifmt = static_cast<enum a6xx_2d_ifmt>(setup.ifmt);
    const fd_reg_pair gr_pair = __GRAS_A2D_BLT_CNTL<A8XX>(gr);
    st = emit_reg_pair(writer, gr_pair);
    if (st != EmitStatus::Ok) return st;

    // TPL1_A2D_BLT_CNTL: A7XX+ only, raw_copy = 0, type = 2D.
    struct __TPL1_A2D_BLT_CNTL tp{};
    tp.raw_copy = false;
    tp.type = A6XX_TEX_2D;
    st = emit_reg_pair(writer, __TPL1_A2D_BLT_CNTL<A8XX>(tp));
    if (st != EmitStatus::Ok) return st;

    // SP_A2D_OUTPUT_INFO (A7XX naming; the A8XX variant shares the layout).
    struct __SP_A2D_OUTPUT_INFO sp{};
    sp.half_precision = setup.half_precision;
    sp.ifmt_type = static_cast<enum a6xx_sp_a2d_output_ifmt_type>(setup.ifmt_type);
    sp.color_format = static_cast<enum a6xx_format>(setup.color_format);
    sp.srgb = setup.srgb;
    sp.mask = setup.mask;
    return emit_reg_pair(writer, __SP_A2D_OUTPUT_INFO<A8XX>(sp));
}

EmitStatus emit_a825_r2d_clear_color(IbWriter &writer, const uint32_t values[4]) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    if (!values) return EmitStatus::InvalidArgument;

    EmitStatus st = writer.ensure_budget(kA825R2dClearColorDwords);
    if (st != EmitStatus::Ok) return st;
    return writer.pkt4(REG_A6XX_RB_A2D_CLEAR_COLOR_DW0, values, 4u);
}

EmitStatus emit_a825_r2d_dst_buffer(IbWriter &writer, const A825R2dDst &dst) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    if (!dst_ok(dst)) return EmitStatus::InvalidArgument;

    EmitStatus st = writer.ensure_budget(kA825R2dDstBufferDwords);
    if (st != EmitStatus::Ok) return st;

    struct A6XX_RB_A2D_DEST_BUFFER_INFO di{};
    di.color_format = static_cast<enum a6xx_format>(dst.color_format);
    di.color_swap = static_cast<enum a3xx_color_swap>(dst.color_swap);
    di.srgb = dst.srgb;
    st = emit_reg_pair(writer, pack_A6XX_RB_A2D_DEST_BUFFER_INFO(di));
    if (st != EmitStatus::Ok) return st;

    // 64-bit register: the pack struct only carries the (zero) low pattern, the address comes in
    // through reg64() exactly like tu_cs_emit_qw().
    struct A6XX_RB_A2D_DEST_BUFFER_BASE ba{};
    st = writer.reg64(pack_A6XX_RB_A2D_DEST_BUFFER_BASE(ba), dst.base);
    if (st != EmitStatus::Ok) return st;

    struct A6XX_RB_A2D_DEST_BUFFER_PITCH pi{};
    pi.rb_a2d_dest_buffer_pitch = dst.pitch_bytes;
    return emit_reg_pair(writer, pack_A6XX_RB_A2D_DEST_BUFFER_PITCH(pi));
}

EmitStatus emit_a825_r2d_coords(IbWriter &writer, const A825R2dRect &rect) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    if (!rect_ok(rect)) return EmitStatus::InvalidArgument;

    EmitStatus st = writer.ensure_budget(kA825R2dCoordsDwords);
    if (st != EmitStatus::Ok) return st;

    struct __GRAS_A2D_DEST_TL tl{};
    tl.x = rect.x0;
    tl.y = rect.y0;
    st = emit_reg_pair(writer, __GRAS_A2D_DEST_TL<A8XX>(tl));
    if (st != EmitStatus::Ok) return st;

    struct __GRAS_A2D_DEST_BR br{};
    br.x = rect.x1;
    br.y = rect.y1;
    return emit_reg_pair(writer, __GRAS_A2D_DEST_BR<A8XX>(br));
}

EmitStatus emit_a825_r2d_blit(IbWriter &writer, uint32_t op) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    if (op > 3u) return EmitStatus::InvalidArgument; // BLIT_OP_FILL/COPY/SCALE/SCALE_3D

    EmitStatus st = writer.ensure_budget(kA825R2dBlitDwords);
    if (st != EmitStatus::Ok) return st;
    return writer.pkt7(CP_BLIT, &op, 1u);
}

EmitStatus emit_a825_r2d_buffer_clear(IbWriter &writer, const A825R2dBufferClear &clear) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    // validate everything before any write so a refusal leaves the IB untouched
    if (!setup_ok(clear.setup) || !dst_ok(clear.dst) || !rect_ok(clear.rect))
        return EmitStatus::InvalidArgument;

    EmitStatus st = writer.ensure_budget(kA825R2dBufferClearDwords);
    if (st != EmitStatus::Ok) return st;

    st = emit_a825_r2d_setup(writer, clear.setup);
    if (st != EmitStatus::Ok) return st;
    st = emit_a825_r2d_clear_color(writer, clear.clear);
    if (st != EmitStatus::Ok) return st;
    st = emit_a825_r2d_dst_buffer(writer, clear.dst);
    if (st != EmitStatus::Ok) return st;
    st = emit_a825_r2d_coords(writer, clear.rect);
    if (st != EmitStatus::Ok) return st;
    return emit_a825_r2d_blit(writer, BLIT_OP_SCALE);
}

EmitStatus emit_a825_lrz_clear(IbWriter &writer, const A825LrzClear &clear) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    if (clear.buffers == 0u || clear.buffers > 2u) return EmitStatus::InvalidArgument;
    if (clear.lrz_pitch == 0u) return EmitStatus::InvalidArgument;
    if (clear.lrz_height == 0u) return EmitStatus::InvalidArgument;
    // Mesa passes lrz_pitch * 2 as the byte pitch; it has to survive the >>6 packing.
    if (clear.lrz_pitch > (kA825R2dMaxPitch / 2u)) return EmitStatus::InvalidArgument;
    if (clear.lrz_height - 1u > kA825R2dMaxCoord) return EmitStatus::InvalidArgument;
    if (!va_ok(clear.lrz_va)) return EmitStatus::InvalidArgument;
    if (clear.buffers > 1u) {
        if (clear.lrz_buffer_size == 0u) return EmitStatus::InvalidArgument;
        if (!va_ok(clear.lrz_va + clear.lrz_buffer_size)) return EmitStatus::InvalidArgument;
    }

    EmitStatus st = writer.ensure_budget(clear.buffers * kA825R2dBufferClearDwords);
    if (st != EmitStatus::Ok) return st;

    for (uint32_t i = 0; i < clear.buffers; i++) {
        A825R2dBufferClear bc;
        bc.setup.color_format = FMT6_16_UNORM;
        bc.setup.ifmt = R2D_FLOAT32;
        bc.setup.ifmt_type = OUTPUT_IFMT_2D_FLOAT;
        bc.setup.solid_color = true;
        bc.setup.scissor = false;
        bc.setup.is_src_yuv = false;
        bc.setup.srgb = false;
        bc.setup.half_precision = false;
        bc.setup.mask = 0xFu;

        bc.dst.color_format = FMT6_16_UNORM;
        bc.dst.color_swap = WZYX;
        bc.dst.srgb = false;
        bc.dst.base = clear.lrz_va + (uint64_t)i * clear.lrz_buffer_size;
        bc.dst.pitch_bytes = clear.lrz_pitch * 2u;

        bc.rect.x0 = 0;
        bc.rect.y0 = 0;
        bc.rect.x1 = clear.lrz_pitch - 1u;
        bc.rect.y1 = clear.lrz_height - 1u;

        for (unsigned k = 0; k < 4; k++) bc.clear[k] = clear.clear[k];

        st = emit_a825_r2d_buffer_clear(writer, bc);
        if (st != EmitStatus::Ok) return st;
    }
    return EmitStatus::Ok;
}

} // namespace nm::pm4::a825
