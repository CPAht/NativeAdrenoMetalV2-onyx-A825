// SPDX-License-Identifier: BSD-2-Clause-Patent
// T2.20 oracle: independent re-derivation of the two byte streams the LRZ begin chain composes --
// the fast-clear begin chain (37 dwords) and `tu6_dirty_lrz_fc` (41 dwords) -- straight from the
// pinned Mesa pack structs. Used to generate cpp/pm4-a825/tests/lrz_begin_golden_a825.hpp.
//
// Sources mirrored (Mesa 85fda3b36405):
//   src/freedreno/vulkan/tu_clear_blit.cc:2511-2547  tu6_dirty_lrz_fc
//   src/freedreno/vulkan/tu_clear_blit.cc:303-379    r2d_clear_value (default branch, R32_UINT)
//   src/freedreno/vulkan/tu_clear_blit.cc:175-214    format_to_ifmt  (R32_UINT -> R2D_INT32)
//   src/freedreno/vulkan/tu_clear_blit.cc:605-697    r2d_setup_common (pure_uint -> OUTPUT_IFMT_2D_UINT)
//   src/freedreno/fdl/fd6_format_table.c:139         VTC(R32_UINT, 32_UINT, WZYX)
//   src/freedreno/common/freedreno_lrz.h:112-190     fd_lrzfc_layout<A8XX>: fc1 @0, fc2 @0x1000
//
// Build: g++ -std=c++20 -w -I <repo>/source/nativemetal-825/cpp/pm4-a825/include \
//                 -I <repo>/source/nativemetal-825/cpp/pm4-a740/third_party/mesa-registers/generated \
//                 dirty_fc_oracle.cpp -o dirty_fc_oracle
// Run:   ./dirty_fc_oracle > lrz_begin_golden_a825.hpp
#include <cstdint>
#include <cstdio>
#include <vector>

#include "pm4_a825/mesa_a825_regs.hpp"

