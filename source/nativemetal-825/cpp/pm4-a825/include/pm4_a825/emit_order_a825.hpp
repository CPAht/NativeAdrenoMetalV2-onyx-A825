// SPDX-License-Identifier: BSD-2-Clause-Patent
// Fragment-stage load-order lint for A825 IBs.
//
// Hardware fact this module exists for (upstream NativeMetal #33, commit 8616728, inspired by
// a6xx.xml SP_UPDATE_CNTL): EVERY graphics pipeline bind writes SP_UPDATE_CNTL with
// `.fs_state = 1`, and that write DROPS a CP_LOAD_STATE6_FRAG(SB6_FS_TEX) that was already
// queued on the pipeline. Upstream hit this while fixing framebuffer-fetch ordering and
// rebuilds the FS texture block after each such bind (and, inside a GMEM recording, from IB1
// on every tile).
//
// So for the fragment stage "load state, then bind" is inverted: a load emitted before the
// bind is accepted by every emitter in this repo (they only check dwords) and then silently
// lost by the hardware. This module is the call-site check that no single packet emitter can
// perform, because it needs the *sequence*, not one packet.
//
// Only the fragment rule is enforced, because it is the only one with upstream evidence. A
// compute-bind-then-FS-load is refused as well (a compute bind also writes SP_UPDATE_CNTL, and
// fragment work cannot follow a compute bind without a graphics bind in between). Geometry,
// vertex and compute load order is deliberately *not* linted: no evidence, so no rule - an
// absent rule is honest, an invented one would not be.
#pragma once

#include <cstddef>
#include <cstdint>

namespace nm::pm4::a825 {

// The events this lint understands. Deliberately coarse: it models pipeline-affecting writes,
// not every register.
enum class A825EmitEvent : uint8_t {
    BindGraphics = 0,        // graphics pipeline bind => SP_UPDATE_CNTL(.fs_state = 1)
    BindCompute = 1,         // compute pipeline bind  => SP_UPDATE_CNTL(.cs_state = 1)
    LoadStateFragment = 2,   // CP_LOAD_STATE6_FRAG, i.e. the SB6_FS_TEX / FS const-file blocks
    LoadStateVertex = 3,     // CP_LOAD_STATE6_GEOM (not linted, recorded so counts stay honest)
    LoadStateCompute = 4,    // CP_LOAD_STATE6_STATE6 (not linted)
    Draw = 5,                // draw / dispatch; a bind after the last load is what makes it dead
};

enum class A825OrderFinding : uint8_t {
    None = 0,
    // No bind of any kind precedes the FS load: the load lands in a constant-file bank whose
    // SP_UPDATE_CNTL was never written, so the pipeline state it is meant for is undefined.
    FsLoadWithoutPrecedingBind = 1,
    // A compute bind is the nearest preceding bind: it wrote SP_UPDATE_CNTL(.cs_state) and the
    // fragment state that follows has no graphics bind to belong to.
    FsLoadAfterComputeBind = 2,
    // A later graphics bind drops this load and no FS load was re-emitted before that bind, so
    // the fragment state is missing entirely when the draw runs.
    FsLoadDroppedByBind = 3,
    // A later graphics bind drops this load, but a later FS load before that bind re-establishes
    // it: the pipeline works, this load is dead weight (a warning, not a failure).
    FsLoadSupersededByBind = 4,
};

const char *a825_emit_event_name(A825EmitEvent event);
const char *a825_order_finding_name(A825OrderFinding finding);

// Fatal = the emitted sequence will not produce the fragment state its author intended.
// Non-fatal = wasteful but correct.
bool a825_order_finding_is_fatal(A825OrderFinding finding);

struct A825OrderReport {
    uint32_t fs_loads = 0;           // fragment loads examined
    uint32_t fatal = 0;              // fatal findings
    uint32_t warnings = 0;           // non-fatal findings
    A825OrderFinding first_finding = A825OrderFinding::None; // first finding in emission order
    std::size_t first_index = 0;     // its event index
};

// Scans `events[0..count)` in emission order. Never modifies the input, never allocates, and is
// defined for count == 0 and for a null `events` with count == 0.
A825OrderReport a825_check_fs_load_order(const A825EmitEvent *events, std::size_t count);

} // namespace nm::pm4::a825
