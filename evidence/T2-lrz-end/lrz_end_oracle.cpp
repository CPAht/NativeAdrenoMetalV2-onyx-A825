// SPDX-License-Identifier: BSD-2-Clause-Patent
// T2.22 oracle: independent re-derivation of the two A825 LRZ end-side byte streams --
// tu_lrz_before_tile (31 dwords) and tu_lrz_tiling_end (29 dwords) -- straight from the pinned
// Mesa pack structs. Used to generate cpp/pm4-a825/tests/lrz_end_golden_a825.hpp.
//
// Sources mirrored (Mesa 85fda3b36405):
//   src/freedreno/vulkan/tu_lrz.cc:700-735    tu_lrz_before_tile
//   src/freedreno/vulkan/tu_lrz.cc:808-856    tu_lrz_tiling_end
//   src/freedreno/vulkan/tu_lrz.cc:113-160    tu6_emit_lrz_buffer (17-dword CRB, also the null one)
//   src/freedreno/vulkan/tu_lrz.cc:161-196    tu6_write_lrz_reg + tu6_write_lrz_cntl (A7XX+ split)
//   src/freedreno/vulkan/tu_lrz.cc:196-214    tu6_disable_lrz_via_depth_view (the invalid view)
//   src/freedreno/tu_cs.h                     tu7_set_pred_bit (CP_REG_TEST 3 payload)
//
// Build: g++ -std=c++20 -w -I <repo>/source/nativemetal-825/cpp/pm4-a825/include \
//                 -I <repo>/source/nativemetal-825/cpp/pm4-a740/third_party/mesa-registers/generated \
//                 lrz_end_oracle.cpp -o lrz_end_oracle
// Run:   ./lrz_end_oracle > lrz_end_golden_a825.hpp
#include <cstdint>
#include <cstdio>
#include <vector>

#include "pm4_a825/mesa_a825_regs.hpp"

