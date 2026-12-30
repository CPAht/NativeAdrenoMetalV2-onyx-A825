// SPDX-License-Identifier: BSD-2-Clause-Patent
// Adreno 825 (0x44030000 / FD825) GMEM tile + VSC binning planner.
// Port of pinned Mesa 85fda3b36405:
//   src/freedreno/vulkan/tu_pass.cc  tu_gmem_alloc / tu_render_pass_gmem_config
//   src/freedreno/vulkan/tu_util.cc  tu_tiling_config_update_tile_layout,
//       is_hw_binning_possible, tu_tiling_config_divide_tile,
//       tu_tiling_config_update_pipe_layout, tu_tiling_config_update_pipes,
//       tu_tiling_config_update_binning, tu_framebuffer_init_tiling_config,
//       tu_framebuffer_get_tiling_config
// Device constants are the FD825 values in pm4_a825_hw.h / gmem_a825.h, sourced from
// Mesa freedreno_devices.py:1396-1428 + fd6_gmem_cache.h (evidence gmem_probe).
// Golden: evidence/T2-a8xx-descriptors/gmem-planner-golden.txt (33 cases, gmem_oracle.cpp).
//
// Deliberate domain restrictions (documented in gmem_a825.h):
//   - has_fdm = 0 (no Vulkan fragment density map in Native Metal)
//   - max_tile_{w,h}_constraint = ~0
//   - divisor levels computed per layout independently

#include "pm4_a825/gmem_a825.h"

#include "pm4_a825/fail_site.hpp"
#include "pm4_a825/mesa_a825_regs.hpp"

#include <algorithm>
#include <cstdlib>
#include <cstring>

