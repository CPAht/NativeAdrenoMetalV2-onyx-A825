// SPDX-License-Identifier: BSD-2-Clause-Patent
// Fragment load-order lint tests.
//
// Every case below is a *sequence*, because the rule under test cannot be seen in one packet:
// SP_UPDATE_CNTL(.fs_state = 1) is written by each graphics pipeline bind and drops an FS
// load that was queued before it (upstream NativeMetal #33 / commit 8616728). The cases are
// named after the emission an app actually produces, so a future author who reorders the
// passes has a table to compare against instead of re-reading this file.

#include "pm4_a825/emit_order_a825.hpp"

#include <cstdio>
#include <cstring>

using namespace nm::pm4::a825;

static int g_checks = 0;
static int g_failures = 0;

#define CHECK(cond)                                                                                \
    do {                                                                                           \
        ++g_checks;                                                                                \
        if (!(cond)) {                                                                             \
            ++g_failures;                                                                          \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                            \
        }                                                                                          \
    } while (0)

static A825OrderReport run(const A825EmitEvent *e, std::size_t n) {
    return a825_check_fs_load_order(e, n);
}

// Empty / degenerate input must not be read as "everything is fine with one load".
static void test_empty() {
    A825OrderReport r = run(nullptr, 0);
    CHECK(r.fs_loads == 0 && r.fatal == 0 && r.warnings == 0);
    CHECK(r.first_finding == A825OrderFinding::None);

    r = run(nullptr, 3); /* count > 0 with a null pointer: guarded, reports nothing */
    CHECK(r.fs_loads == 0 && r.fatal == 0);

    const A825EmitEvent only_draw[] = {A825EmitEvent::Draw};
    r = run(only_draw, 1);
    CHECK(r.fs_loads == 0 && r.fatal == 0 && r.warnings == 0);
}

// The correct order: bind, then the FS load the bind's SP_UPDATE_CNTL belongs to.
static void test_bind_then_load_ok() {
    const A825EmitEvent e[] = {A825EmitEvent::BindGraphics, A825EmitEvent::LoadStateFragment,
                               A825EmitEvent::Draw};
    A825OrderReport r = run(e, 3);
    CHECK(r.fs_loads == 1);
    CHECK(r.fatal == 0);
    CHECK(r.warnings == 0);
    CHECK(r.first_finding == A825OrderFinding::None);

    // Two loads after one bind: the second one is redundant but harmless, not a finding.
    const A825EmitEvent e2[] = {A825EmitEvent::BindGraphics, A825EmitEvent::LoadStateFragment,
                                A825EmitEvent::LoadStateFragment, A825EmitEvent::Draw};
    r = run(e2, 4);
    CHECK(r.fs_loads == 2);
    CHECK(r.fatal == 0 && r.warnings == 0);
}

// The inverted order this module exists to catch.
static void test_load_before_bind_is_fatal() {
    const A825EmitEvent e[] = {A825EmitEvent::LoadStateFragment, A825EmitEvent::BindGraphics,
                               A825EmitEvent::Draw};
    A825OrderReport r = run(e, 3);
    CHECK(r.fs_loads == 1);
    CHECK(r.fatal == 1);
    CHECK(r.first_finding == A825OrderFinding::FsLoadWithoutPrecedingBind);
    CHECK(r.first_index == 0);
    CHECK(a825_order_finding_is_fatal(r.first_finding));
}

// A compute bind is the nearest preceding bind: the FS state has no graphics bind to belong to.
static void test_after_compute_bind_is_fatal() {
    const A825EmitEvent e[] = {A825EmitEvent::BindCompute, A825EmitEvent::LoadStateFragment,
                               A825EmitEvent::Draw};
    A825OrderReport r = run(e, 3);
    CHECK(r.fatal == 1);
    CHECK(r.first_finding == A825OrderFinding::FsLoadAfterComputeBind);
    CHECK(r.first_index == 1);

    // Compute bind followed by a graphics bind re-establishes the fragment context.
    const A825EmitEvent e2[] = {A825EmitEvent::BindCompute, A825EmitEvent::BindGraphics,
                                A825EmitEvent::LoadStateFragment};
    r = run(e2, 3);
    CHECK(r.fatal == 0 && r.warnings == 0);
}

// The measured hardware case: the load is queued, then a bind drops it, and nothing re-emits it.
static void test_dropped_by_later_bind() {
    const A825EmitEvent e[] = {A825EmitEvent::BindGraphics, A825EmitEvent::LoadStateFragment,
                               A825EmitEvent::BindGraphics, A825EmitEvent::Draw};
    A825OrderReport r = run(e, 4);
    CHECK(r.fs_loads == 1);
    CHECK(r.fatal == 1);
    CHECK(r.first_finding == A825OrderFinding::FsLoadDroppedByBind);
    CHECK(r.first_index == 1);
}

