// SPDX-License-Identifier: BSD-2-Clause-Patent
// Adreno 825 (0x44030000) PM4 IB writer implementation.
#include "pm4_a825/ib_writer_a825.hpp"

#include <cstdio>
#include <cstring>

namespace nm::pm4::a825 {

namespace {

void rd_append_section(std::vector<uint8_t> &out, uint32_t type, const void *data, uint32_t size) {
    const uint32_t hdr[2] = {type, size};
    const size_t off = out.size();
    out.resize(off + sizeof(hdr) + size);
    std::memcpy(out.data() + off, hdr, sizeof(hdr));
    if (size > 0 && data) std::memcpy(out.data() + off + sizeof(hdr), data, size);
}

// Mesa .rd section ids (util/rd.h): RD_CHIP_ID=14, RD_CMD=2, RD_GPUADDR=3,
// RD_BUFFER_CONTENTS=12, RD_CMDSTREAM_ADDR=6.
constexpr uint32_t kRdChipId = 14;
constexpr uint32_t kRdCmd = 2;
constexpr uint32_t kRdGpuAddr = 3;
constexpr uint32_t kRdBufferContents = 12;
constexpr uint32_t kRdCmdstreamAddr = 6;

} // namespace

const char *emit_status_name(EmitStatus st) {
    switch (st) {
    case EmitStatus::Ok: return "Ok";
    case EmitStatus::InvalidArgument: return "InvalidArgument";
    case EmitStatus::OutOfCapacity: return "OutOfCapacity";
    case EmitStatus::NoOpenSegment: return "NoOpenSegment";
    case EmitStatus::TooManySegments: return "TooManySegments";
    case EmitStatus::UnsplitPass: return "UnsplitPass";
    case EmitStatus::WrongChip: return "WrongChip";
    case EmitStatus::IoError: return "IoError";
    }
    return "?";
}

IbWriter::IbWriter(IbLimits limits) : limits_(limits) {}

EmitStatus IbWriter::set_chip(uint32_t chip_id) {
    if (chip_id != NM_A825_CHIP_ID) return EmitStatus::WrongChip;
    chip_id_ = chip_id;
    return EmitStatus::Ok;
}

uint32_t IbWriter::current_segment_dwords() const {
    return open_ ? static_cast<uint32_t>(words_.size()) - seg_word_start_ : 0u;
}

EmitStatus IbWriter::begin_segment(uint32_t flags) {
    if (open_) return EmitStatus::InvalidArgument;
    if (segments_.size() >= limits_.max_segments) return EmitStatus::TooManySegments;
    if (limits_.max_dwords_per_ib < 8u) return EmitStatus::InvalidArgument;
    seg_word_start_ = static_cast<uint32_t>(words_.size());
    IbSegment seg{};
    seg.word_offset = seg_word_start_;
    seg.word_count = 0u;
    seg.flags = flags;
    segments_.push_back(seg);
    open_ = true;
    if (limits_.emit_preamble) {
        // CP_SET_MARKER(RM6_DIRECT_RENDER): 2 dwords, placed directly (segment is empty).
        words_.push_back(pm4_pkt7_hdr(static_cast<uint8_t>(CP_SET_MARKER), 1u));
        words_.push_back(A6XX_CP_SET_MARKER_0_MODE(RM6_DIRECT_RENDER));
    }
    segments_.back().word_count = static_cast<uint32_t>(words_.size()) - seg_word_start_;
    return EmitStatus::Ok;
}

EmitStatus IbWriter::end_segment() {
    if (!open_) return EmitStatus::NoOpenSegment;
    segments_.back().word_count = static_cast<uint32_t>(words_.size()) - seg_word_start_;
    open_ = false;
    return EmitStatus::Ok;
}

EmitStatus IbWriter::begin_pass(uint32_t pass_id, bool unsplittable) {
    if (pass_id == 0u) return EmitStatus::InvalidArgument;
    if (active_pass_ != 0u) return EmitStatus::InvalidArgument;
    active_pass_ = pass_id;
    pass_unsplittable_ = unsplittable;
    passes_.push_back(IbPass{pass_id, word_count(), 0u, unsplittable});
    return EmitStatus::Ok;
}

EmitStatus IbWriter::end_pass(uint32_t pass_id) {
    if (active_pass_ == 0u || active_pass_ != pass_id) return EmitStatus::InvalidArgument;
    if (passes_.empty() || passes_.back().pass_id != pass_id) return EmitStatus::InvalidArgument;
    passes_.back().word_count = word_count() - passes_.back().word_offset;
    active_pass_ = 0u;
    pass_unsplittable_ = false;
    return EmitStatus::Ok;
}

EmitStatus IbWriter::ensure_budget(uint32_t need_dwords, uint32_t new_segment_flags) {
    if (need_dwords == 0u) return EmitStatus::InvalidArgument;
    if (need_dwords > limits_.max_dwords_per_ib) return EmitStatus::OutOfCapacity;
    if (open_ && current_segment_dwords() + need_dwords <= limits_.max_dwords_per_ib) {
        return EmitStatus::Ok;
    }
    if (in_unsplittable_pass()) return EmitStatus::UnsplitPass;
    if (open_) {
        const EmitStatus st = end_segment();
        if (st != EmitStatus::Ok) return st;
    }
    return begin_segment(new_segment_flags);
}

EmitStatus IbWriter::pkt7_raw(uint8_t opcode, const uint32_t *body, uint32_t count) {
    if (!open_) return EmitStatus::NoOpenSegment;
    if (count > 0x7FFFu || (count > 0u && !body)) return EmitStatus::InvalidArgument;
    if (count == 0x7FFFu) return EmitStatus::InvalidArgument; // pm4_pkt7_hdr cnt is 15 bits
    if (current_segment_dwords() + 1u + count > limits_.max_dwords_per_ib) {
        return EmitStatus::OutOfCapacity;
    }
    words_.push_back(pm4_pkt7_hdr(opcode, static_cast<uint16_t>(count)));
    for (uint32_t i = 0; i < count; ++i) words_.push_back(body[i]);
    segments_.back().word_count = static_cast<uint32_t>(words_.size()) - seg_word_start_;
    return EmitStatus::Ok;
}

EmitStatus IbWriter::pkt7(enum adreno_pm4_type3_packets opcode, const uint32_t *body, uint32_t count) {
    return pkt7_raw(static_cast<uint8_t>(opcode), body, count);
}

EmitStatus IbWriter::pkt4(uint32_t reg, const uint32_t *values, uint32_t count) {
    if (!open_) return EmitStatus::NoOpenSegment;
    if (reg == 0u || reg > 0xFFFFu || count == 0u || count >= 0x7Fu || !values) {
        return EmitStatus::InvalidArgument;
    }
    if (current_segment_dwords() + 1u + count > limits_.max_dwords_per_ib) {
        return EmitStatus::OutOfCapacity;
    }
    words_.push_back(pm4_pkt4_hdr(static_cast<uint16_t>(reg), static_cast<uint16_t>(count)));
    for (uint32_t i = 0; i < count; ++i) words_.push_back(values[i]);
    segments_.back().word_count = static_cast<uint32_t>(words_.size()) - seg_word_start_;
    return EmitStatus::Ok;
}

EmitStatus IbWriter::reg32(const fd_reg_pair &r) {
    if (r.reg == 0u || r.reg > 0xFFFFu) return EmitStatus::InvalidArgument;
    const uint32_t v = static_cast<uint32_t>(r.value & 0xFFFFFFFFu);
    return pkt4(r.reg, &v, 1u);
}

EmitStatus IbWriter::reg64(const fd_reg_pair &r_lo, uint64_t value) {
    if (r_lo.reg == 0u || r_lo.reg > 0xFFFEu) return EmitStatus::InvalidArgument;
    if ((r_lo.reg & 1u) != 0u) return EmitStatus::InvalidArgument; // 64-bit regs are even-aligned
    const uint64_t combined = value | r_lo.value;
    const uint32_t v[2] = {static_cast<uint32_t>(combined & 0xFFFFFFFFu),
                           static_cast<uint32_t>((combined >> 32) & 0xFFFFFFFFu)};
    return pkt4(r_lo.reg, v, 2u);
}

EmitStatus IbWriter::patch_u32(uint32_t dword_index, uint32_t value) {
    if (dword_index >= words_.size()) return EmitStatus::InvalidArgument;
    words_[dword_index] = value;
    return EmitStatus::Ok;
}

EmitStatus IbWriter::nop(uint32_t count) {
    if (!open_) return EmitStatus::NoOpenSegment;
    if (count == 0u || count == 0x7FFFu) return EmitStatus::InvalidArgument;
    if (current_segment_dwords() + 1u + count > limits_.max_dwords_per_ib) {
        return EmitStatus::OutOfCapacity;
    }
    words_.push_back(pm4_pkt7_hdr(static_cast<uint8_t>(CP_NOP), static_cast<uint16_t>(count)));
    for (uint32_t i = 0; i < count; ++i) words_.push_back(0u);
    segments_.back().word_count = static_cast<uint32_t>(words_.size()) - seg_word_start_;
    return EmitStatus::Ok;
}

EmitStatus IbWriter::context_reg_bunch(const std::pair<uint32_t, uint32_t> *reg_vals, size_t count) {
    if (!open_) return EmitStatus::NoOpenSegment;
    if (!reg_vals || count == 0u || count * 2u > 0x3FFFu) return EmitStatus::InvalidArgument;
    // CP_CONTEXT_REG_BUNCH forbids non-context and A2D registers: hardware context
    // register banks are exclusively 0x8000..0xBFFF with bit 10 (0x0400) clear.
    for (size_t i = 0; i < count; ++i) {
        const uint32_t reg = reg_vals[i].first;
        if (reg < 0x8000u || reg >= 0xC000u || (reg & 0x0400u) != 0u) {
            return EmitStatus::InvalidArgument;
        }
    }
    if (current_segment_dwords() + 1u + static_cast<uint32_t>(count * 2u) > limits_.max_dwords_per_ib) {
        return EmitStatus::OutOfCapacity;
    }
    words_.push_back(pm4_pkt7_hdr(static_cast<uint8_t>(CP_CONTEXT_REG_BUNCH),
                                  static_cast<uint16_t>(count * 2u)));
    for (size_t i = 0; i < count; ++i) {
        words_.push_back(reg_vals[i].first);
        words_.push_back(reg_vals[i].second);
    }
    segments_.back().word_count = static_cast<uint32_t>(words_.size()) - seg_word_start_;
    return EmitStatus::Ok;
}

EmitStatus serialize_rd(uint64_t chip_id, uint64_t base_ib_va, const uint32_t *words,
                        uint32_t word_count, const IbSegment *segments, uint32_t segment_count,
                        std::vector<uint8_t> &rd_out) {
    if (base_ib_va == 0u || (base_ib_va & 0xFFFu) != 0u) return EmitStatus::InvalidArgument;
    if (segment_count == 0u || !segments) return EmitStatus::InvalidArgument;
    if (word_count > 0u && !words) return EmitStatus::InvalidArgument;
    rd_out.clear();

    rd_append_section(rd_out, kRdChipId, &chip_id, sizeof(chip_id));

    const char tag[] = "NativeMetal-pm4-a825";
    rd_append_section(rd_out, kRdCmd, tag, static_cast<uint32_t>(sizeof(tag)));

    uint64_t cur_va = base_ib_va;
    std::vector<std::pair<uint64_t, uint32_t>> cs_entries;
    cs_entries.reserve(segment_count);
    for (uint32_t i = 0; i < segment_count; ++i) {
        const IbSegment &seg = segments[i];
        if (seg.word_count == 0u) continue;
        if (static_cast<uint64_t>(seg.word_offset) + seg.word_count > word_count) {
            return EmitStatus::InvalidArgument;
        }
        const uint32_t byte_len = seg.word_count * 4u;
        const uint32_t aligned_len = (byte_len + 4095u) & ~4095u;

        const uint32_t gpuaddr[3] = {static_cast<uint32_t>(cur_va & 0xFFFFFFFFu), aligned_len,
                                     static_cast<uint32_t>((cur_va >> 32) & 0xFFFFFFFFu)};
        rd_append_section(rd_out, kRdGpuAddr, gpuaddr, sizeof(gpuaddr));

        std::vector<uint8_t> bo_data(aligned_len, 0);
        std::memcpy(bo_data.data(), words + seg.word_offset, byte_len);
        rd_append_section(rd_out, kRdBufferContents, bo_data.data(), aligned_len);

        cs_entries.emplace_back(cur_va, seg.word_count);
        cur_va += aligned_len;
    }
    for (const auto &[va, dwords] : cs_entries) {
        const uint32_t cs_addr[3] = {static_cast<uint32_t>(va & 0xFFFFFFFFu), dwords,
                                     static_cast<uint32_t>((va >> 32) & 0xFFFFFFFFu)};
        rd_append_section(rd_out, kRdCmdstreamAddr, cs_addr, sizeof(cs_addr));
    }
    return EmitStatus::Ok;
}

EmitStatus IbWriter::write_rd(uint64_t base_ib_va, const char *path) const {
    if (!path) return EmitStatus::InvalidArgument;
    std::vector<uint8_t> rd;
    const EmitStatus st = serialize_rd(chip_id_, base_ib_va, words_.data(), word_count(),
                                       segments_.data(), segment_count(), rd);
    if (st != EmitStatus::Ok) return st;
    std::FILE *fp = std::fopen(path, "wb");
    if (!fp) return EmitStatus::IoError;
    const size_t n = std::fwrite(rd.data(), 1u, rd.size(), fp);
    const bool close_ok = (std::fclose(fp) == 0);
    return (n == rd.size() && close_ok) ? EmitStatus::Ok : EmitStatus::IoError;
}

} // namespace nm::pm4::a825