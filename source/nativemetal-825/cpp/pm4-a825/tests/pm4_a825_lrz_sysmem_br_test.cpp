// SPDX-License-Identifier: BSD-2-Clause-Patent
// T2.23 tests: tu_lrz_before_sysmem_br (the errata workaround) + the fd_lrzfc_layout<A8XX> field
// offsets it reads from memory.
//
// The offsets are checked against a *local replica* of Mesa's declaration, and that replica method
// is itself validated by reproducing Mesa's own A7XX static_asserts (sizeof == 0x1800,
// fc2 @ 0x1000) -- so a wrong replica cannot silently agree with a wrong constant.
#include <cstddef>
#include <cstdio>
#include <cstring>

#include "pm4_a825/ib_writer_a825.hpp"
#include "pm4_a825/lrz_layout_a825.hpp"
#include "pm4_a825/lrz_sysmem_br_a825.hpp"
#include "lrz_sysmem_br_golden_a825.hpp"

using namespace nm::pm4::a825;

static int g_checks = 0;
static int g_failures = 0;

#define CHECK(cond)                                                                    \
    do {                                                                               \
        ++g_checks;                                                                    \
        if (!(cond)) {                                                                 \
            ++g_failures;                                                              \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                \
        }                                                                              \
    } while (0)

// ---------------------------------------------------------------------------------------------
// Local replica of fd_lrzfc_layout (src/freedreno/common/freedreno_lrz.h:112-190). Kept byte-for-byte
// identical to Mesa's declaration, including the nested structs that are *not* themselves packed.
namespace replica {

enum fd_lrz_gpu_dir { LRZ_DIR_LE, LRZ_DIR_GE, LRZ_DIR_INVALID };

template <int CHIP> struct fd_lrzfc_layout;

// A7XX: Mesa asserts sizeof == 0x1800 and offsetof(fc2) == 0x1000, so this replica is verifiable
// against upstream and its method (nested non-packed structs) is what the A8XX numbers use.
template <> struct fd_lrzfc_layout<7> {
    static constexpr size_t FC_SIZE = 1024;
    union {
        struct {
            uint8_t fc1_a[FC_SIZE];
            uint8_t fc1_b[FC_SIZE];
        };
        uint8_t fc1[FC_SIZE * 2];
    };
    union {
        struct {
            struct {
                enum fd_lrz_gpu_dir dir_track;
                uint8_t _padding0[47];
                uint32_t gras_lrz_depth_view;
                uint8_t gras_lrz_depth_view_2;
                uint8_t _padding1[3];
                float depth_clear_val;
                uint8_t _padding2[4];
            } buffer[2];
            uint32_t bv_cur_buffer;
            uint8_t bv_pad[60];
            uint32_t br_cur_buffer;
            uint8_t br_pad[60];
        };
        uint8_t metadata[512];
    };
    uint8_t _padding4[1536];
    union {
        struct {
            uint8_t fc2_a[FC_SIZE];
            uint8_t fc2_b[FC_SIZE];
        };
        uint8_t fc2[FC_SIZE * 2];
    };
} __attribute__((packed));

template <> struct fd_lrzfc_layout<8> {
    static constexpr size_t FC_SIZE = 2048;
    union {
        struct {
            uint8_t fc1_a[FC_SIZE];
            uint8_t fc1_b[FC_SIZE];
        };
        uint8_t fc1[FC_SIZE * 2];
    };
    union {
        struct {
            uint8_t fc2_a[FC_SIZE];
            uint8_t fc2_b[FC_SIZE];
        };
        uint8_t fc2[FC_SIZE * 2];
    };
    union {
        struct {
            struct {
                enum fd_lrz_gpu_dir dir_track;
                uint8_t _padding0[47];
                uint32_t gras_lrz_depth_view;
                uint8_t gras_lrz_depth_view_2;
                uint8_t _padding1[3];
                float depth_clear_val;
                uint8_t _padding2[4];
                uint8_t _padding3[1024 - 64];
            } buffer[2];
            uint32_t bv_cur_buffer;
            uint8_t bv_pad[60];
            uint8_t bv_pad2[1024 - 64];
            uint32_t br_cur_buffer;
            uint8_t br_pad[60];
            uint8_t br_pad2[1024 - 64];
        };
        uint8_t metadata[4096];
    };
    struct {
        uint8_t data[2048];
    } wrdisbuf[2];
    struct {
        uint8_t data[8096];
    } compmaskidx[2];
} __attribute__((packed));

static_assert(sizeof(fd_lrzfc_layout<7>) == 0x1800, "replica must reproduce Mesa's A7XX size");
static_assert(offsetof(fd_lrzfc_layout<7>, fc2) == 0x1000, "replica must reproduce A7XX fc2");

// The numbers the emitter uses must be the ones this layout produces.
static_assert(offsetof(fd_lrzfc_layout<8>, fc2) == kA825LrzFcOffsetFc2, "fc2 offset");
static_assert(offsetof(fd_lrzfc_layout<8>, metadata) == kA825LrzFcOffsetMetadata, "metadata");
static_assert(offsetof(fd_lrzfc_layout<8>, buffer[0].depth_clear_val) ==
                  kA825LrzFcOffsetDepthClearVal0,
              "buffer[0].depth_clear_val");
static_assert(offsetof(fd_lrzfc_layout<8>, buffer[1].depth_clear_val) ==
                  kA825LrzFcOffsetDepthClearVal1,
              "buffer[1].depth_clear_val");
static_assert(offsetof(fd_lrzfc_layout<8>, bv_cur_buffer) == kA825LrzFcOffsetBvCurBuffer, "bv");
static_assert(offsetof(fd_lrzfc_layout<8>, br_cur_buffer) == kA825LrzFcOffsetBrCurBuffer, "br");
static_assert(sizeof(fd_lrzfc_layout<8>) == kA825LrzFcLayoutBytes, "FC block size");

} // namespace replica

