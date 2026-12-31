// SPDX-License-Identifier: BSD-2-Clause-Patent
// Adreno 825 (0x44030000) sysmem resolve CP_BLIT (2D A2D engine) PM4 emitter implementation.
// Line-by-line port of Mesa 85fda3b36405 tu_clear_blit.cc resolve_sysmem() / r2d_*;
// see resolve_sysmem_emit_a825.hpp for the function/line map and scope limits.
#include "pm4_a825/resolve_sysmem_emit_a825.hpp"

#include <bit>

namespace nm::pm4::a825 {

namespace {

constexpr uint32_t kSrcMaxCoord = 0x3FFFu;   // GRAS_A2D_DEST_TL/BR 14-bit x/y
constexpr uint32_t kSrcTexCoordMax = 0x1FFFFu; // GRAS_A2D_SRC_* 17-bit field (pack assert mask)
constexpr uint32_t kSrcPitchMax = 0x1FFFFFu; // TPL1_A2D_SRC_TEXTURE_PITCH pack assert mask

bool valid_dst_coord(int32_t v) {
    return v >= 0 && static_cast<uint32_t>(v) <= kSrcMaxCoord;
}

bool valid_src_coord(int64_t v) {
    return v >= 0 && static_cast<uint64_t>(v) <= kSrcTexCoordMax;
}

bool valid_rect_coords(int32_t x, int32_t y, uint32_t w, uint32_t h) {
    if (w == 0u || h == 0u) return false;
    if (!valid_dst_coord(x) || !valid_dst_coord(y)) return false;
    const uint64_t x2 = static_cast<uint64_t>(static_cast<uint32_t>(x)) + w - 1u;
    const uint64_t y2 = static_cast<uint64_t>(static_cast<uint32_t>(y)) + h - 1u;
    return x2 <= kSrcMaxCoord && y2 <= kSrcMaxCoord;
}

bool valid_src_rect_coords(int32_t x, int32_t y, uint32_t w, uint32_t h) {
    if (w == 0u || h == 0u) return false;
    const int64_t x2 = static_cast<int64_t>(x) + static_cast<int64_t>(w) - 1;
    const int64_t y2 = static_cast<int64_t>(y) + static_cast<int64_t>(h) - 1;
    return valid_src_coord(x) && valid_src_coord(y) && valid_src_coord(x2) && valid_src_coord(y2);
}

bool valid_src_pitch(uint32_t pitch) { return pitch <= kSrcPitchMax; }

// Layer address base + layer_size * layer must fit the 48-bit VA space without overflow.
bool layer_addr(uint64_t base, uint64_t layer_size, uint32_t layer, uint64_t &out) {
    if ((base >> NM_A825_VA_INPUT_BITS) != 0u || (base & 3u) != 0u) return false;
    if (layer != 0u) {
        if (layer_size != 0u && layer > (~0ull) / layer_size) return false;
        const uint64_t off = layer_size * layer;
        if (base > (~0ull) - off) return false;
        const uint64_t a = base + off;
        if ((a >> NM_A825_VA_INPUT_BITS) != 0u || (a & 3u) != 0u) return false;
        out = a;
        return true;
    }
    out = base;
    return true;
}

// tu_image_view_depth / tu_image_view_stencil field_set helpers.
uint32_t set_color_format(uint32_t info, uint32_t mask, uint32_t shift, enum a6xx_format fmt) {
    return (info & ~mask) | ((static_cast<uint32_t>(fmt) << shift) & mask);
}

EmitStatus emit_pkt7_0(IbWriter &w, enum adreno_pm4_type3_packets opcode) {
    return w.pkt7(opcode, nullptr, 0u);
}

EmitStatus emit_pkt7_1(IbWriter &w, enum adreno_pm4_type3_packets opcode, uint32_t value) {
    return w.pkt7(opcode, &value, 1u);
}

EmitStatus emit_regs2(IbWriter &w, const fd_reg_pair &a, const fd_reg_pair &b) {
    if (b.reg != a.reg + 1u) return EmitStatus::InvalidArgument;
    const uint32_t vals[2] = {static_cast<uint32_t>(a.value), static_cast<uint32_t>(b.value)};
    return w.pkt4(a.reg, vals, 2u);
}

EmitStatus emit_regs4(IbWriter &w, const fd_reg_pair &a, const fd_reg_pair &b,
                      const fd_reg_pair &c, const fd_reg_pair &d) {
    if (b.reg != a.reg + 1u || c.reg != a.reg + 2u || d.reg != a.reg + 3u) {
        return EmitStatus::InvalidArgument;
    }
    const uint32_t vals[4] = {static_cast<uint32_t>(a.value), static_cast<uint32_t>(b.value),
                              static_cast<uint32_t>(c.value), static_cast<uint32_t>(d.value)};
    return w.pkt4(a.reg, vals, 4u);
}

// ---- sequences without budget checks (called after ensure_budget) --------------------

// tu_clear_blit.cc:605-699 r2d_setup_common (resolve form: pixel op disabled, factors zero).
EmitStatus seq_a2d_setup(IbWriter &w, const A825A2dSetup &s) {
    const bool is_src_yuv =
        s.fmt == FMT6_Z24_UNORM_S8_UINT_AS_R8G8B8A8 && !s.clear;
    const enum a6xx_2d_ifmt ifmt = s.srgb ? R2D_UNORM8_SRGB : s.ifmt;

    EmitStatus st = w.reg32(A6XX_RB_A2D_PIXEL_CNTL(
        .pixel_op = PIXEL_OP_DISABLED,
        .color_src_factor = FACTOR_ZERO,
        .color_dst_factor = FACTOR_ZERO,
        .alpha_src_factor = FACTOR_ZERO,
        .alpha_dst_factor = FACTOR_ZERO));
    if (st != EmitStatus::Ok) return st;

    st = w.reg32(A6XX_RB_A2D_BLT_CNTL(
        .rotate = s.rotate,
        .solid_color = s.clear,
        .color_format = s.fmt,
        .scissor = s.scissor,
        .is_src_yuv = is_src_yuv,
        .mask = 0xFu,
        .ifmt = ifmt));
    if (st != EmitStatus::Ok) return st;

    st = w.reg32(GRAS_A2D_BLT_CNTL(A8XX,
        .rotate = s.rotate,
        .solid_color = s.clear,
        .color_format = s.fmt,
        .scissor = s.scissor,
        .is_src_yuv = is_src_yuv,
        .mask = 0xFu,
        .ifmt = ifmt));
    if (st != EmitStatus::Ok) return st;

    st = w.reg32(TPL1_A2D_BLT_CNTL(A8XX, .raw_copy = false, .type = A6XX_TEX_2D));
    if (st != EmitStatus::Ok) return st;

    // tu_clear_blit.cc:690-691: only SP_A2D_OUTPUT_INFO sees the 10_10_10_2 remap.
    enum a6xx_format sp_fmt = s.fmt;
    if (sp_fmt == FMT6_10_10_10_2_UNORM_DEST) sp_fmt = FMT6_16_16_16_16_FLOAT;

    return w.reg32(SP_A2D_OUTPUT_INFO(A8XX,
        .half_precision = s.half_precision,
        .ifmt_type = s.output_ifmt_type,
        .color_format = sp_fmt,
        .srgb = s.srgb,
        .mask = 0xFu));
}

// tu_clear_blit.cc:281-303 r2d_coords
EmitStatus seq_a2d_coords(IbWriter &w, int32_t dst_x, int32_t dst_y, int32_t src_x,
                          int32_t src_y, uint32_t width, uint32_t height) {
    EmitStatus st = emit_regs2(
        w,
        GRAS_A2D_DEST_TL(A8XX, .x = static_cast<uint32_t>(dst_x),
                         .y = static_cast<uint32_t>(dst_y)),
        GRAS_A2D_DEST_BR(A8XX, .x = static_cast<uint32_t>(dst_x) + width - 1u,
                         .y = static_cast<uint32_t>(dst_y) + height - 1u));
    if (st != EmitStatus::Ok) return st;
    if (src_x == -1) return EmitStatus::Ok; // blt_no_coord.x == ~0
    return emit_regs4(
        w,
        GRAS_A2D_SRC_XMIN(A8XX, .gras_a2d_src_xmin = src_x),
        GRAS_A2D_SRC_XMAX(A8XX, .gras_a2d_src_xmax = src_x + static_cast<int32_t>(width) - 1),
        GRAS_A2D_SRC_YMIN(A8XX, .gras_a2d_src_ymin = src_y),
        GRAS_A2D_SRC_YMAX(A8XX, .gras_a2d_src_ymax = src_y + static_cast<int32_t>(height) - 1));
}

// tu_image.cc:157-161 tu_cs_image_ref_2d<A7XX+>(cs, view, layer, src=true):
// returns the qw + pitch; the pitch pack macro is TPL1_A2D_SRC_TEXTURE_PITCH.
EmitStatus seq_src_texture_pkt4(IbWriter &w, uint32_t info, uint32_t size, uint64_t base,
                                uint32_t pitch) {
    const uint32_t vals[5] = {
        info,
        size,
        static_cast<uint32_t>(base & 0xFFFFFFFFu),
        static_cast<uint32_t>(base >> 32),
        static_cast<uint32_t>(TPL1_A2D_SRC_TEXTURE_PITCH(A8XX, .pitch = pitch).value),
    };
    return w.pkt4(TPL1_A2D_SRC_TEXTURE_INFO(A8XX,).reg, vals, 5u);
}

EmitStatus seq_src_flag_pkt4(IbWriter &w, uint64_t flag_addr, uint32_t flag_pitch) {
    const uint32_t vals[3] = {
        static_cast<uint32_t>(flag_addr & 0xFFFFFFFFu),
        static_cast<uint32_t>(flag_addr >> 32),
        flag_pitch,
    };
    return w.pkt4(__TPL1_A2D_SRC_TEXTURE_FLAG_BASE<A8XX>({}).reg, vals, 3u);
}

EmitStatus seq_dst_flag_pkt4(IbWriter &w, uint64_t flag_addr, uint32_t flag_pitch) {
    const uint32_t vals[3] = {
        static_cast<uint32_t>(flag_addr & 0xFFFFFFFFu),
        static_cast<uint32_t>(flag_addr >> 32),
        flag_pitch,
    };
    return w.pkt4(REG_A6XX_RB_A2D_DEST_FLAG_BUFFER_BASE, vals, 3u);
}

// tu_clear_blit.cc:414-445 r2d_src (VK_FILTER_NEAREST)
EmitStatus seq_a2d_src_color(IbWriter &w, const A825A2dView &v, uint32_t layer,
                             A825A2dFormatClass dst_format_class) {
    uint32_t src_info = v.src_texture_info;
    enum a6xx_format fmt = static_cast<enum a6xx_format>(
        (src_info & A6XX_TPL1_A2D_SRC_TEXTURE_INFO_COLOR_FORMAT__MASK) >>
        A6XX_TPL1_A2D_SRC_TEXTURE_INFO_COLOR_FORMAT__SHIFT);
    // fixup_src_format: S8 src -> Z24S8 dst reinterprets as FMT6_A8_UNORM.
    if (v.format_class == A825A2dFormatClass::S8Uint &&
        dst_format_class == A825A2dFormatClass::Z24S8) {
        fmt = FMT6_A8_UNORM;
    }
    src_info = set_color_format(src_info,
                                A6XX_TPL1_A2D_SRC_TEXTURE_INFO_COLOR_FORMAT__MASK,
                                A6XX_TPL1_A2D_SRC_TEXTURE_INFO_COLOR_FORMAT__SHIFT, fmt);

    uint64_t base = 0, flag = 0;
    if (!layer_addr(v.base_addr, v.layer_size, layer, base)) return EmitStatus::InvalidArgument;
    if (!layer_addr(v.ubwc_addr, v.ubwc_layer_size, layer, flag)) return EmitStatus::InvalidArgument;
    EmitStatus st = seq_src_texture_pkt4(w, src_info, v.src_texture_size, base, v.pitch);
    if (st != EmitStatus::Ok) return st;
    return seq_src_flag_pkt4(w, flag, v.flag_pitch);
}

// tu_clear_blit.cc:447-464 r2d_src_depth
EmitStatus seq_a2d_src_depth(IbWriter &w, const A825A2dView &v, uint32_t layer) {
    const uint32_t info = set_color_format(v.src_texture_info,
                                           A6XX_TPL1_A2D_SRC_TEXTURE_INFO_COLOR_FORMAT__MASK,
                                           A6XX_TPL1_A2D_SRC_TEXTURE_INFO_COLOR_FORMAT__SHIFT,
                                           FMT6_32_FLOAT);
    uint64_t base = 0, flag = 0;
    if (!layer_addr(v.depth_base_addr, v.depth_layer_size, layer, base)) return EmitStatus::InvalidArgument;
    if (!layer_addr(v.ubwc_addr, v.ubwc_layer_size, layer, flag)) return EmitStatus::InvalidArgument;
    EmitStatus st = seq_src_texture_pkt4(w, info, v.src_texture_size, base, v.depth_pitch);
    if (st != EmitStatus::Ok) return st;
    return seq_src_flag_pkt4(w, flag, v.flag_pitch);
}

// tu_clear_blit.cc:466-479 r2d_src_stencil (FLAGS cleared, no flag packet)
EmitStatus seq_a2d_src_stencil(IbWriter &w, const A825A2dView &v, uint32_t layer) {
    const uint32_t info = set_color_format(v.src_texture_info,
                                           A6XX_TPL1_A2D_SRC_TEXTURE_INFO_COLOR_FORMAT__MASK,
                                           A6XX_TPL1_A2D_SRC_TEXTURE_INFO_COLOR_FORMAT__SHIFT,
                                           FMT6_8_UINT) &
                          ~A6XX_TPL1_A2D_SRC_TEXTURE_INFO_FLAGS;
    uint64_t base = 0;
    if (!layer_addr(v.stencil_base_addr, v.stencil_layer_size, layer, base)) {
        return EmitStatus::InvalidArgument;
    }
    return seq_src_texture_pkt4(w, info, v.src_texture_size, base, v.stencil_pitch);
}

// tu_clear_blit.cc:546-566 r2d_dst
EmitStatus seq_a2d_dst_color(IbWriter &w, const A825A2dView &v, uint32_t layer,
                             A825A2dFormatClass src_format_class) {
    uint32_t dst_info = v.dest_buffer_info;
    enum a6xx_format fmt = static_cast<enum a6xx_format>(
        (dst_info & A6XX_RB_A2D_DEST_BUFFER_INFO_COLOR_FORMAT__MASK) >>
        A6XX_RB_A2D_DEST_BUFFER_INFO_COLOR_FORMAT__SHIFT);
    // fixup_dst_format: S8 dst <- Z24S8 src reinterprets as FMT6_A8_UNORM.
    if (v.format_class == A825A2dFormatClass::S8Uint &&
        src_format_class == A825A2dFormatClass::Z24S8) {
        fmt = FMT6_A8_UNORM;
    }
    dst_info = set_color_format(dst_info, A6XX_RB_A2D_DEST_BUFFER_INFO_COLOR_FORMAT__MASK,
                                A6XX_RB_A2D_DEST_BUFFER_INFO_COLOR_FORMAT__SHIFT, fmt);
    uint64_t base = 0, flag = 0;
    if (!layer_addr(v.base_addr, v.layer_size, layer, base)) return EmitStatus::InvalidArgument;
    if (!layer_addr(v.ubwc_addr, v.ubwc_layer_size, layer, flag)) return EmitStatus::InvalidArgument;
    const uint32_t vals[4] = {
        dst_info,
        static_cast<uint32_t>(base & 0xFFFFFFFFu),
        static_cast<uint32_t>(base >> 32),
        static_cast<uint32_t>(A6XX_RB_A2D_DEST_BUFFER_PITCH(
            .rb_a2d_dest_buffer_pitch = v.pitch).value),
    };
    EmitStatus st = w.pkt4(REG_A6XX_RB_A2D_DEST_BUFFER_INFO, vals, 4u);
    if (st != EmitStatus::Ok) return st;
    return seq_dst_flag_pkt4(w, flag, v.flag_pitch);
}

// tu_clear_blit.cc:568-577 r2d_dst_depth
EmitStatus seq_a2d_dst_depth(IbWriter &w, const A825A2dView &v, uint32_t layer) {
    const uint32_t info = set_color_format(v.dest_buffer_info,
                                           A6XX_RB_A2D_DEST_BUFFER_INFO_COLOR_FORMAT__MASK,
                                           A6XX_RB_A2D_DEST_BUFFER_INFO_COLOR_FORMAT__SHIFT,
                                           FMT6_32_FLOAT);
    uint64_t base = 0, flag = 0;
    if (!layer_addr(v.depth_base_addr, v.depth_layer_size, layer, base)) return EmitStatus::InvalidArgument;
    if (!layer_addr(v.ubwc_addr, v.ubwc_layer_size, layer, flag)) return EmitStatus::InvalidArgument;
    const uint32_t vals[4] = {
        info,
        static_cast<uint32_t>(base & 0xFFFFFFFFu),
        static_cast<uint32_t>(base >> 32),
        static_cast<uint32_t>(A6XX_RB_A2D_DEST_BUFFER_PITCH(
            .rb_a2d_dest_buffer_pitch = v.depth_pitch).value),
    };
    EmitStatus st = w.pkt4(REG_A6XX_RB_A2D_DEST_BUFFER_INFO, vals, 4u);
    if (st != EmitStatus::Ok) return st;
    return seq_dst_flag_pkt4(w, flag, v.flag_pitch);
}

// tu_clear_blit.cc:579-588 r2d_dst_stencil (FLAGS cleared, no flag packet)
EmitStatus seq_a2d_dst_stencil(IbWriter &w, const A825A2dView &v, uint32_t layer) {
    const uint32_t info = set_color_format(v.dest_buffer_info,
                                           A6XX_RB_A2D_DEST_BUFFER_INFO_COLOR_FORMAT__MASK,
                                           A6XX_RB_A2D_DEST_BUFFER_INFO_COLOR_FORMAT__SHIFT,
                                           FMT6_8_UINT) &
                          ~A6XX_RB_A2D_DEST_BUFFER_INFO_FLAGS;
    uint64_t base = 0;
    if (!layer_addr(v.stencil_base_addr, v.stencil_layer_size, layer, base)) {
        return EmitStatus::InvalidArgument;
    }
    const uint32_t vals[4] = {
        info,
        static_cast<uint32_t>(base & 0xFFFFFFFFu),
        static_cast<uint32_t>(base >> 32),
        static_cast<uint32_t>(A6XX_RB_A2D_DEST_BUFFER_PITCH(
            .rb_a2d_dest_buffer_pitch = v.stencil_pitch).value),
    };
    return w.pkt4(REG_A6XX_RB_A2D_DEST_BUFFER_INFO, vals, 4u);
}

// tu_clear_blit.cc:729-756 r2d_run
EmitStatus seq_a2d_run(IbWriter &w, const A825A2dRunCfg &cfg) {
    const bool eco_mismatch = cfg.rb_dbg_eco_cntl != cfg.rb_dbg_eco_cntl_blit;
    if (eco_mismatch) {
        EmitStatus st = emit_pkt7_0(w, CP_WAIT_FOR_IDLE);
        if (st != EmitStatus::Ok) return st;
        const uint32_t v = cfg.rb_dbg_eco_cntl_blit;
        st = w.pkt4(REG_A6XX_RB_DBG_ECO_CNTL, &v, 1u);
        if (st != EmitStatus::Ok) return st;
    }
    if (cfg.blit_wfi_quirk) {
        const EmitStatus st = emit_pkt7_0(w, CP_WAIT_FOR_IDLE);
        if (st != EmitStatus::Ok) return st;
    }
    EmitStatus st = emit_pkt7_1(w, CP_BLIT, static_cast<uint32_t>(CP_BLIT_0_OP(BLIT_OP_SCALE)));
    if (st != EmitStatus::Ok) return st;
    if (eco_mismatch) {
        st = emit_pkt7_0(w, CP_WAIT_FOR_IDLE);
        if (st != EmitStatus::Ok) return st;
        const uint32_t v = cfg.rb_dbg_eco_cntl;
        st = w.pkt4(REG_A6XX_RB_DBG_ECO_CNTL, &v, 1u);
        if (st != EmitStatus::Ok) return st;
    }
    return EmitStatus::Ok;
}

uint32_t src_kind_dwords(A825A2dSrcKind kind) {
    switch (kind) {
    case A825A2dSrcKind::Color: return kA825A2dSrcColorDwords;
    case A825A2dSrcKind::Depth: return kA825A2dSrcDepthDwords;
    case A825A2dSrcKind::Stencil: return kA825A2dSrcStencilDwords;
    }
    return 0u;
}

uint32_t dst_kind_dwords(A825A2dDstKind kind) {
    switch (kind) {
    case A825A2dDstKind::Color: return kA825A2dDstColorDwords;
    case A825A2dDstKind::Depth: return kA825A2dDstDepthDwords;
    case A825A2dDstKind::Stencil: return kA825A2dDstStencilDwords;
    }
    return 0u;
}

bool valid_src_kind(A825A2dSrcKind k) {
    return static_cast<uint32_t>(k) <= static_cast<uint32_t>(A825A2dSrcKind::Stencil);
}
bool valid_dst_kind(A825A2dDstKind k) {
    return static_cast<uint32_t>(k) <= static_cast<uint32_t>(A825A2dDstKind::Stencil);
}

// Validates one view for a given src/dst kind at `layer` (addresses/pitches).
bool valid_view_layer(const A825A2dView &v, uint32_t layer, uint32_t kind) {
    uint64_t tmp = 0;
    if (kind == 0u) { // Color: pitch is read by both TPL1_A2D_SRC_TEXTURE_PITCH and
                      // A6XX_RB_A2D_DEST_BUFFER_PITCH; enforce the tighter 21-bit bound.
        if (!valid_src_pitch(v.pitch)) return false;
        if (!layer_addr(v.base_addr, v.layer_size, layer, tmp)) return false;
        if (!layer_addr(v.ubwc_addr, v.ubwc_layer_size, layer, tmp)) return false;
        return true;
    }
    if (kind == 1u) { // Depth
        if (!valid_src_pitch(v.depth_pitch)) return false;
        if (!layer_addr(v.depth_base_addr, v.depth_layer_size, layer, tmp)) return false;
        if (!layer_addr(v.ubwc_addr, v.ubwc_layer_size, layer, tmp)) return false;
        return true;
    }
    // Stencil
    if (!valid_src_pitch(v.stencil_pitch)) return false;
    if (!layer_addr(v.stencil_base_addr, v.stencil_layer_size, layer, tmp)) return false;
    return true;
}

} // namespace

// ------------------------------------------------------------------------------------
// public API
// ------------------------------------------------------------------------------------

EmitStatus emit_a825_a2d_setup(IbWriter &writer, const A825A2dSetup &setup) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    if (static_cast<uint32_t>(setup.rotate) > 5u) return EmitStatus::InvalidArgument;
    EmitStatus st = writer.ensure_budget(kA825A2dSetupDwords);
    if (st != EmitStatus::Ok) return st;
    return seq_a2d_setup(writer, setup);
}

