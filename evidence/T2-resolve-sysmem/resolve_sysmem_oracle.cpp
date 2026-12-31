// Host oracle for FD825 (Adreno 825, 0x44030000) sysmem resolve CP_BLIT payload emitted by
// Mesa 85fda3b36405 Turnip tu_clear_blit.cc resolve_sysmem() through the r2d_ops (2D A2D
// blit engine) path.
//
// Line-by-line transcription of:
//   tu_clear_blit.cc:256-279   format_to_ifmt
//   tu_clear_blit.cc:236-245   blit_format_color
//   tu_clear_blit.cc:247-280   blit_base_format (gmem == false)
//   tu_clear_blit.cc:391-408   fixup_src_format / fixup_dst_format
//   tu_clear_blit.cc:281-303   r2d_coords
//   tu_clear_blit.cc:414-445   r2d_src (VK_FILTER_NEAREST)
//   tu_clear_blit.cc:447-464   r2d_src_depth
//   tu_clear_blit.cc:466-479   r2d_src_stencil
//   tu_clear_blit.cc:546-566   r2d_dst
//   tu_clear_blit.cc:568-577   r2d_dst_depth
//   tu_clear_blit.cc:579-588   r2d_dst_stencil
//   tu_clear_blit.cc:605-699   r2d_setup_common (resolve_sysmem passes aspect COLOR_BIT,
//                              clear=false, blit_param=0, scissor=false)
//   tu_clear_blit.cc:701-720   r2d_setup (tu_emit_cache_flush_ccu(SYSMEM) when !cmd->state.pass
//                              -- not emitted here, see docs)
//   tu_clear_blit.cc:729-756   r2d_run
//   tu_image.cc:144-174        tu_layer_address / tu_layer_flag_address /
//                              tu_cs_image_ref_2d<A7XX+> / tu_cs_image_flag_ref
//   tu_image.h:26-33           tu_image_view_depth / tu_image_view_stencil
//   tu_cmd_buffer.cc:3959-4027 resolve_sysmem (r2d_ops branch: dst nr_samples == 1)
//   tu_common.h:229-233        for_each_layer
//
// Format classification uses Mesa's linked fd6_format_table.o (fd6_color_format) and
// libmesa_util (util_format_is_* / util_format_get_component_bits); view dwords are
// synthesized with the same A8XX pack macros fdl6_view_init uses.
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <cstdlib>
#include <cassert>
#include <vector>

#include "common/freedreno_dev_info.h"
#include "util/format/u_format.h"
#include "fdl/fd6_format_table.h"

#ifndef TU_CS_H
#define TU_CS_H 1
#endif
#ifndef FD_NO_DEPRECATED_PACK
#define FD_NO_DEPRECATED_PACK 1
#endif
#ifdef __GNUC__
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#pragma GCC diagnostic ignored "-Wpedantic"
#endif

struct fd_reg_pair {
   uint32_t reg;
   uint64_t value;
   bool is_address;
};

#include "adreno_common.xml.h"
#include "adreno_pm4.xml.h"
#include "a6xx_enums.xml.h"
#include "a7xx_enums.xml.h"
#include "a8xx_enums.xml.h"
#include "a6xx.xml.h"
#include "a6xx-pack.xml.h"
#include "adreno-pm4-pack.xml.h"
#include "freedreno_pm4.h"

#ifdef __GNUC__
#pragma GCC diagnostic pop
#endif

struct W {
   std::vector<uint32_t> w;
   void pkt7(uint8_t op, std::initializer_list<uint32_t> body) {
      w.push_back(pm4_pkt7_hdr(op, static_cast<uint16_t>(body.size())));
      for (uint32_t v : body) w.push_back(v);
   }
   void reg(const fd_reg_pair &r) {
      w.push_back(pm4_pkt4_hdr(static_cast<uint16_t>(r.reg), 1));
      w.push_back(static_cast<uint32_t>(r.value));
   }
   void regs2(const fd_reg_pair &a, const fd_reg_pair &b) {
      assert(b.reg == a.reg + 1);
      w.push_back(pm4_pkt4_hdr(static_cast<uint16_t>(a.reg), 2));
      w.push_back(static_cast<uint32_t>(a.value));
      w.push_back(static_cast<uint32_t>(b.value));
   }
   void regs4(const fd_reg_pair &a, const fd_reg_pair &b, const fd_reg_pair &c,
              const fd_reg_pair &d) {
      assert(b.reg == a.reg + 1 && c.reg == a.reg + 2 && d.reg == a.reg + 3);
      w.push_back(pm4_pkt4_hdr(static_cast<uint16_t>(a.reg), 4));
      w.push_back(static_cast<uint32_t>(a.value));
      w.push_back(static_cast<uint32_t>(b.value));
      w.push_back(static_cast<uint32_t>(c.value));
      w.push_back(static_cast<uint32_t>(d.value));
   }
   void raw4(uint32_t reg, std::initializer_list<uint32_t> vals) {
      w.push_back(pm4_pkt4_hdr(static_cast<uint16_t>(reg), static_cast<uint16_t>(vals.size())));
      for (uint32_t v : vals) w.push_back(v);
   }
};

/* ---- Mesa transcriptions ------------------------------------------------------------- */

/* tu_clear_blit.cc:256-279 format_to_ifmt */
static enum a6xx_2d_ifmt
o_format_to_ifmt(enum pipe_format format)
{
   if (format == PIPE_FORMAT_Z24_UNORM_S8_UINT ||
       format == PIPE_FORMAT_Z24X8_UNORM)
      return R2D_UNORM8;

   if (format == PIPE_FORMAT_Z16_UNORM || format == PIPE_FORMAT_Z32_FLOAT)
      return R2D_FLOAT32;
   if (format == PIPE_FORMAT_S8_UINT)
      return R2D_INT8;
   if (format == PIPE_FORMAT_A8_UNORM)
      return R2D_UNORM8;
   if (format == PIPE_FORMAT_R9G9B9E5_FLOAT)
      return R2D_FLOAT16;

   bool is_int = util_format_is_pure_integer(format);
   switch (util_format_get_component_bits(format, UTIL_FORMAT_COLORSPACE_RGB, PIPE_SWIZZLE_X)) {
   case 4: case 5: case 8:
      return is_int ? R2D_INT8 : R2D_UNORM8;
   case 10: case 11:
      return is_int ? R2D_INT16 : R2D_FLOAT16;
   case 16:
      if (util_format_is_float(format))
         return R2D_FLOAT16;
      return is_int ? R2D_INT16 : R2D_FLOAT32;
   case 32:
      return is_int ? R2D_INT32 : R2D_FLOAT32;
   default:
      assert(!"bad format");
      return R2D_UNORM8;
   }
}

