// SPDX-License-Identifier: BSD-2-Clause-Patent
// Adreno 825 (0x44030000) GMEM binning / bin-size / tile-select PM4 emitter implementation.
// Line-by-line port of Mesa 85fda3b36405 tu_cmd_buffer.cc; see gmem_emit_a825.hpp for the
// function/line map and scope limits.
#include "pm4_a825/gmem_emit_a825.hpp"

#include <algorithm>
#include <utility>

namespace nm::pm4::a825 {

namespace {

constexpr uint32_t kMaxCoord = 0x3FFFu;      // 14-bit x/y window/scissor fields
constexpr uint32_t kMaxTileCount = 1023u;    // 10-bit VSC_EXPANDED_BIN_CNTL nx/ny
constexpr uint32_t kMaxBinW = 0x7FE0u;       // 10-bit BINW >> 5, multiple of 32
constexpr uint32_t kMaxBinH = 0x7FF0u;       // 11-bit BINH >> 4, multiple of 16
constexpr uint32_t kVscSizeFieldMask = 0x003F0000u; // CP_SET_BIN_DATA5_0_VSC_SIZE field

// ---- argument validation -------------------------------------------------------------

bool valid_bin_dim(uint32_t bin_w, uint32_t bin_h) {
    return bin_w != 0u && bin_h != 0u &&
           (bin_w & 31u) == 0u && (bin_h & 15u) == 0u &&
           bin_w <= kMaxBinW && bin_h <= kMaxBinH;
}

bool valid_pitch(uint32_t pitch) {
    return pitch > kA825VscPad && (pitch & (kA825VscPad - 1u)) == 0u;
}

bool valid_coord(uint32_t v) { return v <= kMaxCoord; }

bool valid_overflow_va(uint64_t va) {
    return va != 0u && (va & 3u) == 0u && (va >> NM_A825_VA_INPUT_BITS) == 0u;
}

bool valid_fb(uint32_t fb_w, uint32_t fb_h) {
    return fb_w >= 1u && fb_w <= NM_A825_TILE_MAX_W &&
           fb_h >= 1u && fb_h <= NM_A825_TILE_MAX_H;
}

// Planner tiling structural checks shared by all emitters (no framebuffer dependency).
bool valid_tiling_common(const NmA825GmemTiling &t, bool hw_binning) {
    if (t.possible != 1u) return false;
    if (!valid_bin_dim(t.tile_w, t.tile_h)) return false;
    if (t.tile_count_w < 1u || t.tile_count_w > kMaxTileCount) return false;
    if (t.tile_count_h < 1u || t.tile_count_h > kMaxTileCount) return false;
    if (t.pipe0_w < 1u || t.pipe0_h < 1u) return false;
    if (static_cast<uint64_t>(t.pipe0_w) * t.pipe0_h > NM_A825_VSC_MAX_PIPES) return false;
    if (t.binning_possible == 0u) return false;
    const uint32_t pc_w = (t.tile_count_w + t.pipe0_w - 1u) / t.pipe0_w;
    const uint32_t pc_h = (t.tile_count_h + t.pipe0_h - 1u) / t.pipe0_h;
    if (t.pipe_count_w != pc_w || t.pipe_count_h != pc_h) return false;
    if (t.used_pipes != pc_w * pc_h) return false;
    if (t.used_pipes < 1u || t.used_pipes > NM_A825_VSC_MAX_PIPES) return false;
    if (hw_binning) {
        if (t.binning_useful == 0u) return false;
        for (uint32_t i = 0; i < t.used_pipes; ++i) {
            const uint32_t ps = t.pipe_sizes[i];
            if (ps == 0u || (ps & ~kVscSizeFieldMask) != 0u) return false;
        }
    }
    return true;
}

// Framebuffer/tiling coverage: tile_count must be ceil(fb / tile), so every tile
// coordinate maps to a non-empty clamped rect inside MAX_VIEWPORT_SIZE.
bool valid_tiling_fb(const NmA825GmemTiling &t, uint32_t fb_w, uint32_t fb_h) {
    if (!valid_fb(fb_w, fb_h)) return false;
    if (t.tile_count_w != (fb_w + t.tile_w - 1u) / t.tile_w) return false;
    if (t.tile_count_h != (fb_h + t.tile_h - 1u) / t.tile_h) return false;
    return true;
}

// A tile geometry must be exactly the Mesa tile-walk record for (tx, ty): the pipe is
// derived from the block column/row (serpentine affects visit order only), and the slot
// is the raster position inside that pipe's tile grid.
bool valid_tile_geom(const NmA825GmemTiling &t, const A825TileGeom &g) {
    if (g.tx >= t.tile_count_w || g.ty >= t.tile_count_h) return false;
    if (g.pipe >= t.used_pipes) return false;
    const uint32_t px = g.tx / t.pipe0_w;
    const uint32_t py = g.ty / t.pipe0_h;
    if (px >= t.pipe_count_w || py >= t.pipe_count_h) return false;
    if (g.pipe != py * t.pipe_count_w + px) return false;
    const uint32_t tx1 = px * t.pipe0_w;
    const uint32_t ty1 = py * t.pipe0_h;
    const uint32_t tx2 = std::min(tx1 + t.pipe0_w, t.tile_count_w);
    const uint32_t stride = tx2 - tx1;
    const uint32_t slot = (g.ty - ty1) * stride + (g.tx - tx1);
    if (slot >= NM_A825_VSC_MAX_PIPES) return false;
    if (g.slot != slot) return false;
    if (g.slot_mask != (1u << slot)) return false;
    return true;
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

// tu_cmd_buffer.cc:191-199 + freedreno_gpu_event.h: VSC_BINNING_START/END and CACHE_CLEAN
// are all needs_seqno=false; A7XX+ emits CP_EVENT_WRITE7 with EV_WRITE_USER_32B /
// EV_DST_RAM / write_enabled=false and no trailing qwords.
EmitStatus emit_event_seq(IbWriter &w, enum vgt_event_type event) {
    const fd_reg_pair r = CP_EVENT_WRITE7_0(.event = event, .write_src = EV_WRITE_USER_32B,
                                            .write_dst = EV_DST_RAM, .write_enabled = false);
    return emit_pkt7_1(w, CP_EVENT_WRITE7, static_cast<uint32_t>(r.value));
}

// tu_cmd_buffer.cc:303-325 tu_set_render_mode<A8XX>
EmitStatus emit_set_render_mode_seq(IbWriter &w, enum a6xx_marker mode, bool uses_gmem) {
    const uint32_t v = A8XX_CP_SET_MARKER_0_MODE(mode) |
                       (uses_gmem ? A8XX_CP_SET_MARKER_0_USES_GMEM : 0u);
    return emit_pkt7_1(w, CP_SET_MARKER, v);
}

// tu_cmd_buffer.cc:938-1004 tu6_emit_bin_size<A8XX>. The FD825 A8XX pack structs have no
// buffers_location field (removed from A8XX GRAS_SC_BIN_CNTL / RB_CNTL), matching Mesa's
// template instance which ignores it.
EmitStatus emit_bin_size_seq(IbWriter &w, uint32_t bin_w, uint32_t bin_h,
                             enum a6xx_render_mode render_mode,
                             enum a6xx_lrz_feedback_mask lrz_feedback,
                             bool force_lrz_write_dis, bool force_lrz_dis) {
    EmitStatus st = w.reg32(GRAS_SC_BIN_CNTL(A8XX, .binw = bin_w, .binh = bin_h,
                                             .render_mode = render_mode,
                                             .lrz_feedback_zmode_mask = lrz_feedback,
                                             .force_lrz_write_dis = force_lrz_write_dis,
                                             .force_lrz_dis = force_lrz_dis));
    if (st != EmitStatus::Ok) return st;

    st = w.reg32(RB_CNTL(A8XX, .binw = bin_w, .binh = bin_h,
                         .render_mode = render_mode,
                         .lrz_feedback_zmode_mask = lrz_feedback,
                         .force_lrz_write_dis = force_lrz_write_dis));
    if (st != EmitStatus::Ok) return st;

    fd_reg_pair crb[13];
    crb[0] = TPL1_BIN_SIZE(A8XX, .binw = bin_w, .binh = bin_h);
    crb[1] = TPL1_A2D_BIN_SIZE(A8XX, .binw = bin_w, .binh = bin_h);
    crb[2] = SP_BIN_SIZE(A8XX, .binw = bin_w, .binh = bin_h);
    for (int i = 0; i < 8; ++i) {
        // Mesa 85fda3b gen8 TODO: 0x0 when !cbuf_cpp[i]; Mesa emits bin_w/bin_h unconditionally.
        crb[3 + i] = RB_MRT_GMEM_DIMENSION_REG(A8XX, i, .width = bin_w, .height = bin_h);
    }
    // Mesa gen8 TODO: depth 0x0 if !zsbuf_cpp[0]; stencil 0x0 if !(zsbuf_cpp[0] || zsbuf_cpp[1]).
    crb[11] = RB_DEPTH_GMEM_DIMENSION(A8XX, .width = bin_w, .height = bin_h);
    crb[12] = RB_STENCIL_GMEM_DIMENSION(A8XX, .width = bin_w, .height = bin_h);
    st = emit_crb(w, crb, 13u);
    if (st != EmitStatus::Ok) return st;

    // no flag for RB_RESOLVE_CNTL_3 (Mesa emits bin_w/bin_h unconditionally).
    return w.reg32(RB_RESOLVE_CNTL_3(A8XX, .binw = bin_w, .binh = bin_h));
}

EmitStatus emit_bin_size_gmem_seq(IbWriter &w, uint32_t tile_w, uint32_t tile_h,
                                  bool hw_binning) {
    // FD825 has_lrz_feedback == 1 so force_lrz_write_dis = !has_lrz_feedback = false.
    const enum a6xx_lrz_feedback_mask lrz =
        hw_binning ? LRZ_FEEDBACK_EARLY_Z_OR_EARLY_Z_LATE_Z : LRZ_FEEDBACK_EARLY_Z_LATE_Z;
    return emit_bin_size_seq(w, tile_w, tile_h, RENDERING_PASS, lrz, false, false);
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

// tu_cmd_buffer.cc:2582-2612 update_vsc_pipe<A8XX>
EmitStatus emit_update_vsc_pipe_seq(IbWriter &w, const NmA825GmemTiling &t,
                                    uint32_t prim_pitch, uint32_t draw_pitch) {
    EmitStatus st = w.reg32(VSC_BIN_SIZE(A8XX, .binw = t.tile_w, .binh = t.tile_h));
    if (st != EmitStatus::Ok) return st;
    st = w.reg32(A6XX_VSC_EXPANDED_BIN_CNTL(.nx = t.tile_count_w, .ny = t.tile_count_h));
    if (st != EmitStatus::Ok) return st;
    st = w.pkt4(REG_A6XX_VSC_PIPE_CONFIG_REG(0), t.pipe_config, NM_A825_VSC_MAX_PIPES);
    if (st != EmitStatus::Ok) return st;
    st = emit_regs2(w, A6XX_VSC_PIPE_DATA_PRIM_STRIDE(.dword = prim_pitch),
                    A6XX_VSC_PIPE_DATA_PRIM_LENGTH(.dword = prim_pitch - kA825VscPad));
    if (st != EmitStatus::Ok) return st;
    st = emit_regs2(w, A6XX_VSC_PIPE_DATA_DRAW_STRIDE(.dword = draw_pitch),
                    A6XX_VSC_PIPE_DATA_DRAW_LENGTH(.dword = draw_pitch - kA825VscPad));
    if (st != EmitStatus::Ok) return st;
    return w.reg32(VSC_UNKNOWN_0D08(A8XX, .dword = 0u));
}

// tu_cmd_buffer.cc:2614-2676 emit_vsc_overflow_test
EmitStatus emit_vsc_overflow_test_seq(IbWriter &w, const NmA825GmemTiling &t,
                                      uint32_t draw_pitch, uint32_t prim_pitch,
                                      uint64_t draw_ovf_va, uint64_t prim_ovf_va) {
    const uint32_t cw0 = CP_COND_WRITE5_0_FUNCTION(WRITE_GE) | CP_COND_WRITE5_0_WRITE_MEMORY;
    for (uint32_t i = 0; i < t.used_pipes; ++i) {
        const uint32_t draw_body[8] = {
            cw0,
            REG_A6XX_VSC_PIPE_DATA_DRAW_SIZE(i),
            0u,
            CP_COND_WRITE5_3_REF(draw_pitch - kA825VscPad),
            CP_COND_WRITE5_4_MASK(~0u),
            static_cast<uint32_t>(draw_ovf_va & 0xFFFFFFFFu),
            static_cast<uint32_t>(draw_ovf_va >> 32),
            CP_COND_WRITE5_7_WRITE_DATA(draw_pitch),
        };
        EmitStatus st = w.pkt7(CP_COND_WRITE5, draw_body, 8u);
        if (st != EmitStatus::Ok) return st;

        const uint32_t prim_body[8] = {
            cw0,
            REG_A6XX_VSC_PIPE_DATA_PRIM_SIZE(i),
            0u,
            CP_COND_WRITE5_3_REF(prim_pitch - kA825VscPad),
            CP_COND_WRITE5_4_MASK(~0u),
            static_cast<uint32_t>(prim_ovf_va & 0xFFFFFFFFu),
            static_cast<uint32_t>(prim_ovf_va >> 32),
            CP_COND_WRITE5_7_WRITE_DATA(prim_pitch),
        };
        st = w.pkt7(CP_COND_WRITE5, prim_body, 8u);
        if (st != EmitStatus::Ok) return st;
    }
    return emit_pkt7_0(w, CP_WAIT_MEM_WRITES);
}

// ---- T2.4 helpers --------------------------------------------------------------------

bool is_pow2_nonzero(uint32_t v) { return v != 0u && (v & (v - 1u)) == 0u; }

// tu_cmd_buffer.cc:1474-1501 tu6_emit_cond_for_load_stores<A8XX> (A7XX+ branch): caller has
// already checked vsc->binning_possible && pass->has_cond_load_store and pow2(slot_mask).
EmitStatus emit_cond_for_load_stores_seq(IbWriter &w, uint32_t pipe, uint32_t slot,
                                         bool skip_wait_for_me) {
    if (pipe >= NM_A825_NUM_VSC_PIPES || slot >= 32u) return EmitStatus::InvalidArgument;
    uint32_t v = A6XX_CP_REG_TEST_0_SCRATCH_MEM_OFFSET(pipe) |
                 A6XX_CP_REG_TEST_0_SOURCE(SOURCE_SCRATCH_MEM) |
                 A6XX_CP_REG_TEST_0_BIT(slot);
    if (skip_wait_for_me) v |= A6XX_CP_REG_TEST_0_SKIP_WAIT_FOR_ME;
    return emit_pkt7_1(w, CP_REG_TEST, v);
}

// tu_cmd_buffer.cc:1532-1537 / 1540-1558: two pkt4 single-register writes.
EmitStatus emit_render_begin_regs_seq(IbWriter &w, bool sysmem) {
    EmitStatus st;
    if (sysmem) {
        st = w.reg32(RB_BUFFER_CNTL(A8XX, .z_sysmem = true, .s_sysmem = true,
                                    .rt0_sysmem = true, .rt1_sysmem = true,
                                    .rt2_sysmem = true, .rt3_sysmem = true,
                                    .rt4_sysmem = true, .rt5_sysmem = true,
                                    .rt6_sysmem = true, .rt7_sysmem = true));
    } else {
        st = w.reg32(RB_BUFFER_CNTL(A8XX, .dword = 0u));
    }
    if (st != EmitStatus::Ok) return st;
    return w.reg32(RB_CLEAR_TARGET(A8XX, .clear_mode = sysmem ? CLEAR_MODE_SYSMEM
                                                              : CLEAR_MODE_GMEM));
}

// tu_lrz.cc:113-132 tu6_emit_lrz_buffer<A8XX>(cs, NULL). tu_crb::add(reg_lo, reg_hi) emits
// (reg_lo.reg, val_lo), (reg_lo.reg + 1, val_hi) for 64-bit address registers.
EmitStatus emit_lrz_buffer_null_seq(IbWriter &w) {
    const fd_reg_pair base[2] = {GRAS_LRZ_BUFFER_BASE(A8XX, .qword = 0ull)};
    const fd_reg_pair fc[2] = {A6XX_GRAS_LRZ_FAST_CLEAR_BUFFER_BASE(.qword = 0ull)};
    if (base[0].reg == 0u || base[1].reg != 0u || !base[0].is_address) {
        return EmitStatus::InvalidArgument;
    }
    if (fc[0].reg == 0u || fc[1].reg != 0u || !fc[0].is_address) {
        return EmitStatus::InvalidArgument;
    }
    const fd_reg_pair pitch = GRAS_LRZ_BUFFER_PITCH(A8XX, .dword = 0u);
    const fd_reg_pair depth = GRAS_LRZ_DEPTH_BUFFER_INFO(A8XX, .dword = 0u);
    const fd_reg_pair cb = GRAS_LRZ_CB_CNTL(A8XX, .dword = 0u);
    const fd_reg_pair slice = GRAS_LRZ_BUFFER_SLICE_PITCH(A8XX, .dword = 0u);

    std::pair<uint32_t, uint32_t> pairs[8];
    pairs[0] = std::make_pair(base[0].reg, static_cast<uint32_t>(base[0].value));
    pairs[1] = std::make_pair(base[0].reg + 1u, static_cast<uint32_t>(base[0].value >> 32));
    pairs[2] = std::make_pair(pitch.reg, static_cast<uint32_t>(pitch.value));
    pairs[3] = std::make_pair(fc[0].reg, static_cast<uint32_t>(fc[0].value));
    pairs[4] = std::make_pair(fc[0].reg + 1u, static_cast<uint32_t>(fc[0].value >> 32));
    pairs[5] = std::make_pair(depth.reg, static_cast<uint32_t>(depth.value));
    pairs[6] = std::make_pair(cb.reg, static_cast<uint32_t>(cb.value));
    pairs[7] = std::make_pair(slice.reg, static_cast<uint32_t>(slice.value));
    return w.context_reg_bunch(pairs, 8u);
}

// tu_lrz.cc:177-194 tu6_write_lrz_cntl(.enable = false); FD825 lrz_track_quirk == 0 so
// tu6_write_lrz_reg emits pkt4 (reg, 1) + value for GRAS_LRZ_CNTL then GRAS_LRZ_CNTL2.
EmitStatus emit_lrz_disable_cntl_seq(IbWriter &w) {
    EmitStatus st = w.reg32(GRAS_LRZ_CNTL(A8XX, .enable = false));
    if (st != EmitStatus::Ok) return st;
    return w.reg32(GRAS_LRZ_CNTL2(A8XX, .disable_on_wrong_dir = false, .fc_enable = false));
}

} // namespace

// ------------------------------------------------------------------------------------
// public API
// ------------------------------------------------------------------------------------

EmitStatus a825_vsc_stream_layout(uint32_t draw_pitch, uint32_t prim_pitch,
                                  A825VscStreamLayout &out, uint32_t num_pipes) {
    if (!valid_pitch(draw_pitch) || !valid_pitch(prim_pitch)) return EmitStatus::InvalidArgument;
    if (num_pipes == 0u || num_pipes > NM_A825_NUM_VSC_PIPES) return EmitStatus::InvalidArgument;
    const uint64_t prim_size = static_cast<uint64_t>(prim_pitch) * num_pipes;
    const uint64_t draw_size = static_cast<uint64_t>(draw_pitch) * num_pipes;
    const uint64_t size_size = 4ull * num_pipes;
    const uint64_t state_size = 4ull * num_pipes;
    const uint64_t draw_off = prim_size;
    const uint64_t size_off = draw_off + draw_size;
    const uint64_t state_off = size_off + size_size;
    const uint64_t total = state_off + state_size;
    if (total > 0xFFFFFFFFull) return EmitStatus::InvalidArgument;
    out.prim_offset = 0u;
    out.draw_offset = static_cast<uint32_t>(draw_off);
    out.size_offset = static_cast<uint32_t>(size_off);
    out.state_offset = static_cast<uint32_t>(state_off);
    out.total_size = static_cast<uint32_t>(total);
    return EmitStatus::Ok;
}

EmitStatus a825_enumerate_tiles(const NmA825GmemTiling &tiling, std::vector<A825TileGeom> &out) {
    out.clear();
    if (!valid_tiling_common(tiling, false)) return EmitStatus::InvalidArgument;

    // tu_cmd_buffer.cc:3928-3982 tile walk order.
    for (uint32_t py = 0; py < tiling.pipe_count_h; ++py) {
        const uint32_t pipe_row = py * tiling.pipe_count_w;
        for (uint32_t pipe_row_i = 0; pipe_row_i < tiling.pipe_count_w; ++pipe_row_i) {
            const uint32_t px = (py & 1u) ? (tiling.pipe_count_w - 1u - pipe_row_i) : pipe_row_i;
            const uint32_t pipe = pipe_row + px;
            const uint32_t tx1 = px * tiling.pipe0_w;
            const uint32_t ty1 = py * tiling.pipe0_h;
            const uint32_t tx2 = std::min(tx1 + tiling.pipe0_w, tiling.tile_count_w);
            const uint32_t ty2 = std::min(ty1 + tiling.pipe0_h, tiling.tile_count_h);
            const uint32_t tile_row_stride = tx2 - tx1;
            uint32_t slot_row = 0;
            for (uint32_t ty = ty1; ty < ty2; ++ty) {
                for (uint32_t tile_row_i = 0; tile_row_i < tile_row_stride; ++tile_row_i) {
                    const uint32_t tx = (ty & 1u) ? (tile_row_stride - 1u - tile_row_i) : tile_row_i;
                    A825TileGeom g{};
                    g.tx = tx1 + tx;
                    g.ty = ty;
                    g.pipe = pipe;
                    g.slot = slot_row + tx;
                    g.slot_mask = 1u << g.slot;
                    out.push_back(g);
                }
                slot_row += tile_row_stride;
            }
        }
    }
    return EmitStatus::Ok;
}

EmitStatus emit_a825_bin_size_binning_pass(IbWriter &writer, uint32_t tile_w, uint32_t tile_h) {
    if (!valid_bin_dim(tile_w, tile_h)) return EmitStatus::InvalidArgument;
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    EmitStatus st = writer.ensure_budget(kA825BinSizeDwords);
    if (st != EmitStatus::Ok) return st;
    // tu_cmd_buffer.cc:3564-3573: render_mode=BINNING_PASS, lrz EARLY_Z_LATE_Z, all LRZ flags false.
    return emit_bin_size_seq(writer, tile_w, tile_h, BINNING_PASS,
                             LRZ_FEEDBACK_EARLY_Z_LATE_Z, false, false);
}

EmitStatus emit_a825_bin_size_gmem(IbWriter &writer, uint32_t tile_w, uint32_t tile_h,
                                   bool hw_binning) {
    if (!valid_bin_dim(tile_w, tile_h)) return EmitStatus::InvalidArgument;
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    EmitStatus st = writer.ensure_budget(kA825BinSizeDwords);
    if (st != EmitStatus::Ok) return st;
    return emit_bin_size_gmem_seq(writer, tile_w, tile_h, hw_binning);
}

EmitStatus emit_a825_window_scissor(IbWriter &writer, uint32_t x1, uint32_t y1,
                                    uint32_t x2, uint32_t y2) {
    if (!valid_coord(x1) || !valid_coord(y1) || !valid_coord(x2) || !valid_coord(y2)) {
        return EmitStatus::InvalidArgument;
    }
    if (x1 > x2 || y1 > y2) return EmitStatus::InvalidArgument;
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    EmitStatus st = writer.ensure_budget(kA825WindowScissorDwords);
    if (st != EmitStatus::Ok) return st;
    return emit_window_scissor_seq(writer, x1, y1, x2, y2);
}

EmitStatus emit_a825_window_offset(IbWriter &writer, uint32_t x1, uint32_t y1) {
    if (!valid_coord(x1) || !valid_coord(y1)) return EmitStatus::InvalidArgument;
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    EmitStatus st = writer.ensure_budget(kA825WindowOffsetDwords);
    if (st != EmitStatus::Ok) return st;
    return emit_window_offset_seq(writer, x1, y1);
}

EmitStatus emit_a825_binning_pass_begin(IbWriter &writer, const NmA825GmemTiling &tiling,
                                        uint32_t fb_w, uint32_t fb_h,
                                        uint32_t draw_pitch, uint32_t prim_pitch) {
    if (!valid_pitch(draw_pitch) || !valid_pitch(prim_pitch)) return EmitStatus::InvalidArgument;
    if (!valid_tiling_common(tiling, false)) return EmitStatus::InvalidArgument;
    if (!valid_tiling_fb(tiling, fb_w, fb_h)) return EmitStatus::InvalidArgument;
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    EmitStatus st = writer.ensure_budget(kA825BinningPassBeginDwords);
    if (st != EmitStatus::Ok) return st;

    // tu_cmd_buffer.cc:2750-2790 (no fdm_offsets, no concurrent binning).
    st = emit_window_scissor_seq(writer, 0u, 0u, fb_w - 1u, fb_h - 1u);
    if (st != EmitStatus::Ok) return st;
    st = emit_set_render_mode_seq(writer, RM6_BIN_VISIBILITY, false);
    if (st != EmitStatus::Ok) return st;
    st = emit_pkt7_1(writer, CP_SET_VISIBILITY_OVERRIDE, 0x1u);
    if (st != EmitStatus::Ok) return st;
    st = emit_pkt7_1(writer, CP_SET_MODE, 0x1u);
    if (st != EmitStatus::Ok) return st;
    st = emit_pkt7_0(writer, CP_WAIT_FOR_IDLE);
    if (st != EmitStatus::Ok) return st;
    st = writer.reg32(A6XX_VFD_RENDER_MODE(.render_mode = BINNING_PASS));
    if (st != EmitStatus::Ok) return st;
    st = emit_update_vsc_pipe_seq(writer, tiling, prim_pitch, draw_pitch);
    if (st != EmitStatus::Ok) return st;
    st = emit_event_seq(writer, VSC_BINNING_START);
    if (st != EmitStatus::Ok) return st;
    st = writer.reg32(A6XX_RB_WINDOW_OFFSET(.x = 0u, .y = 0u));
    if (st != EmitStatus::Ok) return st;
    return writer.reg32(A6XX_TPL1_WINDOW_OFFSET(.x = 0u, .y = 0u));
}

EmitStatus emit_a825_binning_pass_end(IbWriter &writer, const NmA825GmemTiling &tiling,
                                      uint32_t draw_pitch, uint32_t prim_pitch,
                                      uint64_t draw_overflow_va, uint64_t prim_overflow_va) {
    if (!valid_pitch(draw_pitch) || !valid_pitch(prim_pitch)) return EmitStatus::InvalidArgument;
    if (!valid_overflow_va(draw_overflow_va) || !valid_overflow_va(prim_overflow_va)) {
        return EmitStatus::InvalidArgument;
    }
    if (!valid_tiling_common(tiling, false)) return EmitStatus::InvalidArgument;
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    const uint32_t dwords = a825_binning_pass_end_dwords(tiling.used_pipes);
    EmitStatus st = writer.ensure_budget(dwords);
    if (st != EmitStatus::Ok) return st;

    // Switching binning -> GMEM invalidates TU_DRAW_STATE_CONST: disable it explicitly.
    const fd_reg_pair ds = CP_SET_DRAW_STATE__0(0, .count = 0, .disable = true,
                                                .group_id = kA825DrawStateConst);
    const uint32_t ds_body[3] = {static_cast<uint32_t>(ds.value), 0u, 0u};
    st = writer.pkt7(CP_SET_DRAW_STATE, ds_body, 3u);
    if (st != EmitStatus::Ok) return st;
    st = emit_event_seq(writer, VSC_BINNING_END);
    if (st != EmitStatus::Ok) return st;
    st = emit_event_seq(writer, CACHE_CLEAN);
    if (st != EmitStatus::Ok) return st;
    st = emit_pkt7_0(writer, CP_WAIT_FOR_IDLE);
    if (st != EmitStatus::Ok) return st;
    st = emit_pkt7_0(writer, CP_WAIT_FOR_ME);
    if (st != EmitStatus::Ok) return st;
    st = emit_vsc_overflow_test_seq(writer, tiling, draw_pitch, prim_pitch,
                                    draw_overflow_va, prim_overflow_va);
    if (st != EmitStatus::Ok) return st;
    st = emit_pkt7_1(writer, CP_SET_VISIBILITY_OVERRIDE, 0x0u);
    if (st != EmitStatus::Ok) return st;
    return emit_pkt7_1(writer, CP_SET_MODE, 0x0u);
}

EmitStatus emit_a825_tile_select_ex(IbWriter &writer, const NmA825GmemTiling &tiling,
                                    const A825TileGeom &tile, bool hw_binning,
                                    uint32_t draw_pitch, uint32_t prim_pitch,
                                    const A825TileSelectOpts &opts) {
    if (!valid_pitch(draw_pitch) || !valid_pitch(prim_pitch)) return EmitStatus::InvalidArgument;
    if (!valid_tiling_common(tiling, hw_binning)) return EmitStatus::InvalidArgument;
    if (!valid_tile_geom(tiling, tile)) return EmitStatus::InvalidArgument;
    if (hw_binning) {
        const uint64_t draw_off = static_cast<uint64_t>(tile.pipe) * draw_pitch;
        const uint64_t prim_off = static_cast<uint64_t>(tile.pipe) * prim_pitch;
        if (draw_off > 0xFFFFFFFFull || prim_off > 0xFFFFFFFFull) return EmitStatus::InvalidArgument;
    }
    const bool cond = is_pow2_nonzero(tile.slot_mask) &&
                      tiling.binning_possible != 0u && opts.has_cond_load_store;
    uint32_t dwords = hw_binning ? kA825TileSelectHwDwords : kA825TileSelectNoHwDwords;
    if (opts.custom_resolve) dwords += kA825TileRenderBeginDwords;
    if (cond) dwords += kA825CondLoadStoreDwords;
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    EmitStatus st = writer.ensure_budget(dwords);
    if (st != EmitStatus::Ok) return st;

    // tu_cmd_buffer.cc:1559-1859 (no-FDM; FDM patchpoints not modeled).
    st = emit_set_render_mode_seq(writer, RM6_BIN_RENDER_START, true);
    if (st != EmitStatus::Ok) return st;
    if (opts.custom_resolve) {
        // tu_cmd_buffer.cc:1613-1618: re-emit for custom_resolve on the final subpass.
        st = emit_render_begin_regs_seq(writer, false);
        if (st != EmitStatus::Ok) return st;
    }
    st = emit_bin_size_gmem_seq(writer, tiling.tile_w, tiling.tile_h, hw_binning);
    if (st != EmitStatus::Ok) return st;
    st = writer.reg32(A6XX_VFD_RENDER_MODE(.render_mode = RENDERING_PASS));
    if (st != EmitStatus::Ok) return st;

    const uint32_t x1 = tiling.tile_w * tile.tx;
    const uint32_t y1 = tiling.tile_h * tile.ty;
    const uint32_t x2 = std::min(x1 + tiling.tile_w, kA825MaxViewportSize);
    const uint32_t y2 = std::min(y1 + tiling.tile_h, kA825MaxViewportSize);
    st = emit_window_scissor_seq(writer, x1, y1, x2 - 1u, y2 - 1u);
    if (st != EmitStatus::Ok) return st;
    st = emit_window_offset_seq(writer, x1, y1);
    if (st != EmitStatus::Ok) return st;

    if (hw_binning) {
        // FD825 has_abs_bin_mask == 1 -> 5-dword CP_SET_BIN_DATA5_OFFSET with ABS_MASK(1).
        st = emit_pkt7_0(writer, CP_WAIT_FOR_ME);
        if (st != EmitStatus::Ok) return st;
        st = emit_pkt7_1(writer, CP_SET_MODE, 0x0u);
        if (st != EmitStatus::Ok) return st;
        const uint32_t w0 = tiling.pipe_sizes[tile.pipe] |
                            CP_SET_BIN_DATA5_0_VSC_N(tile.slot) |
                            CP_SET_BIN_DATA5_0_VSC_MASK(tile.slot_mask >> tile.slot) |
                            CP_SET_BIN_DATA5_0_ABS_MASK(ABS_MASK);
        const uint32_t body[5] = {
            w0,
            tile.slot_mask,
            tile.pipe * draw_pitch,
            tile.pipe * 4u,
            tile.pipe * prim_pitch,
        };
        st = writer.pkt7(CP_SET_BIN_DATA5_OFFSET, body, 5u);
        if (st != EmitStatus::Ok) return st;
    }

    // tu_cmd_buffer.cc:1679-1680: predicate between BIN_DATA5 and VISIBILITY_OVERRIDE.
    if (cond) {
        st = emit_cond_for_load_stores_seq(writer, tile.pipe, tile.slot, hw_binning);
        if (st != EmitStatus::Ok) return st;
    }

    st = emit_pkt7_1(writer, CP_SET_VISIBILITY_OVERRIDE, hw_binning ? 0u : 1u);
    if (st != EmitStatus::Ok) return st;
    st = emit_pkt7_1(writer, CP_SET_MODE, 0x0u);
    if (st != EmitStatus::Ok) return st;

    if (!hw_binning) {
        // else-if (props.has_hw_bin_scaling): FD825 has_hw_bin_scaling == 1.
        st = writer.reg32(GRAS_BIN_FOVEAT(A8XX, .binscaleen = false));
        if (st != EmitStatus::Ok) return st;
        st = writer.reg32(RB_BIN_FOVEAT(A8XX, .binscaleen = false));
        if (st != EmitStatus::Ok) return st;
    }
    return EmitStatus::Ok;
}

EmitStatus emit_a825_tile_select(IbWriter &writer, const NmA825GmemTiling &tiling,
                                 const A825TileGeom &tile, bool hw_binning,
                                 uint32_t draw_pitch, uint32_t prim_pitch) {
    const A825TileSelectOpts opts{false, false, false};
    return emit_a825_tile_select_ex(writer, tiling, tile, hw_binning, draw_pitch, prim_pitch,
                                    opts);
}

EmitStatus emit_a825_tile_render_begin_regs(IbWriter &writer) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    EmitStatus st = writer.ensure_budget(kA825TileRenderBeginDwords);
    if (st != EmitStatus::Ok) return st;
    return emit_render_begin_regs_seq(writer, false);
}

EmitStatus emit_a825_sysmem_render_begin_regs(IbWriter &writer) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    EmitStatus st = writer.ensure_budget(kA825SysmemRenderBeginDwords);
    if (st != EmitStatus::Ok) return st;
    return emit_render_begin_regs_seq(writer, true);
}

EmitStatus emit_a825_lrz_before_tile_null(IbWriter &writer) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    EmitStatus st = writer.ensure_budget(kA825LrzBufferNullDwords);
    if (st != EmitStatus::Ok) return st;
    return emit_lrz_buffer_null_seq(writer);
}