EmitStatus emit_a825_a2d_coords(IbWriter &writer, int32_t dst_x, int32_t dst_y,
                                int32_t src_x, int32_t src_y, uint32_t w, uint32_t h) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    if (!valid_rect_coords(dst_x, dst_y, w, h)) return EmitStatus::InvalidArgument;
    const bool has_src = src_x != -1;
    if (has_src && !valid_src_rect_coords(src_x, src_y, w, h)) {
        return EmitStatus::InvalidArgument;
    }
    EmitStatus st = writer.ensure_budget(has_src ? kA825A2dCoordsFullDwords
                                                 : kA825A2dCoordsDstDwords);
    if (st != EmitStatus::Ok) return st;
    return seq_a2d_coords(writer, dst_x, dst_y, src_x, src_y, w, h);
}

EmitStatus emit_a825_a2d_src(IbWriter &writer, const A825A2dView &view, uint32_t layer,
                             A825A2dSrcKind kind, A825A2dFormatClass dst_format_class) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    if (!valid_src_kind(kind)) return EmitStatus::InvalidArgument;
    if (!valid_view_layer(view, layer, static_cast<uint32_t>(kind))) {
        return EmitStatus::InvalidArgument;
    }
    const uint32_t dwords = src_kind_dwords(kind);
    EmitStatus st = writer.ensure_budget(dwords);
    if (st != EmitStatus::Ok) return st;
    switch (kind) {
    case A825A2dSrcKind::Color:
        return seq_a2d_src_color(writer, view, layer, dst_format_class);
    case A825A2dSrcKind::Depth:
        return seq_a2d_src_depth(writer, view, layer);
    case A825A2dSrcKind::Stencil:
        return seq_a2d_src_stencil(writer, view, layer);
    }
    return EmitStatus::InvalidArgument;
}