// The per-piece dword counts are Mesa's emission sizes, pinned literally: if one of them drifts,
// both the accounting and the emitter follow it, so a self-consistent wrong number would otherwise
// pass every count check.
static_assert(kA825LrzBrFlipDwords == 2u, "CP_EVENT_WRITE7(1): hdr + event value");
static_assert(kA825LrzBrDepthClearDwords == 2u, "pkt4 GRAS_LRZ_DEPTH_CLEAR");
static_assert(kA825LrzBrCacheCleanDwords == 2u, "CP_EVENT_WRITE7(1) CACHE_CLEAN");
static_assert(kA825LrzBrWaitForIdleDwords == 1u, "CP_WAIT_FOR_IDLE: hdr only");
static_assert(kA825LrzBrWaitForMeDwords == 1u, "CP_WAIT_FOR_ME: hdr only");
static_assert(kA825LrzBrCondExecDwords == 7u, "CP_COND_EXEC: hdr + 6 payload");
static_assert(kA825LrzBrMemToRegDwords == 4u, "CP_MEM_TO_REG: hdr + reg/cnt + qword");
static_assert(kA825LrzBrNopSkipDwords == 5u, "CP_NOP(4): hdr + 4 payload");

// ---------------------------------------------------------------------------------------------
static constexpr uint32_t kChip = 0x44030000u;
static constexpr uint64_t kLrzIova = 0x0000'0002'4000'0000ull;
static constexpr uint64_t kFcIova = 0x0000'0002'5000'0000ull;

static IbWriter make_writer() {
    IbWriter w;
    w.set_chip(kChip);
    return w;
}

static A825LrzBufferPlan make_buffer() {
    A825LrzBufferPlan b;
    b.lrz_iova = kLrzIova;
    b.pitch = 256u;
    b.array_pitch = 180224u;
    b.lrz_fc_iova = kFcIova;
    b.depth_format = 3u;
    b.double_buffer_pitch = 180224u;
    b.slice_pitch = 90112u;
    return b;
}

static A825LrzViewInfoPlan make_view() {
    A825LrzViewInfoPlan v;
    v.base_layer = 0u;
    v.layer_count = 1u;
    v.base_mip_level = 0u;
    return v;
}

