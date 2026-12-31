// SPDX-License-Identifier: BSD-2-Clause-Patent
// Stdin probe for the T2.11 baseline: feeds finished IB dword streams through
// compute_a825_ib_stats() so tools/ib_stats_baseline.py can compare its own independent parser
// against this one on the same input.
//
// Protocol (one case per group, blank lines ignored):
//   CASE <name>
//   <hex dwords...>
// Output per case, one line:
//   IBSTAT <name> dwords=.. packets=.. t0=.. t2=.. t4=<pkts>/<dwords> t7=<pkts>/<dwords> ...
//   IBERR  <name> <status> at=<word index>
// Exit code 1 if any case failed to parse.
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "pm4_a825/ib_stats_a825.hpp"

using namespace nm::pm4::a825;

namespace {

std::vector<uint32_t> parse_hex(const char *text) {
    std::vector<uint32_t> out;
    const char *p = text;
    while (*p != '\0') {
        while (*p == ' ' || *p == '\t') ++p;
        if (*p == '\0') break;
        char *end = nullptr;
        const unsigned long v = std::strtoul(p, &end, 16);
        if (end == p) break;
        out.push_back(static_cast<uint32_t>(v & 0xFFFFFFFFu));
        p = end;
    }
    return out;
}

} // namespace

int main() {
    char line[8192];
    std::string name;
    std::vector<uint32_t> words;
    int failures = 0;
    int cases = 0;

    const auto flush = [&]() {
        if (name.empty()) return;
        ++cases;
        const A825IbStatsResult r = compute_a825_ib_stats(words.data(), words.size());
        if (r.status != A825IbStatsStatus::Ok) {
            std::printf("IBERR %s %s at=%zu\n", name.c_str(), a825_ib_stats_status_name(r.status),
                        r.bad_word);
            ++failures;
        } else {
            std::printf("IBSTAT %s %s\n", name.c_str(), format_a825_ib_stats_line(r.stats).c_str());
        }
        name.clear();
        words.clear();
    };

    while (std::fgets(line, sizeof(line), stdin) != nullptr) {
        if (std::strncmp(line, "CASE ", 5) == 0) {
            flush();
            name = std::string(line + 5);
            while (!name.empty() && (name.back() == '\n' || name.back() == '\r')) name.pop_back();
            continue;
        }
        if (name.empty()) continue;
        std::vector<uint32_t> more = parse_hex(line);
        words.insert(words.end(), more.begin(), more.end());
    }
    flush();

    if (cases == 0) {
        std::printf("IBERR (no cases on stdin)\n");
        return 1;
    }
    return failures == 0 ? 0 : 1;
}
