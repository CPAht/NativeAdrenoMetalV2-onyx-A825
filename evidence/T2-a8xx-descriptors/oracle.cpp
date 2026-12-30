// Host oracle: A8XX (FD825, chip 8) descriptors straight from Mesa 85fda3b
// fdl6_view_init<(chip)8> / fdl6_buffer_view_init<(chip)8>.
// Used only as a golden reference to cross-check cpp/pm4-a825 descriptors_a825.cpp.
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "freedreno_layout.h"
#include "freedreno_dev_info.h"

static const struct fd_dev_info *g_info;

static void build_layout(struct fdl_layout *l, enum pipe_format fmt, unsigned w,
                         unsigned h, unsigned d, unsigned levels, unsigned samples,
                         unsigned array_size, bool is_3d, unsigned tile_mode, bool ubwc) {
    struct fdl_image_params ip = {};
    ip.format = fmt;
    ip.nr_samples = samples;
    ip.width0 = w;
    ip.height0 = h;
    ip.depth0 = d;
    ip.mip_levels = levels;
    ip.array_size = array_size;
    ip.is_3d = is_3d;
    ip.ubwc = ubwc;
    ip.tile_mode = tile_mode; /* TILE6_LINEAR=0, TILE6_2=2, TILE6_3=3 */
    fdl6_layout_image(l, g_info, &ip, nullptr);
}

static enum pipe_format pf(const char *s) {
    if (!strcmp(s, "RGBA8_UNORM")) return PIPE_FORMAT_R8G8B8A8_UNORM;
    if (!strcmp(s, "BGRA8_UNORM")) return PIPE_FORMAT_B8G8R8A8_UNORM;
    if (!strcmp(s, "RG8_UNORM")) return PIPE_FORMAT_R8G8_UNORM;
    if (!strcmp(s, "NV12")) return PIPE_FORMAT_G8_B8R8_420_UNORM;
    if (!strcmp(s, "R16_UINT")) return PIPE_FORMAT_R16_UINT;
    if (!strcmp(s, "R8_UINT")) return PIPE_FORMAT_R8_UINT;
    if (!strcmp(s, "R32_UINT")) return PIPE_FORMAT_R32_UINT;
    return PIPE_FORMAT_NONE;
}

struct TexCase {
    const char *name;
    enum pipe_format fmt;
    unsigned w, h, d, levels, samples, array_size;
    bool is_3d, ubwc;
    unsigned tile_mode;
    enum fdl_view_type type;
    unsigned level_count, layer_count;
    float min_lod_clamp;
    unsigned char swiz[4];
    int chroma_midpoint_x, chroma_midpoint_y;
    const char *plane1;
};

