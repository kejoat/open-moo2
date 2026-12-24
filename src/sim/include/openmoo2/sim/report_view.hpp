// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What the race report screen shows about one empire (docs/re/diplomacy-report.md): its portrait and name, its
// personality and objective, how many spies it has at the viewer, the races it is allied with and at war with. Plain
// records with the original's field meanings; the save layer fills them. Read-only.
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "openmoo2/sim/galaxy.hpp"
#include "openmoo2/sim/report_tabs.hpp"

namespace openmoo2::sim {

// Everything a report screen shows.
struct ReportView {
    std::uint8_t empire = 0;
    std::uint8_t race = 0;         // 0..13: the portrait is picture 32 + race of RACES.LBX
    std::uint8_t colour = 0;       // 0..7: the portrait frame
    std::string leader{};          // the empire's leader name
    std::uint8_t personality = 0;  // 0..6 (player byte +0x27): the first word of the title
    std::uint8_t objective =
        0;  // 0..5 (player byte +0x28): the second word; 100 = the human player, who has only the first
    std::uint8_t active_spies = 0;      // 0..63: its spies at the viewer, never the viewer's own at it
    std::vector<std::string> allies{};  // race names (of their records) of the empires it has an alliance with
    std::vector<std::string> wars{};    // and of those it is at war with
    // The technology lists of the four tabs (what the right half of the screen shows).
    std::array<std::vector<ReportGroup>, kReportTabs> tabs{};
    // The applications the viewing (human) empire knows: the list shows the others in the brighter colour.
    std::array<bool, 256> viewer_knows{};
    friend bool operator==(const ReportView&, const ReportView&) = default;
};

}  // namespace openmoo2::sim