EmitStatus emit_a825_lrz_disable_cntl(IbWriter &writer) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    EmitStatus st = writer.ensure_budget(kA825LrzDisableCntlDwords);
    if (st != EmitStatus::Ok) return st;
    return emit_lrz_disable_cntl_seq(writer);
}

EmitStatus emit_a825_cond_for_load_stores(IbWriter &writer, uint32_t pipe, uint32_t slot,
                                          bool skip_wait_for_me) {
    if (pipe >= NM_A825_NUM_VSC_PIPES || slot >= 32u) return EmitStatus::InvalidArgument;
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    EmitStatus st = writer.ensure_budget(kA825CondLoadStoreDwords);
    if (st != EmitStatus::Ok) return st;
    return emit_cond_for_load_stores_seq(writer, pipe, slot, skip_wait_for_me);
}

EmitStatus emit_a825_tile_draw_end(IbWriter &writer, const NmA825GmemTiling &tiling,
                                   const A825TileGeom &tile, bool hw_binning,
                                   const A825TileSelectOpts &opts) {
    if (!valid_tiling_common(tiling, hw_binning)) return EmitStatus::InvalidArgument;
    if (!valid_tile_geom(tiling, tile)) return EmitStatus::InvalidArgument;
    const bool cond = opts.draw_cs_writes_to_cond_pred && is_pow2_nonzero(tile.slot_mask) &&
                      tiling.binning_possible != 0u && opts.has_cond_load_store;
    const uint32_t dwords = (hw_binning ? 2u : 0u) +
                            (cond ? kA825CondLoadStoreDwords : 0u);
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    if (dwords != 0u) {
        const EmitStatus st = writer.ensure_budget(dwords);
        if (st != EmitStatus::Ok) return st;
    }
    if (hw_binning) {
        // tu_cmd_buffer.cc:3715-3717: RM6_BIN_END_OF_DRAWS uses_gmem = true.
        const EmitStatus st = emit_set_render_mode_seq(writer, RM6_BIN_END_OF_DRAWS, true);
        if (st != EmitStatus::Ok) return st;
    }
    if (cond) {
        // tu_cmd_buffer.cc:3721-3724: predicate is re-emitted after the draw IB.
        return emit_cond_for_load_stores_seq(writer, tile.pipe, tile.slot, false);
    }
    return EmitStatus::Ok;
}

