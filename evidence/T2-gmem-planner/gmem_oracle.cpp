// Host oracle for the FD825 (Adreno 825, 0x44030000) GMEM binning / tile-plan.
//
// This file is a line-by-line transcription of Mesa 85fda3b36405:
//   src/freedreno/vulkan/tu_pass.cc:732-899  (tu_gmem_alloc, tu_render_pass_gmem_config)
//   src/freedreno/vulkan/tu_util.cc:228-355  (tu_tiling_config_update_tile_layout)
//   src/freedreno/vulkan/tu_util.cc:358-367  (is_hw_binning_possible)
//   src/freedreno/vulkan/tu_util.cc:369-412  (tu_tiling_config_divide_tile)
//   src/freedreno/vulkan/tu_util.cc:414-461  (tu_tiling_config_update_pipe_layout)
//   src/freedreno/vulkan/tu_util.cc:463-504  (tu_tiling_config_update_pipes)
//   src/freedreno/vulkan/tu_util.cc:506-516  (tu_tiling_config_update_binning)
//   src/freedreno/vulkan/tu_util.cc:517-600  (tu_framebuffer_init_tiling_config /
//                                             tu_framebuffer_get_tiling_config)
// FDM branches are constant-folded out (has_fdm = 0); max_tile_{w,h}_constraint = ~0.
// Device constants (tile_align/tile_max/num_vsc_pipes/gmem_align/usable_gmem/color_ccu_offset)
// come from the linked Mesa fd_dev_info_raw(0x44030000) + fd6_calc_gmem_cache_offsets, NOT
// hardcoded here. The register packers (A6XX_VSC_PIPE_CONFIG_REG_*, CP_SET_BIN_DATA5_0_VSC_SIZE)
// are the generated Mesa headers.
//
// Per-layout divisor levels are evaluated independently (Mesa's fb->initd_divisor is a
// cross-layout lazy-init bookkeeping field; the per-level computation itself is per layout).
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <cstdlib>
#include <algorithm>

static inline uint32_t fui(float f) { uint32_t u; std::memcpy(&u, &f, sizeof(u)); return u; }

#include "common/freedreno_dev_info.h"
#include "common/fd6_gmem_cache.h"
#include "adreno_common.xml.h"
#include "adreno_pm4.xml.h"
#include "a6xx_enums.xml.h"
#include "a7xx_enums.xml.h"
#include "a6xx.xml.h"

static inline uint32_t align_pot(uint32_t v, uint32_t a) { return (v + (a - 1u)) & ~(a - 1u); }
/* Mesa util_align_npot() operates on size_t (64-bit on host). */
static inline uint64_t align_npot64(uint64_t v, uint64_t a) { return (v + a - 1u) / a * a; }
static inline uint32_t round_down_pot(uint32_t v, uint32_t a) { return v & ~(a - 1u); }
static inline uint32_t round_down_npot(uint32_t v, uint32_t a) { return v - (v % a); }
static inline uint32_t div_round_up(uint32_t n, uint32_t d) { return (n + d - 1u) / d; }
static inline uint32_t max2(uint32_t a, uint32_t b) { return a > b ? a : b; }
static inline uint32_t min2(uint32_t a, uint32_t b) { return a < b ? a : b; }
static inline uint32_t min3(uint32_t a, uint32_t b, uint32_t c) { return min2(min2(a, b), c); }

enum { LAYOUT_FULL = 0, LAYOUT_AVOID_CCU = 1, LAYOUT_COUNT = 2 };
enum { DIVISOR_MAX = 6 };
enum { MAX_ATT = 8 };

struct GmemAlloc {
   uint32_t gmem_offset;
   uint32_t cpp;
   uint32_t first_subpass;
   uint32_t last_subpass;
};

struct Attachment {
   uint32_t cpp;
   uint32_t samples;
   bool gmem;
   bool d32s8;
   uint32_t first_subpass;
   uint32_t last_subpass;
   int32_t gmem_offset[LAYOUT_COUNT];
   int32_t gmem_offset_stencil[LAYOUT_COUNT];
};

struct RenderPass {
   uint32_t attachment_count;
   Attachment attachments[MAX_ATT];
   uint32_t gmem_pixels[LAYOUT_COUNT];
   uint32_t gmem_bytes_used[LAYOUT_COUNT];
   uint32_t tile_align_w;
   uint32_t min_cpp;
};

