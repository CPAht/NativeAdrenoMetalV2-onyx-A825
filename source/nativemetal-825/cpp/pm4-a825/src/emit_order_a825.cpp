// SPDX-License-Identifier: BSD-2-Clause-Patent
#include "pm4_a825/emit_order_a825.hpp"

namespace nm::pm4::a825 {

const char *a825_emit_event_name(A825EmitEvent event) {
    switch (event) {
    case A825EmitEvent::BindGraphics: return "bind_graphics";
    case A825EmitEvent::BindCompute: return "bind_compute";
    case A825EmitEvent::LoadStateFragment: return "load_state_fragment";
    case A825EmitEvent::LoadStateVertex: return "load_state_vertex";
    case A825EmitEvent::LoadStateCompute: return "load_state_compute";
    case A825EmitEvent::Draw: return "draw";
    }
    return "unknown";
}

const char *a825_order_finding_name(A825OrderFinding finding) {
    switch (finding) {
    case A825OrderFinding::None: return "none";
    case A825OrderFinding::FsLoadWithoutPrecedingBind: return "fs_load_without_preceding_bind";
    case A825OrderFinding::FsLoadAfterComputeBind: return "fs_load_after_compute_bind";
    case A825OrderFinding::FsLoadDroppedByBind: return "fs_load_dropped_by_bind";
    case A825OrderFinding::FsLoadSupersededByBind: return "fs_load_superseded_by_bind";
    }
    return "unknown";
}

bool a825_order_finding_is_fatal(A825OrderFinding finding) {
    switch (finding) {
    case A825OrderFinding::FsLoadWithoutPrecedingBind:
    case A825OrderFinding::FsLoadAfterComputeBind:
    case A825OrderFinding::FsLoadDroppedByBind:
        return true;
    case A825OrderFinding::FsLoadSupersededByBind:
    case A825OrderFinding::None:
        return false;
    }
    return false;
}

static bool is_bind(A825EmitEvent e) {
    return e == A825EmitEvent::BindGraphics || e == A825EmitEvent::BindCompute;
}

A825OrderReport a825_check_fs_load_order(const A825EmitEvent *events, std::size_t count) {
    A825OrderReport report{};
    if (events == nullptr || count == 0) {
        return report;
    }

    for (std::size_t i = 0; i < count; ++i) {
        if (events[i] != A825EmitEvent::LoadStateFragment) {
            continue;
        }
        report.fs_loads++;

        // Nearest preceding bind: that is the write whose SP_UPDATE_CNTL the load has to follow.
        A825OrderFinding finding = A825OrderFinding::None;
        bool has_prev_bind = false;
        A825EmitEvent prev_bind = A825EmitEvent::BindGraphics;
        for (std::size_t j = i; j-- > 0;) {
            if (is_bind(events[j])) {
                has_prev_bind = true;
                prev_bind = events[j];
                break;
            }
        }

        if (!has_prev_bind) {
            finding = A825OrderFinding::FsLoadWithoutPrecedingBind;
        } else if (prev_bind != A825EmitEvent::BindGraphics) {
            finding = A825OrderFinding::FsLoadAfterComputeBind;
        } else {
            // A later graphics bind drops this load. Whether anything re-establishes it depends
            // on whether another FS load is emitted before that bind.
            std::size_t next_bind = count;
            for (std::size_t j = i + 1; j < count; ++j) {
                if (events[j] == A825EmitEvent::BindGraphics) {
                    next_bind = j;
                    break;
                }
            }
            if (next_bind != count) {
                bool re_established = false;
                for (std::size_t j = i + 1; j < next_bind; ++j) {
                    if (events[j] == A825EmitEvent::LoadStateFragment) {
                        re_established = true;
                        break;
                    }
                }
                finding = re_established ? A825OrderFinding::FsLoadSupersededByBind
                                         : A825OrderFinding::FsLoadDroppedByBind;
            }
        }

        if (finding == A825OrderFinding::None) {
            continue;
        }
        if (a825_order_finding_is_fatal(finding)) {
            report.fatal++;
        } else {
            report.warnings++;
        }
        if (report.first_finding == A825OrderFinding::None) {
            report.first_finding = finding;
            report.first_index = i;
        }
    }

    return report;
}

} // namespace nm::pm4::a825