/* tu_clear_blit.cc:236-245 blit_format_color (fmt field only) */
static enum a6xx_format
o_blit_format_color_fmt(enum pipe_format format)
{
   enum a6xx_format fmt = fd6_color_format(format, TILE6_LINEAR);
   switch (format) {
   case PIPE_FORMAT_Z24X8_UNORM:
   case PIPE_FORMAT_Z24_UNORM_S8_UINT:
      fmt = FMT6_8_8_8_8_UNORM;
      break;
   default:
      break;
   }
   return fmt;
}

/* tu_clear_blit.cc:247-280 blit_base_format (gmem == false) */
static enum a6xx_format
o_blit_base_format(enum pipe_format format, bool ubwc)
{
   if (ubwc) {
      switch (format) {
      case PIPE_FORMAT_Z24X8_UNORM:
      case PIPE_FORMAT_Z24_UNORM_S8_UINT:
         return FMT6_Z24_UNORM_S8_UINT_AS_R8G8B8A8;
      default:
         break;
      }
   }
   return o_blit_format_color_fmt(format);
}

/* tu_clear_blit.cc:391-408 */
static void
o_fixup_src_format(enum pipe_format *src_format, enum pipe_format dst_format,
                   enum a6xx_format *fmt)
{
   if (*src_format == PIPE_FORMAT_S8_UINT &&
       (dst_format == PIPE_FORMAT_Z24_UNORM_S8_UINT ||
        dst_format == PIPE_FORMAT_Z24_UNORM_S8_UINT_AS_R8G8B8A8)) {
      *fmt = FMT6_A8_UNORM;
      *src_format = PIPE_FORMAT_A8_UNORM;
   }
}

static void
o_fixup_dst_format(enum pipe_format src_format, enum pipe_format *dst_format,
                   enum a6xx_format *fmt)
{
   if (*dst_format == PIPE_FORMAT_S8_UINT &&
       (src_format == PIPE_FORMAT_Z24_UNORM_S8_UINT ||
        src_format == PIPE_FORMAT_Z24_UNORM_S8_UINT_AS_R8G8B8A8)) {
      *dst_format = PIPE_FORMAT_A8_UNORM;
      *fmt = FMT6_A8_UNORM;
   }
}

/* tu_clear_blit.cc:605-699 r2d_setup_common (resolve_sysmem: aspect COLOR_BIT -> pixel op
 * disabled / blend factors zero; clear/blit_param/scissor are caller inputs). */
struct SetupIn {
   enum pipe_format src_format;
   enum pipe_format dst_format;
   bool ubwc;
   bool clear;
   bool scissor;
   enum a6xx_rotation rotate;
};

static void
o_r2d_setup_common(W &w, const SetupIn &in)
{
   enum pipe_format dst_format = in.dst_format;
   enum a6xx_format fmt = o_blit_base_format(dst_format, in.ubwc);
   o_fixup_dst_format(in.src_format, &dst_format, &fmt);
   enum a6xx_2d_ifmt ifmt = o_format_to_ifmt(dst_format);

   bool srgb = util_format_is_srgb(dst_format);
   bool is_src_yuv = fmt == FMT6_Z24_UNORM_S8_UINT_AS_R8G8B8A8 && !in.clear;

   w.reg(A6XX_RB_A2D_PIXEL_CNTL(
      .pixel_op = PIXEL_OP_DISABLED,
      .color_src_factor = FACTOR_ZERO,
      .color_dst_factor = FACTOR_ZERO,
      .alpha_src_factor = FACTOR_ZERO,
      .alpha_dst_factor = FACTOR_ZERO));

   w.reg(A6XX_RB_A2D_BLT_CNTL(
      .rotate = in.rotate,
      .solid_color = in.clear,
      .color_format = fmt,
      .scissor = in.scissor,
      .is_src_yuv = is_src_yuv,
      .mask = 0xf,
      .ifmt = srgb ? R2D_UNORM8_SRGB : ifmt));

   w.reg(GRAS_A2D_BLT_CNTL(A8XX,
      .rotate = in.rotate,
      .solid_color = in.clear,
      .color_format = fmt,
      .scissor = in.scissor,
      .is_src_yuv = is_src_yuv,
      .mask = 0xf,
      .ifmt = srgb ? R2D_UNORM8_SRGB : ifmt));

   w.reg(TPL1_A2D_BLT_CNTL(A8XX, .raw_copy = false, .type = A6XX_TEX_2D));

   if (fmt == FMT6_10_10_10_2_UNORM_DEST)
      fmt = FMT6_16_16_16_16_FLOAT;

   enum a6xx_sp_a2d_output_ifmt_type output_ifmt_type;
   if (util_format_is_pure_uint(dst_format))
      output_ifmt_type = OUTPUT_IFMT_2D_UINT;
   else if (util_format_is_pure_sint(dst_format))
      output_ifmt_type = OUTPUT_IFMT_2D_SINT;
   else
      output_ifmt_type = OUTPUT_IFMT_2D_FLOAT;

   w.reg(SP_A2D_OUTPUT_INFO(A8XX,
      .half_precision = util_format_is_float16(in.src_format) ||
                        in.src_format == PIPE_FORMAT_R11G11B10_FLOAT,
      .ifmt_type = output_ifmt_type,
      .color_format = fmt,
      .srgb = srgb,
      .mask = 0xf));
}