// The load is dropped, but a later load before that bind re-establishes it: wasteful, not wrong.
static void test_superseded_is_warning() {
    const A825EmitEvent e[] = {A825EmitEvent::BindGraphics, A825EmitEvent::LoadStateFragment,
                               A825EmitEvent::LoadStateFragment, A825EmitEvent::BindGraphics,
                               A825EmitEvent::Draw};
    A825OrderReport r = run(e, 5);
    CHECK(r.fs_loads == 2);
    CHECK(r.fatal == 1);    /* the *second* load is dropped: no load after it before the bind */
    CHECK(r.warnings == 1); /* the first load is superseded by the second */
    CHECK(r.first_finding == A825OrderFinding::FsLoadSupersededByBind);
    CHECK(r.first_index == 1);
    CHECK(!a825_order_finding_is_fatal(A825OrderFinding::FsLoadSupersededByBind));

    // Two loads before the bind and one after: the first is superseded by the second, the second
    // is dropped by the bind (nothing between it and the bind re-emits it), the third is fine.
    // A re-emitted load *after* the bind repairs the pipeline but not the dropped load before it,
    // so the accounting stays 1 warning + 1 fatal: "a later load exists somewhere" is not the rule.
    const A825EmitEvent e2[] = {A825EmitEvent::BindGraphics, A825EmitEvent::LoadStateFragment,
                                A825EmitEvent::LoadStateFragment, A825EmitEvent::BindGraphics,
                                A825EmitEvent::LoadStateFragment};
    r = run(e2, 5);
    CHECK(r.fs_loads == 3);
    CHECK(r.fatal == 1);
    CHECK(r.warnings == 1);
}

// Only fragment loads are linted; the other stages are counted as loads but never reported.
static void test_other_stages_are_not_linted() {
    const A825EmitEvent e[] = {A825EmitEvent::LoadStateVertex, A825EmitEvent::LoadStateCompute,
                               A825EmitEvent::BindCompute};
    A825OrderReport r = run(e, 3);
    CHECK(r.fs_loads == 0);
    CHECK(r.fatal == 0 && r.warnings == 0);

    // A vertex load before any bind must not be mistaken for an FS finding.
    const A825EmitEvent e2[] = {A825EmitEvent::LoadStateVertex, A825EmitEvent::LoadStateFragment};
    r = run(e2, 2);
    CHECK(r.fs_loads == 1);
    CHECK(r.first_finding == A825OrderFinding::FsLoadWithoutPrecedingBind);
    CHECK(r.first_index == 1);
}

// first_finding is the earliest finding in emission order, and fatal/warning counters keep
// accounting after it.
static void test_first_finding_and_counters() {
    const A825EmitEvent e[] = {
        A825EmitEvent::BindGraphics, A825EmitEvent::LoadStateFragment, /* superseded */
        A825EmitEvent::LoadStateFragment, A825EmitEvent::BindGraphics,
        A825EmitEvent::LoadStateFragment, /* dropped by the next bind */
        A825EmitEvent::BindGraphics,
    };
    A825OrderReport r = run(e, 6);
    CHECK(r.fs_loads == 3);
    CHECK(r.warnings == 1);
    CHECK(r.fatal == 2);
    CHECK(r.first_finding == A825OrderFinding::FsLoadSupersededByBind);
    CHECK(r.first_index == 1);
}

static void test_names() {
    CHECK(std::strcmp(a825_emit_event_name(A825EmitEvent::BindGraphics), "bind_graphics") == 0);
    CHECK(std::strcmp(a825_emit_event_name(A825EmitEvent::BindCompute), "bind_compute") == 0);
    CHECK(std::strcmp(a825_emit_event_name(A825EmitEvent::LoadStateFragment),
                      "load_state_fragment") == 0);
    CHECK(std::strcmp(a825_emit_event_name(A825EmitEvent::LoadStateVertex),
                      "load_state_vertex") == 0);
    CHECK(std::strcmp(a825_emit_event_name(A825EmitEvent::LoadStateCompute),
                      "load_state_compute") == 0);
    CHECK(std::strcmp(a825_emit_event_name(A825EmitEvent::Draw), "draw") == 0);
    CHECK(std::strcmp(a825_order_finding_name(A825OrderFinding::None), "none") == 0);
    CHECK(std::strcmp(a825_order_finding_name(A825OrderFinding::FsLoadWithoutPrecedingBind),
                      "fs_load_without_preceding_bind") == 0);
    CHECK(std::strcmp(a825_order_finding_name(A825OrderFinding::FsLoadAfterComputeBind),
                      "fs_load_after_compute_bind") == 0);
    CHECK(std::strcmp(a825_order_finding_name(A825OrderFinding::FsLoadDroppedByBind),
                      "fs_load_dropped_by_bind") == 0);
    CHECK(std::strcmp(a825_order_finding_name(A825OrderFinding::FsLoadSupersededByBind),
                      "fs_load_superseded_by_bind") == 0);
}

int main() {
    test_empty();
    test_bind_then_load_ok();
    test_load_before_bind_is_fatal();
    test_after_compute_bind_is_fatal();
    test_dropped_by_later_bind();
    test_superseded_is_warning();
    test_other_stages_are_not_linted();
    test_first_finding_and_counters();
    test_names();

    if (g_failures != 0) {
        std::printf("FAIL pm4_a825_emit_order_test: %d of %d checks failed\n", g_failures, g_checks);
        return 1;
    }
    std::printf("PASS pm4_a825_emit_order_test: %d checks\n", g_checks);
    return 0;
}