EmitStatus emit_a825_tile_store_begin(IbWriter &writer) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    EmitStatus st = writer.ensure_budget(kA825TileStoreBeginDwords);
    if (st != EmitStatus::Ok) return st;
    // tu_cmd_buffer.cc:2106 tu6_emit_tile_store_cs: { .mode = RM6_BIN_RESOLVE, .uses_gmem = true }.
    return emit_set_render_mode_seq(writer, RM6_BIN_RESOLVE, true);
}

EmitStatus emit_a825_tile_end(IbWriter &writer) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    EmitStatus st = writer.ensure_budget(kA825TileEndDwords);
    if (st != EmitStatus::Ok) return st;
    // tu_cmd_buffer.cc:3728-3730: tu_cs_emit_wfi(cs); tu_set_render_mode<CHIP>(cs, {RM6_BIN_RENDER_END}).
    st = emit_pkt7_0(writer, CP_WAIT_FOR_IDLE);
    if (st != EmitStatus::Ok) return st;
    return emit_set_render_mode_seq(writer, RM6_BIN_RENDER_END, false);
}

EmitStatus emit_a825_tile_render_end(IbWriter &writer, bool hw_binning) {
    if (!writer.segment_open()) return EmitStatus::NoOpenSegment;
    EmitStatus st = writer.ensure_budget(kA825TileRenderEndDwords);
    if (st != EmitStatus::Ok) return st;

    // tu_cmd_buffer.cc:3754 tu_lrz_tiling_end<A8XX> without an LRZ image view.
    st = emit_lrz_disable_cntl_seq(writer);
    if (st != EmitStatus::Ok) return st;
    // tu_lrz.cc:854-855 (gpu_dir_tracking false branch): FD_LRZ_FLUSH -> LRZ_CACHE_FLUSH.
    st = emit_event_seq(writer, LRZ_CACHE_FLUSH);
    if (st != EmitStatus::Ok) return st;

    // tu_cmd_buffer.cc:3764-3776: CP_EVENT_WRITE7(4) onchip resource-list overflow reset.
    const fd_reg_pair ev = CP_EVENT_WRITE7_0(.event = DUMMY_EVENT,
                                             .write_src = EV_WRITE_USER_32B,
                                             .write_dst = EV_DST_ONCHIP,
                                             .write_enabled = true);
    uint32_t flags = static_cast<uint32_t>(ev.value) |
                     CP_EVENT_WRITE7_0_CLEAR_RENDER_RESOURCE |
                     (hw_binning ? CP_EVENT_WRITE7_0_INC_BR_COUNT : 0u);
    // TU_ONCHIP_CB_RESLIST_OVERFLOW == 5 (tu_common.h enum tu_onchip_addr).
    const uint32_t body[4] = {flags, 5u, 0u, 0u};
    st = writer.pkt7(CP_EVENT_WRITE7, body, 4u);
    if (st != EmitStatus::Ok) return st;

    // tu_cmd_buffer.cc:3778: FD_CCU_CLEAN_BLIT_CACHE -> CCU_RESOLVE_CLEAN (needs_seqno=false).
    return emit_event_seq(writer, CCU_RESOLVE_CLEAN);
}

} // namespace nm::pm4::a825