/* tu_clear_blit.cc:281-303 r2d_coords */
static void
o_r2d_coords(W &w, int32_t dst_x, int32_t dst_y, int32_t src_x, int32_t src_y,
             uint32_t width, uint32_t height)
{
   w.regs2(GRAS_A2D_DEST_TL(A8XX, .x = (uint32_t) dst_x, .y = (uint32_t) dst_y),
           GRAS_A2D_DEST_BR(A8XX, .x = (uint32_t) (dst_x + width - 1),
                            .y = (uint32_t) (dst_y + height - 1)));
   if (src_x == ~0)
      return;
   w.regs4(GRAS_A2D_SRC_XMIN(A8XX, .gras_a2d_src_xmin = src_x),
           GRAS_A2D_SRC_XMAX(A8XX, .gras_a2d_src_xmax = (int32_t) (src_x + (int32_t) width - 1)),
           GRAS_A2D_SRC_YMIN(A8XX, .gras_a2d_src_ymin = src_y),
           GRAS_A2D_SRC_YMAX(A8XX, .gras_a2d_src_ymax = (int32_t) (src_y + (int32_t) height - 1)));
}

/* fdl6_view subset used by the A2D resolve path. */
struct OView {
   enum pipe_format format;
   uint32_t TPL1_A2D_SRC_TEXTURE_INFO;
   uint32_t TPL1_A2D_SRC_TEXTURE_SIZE;
   uint64_t base_addr;
   uint64_t layer_size;
   uint32_t pitch;
   uint32_t RB_A2D_DEST_BUFFER_INFO;
   uint64_t ubwc_addr;
   uint64_t ubwc_layer_size;
   uint32_t FLAG_BUFFER_PITCH;
   uint64_t depth_base_addr;
   uint64_t depth_layer_size;
   uint32_t depth_pitch;
   uint64_t stencil_base_addr;
   uint64_t stencil_layer_size;
   uint32_t stencil_pitch;
};

static uint64_t
o_layer_addr(uint64_t base, uint64_t layer_size, uint32_t layer)
{
   return base + layer_size * layer;
}

static void
o_emit_src_ref(W &w, const OView &v, uint32_t layer, uint32_t src_info)
{
   uint64_t base = o_layer_addr(v.base_addr, v.layer_size, layer);
   w.raw4(TPL1_A2D_SRC_TEXTURE_INFO(A8XX,).reg, {
      src_info,
      v.TPL1_A2D_SRC_TEXTURE_SIZE,
      (uint32_t) base,
      (uint32_t) (base >> 32),
      (uint32_t) TPL1_A2D_SRC_TEXTURE_PITCH(A8XX, .pitch = v.pitch).value,
   });
   uint64_t flag = o_layer_addr(v.ubwc_addr, v.ubwc_layer_size, layer);
   w.raw4(__TPL1_A2D_SRC_TEXTURE_FLAG_BASE<A8XX>({}).reg, {
      (uint32_t) flag,
      (uint32_t) (flag >> 32),
      v.FLAG_BUFFER_PITCH,
   });
}

/* tu_clear_blit.cc:414-445 r2d_src (VK_FILTER_NEAREST) */
static void
o_r2d_src(W &w, const OView &v, uint32_t layer, enum pipe_format dst_format)
{
   uint32_t src_info = v.TPL1_A2D_SRC_TEXTURE_INFO;
   enum a6xx_format fmt = (enum a6xx_format) pkt_field_get(
      A6XX_TPL1_A2D_SRC_TEXTURE_INFO_COLOR_FORMAT, src_info);
   enum pipe_format src_format = v.format;
   o_fixup_src_format(&src_format, dst_format, &fmt);
   src_info = pkt_field_set(A6XX_TPL1_A2D_SRC_TEXTURE_INFO_COLOR_FORMAT, src_info, fmt);
   o_emit_src_ref(w, v, layer, src_info);
}

/* tu_clear_blit.cc:447-464 r2d_src_depth */
static void
o_r2d_src_depth(W &w, const OView &v, uint32_t layer)
{
   uint32_t info = pkt_field_set(A6XX_TPL1_A2D_SRC_TEXTURE_INFO_COLOR_FORMAT,
                                 v.TPL1_A2D_SRC_TEXTURE_INFO, FMT6_32_FLOAT);
   uint64_t base = o_layer_addr(v.depth_base_addr, v.depth_layer_size, layer);
   w.raw4(TPL1_A2D_SRC_TEXTURE_INFO(A8XX,).reg, {
      info,
      v.TPL1_A2D_SRC_TEXTURE_SIZE,
      (uint32_t) base,
      (uint32_t) (base >> 32),
      (uint32_t) TPL1_A2D_SRC_TEXTURE_PITCH(A8XX, .pitch = v.depth_pitch).value,
   });
   uint64_t flag = o_layer_addr(v.ubwc_addr, v.ubwc_layer_size, layer);
   w.raw4(__TPL1_A2D_SRC_TEXTURE_FLAG_BASE<A8XX>({}).reg, {
      (uint32_t) flag,
      (uint32_t) (flag >> 32),
      v.FLAG_BUFFER_PITCH,
   });
}

/* tu_clear_blit.cc:466-479 r2d_src_stencil (no flag packet) */
static void
o_r2d_src_stencil(W &w, const OView &v, uint32_t layer)
{
   uint32_t info = pkt_field_set(A6XX_TPL1_A2D_SRC_TEXTURE_INFO_COLOR_FORMAT,
                                 v.TPL1_A2D_SRC_TEXTURE_INFO, FMT6_8_UINT) &
                   ~A6XX_TPL1_A2D_SRC_TEXTURE_INFO_FLAGS;
   uint64_t base = o_layer_addr(v.stencil_base_addr, v.stencil_layer_size, layer);
   w.raw4(TPL1_A2D_SRC_TEXTURE_INFO(A8XX,).reg, {
      info,
      v.TPL1_A2D_SRC_TEXTURE_SIZE,
      (uint32_t) base,
      (uint32_t) (base >> 32),
      (uint32_t) TPL1_A2D_SRC_TEXTURE_PITCH(A8XX, .pitch = v.stencil_pitch).value,
   });
}