namespace {

std::vector<uint32_t> g_out;

void pkt4(uint32_t reg, const uint32_t *vals, uint32_t n) {
    g_out.push_back(pm4_pkt4_hdr(static_cast<uint16_t>(reg), static_cast<uint16_t>(n)));
    for (uint32_t i = 0; i < n; i++) g_out.push_back(vals[i]);
}

constexpr uint64_t kFcIova = 0x0000'0002'5000'0000ull;
constexpr uint32_t kFcBankBytes = 4096u;  // sizeof(fd_lrzfc_layout<A8XX>::fc1) == 2048 * 2
constexpr uint32_t kFc2Offset = 0x1000u;

void bank(uint64_t va) {
    struct A6XX_RB_A2D_DEST_BUFFER_INFO di{};
    di.color_format = FMT6_32_UINT;
    di.color_swap = WZYX;
    di.srgb = false;
    fd_reg_pair info = pack_A6XX_RB_A2D_DEST_BUFFER_INFO(di);

    struct A6XX_RB_A2D_DEST_BUFFER_BASE ba{};
    ba.qword = va;
    fd_reg_pair base = pack_A6XX_RB_A2D_DEST_BUFFER_BASE(ba);

    struct A6XX_RB_A2D_DEST_BUFFER_PITCH pi{};
    pi.rb_a2d_dest_buffer_pitch = kFcBankBytes; // bytes; the pack shifts right by 6
    fd_reg_pair pitch = pack_A6XX_RB_A2D_DEST_BUFFER_PITCH(pi);

    struct __GRAS_A2D_DEST_TL tl{};
    tl.x = 0; tl.y = 0;
    fd_reg_pair tl_pair = __GRAS_A2D_DEST_TL<A8XX>(tl);

    struct __GRAS_A2D_DEST_BR br{};
    br.x = kFcBankBytes / 4u - 1u; // extent { sizeof(fc1) / 4, 1 }
    br.y = 0;
    fd_reg_pair br_pair = __GRAS_A2D_DEST_BR<A8XX>(br);

    uint32_t v = static_cast<uint32_t>(info.value);  pkt4(info.reg, &v, 1);
    uint32_t bv[2] = {static_cast<uint32_t>(base.value & 0xffffffffu),
                      static_cast<uint32_t>(base.value >> 32)};
    pkt4(base.reg, bv, 2);
    v = static_cast<uint32_t>(pitch.value);          pkt4(pitch.reg, &v, 1);
    v = static_cast<uint32_t>(tl_pair.value);        pkt4(tl_pair.reg, &v, 1);
    v = static_cast<uint32_t>(br_pair.value);        pkt4(br_pair.reg, &v, 1);

    struct CP_BLIT_0 op{};
    op.op = BLIT_OP_SCALE;
    fd_reg_pair blit = pack_CP_BLIT_0(op);
    g_out.push_back(pm4_pkt7_hdr(CP_BLIT, 1));
    g_out.push_back(static_cast<uint32_t>(blit.value));
}

// ---------------------------------------------------------------- the fast-clear begin chain
//
// tu_lrz.cc:534-604 for the canonical case: valid_at_start, gpu_dir_tracking, fast_clear,
// no reuse, no store. LRZ layout numbers are the ones lrz_layout_a825 produces for
// 1280x2772 / 1 sample / 2 slices (pitch 128 x 16-bit, clear height 704, buffer size 180224 B),
// so the golden pins the *interface* between T2.17 and this chain, not just the packets.
constexpr uint64_t kLrzIova = 0x0000'0002'4000'0000ull;
constexpr uint32_t kPitchField = 256u;        // lrz_pitch * 2 bytes
constexpr uint32_t kArrayPitch = 180224u;     // lrz_layer_size
constexpr uint32_t kDoubleBufferPitch = 180224u;
constexpr uint32_t kSlicePitch = 90112u;

std::vector<uint32_t> g_chain;

void cpkt7(uint32_t opcode, const uint32_t *body, uint32_t n) {
    g_chain.push_back(pm4_pkt7_hdr(static_cast<uint8_t>(opcode), static_cast<uint16_t>(n)));
    for (uint32_t i = 0; i < n; i++) g_chain.push_back(body[i]);
}

void event7(uint32_t event) {
    const uint32_t body[1] = {
        CP_EVENT_WRITE7_0_EVENT(static_cast<vgt_event_type>(event)) |
            CP_EVENT_WRITE7_0_WRITE_SRC(EV_WRITE_USER_32B) |
            CP_EVENT_WRITE7_0_WRITE_DST(EV_DST_RAM),
    };
    cpkt7(CP_EVENT_WRITE7, body, 1u);
}

void chain_pkt4(uint32_t reg, const uint32_t *vals, uint32_t n) {
    g_chain.push_back(pm4_pkt4_hdr(static_cast<uint16_t>(reg), static_cast<uint16_t>(n)));
    for (uint32_t i = 0; i < n; i++) g_chain.push_back(vals[i]);
}

void chain() {
    // 1) tu_lrz_cb_begin: BV{ fc_iova | ENCODING(BV_RES_LRZ) }, BR count 0
    {
        const uint64_t bv = kFcIova | (2ull << 62); // BV_RES_LRZ == 2, encoding at bits 62..63
        const uint32_t payload[4] = {1u, static_cast<uint32_t>(bv),
                                     static_cast<uint32_t>(bv >> 32), 0u};
        cpkt7(CP_RESOURCE_LIST, payload, 4u);
    }

    // 2) tu6_emit_lrz_buffer: 8 (reg, value) pairs in a CP_CONTEXT_REG_BUNCH
    {
        // the address macros expand to a (reg, reg + 1) pair list, exactly as the C emitter uses them
        const fd_reg_pair base[2] = {GRAS_LRZ_BUFFER_BASE(A8XX, .qword = kLrzIova)};
        fd_reg_pair pitch =
            GRAS_LRZ_BUFFER_PITCH(A8XX, .pitch = kPitchField, .array_pitch = kArrayPitch);
        const fd_reg_pair fc[2] = {A6XX_GRAS_LRZ_FAST_CLEAR_BUFFER_BASE(.qword = kFcIova)};
        fd_reg_pair depth = GRAS_LRZ_DEPTH_BUFFER_INFO(A8XX, .depth_format = (a6xx_depth_format)3);
        fd_reg_pair cb = GRAS_LRZ_CB_CNTL(A8XX, .double_buffer_pitch = kDoubleBufferPitch);
        fd_reg_pair slice = GRAS_LRZ_BUFFER_SLICE_PITCH(A8XX, .dword = kSlicePitch);

        const uint32_t pairs[16] = {
            base[0].reg, static_cast<uint32_t>(base[0].value),
            base[0].reg + 1u, static_cast<uint32_t>(base[0].value >> 32),
            pitch.reg, static_cast<uint32_t>(pitch.value),
            fc[0].reg, static_cast<uint32_t>(fc[0].value),
            fc[0].reg + 1u, static_cast<uint32_t>(fc[0].value >> 32),
            depth.reg, static_cast<uint32_t>(depth.value),
            cb.reg, static_cast<uint32_t>(cb.value),
            slice.reg, static_cast<uint32_t>(slice.value),
        };
        cpkt7(CP_CONTEXT_REG_BUNCH, pairs, 16u);
    }

    // 3) FD_LRZ_FLIP inside CP_COND_REG_EXEC(MODE=PRED_TEST, PRED_BIT=CB_ENABLED=2, dwords=2)
    {
        const uint32_t cond[2] = {
            CP_COND_REG_EXEC_0_MODE(PRED_TEST) | CP_COND_REG_EXEC_0_PRED_BIT(2u), 2u};
        cpkt7(CP_COND_REG_EXEC, cond, 2u);
        event7(LRZ_FLIP_BUFFER);
    }

    // 4) GRAS_LRZ_VIEW_INFO (real view: base_layer 0, layer_count 1, mip 0)
    {
        fd_reg_pair v = A6XX_GRAS_LRZ_VIEW_INFO(.base_layer = 0u, .layer_count = 1u,
                                                .base_mip_level = 0u);
        const uint32_t one[1] = {static_cast<uint32_t>(v.value)};
        chain_pkt4(v.reg, one, 1u);
    }

    // 5) GRAS_LRZ_CNTL(enable) + GRAS_LRZ_CNTL2(disable_on_wrong_dir, fc_enable)
    {
        fd_reg_pair cntl = GRAS_LRZ_CNTL(A8XX, .enable = true, .lrz_write = false,
                                         .z_write_enable = false, .z_bounds_enable = false,
                                         .dir = (a6xx_lrz_dir_status)0, .dir_write = false,
                                         .z_func = FUNC_NEVER);
        fd_reg_pair cntl2 = GRAS_LRZ_CNTL2(A8XX, .disable_on_wrong_dir = true, .fc_enable = true);
        const uint32_t c1[1] = {static_cast<uint32_t>(cntl.value)};
        chain_pkt4(cntl.reg, c1, 1u);
        const uint32_t c2[1] = {static_cast<uint32_t>(cntl2.value)};
        chain_pkt4(cntl2.reg, c2, 1u);
    }

    // 6) GRAS_LRZ_DEPTH_CLEAR(1.0f) then FD_LRZ_CLEAR
    {
        fd_reg_pair dc = GRAS_LRZ_DEPTH_CLEAR(A8XX, .gras_lrz_depth_clear = 1.0f);
        const uint32_t one[1] = {static_cast<uint32_t>(dc.value)};
        chain_pkt4(dc.reg, one, 1u);
        event7(LRZ_CLEAR);
    }
}

} // namespace

