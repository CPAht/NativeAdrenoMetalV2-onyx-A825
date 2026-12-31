// SPDX-License-Identifier: BSD-2-Clause-Patent
// Adreno 825 (onyx / SM8735 / 0x44030000) resolve / store blit PM4 emitter.
//
// Bit-exact port of Mesa 85fda3b36405 src/freedreno/vulkan (A8XX path, fast-path
// blit-event resolves/stores, no FDM):
//   tu_clear_blit.cc:2282-2315   event_blit_setup
//   tu_clear_blit.cc:2341-2390   event_blit_run
//   tu_image.cc:144-169          tu_layer_address / tu_layer_flag_address /
//                                tu_cs_image_ref_2d<A7XX+> / tu_cs_image_flag_ref
//   tu_clear_blit.cc:4090-4105   tu_emit_resolve_group (CCU_END_RESOLVE_GROUP)
//   tu_clear_blit.cc:5504-5506   tu_emit_blit BLIT_EVENT_STORE_AND_CLEAR clear-color block
//   tu_cmd_buffer.cc:1095-1127   tu6_emit_blit_scissor
//   tu_cmd_buffer.cc:165-189     tu_emit_raw_event_write / tu_emit_event_write<A7XX+>
//                                (freedreno_gpu_event.h A7XX+ rows: CCU_RESOLVE and
//                                CCU_END_RESOLVE_GROUP are needs_seqno=false raw events)
//
// SCALAR REGISTER dwords (no address expansion) are emitted through pkt4; 64-bit
// addresses from view fields are emitted as low dword then high dword exactly like
// tu_cs_emit_qw().
//
// Deliberate scope limits (mirrors docs/T2-resolve-vsc-20261231.md):
//   * view dwords (RB_RESOLVE_SYSTEM_BUFFER_INFO, pitches, base/flag addresses) are
//     caller inputs computed by the T2.1 fdl6 view / descriptor layer, exactly as
//     Mesa reads them from struct fdl6_view;
//   * no FDM / subsampled render area patchpoints (tu_create_fdm_bin_patchpoint);
//   * no 2D/3D slow-path blits (store_3d_blit / store_cp_blit / tu6_emit_blit_consts_load):
//     this module covers the blit-event fast path only (event_blit_setup/run);
//   * no predicate / CP_COND_REG_EXEC wrappers (TU_PREDICATE_FAST_STORE,
//     TU_PREDICATE_NO_FAST_STORE, load/store cond exec) -- callers wrap as needed;
//   * RB_RESOLVE_OPERATION clear_mask is passed through, the aspect/format ->
//     clear-mask mapping (aspect_write_mask_generic_clear) is the caller's job.
//
// All functions validate every argument and reserve the exact dword count with
// IbWriter::ensure_budget() *before* writing, so a refused call leaves the IB untouched.
#pragma once

#include <cstdint>

#include "pm4_a825/ib_writer_a825.hpp"

