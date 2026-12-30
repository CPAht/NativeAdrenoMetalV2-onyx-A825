// Host layout oracle: A825 (FD825, chip_id 0x44030000) fdl6_layout_image results
// straight from Mesa 85fda3b (freedreno_layout.h / fd6_layout.c). Used only as
// golden reference for cpp/pm4-a825 ubwc_a825 layout calculator.
//
// Plane model mirrors turnip tu6_plane_format():
//   NV12 (G8_B8R8_2PLANE_420)  plane 0 -> Y8_UNORM (UBWC block 32x8), plane 1 -> R8G8_UNORM (16x8)
//   D32S8 (D32_SFLOAT_S8_UINT)  plane 0 -> Z32_FLOAT, plane 1 -> S8_UINT (turnip forces UBWC off)
#include <cstdio>
#include <cstring>

#include "freedreno_layout.h"
#include "freedreno_dev_info.h"

static const struct fd_dev_info *g_info;

static enum pipe_format pf(const char *s) {
    if (!strcmp(s, "RGBA8")) return PIPE_FORMAT_R8G8B8A8_UNORM;
    if (!strcmp(s, "BGRA8")) return PIPE_FORMAT_B8G8R8A8_UNORM;
    if (!strcmp(s, "BGRA8S")) return PIPE_FORMAT_B8G8R8A8_SRGB;
    if (!strcmp(s, "RGBA8S")) return PIPE_FORMAT_R8G8B8A8_SRGB;
    if (!strcmp(s, "RGBA8_SNORM")) return PIPE_FORMAT_R8G8B8A8_SNORM;
    if (!strcmp(s, "RG8")) return PIPE_FORMAT_R8G8_UNORM;
    if (!strcmp(s, "R8G8")) return PIPE_FORMAT_R8G8_UNORM;
    if (!strcmp(s, "R8")) return PIPE_FORMAT_R8_UNORM;
    if (!strcmp(s, "A8")) return PIPE_FORMAT_A8_UNORM;
    if (!strcmp(s, "Y8")) return PIPE_FORMAT_Y8_UNORM;
    if (!strcmp(s, "R16F")) return PIPE_FORMAT_R16_FLOAT;
    if (!strcmp(s, "RG16F")) return PIPE_FORMAT_R16G16_FLOAT;
    if (!strcmp(s, "RGBA16F")) return PIPE_FORMAT_R16G16B16A16_FLOAT;
    if (!strcmp(s, "RGB10A2")) return PIPE_FORMAT_R10G10B10A2_UNORM;
    if (!strcmp(s, "R32U")) return PIPE_FORMAT_R32_UINT;
    if (!strcmp(s, "R32G32B32A32F")) return PIPE_FORMAT_R32G32B32A32_FLOAT;
    if (!strcmp(s, "Z32F")) return PIPE_FORMAT_Z32_FLOAT;
    if (!strcmp(s, "S8")) return PIPE_FORMAT_S8_UINT;
    if (!strcmp(s, "DXT1")) return PIPE_FORMAT_DXT1_RGBA;
    if (!strcmp(s, "BC7")) return PIPE_FORMAT_BPTC_RGBA_UNORM;
    if (!strcmp(s, "ETC2_RGB8")) return PIPE_FORMAT_ETC2_RGB8;
    if (!strcmp(s, "ASTC_8x8_SRGB")) return PIPE_FORMAT_ASTC_8x8_SRGB;
    return PIPE_FORMAT_NONE;
}

struct LCase {
    const char *name;
    const char *fmt;
    unsigned w, h, d, levels, samples, layers;
    bool is_3d, ubwc;
    unsigned tile_mode;
    unsigned plane;
};