int main() {
    // 1) r2d_setup_common(R32_UINT, aspect = COLOR, clear = true, blit_param = 0)
    struct A6XX_RB_A2D_PIXEL_CNTL pc{};
    pc.pixel_op = PIXEL_OP_DISABLED;
    pc.color_src_factor = FACTOR_ZERO;
    pc.color_dst_factor = FACTOR_ZERO;
    pc.alpha_src_factor = FACTOR_ZERO;
    pc.alpha_dst_factor = FACTOR_ZERO;
    fd_reg_pair r1 = pack_A6XX_RB_A2D_PIXEL_CNTL(pc);

    struct A6XX_RB_A2D_BLT_CNTL rb{};
    rb.rotate = ROTATE_0;
    rb.solid_color = true;
    rb.color_format = FMT6_32_UINT;
    rb.scissor = false;
    rb.is_src_yuv = false;
    rb.mask = 0xf;
    rb.ifmt = R2D_INT32;
    fd_reg_pair r2 = pack_A6XX_RB_A2D_BLT_CNTL(rb);

    struct __GRAS_A2D_BLT_CNTL gr{};
    gr.rotate = ROTATE_0;
    gr.solid_color = true;
    gr.color_format = FMT6_32_UINT;
    gr.scissor = false;
    gr.is_src_yuv = false;
    gr.mask = 0xf;
    gr.ifmt = R2D_INT32;
    fd_reg_pair r3 = __GRAS_A2D_BLT_CNTL<A8XX>(gr);

    struct __TPL1_A2D_BLT_CNTL tp{};
    tp.raw_copy = false;
    tp.type = A6XX_TEX_2D;
    fd_reg_pair r4 = __TPL1_A2D_BLT_CNTL<A8XX>(tp);

    struct __SP_A2D_OUTPUT_INFO sp{};
    sp.half_precision = false;
    sp.ifmt_type = OUTPUT_IFMT_2D_UINT;
    sp.color_format = FMT6_32_UINT;
    sp.srgb = false;
    sp.mask = 0xf;
    fd_reg_pair r5 = __SP_A2D_OUTPUT_INFO<A8XX>(sp);

    uint32_t v = static_cast<uint32_t>(r1.value); pkt4(r1.reg, &v, 1);
    v = static_cast<uint32_t>(r2.value);          pkt4(r2.reg, &v, 1);
    v = static_cast<uint32_t>(r3.value);          pkt4(r3.reg, &v, 1);
    v = static_cast<uint32_t>(r4.value);          pkt4(r4.reg, &v, 1);
    v = static_cast<uint32_t>(r5.value);          pkt4(r5.reg, &v, 1);

    // 2) r2d_clear_value(R32_UINT): DW0 = 0xffffffff, the rest zero
    uint32_t cc[4] = {0xffffffffu, 0u, 0u, 0u};
    pkt4(REG_A6XX_RB_A2D_CLEAR_COLOR_DW0, cc, 4);

    // 3) fc1 then fc2 (HAS_BIDIR), setup reused
    bank(kFcIova);
    bank(kFcIova + kFc2Offset);

    chain();

    std::printf("// T2.20 LRZ begin chain golden (generated by evidence/T2-lrz-begin/lrz_begin_oracle.cpp)\n");
    std::printf("// canonical case: valid_at_start, gpu_dir_tracking, fast_clear, no reuse, no store\n");
    std::printf("// lrz_iova = 0x%08llx, fc_iova = 0x%08llx, pitch field %u, buffer size %u\n",
                static_cast<unsigned long long>(kLrzIova), static_cast<unsigned long long>(kFcIova),
                kPitchField, kDoubleBufferPitch);
    std::printf("static const uint32_t kGoldenLrzBeginFast[] = {\n    ");
    for (size_t i = 0; i < g_chain.size(); i++) {
        std::printf("0x%08xu,", g_chain[i]);
        if ((i % 8) == 7 && i + 1 != g_chain.size()) std::printf("\n    ");
        else std::printf(" ");
    }
    std::printf("\n};\n");
    std::printf("static constexpr uint32_t kGoldenLrzBeginFast_count = %u;\n\n",
                (uint32_t)g_chain.size());

    std::printf("// T2.20 dirty_lrz_fc golden\n");
    std::printf("// fc_iova = 0x%08llx; fc1 @+0, fc2 @+0x%x; pitch %u B; extent { %u, 1 }\n",
                static_cast<unsigned long long>(kFcIova), kFc2Offset, kFcBankBytes, kFcBankBytes / 4u);
    std::printf("static const uint32_t kGoldenDirtyLrzFc[] = {\n    ");
    for (size_t i = 0; i < g_out.size(); i++) {
        std::printf("0x%08xu,", g_out[i]);
        if ((i % 8) == 7 && i + 1 != g_out.size()) std::printf("\n    ");
        else std::printf(" ");
    }
    std::printf("\n};\n");
    std::printf("static constexpr uint32_t kGoldenDirtyLrzFc_count = %u;\n", (uint32_t)g_out.size());
    return 0;
}