/* tu_clear_blit.cc:546-566 r2d_dst */
static void
o_r2d_dst(W &w, const OView &v, uint32_t layer, enum pipe_format src_format)
{
   uint32_t dst_info = v.RB_A2D_DEST_BUFFER_INFO;
   enum a6xx_format fmt = (enum a6xx_format) pkt_field_get(
      A6XX_RB_A2D_DEST_BUFFER_INFO_COLOR_FORMAT, dst_info);
   enum pipe_format dst_format = v.format;
   o_fixup_dst_format(src_format, &dst_format, &fmt);
   dst_info = pkt_field_set(A6XX_RB_A2D_DEST_BUFFER_INFO_COLOR_FORMAT, dst_info, fmt);
   uint64_t base = o_layer_addr(v.base_addr, v.layer_size, layer);
   w.raw4(REG_A6XX_RB_A2D_DEST_BUFFER_INFO, {
      dst_info,
      (uint32_t) base,
      (uint32_t) (base >> 32),
      (uint32_t) A6XX_RB_A2D_DEST_BUFFER_PITCH(
         .rb_a2d_dest_buffer_pitch = v.pitch).value,
   });
   uint64_t flag = o_layer_addr(v.ubwc_addr, v.ubwc_layer_size, layer);
   w.raw4(REG_A6XX_RB_A2D_DEST_FLAG_BUFFER_BASE, {
      (uint32_t) flag,
      (uint32_t) (flag >> 32),
      v.FLAG_BUFFER_PITCH,
   });
}

/* tu_clear_blit.cc:568-577 r2d_dst_depth */
static void
o_r2d_dst_depth(W &w, const OView &v, uint32_t layer)
{
   uint32_t info = pkt_field_set(A6XX_RB_A2D_DEST_BUFFER_INFO_COLOR_FORMAT,
                                 v.RB_A2D_DEST_BUFFER_INFO, FMT6_32_FLOAT);
   uint64_t base = o_layer_addr(v.depth_base_addr, v.depth_layer_size, layer);
   w.raw4(REG_A6XX_RB_A2D_DEST_BUFFER_INFO, {
      info,
      (uint32_t) base,
      (uint32_t) (base >> 32),
      (uint32_t) A6XX_RB_A2D_DEST_BUFFER_PITCH(
         .rb_a2d_dest_buffer_pitch = v.depth_pitch).value,
   });
   uint64_t flag = o_layer_addr(v.ubwc_addr, v.ubwc_layer_size, layer);
   w.raw4(REG_A6XX_RB_A2D_DEST_FLAG_BUFFER_BASE, {
      (uint32_t) flag,
      (uint32_t) (flag >> 32),
      v.FLAG_BUFFER_PITCH,
   });
}

/* tu_clear_blit.cc:579-588 r2d_dst_stencil (no flag packet) */
static void
o_r2d_dst_stencil(W &w, const OView &v, uint32_t layer)
{
   uint32_t info = pkt_field_set(A6XX_RB_A2D_DEST_BUFFER_INFO_COLOR_FORMAT,
                                 v.RB_A2D_DEST_BUFFER_INFO, FMT6_8_UINT) &
                   ~A6XX_RB_A2D_DEST_BUFFER_INFO_FLAGS;
   uint64_t base = o_layer_addr(v.stencil_base_addr, v.stencil_layer_size, layer);
   w.raw4(REG_A6XX_RB_A2D_DEST_BUFFER_INFO, {
      info,
      (uint32_t) base,
      (uint32_t) (base >> 32),
      (uint32_t) A6XX_RB_A2D_DEST_BUFFER_PITCH(
         .rb_a2d_dest_buffer_pitch = v.stencil_pitch).value,
   });
}

/* tu_clear_blit.cc:729-756 r2d_run */
static void
o_r2d_run(W &w, const struct fd_dev_info *info)
{
   if (info->magic.RB_DBG_ECO_CNTL_blit != info->magic.RB_DBG_ECO_CNTL) {
      w.pkt7(CP_WAIT_FOR_IDLE, {});
      w.raw4(REG_A6XX_RB_DBG_ECO_CNTL, {info->magic.RB_DBG_ECO_CNTL_blit});
   }
   if (info->props.blit_wfi_quirk)
      w.pkt7(CP_WAIT_FOR_IDLE, {});
   w.pkt7(CP_BLIT, { static_cast<uint32_t>(CP_BLIT_0_OP(BLIT_OP_SCALE)) });
   if (info->magic.RB_DBG_ECO_CNTL_blit != info->magic.RB_DBG_ECO_CNTL) {
      w.pkt7(CP_WAIT_FOR_IDLE, {});
      w.raw4(REG_A6XX_RB_DBG_ECO_CNTL, {info->magic.RB_DBG_ECO_CNTL});
   }
}

/* ---- case helpers -------------------------------------------------------------------- */

enum SrcKind { SRC_COLOR = 0, SRC_DEPTH = 1, SRC_STENCIL = 2 };
enum DstKind { DST_COLOR = 0, DST_DEPTH = 1, DST_STENCIL = 2 };

struct Rect { int32_t x, y; uint32_t w, h; };

struct PassIn {
   SetupIn setup;
   OView src, dst;
   SrcKind src_kind;
   DstKind dst_kind;
   uint32_t layer_mask;
   uint32_t layers;
   bool per_layer_rect;
   const Rect *rects; /* one rect (!per_layer_rect) or `layers` rects */
};

