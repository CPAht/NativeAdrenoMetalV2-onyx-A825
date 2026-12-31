// SPDX-License-Identifier: BSD-2-Clause-Patent
// T2.23 oracle: independent re-derivation of the four A825 tu_lrz_before_sysmem_br byte streams
// (null image / flip + fast clear / flip without fast clear / the reuse errata workaround) straight
// from the pinned Mesa pack structs. Feeds cpp/pm4-a825/tests/lrz_sysmem_br_golden_a825.hpp.
//
//   src/freedreno/vulkan/tu_lrz.cc:735-806   tu_lrz_before_sysmem_br
//   src/freedreno/vulkan/tu_lrz.cc:624-637   tu_lrz_clear_resource
//   src/freedreno/vulkan/tu_lrz.cc:113-160   tu6_emit_lrz_buffer (17 dword CRB)
//   src/freedreno/vulkan/tu_cs.h:358-361     tu_cs_emit_wfi = CP_WAIT_FOR_IDLE(0)
//   src/freedreno/common/freedreno_gpu_event.h  CACHE_CLEAN needs_seqno = false
//
// Build:
//   g++ -std=c++20 -w -I <repo>/source/nativemetal-825/cpp/pm4-a825/include \
//       -I <repo>/source/nativemetal-825/cpp/pm4-a740/third_party/mesa-registers/generated \
//       -I <repo>/source/nativemetal-825/cpp/pm4-a740/third_party/mesa-registers/generated \
//       sysmem_br_oracle.cpp -o sysmem_br_oracle
#include <cstdint>
#include <cstdio>
#include <vector>

#include "pm4_a825/mesa_a825_regs.hpp"

namespace {

std::vector<uint32_t> g_out;

constexpr uint64_t kLrzIova = 0x0000'0002'4000'0000ull;
constexpr uint64_t kFcIova = 0x0000'0002'5000'0000ull;
constexpr uint32_t kBrCurBufferOffset = 11272u; // fd_lrzfc_layout<A8XX>.br_cur_buffer
constexpr uint32_t kClear0Offset = 8252u;       // buffer[0].depth_clear_val
constexpr uint32_t kClear1Offset = 9280u;       // buffer[1].depth_clear_val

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

void lrz_buffer(bool real) {
    fd_reg_pair base[2] = {GRAS_LRZ_BUFFER_BASE(A8XX, .qword = real ? kLrzIova : 0u)};
    fd_reg_pair pitch =
        GRAS_LRZ_BUFFER_PITCH(A8XX, .pitch = real ? 256u : 0u, .array_pitch = real ? 180224u : 0u);
    fd_reg_pair fc[2] = {A6XX_GRAS_LRZ_FAST_CLEAR_BUFFER_BASE(.qword = real ? kFcIova : 0u)};
    fd_reg_pair depth = GRAS_LRZ_DEPTH_BUFFER_INFO(
        A8XX, .depth_format = static_cast<a6xx_depth_format>(real ? 3u : 0u));
    fd_reg_pair cb = GRAS_LRZ_CB_CNTL(A8XX, .double_buffer_pitch = real ? 180224u : 0u);
    fd_reg_pair slice = GRAS_LRZ_BUFFER_SLICE_PITCH(A8XX, .dword = real ? 90112u : 0u);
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

void clear_resource() {
    const uint32_t body[3] = {
        CP_EVENT_WRITE7_0_EVENT(DUMMY_EVENT) | CP_EVENT_WRITE7_0_CLEAR_LRZ_RESOURCE,
        static_cast<uint32_t>(kFcIova & 0xFFFFFFFFu),
        static_cast<uint32_t>(kFcIova >> 32),
    };
    pkt7(CP_EVENT_WRITE7, body, 3u);
}

void view_info() {
    fd_reg_pair v =
        A6XX_GRAS_LRZ_VIEW_INFO(.base_layer = 0u, .layer_count = 1u, .base_mip_level = 0u);
    const uint32_t one[1] = {static_cast<uint32_t>(v.value)};
    pkt4(v.reg, one, 1u);
}

void depth_clear(float value) {
    fd_reg_pair r = GRAS_LRZ_DEPTH_CLEAR(A8XX, .gras_lrz_depth_clear = value);
    const uint32_t one[1] = {static_cast<uint32_t>(r.value)};
    pkt4(r.reg, one, 1u);
}

void mem_to_reg(uint64_t iova) {
    const uint32_t body[3] = {CP_MEM_TO_REG_0_REG(GRAS_LRZ_DEPTH_CLEAR(A8XX).reg),
                              static_cast<uint32_t>(iova & 0xFFFFFFFFu),
                              static_cast<uint32_t>(iova >> 32)};
    pkt7(CP_MEM_TO_REG, body, 3u);
}

// tu_lrz.cc:775-795, payloads verbatim: (br, br, 2, if_dwords + 1)
void cond_exec_workaround() {
    const uint64_t br = kFcIova + kBrCurBufferOffset;
    const uint32_t cond[6] = {static_cast<uint32_t>(br & 0xFFFFFFFFu),
                              static_cast<uint32_t>(br >> 32),
                              static_cast<uint32_t>(br & 0xFFFFFFFFu),
                              static_cast<uint32_t>(br >> 32), 2u, 5u};
    pkt7(CP_COND_EXEC, cond, 6u);
    mem_to_reg(kFcIova + kClear1Offset);
    const uint32_t zeros[4] = {0u, 0u, 0u, 0u};
    pkt7(CP_NOP, zeros, 4u);
    mem_to_reg(kFcIova + kClear0Offset);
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
    // A) no LRZ image: the null CRB and nothing else
    lrz_buffer(false);
    dump("kGoldenLrzBrNull", 17u);

    // B) flip + fast clear: clear_resource 4 + buffer 17 + view 2 + flip 2 + depth clear 2
    clear_resource();
    lrz_buffer(true);
    view_info();
    event7(LRZ_FLIP_BUFFER);
    depth_clear(1.0f);
    dump("kGoldenLrzBrFlipFast", 27u);

    // C) flip without fast clear: ... + flip 2, no GRAS_LRZ_DEPTH_CLEAR
    clear_resource();
    lrz_buffer(true);
    view_info();
    event7(LRZ_FLIP_BUFFER);
    dump("kGoldenLrzBrFlipNoFc", 25u);

    // D) reuse: the errata workaround, and no flip at all
    //    clear_resource 4 + buffer 17 + view 2 + CACHE_CLEAN 2 + WFI 1 + CP_WAIT_FOR_ME 1
    //    + CP_COND_EXEC 7 + CP_MEM_TO_REG 4 + CP_NOP(4) 5 + CP_MEM_TO_REG 4 = 47
    clear_resource();
    lrz_buffer(true);
    view_info();
    event7(CACHE_CLEAN);
    pkt7(CP_WAIT_FOR_IDLE, nullptr, 0u);
    pkt7(CP_WAIT_FOR_ME, nullptr, 0u);
    cond_exec_workaround();
    dump("kGoldenLrzBrReuse", 47u);
    return 0;
}