EmitStatus emit_a825_a2d_dst(IbWriter &writer, const A825A2dView &view, uint32_t layer,
                             A825A2dDstKind kind, A825A2dFormatClass src_format_class) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    if (!valid_dst_kind(kind)) return EmitStatus::InvalidArgument;
    if (!valid_view_layer(view, layer, static_cast<uint32_t>(kind))) {
        return EmitStatus::InvalidArgument;
    }
    const uint32_t dwords = dst_kind_dwords(kind);
    EmitStatus st = writer.ensure_budget(dwords);
    if (st != EmitStatus::Ok) return st;
    switch (kind) {
    case A825A2dDstKind::Color:
        return seq_a2d_dst_color(writer, view, layer, src_format_class);
    case A825A2dDstKind::Depth:
        return seq_a2d_dst_depth(writer, view, layer);
    case A825A2dDstKind::Stencil:
        return seq_a2d_dst_stencil(writer, view, layer);
    }
    return EmitStatus::InvalidArgument;
}

EmitStatus emit_a825_a2d_run(IbWriter &writer, const A825A2dRunCfg &cfg) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    const uint32_t dwords = a825_a2d_run_dwords(cfg);
    EmitStatus st = writer.ensure_budget(dwords);
    if (st != EmitStatus::Ok) return st;
    return seq_a2d_run(writer, cfg);
}

