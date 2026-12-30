// SPDX-License-Identifier: BSD-2-Clause-Patent
// T2: pm4-a825 A8XX 64-byte bindless descriptor packer tests.
//
// Golden dwords were produced by the host oracle in
// /Users/ht/WorkBuddy/mesa-gen8-a825-t1/oracle (oracle.cpp: Mesa 85fda3b
// fdl6_view_init<(chip)8> / fdl6_buffer_view_init<(chip)8>;
// sampler_oracle.cpp: Mesa tu_sampler.cc A8XX branch expressions), archived in
// evidence/T2-a8xx-descriptors/oracle-golden.txt. Every expected value below is
// copied verbatim from that file; nothing is recomputed with the packer's own
// helpers.
#include "pm4_a825/descriptors_a825.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <initializer_list>

namespace {

int g_failures = 0;

void expect_words(const char *name, const uint32_t got[16],
                  std::initializer_list<uint32_t> expected) {
    uint32_t exp[16] = {};
    size_t n = 0;
    for (uint32_t v : expected) {
        if (n < 16) exp[n++] = v;
    }
    bool ok = true;
    for (int i = 0; i < 16; i++) {
        if (got[i] != exp[i]) {
            std::fprintf(stderr, "FAIL %s: d%d got %08x expected %08x\n", name, i, got[i], exp[i]);
            ok = false;
        }
    }
    if (!ok) g_failures++;
}

void expect_status(const char *name, NmEmitStatus got, NmEmitStatus want) {
    if (got != want) {
        std::fprintf(stderr, "FAIL %s: status %d expected %d\n", name, (int)got, (int)want);
        g_failures++;
    }
}

NmA825TextureDescParams tex_base() {
    NmA825TextureDescParams p{};
    p.gpu_va = 0x100000000ULL;
    p.width = 256;
    p.height = 256;
    p.depth_or_layers = 1;
    p.stride_bytes = 1024;
    p.array_pitch_bytes = 262144;
    p.mip_levels = 1;
    p.sample_count = 1;
    p.pixel_format = NM_FMT_RGBA8_UNORM;
    p.layout = NM_LAYOUT_LINEAR;
    p.tex_type = NM_A825_TEX_2D;
    p.min_line_offset = 2;
    return p;
}

NmA825TextureDescParams ubwc_base() {
    NmA825TextureDescParams p = tex_base();
    p.gpu_va = 0x100001000ULL; /* iova + fdl_surface_offset (flag area 4096) */
    p.layout = NM_A825_LAYOUT_UBWC;
    p.ubwc_flag_va = 0x100000000ULL;
    p.ubwc_block_w = 16;
    p.ubwc_block_h = 4;
    p.ubwc_flag_pitch = 64;
    p.ubwc_flag_array_pitch = 4096;
    return p;
}

NmA825TextureDescParams nv12_base() {
    NmA825TextureDescParams p{};
    p.gpu_va = 0x100000000ULL;
    p.plane1_gpu_va = 0x100000000ULL;
    p.plane2_gpu_va = 0; /* Mesa base_addr[2] = iova fallback */
    p.width = 1280;
    p.height = 720;
    p.depth_or_layers = 1;
    p.stride_bytes = 1280;
    p.plane1_stride_bytes = 1280;
    p.array_pitch_bytes = 0;
    p.mip_levels = 1;
    p.sample_count = 1;
    p.pixel_format = NM_FMT_YCBCR_420V;
    p.layout = NM_LAYOUT_LINEAR;
    p.tex_type = NM_A825_TEX_2D;
    return p;
}

void check_tex(const char *name, const NmA825TextureDescParams &p,
               std::initializer_list<uint32_t> expected, const uint8_t *swiz = nullptr,
               float min_lod = 0.0f) {
    uint32_t got[16];
    std::memset(got, 0xAA, sizeof(got));
    const NmEmitStatus st = nm_a825_pack_texture_descriptor_ex(&p, swiz, min_lod, got);
    if (st != NM_EMIT_OK) {
        std::fprintf(stderr, "FAIL %s: status %d\n", name, (int)st);
        g_failures++;
        return;
    }
    expect_words(name, got, expected);
}

void check_buf(const char *name, const uint32_t got[16], std::initializer_list<uint32_t> expected) {
    expect_words(name, got, expected);
}

void test_texture_golden() {
    /* --- original 11 oracle cases (Mesa fdl6_view_init<(chip)8>) --- */
    {
        NmA825TextureDescParams p = tex_base();
        check_tex("rgba8_linear_2d", p,
                  {0x00000000, 0x00120001, 0x00800100, 0x00358c30, 0x00000000,
                   0x00000000, 0x02002000, 0x00000040, 0x00000000, 0x00000000});
    }
    {
        NmA825TextureDescParams p = tex_base();
        p.layout = NM_LAYOUT_TILED_6_3;
        check_tex("rgba8_tiled_2d", p,
                  {0x00000000, 0x00120001, 0x00800100, 0x00358c30, 0x00000003,
                   0x00000000, 0x02002000, 0x00000040, 0x00000000, 0x00000000});
        /* nm_a825_pack_texture_descriptor() == _ex(nullptr, 0) */
        uint32_t got[16];
        std::memset(got, 0xAA, sizeof(got));
        expect_status("rgba8_tiled_2d via non-ex", nm_a825_pack_texture_descriptor(&p, got),
                      NM_EMIT_OK);
        expect_words("rgba8_tiled_2d via non-ex", got,
                     {0x00000000, 0x00120001, 0x00800100, 0x00358c30, 0x00000003,
                      0x00000000, 0x02002000, 0x00000040, 0x00000000, 0x00000000});
    }
    {
        NmA825TextureDescParams p = tex_base();
        p.layout = NM_LAYOUT_TILED_6_3;
        p.mip_levels = 4;
        p.array_pitch_bytes = 352256;
        check_tex("rgba8_tiled_mip4", p,
                  {0x00000000, 0x00120001, 0x00800100, 0x00358c30, 0x00000003,
                   0x00000000, 0x32002000, 0x00000056, 0x00000000, 0x14000000},
                  nullptr, 2.5f);
    }
    {
        NmA825TextureDescParams p = tex_base();
        p.layout = NM_LAYOUT_TILED_6_3;
        p.width = 128;
        p.height = 128;
        p.depth_or_layers = 4;
        p.tex_type = NM_A825_TEX_2D_ARRAY;
        p.stride_bytes = 512;
        p.array_pitch_bytes = 65536;
        check_tex("rgba8_tiled_array4", p,
                  {0x00000000, 0x00420001, 0x00400080, 0x00358c30, 0x00000003,
                   0x00000000, 0x02001000, 0x00000010, 0x00000000, 0x00000000});
    }
    {
        NmA825TextureDescParams p = tex_base();
        p.layout = NM_LAYOUT_TILED_6_3;
        p.width = 128;
        p.height = 128;
        p.depth_or_layers = 6;
        p.tex_type = NM_A825_TEX_CUBE;
        p.stride_bytes = 512;
        p.array_pitch_bytes = 65536;
        check_tex("rgba8_tiled_cube", p,
                  {0x00000000, 0x00140001, 0x00400080, 0x00358c30, 0x00000003,
                   0x00000000, 0x02001000, 0x00000010, 0x00000000, 0x00000000});
    }
    {
        NmA825TextureDescParams p = tex_base();
        p.width = 32;
        p.height = 32;
        p.depth_or_layers = 8;
        p.tex_type = NM_A825_TEX_3D;
        p.stride_bytes = 256;
        p.array_pitch_bytes = 8192;
        p.min_array_slice_bytes = 8192;
        check_tex("rgba8_linear_3d", p,
                  {0x00000000, 0x00860001, 0x00100020, 0x00358c30, 0x00000000,
                   0x00000000, 0x02000800, 0x02000002, 0x00000000, 0x00000000});
    }
    {
        NmA825TextureDescParams p = tex_base();
        p.layout = NM_LAYOUT_TILED_6_3;
        p.width = 64;
        p.height = 64;
        p.sample_count = 4;
        p.min_line_offset = 4;
        p.array_pitch_bytes = 65536;
        check_tex("rgba8_tiled_msaa4", p,
                  {0x00000000, 0x00120001, 0x80200040, 0x00358c30, 0x00000003,
                   0x00000000, 0x04002000, 0x00000010, 0x00000000, 0x00000000});
    }
    {
        NmA825TextureDescParams p = tex_base();
        p.layout = NM_LAYOUT_TILED_6_3;
        p.width = 64;
        p.height = 64;
        p.pixel_format = NM_FMT_BGRA8_UNORM_SRGB;
        p.stride_bytes = 256;
        p.array_pitch_bytes = 16384;
        check_tex("bgra8_srgb_tiled", p,
                  {0x00000000, 0x00120001, 0x00200040, 0x00358c30, 0x00000023,
                   0x00000000, 0x02000800, 0x00000004, 0x00000000, 0x00000000});
    }
    {
        NmA825TextureDescParams p = nv12_base();
        check_tex("nv12_2p_linear", p,
                  {0x00000000, 0x00020001, 0x01680500, 0x0034748e, 0x00000000,
                   0x00000001, 0x00002800, 0x00000000, 0x00000000, 0x00280001});
    }
    {
        NmA825TextureDescParams p = nv12_base();
        p.chroma_midpoint_x = 1;
        p.chroma_midpoint_y = 1;
        check_tex("nv12_2p_midpoint", p,
                  {0x00000000, 0x00020001, 0x01680500, 0x0034748e, 0x00000000,
                   0x00000001, 0x00002800, 0x05000000, 0x00000000, 0x00280001});
    }
    {
        NmA825TextureDescParams p = ubwc_base();
        check_tex("rgba8_tiled_ubwc", p,
                  {0x00001000, 0x00120001, 0x00800100, 0x00358c30, 0x00000007,
                   0x00020001, 0x02002000, 0x00000040, 0x64000001, 0x00000000});
    }

    /* --- extended T2 golden (swap/format/swizzle/1D/MSAA/UBWC array/linear mips) --- */
    {
        NmA825TextureDescParams p = tex_base();
        p.width = 64;
        p.height = 64;
        p.pixel_format = NM_FMT_BGRA8_UNORM;
        p.stride_bytes = 256;
        p.array_pitch_bytes = 16384;
        check_tex("bgra8_linear_2d", p,
                  {0x00000000, 0x00120001, 0x00200040, 0x00358d30, 0x00000000,
                   0x00000000, 0x02000800, 0x00000004, 0x00000000, 0x00000000});
    }
    {
        NmA825TextureDescParams p = tex_base();
        p.width = 64;
        p.height = 64;
        p.pixel_format = NM_FMT_BGRA8_UNORM_SRGB;
        p.stride_bytes = 256;
        p.array_pitch_bytes = 16384;
        check_tex("bgra8_srgb_linear_2d", p,
                  {0x00000000, 0x00120001, 0x00200040, 0x00358d30, 0x00000020,
                   0x00000000, 0x02000800, 0x00000004, 0x00000000, 0x00000000});
    }
    {
        NmA825TextureDescParams p = tex_base();
        p.width = 64;
        p.height = 64;
        p.pixel_format = NM_FMT_R8_UNORM;
        p.stride_bytes = 64;
        p.array_pitch_bytes = 4096;
        p.min_line_offset = 0;
        check_tex("r8_linear_2d", p,
                  {0x00000000, 0x00120001, 0x00200040, 0x00158c03, 0x00000000,
                   0x00000000, 0x00000200, 0x00000001, 0x00000000, 0x00000000});
    }
    {
        NmA825TextureDescParams p = tex_base();
        p.layout = NM_LAYOUT_TILED_6_3;
        p.width = 64;
        p.height = 64;
        p.pixel_format = NM_FMT_R8_UNORM;
        p.stride_bytes = 128;
        p.array_pitch_bytes = 8192;
        p.min_line_offset = 1;
        check_tex("r8_tiled_2d", p,
                  {0x00000000, 0x00120001, 0x00200040, 0x00158c03, 0x00000003,
                   0x00000000, 0x01000400, 0x00000002, 0x00000000, 0x00000000});
    }
    {
        NmA825TextureDescParams p = tex_base();
        p.width = 64;
        p.height = 64;
        p.pixel_format = NM_FMT_RG8_UNORM;
        p.stride_bytes = 128;
        p.array_pitch_bytes = 8192;
        p.min_line_offset = 1;
        check_tex("rg8_linear_2d", p,
                  {0x00000000, 0x00120001, 0x00200040, 0x00158c0f, 0x00000000,
                   0x00000000, 0x01000400, 0x00000002, 0x00000000, 0x00000000});
    }
    {
        NmA825TextureDescParams p = tex_base();
        p.width = 64;
        p.height = 64;
        p.pixel_format = NM_FMT_A8_UNORM;
        p.stride_bytes = 64;
        p.array_pitch_bytes = 4096;
        p.min_line_offset = 0;
        check_tex("a8_linear_2d", p,
                  {0x00000000, 0x00120001, 0x00200040, 0x00358c02, 0x00000000,
                   0x00000000, 0x00000200, 0x00000001, 0x00000000, 0x00000000});
    }
    {
        NmA825TextureDescParams p = tex_base();
        p.layout = NM_LAYOUT_TILED_6_3;
        p.width = 64;
        p.height = 64;
        p.pixel_format = NM_FMT_RGBA16_FLOAT;
        p.stride_bytes = 512;
        p.array_pitch_bytes = 32768;
        p.min_line_offset = 3;
        check_tex("rgba16f_tiled_2d", p,
                  {0x00000000, 0x00120001, 0x00200040, 0x00358c62, 0x00000003,
                   0x00000000, 0x03001000, 0x00000008, 0x00000000, 0x00000000});
    }
    {
        NmA825TextureDescParams p = tex_base();
        p.width = 64;
        p.height = 1;
        p.tex_type = NM_A825_TEX_1D;
        p.stride_bytes = 256;
        p.array_pitch_bytes = 4096;
        check_tex("rgba8_linear_1d", p,
                  {0x00000000, 0x00100001, 0x00008040, 0x00358c30, 0x00000000,
                   0x00000000, 0x02000800, 0x00000001, 0x00000000, 0x00000000});
    }
    {
        NmA825TextureDescParams p = tex_base();
        p.layout = NM_LAYOUT_TILED_6_3;
        p.width = 64;
        p.height = 64;
        p.sample_count = 2;
        p.stride_bytes = 512;
        p.array_pitch_bytes = 32768;
        p.min_line_offset = 3;
        check_tex("rgba8_tiled_msaa2", p,
                  {0x00000000, 0x00120001, 0x40200040, 0x00358c30, 0x00000003,
                   0x00000000, 0x03001000, 0x00000008, 0x00000000, 0x00000000});
    }
    {
        NmA825TextureDescParams p = tex_base();
        p.layout = NM_LAYOUT_TILED_6_3;
        p.width = 64;
        p.height = 64;
        p.sample_count = 8;
        p.stride_bytes = 2048;
        p.array_pitch_bytes = 131072;
        p.min_line_offset = 5;
        check_tex("rgba8_tiled_msaa8", p,
                  {0x00000000, 0x00120001, 0xc0200040, 0x00358c30, 0x00000003,
                   0x00000000, 0x05004000, 0x00000020, 0x00000000, 0x00000000});
    }
    {
        NmA825TextureDescParams p = ubwc_base();
        p.gpu_va = 0x100004000ULL; /* iova + ubwc_layer_size(4096) * 4 layers */
        p.depth_or_layers = 4;
        p.tex_type = NM_A825_TEX_2D_ARRAY;
        check_tex("rgba8_tiled_ubwc_array4", p,
                  {0x00004000, 0x00420001, 0x00800100, 0x00358c30, 0x00000007,
                   0x00020001, 0x02002000, 0x00000040, 0x64000001, 0x00000000});
    }
    {
        NmA825TextureDescParams p = tex_base();
        p.mip_levels = 4;
        p.array_pitch_bytes = 352256;
        check_tex("rgba8_linear_mip4", p,
                  {0x00000000, 0x00120001, 0x00800100, 0x00358c30, 0x00000000,
                   0x00000000, 0x32002000, 0x00000056, 0x00000000, 0x0a000000},
                  nullptr, 1.25f);
    }
    {
        NmA825TextureDescParams p = tex_base();
        p.layout = NM_LAYOUT_TILED_6_3;
        p.pixel_format = NM_FMT_R8_UNORM;
        p.mip_levels = 4;
        p.stride_bytes = 256;
        p.array_pitch_bytes = 94208;
        p.min_line_offset = 1;
        check_tex("r8_tiled_mip4", p,
                  {0x00000000, 0x00120001, 0x00800100, 0x00158c03, 0x00000003,
                   0x00000000, 0x31000800, 0x00000017, 0x00000000, 0x00000000});
    }
    {
        NmA825TextureDescParams p = tex_base();
        p.layout = NM_LAYOUT_TILED_6_3;
        p.width = 32;
        p.height = 32;
        p.depth_or_layers = 8;
        p.tex_type = NM_A825_TEX_3D;
        p.stride_bytes = 256;
        p.array_pitch_bytes = 8192;
        p.min_array_slice_bytes = 8192;
        check_tex("rgba8_tiled_3d", p,
                  {0x00000000, 0x00860001, 0x00100020, 0x00358c30, 0x00000003,
                   0x00000000, 0x02000800, 0x02000002, 0x00000000, 0x00000000});
    }
    {
        NmA825TextureDescParams p = tex_base();
        p.width = 64;
        p.height = 64;
        p.pixel_format = NM_FMT_R32_UINT;
        p.stride_bytes = 256;
        p.array_pitch_bytes = 16384;
        check_tex("r32_uint_linear_2d", p,
                  {0x00000000, 0x00120001, 0x00200040, 0x00158c4b, 0x00000000,
                   0x00000000, 0x02000800, 0x00000004, 0x00000000, 0x00000000});
    }
}

void test_texture_rules() {
    /* Explicit per-channel swizzle: ZERO, ONE, RED(base X), GREEN(base Y). */
    {
        NmA825TextureDescParams p = tex_base();
        const uint8_t swiz[4] = {NM_A825_SWIZ_ZERO, NM_A825_SWIZ_ONE, NM_A825_SWIZ_RED,
                                 NM_A825_SWIZ_GREEN};
        check_tex("rgba8_linear_2d_custom_swiz", p,
                  {0x00000000, 0x00120001, 0x00800100, 0x00234430, 0x00000000,
                   0x00000000, 0x02002000, 0x00000040, 0x00000000, 0x00000000},
                  swiz);
    }
    /* TILE_ALL bit (d4 bit 4) passes through for single-plane descriptors. */
    {
        NmA825TextureDescParams p = tex_base();
        p.layout = NM_LAYOUT_TILED_6_3;
        p.tile_all = 1;
        check_tex("rgba8_tiled_tile_all", p,
                  {0x00000000, 0x00120001, 0x00800100, 0x00358c30, 0x00000013,
                   0x00000000, 0x02002000, 0x00000040, 0x00000000, 0x00000000});
    }
    /* Mip clamp is clamped to [0, 4095/256]; 100.0 => 4095<<19 = 0x7ff80000. */
    {
        NmA825TextureDescParams p = tex_base();
        p.layout = NM_LAYOUT_TILED_6_3;
        p.mip_levels = 2;
        p.array_pitch_bytes = 352256;
        check_tex("min_lod_clamp_saturates", p,
                  {0x00000000, 0x00120001, 0x00800100, 0x00358c30, 0x00000003,
                   0x00000000, 0x12002000, 0x00000056, 0x00000000, 0x7ff80000},
                  nullptr, 100.0f);
    }
}

void test_buffer_golden() {
    uint32_t got[16];
    {
        std::memset(got, 0xAA, sizeof(got));
        expect_status("ssbo_r16_uint_4k", nm_a825_pack_buffer_descriptor(0x200000000ULL, 4096, got),
                      NM_EMIT_OK);
        check_buf("ssbo_r16_uint_4k", got,
                  {0x00000000, 0x00180002, 0x00000800, 0x00158c18, 0x00000000});
    }
    {
        std::memset(got, 0xAA, sizeof(got));
        expect_status("isam_r8_uint_64",
                      nm_a825_pack_buffer_u8_descriptor(0x200000040ULL, 64, got), NM_EMIT_OK);
        check_buf("isam_r8_uint_64", got,
                  {0x00000040, 0x00180002, 0x00000040, 0x00158c05, 0x00000000});
    }
    {
        /* A8XX native 32-bit SSBO: TEX_BUFFER with NUM_ELEMENTS = size / 4. */
        NmA825TextureDescParams p = tex_base();
        p.gpu_va = 0x200001000ULL;
        p.width = 64;
        p.height = 1;
        p.stride_bytes = 256;
        p.array_pitch_bytes = 0;
        p.pixel_format = NM_FMT_R32_UINT;
        p.tex_type = NM_A825_TEX_BUFFER;
        check_tex("ssbo_r32_uint_256", p,
                  {0x00001000, 0x00180002, 0x00000040, 0x00158c4b, 0x00000000});
    }
    {
        /* A8XX INSTANCE_DESC_BASE_LO carries the full VA: unaligned buffers need no
         * 64B rounding / STARTOFFSETTEXELS (unlike A6XX/A7XX). */
        NmA825TextureDescParams p = tex_base();
        p.gpu_va = 0x200001010ULL;
        p.width = 256;
        p.height = 1;
        p.stride_bytes = 1024;
        p.array_pitch_bytes = 0;
        p.pixel_format = NM_FMT_R32_UINT;
        p.tex_type = NM_A825_TEX_BUFFER;
        check_tex("ssbo_r32_uint_unaligned", p,
                  {0x00001010, 0x00180002, 0x00000100, 0x00158c4b, 0x00000000});
    }
    {
        /* 8-bit isam descriptor: NUM_ELEMENTS = byte count, FMT6_8_UINT, W = ONE. */
        std::memset(got, 0xAA, sizeof(got));
        expect_status("ssbo_r8_u8_512",
                      nm_a825_pack_buffer_u8_descriptor(0x200002000ULL, 512, got), NM_EMIT_OK);
        check_buf("ssbo_r8_u8_512", got,
                  {0x00002000, 0x00180002, 0x00000200, 0x00158c05, 0x00000000});
    }
    {
        /* SSBO descriptor base is not 64B-rounded either: d0 = low 32 bits of VA. */
        std::memset(got, 0xAA, sizeof(got));
        expect_status("ssbo_unaligned_base",
                      nm_a825_pack_buffer_descriptor(0x200000010ULL, 4096, got), NM_EMIT_OK);
        check_buf("ssbo_unaligned_base", got,
                  {0x00000010, 0x00180002, 0x00000800, 0x00158c18, 0x00000000});
    }
}

void test_null_and_ubo() {
    uint32_t got[16];
    {
        std::memset(got, 0xAA, sizeof(got));
        expect_status("null_texture", nm_a825_pack_null_texture_descriptor(got), NM_EMIT_OK);
        expect_words("null_texture", got,
                     {0x00000000, 0x00180000, 0x00000000, 0x00092430, 0x00000000});
    }
    {
        std::memset(got, 0xAA, sizeof(got));
        expect_status("ubo_256B", nm_a825_pack_ubo_descriptor(0x1fe820000ULL, 256, got),
                      NM_EMIT_OK);
        /* A6XX_UBO_0/1: d0 = VA_LO, d1 = VA_HI[16:0] | SIZE(vec4)[31:17]. */
        expect_words("ubo_256B", got, {0xfe820000, 0x00200001, 0, 0});
    }
    {
        std::memset(got, 0xAA, sizeof(got));
        expect_status("ubo_32B", nm_a825_pack_ubo_descriptor(0x1000ULL, 32, got), NM_EMIT_OK);
        expect_words("ubo_32B", got, {0x00001000, 0x00040000, 0, 0});
    }
}

void test_sampler_golden() {
    struct SampCase {
        const char *name;
        NmA825SamplerDescParams p;
        uint32_t exp[4];
    };
    NmA825SamplerDescParams base{};
    base.min_filter = NM_A825_FILTER_NEAREST;
    base.mag_filter = NM_A825_FILTER_NEAREST;
    base.mip_filter = NM_A825_MIP_NONE;
    base.max_anisotropy = 1;
    base.addr_s = NM_A825_ADDR_CLAMP_TO_EDGE;
    base.addr_t = NM_A825_ADDR_CLAMP_TO_EDGE;
    base.addr_r = NM_A825_ADDR_CLAMP_TO_EDGE;
    base.border_color = NM_A825_BORDER_TRANSPARENT_BLACK;
    base.lod_min_clamp = 0.0f;
    base.lod_max_clamp = 0.0f;
    base.lod_bias = 0.0f;

    SampCase cases[8] = {};
    {
        SampCase &c = cases[0];
        c.name = "nearest_clamp_edge";
        c.p = base;
        uint32_t e[4] = {0x00001240, 0x00000000, 0x00000001, 0x00000000};
        std::memcpy(c.exp, e, sizeof(e));
    }
    {
        SampCase &c = cases[1];
        c.name = "linear_mip_linear_repeat";
        c.p = base;
        c.p.min_filter = NM_A825_FILTER_LINEAR;
        c.p.mag_filter = NM_A825_FILTER_LINEAR;
        c.p.mip_filter = NM_A825_MIP_LINEAR;
        c.p.addr_s = NM_A825_ADDR_REPEAT;
        c.p.addr_t = NM_A825_ADDR_REPEAT;
        c.p.addr_r = NM_A825_ADDR_REPEAT;
        c.p.lod_max_clamp = 14.5f;
        uint32_t e[4] = {0x00000015, 0x00000e80, 0x00000001, 0x00000000};
        std::memcpy(c.exp, e, sizeof(e));
    }
    {
        SampCase &c = cases[2];
        c.name = "trilinear_aniso16_border_white";
        c.p = base;
        c.p.min_filter = NM_A825_FILTER_LINEAR;
        c.p.mag_filter = NM_A825_FILTER_LINEAR;
        c.p.mip_filter = NM_A825_MIP_LINEAR;
        c.p.max_anisotropy = 16;
        c.p.addr_s = NM_A825_ADDR_CLAMP_TO_BORDER;
        c.p.addr_t = NM_A825_ADDR_CLAMP_TO_BORDER;
        c.p.addr_r = NM_A825_ADDR_CLAMP_TO_BORDER;
        c.p.border_color = NM_A825_BORDER_OPAQUE_WHITE;
        c.p.lod_min_clamp = 0.25f;
        c.p.lod_max_clamp = 10.75f;
        c.p.lod_bias = -2.5f;
        uint32_t e[4] = {0x9d8036e9, 0x00040ac0, 0x00000007, 0x00000000};
        std::memcpy(c.exp, e, sizeof(e));
    }
    {
        SampCase &c = cases[3];
        c.name = "aniso4_mip_nearest_mirror";
        c.p = base;
        c.p.min_filter = NM_A825_FILTER_LINEAR;
        c.p.mag_filter = NM_A825_FILTER_LINEAR;
        c.p.mip_filter = NM_A825_MIP_NEAREST;
        c.p.max_anisotropy = 4;
        c.p.addr_s = NM_A825_ADDR_MIRROR_REPEAT;
        c.p.addr_t = NM_A825_ADDR_MIRROR_REPEAT;
        c.p.addr_r = NM_A825_ADDR_MIRROR_CLAMP;
        c.p.border_color = NM_A825_BORDER_OPAQUE_BLACK;
        c.p.lod_max_clamp = 4.0f;
        c.p.lod_bias = 1.0f;
        uint32_t e[4] = {0x410044a8, 0x00000400, 0x00000003, 0x00000000};
        std::memcpy(c.exp, e, sizeof(e));
    }
    {
        SampCase &c = cases[4];
        c.name = "shadow_compare_less";
        c.p = base;
        c.p.min_filter = NM_A825_FILTER_LINEAR;
        c.p.mag_filter = NM_A825_FILTER_LINEAR;
        c.p.compare_enable = 1;
        c.p.compare_func = NM_COMPARE_LESS;
        uint32_t e[4] = {0x00001254, 0x04000000, 0x00000001, 0x00000000};
        std::memcpy(c.exp, e, sizeof(e));
    }
    {
        SampCase &c = cases[5];
        c.name = "unnorm_compare_gequal";
        c.p = base;
        c.p.compare_enable = 1;
        c.p.compare_func = NM_COMPARE_GREATER_EQUAL;
        c.p.unnormalized_coords = 1;
        uint32_t e[4] = {0x00001240, 0x98000000, 0x00000001, 0x00000000};
        std::memcpy(c.exp, e, sizeof(e));
    }
    {
        SampCase &c = cases[6];
        c.name = "video_chroma_linear";
        c.p = base;
        c.p.min_filter = NM_A825_FILTER_LINEAR;
        c.p.mag_filter = NM_A825_FILTER_LINEAR;
        c.p.mip_filter = NM_A825_MIP_LINEAR;
        c.p.addr_s = NM_A825_ADDR_REPEAT;
        c.p.addr_t = NM_A825_ADDR_REPEAT;
        c.p.addr_r = NM_A825_ADDR_REPEAT;
        c.p.chroma_linear = 1;
        c.p.lod_max_clamp = 14.0f;
        uint32_t e[4] = {0x00000015, 0x20000e00, 0x00000001, 0x00000000};
        std::memcpy(c.exp, e, sizeof(e));
    }
    {
        SampCase &c = cases[7];
        c.name = "aniso2_nearest_wrap_mix";
        c.p = base;
        c.p.mip_filter = NM_A825_MIP_NEAREST;
        c.p.max_anisotropy = 2;
        c.p.addr_s = NM_A825_ADDR_REPEAT;
        c.p.addr_t = NM_A825_ADDR_MIRROR_REPEAT;
        c.p.addr_r = NM_A825_ADDR_CLAMP_TO_BORDER;
        c.p.lod_min_clamp = 1.0f;
        c.p.lod_max_clamp = 1.0f;
        uint32_t e[4] = {0x20003400, 0x00100100, 0x00000001, 0x00000000};
        std::memcpy(c.exp, e, sizeof(e));
    }

    for (const SampCase &c : cases) {
        uint32_t got[16];
        std::memset(got, 0xAA, sizeof(got));
        const NmEmitStatus st = nm_a825_pack_sampler_descriptor(&c.p, got);
        if (st != NM_EMIT_OK) {
            std::fprintf(stderr, "FAIL samp/%s: status %d\n", c.name, (int)st);
            g_failures++;
            continue;
        }
        uint32_t exp[16] = {c.exp[0], c.exp[1], c.exp[2], c.exp[3]};
        expect_words(c.name, got, {exp[0], exp[1], exp[2], exp[3]});
    }

    /* Metal rule: mip_filter NotMipmapped forces MAX_LOD = 0 even if the caller
     * passes a larger lod_max_clamp (A8XX has no MIPMAPING_DIS in normal samplers). */
    {
        NmA825SamplerDescParams p = base;
        p.min_filter = NM_A825_FILTER_LINEAR;
        p.mag_filter = NM_A825_FILTER_LINEAR;
        p.mip_filter = NM_A825_MIP_NONE;
        p.addr_s = NM_A825_ADDR_REPEAT;
        p.addr_t = NM_A825_ADDR_REPEAT;
        p.addr_r = NM_A825_ADDR_REPEAT;
        p.lod_max_clamp = 5.0f;
        uint32_t got[16];
        std::memset(got, 0xAA, sizeof(got));
        expect_status("mip_none_forces_max_lod_zero",
                      nm_a825_pack_sampler_descriptor(&p, got), NM_EMIT_OK);
        expect_words("mip_none_forces_max_lod_zero", got,
                     {0x00000014, 0x00000000, 0x00000001, 0x00000000});
    }
    /* Sampler clamps LOD bias to [-16, 4095/256] per Mesa tu_sampler CLAMP. */
    {
        NmA825SamplerDescParams p = base;
        p.lod_bias = 100.0f;
        p.lod_min_clamp = 100.0f;
        uint32_t got[16];
        std::memset(got, 0xAA, sizeof(got));
        expect_status("sampler_lod_saturates", nm_a825_pack_sampler_descriptor(&p, got),
                      NM_EMIT_OK);
        /* bias 4095/256 -> 4095 = 0xfff at bit16 => 0x0fff0000
         * min_lod 4095/256 -> 4095 at bit12  => 0x00fff000
         * max_lod 0 (MIP_NONE) */
        uint32_t exp[16] = {0x0fff1240u, 0x00fff000u, 0x00000001u, 0u};
        expect_words("sampler_lod_saturates", got,
                     {exp[0], exp[1], exp[2], exp[3]});
    }
}

void test_negative() {
    uint32_t out[16];
    NmA825TextureDescParams p;
    uint8_t bad_swiz[4] = {NM_A825_SWIZ_DEFAULT, NM_A825_SWIZ_DEFAULT, NM_A825_SWIZ_DEFAULT, 7};

    expect_status("tex_null_params", nm_a825_pack_texture_descriptor(nullptr, out),
                  NM_EMIT_ERR_INVALID_ARGUMENT);
    p = tex_base();
    expect_status("tex_null_out", nm_a825_pack_texture_descriptor(&p, nullptr),
                  NM_EMIT_ERR_INVALID_ARGUMENT);

    p = tex_base(); p.gpu_va = 0;
    expect_status("tex_zero_va", nm_a825_pack_texture_descriptor(&p, out),
                  NM_EMIT_ERR_INVALID_ARGUMENT);
    p = tex_base(); p.width = 0;
    expect_status("tex_zero_width", nm_a825_pack_texture_descriptor(&p, out),
                  NM_EMIT_ERR_INVALID_ARGUMENT);
    p = tex_base(); p.height = 0;
    expect_status("tex_zero_height", nm_a825_pack_texture_descriptor(&p, out),
                  NM_EMIT_ERR_INVALID_ARGUMENT);
    p = tex_base(); p.width = 16385;
    expect_status("tex_width_overflow", nm_a825_pack_texture_descriptor(&p, out),
                  NM_EMIT_ERR_INVALID_ARGUMENT);
    p = tex_base(); p.layout = NM_LAYOUT_GMEM;
    expect_status("tex_bad_layout", nm_a825_pack_texture_descriptor(&p, out),
                  NM_EMIT_ERR_INVALID_ARGUMENT);
    p = tex_base(); p.pixel_format = NM_FMT_NONE;
    expect_status("tex_unsupported_fmt", nm_a825_pack_texture_descriptor(&p, out),
                  NM_EMIT_ERR_UNSUPPORTED_FEATURE);
    p = tex_base(); p.layout = NM_LAYOUT_TILED_6_3; p.gpu_va = 0x100000020ULL;
    expect_status("tex_misaligned_va", nm_a825_pack_texture_descriptor(&p, out),
                  NM_EMIT_ERR_INVALID_ALIGNMENT);
    p = tex_base(); p.stride_bytes = 0;
    expect_status("tex_zero_stride", nm_a825_pack_texture_descriptor(&p, out),
                  NM_EMIT_ERR_INVALID_ALIGNMENT);
    p = tex_base(); p.stride_bytes = 1028;
    expect_status("tex_misaligned_stride", nm_a825_pack_texture_descriptor(&p, out),
                  NM_EMIT_ERR_INVALID_ALIGNMENT);
    p = tex_base(); p.pixel_format = NM_FMT_BC1_RGBA; p.width = 64; p.height = 64;
    p.stride_bytes = 64; /* < ceil(64/4) * 8 = 128 bytes */
    expect_status("tex_compressed_stride_too_small", nm_a825_pack_texture_descriptor(&p, out),
                  NM_EMIT_ERR_INVALID_ALIGNMENT);
    p = tex_base(); p.sample_count = 3;
    expect_status("tex_bad_samples", nm_a825_pack_texture_descriptor(&p, out),
                  NM_EMIT_ERR_INVALID_ARGUMENT);
    p = tex_base(); p.mip_levels = 16;
    expect_status("tex_bad_mips", nm_a825_pack_texture_descriptor(&p, out),
                  NM_EMIT_ERR_INVALID_ARGUMENT);
    p = tex_base(); p.min_line_offset = 16;
    expect_status("tex_bad_min_line_offset", nm_a825_pack_texture_descriptor(&p, out),
                  NM_EMIT_ERR_INVALID_ARGUMENT);
    p = tex_base(); p.array_pitch_bytes = 4097;
    expect_status("tex_bad_array_pitch", nm_a825_pack_texture_descriptor(&p, out),
                  NM_EMIT_ERR_INVALID_ALIGNMENT);
    p = tex_base(); p.tex_type = NM_A825_TEX_3D; p.min_array_slice_bytes = 100;
    expect_status("tex_bad_min_slice", nm_a825_pack_texture_descriptor(&p, out),
                  NM_EMIT_ERR_INVALID_ALIGNMENT);
    p = tex_base(); p.tex_type = NM_A825_TEX_CUBE; p.depth_or_layers = 5;
    expect_status("tex_bad_cube_layers", nm_a825_pack_texture_descriptor(&p, out),
                  NM_EMIT_ERR_INVALID_ARGUMENT);
    p = tex_base();
    expect_status("tex_bad_swizzle",
                  nm_a825_pack_texture_descriptor_ex(&p, bad_swiz, 0.0f, out),
                  NM_EMIT_ERR_INVALID_ARGUMENT);

    /* UBWC validation */
    p = ubwc_base(); p.ubwc_flag_va = 0;
    expect_status("ubwc_no_flag_va", nm_a825_pack_texture_descriptor(&p, out),
                  NM_EMIT_ERR_INVALID_ALIGNMENT);
    p = ubwc_base(); p.ubwc_flag_va = 0x100000010ULL;
    expect_status("ubwc_misaligned_flag_va", nm_a825_pack_texture_descriptor(&p, out),
                  NM_EMIT_ERR_INVALID_ALIGNMENT);
    p = ubwc_base(); p.ubwc_flag_pitch = 96;
    expect_status("ubwc_bad_flag_pitch", nm_a825_pack_texture_descriptor(&p, out),
                  NM_EMIT_ERR_INVALID_ALIGNMENT);
    p = ubwc_base(); p.ubwc_block_w = 0;
    expect_status("ubwc_zero_block", nm_a825_pack_texture_descriptor(&p, out),
                  NM_EMIT_ERR_INVALID_ARGUMENT);
    p = ubwc_base(); p.ubwc_flag_array_pitch = 2048;
    expect_status("ubwc_bad_flag_array_pitch", nm_a825_pack_texture_descriptor(&p, out),
                  NM_EMIT_ERR_INVALID_ALIGNMENT);

    /* NV12 / 2-plane validation */
    p = nv12_base(); p.plane1_gpu_va = 0;
    expect_status("nv12_no_plane1", nm_a825_pack_texture_descriptor(&p, out),
                  NM_EMIT_ERR_INVALID_ALIGNMENT);
    p = nv12_base(); p.plane1_stride_bytes = 1000;
    expect_status("nv12_bad_plane1_pitch", nm_a825_pack_texture_descriptor(&p, out),
                  NM_EMIT_ERR_INVALID_ALIGNMENT);
    p = nv12_base(); p.sample_count = 2;
    expect_status("nv12_msaa_unsupported", nm_a825_pack_texture_descriptor(&p, out),
                  NM_EMIT_ERR_UNSUPPORTED_FEATURE);
    p = nv12_base(); p.mip_levels = 2;
    expect_status("nv12_mips_unsupported", nm_a825_pack_texture_descriptor(&p, out),
                  NM_EMIT_ERR_UNSUPPORTED_FEATURE);

    /* TEX_BUFFER validation */
    p = tex_base(); p.tex_type = NM_A825_TEX_BUFFER; p.layout = NM_LAYOUT_TILED_6_3;
    expect_status("buftex_tiled_unsupported", nm_a825_pack_texture_descriptor(&p, out),
                  NM_EMIT_ERR_UNSUPPORTED_FEATURE);
    p = tex_base(); p.tex_type = NM_A825_TEX_BUFFER; p.mip_levels = 2;
    expect_status("buftex_mips_unsupported", nm_a825_pack_texture_descriptor(&p, out),
                  NM_EMIT_ERR_UNSUPPORTED_FEATURE);

    /* Buffer descriptor validation */
    expect_status("ssbo_null_out", nm_a825_pack_buffer_descriptor(0x1000, 64, nullptr),
                  NM_EMIT_ERR_INVALID_ARGUMENT);
    expect_status("ssbo_zero_va", nm_a825_pack_buffer_descriptor(0, 64, out),
                  NM_EMIT_ERR_INVALID_ARGUMENT);
    expect_status("ssbo_zero_size", nm_a825_pack_buffer_descriptor(0x1000, 0, out),
                  NM_EMIT_ERR_INVALID_ARGUMENT);
    expect_status("ssbo_oversize", nm_a825_pack_buffer_descriptor(0x1000, 1ULL << 33, out),
                  NM_EMIT_ERR_INVALID_ARGUMENT);
    expect_status("isam_null_out", nm_a825_pack_buffer_u8_descriptor(0x1000, 64, nullptr),
                  NM_EMIT_ERR_INVALID_ARGUMENT);
    expect_status("isam_zero_va", nm_a825_pack_buffer_u8_descriptor(0, 64, out),
                  NM_EMIT_ERR_INVALID_ARGUMENT);
    expect_status("isam_zero_size", nm_a825_pack_buffer_u8_descriptor(0x1000, 0, out),
                  NM_EMIT_ERR_INVALID_ARGUMENT);
    expect_status("isam_oversize", nm_a825_pack_buffer_u8_descriptor(0x1000, 1ULL << 33, out),
                  NM_EMIT_ERR_INVALID_ARGUMENT);

    /* UBO validation */
    expect_status("ubo_null_out", nm_a825_pack_ubo_descriptor(0x1000, 64, nullptr),
                  NM_EMIT_ERR_INVALID_ARGUMENT);
    expect_status("ubo_zero_va", nm_a825_pack_ubo_descriptor(0, 64, out),
                  NM_EMIT_ERR_INVALID_ARGUMENT);
    expect_status("ubo_zero_size", nm_a825_pack_ubo_descriptor(0x1000, 0, out),
                  NM_EMIT_ERR_INVALID_ARGUMENT);
    expect_status("ubo_misaligned_va", nm_a825_pack_ubo_descriptor(0x1008, 64, out),
                  NM_EMIT_ERR_INVALID_ALIGNMENT);

    /* Sampler / null descriptor null checks */
    expect_status("samp_null_params", nm_a825_pack_sampler_descriptor(nullptr, out),
                  NM_EMIT_ERR_INVALID_ARGUMENT);
    NmA825SamplerDescParams sp{};
    expect_status("samp_null_out", nm_a825_pack_sampler_descriptor(&sp, nullptr),
                  NM_EMIT_ERR_INVALID_ARGUMENT);
    expect_status("null_tex_null_out", nm_a825_pack_null_texture_descriptor(nullptr),
                  NM_EMIT_ERR_INVALID_ARGUMENT);
}

}  // namespace

int main() {
    std::printf("pm4-a825 T2 A8XX bindless descriptor packer test\n");
    test_texture_golden();
    test_texture_rules();
    test_buffer_golden();
    test_null_and_ubo();
    test_sampler_golden();
    test_negative();
    if (g_failures != 0) {
        std::fprintf(stderr, "FAILED: %d descriptor check(s)\n", g_failures);
        return 1;
    }
    std::printf("PASS: pm4-a825 A8XX descriptors bit-exact vs Mesa 85fda3b golden "
                "(26 tex + 5 buf + 8 sampler + null/UBO + negative)\n");
    return 0;
}
