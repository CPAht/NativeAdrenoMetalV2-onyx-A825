// SPDX-License-Identifier: BSD-2-Clause-Patent
// Oracle for T2.13: the A825 texture-side descriptor load path (tu6_emit_load_state) and the PS
// sampler prefetch, encoded with Mesa 85fda3b36405's own macros.
//
// The walk below is transcribed from tu_pipeline.cc:129-260 (tu6_emit_load_state) and the per-binding
// packet counts from tu_pipeline.cc:59-104 (tu6_load_state_size). Two separate Mesa functions, kept
// in sync by hand upstream -- so the `# size=` line printed here is an independent check of the C++
// module's step count.
//
// Build (from the repository root):
//   cd evidence/T2-tex-load
//   g++ -std=c++20 -w -I ../../source/nativemetal-825/cpp/pm4-a740/third_party/mesa-registers/generated \
//       tex_load_oracle.cpp -o /tmp/tex_load_oracle && /tmp/tex_load_oracle > tex-load-golden.txt
#include <bit>
#include <cstdint>
#include <cstdio>
#include <vector>

static constexpr inline uint32_t fui(float f) { return std::bit_cast<uint32_t>(f); }

struct fd_reg_pair {
    uint32_t reg;
    uint64_t value;
    void *bo;
    bool is_address;
    uint32_t bo_offset;
    uint32_t bo_shift;
    uint32_t bo_low;
};

#ifndef TU_CS_H
#define TU_CS_H 1
#endif
#ifndef FD_NO_DEPRECATED_PACK
#define FD_NO_DEPRECATED_PACK 1
#endif
#ifndef __bo_type
#define __bo_type void *
#endif

#include "adreno_common.xml.h"
#include "adreno_pm4.xml.h"
#include "a6xx_enums.xml.h"
#include "a7xx_enums.xml.h"
#include "a8xx_enums.xml.h"
#include "a6xx.xml.h"
#include "a6xx-pack.xml.h"
#include "freedreno_pm4.h"