struct VscConfig {
   uint32_t tile_count_w, tile_count_h;
   uint32_t pipe0_w, pipe0_h;
   uint32_t pipe_count_w, pipe_count_h;
   bool binning_possible;
   bool binning_useful;
   uint32_t pipe_config[32];
   uint32_t pipe_sizes[32];
};

struct TilingConfig {
   uint32_t tile0_w, tile0_h;
   bool possible;
   VscConfig vsc;
};

struct Framebuffer {
   uint32_t width, height, layers;
   TilingConfig tiling[LAYOUT_COUNT][DIVISOR_MAX];
   uint32_t initd_divisor[LAYOUT_COUNT];
};

/* ---- tu_pass.cc:732-758 tu_gmem_alloc ---- */
static GmemAlloc *tu_gmem_alloc(GmemAlloc *allocs, uint32_t *num_allocs, uint32_t cpp,
                                uint32_t first_subpass, uint32_t last_subpass) {
   GmemAlloc *alloc = nullptr;
   for (uint32_t i = 0; i < *num_allocs; i++) {
      if (!(allocs[i].first_subpass > last_subpass || allocs[i].last_subpass < first_subpass))
         continue;
      if (allocs[i].cpp == cpp) {
         alloc = &allocs[i];
         break;
      }
      if (allocs[i].cpp > cpp && (!alloc || alloc->cpp > allocs[i].cpp))
         alloc = &allocs[i];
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

/* ---- tu_pass.cc:772-899 tu_render_pass_gmem_config ---- */
static void tu_render_pass_gmem_config(RenderPass &pass, const struct fd_dev_info *info,
                                       uint32_t usable_gmem_size_gmem,
                                       const struct fd6_gmem_config &config_gmem) {
   if (pass.attachment_count == 0)
      return;

   for (uint32_t layout = 0; layout < LAYOUT_COUNT; layout++) {
      uint32_t block_align_shift = 3;
      uint32_t tile_align_w = info->tile_align_w;
      uint32_t gmem_align = (1u << block_align_shift) * tile_align_w * info->tile_align_h;

      struct GmemAlloc gmem_alloc[2 * MAX_ATT];
      memset(gmem_alloc, 0, sizeof(gmem_alloc));
      uint32_t num_gmem_alloc = 0;
      GmemAlloc *att_gmem_alloc[2 * MAX_ATT];
      memset(att_gmem_alloc, 0, sizeof(att_gmem_alloc));

      for (uint32_t i = 0; i < pass.attachment_count; i++) {
         Attachment &att = pass.attachments[i];
         bool cpp1 = (att.cpp == 1);
         if (att.gmem) {
            att_gmem_alloc[i * 2] = tu_gmem_alloc(gmem_alloc, &num_gmem_alloc, att.cpp,
                                                  att.first_subpass, att.last_subpass);
            if (att.d32s8) {
               cpp1 = (att.samples == 1);
               att_gmem_alloc[i * 2 + 1] = tu_gmem_alloc(gmem_alloc, &num_gmem_alloc, att.samples,
                                                         att.first_subpass, att.last_subpass);
            }
            if (cpp1 && tile_align_w % 64 != 0) {
               tile_align_w *= 2;
               block_align_shift -= 1;
            }
         }
      }

      uint32_t cpp_total = 0;
      uint32_t min_cpp = UINT32_MAX;
      for (uint32_t i = 0; i < num_gmem_alloc; i++) {
         cpp_total += gmem_alloc[i].cpp;
         min_cpp = min2(min_cpp, gmem_alloc[i].cpp);
      }

      pass.tile_align_w = tile_align_w;
      pass.min_cpp = min_cpp;

      if (cpp_total == 0) {
         for (uint32_t i = 0; i < LAYOUT_COUNT; i++)
            pass.gmem_pixels[i] = 1024 * 1024;
         return;
      }

      uint32_t gmem_size = layout == LAYOUT_FULL ? usable_gmem_size_gmem
                                                 : config_gmem.color_ccu_offset;
      uint32_t gmem_blocks = gmem_size / gmem_align;
      uint32_t offset = 0, pixels = ~0u, i;
      bool layout_impossible = false;
      for (i = 0; i < num_gmem_alloc; i++) {
         GmemAlloc &alloc = gmem_alloc[i];
         uint32_t align = max2(1, alloc.cpp >> block_align_shift);
         uint32_t nblocks = max2((gmem_blocks * alloc.cpp / cpp_total) & ~(align - 1), align);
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
         pass.gmem_pixels[layout] = 0;
         continue;
      }
      pass.gmem_pixels[layout] = pixels;
      pass.gmem_bytes_used[layout] = offset; /* derived: final allocation cursor */
      for (i = 0; i < pass.attachment_count; i++) {
         Attachment &att = pass.attachments[i];
         if (!att.gmem)
            continue;
         att.gmem_offset[layout] = att_gmem_alloc[2 * i]->gmem_offset;
         if (att.d32s8)
            att.gmem_offset_stencil[layout] = att_gmem_alloc[2 * i + 1]->gmem_offset;
      }
   }
}

/* ---- tu_util.cc:228-355 tu_tiling_config_update_tile_layout (has_fdm = 0) ---- */
static void tu_tiling_config_update_tile_layout(Framebuffer &fb, const struct fd_dev_info *info,
                                                const RenderPass &pass, uint32_t gmem_layout) {
   const uint32_t tile_align_w = pass.tile_align_w;
   uint32_t tile_align_h = info->tile_align_h;
   TilingConfig &tiling = fb.tiling[gmem_layout][0];

   memset(&tiling, 0, sizeof(tiling));
   tiling.tile0_w = ~0u;
   tiling.tile0_h = ~0u;
   tiling.possible = false;
   tiling.vsc.tile_count_w = 1;
   tiling.vsc.tile_count_h = 1;

   uint32_t layers = fb.layers;

   const uint32_t gmem_align_log2 = 12;
   const uint32_t gmem_align = 1u << gmem_align_log2;
   uint32_t min_layer_stride = tile_align_h * tile_align_w * pass.min_cpp;
   if (layers > 1 && align_npot64(min_layer_stride, gmem_align) != (uint64_t)min_layer_stride) {
      tile_align_h <<= gmem_align_log2 - (__builtin_ffs((int)min_layer_stride) - 1);
      min_layer_stride = tile_align_h * tile_align_w * pass.min_cpp;
      if ((min_layer_stride & (gmem_align - 1u)) != 0) {
         std::fprintf(stderr, "oracle: layer stride alignment assertion failed\n");
         std::exit(2);
      }
   }

   if (!pass.gmem_pixels[gmem_layout])
      return;

   uint32_t best_tile_count = ~0u;
   uint32_t tile_count_w = 0, tile_count_h = 0;
   uint32_t tile_size_w = 0, tile_size_h = 0;
   const uint32_t max_tile_width = min3(info->tile_max_w, (uint32_t)align_npot64(fb.width, tile_align_w), ~0u);
   const uint32_t max_tile_height = min3(info->tile_max_h, align_pot(fb.height, tile_align_h), ~0u);
   for (tile_size_w = tile_align_w; tile_size_w <= max_tile_width; tile_size_w += tile_align_w) {
      tile_size_h = pass.gmem_pixels[gmem_layout] / (tile_size_w * layers);
      tile_size_h = min2(tile_size_h, max_tile_height);
      tile_size_h = round_down_pot(tile_size_h, tile_align_h);
      if (!tile_size_h)
         continue;

      uint32_t fdm_penalty = 0; /* has_fdm == false */

      tile_count_w = div_round_up(fb.width, tile_size_w);
      tile_count_h = div_round_up(fb.height, tile_size_h);

      tile_size_h = align_pot(div_round_up(fb.height, tile_count_h), tile_align_h);

      uint32_t total_tiles = tile_count_w * tile_count_h + fdm_penalty;
      if (total_tiles < best_tile_count ||
          (total_tiles == best_tile_count &&
           std::abs((int)(tile_size_w - tile_size_h)) <
               std::abs((int)(tiling.tile0_w - tiling.tile0_h)))) {
         tiling.possible = true;
         tiling.tile0_w = tile_size_w;
         tiling.tile0_h = tile_size_h;
         tiling.vsc.tile_count_w = tile_count_w;
         tiling.vsc.tile_count_h = tile_count_h;
         best_tile_count = total_tiles;
      }
   }
}

/* ---- tu_util.cc:358-367 is_hw_binning_possible ---- */
static bool is_hw_binning_possible(const VscConfig &vsc) {
   uint32_t tiles_per_pipe = vsc.pipe0_w * vsc.pipe0_h;
   return tiles_per_pipe <= 32;
}

/* ---- tu_util.cc:369-412 tu_tiling_config_divide_tile ---- */
static void tu_tiling_config_divide_tile(const struct fd_dev_info *info, const RenderPass &pass,
                                         const Framebuffer &fb, const TilingConfig &tiling,
                                         TilingConfig &new_tiling, uint32_t divisor) {
   new_tiling = tiling;
   if (divisor == 1 || !tiling.possible || tiling.tile0_w == ~0u)
      return;

   const uint32_t tile_align_w = pass.tile_align_w;
   const uint32_t tile_align_h = info->tile_align_h;

   uint32_t new_tile_width = tiling.tile0_w / divisor;
   uint32_t new_tile_height = tiling.tile0_h / divisor;

   if (new_tile_width < tile_align_w)
      new_tile_width = tile_align_w;
   else
      new_tile_width = round_down_npot(new_tile_width, tile_align_w);

   if (new_tile_height < tile_align_h)
      new_tile_height = tile_align_h;
   else
      new_tile_height = round_down_npot(new_tile_height, tile_align_h);

   new_tiling.tile0_w = new_tile_width;
   new_tiling.tile0_h = new_tile_height;
   new_tiling.vsc.tile_count_w = div_round_up(fb.width, new_tile_width);
   new_tiling.vsc.tile_count_h = div_round_up(fb.height, new_tile_height);
}

/* ---- tu_util.cc:414-461 tu_tiling_config_update_pipe_layout (fdm = false) ---- */
static void tu_tiling_config_update_pipe_layout(VscConfig &vsc, const struct fd_dev_info *info) {
   const uint32_t max_pipe_count = info->num_vsc_pipes;

   vsc.pipe0_w = 1;
   vsc.pipe0_h = 1;
   vsc.pipe_count_w = vsc.tile_count_w;
   vsc.pipe_count_h = vsc.tile_count_h;

   while (vsc.pipe_count_w * vsc.pipe_count_h > max_pipe_count) {
      if (vsc.pipe0_w < vsc.pipe0_h) {
         vsc.pipe0_w += 1;
         vsc.pipe_count_w = div_round_up(vsc.tile_count_w, vsc.pipe0_w);
      } else {
         vsc.pipe0_h += 1;
         vsc.pipe_count_h = div_round_up(vsc.tile_count_h, vsc.pipe0_h);
      }
   }

   vsc.binning_possible = is_hw_binning_possible(vsc);
}

/* ---- tu_util.cc:463-504 tu_tiling_config_update_pipes ---- */
static void tu_tiling_config_update_pipes(VscConfig &vsc, const struct fd_dev_info *info) {
   const uint32_t max_pipe_count = info->num_vsc_pipes;
   const uint32_t used_pipe_count = vsc.pipe_count_w * vsc.pipe_count_h;
   const uint32_t last_pipe_w = (vsc.tile_count_w - 1) % vsc.pipe0_w + 1;
   const uint32_t last_pipe_h = (vsc.tile_count_h - 1) % vsc.pipe0_h + 1;

   if (!vsc.binning_possible)
      return;

   if (used_pipe_count > max_pipe_count || max_pipe_count > 32) {
      std::fprintf(stderr, "oracle: pipe count assertion failed\n");
      std::exit(2);
   }

   for (uint32_t y = 0; y < vsc.pipe_count_h; y++) {
      for (uint32_t x = 0; x < vsc.pipe_count_w; x++) {
         const uint32_t pipe_x = vsc.pipe0_w * x;
         const uint32_t pipe_y = vsc.pipe0_h * y;
         const uint32_t pipe_w = (x == vsc.pipe_count_w - 1) ? last_pipe_w : vsc.pipe0_w;
         const uint32_t pipe_h = (y == vsc.pipe_count_h - 1) ? last_pipe_h : vsc.pipe0_h;
         const uint32_t n = vsc.pipe_count_w * y + x;

         vsc.pipe_config[n] = A6XX_VSC_PIPE_CONFIG_REG_X(pipe_x) | A6XX_VSC_PIPE_CONFIG_REG_Y(pipe_y) |
                              A6XX_VSC_PIPE_CONFIG_REG_W(pipe_w) | A6XX_VSC_PIPE_CONFIG_REG_H(pipe_h);
         vsc.pipe_sizes[n] = CP_SET_BIN_DATA5_0_VSC_SIZE(pipe_w * pipe_h);
      }
   }

   memset(vsc.pipe_config + used_pipe_count, 0,
          sizeof(uint32_t) * (max_pipe_count - used_pipe_count));
}

/* ---- tu_util.cc:506-516 tu_tiling_config_update_binning ---- */
static void tu_tiling_config_update_binning(VscConfig &vsc) {
   vsc.binning_useful = (vsc.tile_count_w * vsc.tile_count_h) > 2;
}

/* ---- tu_util.cc:517-545 tu_framebuffer_init_tiling_config ---- */
static void tu_framebuffer_init_tiling_config(Framebuffer &fb, const struct fd_dev_info *info,
                                              const RenderPass &pass) {
   for (uint32_t layout = 0; layout < LAYOUT_COUNT; layout++) {
      TilingConfig &tiling = fb.tiling[layout][0];
      tu_tiling_config_update_tile_layout(fb, info, pass, layout);
      if (!tiling.possible)
         continue;
      VscConfig &vsc = tiling.vsc;
      tu_tiling_config_update_pipe_layout(vsc, info);
      tu_tiling_config_update_pipes(vsc, info);
      tu_tiling_config_update_binning(vsc);
   }
   fb.initd_divisor[0] = 1;
   fb.initd_divisor[1] = 1;
}

/* ---- tu_util.cc:549-590 tu_framebuffer_get_tiling_config (per-layout lazy levels) ---- */
static void ensure_tiling_divisor(Framebuffer &fb, const struct fd_dev_info *info,
                                  const RenderPass &pass, uint32_t layout, uint32_t divisor) {
   for (uint32_t d = fb.initd_divisor[layout] + 1; d <= divisor; d++) {
      TilingConfig &tiling = fb.tiling[layout][d - 1];
      const TilingConfig &base_tiling = fb.tiling[layout][0];
      tu_tiling_config_divide_tile(info, pass, fb, base_tiling, tiling, d);
      VscConfig &vsc = tiling.vsc;
      if (tiling.possible) {
         tu_tiling_config_update_pipe_layout(vsc, info);
         tu_tiling_config_update_pipes(vsc, info);
         tu_tiling_config_update_binning(vsc);
      }
      if (!tiling.possible || (vsc.binning_useful && !vsc.binning_possible) ||
          (vsc.tile_count_w * vsc.tile_count_h > 100)) {
         tiling = fb.tiling[layout][d - 2];
      }
      fb.initd_divisor[layout] = d;
   }
}

struct CaseAtt {
   uint32_t cpp, samples, d32s8, gmem, first, last;
};
struct Case {
   const char *name;
   uint32_t w, h, layers;
   uint32_t natt;
   CaseAtt att[MAX_ATT];
};

#define GA(cpp_, s_, d32_, f_, l_) {cpp_, s_, d32_, 1u, f_, l_}
#define GS(cpp_, s_, d32_) {cpp_, s_, d32_, 0u, 0u, 0u}

static const Case kCases[] = {
   {"1280x2772_rgba8", 1280, 2772, 1, 1, {GA(4, 1, 0, 0, 0)}},
   {"1280x2772_rgba8_d32f", 1280, 2772, 1, 2, {GA(4, 1, 0, 0, 0), GA(4, 1, 0, 0, 0)}},
   {"1280x2772_bgra8_d32s8", 1280, 2772, 1, 2, {GA(4, 1, 0, 0, 0), GA(8, 1, 1, 0, 0)}},
   {"1280x2772_bgra8_d32s8_msaa4", 1280, 2772, 1, 2, {GA(16, 4, 0, 0, 0), GA(32, 4, 1, 0, 0)}},
   {"1280x2772_2mrt_4_8", 1280, 2772, 1, 2, {GA(4, 1, 0, 0, 0), GA(8, 1, 0, 0, 0)}},
   {"1280x2772_4mrt", 1280, 2772, 1, 4, {GA(4, 1, 0, 0, 0), GA(4, 1, 0, 0, 0), GA(4, 1, 0, 0, 0), GA(4, 1, 0, 0, 0)}},
   {"1280x2772_8mrt_rgba32f_msaa4", 1280, 2772, 1, 8,
    {GA(64, 4, 0, 0, 0), GA(64, 4, 0, 0, 0), GA(64, 4, 0, 0, 0), GA(64, 4, 0, 0, 0),
     GA(64, 4, 0, 0, 0), GA(64, 4, 0, 0, 0), GA(64, 4, 0, 0, 0), GA(64, 4, 0, 0, 0)}},
   {"1280x2772_msaa4_rgba8", 1280, 2772, 1, 1, {GA(16, 4, 0, 0, 0)}},
   {"1280x2772_msaa4_rgba8_d32f", 1280, 2772, 1, 2, {GA(16, 4, 0, 0, 0), GA(16, 4, 0, 0, 0)}},
   {"1920x1080_rgba8_d32f", 1920, 1080, 1, 2, {GA(4, 1, 0, 0, 0), GA(4, 1, 0, 0, 0)}},
   {"2772x1280_rgba8", 2772, 1280, 1, 1, {GA(4, 1, 0, 0, 0)}},
   {"256x256_rgba8", 256, 256, 1, 1, {GA(4, 1, 0, 0, 0)}},
   {"64x64_rgba8", 64, 64, 1, 1, {GA(4, 1, 0, 0, 0)}},
   {"256x256_r8_cpp1", 256, 256, 1, 1, {GA(1, 1, 0, 0, 0)}},
   {"128x128_r8_layers6", 128, 128, 6, 1, {GA(1, 1, 0, 0, 0)}},
   {"1280x2772_rgba8_layers6", 1280, 2772, 6, 1, {GA(4, 1, 0, 0, 0)}},
   {"1280x2772_rgba16f_d32f", 1280, 2772, 1, 2, {GA(8, 1, 0, 0, 0), GA(4, 1, 0, 0, 0)}},
   {"1280x2772_sysmem_only", 1280, 2772, 1, 1, {GS(4, 1, 0)}},
   {"1280x2772_sysmem_only_layers2", 1280, 2772, 2, 1, {GS(4, 1, 0)}},
   {"512x512_shared_alloc", 512, 512, 1, 2, {GA(4, 1, 0, 0, 0), GA(4, 1, 0, 1, 1)}},
   {"512x512_shared_alloc_8_4", 512, 512, 1, 2, {GA(8, 1, 0, 0, 0), GA(4, 1, 0, 1, 1)}},
   {"640x480_r8_d32s8_msaa2", 640, 480, 1, 2, {GA(2, 2, 0, 0, 0), GA(16, 2, 1, 0, 0)}},
   {"1280x2772_bgra8_layers2", 1280, 2772, 2, 1, {GA(4, 1, 0, 0, 0)}},
   {"1280x2772_r8_layers2_cpp1", 1280, 2772, 2, 1, {GA(1, 1, 0, 0, 0)}},
   {"4096x4096_rgba8", 4096, 4096, 1, 1, {GA(4, 1, 0, 0, 0)}},
   {"64x16384_rgba8", 64, 16384, 1, 1, {GA(4, 1, 0, 0, 0)}},
   {"16384x64_rgba8", 16384, 64, 1, 1, {GA(4, 1, 0, 0, 0)}},
   {"1x1_rgba8", 1, 1, 1, 1, {GA(4, 1, 0, 0, 0)}},
   {"1280x2772_mixed_gmem_sysmem", 1280, 2772, 1, 3, {GA(4, 1, 0, 0, 0), GS(4, 1, 0), GA(4, 1, 0, 0, 0)}},
   {"1280x2772_4mrt_d32f_msaa4", 1280, 2772, 1, 5,
    {GA(16, 4, 0, 0, 0), GA(16, 4, 0, 0, 0), GA(16, 4, 0, 0, 0), GA(16, 4, 0, 0, 0), GA(16, 4, 0, 0, 0)}},
   {"2048x2048_rgba8_d32s8", 2048, 2048, 1, 2, {GA(4, 1, 0, 0, 0), GA(8, 1, 1, 0, 0)}},
   {"768x1024_rgba8_msaa2", 768, 1024, 1, 1, {GA(8, 2, 0, 0, 0)}},
   {"320x240_3mrt_msaa2", 320, 240, 1, 3, {GA(8, 2, 0, 0, 0), GA(8, 2, 0, 0, 0), GA(8, 2, 0, 0, 0)}},
};

int main() {
   struct fd_dev_id id = {};
   id.chip_id = 0x44030000u;
   const struct fd_dev_info *info = fd_dev_info_raw(&id);
   if (!info) {
      std::printf("no FD825 dev info\n");
      return 1;
   }
   const unsigned gmemsize = 0x260000u;
   struct fd6_gmem_config config_gmem = {}, config_sysmem = {};
   const uint32_t usable_gmem = fd6_calc_gmem_cache_offsets(info, gmemsize, &config_gmem, &config_sysmem);

   for (const Case &c : kCases) {
      RenderPass pass;
      memset(&pass, 0, sizeof(pass));
      pass.attachment_count = c.natt;
      for (uint32_t i = 0; i < c.natt; i++) {
         pass.attachments[i].cpp = c.att[i].cpp;
         pass.attachments[i].samples = c.att[i].samples;
         pass.attachments[i].d32s8 = c.att[i].d32s8 != 0;
         pass.attachments[i].gmem = c.att[i].gmem != 0;
         pass.attachments[i].first_subpass = c.att[i].first;
         pass.attachments[i].last_subpass = c.att[i].last;
         for (uint32_t l = 0; l < LAYOUT_COUNT; l++) {
            pass.attachments[i].gmem_offset[l] = -1;
            pass.attachments[i].gmem_offset_stencil[l] = -1;
         }
      }
      tu_render_pass_gmem_config(pass, info, usable_gmem, config_gmem);

      Framebuffer fb;
      memset(&fb, 0, sizeof(fb));
      fb.width = c.w;
      fb.height = c.h;
      fb.layers = c.layers;
      tu_framebuffer_init_tiling_config(fb, info, pass);
      for (uint32_t l = 0; l < LAYOUT_COUNT; l++)
         ensure_tiling_divisor(fb, info, pass, l, DIVISOR_MAX);

      std::printf("case %s w=%u h=%u layers=%u natt=%u\n", c.name, c.w, c.h, c.layers, c.natt);
      for (uint32_t i = 0; i < c.natt; i++) {
         std::printf("  att %u cpp=%u samples=%u d32s8=%u gmem=%u first=%u last=%u\n", i,
                     c.att[i].cpp, c.att[i].samples, c.att[i].d32s8, c.att[i].gmem,
                     c.att[i].first, c.att[i].last);
      }
      std::printf("  hdr tile_align_w=%u min_cpp=%u gmem_align=%u gmem_pixels=%u,%u\n",
                  pass.tile_align_w, pass.min_cpp,
                  (1u << 3) * pass.tile_align_w * info->tile_align_h,
                  pass.gmem_pixels[0], pass.gmem_pixels[1]);
      for (uint32_t l = 0; l < LAYOUT_COUNT; l++) {
         std::printf("  off layout=%u used=%u att", l, pass.gmem_bytes_used[l]);
         for (uint32_t i = 0; i < c.natt; i++)
            std::printf(" %d", pass.attachments[i].gmem_offset[l]);
         std::printf(" st");
         for (uint32_t i = 0; i < c.natt; i++)
            std::printf(" %d", pass.attachments[i].gmem_offset_stencil[l]);
         std::printf("\n");
      }
      for (uint32_t l = 0; l < LAYOUT_COUNT; l++) {
         for (uint32_t d = 0; d < DIVISOR_MAX; d++) {
            const TilingConfig &t = fb.tiling[l][d];
            const VscConfig &v = t.vsc;
            std::printf("  tiling layout=%u div=%u possible=%d tile=%ux%u tiles=%ux%u binf=%d binp=%d pipe0=%ux%u pipecount=%ux%u usedpipes=%u\n",
                        l, d + 1, t.possible ? 1 : 0, t.tile0_w, t.tile0_h,
                        v.tile_count_w, v.tile_count_h, v.binning_useful ? 1 : 0,
                        v.binning_possible ? 1 : 0, v.pipe0_w, v.pipe0_h, v.pipe_count_w,
                        v.pipe_count_h, v.pipe_count_w * v.pipe_count_h);
            std::printf("    pcfg");
            for (uint32_t n = 0; n < 32; n++)
               std::printf(" %x", v.pipe_config[n]);
            std::printf("\n    psize");
            for (uint32_t n = 0; n < 32; n++)
               std::printf(" %x", v.pipe_sizes[n]);
            std::printf("\n");
         }
      }
   }
   return 0;
}