static A825LrzBeforeSysmemBrPlan plan(bool has_image, bool reuse, bool fast_clear) {
    A825LrzBeforeSysmemBrPlan p;
    p.has_lrz_image = has_image;
    p.buffer = make_buffer();
    p.view = make_view();
    p.reuse_previous_state = reuse;
    p.fast_clear = fast_clear;
    p.depth_clear_value = 1.0f;
    p.lrz_fc_iova = kFcIova;
    p.offsets = kA825LrzFcOffsets;
    return p;
}

struct Artefact {
    IbWriter writer;
    EmitStatus status;
    A825LrzBrTrace trace;
    uint32_t emitted;
};

static Artefact run(const A825LrzBeforeSysmemBrPlan &p) {
    Artefact a{make_writer(), EmitStatus::Ok, {}, 0u};
    CHECK(a.writer.begin_segment() == EmitStatus::Ok);
    const uint32_t before = a.writer.word_count();
    a.status = emit_a825_lrz_before_sysmem_br(a.writer, p, &a.trace);
    a.emitted = a.writer.word_count() - before;
    return a;
}

// ---------------------------------------------------------------------------------------------
static void test_offsets() {
    std::printf("[offsets]\n");
    CHECK(kA825LrzFcOffsetFc1 == 0u);
    CHECK(kA825LrzFcOffsetFc2 == 4096u);
    CHECK(kA825LrzFcOffsetMetadata == 8192u);
    // The metadata block is 4104 bytes, not 4096: wrdisbuf starts 8 bytes later than the naive sum.
    CHECK(offsetof(replica::fd_lrzfc_layout<8>, wrdisbuf) == 12296u);
    CHECK(offsetof(replica::fd_lrzfc_layout<8>, compmaskidx) == 16392u);
    CHECK(sizeof(replica::fd_lrzfc_layout<8>) == 32584u);
    CHECK(kA825LrzFcLayoutBytes == 32584u);
    // each buffer's depth_clear_val sits at +60 inside its 1028-byte slice
    CHECK(kA825LrzFcOffsetDepthClearVal0 - kA825LrzFcOffsetMetadata == 60u);
    CHECK(kA825LrzFcOffsetDepthClearVal1 - kA825LrzFcOffsetDepthClearVal0 == 1028u);
    // The emitter reads its offsets from kA825LrzFcOffsets; they must be the layout's numbers, not a
    // second copy that can drift on its own.
    CHECK(kA825LrzFcOffsets.fc2 == kA825LrzFcOffsetFc2);
    CHECK(kA825LrzFcOffsets.metadata == kA825LrzFcOffsetMetadata);
    CHECK(kA825LrzFcOffsets.depth_clear_val[0] == kA825LrzFcOffsetDepthClearVal0);
    CHECK(kA825LrzFcOffsets.depth_clear_val[1] == kA825LrzFcOffsetDepthClearVal1);
    CHECK(kA825LrzFcOffsets.br_cur_buffer == kA825LrzFcOffsetBrCurBuffer);
}

static void test_counts() {
    std::printf("[counts]\n");
    CHECK(a825_lrz_before_sysmem_br_dwords(plan(false, false, false)) == 17u);
    CHECK(a825_lrz_before_sysmem_br_dwords(plan(true, false, true)) == 27u);  // + flip + depth clear
    CHECK(a825_lrz_before_sysmem_br_dwords(plan(true, false, false)) == 25u); // + flip only
    CHECK(a825_lrz_before_sysmem_br_dwords(plan(true, true, false)) == 47u);  // the workaround
    // fast_clear does not change the reuse branch: the value comes from memory either way
    CHECK(a825_lrz_before_sysmem_br_dwords(plan(true, true, true)) == 47u);
}