namespace {

// mesa_shader_stage order.
enum Stage { V, HS, DS, GS, F, CS, STAGE_COUNT };
constexpr unsigned kStageBit[STAGE_COUNT] = {1u << 0, 1u << 1, 1u << 2,
                                            1u << 3, 1u << 4, 1u << 5};
constexpr unsigned kMaxStages = 6;

enum DType {
    STORAGE_BUFFER,
    STORAGE_BUFFER_DYNAMIC,
    STORAGE_IMAGE,
    STORAGE_TEXEL_BUFFER,
    ACCEL_STRUCT,
    SAMPLER,
    SAMPLED_IMAGE,
    UNIFORM_TEXEL,
    UNIFORM_BUFFER,
    UNIFORM_BUFFER_DYNAMIC,
    COMBINED,
    BLOCK_MATCH,
    INPUT_ATTACHMENT,
    INLINE_UNIFORM,
    MUTABLE,
};

struct Binding {
    DType type;
    unsigned array_size;
    unsigned offset_bytes;
    unsigned size_bytes;
    unsigned stages;
    unsigned dynamic_offset_offset;
};

struct SetLayout {
    std::vector<Binding> bindings;
    bool has_variable_descriptors = false;
};

struct Layout {
    std::vector<SetLayout> sets;
    unsigned active_desc_sets = 0;
    unsigned active_stages = 0;
    unsigned dynamic_offsets[8] = {0};
    int reserved_set_idx = -1;
};

struct Cs {
    std::vector<uint32_t> words;
    void pkt4(uint32_t reg, const uint32_t *vals, unsigned n) {
        words.push_back(pm4_pkt4_hdr(reg, n));
        for (unsigned i = 0; i < n; ++i) words.push_back(vals[i]);
    }
    void pkt7(uint32_t opcode, uint32_t w0, uint64_t qw) {
        words.push_back(pm4_pkt7_hdr(opcode, 3));
        words.push_back(w0);
        words.push_back(static_cast<uint32_t>(qw));
        words.push_back(static_cast<uint32_t>(qw >> 32));
    }
};

unsigned stage2opcode(unsigned st) {
    // tu6_stage2opcode
    return (st == F || st == CS) ? CP_LOAD_STATE6_FRAG : CP_LOAD_STATE6_GEOM;
}

// tu6_emit_load_state's emit_load_state
void emit_load_state(Cs &cs, unsigned opcode, enum a6xx_state_type type, enum a6xx_state_block sb,
                     unsigned base, unsigned offset, unsigned count) {
    cs.pkt7(opcode,
            CP_LOAD_STATE6_0_STATE_TYPE(type) | CP_LOAD_STATE6_0_STATE_SRC(SS6_BINDLESS) |
                CP_LOAD_STATE6_0_STATE_BLOCK(sb) |
                CP_LOAD_STATE6_0_NUM_UNIT(count < 1024u - 1u ? count : 1024u - 1u),
            static_cast<uint64_t>(offset) | (static_cast<uint64_t>(base) << 28));
}

// tu6_load_state_size: the number of packets Mesa budgets for this layout.
unsigned load_state_size(const Layout &l) {
    unsigned total = 0;
    for (unsigned i = 0; i < l.sets.size(); ++i) {
        if (!(l.active_desc_sets & (1u << i))) continue;
        const SetLayout &set = l.sets[i];
        for (const Binding &b : set.bindings) {
            unsigned stages = l.active_stages & b.stages;
            unsigned stage_count = __builtin_popcount(stages);
            if (!b.array_size) continue;
            switch (b.type) {
            case STORAGE_BUFFER:
            case STORAGE_BUFFER_DYNAMIC:
            case STORAGE_IMAGE:
            case STORAGE_TEXEL_BUFFER:
            case ACCEL_STRUCT:
                if (stage_count) total += 1;
                break;
            case SAMPLER:
            case SAMPLED_IMAGE:
            case UNIFORM_TEXEL:
            case UNIFORM_BUFFER:
            case UNIFORM_BUFFER_DYNAMIC:
                total += stage_count;
                break;
            case COMBINED:
            case BLOCK_MATCH:
                total += stage_count * b.array_size * 2;
                break;
            default:
                break;
            }
        }
    }
    return total;
}

unsigned emitted_packets(const Layout &l) {
    unsigned n = 0;
    for (unsigned i = 0; i < l.sets.size(); ++i) {
        if (!(l.active_desc_sets & (1u << i))) continue;
        const SetLayout &set = l.sets[i];
        for (unsigned j = 0; j < set.bindings.size(); ++j) {
            const Binding &b = set.bindings[j];
            unsigned stages = l.active_stages & b.stages;
            if (!b.array_size) continue;
            if (j + 1 == set.bindings.size() && set.has_variable_descriptors) continue;
            if (!stages) continue;
            switch (b.type) {
            case STORAGE_BUFFER:
            case STORAGE_IMAGE:
            case STORAGE_TEXEL_BUFFER:
            case ACCEL_STRUCT:
            case STORAGE_BUFFER_DYNAMIC:
                if (stages & ~kStageBit[CS]) n += 1;
                if (stages & kStageBit[CS]) n += 1;
                break;
            case SAMPLER:
            case SAMPLED_IMAGE:
            case UNIFORM_TEXEL:
                n += __builtin_popcount(stages);
                break;
            case UNIFORM_BUFFER:
            case UNIFORM_BUFFER_DYNAMIC:
                n += __builtin_popcount(stages);
                break;
            case COMBINED:
            case BLOCK_MATCH:
                n += __builtin_popcount(stages) * b.array_size * 2;
                break;
            default:
                break;
            }
        }
    }
    return n;
}

void walk(const Layout &l, Cs &cs) {
    for (unsigned i = 0; i < l.sets.size(); ++i) {
        if (!(l.active_desc_sets & (1u << i))) continue;
        const SetLayout &set = l.sets[i];
        for (unsigned j = 0; j < set.bindings.size(); ++j) {
            const Binding &b = set.bindings[j];
            unsigned base = i;
            unsigned offset = b.offset_bytes / 4;
            unsigned stages = l.active_stages & b.stages;
            unsigned count = b.array_size;
            if (j + 1 == set.bindings.size() && set.has_variable_descriptors) continue;
            if (count == 0 || stages == 0) continue;
            if (b.type == STORAGE_BUFFER_DYNAMIC || b.type == UNIFORM_BUFFER_DYNAMIC) {
                base = static_cast<unsigned>(l.reserved_set_idx);
                offset = (l.dynamic_offsets[i] + b.dynamic_offset_offset) / 4;
            }
            switch (b.type) {
            case STORAGE_BUFFER:
            case STORAGE_BUFFER_DYNAMIC:
            case STORAGE_IMAGE:
            case STORAGE_TEXEL_BUFFER:
            case ACCEL_STRUCT: {
                unsigned mul = b.size_bytes / (16 * 4);
                if (stages & ~kStageBit[CS]) {
                    emit_load_state(cs, CP_LOAD_STATE6, ST6_SHADER, SB6_UAV, base, offset,
                                    count * mul);
                }
                if (stages & kStageBit[CS]) {
                    emit_load_state(cs, CP_LOAD_STATE6_FRAG, ST6_UAV, SB6_CS_SHADER, base, offset,
                                    count * mul);
                }
                break;
            }
            case SAMPLER:
            case SAMPLED_IMAGE:
            case UNIFORM_TEXEL:
                for (unsigned st = 0; st < STAGE_COUNT; ++st) {
                    if (!(stages & kStageBit[st])) continue;
                    emit_load_state(cs, stage2opcode(st), b.type == SAMPLER ? ST6_SHADER : ST6_CONSTANTS,
                                    static_cast<a6xx_state_block>(SB6_VS_TEX + st), base, offset,
                                    count);
                }
                break;
            case UNIFORM_BUFFER:
            case UNIFORM_BUFFER_DYNAMIC:
                for (unsigned st = 0; st < STAGE_COUNT; ++st) {
                    if (!(stages & kStageBit[st])) continue;
                    emit_load_state(cs, stage2opcode(st), ST6_UBO,
                                    static_cast<a6xx_state_block>(SB6_VS_SHADER + st), base, offset,
                                    count);
                }
                break;
            case COMBINED:
            case BLOCK_MATCH:
                for (unsigned st = 0; st < STAGE_COUNT; ++st) {
                    if (!(stages & kStageBit[st])) continue;
                    for (unsigned e = 0; e < count; ++e) {
                        unsigned tex_offset = offset + 2 * e * 16;
                        unsigned sam_offset = offset + (2 * e + 1) * 16;
                        emit_load_state(cs, stage2opcode(st), ST6_CONSTANTS,
                                        static_cast<a6xx_state_block>(SB6_VS_TEX + st), base,
                                        tex_offset, 1);
                        emit_load_state(cs, stage2opcode(st), ST6_SHADER,
                                        static_cast<a6xx_state_block>(SB6_VS_TEX + st), base,
                                        sam_offset, 1);
                    }
                }
                break;
            default:
                break;
            }
        }
    }
}

void dump_words(const char *name, const Cs &cs) {
    std::printf("case %s\n", name);
    std::printf("  as_emitted words=%zu\n", cs.words.size());
    std::printf("   ");
    for (size_t i = 0; i < cs.words.size(); ++i) {
        std::printf(" %08x", cs.words[i]);
        if ((i % 4) == 3 && i + 1 < cs.words.size()) std::printf("\n   ");
    }
    std::printf("\n");
}

void dump_layout(const char *name, const Layout &l) {
    Cs cs;
    walk(l, cs);
    std::printf("# %s: size=%u packets=%u\n", name, load_state_size(l), emitted_packets(l));
    dump_words(name, cs);
}

} // namespace