namespace {

constexpr uint32_t kLayoutCount = 2u;
constexpr uint32_t kDivisorMax = 6u;
constexpr uint32_t kMaxAtt = 8u;
constexpr uint32_t kMaxPipes = 32u;

inline uint32_t align_pot(uint32_t v, uint32_t a) { return (v + (a - 1u)) & ~(a - 1u); }
/* Mesa util_align_npot() operates on size_t (64-bit on host). */
inline uint64_t align_npot64(uint64_t v, uint64_t a) { return (v + a - 1u) / a * a; }
inline uint32_t round_down_pot(uint32_t v, uint32_t a) { return v & ~(a - 1u); }
inline uint32_t round_down_npot(uint32_t v, uint32_t a) { return v - (v % a); }
inline uint32_t div_round_up(uint32_t n, uint32_t d) { return (n + d - 1u) / d; }
inline uint32_t max2(uint32_t a, uint32_t b) { return a > b ? a : b; }
inline uint32_t min2(uint32_t a, uint32_t b) { return a < b ? a : b; }
inline uint32_t min3(uint32_t a, uint32_t b, uint32_t c) { return min2(min2(a, b), c); }

/* Mesa tu_pass.cc:724-730 struct tu_gmem_alloc. */
struct GmemAlloc {
    uint32_t gmem_offset;
    uint32_t cpp;
    uint32_t first_subpass;
    uint32_t last_subpass;
};

/* Mesa tu_pass.cc:732-758 tu_gmem_alloc. */
GmemAlloc *plan_gmem_alloc(GmemAlloc *allocs, uint32_t *num_allocs, uint32_t cpp,
                           uint32_t first_subpass, uint32_t last_subpass) {
    GmemAlloc *alloc = nullptr;
    for (uint32_t i = 0; i < *num_allocs; ++i) {
        if (!(allocs[i].first_subpass > last_subpass || allocs[i].last_subpass < first_subpass)) {
            continue;
        }
        if (allocs[i].cpp == cpp) {
            alloc = &allocs[i];
            break;
        }
        if (allocs[i].cpp > cpp && (!alloc || alloc->cpp > allocs[i].cpp)) {
            alloc = &allocs[i];
        }
    }
    if (alloc) {
        alloc->first_subpass = std::min(alloc->first_subpass, first_subpass);
        alloc->last_subpass = std::max(alloc->last_subpass, last_subpass);
    } else {
        alloc = &allocs[(*num_allocs)++];
        alloc->cpp = cpp;
        alloc->first_subpass = first_subpass;
        alloc->last_subpass = last_subpass;
    }
    return alloc;
}

/* Mesa tu_pass.cc:772-899 tu_render_pass_gmem_config (FD825, 2 layouts). */
void compute_gmem_config(const NmA825GmemPlanParams &params, NmA825GmemPlan &plan) {
    for (uint32_t layout = 0; layout < kLayoutCount; ++layout) {
        uint32_t block_align_shift = 3u;
        uint32_t tile_align_w = NM_A825_TILE_ALIGN_W;
        const uint32_t gmem_align =
            (1u << block_align_shift) * tile_align_w * NM_A825_TILE_ALIGN_H;

        GmemAlloc allocs[2u * kMaxAtt];
        std::memset(allocs, 0, sizeof(allocs));
        uint32_t num_allocs = 0u;
        GmemAlloc *att_alloc[2u * kMaxAtt];
        std::memset(att_alloc, 0, sizeof(att_alloc));

        for (uint32_t i = 0; i < params.attachment_count; ++i) {
            const NmA825GmemAttachment &att = params.attachments[i];
            bool cpp1 = (att.cpp == 1u);
            if (!att.in_gmem) {
                continue;
            }
            att_alloc[i * 2u] = plan_gmem_alloc(allocs, &num_allocs, att.cpp,
                                                att.first_subpass, att.last_subpass);
            if (att.is_d32s8) {
                cpp1 = (att.samples == 1u);
                att_alloc[i * 2u + 1u] = plan_gmem_alloc(allocs, &num_allocs, att.samples,
                                                         att.first_subpass, att.last_subpass);
            }
            /* FD825 tile_align_w is 64 (already a multiple of 64), so this widening branch
             * is unreachable on A825; kept verbatim for Mesa fidelity. */
            if (cpp1 && (tile_align_w % 64u) != 0u) {
                tile_align_w *= 2u;
                block_align_shift -= 1u;
            }
        }

        uint32_t cpp_total = 0u;
        uint32_t min_cpp = UINT32_MAX;
        for (uint32_t i = 0; i < num_allocs; ++i) {
            cpp_total += allocs[i].cpp;
            min_cpp = min2(min_cpp, allocs[i].cpp);
        }

        plan.tile_align_w = tile_align_w;
        plan.min_cpp = min_cpp;

        if (cpp_total == 0u) {
            /* Mesa: any non-zero value so tiling config works with no gmem attachments. */
            for (uint32_t l = 0; l < kLayoutCount; ++l) {
                plan.gmem_pixels[l] = 1024u * 1024u;
            }
            return;
        }

        const uint32_t gmem_size = layout == NM_A825_GMEM_LAYOUT_FULL
                                       ? NM_A825_GMEM_USABLE_BYTES
                                       : NM_A825_GMEM_COLOR_CCU_OFFSET;
        uint32_t gmem_blocks = gmem_size / gmem_align;
        uint32_t offset = 0u;
        uint32_t pixels = ~0u;
        bool layout_impossible = false;
        uint32_t i = 0;
        for (; i < num_allocs; ++i) {
            GmemAlloc &alloc = allocs[i];
            const uint32_t align = max2(1u, alloc.cpp >> block_align_shift);
            const uint32_t nblocks =
                max2((gmem_blocks * alloc.cpp / cpp_total) & ~(align - 1u), align);
            if (nblocks > gmem_blocks) {
                layout_impossible = true;
                break;
            }
            gmem_blocks -= nblocks;
            cpp_total -= alloc.cpp;
            alloc.gmem_offset = offset;
            offset += nblocks * gmem_align;
            pixels = min2(pixels, nblocks * gmem_align / alloc.cpp);
        }
        if (layout_impossible) {
            plan.gmem_pixels[layout] = 0u;
            plan.gmem_bytes_used[layout] = 0u;
            continue;
        }
        plan.gmem_pixels[layout] = pixels;
        plan.gmem_bytes_used[layout] = offset;
        for (i = 0; i < params.attachment_count; ++i) {
            const NmA825GmemAttachment &att = params.attachments[i];
            if (!att.in_gmem) {
                continue;
            }
            plan.attachment_gmem_offset[i][layout] =
                static_cast<int32_t>(att_alloc[i * 2u]->gmem_offset);
            if (att.is_d32s8) {
                plan.attachment_stencil_gmem_offset[i][layout] =
                    static_cast<int32_t>(att_alloc[i * 2u + 1u]->gmem_offset);
            }
        }
    }
}

/* Mesa tu_util.cc:228-355 tu_tiling_config_update_tile_layout (has_fdm = 0). */
void update_tile_layout(const NmA825GmemPlanParams &params, const NmA825GmemPlan &plan,
                        uint32_t layout, NmA825GmemTiling &tiling) {
    const uint32_t tile_align_w = plan.tile_align_w;
    uint32_t tile_align_h = plan.tile_align_h;

    std::memset(&tiling, 0, sizeof(tiling));
    tiling.tile_w = ~0u;
    tiling.tile_h = ~0u;
    tiling.possible = 0u;
    tiling.tile_count_w = 1u;
    tiling.tile_count_h = 1u;

    const uint32_t layers = params.layers;

    const uint32_t gmem_align_log2 = 12u;
    const uint32_t gmem_align = 1u << gmem_align_log2;
    uint32_t min_layer_stride = tile_align_h * tile_align_w * plan.min_cpp;
    if (layers > 1u && align_npot64(min_layer_stride, gmem_align) != (uint64_t)min_layer_stride) {
        tile_align_h <<= gmem_align_log2 - (uint32_t)(__builtin_ffs((int)min_layer_stride) - 1);
        min_layer_stride = tile_align_h * tile_align_w * plan.min_cpp;
        (void)min_layer_stride;
    }

    if (!plan.gmem_pixels[layout]) {
        return;
    }

    uint32_t best_tile_count = ~0u;
    uint32_t tile_count_w = 0u, tile_count_h = 0u;
    uint32_t tile_size_w = 0u, tile_size_h = 0u;
    const uint32_t max_tile_width =
        min3(NM_A825_TILE_MAX_W, (uint32_t)align_npot64(params.width, tile_align_w), ~0u);
    const uint32_t max_tile_height =
        min3(NM_A825_TILE_MAX_H, align_pot(params.height, tile_align_h), ~0u);
    for (tile_size_w = tile_align_w; tile_size_w <= max_tile_width; tile_size_w += tile_align_w) {
        tile_size_h = plan.gmem_pixels[layout] / (tile_size_w * layers);
        tile_size_h = min2(tile_size_h, max_tile_height);
        tile_size_h = round_down_pot(tile_size_h, tile_align_h);
        if (!tile_size_h) {
            continue;
        }

        tile_count_w = div_round_up(params.width, tile_size_w);
        tile_count_h = div_round_up(params.height, tile_size_h);

        tile_size_h = align_pot(div_round_up(params.height, tile_count_h), tile_align_h);

        const uint32_t total_tiles = tile_count_w * tile_count_h;
        if (total_tiles < best_tile_count ||
            (total_tiles == best_tile_count &&
             std::abs((int)(tile_size_w - tile_size_h)) <
                 std::abs((int)(tiling.tile_w - tiling.tile_h)))) {
            tiling.possible = 1u;
            tiling.tile_w = tile_size_w;
            tiling.tile_h = tile_size_h;
            tiling.tile_count_w = tile_count_w;
            tiling.tile_count_h = tile_count_h;
            best_tile_count = total_tiles;
        }
    }
}

/* Mesa tu_util.cc:358-367 is_hw_binning_possible. */
inline bool is_hw_binning_possible(const NmA825GmemTiling &vsc) {
    return (vsc.pipe0_w * vsc.pipe0_h) <= 32u;
}

/* Mesa tu_util.cc:369-412 tu_tiling_config_divide_tile. */
void divide_tile(const NmA825GmemPlanParams &params, uint32_t tile_align_w,
                 uint32_t tile_align_h, const NmA825GmemTiling &base, NmA825GmemTiling &out,
                 uint32_t divisor) {
    out = base;
    if (divisor == 1u || !base.possible || base.tile_w == ~0u) {
        return;
    }

    uint32_t new_tile_width = base.tile_w / divisor;
    uint32_t new_tile_height = base.tile_h / divisor;

    if (new_tile_width < tile_align_w) {
        new_tile_width = tile_align_w;
    } else {
        new_tile_width = round_down_npot(new_tile_width, tile_align_w);
    }

    if (new_tile_height < tile_align_h) {
        new_tile_height = tile_align_h;
    } else {
        new_tile_height = round_down_npot(new_tile_height, tile_align_h);
    }

    out.tile_w = new_tile_width;
    out.tile_h = new_tile_height;
    out.tile_count_w = div_round_up(params.width, new_tile_width);
    out.tile_count_h = div_round_up(params.height, new_tile_height);
}

/* Mesa tu_util.cc:414-461 tu_tiling_config_update_pipe_layout (fdm = false). */
void update_pipe_layout(NmA825GmemTiling &vsc) {
    const uint32_t max_pipe_count = NM_A825_NUM_VSC_PIPES;

    vsc.pipe0_w = 1u;
    vsc.pipe0_h = 1u;
    vsc.pipe_count_w = vsc.tile_count_w;
    vsc.pipe_count_h = vsc.tile_count_h;

    while (vsc.pipe_count_w * vsc.pipe_count_h > max_pipe_count) {
        if (vsc.pipe0_w < vsc.pipe0_h) {
            vsc.pipe0_w += 1u;
            vsc.pipe_count_w = div_round_up(vsc.tile_count_w, vsc.pipe0_w);
        } else {
            vsc.pipe0_h += 1u;
            vsc.pipe_count_h = div_round_up(vsc.tile_count_h, vsc.pipe0_h);
        }
    }

    vsc.used_pipes = vsc.pipe_count_w * vsc.pipe_count_h;
    vsc.binning_possible = is_hw_binning_possible(vsc) ? 1u : 0u;
}

/* Mesa tu_util.cc:463-504 tu_tiling_config_update_pipes. */
void update_pipes(NmA825GmemTiling &vsc) {
    const uint32_t max_pipe_count = NM_A825_NUM_VSC_PIPES;
    const uint32_t used_pipe_count = vsc.pipe_count_w * vsc.pipe_count_h;
    const uint32_t last_pipe_w = (vsc.tile_count_w - 1u) % vsc.pipe0_w + 1u;
    const uint32_t last_pipe_h = (vsc.tile_count_h - 1u) % vsc.pipe0_h + 1u;

    if (!vsc.binning_possible) {
        return;
    }
    if (used_pipe_count > max_pipe_count || max_pipe_count > kMaxPipes) {
        return;
    }

    for (uint32_t y = 0; y < vsc.pipe_count_h; ++y) {
        for (uint32_t x = 0; x < vsc.pipe_count_w; ++x) {
            const uint32_t pipe_x = vsc.pipe0_w * x;
            const uint32_t pipe_y = vsc.pipe0_h * y;
            const uint32_t pipe_w = (x == vsc.pipe_count_w - 1u) ? last_pipe_w : vsc.pipe0_w;
            const uint32_t pipe_h = (y == vsc.pipe_count_h - 1u) ? last_pipe_h : vsc.pipe0_h;
            const uint32_t n = vsc.pipe_count_w * y + x;

            vsc.pipe_config[n] = A6XX_VSC_PIPE_CONFIG_REG_X(pipe_x) |
                                 A6XX_VSC_PIPE_CONFIG_REG_Y(pipe_y) |
                                 A6XX_VSC_PIPE_CONFIG_REG_W(pipe_w) |
                                 A6XX_VSC_PIPE_CONFIG_REG_H(pipe_h);
            vsc.pipe_sizes[n] = CP_SET_BIN_DATA5_0_VSC_SIZE(pipe_w * pipe_h);
        }
    }

    std::memset(vsc.pipe_config + used_pipe_count, 0,
                sizeof(uint32_t) * (max_pipe_count - used_pipe_count));
}

/* Mesa tu_util.cc:506-516 tu_tiling_config_update_binning. */
void update_binning(NmA825GmemTiling &vsc) {
    vsc.binning_useful = (vsc.tile_count_w * vsc.tile_count_h) > 2u ? 1u : 0u;
}

/* Mesa tu_util.cc:517-545 tu_framebuffer_init_tiling_config. */
void init_tiling(const NmA825GmemPlanParams &params, NmA825GmemPlan &plan) {
    for (uint32_t layout = 0; layout < kLayoutCount; ++layout) {
        NmA825GmemTiling &tiling = plan.tiling[layout][0];
        update_tile_layout(params, plan, layout, tiling);
        if (!tiling.possible) {
            continue;
        }
        update_pipe_layout(tiling);
        update_pipes(tiling);
        update_binning(tiling);
    }
}

/* Mesa tu_util.cc:549-590 tu_framebuffer_get_tiling_config, evaluated for divisors 2..6
 * per layout (each level is divided from the level-1 base tiling and reverts to the
 * previous level when the layout becomes impossible, HW binning breaks, or >100 tiles). */
void ensure_divisors(const NmA825GmemPlanParams &params, NmA825GmemPlan &plan, uint32_t layout,
                     uint32_t divisor) {
    const NmA825GmemTiling &base = plan.tiling[layout][0];
    for (uint32_t d = 2u; d <= divisor; ++d) {
        NmA825GmemTiling &tiling = plan.tiling[layout][d - 1u];
        divide_tile(params, plan.tile_align_w, plan.tile_align_h, base, tiling, d);
        if (tiling.possible) {
            update_pipe_layout(tiling);
            update_pipes(tiling);
            update_binning(tiling);
        }
        if (!tiling.possible || (tiling.binning_useful && !tiling.binning_possible) ||
            (tiling.tile_count_w * tiling.tile_count_h > 100u)) {
            tiling = plan.tiling[layout][d - 2u];
        }
    }
}

bool valid_samples(uint32_t samples) {
    return samples == 1u || samples == 2u || samples == 4u || samples == 8u;
}

} // namespace