namespace {

// Determines active layer count & validates layer_mask/rects; returns false if invalid.
bool pass_layers(const A825ResolveSysmemPass &p, uint32_t &max_layer) {
    if (p.layers < 1u || p.layers > 64u) return false;
    if (p.layer_mask != 0u) {
        max_layer = static_cast<uint32_t>(std::bit_width(p.layer_mask)); // log2(mask) + 1
        if (max_layer > p.layers) return false;
    } else {
        max_layer = p.layers;
    }
    if (!p.rects) return false;
    return true;
}

} // namespace

uint32_t a825_resolve_sysmem_2d_dwords(const A825ResolveSysmemPass &pass) {
    if (pass.dst_multisampled) return 0u;
    if (!valid_src_kind(pass.src_kind) || !valid_dst_kind(pass.dst_kind)) return 0u;
    uint32_t max_layer = 0;
    if (!pass_layers(pass, max_layer)) return 0u;
    const uint32_t src_d = src_kind_dwords(pass.src_kind);
    const uint32_t dst_d = dst_kind_dwords(pass.dst_kind);
    const uint32_t run_d = a825_a2d_run_dwords(pass.run);
    if (src_d == 0u || dst_d == 0u) return 0u;
    uint64_t total = kA825A2dSetupDwords;
    if (!pass.per_layer_rect) total += kA825A2dCoordsFullDwords;
    uint32_t active = 0;
    for (uint32_t layer = 0; layer < max_layer; ++layer) {
        if (pass.layer_mask != 0u && (pass.layer_mask & (1u << layer)) == 0u) continue;
        ++active;
        const A825A2dRect &r = pass.per_layer_rect ? pass.rects[layer] : pass.rects[0];
        total += (pass.per_layer_rect ? kA825A2dCoordsFullDwords : 0u) +
                 static_cast<uint64_t>(src_d) + dst_d + run_d;
        if (!valid_rect_coords(r.x, r.y, r.w, r.h)) return 0u;
        if (!valid_src_rect_coords(r.x, r.y, r.w, r.h)) return 0u;
        if (!valid_view_layer(pass.src, layer, static_cast<uint32_t>(pass.src_kind))) return 0u;
        if (!valid_view_layer(pass.dst, layer, static_cast<uint32_t>(pass.dst_kind))) return 0u;
    }
    if (active == 0u) return 0u;
    if (total > 0xFFFFFFFFull) return 0u;
    return static_cast<uint32_t>(total);
}