int main() {
    struct fd_dev_id id = {};
    id.chip_id = 0x44030000u;
    g_info = fd_dev_info_raw(&id);
    if (!g_info) { fprintf(stderr, "no FD825 dev info\n"); return 3; }

    static const struct TexCase cases[] = {
        {"rgba8_linear_2d", PIPE_FORMAT_R8G8B8A8_UNORM, 256, 256, 1, 1, 1, 1, false, false, 0,
         FDL_VIEW_TYPE_2D, 1, 1, 0.0f, {0, 1, 2, 3}, 0, 0, nullptr},
        {"rgba8_tiled_2d", PIPE_FORMAT_R8G8B8A8_UNORM, 256, 256, 1, 1, 1, 1, false, false, 3,
         FDL_VIEW_TYPE_2D, 1, 1, 0.0f, {0, 1, 2, 3}, 0, 0, nullptr},
        {"rgba8_tiled_mip4", PIPE_FORMAT_R8G8B8A8_UNORM, 256, 256, 1, 4, 1, 1, false, false, 3,
         FDL_VIEW_TYPE_2D, 4, 1, 2.5f, {0, 1, 2, 3}, 0, 0, nullptr},
        {"rgba8_tiled_array4", PIPE_FORMAT_R8G8B8A8_UNORM, 128, 128, 1, 1, 1, 4, false, false, 3,
         FDL_VIEW_TYPE_2D, 1, 4, 0.0f, {0, 1, 2, 3}, 0, 0, nullptr},
        {"rgba8_tiled_cube", PIPE_FORMAT_R8G8B8A8_UNORM, 128, 128, 1, 1, 1, 6, false, false, 3,
         FDL_VIEW_TYPE_CUBE, 1, 6, 0.0f, {0, 1, 2, 3}, 0, 0, nullptr},
        {"rgba8_linear_3d", PIPE_FORMAT_R8G8B8A8_UNORM, 32, 32, 8, 1, 1, 1, true, false, 0,
         FDL_VIEW_TYPE_3D, 1, 1, 0.0f, {0, 1, 2, 3}, 0, 0, nullptr},
        {"rgba8_tiled_msaa4", PIPE_FORMAT_R8G8B8A8_UNORM, 64, 64, 1, 1, 4, 1, false, false, 3,
         FDL_VIEW_TYPE_2D, 1, 1, 0.0f, {0, 1, 2, 3}, 0, 0, nullptr},
        {"bgra8_srgb_tiled", PIPE_FORMAT_B8G8R8A8_SRGB, 64, 64, 1, 1, 1, 1, false, false, 3,
         FDL_VIEW_TYPE_2D, 1, 1, 0.0f, {0, 1, 2, 3}, 0, 0, nullptr},
        {"nv12_2p_linear", PIPE_FORMAT_G8_B8R8_420_UNORM, 1280, 720, 1, 1, 1, 1, false, false, 0,
         FDL_VIEW_TYPE_2D, 1, 1, 0.0f, {0, 1, 2, 3}, 0, 0, "RG8_UNORM"},
        {"nv12_2p_midpoint", PIPE_FORMAT_G8_B8R8_420_UNORM, 1280, 720, 1, 1, 1, 1, false, false, 0,
         FDL_VIEW_TYPE_2D, 1, 1, 0.0f, {0, 1, 2, 3}, 1, 1, "RG8_UNORM"},
        {"rgba8_tiled_ubwc", PIPE_FORMAT_R8G8B8A8_UNORM, 256, 256, 1, 1, 1, 1, false, true, 3,
         FDL_VIEW_TYPE_2D, 1, 1, 0.0f, {0, 1, 2, 3}, 0, 0, nullptr},
        /* --- extended coverage (T2) --- */
        {"bgra8_linear_2d", PIPE_FORMAT_B8G8R8A8_UNORM, 64, 64, 1, 1, 1, 1, false, false, 0,
         FDL_VIEW_TYPE_2D, 1, 1, 0.0f, {0, 1, 2, 3}, 0, 0, nullptr},
        {"bgra8_srgb_linear_2d", PIPE_FORMAT_B8G8R8A8_SRGB, 64, 64, 1, 1, 1, 1, false, false, 0,
         FDL_VIEW_TYPE_2D, 1, 1, 0.0f, {0, 1, 2, 3}, 0, 0, nullptr},
        {"r8_linear_2d", PIPE_FORMAT_R8_UNORM, 64, 64, 1, 1, 1, 1, false, false, 0,
         FDL_VIEW_TYPE_2D, 1, 1, 0.0f, {0, 1, 2, 3}, 0, 0, nullptr},
        {"r8_tiled_2d", PIPE_FORMAT_R8_UNORM, 64, 64, 1, 1, 1, 1, false, false, 3,
         FDL_VIEW_TYPE_2D, 1, 1, 0.0f, {0, 1, 2, 3}, 0, 0, nullptr},
        {"rg8_linear_2d", PIPE_FORMAT_R8G8_UNORM, 64, 64, 1, 1, 1, 1, false, false, 0,
         FDL_VIEW_TYPE_2D, 1, 1, 0.0f, {0, 1, 2, 3}, 0, 0, nullptr},
        {"a8_linear_2d", PIPE_FORMAT_A8_UNORM, 64, 64, 1, 1, 1, 1, false, false, 0,
         FDL_VIEW_TYPE_2D, 1, 1, 0.0f, {0, 1, 2, 3}, 0, 0, nullptr},
        {"rgba16f_tiled_2d", PIPE_FORMAT_R16G16B16A16_FLOAT, 64, 64, 1, 1, 1, 1, false, false, 3,
         FDL_VIEW_TYPE_2D, 1, 1, 0.0f, {0, 1, 2, 3}, 0, 0, nullptr},
        {"rgba8_linear_1d", PIPE_FORMAT_R8G8B8A8_UNORM, 64, 1, 1, 1, 1, 1, false, false, 0,
         FDL_VIEW_TYPE_1D, 1, 1, 0.0f, {0, 1, 2, 3}, 0, 0, nullptr},
        {"rgba8_tiled_msaa2", PIPE_FORMAT_R8G8B8A8_UNORM, 64, 64, 1, 1, 2, 1, false, false, 3,
         FDL_VIEW_TYPE_2D, 1, 1, 0.0f, {0, 1, 2, 3}, 0, 0, nullptr},
        {"rgba8_tiled_msaa8", PIPE_FORMAT_R8G8B8A8_UNORM, 64, 64, 1, 1, 8, 1, false, false, 3,
         FDL_VIEW_TYPE_2D, 1, 1, 0.0f, {0, 1, 2, 3}, 0, 0, nullptr},
        {"rgba8_tiled_ubwc_array4", PIPE_FORMAT_R8G8B8A8_UNORM, 256, 256, 1, 1, 1, 4, false, true, 3,
         FDL_VIEW_TYPE_2D, 1, 4, 0.0f, {0, 1, 2, 3}, 0, 0, nullptr},
        {"rgba8_linear_mip4", PIPE_FORMAT_R8G8B8A8_UNORM, 256, 256, 1, 4, 1, 1, false, false, 0,
         FDL_VIEW_TYPE_2D, 4, 1, 1.25f, {0, 1, 2, 3}, 0, 0, nullptr},
        {"r8_tiled_mip4", PIPE_FORMAT_R8_UNORM, 256, 256, 1, 4, 1, 1, false, false, 3,
         FDL_VIEW_TYPE_2D, 4, 1, 0.0f, {0, 1, 2, 3}, 0, 0, nullptr},
        {"rgba8_tiled_3d", PIPE_FORMAT_R8G8B8A8_UNORM, 32, 32, 8, 1, 1, 1, true, false, 3,
         FDL_VIEW_TYPE_3D, 1, 1, 0.0f, {0, 1, 2, 3}, 0, 0, nullptr},
        {"r32_uint_linear_2d", PIPE_FORMAT_R32_UINT, 64, 64, 1, 1, 1, 1, false, false, 0,
         FDL_VIEW_TYPE_2D, 1, 1, 0.0f, {0, 1, 2, 3}, 0, 0, nullptr},
        {nullptr, PIPE_FORMAT_NONE, 0, 0, 0, 0, 0, 0, false, false, 0, FDL_VIEW_TYPE_2D, 0, 0, 0,
         {0, 0, 0, 0}, 0, 0, nullptr},
    };

    for (const struct TexCase *c = cases; c->name; c++) {
        struct fdl_layout layouts[3] = {};
        bool multi = c->plane1 != nullptr;
        build_layout(&layouts[0], c->fmt, c->w, c->h, c->d, c->levels, c->samples,
                     c->array_size, c->is_3d, c->tile_mode, c->ubwc);
        if (multi) {
            enum pipe_format p1 = pf(c->plane1);
            build_layout(&layouts[1], p1, c->w / 2, c->h / 2, 1, c->levels, 1, 1, false,
                         c->tile_mode, false);
        }
        struct fdl_view_args a = {};
        a.iova = 0x100000000ull;
        a.base_miplevel = 0;
        a.level_count = c->level_count;
        a.base_array_layer = 0;
        a.layer_count = c->layer_count;
        a.min_lod_clamp = c->min_lod_clamp;
        for (int i = 0; i < 4; i++) a.swiz[i] = c->swiz[i];
        a.format = c->fmt;
        a.type = c->type;
        a.chroma_offsets[0] = c->chroma_midpoint_x ? FDL_CHROMA_LOCATION_MIDPOINT
                                                   : FDL_CHROMA_LOCATION_COSITED_EVEN;
        a.chroma_offsets[1] = c->chroma_midpoint_y ? FDL_CHROMA_LOCATION_MIDPOINT
                                                   : FDL_CHROMA_LOCATION_COSITED_EVEN;
        const struct fdl_layout *ptrs[3] = { &layouts[0], &layouts[1], &layouts[2] };
        struct fdl6_view v = {};
        fdl6_view_init<(chip)8>(&v, ptrs, &a, false);
        printf("case %s\n", c->name);
        printf("  raw:");
        for (int i = 0; i < 16; i++) printf(" %08x", v.descriptor[i]);
        printf("\n");
        printf("  pitch=%u layer_size=%u ubwc_layer_size=%u ubwc=%d pitchalign=%u tile_all=%d "
               "offset=%u ubwc_offset=%u slices_last=%u\n",
               v.pitch, v.layer_size, v.ubwc_layer_size, (int)v.ubwc_enabled,
               (unsigned)layouts[0].pitchalign, (int)layouts[0].tile_all, (unsigned)v.offset,
               (unsigned)fdl_ubwc_offset(&layouts[0], 0, 0),
               (unsigned)layouts[0].slices[layouts[0].mip_levels - 1].size0);
        if (multi) {
            printf("  plane1_pitch=%u plane1_offset=%u\n", fdl_pitch(&layouts[1], 0),
                   (unsigned)fdl_surface_offset(&layouts[1], 0, 0));
        }
        if (c->ubwc) {
            uint32_t bw = 0, bh = 0;
            fdl6_get_ubwc_blockwidth(&layouts[0], &bw, &bh);
            printf("  ubwc_block=%ux%u flag_pitch=%u flag_offset=0x%llx\n", bw, bh,
                   fdl_ubwc_pitch(&layouts[0], 0),
                   (unsigned long long)fdl_ubwc_offset(&layouts[0], 0, 0));
        }
    }

    struct { const char *name; enum pipe_format fmt; unsigned size, sst; uint64_t va; } bufs[] = {
        {"ssbo_r16_uint_4k", PIPE_FORMAT_R16_UINT, 4096, 1, 0x200000000ull},
        {"isam_r8_uint_64", PIPE_FORMAT_R8_UINT, 64, 1, 0x200000040ull},
        {"ssbo_r32_uint_256", PIPE_FORMAT_R32_UINT, 256, 1, 0x200001000ull},
        {"ssbo_r32_uint_unaligned", PIPE_FORMAT_R32_UINT, 1024, 1, 0x200001010ull},
        {"ssbo_r8_unorm_512", PIPE_FORMAT_R8_UNORM, 512, 2, 0x200002000ull},
    };
    for (auto &b : bufs) {
        const uint8_t swiz[4] = { PIPE_SWIZZLE_X, PIPE_SWIZZLE_Y, PIPE_SWIZZLE_Z, PIPE_SWIZZLE_W };
        uint32_t d[16] = {};
        fdl6_buffer_view_init<(chip)8>(d, b.fmt, swiz, b.va, b.size, b.sst,
                                       FDL_SSBO_EMULATION_DISABLED);
        printf("buf %s:", b.name);
        for (int i = 0; i < 16; i++) printf(" %08x", d[i]);
        printf("\n");
    }
    return 0;
}
