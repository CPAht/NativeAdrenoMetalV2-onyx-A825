// SPDX-License-Identifier: BSD-2-Clause-Patent
// T2.19 oracle: independent re-derivation of the r2d (A2D BLIT) buffer-clear dword stream
// straight from the pinned Mesa pack structs, used to generate the golden header consumed by
// cpp/pm4-a825/tests/pm4_a825_r2d_clear_test.cpp.
//
// Sources mirrored (Mesa 85fda3b36405):
//   src/freedreno/vulkan/tu_clear_blit.cc:283-301   r2d_coords
//   src/freedreno/vulkan/tu_clear_blit.cc:303-379   r2d_clear_value (Z16 / default branches)
//   src/freedreno/vulkan/tu_clear_blit.cc:587-603   r2d_dst_buffer
//   src/freedreno/vulkan/tu_clear_blit.cc:605-697   r2d_setup_common
//   src/freedreno/vulkan/tu_clear_blit.cc:728-756   r2d_run
//   src/freedreno/vulkan/tu_clear_blit.cc:2461-2509 tu6_clear_lrz
//   src/freedreno/vulkan/tu_clear_blit.cc:2511-2547 tu6_dirty_lrz_fc
//   src/gallium/drivers/freedreno/a6xx/fd6_blitter.cc:826-877 clear_lrz_setup (second source)
//
// Build: g++ -std=c++20 -w -I <repo>/source/nativemetal-825/cpp/pm4-a825/include
//                 -I <repo>/source/nativemetal-825/cpp/pm4-a740/third_party/mesa-registers/generated
//                 r2d_oracle.cpp -o r2d_oracle
// Run:   ./r2d_oracle > r2d_clear_golden_a825.hpp
#include <cstdio>
#include <cstdint>
#include <vector>

#include "pm4_a825/mesa_a825_regs.hpp"

