#include <cstdio>
#include "common/freedreno_dev_info.h"
#include "common/fd6_gmem_cache.h"
int main() {
    struct fd_dev_id id = {};
    id.chip_id = 0x44030000u;
    const struct fd_dev_info *info = fd_dev_info_raw(&id);
    if (!info) { printf("no dev info\n"); return 1; }
    printf("chip=%d num_ccu=%u num_slices=%u tile_align=%ux%u tile_max=%ux%u vsc=%u cs_shared=%u gmem_align=%ux%u\n",
        (int)info->chip, info->num_ccu, info->num_slices, info->tile_align_w, info->tile_align_h,
        info->tile_max_w, info->tile_max_h, info->num_vsc_pipes, info->cs_shared_mem_size,
        info->gmem_align_w, info->gmem_align_h);
    printf("props: sysmem cc=%u dc=%u attr=%u pos=%u bvpos=%u\n", info->props.sysmem_per_ccu_color_cache_size,
        info->props.sysmem_per_ccu_depth_cache_size, info->props.sysmem_vpc_attr_buf_size,
        info->props.sysmem_vpc_pos_buf_size, info->props.sysmem_vpc_bv_pos_buf_size);
    printf("props: gmem cc=%u dc=%u attr=%u pos=%u bvpos=%u frac c=%u d=%u\n", info->props.gmem_per_ccu_color_cache_size,
        info->props.gmem_per_ccu_depth_cache_size, info->props.gmem_vpc_attr_buf_size,
        info->props.gmem_vpc_pos_buf_size, info->props.gmem_vpc_bv_pos_buf_size,
        info->props.gmem_ccu_color_cache_fraction, info->props.gmem_ccu_depth_cache_fraction);
    const unsigned gmems[2] = {0x260000u, 0x200000u};
    for (unsigned gi = 0; gi < 2; gi++) { const unsigned gmem = gmems[gi];
        struct fd6_gmem_config g = {}, s = {};
        unsigned usable = fd6_calc_gmem_cache_offsets(info, gmem, &g, &s);
        printf("gmem=%u -> usable_gmem=%u (0x%x)\n", gmem, usable, usable);
        printf("  gmem: depth_ccu_off=%u color_ccu_off=%u vpc_attr_off=%u/%u vpc_pos_off=%u/%u vpc_bvpos_off=%u/%u dcsz=%u ccsz=%u\n",
            g.depth_ccu_offset, g.color_ccu_offset, g.vpc_attr_buf_offset, g.vpc_attr_buf_size,
            g.vpc_pos_buf_offset, g.vpc_pos_buf_size, g.vpc_bv_pos_buf_offset, g.vpc_bv_pos_buf_size,
            g.depth_cache_size, g.color_cache_size);
        printf("  sysmem: depth_ccu_off=%u color_ccu_off=%u vpc_attr_off=%u/%u vpc_pos_off=%u/%u vpc_bvpos_off=%u/%u dcsz=%u ccsz=%u usable_sysmem=%u\n",
            s.depth_ccu_offset, s.color_ccu_offset, s.vpc_attr_buf_offset, s.vpc_attr_buf_size,
            s.vpc_pos_buf_offset, s.vpc_pos_buf_size, s.vpc_bv_pos_buf_offset, s.vpc_bv_pos_buf_size,
            s.depth_cache_size, s.color_cache_size, usable);
    }
    return 0;
}