namespace nm::pm4::a825 {

// Exact dword counts of each emitted sequence (segment preamble excluded).
constexpr uint32_t kA825BlitSetupDwords = 6u;        // GMEM_BUFFER_INFO(2) + RESOLVE_CNTL_0(2) + RESOLVE_OPERATION(2)
constexpr uint32_t kA825BlitClearColorDwords = 5u;   // CLEAR_COLOR_DW0 pkt4 x4
constexpr uint32_t kA825BlitScissorDwords = 3u;      // RESOLVE_CNTL_1 + RESOLVE_CNTL_2 adjacent pkt4 pair
constexpr uint32_t kA825ResolveGroupEndDwords = 2u;  // CP_EVENT_WRITE7(CCU_END_RESOLVE_GROUP)
constexpr uint32_t kA825BlitDstBaseDwords = 7u;      // SYSTEM_BUFFER_INFO(5) + CCU_RESOLVE event(2)
constexpr uint32_t kA825BlitDstFlagDwords = 4u;      // SYSTEM_FLAG_BUFFER_BASE pkt4 x3
constexpr uint32_t kA825BlitDstGmemDwords = 2u;      // RB_RESOLVE_GMEM_BUFFER_BASE
constexpr uint32_t kA825BlitDst2dDwords =
    kA825BlitDstBaseDwords + kA825BlitDstFlagDwords + kA825BlitDstGmemDwords; // 13 (att present)
constexpr uint32_t kA825BlitDstStencilDwords =
    kA825BlitDstBaseDwords + kA825BlitDstGmemDwords;                          // 9 (separate stencil, att present)

// Mesa enum a6xx_blit_event_type.
enum class A825BlitEvent : uint32_t {
    Store = 0,
    StoreAndClear = 1,
    Clear = 2,
    Load = 3,
};

// event_blit_setup inputs (attach fields + resolve-group buffer id).
struct A825BlitSetup {
    uint32_t samples = 1;            // VkSampleCountFlagBits: 1, 2, 4 or 8
    A825BlitEvent type = A825BlitEvent::Store;
    bool is_int = false;             // vk_format_is_int(att->format)
    bool is_depth_or_stencil = false; // vk_format_is_depth_or_stencil(att->format)
    uint32_t clear_mask = 0;         // aspect_write_mask_generic_clear(...) (4 bits)
    uint32_t buffer_id = 0;          // tu_resolve_group_include_buffer (0..9)
};

// event_blit_run dst inputs: fdl6_view-derived dwords for one layer.
// The layer address is base_addr + layer_size * layer (resp. ubwc_addr +
// ubwc_layer_size * layer); for separate stencil, stencil_addr is used directly
// (Mesa passes the per-layer address already added by the caller).
struct A825BlitDstView {
    bool is_d32s8 = false;           // image->vk.format == VK_FORMAT_D32_SFLOAT_S8_UINT
    uint32_t system_buffer_info = 0; // fdl6_view::RB_RESOLVE_SYSTEM_BUFFER_INFO
    uint64_t base_addr = 0;
    uint64_t layer_size = 0;
    uint32_t pitch = 0;              // fdl6_view::pitch (bytes; 64-byte unit in A2D reg)
    uint64_t ubwc_addr = 0;
    uint64_t ubwc_layer_size = 0;
    uint32_t flag_pitch = 0;         // fdl6_view::FLAG_BUFFER_PITCH
    uint64_t depth_addr = 0;         // D32S8 depth view (per-layer, precomputed)
    uint32_t depth_pitch = 0;
    uint64_t stencil_addr = 0;       // D32S8 stencil view (per-layer, precomputed)
    uint32_t stencil_pitch = 0;
};

// Attachment GMEM offset (tu_attachment_gmem_offset / _stencil; 0 when att == NULL,
// i.e. a sysmem texture resolve target with no GMEM source attachment).
struct A825BlitGmemBase {
    bool present = false;
    uint32_t offset = 0;
};

// event_blit_setup: RB_RESOLVE_GMEM_BUFFER_INFO(samples) pkt4, RB_RESOLVE_CNTL_0 = 0
// pkt4, RB_RESOLVE_OPERATION(type, sample_0, depth, clear_mask, buffer_id) pkt4.
EmitStatus emit_a825_blit_setup(IbWriter &writer, const A825BlitSetup &setup);

// tu_emit_blit fast-path prologue for BLIT_EVENT_STORE_AND_CLEAR: pkt4 write of
// RB_RESOLVE_CLEAR_COLOR_DW0..DW3 (emitted *before* emit_a825_blit_setup).
EmitStatus emit_a825_blit_clear_color(IbWriter &writer, const uint32_t values[4]);

// tu6_emit_blit_scissor: RB_RESOLVE_CNTL_1(x1,y1) + RB_RESOLVE_CNTL_2(x2,y2) as one
// adjacent pkt4 pair. Empty rect (w == 0 || h == 0) emits nothing (Ok). `align`
// expands the rect to gmem_align_w x gmem_align_h boundaries (FD825: 64x32).
EmitStatus emit_a825_blit_scissor(IbWriter &writer, uint32_t gmem_align_w, uint32_t gmem_align_h,
                                  uint32_t x, uint32_t y, uint32_t w, uint32_t h, bool align);

// event_blit_run: pkt4 write of RB_RESOLVE_SYSTEM_BUFFER_INFO..(4 dwords), optional
// flag-buffer pkt4 (3 dwords; color path and D32S8 depth path), optional
// RB_RESOLVE_GMEM_BUFFER_BASE pkt4, then the CCU_RESOLVE CP_EVENT_WRITE7.
// Separate-stencil D32S8 uses FMT6_8_UINT with FLAGS cleared and
// RB_RESOLVE_SYSTEM_BUFFER_PITCH, and emits no flag-buffer packet.
EmitStatus emit_a825_blit_dst(IbWriter &writer, const A825BlitDstView &view, uint32_t layer,
                              bool separate_stencil, const A825BlitGmemBase &gmem);

// tu_emit_resolve_group: CP_EVENT_WRITE7(CCU_END_RESOLVE_GROUP), needs_seqno=false.
EmitStatus emit_a825_resolve_group_end(IbWriter &writer);

} // namespace nm::pm4::a825