int main() {
    // 1. SSBO array with compute + graphics: one graphics packet, one compute packet.
    {
        Layout l;
        SetLayout s0;
        s0.bindings.push_back({STORAGE_BUFFER, 4, 0, 64, 0x1f | kStageBit[CS], 0});
        l.sets = {s0};
        l.active_desc_sets = 1;
        l.active_stages = 0x1f | kStageBit[CS];
        dump_layout("uav_graphics_and_compute", l);
    }
    // 2. 256-byte descriptors: mul = 256/64 = 4, array 3 -> count 12.
    {
        Layout l;
        SetLayout s0;
        s0.bindings.push_back({STORAGE_IMAGE, 3, 0x40, 256, kStageBit[V] | kStageBit[F], 0});
        l.sets = {s0};
        l.active_desc_sets = 1;
        l.active_stages = kStageBit[V] | kStageBit[F];
        dump_layout("uav_mul4_array3", l);
    }
    // 3. Sampled image: ST6_CONSTANTS, one packet per stage, TEX block per stage.
    {
        Layout l;
        SetLayout s0;
        s0.bindings.push_back({SAMPLED_IMAGE, 5, 0x100, 64, kStageBit[V] | kStageBit[F], 0});
        l.sets = {s0};
        l.active_desc_sets = 1;
        l.active_stages = kStageBit[V] | kStageBit[F];
        dump_layout("sampled_image_per_stage", l);
    }
    // 4. Sampler uses ST6_SHADER on the same TEX block.
    {
        Layout l;
        SetLayout s0;
        s0.bindings.push_back({SAMPLER, 2, 0x80, 64, kStageBit[F] | kStageBit[CS], 0});
        l.sets = {s0};
        l.active_desc_sets = 1;
        l.active_stages = kStageBit[F] | kStageBit[CS];
        dump_layout("sampler_per_stage", l);
    }
    // 5. Combined image sampler: 2 packets per element per stage.
    {
        Layout l;
        SetLayout s0;
        s0.bindings.push_back({COMBINED, 2, 0x200, 128, kStageBit[F], 0});
        l.sets = {s0};
        l.active_desc_sets = 1;
        l.active_stages = kStageBit[F];
        dump_layout("combined_image_sampler", l);
    }
    // 6. UBO: ST6_UBO + per-stage SHADER block (not the TEX block).
    {
        Layout l;
        SetLayout s0;
        s0.bindings.push_back({UNIFORM_BUFFER, 1, 0x300, 64, kStageBit[V] | kStageBit[F] | kStageBit[CS], 0});
        l.sets = {s0};
        l.active_desc_sets = 1;
        l.active_stages = kStageBit[V] | kStageBit[F] | kStageBit[CS];
        dump_layout("ubo_per_stage", l);
    }
    // 7. Dynamic SSBO: base swaps to the reserved set, offset gains the per-draw dynamic offset.
    {
        Layout l;
        SetLayout s0;
        s0.bindings.push_back({STORAGE_BUFFER_DYNAMIC, 2, 0x20, 64, kStageBit[F], 0x20});
        l.sets = {s0};
        l.active_desc_sets = 1;
        l.active_stages = kStageBit[F];
        l.reserved_set_idx = 6;
        l.dynamic_offsets[0] = 0x100;
        dump_layout("dynamic_ssbo_reserved_set", l);
    }
    // 8. Skips: inactive set, variable last binding, input attachment, inactive stage.
    {
        Layout l;
        SetLayout s0, s1;
        s0.bindings.push_back({STORAGE_BUFFER, 2, 0, 64, kStageBit[V], 0});
        s0.bindings.push_back({INPUT_ATTACHMENT, 2, 0x100, 64, kStageBit[F], 0});
        s0.bindings.push_back({SAMPLED_IMAGE, 4, 0x200, 64, kStageBit[F], 0}); // variable last
        s0.has_variable_descriptors = true;
        s1.bindings.push_back({SAMPLER, 1, 0, 64, kStageBit[F], 0}); // set 1 not active
        l.sets = {s0, s1};
        l.active_desc_sets = 1;
        l.active_stages = kStageBit[V] | kStageBit[F];
        dump_layout("skips_variable_input_inactive_set", l);
    }
    // 9. A sub-descriptor UAV stride makes mul 0: Mesa still emits a NUM_UNIT=0 packet, this repo
    //    deliberately skips it (a zero-length load is a no-op and our loader refuses count 0).
    {
        Layout l;
        SetLayout s0;
        s0.bindings.push_back({STORAGE_BUFFER, 3, 0, 32, kStageBit[V], 0});
        l.sets = {s0};
        l.active_desc_sets = 1;
        l.active_stages = kStageBit[V];
        Cs cs;
        walk(l, cs);
        std::printf("# zero_mul: size=%u packets=%u words=%zu (count 0 packet deliberately NOT emitted)\n",
                    load_state_size(l), emitted_packets(l), cs.words.size());
        std::printf("case zero_mul_skipped\n  as_emitted words=0\n   \n");
        std::printf("# zero_mul: mesa_words=%zu (documents the deviation)\n", cs.words.size());
    }
    // 10. PS sampler prefetch: CNTL + 2 CMDs, then 2 INDEX words (A7XX- CMD field layout).
    {
        Cs cs;
        const unsigned n = 2;
        const struct fd_reg_pair cntl =
            pack_A6XX_SP_PS_INITIAL_TEX_LOAD_CNTL({.count = n,
                                                  .ij_write_disable = true,
                                                  .endofquad = false,
                                                  .constslotid = 0x1ff,
                                                  .constslotid4coord = 0x1ff});
        std::vector<uint32_t> load;
        load.push_back(static_cast<uint32_t>(cntl.value));
        std::vector<struct fd_reg_pair> cmds;
        cmds.push_back(__SP_PS_INITIAL_TEX_LOAD_CMD<A8XX>(
            0, {.src = 0x7f, .samp_id = 0x5, .tex_id = 0x3, .dst = 0x21, .wrmask = 0x3,
                .half = true, .bindless = true, .cmd = TEX_PREFETCH_SAM}));
        cmds.push_back(__SP_PS_INITIAL_TEX_LOAD_CMD<A8XX>(
            1, {.src = 0x10, .samp_id = 0x01, .tex_id = 0x6, .dst = 0x04, .wrmask = 0xf,
                .half = false, .bindless = true, .cmd = TEX_PREFETCH_SAM}));
        for (const auto &c : cmds) load.push_back(static_cast<uint32_t>(c.value));
        cs.pkt4(REG_A6XX_SP_PS_INITIAL_TEX_LOAD_CNTL, load.data(),
                static_cast<unsigned>(load.size()));
        const uint32_t index[2] = {
            A6XX_SP_PS_INITIAL_TEX_INDEX_CMD_SAMP_ID(0x1234) |
                A6XX_SP_PS_INITIAL_TEX_INDEX_CMD_TEX_ID(0x5678),
            A6XX_SP_PS_INITIAL_TEX_INDEX_CMD_SAMP_ID(0x0002) |
                A6XX_SP_PS_INITIAL_TEX_INDEX_CMD_TEX_ID(0x0003),
        };
        cs.pkt4(REG_A6XX_SP_PS_INITIAL_TEX_INDEX_CMD(0), index, 2);
        std::printf("# ps_prefetch_two: packets=2 words=%zu\n", cs.words.size());
        dump_words("ps_prefetch_two", cs);
    }
    // 11. Prefetch with max fields in the 5-bit SAMP_ID / 3-bit TEX_ID range.
    {
        Cs cs;
        const struct fd_reg_pair cntl =
            pack_A6XX_SP_PS_INITIAL_TEX_LOAD_CNTL({.count = 1,
                                                  .ij_write_disable = false,
                                                  .endofquad = true,
                                                  .constslotid = 0x1ff,
                                                  .constslotid4coord = 0x1ff});
        const struct fd_reg_pair cmd = __SP_PS_INITIAL_TEX_LOAD_CMD<A8XX>(
            0, {.src = 0, .samp_id = 0x7, .tex_id = 0x7, .dst = 0x3f, .wrmask = 0xf,
                .half = false, .bindless = false, .cmd = TEX_PREFETCH_SAM});
        const uint32_t load[2] = {static_cast<uint32_t>(cntl.value),
                                 static_cast<uint32_t>(cmd.value)};
        cs.pkt4(REG_A6XX_SP_PS_INITIAL_TEX_LOAD_CNTL, load, 2);
        const uint32_t index[1] = {A6XX_SP_PS_INITIAL_TEX_INDEX_CMD_SAMP_ID(0xffffu) |
                                   A6XX_SP_PS_INITIAL_TEX_INDEX_CMD_TEX_ID(0xffffu)};
        cs.pkt4(REG_A6XX_SP_PS_INITIAL_TEX_INDEX_CMD(0), index, 1);
        std::printf("# ps_prefetch_field_edges: packets=2 words=%zu\n", cs.words.size());
        dump_words("ps_prefetch_field_edges", cs);
    }
    return 0;
}