/* tu_clear_blit.cc:3959-4027 resolve_sysmem (r2d_ops branch) */
static void
o_resolve_sysmem(W &w, const PassIn &p, const struct fd_dev_info *info)
{
   o_r2d_setup_common(w, p.setup);

   if (!p.per_layer_rect)
      o_r2d_coords(w, p.rects[0].x, p.rects[0].y, p.rects[0].x, p.rects[0].y,
                   p.rects[0].w, p.rects[0].h);

   uint32_t max_layer = p.layer_mask ? (util_logbase2(p.layer_mask) + 1) : p.layers;
   for (uint32_t i = 0; i < max_layer; i++) {
      if (p.layer_mask && !(p.layer_mask & (1u << i)))
         continue;
      if (p.per_layer_rect)
         o_r2d_coords(w, p.rects[i].x, p.rects[i].y, p.rects[i].x, p.rects[i].y,
                      p.rects[i].w, p.rects[i].h);

      /* resolve_sysmem chooses src_depth/src_stencil via src_separate_ds and the D32 format
       * test; the pass input encodes the chosen kind directly. */
      switch (p.src_kind) {
      case SRC_COLOR:
         o_r2d_src(w, p.src, i, p.setup.dst_format);
         break;
      case SRC_DEPTH:
         o_r2d_src_depth(w, p.src, i);
         break;
      case SRC_STENCIL:
         o_r2d_src_stencil(w, p.src, i);
         break;
      }

      /* ops->dst(cs, &dst->view, i, src_format) with the pre-fixup src_format. */
      switch (p.dst_kind) {
      case DST_COLOR:
         o_r2d_dst(w, p.dst, i, p.setup.src_format);
         break;
      case DST_DEPTH:
         o_r2d_dst_depth(w, p.dst, i);
         break;
      case DST_STENCIL:
         o_r2d_dst_stencil(w, p.dst, i);
         break;
      }

      o_r2d_run(w, info);
   }
}

/* ---- golden output ------------------------------------------------------------------- */

static void
print_words(const W &w)
{
   for (size_t i = 0; i < w.w.size(); ++i) {
      if (i % 12 == 0) std::printf("    ");
      std::printf("%08x", w.w[i]);
      if (i + 1 == w.w.size() || (i % 12) == 11) std::printf("\n");
      else std::printf(" ");
   }
   if (w.w.empty()) std::printf("    (empty)\n");
}

static void
print_section(const char *label, const W &w)
{
   std::printf("  %s words=%zu\n", label, w.w.size());
   print_words(w);
}

static OView
mkview(enum pipe_format fmt, uint32_t src_info, uint32_t dst_info,
       uint64_t base, uint64_t layer_size, uint32_t pitch,
       uint64_t ubwc, uint64_t ubwc_layer, uint32_t flag_pitch,
       uint64_t depth_base, uint64_t depth_layer, uint32_t depth_pitch,
       uint64_t stencil_base, uint64_t stencil_layer, uint32_t stencil_pitch)
{
   OView v{};
   v.format = fmt;
   v.TPL1_A2D_SRC_TEXTURE_INFO = src_info;
   v.TPL1_A2D_SRC_TEXTURE_SIZE = TPL1_A2D_SRC_TEXTURE_SIZE(A8XX, .width = 1280, .height = 2772).value;
   v.base_addr = base;
   v.layer_size = layer_size;
   v.pitch = pitch;
   v.RB_A2D_DEST_BUFFER_INFO = dst_info;
   v.ubwc_addr = ubwc;
   v.ubwc_layer_size = ubwc_layer;
   v.FLAG_BUFFER_PITCH = flag_pitch;
   v.depth_base_addr = depth_base;
   v.depth_layer_size = depth_layer;
   v.depth_pitch = depth_pitch;
   v.stencil_base_addr = stencil_base;
   v.stencil_layer_size = stencil_layer;
   v.stencil_pitch = stencil_pitch;
   return v;
}

static uint32_t
src_info_for(enum pipe_format fmt, enum a6xx_tile_mode tile, bool flags)
{
   return (uint32_t) TPL1_A2D_SRC_TEXTURE_INFO(A8XX,
      .color_format = fd6_color_format(fmt, tile),
      .tile_mode = tile,
      .color_swap = WZYX,
      .flags = flags,
      .srgb = util_format_is_srgb(fmt),
      .samples = MSAA_ONE).value;
}

static uint32_t
dst_info_for(enum pipe_format fmt, enum a6xx_tile_mode tile, bool flags)
{
   return (uint32_t) A6XX_RB_A2D_DEST_BUFFER_INFO(
      .color_format = fd6_color_format(fmt, tile),
      .tile_mode = tile,
      .color_swap = WZYX,
      .flags = flags,
      .srgb = util_format_is_srgb(fmt),
      .samples = MSAA_ONE).value;
}

static void
print_case(const char *name)
{
   std::printf("case %s\n", name);
}