namespace {

std::vector<uint32_t> g_out;

void pkt4(uint32_t reg, const uint32_t *vals, uint32_t n) {
    g_out.push_back(pm4_pkt4_hdr(static_cast<uint16_t>(reg), static_cast<uint16_t>(n)));
    for (uint32_t i = 0; i < n; i++) g_out.push_back(vals[i]);
}
void w1(uint32_t v) { g_out.push_back(v); }

// tu_quantize_float32_for_unorm_depth(v, 16): round onto the 16-bit unorm grid, keep as float.
float quantize16(float v) {
    const float m = 65535.0f;
    float q = v * m + 0.5f;
    q = (float)(int)q;             // non-negative inputs only, same as Mesa's util_iround
    if (q < 0.0f) q = 0.0f;
    if (q > m) q = m;
    return q / m;
}

struct Case {
    const char *name;
    // setup_common inputs
    bool z16;              // r2d_clear_value Z16 branch vs default branch
    uint32_t color_format; // FMT6_*
    uint32_t color_swap;   // enum a3xx_color_swap
    uint32_t ifmt;         // enum a6xx_2d_ifmt
    uint32_t ifmt_type;    // enum a6xx_sp_a2d_output_ifmt_type
    bool srgb;
    bool solid;
    bool scissor;
    uint32_t mask;
    // clear value (Z16: only DW0 used; default: all four)
    float depth;
    uint32_t c0, c1, c2, c3;
    // dst
    uint64_t va;
    uint32_t pitch_bytes;
    // coords
    uint32_t x0, y0, x1, y1;
};

void emit_case(const Case &c) {
    // 1) A6XX_RB_A2D_PIXEL_CNTL: pixel_op DISABLED, all factors ZERO (non-D24S8 path)
    struct A6XX_RB_A2D_PIXEL_CNTL pc{};
    pc.pixel_op = PIXEL_OP_DISABLED;
    pc.color_src_factor = FACTOR_ZERO;
    pc.color_dst_factor = FACTOR_ZERO;
    pc.alpha_src_factor = FACTOR_ZERO;
    pc.alpha_dst_factor = FACTOR_ZERO;
    fd_reg_pair r1 = pack_A6XX_RB_A2D_PIXEL_CNTL(pc);

    // 2) RB + GRAS A2D_BLT_CNTL (same bit layout; Mesa tu emits both, gallium shares one dword)
    struct A6XX_RB_A2D_BLT_CNTL rb{};
    rb.rotate = ROTATE_0; rb.solid_color = c.solid; rb.color_format = (enum a6xx_format)c.color_format;
    rb.scissor = c.scissor; rb.is_src_yuv = false; rb.mask = c.mask; rb.ifmt = (enum a6xx_2d_ifmt)c.ifmt;
    fd_reg_pair r2 = pack_A6XX_RB_A2D_BLT_CNTL(rb);
    struct __GRAS_A2D_BLT_CNTL gr{};
    gr.rotate = ROTATE_0; gr.solid_color = c.solid; gr.color_format = (enum a6xx_format)c.color_format;
    gr.scissor = c.scissor; gr.is_src_yuv = false; gr.mask = c.mask; gr.ifmt = (enum a6xx_2d_ifmt)c.ifmt;
    fd_reg_pair r3 = __GRAS_A2D_BLT_CNTL<A8XX>(gr);

    // 3) TPL1_A2D_BLT_CNTL (A7XX+ only)
    struct __TPL1_A2D_BLT_CNTL tp{};
    tp.raw_copy = false; tp.type = A6XX_TEX_2D;
    fd_reg_pair r4 = __TPL1_A2D_BLT_CNTL<A8XX>(tp);

    // 4) SP_A2D_OUTPUT_INFO
    struct __SP_A2D_OUTPUT_INFO sp{};
    sp.half_precision = false;
    sp.ifmt_type = (enum a6xx_sp_a2d_output_ifmt_type)c.ifmt_type;
    sp.color_format = (enum a6xx_format)c.color_format;
    sp.srgb = c.srgb;
    sp.mask = c.mask;
    fd_reg_pair r5 = __SP_A2D_OUTPUT_INFO<A8XX>(sp);

    // 5) RB_A2D_CLEAR_COLOR_DW0..3 (Z16: only DW0, rest zero)
    uint32_t cc[4] = {0, 0, 0, 0};
    if (c.z16) cc[0] = fui(quantize16(c.depth));
    else { cc[0] = c.c0; cc[1] = c.c1; cc[2] = c.c2; cc[3] = c.c3; }

    // 6) RB_A2D_DEST_BUFFER_INFO / BASE / PITCH
    struct A6XX_RB_A2D_DEST_BUFFER_INFO di{};
    di.color_format = (enum a6xx_format)c.color_format;
    di.color_swap = (enum a3xx_color_swap)c.color_swap;
    di.srgb = c.srgb;
    fd_reg_pair r6 = pack_A6XX_RB_A2D_DEST_BUFFER_INFO(di);
    struct A6XX_RB_A2D_DEST_BUFFER_BASE ba{};
    ba.qword = c.va;
    fd_reg_pair r7 = pack_A6XX_RB_A2D_DEST_BUFFER_BASE(ba);
    struct A6XX_RB_A2D_DEST_BUFFER_PITCH pi{};
    pi.rb_a2d_dest_buffer_pitch = c.pitch_bytes;
    fd_reg_pair r8 = pack_A6XX_RB_A2D_DEST_BUFFER_PITCH(pi);

    // 7) coords (dst only; src == blt_no_coord)
    struct __GRAS_A2D_DEST_TL tl{};
    tl.x = c.x0; tl.y = c.y0;
    fd_reg_pair r9 = __GRAS_A2D_DEST_TL<A8XX>(tl);
    struct __GRAS_A2D_DEST_BR br{};
    br.x = c.x1; br.y = c.y1;
    fd_reg_pair r10 = __GRAS_A2D_DEST_BR<A8XX>(br);

    // emit in tu order
    uint32_t v = (uint32_t)r1.value; pkt4(r1.reg, &v, 1);
    v = (uint32_t)r2.value;          pkt4(r2.reg, &v, 1);
    v = (uint32_t)r3.value;          pkt4(r3.reg, &v, 1);
    v = (uint32_t)r4.value;          pkt4(r4.reg, &v, 1);
    v = (uint32_t)r5.value;          pkt4(r5.reg, &v, 1);
    pkt4(REG_A6XX_RB_A2D_CLEAR_COLOR_DW0, cc, 4);
    v = (uint32_t)r6.value;          pkt4(r6.reg, &v, 1);
    uint32_t bv[2] = {(uint32_t)(r7.value & 0xffffffffu), (uint32_t)(r7.value >> 32)};
    pkt4(r7.reg, bv, 2);
    v = (uint32_t)r8.value;          pkt4(r8.reg, &v, 1);
    v = (uint32_t)r9.value;          pkt4(r9.reg, &v, 1);
    v = (uint32_t)r10.value;         pkt4(r10.reg, &v, 1);

    // 8) CP_BLIT(1) BLIT_OP_SCALE
    struct CP_BLIT_0 op{};
    op.op = BLIT_OP_SCALE;
    fd_reg_pair r11 = pack_CP_BLIT_0(op);
    w1(pm4_pkt7_hdr(CP_BLIT, 1));
    w1((uint32_t)r11.value);
}

void dump(const char *name, uint32_t expected) {
    std::printf("// %s\n", name);
    std::printf("static const uint32_t %s[] = {\n    ", name);
    for (size_t i = 0; i < g_out.size(); i++) {
        std::printf("0x%08xu,", g_out[i]);
        if ((i % 8) == 7 && i + 1 != g_out.size()) std::printf("\n    ");
        else std::printf(" ");
    }
    std::printf("\n};\n");
    std::printf("static constexpr uint32_t %s_count = %u;   // 期望 %u dword\n\n", name,
                (uint32_t)g_out.size(), expected);
    g_out.clear();
}

} // namespace