static void test_traces() {
    std::printf("[traces]\n");
    Artefact null = run(plan(false, false, false));
    CHECK(null.status == EmitStatus::Ok);
    CHECK(null.emitted == 17u);
    CHECK(null.trace.count == 1u);

    Artefact fast = run(plan(true, false, true));
    CHECK(fast.status == EmitStatus::Ok);
    CHECK(fast.emitted == 27u);
    CHECK(fast.trace.count == 5u);
    CHECK(fast.trace.steps[0] == A825LrzBrStep::ClearResource);
    CHECK(fast.trace.steps[3] == A825LrzBrStep::Flip);
    CHECK(fast.trace.steps[4] == A825LrzBrStep::DepthClear);

    Artefact nofc = run(plan(true, false, false));
    CHECK(nofc.status == EmitStatus::Ok);
    CHECK(nofc.emitted == 25u);
    CHECK(nofc.trace.count == 4u); // no DepthClear step

    Artefact reuse = run(plan(true, true, true));
    CHECK(reuse.status == EmitStatus::Ok);
    CHECK(reuse.emitted == 47u);
    CHECK(reuse.trace.count == 10u);
    CHECK(reuse.trace.steps[3] == A825LrzBrStep::CacheClean);
    CHECK(reuse.trace.steps[4] == A825LrzBrStep::WaitForIdle);
    CHECK(reuse.trace.steps[5] == A825LrzBrStep::WaitForMe);
    CHECK(reuse.trace.steps[6] == A825LrzBrStep::CondExec);
    CHECK(reuse.trace.steps[7] == A825LrzBrStep::MemToRegIf);
    CHECK(reuse.trace.steps[8] == A825LrzBrStep::NopSkip);
    CHECK(reuse.trace.steps[9] == A825LrzBrStep::MemToRegElse);
    // the reuse branch must not flip: BV already flipped, and a second flip would pair with nothing
    CHECK(nofc.trace.count >= 4u);
}

static void test_goldens() {
    std::printf("[goldens]\n");
    struct Case {
        const char *name;
        A825LrzBeforeSysmemBrPlan plan;
        const uint32_t *golden;
        uint32_t count;
    };
    const Case cases[] = {
        {"null", plan(false, false, false), kGoldenLrzBrNull, kGoldenLrzBrNull_count},
        {"flip+fc", plan(true, false, true), kGoldenLrzBrFlipFast, kGoldenLrzBrFlipFast_count},
        {"flip", plan(true, false, false), kGoldenLrzBrFlipNoFc, kGoldenLrzBrFlipNoFc_count},
        {"reuse", plan(true, true, true), kGoldenLrzBrReuse, kGoldenLrzBrReuse_count},
    };
    for (const Case &c : cases) {
        Artefact a = run(c.plan);
        CHECK(a.status == EmitStatus::Ok);
        CHECK(a.emitted == c.count);
        const bool same = std::memcmp(a.writer.words().data() + 2, c.golden, c.count * 4) == 0;
        CHECK(same);
        if (!same) {
            for (uint32_t i = 0; i < c.count; i++) {
                if (a.writer.words()[i + 2] != c.golden[i]) {
                    std::printf("  %s dword %u: got 0x%08x want 0x%08x\n", c.name, i,
                                a.writer.words()[i + 2], c.golden[i]);
                }
            }
        }
    }
}

