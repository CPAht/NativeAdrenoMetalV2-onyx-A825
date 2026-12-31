// SPDX-License-Identifier: BSD-2-Clause-Patent
// Adreno 825 (onyx / SM8735 / 0x44030000) sysmem resolve CP_BLIT (2D A2D engine) PM4 emitter.
//
// Bit-exact port of Mesa 85fda3b36405 src/freedreno/vulkan (A8XX path) for the r2d_ops branch
// of resolve_sysmem() (dst->image->layout[0].nr_samples == 1):
//   tu_clear_blit.cc:236-245   blit_format_color (fmt field)
//   tu_clear_blit.cc:247-280   blit_base_format (gmem == false)
//   tu_clear_blit.cc:256-279   format_to_ifmt
//   tu_clear_blit.cc:391-408   fixup_src_format / fixup_dst_format (S8 <-> Z24S8)
//   tu_clear_blit.cc:281-303   r2d_coords
//   tu_clear_blit.cc:414-445   r2d_src (VK_FILTER_NEAREST)
//   tu_clear_blit.cc:447-464   r2d_src_depth
//   tu_clear_blit.cc:466-479   r2d_src_stencil
//   tu_clear_blit.cc:546-566   r2d_dst
//   tu_clear_blit.cc:568-577   r2d_dst_depth
//   tu_clear_blit.cc:579-588   r2d_dst_stencil
//   tu_clear_blit.cc:605-699   r2d_setup_common (resolve_sysmem: aspect COLOR_BIT ->
//                              pixel_op disabled + blend factors zero, clear=false,
//                              blit_param=0, scissor=false)
//   tu_clear_blit.cc:701-720   r2d_setup (tu_emit_cache_flush_ccu(SYSMEM) when
//                              !cmd->state.pass -- caller composes emit_a825_sysmem_ccu)
//   tu_clear_blit.cc:729-756   r2d_run (CP_BLIT BLIT_OP_SCALE; RB_DBG_ECO_CNTL_blit magic /
//                              blit_wfi_quirk branches modeled from FD825 dev info)
//   tu_clear_blit.cc:3959-4027 resolve_sysmem (r2d_ops branch: setup, coords, per-layer
//                              coords/src/dst/run, teardown = no-op)
//   tu_image.cc:144-174        tu_layer_address / tu_layer_flag_address /
//                              tu_cs_image_ref_2d<A7XX+> / tu_cs_image_flag_ref
//   tu_image.h:26-33           tu_image_view_depth / tu_image_view_stencil
//   tu_common.h:229-233        for_each_layer
//
// FD825 device truth (oracle linked fd_dev_info_raw(0x44030000)):
//   magic.RB_DBG_ECO_CNTL == magic.RB_DBG_ECO_CNTL_blit == 0x00000000,
//   props.blit_wfi_quirk == 0 -> r2d_run emits only CP_BLIT(BLIT_OP_SCALE) (2 dwords).
//
// Deliberate scope limits (mirrors docs/T2-resolve-sysmem-20261231.md):
//   * r2d_ops 2D blit engine only: dst_multisampled (r3d_ops shader "unresolve" path) is
//     rejected with InvalidArgument;
//   * no clear path: resolve_sysmem always passes clear=false, aspect COLOR_BIT; the
//     scissor/rotate inputs exist for fidelity and are validated by the caller;
//   * view dwords (TPL1_A2D_SRC_TEXTURE_INFO/SIZE, RB_A2D_DEST_BUFFER_INFO, pitches, base /
//     layer / ubwc / flag addresses, depth/stencil plane fields) are caller inputs computed
//     by the T2.1 fdl6 view / layout layer, exactly as Mesa reads them from struct fdl6_view;
//   * pipe_format -> (fmt, ifmt, output_ifmt_type, srgb, half_precision) mapping is the
//     caller's format-table job; this module consumes the resulting enum values plus the
//     S8/Z24S8 fixup class, so no util_format table is duplicated here;
//   * the cache-flush preamble emitted by r2d_setup when !cmd->state.pass
//     (tu_emit_cache_flush_ccu<A8XX>(TU_CMD_CCU_SYSMEM)) is emit_a825_sysmem_ccu() in
//     sysmem_emit_a825.hpp and is composed by the caller;
//   * r2d_teardown is empty (0 dwords).
//
// All functions validate every argument and reserve the exact dword count with
// IbWriter::ensure_budget() *before* writing, so a refused call leaves the IB untouched.
#pragma once

#include <cstdint>

#include "pm4_a825/ib_writer_a825.hpp"
#include "pm4_a825/pm4_a825_hw.h"