int main() {
    // Case A: tu6_clear_lrz, buffer 0, depth 1.0, pitch 1280*2 = 2560 B, 128 rows
    Case a = {"kGoldenLrzClearBuf0", true, FMT6_16_UNORM, WZYX, R2D_FLOAT32,
              OUTPUT_IFMT_2D_FLOAT, false, true, false, 0xF,
              1.0f, 0, 0, 0, 0, 0x100000000ull, 2560u, 0, 0, 1279u, 127u};
    emit_case(a);
    dump("kGoldenLrzClearBuf0", 28u);

    // Case B: buffer 1 (va += lrz_buffer_size), 4 array layers => 512 rows
    Case b = {"kGoldenLrzClearBuf1Layers", true, FMT6_16_UNORM, WZYX, R2D_FLOAT32,
              OUTPUT_IFMT_2D_FLOAT, false, true, false, 0xF,
              1.0f, 0, 0, 0, 0, 0x100000000ull + 0x200000ull, 2560u, 0, 0, 1279u, 511u};
    emit_case(b);
    dump("kGoldenLrzClearBuf1Layers", 28u);

    // Case C: depth 0.0 -> DW0 = 0x00000000
    Case c = {"kGoldenLrzClearDepth0", true, FMT6_16_UNORM, WZYX, R2D_FLOAT32,
              OUTPUT_IFMT_2D_FLOAT, false, true, false, 0xF,
              0.0f, 0, 0, 0, 0, 0x200000000ull, 1024u, 0, 0, 511u, 63u};
    emit_case(c);
    dump("kGoldenLrzClearDepth0", 28u);

    // Case D: tu6_dirty_lrz_fc (R32_UINT, one 4-byte word, value 0xffffffff)
    Case d = {"kGoldenDirtyLrzFc", false, FMT6_32_UINT, WZYX, R2D_INT32,
              OUTPUT_IFMT_2D_UINT, false, true, false, 0xF,
              0.0f, 0xffffffffu, 0, 0, 0, 0x300000010ull, 4u, 0, 0, 0u, 0u};
    emit_case(d);
    dump("kGoldenDirtyLrzFc", 28u);

    // Case E: generic 8_8_8_8_UNORM sysmem clear 512x256, pitch 2048
    Case e = {"kGoldenClear8888", false, FMT6_8_8_8_8_UNORM, WZYX, R2D_UNORM8,
              OUTPUT_IFMT_2D_FLOAT, false, true, false, 0xF,
              0.0f, 0x11223344u, 0x55667788u, 0x99aabbccu, 0xddeeff00u,
              0x400000000ull, 2048u, 0, 0, 511u, 255u};
    emit_case(e);
    dump("kGoldenClear8888", 28u);
    return 0;
}