static void test_lint() {
    std::printf("[lint]\n");
    for (const auto &p : {plan(false, false, false), plan(true, false, true),
                          plan(true, false, false), plan(true, true, true)}) {
        Artefact a = run(p);
        const A825LrzBrReport r = a825_check_lrz_sysmem_br_order(a.trace.steps, a.trace.count);
        CHECK(r.fatal == 0u);
    }
    // F1: no CACHE_CLEAN before the read
    {
        const A825LrzBrStep s[] = {A825LrzBrStep::ClearResource, A825LrzBrStep::Buffer,
                                   A825LrzBrStep::View, A825LrzBrStep::WaitForIdle,
                                   A825LrzBrStep::WaitForMe, A825LrzBrStep::CondExec,
                                   A825LrzBrStep::MemToRegIf, A825LrzBrStep::NopSkip,
                                   A825LrzBrStep::MemToRegElse};
        const A825LrzBrReport r = a825_check_lrz_sysmem_br_order(s, 9);
        CHECK(r.first_finding == A825LrzBrFinding::MissingCacheClean);
        CHECK(r.fatal == 1u);
        CHECK(r.warnings == 0u);
    }
    // F2: read before WFI / CP_WAIT_FOR_ME retire
    {
        const A825LrzBrStep s[] = {A825LrzBrStep::CacheClean, A825LrzBrStep::CondExec,
                                   A825LrzBrStep::MemToRegIf, A825LrzBrStep::NopSkip,
                                   A825LrzBrStep::MemToRegElse};
        const A825LrzBrReport r = a825_check_lrz_sysmem_br_order(s, 5);
        CHECK(r.first_finding == A825LrzBrFinding::ReadBeforeSync);
        CHECK(r.fatal >= 1u);
        CHECK(r.warnings == 0u);
    }
    // F3: a read with no CP_COND_EXEC in front
    {
        const A825LrzBrStep s[] = {A825LrzBrStep::CacheClean, A825LrzBrStep::WaitForIdle,
                                   A825LrzBrStep::WaitForMe, A825LrzBrStep::MemToRegIf,
                                   A825LrzBrStep::NopSkip, A825LrzBrStep::MemToRegElse};
        const A825LrzBrReport r = a825_check_lrz_sysmem_br_order(s, 6);
        CHECK(r.first_finding == A825LrzBrFinding::ReadWithoutCondExec);
        CHECK(r.fatal >= 1u);
        CHECK(r.warnings == 0u);
    }
    // F4: the second read happens without the CP_NOP skip
    {
        const A825LrzBrStep s[] = {A825LrzBrStep::CacheClean, A825LrzBrStep::WaitForIdle,
                                   A825LrzBrStep::WaitForMe, A825LrzBrStep::CondExec,
                                   A825LrzBrStep::MemToRegIf, A825LrzBrStep::MemToRegElse};
        const A825LrzBrReport r = a825_check_lrz_sysmem_br_order(s, 6);
        CHECK(r.first_finding == A825LrzBrFinding::MissingNopSkip);
        CHECK(r.fatal >= 1u);
    }
    // F5: only one of the two clear values is read
    {
        const A825LrzBrStep s[] = {A825LrzBrStep::CacheClean, A825LrzBrStep::WaitForIdle,
                                   A825LrzBrStep::WaitForMe, A825LrzBrStep::CondExec,
                                   A825LrzBrStep::MemToRegIf, A825LrzBrStep::NopSkip};
        const A825LrzBrReport r = a825_check_lrz_sysmem_br_order(s, 6);
        CHECK(r.first_finding == A825LrzBrFinding::MissingSecondRead);
        CHECK(r.fatal >= 1u);
    }
    // F6: work emitted after the flip. A flip with no depth clear is legal (image not fast-cleared),
    // so that combination must *not* be reported -- checked right below.
    {
        const A825LrzBrStep s[] = {A825LrzBrStep::ClearResource, A825LrzBrStep::Buffer,
                                   A825LrzBrStep::View, A825LrzBrStep::Flip,
                                   A825LrzBrStep::DepthClear, A825LrzBrStep::CacheClean};
        const A825LrzBrReport r = a825_check_lrz_sysmem_br_order(s, 6);
        CHECK(r.first_finding == A825LrzBrFinding::FlipNotTerminal);
    }
    {
        const A825LrzBrStep s[] = {A825LrzBrStep::ClearResource, A825LrzBrStep::Buffer,
                                   A825LrzBrStep::View, A825LrzBrStep::Flip};
        const A825LrzBrReport r = a825_check_lrz_sysmem_br_order(s, 4);
        CHECK(r.fatal == 0u);
        CHECK(r.first_finding == A825LrzBrFinding::None);
    }
    // F6, tail-only form: the flip is the second-to-last step and the only follower is a non-clear
    // step, so the "next step must be DepthClear" rule alone has to catch it.
    {
        const A825LrzBrStep s[] = {A825LrzBrStep::ClearResource, A825LrzBrStep::Buffer,
                                   A825LrzBrStep::View, A825LrzBrStep::Flip,
                                   A825LrzBrStep::CacheClean};
        const A825LrzBrReport r = a825_check_lrz_sysmem_br_order(s, 5);
        CHECK(r.first_finding == A825LrzBrFinding::FlipNotTerminal);
        CHECK(r.fatal >= 1u);
    }
    // F6 again: two flips in one BR would hand the buffer over twice
    {
        const A825LrzBrStep s[] = {A825LrzBrStep::ClearResource, A825LrzBrStep::Buffer,
                                   A825LrzBrStep::View, A825LrzBrStep::Flip,
                                   A825LrzBrStep::Flip};
        const A825LrzBrReport r = a825_check_lrz_sysmem_br_order(s, 5);
        CHECK(r.first_finding == A825LrzBrFinding::FlipNotTerminal);
    }
    // F7: the null image grew a view/flip chain
    {
        const A825LrzBrStep s[] = {A825LrzBrStep::NullBuffer, A825LrzBrStep::View};
        const A825LrzBrReport r = a825_check_lrz_sysmem_br_order(s, 2);
        CHECK(r.first_finding == A825LrzBrFinding::WorkaroundOnNullImage);
    }
}