EmitStatus emit_a825_resolve_sysmem_2d(IbWriter &writer, const A825ResolveSysmemPass &pass) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    if (pass.dst_multisampled) return EmitStatus::InvalidArgument; // r3d_ops not implemented
    if (!valid_src_kind(pass.src_kind) || !valid_dst_kind(pass.dst_kind)) {
        return EmitStatus::InvalidArgument;
    }
    const uint32_t dwords = a825_resolve_sysmem_2d_dwords(pass);
    if (dwords == 0u) return EmitStatus::InvalidArgument;
    EmitStatus st = writer.ensure_budget(dwords);
    if (st != EmitStatus::Ok) return st;

    // tu_clear_blit.cc:3980-4025 resolve_sysmem (r2d_ops).
    st = seq_a2d_setup(writer, pass.setup);
    if (st != EmitStatus::Ok) return st;

    if (!pass.per_layer_rect) {
        st = seq_a2d_coords(writer, pass.rects[0].x, pass.rects[0].y, pass.rects[0].x,
                            pass.rects[0].y, pass.rects[0].w, pass.rects[0].h);
        if (st != EmitStatus::Ok) return st;
    }

    const uint32_t max_layer = pass.layer_mask != 0u
                                   ? static_cast<uint32_t>(std::bit_width(pass.layer_mask))
                                   : pass.layers;
    for (uint32_t layer = 0; layer < max_layer; ++layer) {
        if (pass.layer_mask != 0u && (pass.layer_mask & (1u << layer)) == 0u) continue;
        if (pass.per_layer_rect) {
            const A825A2dRect &r = pass.rects[layer];
            st = seq_a2d_coords(writer, r.x, r.y, r.x, r.y, r.w, r.h);
            if (st != EmitStatus::Ok) return st;
        }
        switch (pass.src_kind) {
        case A825A2dSrcKind::Color:
            st = seq_a2d_src_color(writer, pass.src, layer, pass.dst.format_class);
            break;
        case A825A2dSrcKind::Depth:
            st = seq_a2d_src_depth(writer, pass.src, layer);
            break;
        case A825A2dSrcKind::Stencil:
            st = seq_a2d_src_stencil(writer, pass.src, layer);
            break;
        }
        if (st != EmitStatus::Ok) return st;
        switch (pass.dst_kind) {
        case A825A2dDstKind::Color:
            st = seq_a2d_dst_color(writer, pass.dst, layer, pass.src.format_class);
            break;
        case A825A2dDstKind::Depth:
            st = seq_a2d_dst_depth(writer, pass.dst, layer);
            break;
        case A825A2dDstKind::Stencil:
            st = seq_a2d_dst_stencil(writer, pass.dst, layer);
            break;
        }
        if (st != EmitStatus::Ok) return st;
        st = seq_a2d_run(writer, pass.run);
        if (st != EmitStatus::Ok) return st;
    }
    return EmitStatus::Ok;
}

} // namespace nm::pm4::a825