namespace {

std::vector<uint32_t> g_out;

constexpr uint64_t kLrzIova = 0x0000'0002'4000'0000ull;
constexpr uint64_t kFcIova = 0x0000'0002'5000'0000ull;
constexpr uint32_t kPitchField = 256u;        // lrz_pitch * 2 bytes (already in 64 B units: 4)
constexpr uint32_t kArrayPitch = 180224u;
constexpr uint32_t kDoubleBufferPitch = 180224u;
constexpr uint32_t kSlicePitch = 90112u;

void pkt7(uint32_t opcode, const uint32_t *body, uint32_t n) {
    g_out.push_back(pm4_pkt7_hdr(static_cast<uint8_t>(opcode), static_cast<uint16_t>(n)));
    for (uint32_t i = 0; i < n; i++) g_out.push_back(body[i]);
}

void pkt4(uint32_t reg, const uint32_t *vals, uint32_t n) {
    g_out.push_back(pm4_pkt4_hdr(static_cast<uint16_t>(reg), static_cast<uint16_t>(n)));
    for (uint32_t i = 0; i < n; i++) g_out.push_back(vals[i]);
}

void event7(uint32_t event) {
    const uint32_t body[1] = {
        CP_EVENT_WRITE7_0_EVENT(static_cast<vgt_event_type>(event)) |
            CP_EVENT_WRITE7_0_WRITE_SRC(EV_WRITE_USER_32B) |
            CP_EVENT_WRITE7_0_WRITE_DST(EV_DST_RAM),
    };
    pkt7(CP_EVENT_WRITE7, body, 1u);
}

// tu6_emit_lrz_buffer: 8 (reg, value) pairs. The null image passes an all-zero plan.
void lrz_buffer(bool real) {
    fd_reg_pair base[2] = {GRAS_LRZ_BUFFER_BASE(A8XX, .qword = real ? kLrzIova : 0u)};
    fd_reg_pair pitch = GRAS_LRZ_BUFFER_PITCH(
        A8XX, .pitch = real ? kPitchField : 0u, .array_pitch = real ? kArrayPitch : 0u);
    fd_reg_pair fc[2] = {A6XX_GRAS_LRZ_FAST_CLEAR_BUFFER_BASE(.qword = real ? kFcIova : 0u)};
    fd_reg_pair depth = GRAS_LRZ_DEPTH_BUFFER_INFO(
        A8XX, .depth_format = static_cast<a6xx_depth_format>(real ? 3u : 0u));
    fd_reg_pair cb =
        GRAS_LRZ_CB_CNTL(A8XX, .double_buffer_pitch = real ? kDoubleBufferPitch : 0u);
    fd_reg_pair slice = GRAS_LRZ_BUFFER_SLICE_PITCH(A8XX, .dword = real ? kSlicePitch : 0u);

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
    pkt7(CP_CONTEXT_REG_BUNCH, pairs, 16u);
}

// tu_lrz.cc:722-733: CB_ENABLED { FIRST_TILE { FD_LRZ_FLIP } }, nested 3-dword brackets.
void nested_flip() {
    const uint32_t outer[2] = {
        CP_COND_REG_EXEC_0_MODE(PRED_TEST) | CP_COND_REG_EXEC_0_PRED_BIT(2u), // TU_PREDICATE_CB_ENABLED
        5u};
    pkt7(CP_COND_REG_EXEC, outer, 2u);
    const uint32_t inner[2] = {
        CP_COND_REG_EXEC_0_MODE(PRED_TEST) | CP_COND_REG_EXEC_0_PRED_BIT(5u), // TU_PREDICATE_FIRST_TILE
        2u};
    pkt7(CP_COND_REG_EXEC, inner, 2u);
    event7(LRZ_FLIP_BUFFER);
}

// tu7_set_pred_bit(bit, val): CP_REG_TEST(3) [PRED_UPDATE|SKIP_WAIT_FOR_ME, mask, val?mask:0]
void set_pred_bit(uint32_t bit, bool val) {
    const uint32_t mask = 1u << bit;
    const uint32_t body[3] = {A6XX_CP_REG_TEST_0_PRED_UPDATE | A6XX_CP_REG_TEST_0_SKIP_WAIT_FOR_ME,
                              mask, val ? mask : 0u};
    pkt7(CP_REG_TEST, body, 3u);
}

void view_info() {
    fd_reg_pair v = A6XX_GRAS_LRZ_VIEW_INFO(.base_layer = 0u, .layer_count = 1u,
                                            .base_mip_level = 0u);
    const uint32_t one[1] = {static_cast<uint32_t>(v.value)};
    pkt4(v.reg, one, 1u);
}

void view_info_invalid() {
    fd_reg_pair v = A6XX_GRAS_LRZ_VIEW_INFO(.base_layer = 0x7ffu, .layer_count = 0x7ffu,
                                            .base_mip_level = 0xfu);
    const uint32_t one[1] = {static_cast<uint32_t>(v.value)};
    pkt4(v.reg, one, 1u);
}

void lrz_cntl(bool enable, bool fc_enable, bool disable_on_wrong_dir) {
    // tu6_write_lrz_cntl(A7XX+): CNTL with the two moved-out bits cleared, then CNTL2.
    fd_reg_pair cntl = GRAS_LRZ_CNTL(A8XX, .enable = enable, .lrz_write = false,
                                     .z_write_enable = false, .z_bounds_enable = false,
                                     .dir = (a6xx_lrz_dir_status)0, .dir_write = false,
                                     .z_func = FUNC_NEVER);
    fd_reg_pair cntl2 =
        GRAS_LRZ_CNTL2(A8XX, .disable_on_wrong_dir = disable_on_wrong_dir, .fc_enable = fc_enable);
    const uint32_t one[1] = {static_cast<uint32_t>(cntl.value)};
    pkt4(cntl.reg, one, 1u);
    const uint32_t two[1] = {static_cast<uint32_t>(cntl2.value)};
    pkt4(cntl2.reg, two, 1u);
}

void dump(const char *name, uint32_t expected) {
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
    // A) tu_lrz_before_tile: real image, dir tracking, no reuse -> buffer 17 + flip 8 + pred 4 + view 2
    lrz_buffer(true);
    nested_flip();
    set_pred_bit(5u, false);
    view_info();
    dump("kGoldenLrzBeforeTile", 31u);

    // B) tu_lrz_before_tile with reuse_previous_state: no flip -> 17 + 4 + 2
    lrz_buffer(true);
    set_pred_bit(5u, false);
    view_info();
    dump("kGoldenLrzBeforeTileReuse", 23u);

    // C) tu_lrz_before_tile without an LRZ image: the null CRB and nothing else
    lrz_buffer(false);
    dump("kGoldenLrzBeforeTileNull", 17u);

    // D) tu_lrz_tiling_end, fast_clear + dir + disable_for_next_rp:
    //    buffer 17 + view 2 + CNTL 4 + invalid view 2 + LRZ_CLEAR 2 + LRZ_FLUSH 2 = 29
    lrz_buffer(true);
    view_info();
    lrz_cntl(true, true, true);
    view_info_invalid();
    event7(LRZ_CLEAR);
    event7(LRZ_CACHE_FLUSH);
    dump("kGoldenLrzTilingEnd", 29u);

    // E) tu_lrz_tiling_end with neither fast_clear nor dir: CNTL(enable = 0) + flush = 6
    lrz_cntl(false, false, false);
    event7(LRZ_CACHE_FLUSH);
    dump("kGoldenLrzTilingEndBare", 6u);

    // F) tu_lrz_tiling_end, dir only (no fast clear), no disable: 17 + 2 + 4 + 2 = 25
    lrz_buffer(true);
    view_info();
    lrz_cntl(true, false, true);
    event7(LRZ_CACHE_FLUSH);
    dump("kGoldenLrzTilingEndDirFlush", 25u);

    // G) tu_lrz_tiling_end, fast clear without dir tracking: buffer 17 + CNTL 4 + flush 2 = 23.
    //    The view is only written when direction tracking is on, so the CNTL2.fc_enable = 1 is the
    //    only thing that survives of fast clear here -- which is exactly why this case exists.
    lrz_buffer(true);
    lrz_cntl(true, true, false);
    event7(LRZ_CACHE_FLUSH);
    dump("kGoldenLrzTilingEndFcOnly", 23u);
    return 0;
}