int main() {
    struct fd_dev_id id = {};
    id.chip_id = 0x44030000u;
    g_info = fd_dev_info_raw(&id);
    if (!g_info) { fprintf(stderr, "no FD825 dev info\n"); return 3; }

    static const LCase cases[] = {
        /* linear / tiled basics */
        {"rgba8_linear_2d", "RGBA8", 256, 256, 1, 1, 1, 1, false, false, 0, 0},
        {"rgba8_tiled_2d", "RGBA8", 256, 256, 1, 1, 1, 1, false, false, 3, 0},
        {"rgba8_tiled_2d_mip4", "RGBA8", 256, 256, 1, 4, 1, 1, false, false, 3, 0},
        {"rgba8_tiled_array4", "RGBA8", 128, 128, 1, 1, 1, 4, false, false, 3, 0},
        {"rgba8_tiled_16_min", "RGBA8", 16, 16, 1, 1, 1, 1, false, false, 3, 0},
        {"rgba8_tiled_15_fallback", "RGBA8", 15, 15, 1, 1, 1, 1, false, false, 3, 0},
        {"rgba8_tiled_16_mip5", "RGBA8", 16, 16, 1, 5, 1, 1, false, false, 3, 0},
        {"rgba8_tiled_64_mip7", "RGBA8", 64, 64, 1, 7, 1, 1, false, false, 3, 0},
        /* UBWC5 */
        {"rgba8_ubwc_256", "RGBA8", 256, 256, 1, 1, 1, 1, false, true, 3, 0},
        {"rgba8_ubwc_256_mip4", "RGBA8", 256, 256, 1, 4, 1, 1, false, true, 3, 0},
        {"rgba8_ubwc_256_array4", "RGBA8", 256, 256, 1, 1, 1, 4, false, true, 3, 0},
        {"rgba8_ubwc_128_mip3_array2", "RGBA8", 128, 128, 1, 3, 1, 2, false, true, 3, 0},
        {"rgba8_ubwc_1024_mip8", "RGBA8", 1024, 1024, 1, 8, 1, 1, false, true, 3, 0},
        {"rgba8_ubwc_1024_mip11_full", "RGBA8", 1024, 1024, 1, 11, 1, 1, false, true, 3, 0},
        {"rgba8_ubwc_64", "RGBA8", 64, 64, 1, 1, 1, 1, false, true, 3, 0},
        {"rgba8_ubwc_15_small", "RGBA8", 15, 15, 1, 1, 1, 1, false, true, 3, 0},
        {"rgba8_linear_ubwc_req_256", "RGBA8", 256, 256, 1, 1, 1, 1, false, true, 0, 0},
        {"rg8_ubwc_256", "RG8", 256, 256, 1, 1, 1, 1, false, true, 3, 0},
        {"r8g8_linear_64", "R8G8", 64, 64, 1, 1, 1, 1, false, false, 0, 0},
        {"rgba16f_ubwc_128", "RGBA16F", 128, 128, 1, 1, 1, 1, false, true, 3, 0},
        {"rgba16f_tiled_128_mip3", "RGBA16F", 128, 128, 1, 3, 1, 1, false, false, 3, 0},
        {"rgba16f_linear_64", "RGBA16F", 64, 64, 1, 1, 1, 1, false, false, 0, 0},
        /* MSAA (cpp *= samples, UBWC blocksize table) */
        {"rgba8_msaa2_ubwc_64", "RGBA8", 64, 64, 1, 1, 2, 1, false, true, 3, 0},
        {"rgba8_msaa4_tiled_64", "RGBA8", 64, 64, 1, 1, 4, 1, false, false, 3, 0},
        {"rgba8_msaa4_ubwc_64", "RGBA8", 64, 64, 1, 1, 4, 1, false, true, 3, 0},
        {"rgba8_msaa8_tiled_64", "RGBA8", 64, 64, 1, 1, 8, 1, false, false, 3, 0},
        {"r8_msaa4_ubwc_64", "R8", 64, 64, 1, 1, 4, 1, false, true, 3, 0},
        {"r8_msaa8_ubwc_64", "R8", 64, 64, 1, 1, 8, 1, false, true, 3, 0},
        /* 3D */
        {"rgba8_linear_3d", "RGBA8", 32, 32, 8, 1, 1, 1, true, false, 0, 0},
        {"rgba8_tiled_3d", "RGBA8", 32, 32, 8, 1, 1, 1, true, false, 3, 0},
        {"rgba8_tiled_3d_d1", "RGBA8", 32, 32, 1, 1, 1, 1, true, false, 3, 0},
        {"rgba8_tiled_3d_array2", "RGBA8", 32, 32, 4, 1, 1, 2, true, false, 3, 0},
        {"rgba8_tiled_3d_mip3", "RGBA8", 64, 64, 4, 3, 1, 1, true, false, 3, 0},
        {"rgba8_ubwc_256_3d", "RGBA8", 256, 256, 4, 1, 1, 1, true, true, 3, 0},
        {"rgba8_ubwc_256_3d_mip2", "RGBA8", 256, 256, 4, 2, 1, 1, true, true, 3, 0},
        {"r8_ubwc_256_mip4", "R8", 256, 256, 1, 4, 1, 1, false, true, 3, 0},
        /* misc formats */
        {"a8_linear_64", "A8", 64, 64, 1, 1, 1, 1, false, false, 0, 0},
        {"bgra8s_tiled_64", "BGRA8S", 64, 64, 1, 1, 1, 1, false, false, 3, 0},
        {"rgba8snorm_tiled_64", "RGBA8_SNORM", 64, 64, 1, 1, 1, 1, false, false, 3, 0},
        {"rgb10a2_tiled_64", "RGB10A2", 64, 64, 1, 1, 1, 1, false, false, 3, 0},
        {"r16f_tiled_64", "R16F", 64, 64, 1, 1, 1, 1, false, false, 3, 0},
        {"r16f_linear_64", "R16F", 64, 64, 1, 1, 1, 1, false, false, 0, 0},
        {"rg16f_ubwc_64", "RG16F", 64, 64, 1, 1, 1, 1, false, true, 3, 0},
        /* block-compressed (lf threshold = 16 * blockwidth) */
        {"bc1_tiled_256", "DXT1", 256, 256, 1, 1, 1, 1, false, false, 3, 0},
        {"bc1_ubwc_256", "DXT1", 256, 256, 1, 1, 1, 1, false, true, 3, 0},
        {"bc7_ubwc_256", "BC7", 256, 256, 1, 1, 1, 1, false, true, 3, 0},
        {"etc2_tiled_256", "ETC2_RGB8", 256, 256, 1, 1, 1, 1, false, false, 3, 0},
        {"astc8x8_tiled_128", "ASTC_8x8_SRGB", 128, 128, 1, 1, 1, 1, false, false, 3, 0},
        {"astc8x8_tiled_127_fallback", "ASTC_8x8_SRGB", 127, 127, 1, 1, 1, 1, false, false, 3, 0},
        /* depth / stencil (tile_all forced; turnip plane model) */
        {"z32f_tiled_64", "Z32F", 64, 64, 1, 1, 1, 1, false, false, 3, 0},
        {"z32f_ubwc_64", "Z32F", 64, 64, 1, 1, 1, 1, false, true, 3, 0},
        {"z32f_linear_64", "Z32F", 64, 64, 1, 1, 1, 1, false, false, 0, 0},
        {"z32f_tiled_15_small", "Z32F", 15, 15, 1, 1, 1, 1, false, false, 3, 0},
        {"z32f_ubwc_15_small", "Z32F", 15, 15, 1, 1, 1, 1, false, true, 3, 0},
        {"s8_tiled_64", "S8", 64, 64, 1, 1, 1, 1, false, false, 3, 0},
        /* YCbCr plane model */
        {"y8_plane0_ubwc_256", "Y8", 256, 256, 1, 1, 1, 1, false, true, 3, 0},
        {"nv12_y_ubwc_1280x720", "Y8", 1280, 720, 1, 1, 1, 1, false, true, 3, 0},
        {"nv12_chroma_ubwc_640x360", "R8G8", 640, 360, 1, 1, 1, 1, false, true, 3, 1},
        {nullptr, nullptr, 0, 0, 0, 0, 0, 0, false, false, 0, 0},
    };

    for (const LCase *c = cases; c->name; c++) {
        struct fdl_layout l = {};
        struct fdl_image_params ip = {};
        ip.format = pf(c->fmt);
        ip.nr_samples = c->samples;
        ip.width0 = c->w;
        ip.height0 = c->h;
        ip.depth0 = c->d;
        ip.mip_levels = c->levels;
        ip.array_size = c->layers;
        ip.is_3d = c->is_3d;
        ip.ubwc = c->ubwc;
        ip.tile_mode = c->tile_mode;
        ip.plane = c->plane;
        if (!fdl6_layout_image(&l, g_info, &ip, nullptr)) {
            printf("layout %s: FAILED\n", c->name);
            continue;
        }
        printf("layout %s fmt=%s w=%u h=%u d=%u levels=%u samples=%u layers=%u is3d=%d "
               "plane=%u tile_in=%u ubwc_in=%d\n",
               c->name, c->fmt, c->w, c->h, c->d, c->levels, c->samples, c->layers,
               (int)c->is_3d, c->plane, c->tile_mode, (int)c->ubwc);
        printf("  hdr pitch0=%u pitchalign=%u base_align=%u tile_mode=%u ubwc=%d tile_all=%d "
               "layer_first=%d cpp=%u cpp_shift=%u ubwc_width0=%u lf_thresh=%u "
               "layer_size=%llu ubwc_layer_size=%llu size=%llu\n",
               l.pitch0, (unsigned)l.pitchalign, l.base_align, l.tile_mode, (int)l.ubwc,
               (int)l.tile_all, (int)l.layer_first, (unsigned)l.cpp, (unsigned)l.cpp_shift,
               l.ubwc_width0, l.linear_fallback_threshold_texels,
               (unsigned long long)l.layer_size, (unsigned long long)l.ubwc_layer_size,
               (unsigned long long)l.size);
        for (uint32_t lv = 0; lv < l.mip_levels && lv < FDL_MAX_MIP_LEVELS; lv++) {
            printf("  lvl%u off=%u size0=%u pitch=%u uoff=%u usize0=%u upitch=%u\n", lv,
                   l.slices[lv].offset, l.slices[lv].size0, fdl_pitch(&l, lv),
                   l.ubwc_slices[lv].offset, l.ubwc_slices[lv].size0, fdl_ubwc_pitch(&l, lv));
        }
    }
    return 0;
}
