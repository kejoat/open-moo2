// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The technology lists of the race report's four tabs (docs/re/diplomacy-report.md "Which technologies each tab
// lists"): a fixed table of categories, each with the application numbers it can show; the report lists, for the
// reported empire, the applications it knows (state 3) in the table's order and drops a category without any.
#include <array>
#include <cstdint>
#include <vector>

#include "openmoo2/sim/record_table.hpp"

namespace openmoo2::sim {

inline constexpr int kReportTabs = 4;          // achievements, colony, weapons, equipment
inline constexpr int kReportAppState = 0x117;  // player record: state byte of application 0 (3 = known)

// A heading and the technologies listed under it.
struct ReportGroup {
    std::uint8_t heading = 0;           // BILLTEX2 message number of the category's name
    std::vector<std::uint8_t> techs{};  // application numbers (TECHNAME entry 83 + number is the name)
    friend bool operator==(const ReportGroup&, const ReportGroup&) = default;
};

// The groups of tab `tab` (0..3) for the empire `empire` of `players`: only known applications, no empty group.
[[nodiscard]] std::vector<ReportGroup> report_tab(const RecordTable& players, int empire, int tab);

}  // namespace openmoo2::sim