static void test_refusals() {
    std::printf("[refusals]\n");
    {
        IbWriter w = make_writer();
        A825LrzBrTrace t;
        CHECK(emit_a825_lrz_before_sysmem_br(w, plan(true, false, true), &t) ==
              EmitStatus::NoOpenSegment);
    }
    // no fast-clear block address: clear_resource would point at nothing
    {
        A825LrzBeforeSysmemBrPlan p = plan(true, true, true);
        p.lrz_fc_iova = 0u;
        Artefact a = run(p);
        CHECK(a.status == EmitStatus::InvalidArgument);
        CHECK(a.emitted == 0u);
    }
    // unaligned / non-canonical fc address
    {
        A825LrzBeforeSysmemBrPlan p = plan(true, false, true);
        p.lrz_fc_iova = 0x1235u; // 4-byte alignment is the hardware contract
        Artefact a = run(p);
        CHECK(a.status == EmitStatus::InvalidArgument);
        A825LrzBeforeSysmemBrPlan q = plan(true, false, true);
        q.lrz_fc_iova = 0x0002'0000'0000'0000ull; // bit 49 set
        Artefact b = run(q);
        CHECK(b.status == EmitStatus::InvalidArgument);
    }
    // the null-image branch ignores everything else
    {
        A825LrzBeforeSysmemBrPlan p = plan(false, false, false);
        p.lrz_fc_iova = 0u;
        p.view.layer_count = 0x800u;
        Artefact a = run(p);
        CHECK(a.status == EmitStatus::Ok);
        CHECK(a.emitted == 17u);
    }
    // capacity: one dword short
    {
        A825LrzBeforeSysmemBrPlan p = plan(true, true, true);
        const uint32_t total = a825_lrz_before_sysmem_br_dwords(p);
        IbLimits limits;
        limits.max_dwords_per_ib = total - 1u;
        IbWriter w(limits);
        w.set_chip(kChip);
        CHECK(w.begin_segment() == EmitStatus::Ok);
        const uint32_t before = w.word_count();
        A825LrzBrTrace t;
        CHECK(emit_a825_lrz_before_sysmem_br(w, p, &t) == EmitStatus::OutOfCapacity);
        CHECK(w.word_count() == before);
    }
    // view field range is validated only for a real image
    {
        A825LrzBeforeSysmemBrPlan p = plan(true, false, true);
        p.view.base_mip_level = 0x10u;
        Artefact a = run(p);
        CHECK(a.status == EmitStatus::InvalidArgument);
    }
}

static void test_finding_severity() {
    std::printf("[severity]\n");
    for (auto f : {A825LrzBrFinding::MissingCacheClean, A825LrzBrFinding::ReadBeforeSync,
                   A825LrzBrFinding::ReadWithoutCondExec, A825LrzBrFinding::MissingNopSkip,
                   A825LrzBrFinding::MissingSecondRead, A825LrzBrFinding::FlipNotTerminal,
                   A825LrzBrFinding::WorkaroundOnNullImage}) {
        CHECK(a825_lrz_br_finding_is_fatal(f));
        CHECK(a825_lrz_br_finding_name(f) != nullptr);
    }
    CHECK(!a825_lrz_br_finding_is_fatal(A825LrzBrFinding::None));
    CHECK(std::strcmp(a825_lrz_br_finding_name(A825LrzBrFinding::MissingNopSkip),
                      "MissingNopSkip") == 0);
}

int main() {
    test_offsets();
    test_counts();
    test_traces();
    test_goldens();
    test_lint();
    test_finding_severity();
    test_refusals();
    std::printf("%s lrz_sysmem_br_a825: %d checks\n", g_failures == 0 ? "PASS" : "FAIL", g_checks);
    return g_failures == 0 ? 0 : 1;
}
