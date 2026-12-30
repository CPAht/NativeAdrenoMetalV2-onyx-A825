// Host sampler oracle: A8XX sampler descriptor computed with Mesa 85fda3b's
// tu_sampler.cc A8XX branch expressions (lines 116-138) through the generated
// a8xx_descriptors.xml.h builders. Independent of NativeMetal's packer; used
// only to produce golden dwords for pm4_a825_descriptors_test.cpp.
#include <cstdio>
#include <cstdint>
#include <algorithm>

#include "adreno_common.xml.h"
#include "a6xx_enums.xml.h"
#include "a8xx_enums.xml.h"
#include "a8xx_descriptors.xml.h"

#define COND(b, v) ((b) ? (v) : 0u)

static unsigned util_last_bit(unsigned v) {
    unsigned r = 0;
    while (v) { v >>= 1; r++; }
    return r;
}

// NativeMetal address mode enum -> Mesa a6xx_tex_clamp (tu6_tex_wrap).
static enum a6xx_tex_clamp wrap(unsigned m) {
    switch (m) {
        case 0: return A6XX_TEX_CLAMP_TO_EDGE;
        case 1: return A6XX_TEX_REPEAT;
        case 2: return A6XX_TEX_MIRROR_REPEAT;
        case 3: return A6XX_TEX_CLAMP_TO_BORDER;
        default: return A6XX_TEX_MIRROR_CLAMP;
    }
}

// tu6_tex_filter: NEAREST -> NEAREST; LINEAR -> ANISO if aniso else LINEAR.
static enum a6xx_tex_filter filter(unsigned f, unsigned aniso) {
    if (f == 0) return A6XX_TEX_NEAREST;
    return aniso ? A6XX_TEX_ANISO : A6XX_TEX_LINEAR;
}

struct SampCase {
    const char *name;
    unsigned minf, magf, mipf, aniso;
    unsigned s, t, r;
    bool compare_en;
    unsigned compare_func;
    bool unnorm;
    unsigned border; /* 0 transparent black, 1 opaque black, 2 opaque white */
    bool chroma_linear;
    float lod_min, lod_max, bias;
};

int main() {
    static const SampCase cases[] = {
        {"nearest_clamp_edge", 0, 0, 0, 1, 0, 0, 0, false, 0, false, 0, false, 0.0f, 0.0f, 0.0f},
        {"linear_mip_linear_repeat", 1, 1, 2, 1, 1, 1, 1, false, 0, false, 0, false, 0.0f, 14.5f, 0.0f},
        {"trilinear_aniso16_border_white", 1, 1, 2, 16, 3, 3, 3, false, 0, false, 2, false, 0.25f, 10.75f, -2.5f},
        {"aniso4_mip_nearest_mirror", 1, 1, 1, 4, 2, 2, 4, false, 0, false, 1, false, 0.0f, 4.0f, 1.0f},
        {"shadow_compare_less", 1, 1, 0, 1, 0, 0, 0, true, 1, false, 0, false, 0.0f, 0.0f, 0.0f},
        {"unnorm_compare_gequal", 0, 0, 0, 1, 0, 0, 0, true, 6, true, 0, false, 0.0f, 0.0f, 0.0f},
        {"video_chroma_linear", 1, 1, 2, 1, 1, 1, 1, false, 0, false, 0, true, 0.0f, 14.0f, 0.0f},
        {"aniso2_nearest_wrap_mix", 0, 0, 1, 2, 1, 2, 3, false, 0, false, 0, false, 1.0f, 1.0f, 0.0f},
    };
    for (const SampCase &cc : cases) {
        const SampCase *c = &cc;
        unsigned aniso = (c->aniso > 1) ? util_last_bit(std::min(c->aniso >> 1, 8u)) : 0;
        bool miplinear = (c->mipf == 2);
        float min_lod = std::clamp(c->lod_min, 0.0f, 4095.0f / 256.0f);
        float max_lod = std::clamp(c->lod_max, 0.0f, 4095.0f / 256.0f);
        enum a6xx_fast_border_color fast_border_color = A6XX_BORDER_COLOR_0_0_0_0;
        switch (c->border) {
            case 1: fast_border_color = A6XX_BORDER_COLOR_0_0_0_1; break;
            case 2: fast_border_color = A6XX_BORDER_COLOR_1_1_1_1; break;
            default: fast_border_color = A6XX_BORDER_COLOR_0_0_0_0; break;
        }
        /* Mesa tu_sampler.cc:117-138 A8XX branch. */
        uint32_t d0 =
            COND(miplinear, A8XX_TEX_SAMP_0_MIPFILTER_LINEAR_NEAR) |
            A8XX_TEX_SAMP_0_XY_MAG(filter(c->magf, aniso)) |
            A8XX_TEX_SAMP_0_XY_MIN(filter(c->minf, aniso)) |
            A8XX_TEX_SAMP_0_WRAP_S(wrap(c->s)) |
            A8XX_TEX_SAMP_0_WRAP_T(wrap(c->t)) |
            A8XX_TEX_SAMP_0_WRAP_R(wrap(c->r)) |
            A8XX_TEX_SAMP_0_LOD_BIAS(c->bias) |
            A8XX_TEX_SAMP_0_ANISO((enum a6xx_tex_aniso)aniso);
        uint32_t d1 =
            A8XX_TEX_SAMP_1_MAX_LOD(max_lod) |
            A8XX_TEX_SAMP_1_MIN_LOD(min_lod) |
            COND(c->compare_en, A8XX_TEX_SAMP_1_COMPARE_FUNC((enum adreno_compare_func)c->compare_func)) |
            COND(c->unnorm, A8XX_TEX_SAMP_1_UNNORM_COORDS);
        if (c->chroma_linear) d1 |= A8XX_TEX_SAMP_1_CHROMA_LINEAR;
        uint32_t d2 =
            A8XX_TEX_SAMP_2_BCOLOR(0u) |
            A8XX_TEX_SAMP_2_FASTBORDERCOLOR(fast_border_color) |
            A8XX_TEX_SAMP_2_FASTBORDERCOLOREN;
        printf("samp %s: %08x %08x %08x 00000000\n", c->name, d0, d1, d2);
    }
    return 0;
}