extern "C" NmEmitStatus nm_a825_plan_gmem(const NmA825GmemPlanParams *params,
                                          NmA825GmemPlan *out_plan) {
    if (params == nullptr || out_plan == nullptr) {
        return NM_A825_EMIT_FAIL(NM_EMIT_ERR_INVALID_ARGUMENT);
    }
    if (params->width == 0u || params->height == 0u || params->width > NM_A825_TILE_MAX_W ||
        params->height > NM_A825_TILE_MAX_H) {
        return NM_A825_EMIT_FAIL(NM_EMIT_ERR_INVALID_ARGUMENT);
    }
    if (params->layers == 0u || params->layers > 2048u) {
        return NM_A825_EMIT_FAIL(NM_EMIT_ERR_INVALID_ARGUMENT);
    }
    if (params->attachment_count == 0u ||
        params->attachment_count > NM_A825_GMEM_MAX_ATTACHMENTS) {
        return NM_A825_EMIT_FAIL(NM_EMIT_ERR_INVALID_ARGUMENT);
    }
    for (uint32_t i = 0; i < params->attachment_count; ++i) {
        const NmA825GmemAttachment &att = params->attachments[i];
        if (!att.in_gmem) {
            continue; /* Mesa ignores sysmem attachments in the GMEM budget. */
        }
        if (att.cpp == 0u) {
            return NM_A825_EMIT_FAIL(NM_EMIT_ERR_INVALID_ARGUMENT);
        }
        if (att.cpp > 256u) {
            return NM_A825_EMIT_FAIL(NM_EMIT_ERR_UNSUPPORTED_FEATURE);
        }
        if (!valid_samples(att.samples)) {
            return NM_A825_EMIT_FAIL(NM_EMIT_ERR_UNSUPPORTED_FEATURE);
        }
    }

    std::memset(out_plan, 0, sizeof(*out_plan));
    out_plan->tile_align_h = NM_A825_TILE_ALIGN_H;
    out_plan->gmem_align = 8u * NM_A825_TILE_ALIGN_W * NM_A825_TILE_ALIGN_H;
    out_plan->gmem_align_w = NM_A825_GMEM_ALIGN_W;
    out_plan->gmem_align_h = NM_A825_GMEM_ALIGN_H;
    for (uint32_t i = 0; i < kMaxAtt; ++i) {
        for (uint32_t l = 0; l < kLayoutCount; ++l) {
            out_plan->attachment_gmem_offset[i][l] = -1;
            out_plan->attachment_stencil_gmem_offset[i][l] = -1;
        }
    }

    compute_gmem_config(*params, *out_plan);
    out_plan->gmem_align = 8u * out_plan->tile_align_w * out_plan->tile_align_h;
    init_tiling(*params, *out_plan);
    for (uint32_t layout = 0; layout < kLayoutCount; ++layout) {
        ensure_divisors(*params, *out_plan, layout, kDivisorMax);
    }
    return NM_EMIT_OK;
}

extern "C" const NmA825GmemTiling *nm_a825_gmem_tiling_for_divisor(const NmA825GmemPlan *plan,
                                                                   uint32_t layout,
                                                                   uint32_t divisor) {
    if (plan == nullptr || layout >= NM_A825_GMEM_LAYOUT_COUNT || divisor == 0u ||
        divisor > NM_A825_GMEM_DIVISOR_MAX) {
        return nullptr;
    }
    return &plan->tiling[layout][divisor - 1u];
}

extern "C" uint32_t nm_a825_gmem_layout_budget_bytes(uint32_t layout) {
    if (layout == NM_A825_GMEM_LAYOUT_FULL) {
        return NM_A825_GMEM_USABLE_BYTES;
    }
    if (layout == NM_A825_GMEM_LAYOUT_AVOID_CCU) {
        return NM_A825_GMEM_COLOR_CCU_OFFSET;
    }
    return 0u;
}
