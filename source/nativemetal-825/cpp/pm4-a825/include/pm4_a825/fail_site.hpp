// SPDX-License-Identifier: BSD-2-Clause-Patent
//
// A825 (pm4-a825) emit failure diagnostics: records where (file:line) an emit first failed.
// Separate namespace (nm::pm4::a825) from the A740 diagnostic slot so both emitters can be
// linked into one binary without ODR collision.
#pragma once

#include <cstdint>
#include <cstring>

namespace nm::pm4::a825 {

struct EmitFailSiteA825 {
    const char *file = nullptr;
    int line = 0;
    uint32_t cmd_index = UINT32_MAX;
    uint32_t opcode = 0;
    uint32_t cur_cmd_index = UINT32_MAX;
    uint32_t cur_opcode = 0;
};

inline thread_local EmitFailSiteA825 g_emit_fail_site{};

inline void emit_fail_reset() { g_emit_fail_site = EmitFailSiteA825{}; }

inline void emit_set_current_command(uint32_t cmd_index, uint32_t opcode) {
    g_emit_fail_site.cur_cmd_index = cmd_index;
    g_emit_fail_site.cur_opcode = opcode;
}

inline void emit_note_fail(const char *file, int line) {
    if (g_emit_fail_site.file != nullptr || file == nullptr) return;
    const char *base = std::strrchr(file, '/');
    g_emit_fail_site.file = base ? base + 1 : file;
    g_emit_fail_site.line = line;
    g_emit_fail_site.cmd_index = g_emit_fail_site.cur_cmd_index;
    g_emit_fail_site.opcode = g_emit_fail_site.cur_opcode;
}

}  // namespace nm::pm4::a825

#define NM_A825_EMIT_FAIL(status) (::nm::pm4::a825::emit_note_fail(__FILE__, __LINE__), (status))
