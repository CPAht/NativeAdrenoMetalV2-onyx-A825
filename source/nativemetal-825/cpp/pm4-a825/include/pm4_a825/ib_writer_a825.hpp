// SPDX-License-Identifier: BSD-2-Clause-Patent
// Adreno 825 (onyx / SM8735 / 0x44030000) PM4 IB writer — S5 emitter foundation.
//
// Bounds-checked, segment-splitting IB writer for the A825 sysmem/blit path.
// It reuses only generic PM4 packet encoding helpers from the pinned Mesa headers
// (pm4_pkt4_hdr / pm4_pkt7_hdr, CP_* enum opcodes) and the A8XX pack structs; no
// A740/A750 register tables, GMEM sizes, UBWC4 or GOP constants are referenced.
#pragma once

#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

#include "pm4_a825/mesa_a825_regs.hpp"
#include "pm4_a825/pm4_a825_hw.h"

namespace nm::pm4::a825 {

enum class EmitStatus : uint32_t {
    Ok = 0,
    InvalidArgument = 1,
    OutOfCapacity = 2,
    NoOpenSegment = 3,
    TooManySegments = 4,
    UnsplitPass = 5,
    WrongChip = 6,
    IoError = 7,
};

const char *emit_status_name(EmitStatus st);

struct IbLimits {
    uint32_t max_dwords_per_ib = 4096u;
    uint32_t max_segments = 16u;
    // Emit CP_SET_MARKER(RM6_DIRECT_RENDER) at the start of each segment so a
    // resumed IB always leaves the CP in the 3D direct-render mode.
    bool emit_preamble = true;
};

struct IbSegment {
    uint32_t word_offset = 0; /* index into words() */
    uint32_t word_count = 0;
    uint32_t flags = 0;
};

// Pass bookkeeping: the writer records the dword span each (pass_id, unsplittable) pair covers,
// across segment splits. It is pure bookkeeping -- it does not change emission -- and exists so
// callers can report "dwords per pass" (tools/ib_stats_a825, T2.11).
struct IbPass {
    uint32_t pass_id = 0;
    uint32_t word_offset = 0; /* index into words() */
    uint32_t word_count = 0;  /* filled in at end_pass() */
    bool unsplittable = false;
};

// Segment flags (caller-defined; the writer only stores them).
constexpr uint32_t kSegFlagContainsClear = 1u << 0;
constexpr uint32_t kSegFlagContainsDraw  = 1u << 1;

class IbWriter {
public:
    explicit IbWriter(IbLimits limits = {});

    // Only NM_A825_CHIP_ID (0x44030000) is accepted. Default after construction.
    EmitStatus set_chip(uint32_t chip_id);
    uint32_t chip_id() const { return chip_id_; }

    // --- segment lifecycle ------------------------------------------------
    EmitStatus begin_segment(uint32_t flags = 0);
    EmitStatus end_segment();
    bool segment_open() const { return open_; }
    uint32_t current_segment_dwords() const;
    uint32_t segment_count() const { return static_cast<uint32_t>(segments_.size()); }
    uint32_t word_count() const { return static_cast<uint32_t>(words_.size()); }
    const std::vector<uint32_t> &words() const { return words_; }
    const std::vector<IbSegment> &segments() const { return segments_; }
    const std::vector<IbPass> &passes() const { return passes_; }
    const IbLimits &limits() const { return limits_; }

    // --- pass / split discipline -----------------------------------------
    // A segment split is only allowed outside an unsplittable pass.
    EmitStatus begin_pass(uint32_t pass_id, bool unsplittable);
    EmitStatus end_pass(uint32_t pass_id);
    bool in_pass() const { return active_pass_ != 0; }
    bool in_unsplittable_pass() const { return active_pass_ != 0 && pass_unsplittable_; }

    // If `need_dwords` does not fit in the open segment, close it and open a new
    // one (refused inside an unsplittable pass). Always leaves a segment open.
    EmitStatus ensure_budget(uint32_t need_dwords, uint32_t new_segment_flags = 0);

    // --- low-level emission primitives ------------------------------------
    // Type-7 packet: header + `count` payload dwords.
    EmitStatus pkt7(enum adreno_pm4_type3_packets opcode, const uint32_t *body, uint32_t count);
    EmitStatus pkt7_raw(uint8_t opcode, const uint32_t *body, uint32_t count);
    // Type-4 register write packet: header + `count` values starting at `reg`.
    EmitStatus pkt4(uint32_t reg, const uint32_t *values, uint32_t count);
    // Single/double register write using a Mesa fd_reg_pair (reg must be 1..0xFFFF).
    EmitStatus reg32(const fd_reg_pair &r);
    EmitStatus reg64(const fd_reg_pair &r_lo, uint64_t value);
    // CP_NOP with `count` padding dwords (>=1).
    EmitStatus nop(uint32_t count = 1u);
    // CP_CONTEXT_REG_BUNCH: context bank only (0x8000..0xBFFF, bit 10 clear).
    EmitStatus context_reg_bunch(const std::pair<uint32_t, uint32_t> *reg_vals, size_t count);

    // --- late patching (patchpoint / relocation) --------------------------
    // Absolute dword index of the next word to be written, across all segments. Record this to
    // come back and patch the value later (see ib_patchpoint_a825).
    uint32_t dword_index() const { return static_cast<uint32_t>(words_.size()); }
    // Overwrite one already-written dword in place. Length and segment layout are untouched, so a
    // patch can never invalidate words()/segments(); only the value changes. Refuses an index that
    // was never written.
    EmitStatus patch_u32(uint32_t dword_index, uint32_t value);

    // --- .rd export for offline cffdump / packet cross-check --------------
    // Writes a Mesa .rd file (RD_CHIP_ID=0x44030000, one RD_GPUADDR per segment).
    EmitStatus write_rd(uint64_t base_ib_va, const char *path) const;

private:
    IbLimits limits_{};
    uint32_t chip_id_ = NM_A825_CHIP_ID;
    std::vector<uint32_t> words_;
    std::vector<IbSegment> segments_;
    std::vector<IbPass> passes_;
    uint32_t seg_word_start_ = 0;
    bool open_ = false;
    uint32_t active_pass_ = 0;
    bool pass_unsplittable_ = false;
};

// Mesa .rd writer (exposed separately so callers can stream to memory in tests).
EmitStatus serialize_rd(uint64_t chip_id, uint64_t base_ib_va, const uint32_t *words,
                        uint32_t word_count, const IbSegment *segments, uint32_t segment_count,
                        std::vector<uint8_t> &rd_out);

} // namespace nm::pm4::a825