int main() {
   struct fd_dev_id id = {};
   id.chip_id = 0x44030000u;
   const struct fd_dev_info *info = fd_dev_info_raw(&id);
   if (!info) {
      std::printf("no FD825 dev info\n");
      return 1;
   }

   std::printf("# FD825 device: RB_DBG_ECO_CNTL=0x%08x RB_DBG_ECO_CNTL_blit=0x%08x "
               "blit_wfi_quirk=%d\n",
               info->magic.RB_DBG_ECO_CNTL, info->magic.RB_DBG_ECO_CNTL_blit,
               (int)info->props.blit_wfi_quirk);
   std::printf("# oracle: Mesa 85fda3b36405 tu_clear_blit.cc resolve_sysmem / r2d_* "
               "transcription + fd6_color_format / util_format_* linked; A8XX pack macros "
               "(T2.6 resolve_sysmem CP_BLIT payload)\n");

   const uint64_t kBase = 0x10000000ull;
   const uint64_t kUbwc = 0x11000000ull;
   const uint64_t kDepthBase = 0x30000000ull;
   const uint64_t kStencilBase = 0x32000000ull;
   const Rect r0 = {0, 0, 1280, 2772};

   /* 1. RGBA8 linear -> RGBA8 linear, single layer */
   {
      print_case("resolve_rgba8");
      OView src = mkview(PIPE_FORMAT_R8G8B8A8_UNORM,
         src_info_for(PIPE_FORMAT_R8G8B8A8_UNORM, TILE6_LINEAR, false),
         dst_info_for(PIPE_FORMAT_R8G8B8A8_UNORM, TILE6_LINEAR, false),
         kBase, 0x100000ull, 5120,
         0, 0, 0, 0, 0, 0, 0, 0, 0);
      OView dst = mkview(PIPE_FORMAT_R8G8B8A8_UNORM,
         src_info_for(PIPE_FORMAT_R8G8B8A8_UNORM, TILE6_LINEAR, false),
         dst_info_for(PIPE_FORMAT_R8G8B8A8_UNORM, TILE6_LINEAR, false),
         0x20000000ull, 0x100000ull, 5120,
         0, 0, 0, 0, 0, 0, 0, 0, 0);
      SetupIn s = {PIPE_FORMAT_R8G8B8A8_UNORM, PIPE_FORMAT_R8G8B8A8_UNORM, false, false, false, ROTATE_0};
      PassIn p = {s, src, dst, SRC_COLOR, DST_COLOR, 0, 1, false, &r0};

      W setup; o_r2d_setup_common(setup, s); print_section("setup", setup);
      W coords; o_r2d_coords(coords, 0, 0, 0, 0, 1280, 2772); print_section("coords", coords);
      W srcc; o_r2d_src(srcc, src, 0, PIPE_FORMAT_R8G8B8A8_UNORM); print_section("srccolor", srcc);
      W dstc; o_r2d_dst(dstc, dst, 0, PIPE_FORMAT_R8G8B8A8_UNORM); print_section("dstcolor", dstc);
      W run; o_r2d_run(run, info); print_section("run", run);
      W full; o_resolve_sysmem(full, p, info); print_section("resolve", full);
   }

   /* 2. RGB10A2 linear -> RGB10A2 linear (SP_A2D_OUTPUT_INFO color_format override) */
   {
      print_case("resolve_rgb10a2");
      OView src = mkview(PIPE_FORMAT_R10G10B10A2_UNORM,
         src_info_for(PIPE_FORMAT_R10G10B10A2_UNORM, TILE6_LINEAR, false),
         dst_info_for(PIPE_FORMAT_R10G10B10A2_UNORM, TILE6_LINEAR, false),
         kBase, 0x100000ull, 5120,
         0, 0, 0, 0, 0, 0, 0, 0, 0);
      OView dst = src;
      SetupIn s = {PIPE_FORMAT_R10G10B10A2_UNORM, PIPE_FORMAT_R10G10B10A2_UNORM, false, false, false, ROTATE_0};
      PassIn p = {s, src, dst, SRC_COLOR, DST_COLOR, 0, 1, false, &r0};
      W setup; o_r2d_setup_common(setup, s); print_section("setup", setup);
      W full; o_resolve_sysmem(full, p, info); print_section("resolve", full);
   }

   /* 3. R8_UINT (pure uint) */
   {
      print_case("resolve_r8_uint");
      OView src = mkview(PIPE_FORMAT_R8_UINT,
         src_info_for(PIPE_FORMAT_R8_UINT, TILE6_LINEAR, false),
         dst_info_for(PIPE_FORMAT_R8_UINT, TILE6_LINEAR, false),
         kBase, 0x40000ull, 1280,
         0, 0, 0, 0, 0, 0, 0, 0, 0);
      OView dst = src;
      SetupIn s = {PIPE_FORMAT_R8_UINT, PIPE_FORMAT_R8_UINT, false, false, false, ROTATE_0};
      PassIn p = {s, src, dst, SRC_COLOR, DST_COLOR, 0, 1, false, &r0};
      W setup; o_r2d_setup_common(setup, s); print_section("setup", setup);
      W full; o_resolve_sysmem(full, p, info); print_section("resolve", full);
   }

   /* 4. R32_SINT (pure sint, 32-bit int) */
   {
      print_case("resolve_r32_sint");
      OView src = mkview(PIPE_FORMAT_R32_SINT,
         src_info_for(PIPE_FORMAT_R32_SINT, TILE6_LINEAR, false),
         dst_info_for(PIPE_FORMAT_R32_SINT, TILE6_LINEAR, false),
         kBase, 0x400000ull, 5120,
         0, 0, 0, 0, 0, 0, 0, 0, 0);
      OView dst = src;
      SetupIn s = {PIPE_FORMAT_R32_SINT, PIPE_FORMAT_R32_SINT, false, false, false, ROTATE_0};
      PassIn p = {s, src, dst, SRC_COLOR, DST_COLOR, 0, 1, false, &r0};
      W setup; o_r2d_setup_common(setup, s); print_section("setup", setup);
      W full; o_resolve_sysmem(full, p, info); print_section("resolve", full);
   }

   /* 5. R16G16_SFLOAT (half precision source) */
   {
      print_case("resolve_r16g16_sfloat");
      OView src = mkview(PIPE_FORMAT_R16G16_FLOAT,
         src_info_for(PIPE_FORMAT_R16G16_FLOAT, TILE6_LINEAR, false),
         dst_info_for(PIPE_FORMAT_R16G16_FLOAT, TILE6_LINEAR, false),
         kBase, 0x800000ull, 5120,
         0, 0, 0, 0, 0, 0, 0, 0, 0);
      OView dst = src;
      SetupIn s = {PIPE_FORMAT_R16G16_FLOAT, PIPE_FORMAT_R16G16_FLOAT, false, false, false, ROTATE_0};
      PassIn p = {s, src, dst, SRC_COLOR, DST_COLOR, 0, 1, false, &r0};
      W setup; o_r2d_setup_common(setup, s); print_section("setup", setup);
      W full; o_resolve_sysmem(full, p, info); print_section("resolve", full);
   }

   /* 6. D24S8 UBWC dst -> FMT6_Z24_UNORM_S8_UINT_AS_R8G8B8A8 + is_src_yuv */
   {
      print_case("resolve_d24s8_ubwc");
      OView src = mkview(PIPE_FORMAT_Z24_UNORM_S8_UINT,
         src_info_for(PIPE_FORMAT_Z24_UNORM_S8_UINT, TILE6_LINEAR, false),
         dst_info_for(PIPE_FORMAT_Z24_UNORM_S8_UINT, TILE6_LINEAR, false),
         kBase, 0x100000ull, 5120,
         0, 0, 0, 0, 0, 0, 0, 0, 0);
      OView dst = mkview(PIPE_FORMAT_Z24_UNORM_S8_UINT,
         src_info_for(PIPE_FORMAT_Z24_UNORM_S8_UINT, TILE6_LINEAR, false),
         dst_info_for(PIPE_FORMAT_Z24_UNORM_S8_UINT, TILE6_LINEAR, true),
         0x20000000ull, 0x100000ull, 5120,
         0x21000000ull, 0x8000ull, 0x2000,
         0, 0, 0, 0, 0, 0);
      SetupIn s = {PIPE_FORMAT_Z24_UNORM_S8_UINT, PIPE_FORMAT_Z24_UNORM_S8_UINT, true, false, false, ROTATE_0};
      PassIn p = {s, src, dst, SRC_COLOR, DST_COLOR, 0, 1, false, &r0};
      W setup; o_r2d_setup_common(setup, s); print_section("setup", setup);
      W full; o_resolve_sysmem(full, p, info); print_section("resolve", full);
   }

   /* 7. S8 dst with Z24S8 src -> fixup_dst_format turns dst into A8_UNORM */
   {
      print_case("resolve_z24s8_to_s8_fixup");
      OView src = mkview(PIPE_FORMAT_Z24_UNORM_S8_UINT,
         src_info_for(PIPE_FORMAT_Z24_UNORM_S8_UINT, TILE6_LINEAR, false),
         dst_info_for(PIPE_FORMAT_Z24_UNORM_S8_UINT, TILE6_LINEAR, false),
         kBase, 0x100000ull, 5120,
         0, 0, 0, 0, 0, 0, 0, 0, 0);
      OView dst = mkview(PIPE_FORMAT_S8_UINT,
         src_info_for(PIPE_FORMAT_S8_UINT, TILE6_LINEAR, false),
         dst_info_for(PIPE_FORMAT_S8_UINT, TILE6_LINEAR, false),
         0x20000000ull, 0x40000ull, 1280,
         0, 0, 0, 0, 0, 0, 0, 0, 0);
      SetupIn s = {PIPE_FORMAT_Z24_UNORM_S8_UINT, PIPE_FORMAT_S8_UINT, false, false, false, ROTATE_0};
      PassIn p = {s, src, dst, SRC_COLOR, DST_COLOR, 0, 1, false, &r0};
      W setup; o_r2d_setup_common(setup, s); print_section("setup", setup);
      W full; o_resolve_sysmem(full, p, info); print_section("resolve", full);
   }

   /* 7b. S8 src -> Z24S8 dst: fixup_src_format turns the S8 source into A8_UNORM */
   {
      print_case("resolve_s8_to_z24s8_fixup");
      OView src = mkview(PIPE_FORMAT_S8_UINT,
         src_info_for(PIPE_FORMAT_S8_UINT, TILE6_LINEAR, false),
         dst_info_for(PIPE_FORMAT_S8_UINT, TILE6_LINEAR, false),
         kBase, 0x40000ull, 1280,
         0, 0, 0, 0, 0, 0, 0, 0, 0);
      OView dst = mkview(PIPE_FORMAT_Z24_UNORM_S8_UINT,
         src_info_for(PIPE_FORMAT_Z24_UNORM_S8_UINT, TILE6_LINEAR, false),
         dst_info_for(PIPE_FORMAT_Z24_UNORM_S8_UINT, TILE6_LINEAR, false),
         0x20000000ull, 0x100000ull, 5120,
         0, 0, 0, 0, 0, 0, 0, 0, 0);
      SetupIn s = {PIPE_FORMAT_S8_UINT, PIPE_FORMAT_Z24_UNORM_S8_UINT, false, false, false, ROTATE_0};
      PassIn p = {s, src, dst, SRC_COLOR, DST_COLOR, 0, 1, false, &r0};
      W setup; o_r2d_setup_common(setup, s); print_section("setup", setup);
      W srcc; o_r2d_src(srcc, src, 0, PIPE_FORMAT_Z24_UNORM_S8_UINT); print_section("srccolor", srcc);
      W full; o_resolve_sysmem(full, p, info); print_section("resolve", full);
   }

   /* 8. D32S8 separate depth pass (src_depth / dst_depth) */
   {
      print_case("resolve_d32s8_depth");
      OView src = mkview(PIPE_FORMAT_Z32_FLOAT,
         src_info_for(PIPE_FORMAT_Z32_FLOAT, TILE6_LINEAR, false),
         dst_info_for(PIPE_FORMAT_Z32_FLOAT, TILE6_LINEAR, false),
         kBase, 0x100000ull, 5120,
         kUbwc, 0x4000ull, 0x1000,
         kDepthBase, 0x100000ull, 5120,
         kStencilBase, 0x40000ull, 1280);
      OView dst = mkview(PIPE_FORMAT_Z32_FLOAT,
         src_info_for(PIPE_FORMAT_Z32_FLOAT, TILE6_LINEAR, false),
         dst_info_for(PIPE_FORMAT_Z32_FLOAT, TILE6_LINEAR, false),
         0x20000000ull, 0x100000ull, 5120,
         0x21000000ull, 0x8000ull, 0x2000,
         0x30000000ull, 0x100000ull, 5120,
         0x32000000ull, 0x40000ull, 1280);
      SetupIn s = {PIPE_FORMAT_Z32_FLOAT, PIPE_FORMAT_Z32_FLOAT, false, false, false, ROTATE_0};
      PassIn p = {s, src, dst, SRC_DEPTH, DST_DEPTH, 0, 1, false, &r0};
      W setup; o_r2d_setup_common(setup, s); print_section("setup", setup);
      W srcd; o_r2d_src_depth(srcd, src, 0); print_section("srcdepth", srcd);
      W dstd; o_r2d_dst_depth(dstd, dst, 0); print_section("dstdepth", dstd);
      W full; o_resolve_sysmem(full, p, info); print_section("resolve", full);
   }

   /* 9. D32S8 separate stencil pass (src_stencil / dst_stencil, no flag packets) */
   {
      print_case("resolve_d32s8_stencil");
      OView src = mkview(PIPE_FORMAT_S8_UINT,
         src_info_for(PIPE_FORMAT_S8_UINT, TILE6_LINEAR, true),
         dst_info_for(PIPE_FORMAT_S8_UINT, TILE6_LINEAR, true),
         kBase, 0x100000ull, 5120,
         kUbwc, 0x4000ull, 0x1000,
         kDepthBase, 0x100000ull, 5120,
         kStencilBase, 0x40000ull, 1280);
      OView dst = mkview(PIPE_FORMAT_S8_UINT,
         src_info_for(PIPE_FORMAT_S8_UINT, TILE6_LINEAR, true),
         dst_info_for(PIPE_FORMAT_S8_UINT, TILE6_LINEAR, true),
         0x20000000ull, 0x100000ull, 5120,
         0x21000000ull, 0x8000ull, 0x2000,
         0x30000000ull, 0x100000ull, 5120,
         0x32000000ull, 0x40000ull, 1280);
      SetupIn s = {PIPE_FORMAT_S8_UINT, PIPE_FORMAT_S8_UINT, false, false, false, ROTATE_0};
      PassIn p = {s, src, dst, SRC_STENCIL, DST_STENCIL, 0, 1, false, &r0};
      W setup; o_r2d_setup_common(setup, s); print_section("setup", setup);
      W srcs; o_r2d_src_stencil(srcs, src, 0); print_section("srcstencil", srcs);
      W dsts; o_r2d_dst_stencil(dsts, dst, 0); print_section("dststencil", dsts);
      W full; o_resolve_sysmem(full, p, info); print_section("resolve", full);
   }

   /* 10. RGBA8 linear src -> RGBA8 UBWC dst, layers 4, layer_mask 0b1010 */
   {
      print_case("resolve_multilayer_mask");
      OView src = mkview(PIPE_FORMAT_R8G8B8A8_UNORM,
         src_info_for(PIPE_FORMAT_R8G8B8A8_UNORM, TILE6_LINEAR, false),
         dst_info_for(PIPE_FORMAT_R8G8B8A8_UNORM, TILE6_LINEAR, false),
         kBase, 0x100000ull, 5120,
         0, 0, 0, 0, 0, 0, 0, 0, 0);
      OView dst = mkview(PIPE_FORMAT_R8G8B8A8_UNORM,
         src_info_for(PIPE_FORMAT_R8G8B8A8_UNORM, TILE6_LINEAR, false),
         dst_info_for(PIPE_FORMAT_R8G8B8A8_UNORM, TILE6_LINEAR, true),
         0x20000000ull, 0x80000ull, 5120,
         0x21000000ull, 0x4000ull, 0x1000,
         0, 0, 0, 0, 0, 0);
      Rect rect = {12, 20, 100, 200};
      SetupIn s = {PIPE_FORMAT_R8G8B8A8_UNORM, PIPE_FORMAT_R8G8B8A8_UNORM, true, false, false, ROTATE_0};
      PassIn p = {s, src, dst, SRC_COLOR, DST_COLOR, 0xAu, 4, false, &rect};
      W full; o_resolve_sysmem(full, p, info); print_section("resolve", full);
   }

   /* 11. RGBA8 per-layer rects */
   {
      print_case("resolve_per_layer_rect");
      OView src = mkview(PIPE_FORMAT_R8G8B8A8_UNORM,
         src_info_for(PIPE_FORMAT_R8G8B8A8_UNORM, TILE6_LINEAR, false),
         dst_info_for(PIPE_FORMAT_R8G8B8A8_UNORM, TILE6_LINEAR, false),
         kBase, 0x100000ull, 5120,
         0, 0, 0, 0, 0, 0, 0, 0, 0);
      OView dst = mkview(PIPE_FORMAT_R8G8B8A8_UNORM,
         src_info_for(PIPE_FORMAT_R8G8B8A8_UNORM, TILE6_LINEAR, false),
         dst_info_for(PIPE_FORMAT_R8G8B8A8_UNORM, TILE6_LINEAR, false),
         0x20000000ull, 0x80000ull, 5120,
         0, 0, 0, 0, 0, 0, 0, 0, 0);
      Rect rects[2] = { {0, 0, 64, 64}, {16, 32, 48, 96} };
      SetupIn s = {PIPE_FORMAT_R8G8B8A8_UNORM, PIPE_FORMAT_R8G8B8A8_UNORM, false, false, false, ROTATE_0};
      PassIn p = {s, src, dst, SRC_COLOR, DST_COLOR, 0, 2, true, rects};
      W full; o_resolve_sysmem(full, p, info); print_section("resolve", full);
   }

   /* 12. RGBA8 sRGB -> RGBA8 sRGB (srgb bit + R2D_UNORM8_SRGB ifmt) */
   {
      print_case("resolve_rgba8_srgb");
      OView src = mkview(PIPE_FORMAT_R8G8B8A8_SRGB,
         src_info_for(PIPE_FORMAT_R8G8B8A8_SRGB, TILE6_LINEAR, false),
         dst_info_for(PIPE_FORMAT_R8G8B8A8_SRGB, TILE6_LINEAR, false),
         kBase, 0x100000ull, 5120,
         0, 0, 0, 0, 0, 0, 0, 0, 0);
      OView dst = src;
      SetupIn s = {PIPE_FORMAT_R8G8B8A8_SRGB, PIPE_FORMAT_R8G8B8A8_SRGB, false, false, false, ROTATE_0};
      PassIn p = {s, src, dst, SRC_COLOR, DST_COLOR, 0, 1, false, &r0};
      W setup; o_r2d_setup_common(setup, s); print_section("setup", setup);
      W full; o_resolve_sysmem(full, p, info); print_section("resolve", full);
   }

   /* 13. unit: r2d_coords with no source coords (blt_no_coord) */
   {
      print_case("unit_coords_no_src");
      W w;
      o_r2d_coords(w, 4, 8, ~0, ~0, 32, 64);
      print_section("coords", w);
   }

   /* 13. unit: r2d_run on FD825 */
   {
      print_case("unit_run");
      W w;
      o_r2d_run(w, info);
      print_section("run", w);
   }

   return 0;
}