namespace nm::pm4::a825 {

// Exact dword counts of each emitted sequence (segment preamble excluded).
constexpr uint32_t kA825A2dSetupDwords = 10u;          // 5 single-register pkt4 writes
constexpr uint32_t kA825A2dCoordsDstDwords = 3u;       // GRAS_A2D_DEST_TL/BR adjacent pkt4 pair
constexpr uint32_t kA825A2dCoordsSrcDwords = 5u;       // GRAS_A2D_SRC_XMIN/XMAX/YMIN/YMAX
constexpr uint32_t kA825A2dCoordsFullDwords = kA825A2dCoordsDstDwords + kA825A2dCoordsSrcDwords;
constexpr uint32_t kA825A2dSrcColorDwords = 10u;       // pkt4(5) + flag pkt4(3)
constexpr uint32_t kA825A2dSrcDepthDwords = 10u;       // pkt4(5) + flag pkt4(3)
constexpr uint32_t kA825A2dSrcStencilDwords = 6u;      // pkt4(5) only (no flag packet)
constexpr uint32_t kA825A2dDstColorDwords = 9u;        // pkt4(4) + flag pkt4(3)
constexpr uint32_t kA825A2dDstDepthDwords = 9u;        // pkt4(4) + flag pkt4(3)
constexpr uint32_t kA825A2dDstStencilDwords = 5u;      // pkt4(4) only (no flag packet)
constexpr uint32_t kA825A2dRunDwords = 2u;             // FD825: CP_BLIT(BLIT_OP_SCALE) only
constexpr uint32_t kA825A2dRunWfiDwords = 1u;          // CP_WAIT_FOR_IDLE (idle/quirk branches)

// FD825 r2d_run device truth (oracle: fd_dev_info_raw(0x44030000)).
constexpr uint32_t kA825Fd825RbDbgEcoCntl = 0x00000000u;
constexpr uint32_t kA825Fd825RbDbgEcoCntlBlit = 0x00000000u;
constexpr bool kA825Fd825BlitWfiQuirk = false;

// Mesa enum a6xx_rotation value used by resolve_sysmem (blit_param == 0).
constexpr uint32_t kA825A2dResolveRotate = 0u;

enum class A825A2dSrcKind : uint32_t {
    Color = 0,
    Depth = 1,
    Stencil = 2,
};

enum class A825A2dDstKind : uint32_t {
    Color = 0,
    Depth = 1,
    Stencil = 2,
};

// Mesa pipe_format equivalence classes that drive fixup_src_format / fixup_dst_format.
enum class A825A2dFormatClass : uint32_t {
    Other = 0,   // any format not involved in the S8 <-> Z24S8 fixup
    S8Uint = 1,  // PIPE_FORMAT_S8_UINT
    Z24S8 = 2,   // PIPE_FORMAT_Z24_UNORM_S8_UINT or PIPE_FORMAT_Z24_UNORM_S8_UINT_AS_R8G8B8A8
};

struct A825A2dRect {
    int32_t x = 0;
    int32_t y = 0;
    uint32_t w = 0;
    uint32_t h = 0;
};

// r2d_setup_common inputs after format-table resolution (see header scope notes).
struct A825A2dSetup {
    enum a6xx_format fmt = FMT6_8_8_8_8_UNORM;   // blit_base_format(dst, ubwc, false) after fixup_dst_format
    enum a6xx_2d_ifmt ifmt = R2D_UNORM8;         // format_to_ifmt(dst after fixup_dst_format)
    enum a6xx_sp_a2d_output_ifmt_type output_ifmt_type = OUTPUT_IFMT_2D_FLOAT;
    enum a6xx_rotation rotate = ROTATE_0;        // blit_param (0 for resolve_sysmem)
    bool srgb = false;                           // util_format_is_srgb(effective dst format)
    bool clear = false;                          // solid_color (false for resolve_sysmem)
    bool scissor = false;                        // false for resolve_sysmem
    bool half_precision = false;                 // float16 src || R11G11B10
};

// fdl6_view subset read by the r2d resolve path (caller computed, 48-bit VAs).
struct A825A2dView {
    uint32_t src_texture_info = 0;   // TPL1_A2D_SRC_TEXTURE_INFO (A8XX layout mirror of fdl6_view)
    uint32_t src_texture_size = 0;   // TPL1_A2D_SRC_TEXTURE_SIZE
    uint64_t base_addr = 0;
    uint64_t layer_size = 0;
    uint32_t pitch = 0;              // bytes
    uint32_t dest_buffer_info = 0;   // RB_A2D_DEST_BUFFER_INFO
    uint64_t ubwc_addr = 0;          // flag buffer base
    uint64_t ubwc_layer_size = 0;
    uint32_t flag_pitch = 0;         // FLAG_BUFFER_PITCH
    uint64_t depth_base_addr = 0;
    uint64_t depth_layer_size = 0;
    uint32_t depth_pitch = 0;
    uint64_t stencil_base_addr = 0;
    uint64_t stencil_layer_size = 0;
    uint32_t stencil_pitch = 0;
    A825A2dFormatClass format_class = A825A2dFormatClass::Other; // view's own pipe format class
};

// r2d_run inputs (FD825 defaults: magic equal, no WFI quirk).
struct A825A2dRunCfg {
    uint32_t rb_dbg_eco_cntl = kA825Fd825RbDbgEcoCntl;
    uint32_t rb_dbg_eco_cntl_blit = kA825Fd825RbDbgEcoCntlBlit;
    bool blit_wfi_quirk = kA825Fd825BlitWfiQuirk;
};

// Dword count of r2d_run for the given magic / quirk configuration.
inline constexpr uint32_t a825_a2d_run_dwords(const A825A2dRunCfg &cfg) {
    return cfg.rb_dbg_eco_cntl != cfg.rb_dbg_eco_cntl_blit
               ? (1u + 2u) + (cfg.blit_wfi_quirk ? kA825A2dRunWfiDwords : 0u) +
                     kA825A2dRunDwords + (1u + 2u)
               : kA825A2dRunDwords + (cfg.blit_wfi_quirk ? kA825A2dRunWfiDwords : 0u);
}

// r2d_setup_common: 10 dwords (RB_A2D_PIXEL_CNTL, RB_A2D_BLT_CNTL, GRAS_A2D_BLT_CNTL,
// TPL1_A2D_BLT_CNTL, SP_A2D_OUTPUT_INFO).
EmitStatus emit_a825_a2d_setup(IbWriter &writer, const A825A2dSetup &setup);

// r2d_coords: GRAS_A2D_DEST_TL/BR (3 dwords) + GRAS_A2D_SRC_XMIN/XMAX/YMIN/YMAX (5 dwords,
// skipped when src_x == -1 == blt_no_coord.x). dst must be 14-bit in range; src coords
// (when emitted) 17-bit in range; w/h >= 1.
EmitStatus emit_a825_a2d_coords(IbWriter &writer, int32_t dst_x, int32_t dst_y,
                                int32_t src_x, int32_t src_y, uint32_t w, uint32_t h);

// r2d_src*: one view's source setup for layer `layer`.
//   Color   : pkt4 TPL1_A2D_SRC_TEXTURE_INFO..PITCH (5 values) + flag pkt4 (3 values),
//             applying fixup_src_format (S8 src -> Z24S8 dst -> FMT6_A8_UNORM);
//   Depth   : same packets with COLOR_FORMAT forced to FMT6_32_FLOAT, depth base/pitch;
//   Stencil : pkt4 with COLOR_FORMAT forced to FMT6_8_UINT and FLAGS cleared, stencil
//             base/pitch, no flag packet.
EmitStatus emit_a825_a2d_src(IbWriter &writer, const A825A2dView &view, uint32_t layer,
                             A825A2dSrcKind kind, A825A2dFormatClass dst_format_class);

// r2d_dst*: one view's destination setup for layer `layer`.
//   Color   : pkt4 RB_A2D_DEST_BUFFER_INFO(4 values) + flag pkt4(3 values), applying
//             fixup_dst_format (S8 dst <- Z24S8 src -> FMT6_A8_UNORM);
//   Depth   : pkt4 with COLOR_FORMAT forced to FMT6_32_FLOAT, depth base/pitch + flag;
//   Stencil : pkt4 with COLOR_FORMAT forced to FMT6_8_UINT, FLAGS cleared, stencil
//             base/pitch, no flag packet.
EmitStatus emit_a825_a2d_dst(IbWriter &writer, const A825A2dView &view, uint32_t layer,
                             A825A2dDstKind kind, A825A2dFormatClass src_format_class);

// r2d_run: [eco mismatch: WFI, write RB_DBG_ECO_CNTL_blit] [blit_wfi_quirk: WFI]
// CP_BLIT(CP_BLIT_0_OP(BLIT_OP_SCALE)) [eco mismatch: WFI, restore RB_DBG_ECO_CNTL].
EmitStatus emit_a825_a2d_run(IbWriter &writer, const A825A2dRunCfg &cfg = {});

// resolve_sysmem (r2d_ops branch) for one tu_resolve_sysmem() pass:
//   setup; if (!per_layer_rect) coords; for each active layer {coords if per-layer; src;
//   dst; run}; teardown = 0 dwords.
// Layer iteration follows Mesa for_each_layer(): if layer_mask != 0 iterate
// 0..floor(log2(layer_mask)) taking set bits, else 0..layers-1.
struct A825ResolveSysmemPass {
    A825A2dSetup setup{};
    A825A2dView src{};
    A825A2dView dst{};
    A825A2dSrcKind src_kind = A825A2dSrcKind::Color;
    A825A2dDstKind dst_kind = A825A2dDstKind::Color;
    bool dst_multisampled = false;   // r3d_ops path -> InvalidArgument
    uint32_t layers = 0;             // fb->layers (1..64)
    uint32_t layer_mask = 0;         // multiview_mask (0 => all layers)
    bool per_layer_rect = false;
    const A825A2dRect *rects = nullptr; // 1 rect (!per_layer_rect) or `layers` rects
    A825A2dRunCfg run{};
};

// Dword count of emit_a825_resolve_sysmem_2d for a valid pass (0 if invalid).
uint32_t a825_resolve_sysmem_2d_dwords(const A825ResolveSysmemPass &pass);

EmitStatus emit_a825_resolve_sysmem_2d(IbWriter &writer, const A825ResolveSysmemPass &pass);

} // namespace nm::pm4::a825
