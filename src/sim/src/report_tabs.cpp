// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The four technology lists of the INFO screen, grouped as the original orders them.
#include "openmoo2/sim/report_tabs.hpp"

#include <initializer_list>

#include "openmoo2/core/log.hpp"

namespace openmoo2::sim {

namespace {

// A heading with its technology numbers.
struct TableGroup {
    std::uint8_t heading;
    std::vector<std::uint8_t> techs;
};

// The original's four category tables (numbers only; the order is the order of the lists).
const std::array<std::vector<TableGroup>, kReportTabs>& tables() {
    static const std::array<std::vector<TableGroup>, kReportTabs> kTables{{
        {
            {1, {55, 16, 186, 189, 109, 69, 41, 40}},
            {2, {43, 173, 147, 182, 114, 166}},
            {3, {170, 99, 195, 29, 8, 7, 6, 3, 113, 108, 193, 107}},
            {5, {89, 46, 59, 4, 179}},
            {4, {24, 144, 124, 9, 138, 128, 73, 101, 145}},
            {0, {91, 176, 180, 92, 77, 65, 42, 200, 84, 62, 32}},
        },
        {
            {6, {198, 68, 162, 87, 74, 178, 183}},
            {7, {50, 19, 142}},
            {9, {49, 154, 152, 156, 22}},
            {11, {76, 136, 21, 155}},
            {12, {75, 135, 164}},
            {10, {15, 129, 130, 134, 169, 27, 168, 133, 132, 67, 14, 103}},
            {8, {141, 86}},
            {0, {61, 197, 52, 5, 131, 39, 163, 18}},
        },
        {
            {13, {174, 47, 123, 105, 54, 137, 79, 127, 97, 115, 78, 70, 104, 100}},
            {14, {139, 146, 12, 202, 149, 106, 121}},
            {15, {28, 48, 118, 10, 71, 119}},
            {16, {83, 31, 66, 17}},
            {17, {165, 30, 171, 148, 140, 80, 13}},
        },
        {
            {18, {81, 112, 161, 37, 36, 35, 34, 33}},
            {19, {56, 82, 201, 2, 117, 203, 191, 187}},
            {20, {20, 95, 88, 11, 96, 72, 120}},
            {22, {63, 184, 194, 98, 51, 167}},
            {21, {110, 44, 143, 122, 58}},
            {24, {160, 116, 181, 157}},
            {23, {45, 153, 60, 53, 102, 126, 38, 93, 94, 199, 111, 57}},
            {25, {1, 175, 85, 151, 26}},
            {0, {150, 125, 185, 90, 177, 190, 188, 23, 172, 159, 64, 196, 158, 25, 192}},
        },
    }};
    return kTables;
}

}  // namespace

// The groups of one tab, only the technologies the empire knows.
std::vector<ReportGroup> report_tab(const RecordTable& players, int empire, int tab) {
    std::vector<ReportGroup> out;
    if (tab < 0 || tab >= kReportTabs || empire < 0) {
        return out;
    }
    for (const TableGroup& g : tables()[static_cast<std::size_t>(tab)]) {
        ReportGroup shown;
        shown.heading = g.heading;
        for (const std::uint8_t app : g.techs) {
            if (players.u8(empire, kReportAppState + app) == 3) {
                shown.techs.push_back(app);
            }
        }
        if (!shown.techs.empty()) {
            out.push_back(std::move(shown));
        }
    }
    OPENMOO2_LOG_TRACE("sim", "report tabs: empire {}, tab {}: {} groups", empire, tab, out.size());
    return out;
}

}  // namespace openmoo2::sim
