// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/tooltips.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <format>
#include <string_view>

#include "openmoo2/ui/colonies_list_screen.hpp"
#include "openmoo2/ui/colony_screen.hpp"

namespace openmoo2::ui {
namespace {

// The pictures of the map's panel, counted from the right border, because a wider canvas moves them.
constexpr std::int32_t kPanelFromRight = 95;
constexpr std::int32_t kPanelTop = 50;
constexpr std::int32_t kPanelPitch = 74;
constexpr std::int32_t kPanelSide = 70;
constexpr std::int32_t kPanelPictures = 5;

// The job rows of the colony screen: its mouse fields (docs/re/colony-jobs.md).
constexpr render::Rect kColonyJobs{310, 62, 200, 90};
constexpr std::int32_t kColonyRowHeight = 30;
// The icon rows of the selected colony on the colonies list.
constexpr render::Rect kListIcons{0x6A, 349, 0x16E - 0x6A, 18 * 4};
constexpr std::int32_t kListIconPitch = 18;

std::string job_line(const sim::ColonyView& view, std::size_t job, Language language) {
    static constexpr std::array<std::array<std::string_view, sim::kJobCount>, 2> kJobs{
        {{"Farmers", "Workers", "Scientists"}, {"Bauern", "Arbeiter", "Forschende"}}};
    const auto count = std::ranges::count_if(
        view.pops, [&](const sim::PopSight& p) { return p.job == static_cast<std::uint8_t>(job) && p.employed; });
    return std::format("{}: {}", kJobs[language == Language::german ? 1 : 0][job], count);
}

}  // namespace

std::string production_line(const sim::ColonyView& view, std::size_t kind, Language language) {
    const bool de = language == Language::german;
    const sim::ProductionRow& row = view.production[std::min(kind, sim::kProductionKinds - 1)];
    const int made = static_cast<std::int16_t>(row.total);
    const int used = row.spent;
    std::string text;
    switch (kind) {
        case 0:
            text = de ? std::format("Nahrung: {} erzeugt, {} verbraucht", made, used)
                      : std::format("Food: {} made, {} eaten", made, used);
            if (row.net > 0) {
                text += de ? std::format(", {} geliefert", row.net) : std::format(", {} shipped in", row.net);
            }
            return text;
        case 1:
            text = de ? std::format("Industrie: {} erzeugt", made) : std::format("Industry: {} made", made);
            if (used > 0) {
                text += de ? std::format(", {} Unterhalt", used) : std::format(", {} upkeep", used);
            }
            if (view.pollution > 0) {
                text += de ? std::format("\n{} gehen durch Verschmutzung verloren", view.pollution)
                           : std::format("\n{} lost to pollution", view.pollution);
            }
            return text;
        case 2:
            return de ? std::format("Forschung: {} Punkte", made) : std::format("Research: {} points", made);
        default:
            return de ? std::format("Geld: {} BC eingenommen, {} BC Unterhalt", made, used)
                      : std::format("Money: {} BC earned, {} BC upkeep", made, used);
    }
}

std::string map_panel_tooltip(render::Point at, std::int32_t width, const sim::EmpireReadout& empire,
                              Language language) {
    const std::int32_t left = width - kPanelFromRight;
    const std::int32_t down = at.y - kPanelTop;
    if (at.x < left || at.x >= left + kPanelSide || down < 0 || down % kPanelPitch >= kPanelSide) {
        return {};
    }
    const bool de = language == Language::german;
    switch (down / kPanelPitch) {
        case 0:
            return de ? std::format("Staatskasse: {} BC\n{:+} BC pro Runde", empire.reserve, empire.income)
                      : std::format("Treasury: {} BC\n{:+} BC a turn", empire.reserve, empire.income);
        case 1:
            return de ? std::format("Kommandopunkte: {} von {} belegt", empire.command_used, empire.command_points)
                      : std::format("Command points: {} of {} used", empire.command_used, empire.command_points);
        case 2:
            return de ? std::format("Nahrung: {:+} pro Runde", empire.food)
                      : std::format("Food: {:+} a turn", empire.food);
        case 3:
            return de ? std::format("Frachtschiffe: {}", empire.freighters)
                      : std::format("Freighters: {}", empire.freighters);
        case kPanelPictures - 1:
            return de ? std::format("Forschung: {} Punkte pro Runde\nKlick: Projekt wählen", empire.research)
                      : std::format("Research: {} points a turn\nClick: choose a project", empire.research);
        default:
            return {};
    }
}

std::string fleet_tooltip(const sim::FleetSight& fleet, sim::PlayerId viewer, Language language) {
    const bool de = language == Language::german;
    const bool own = fleet.owner == viewer;
    std::string text = de ? (own ? "Eigene Flotte: " : "Fremde Flotte: ") : (own ? "Your fleet: " : "Foreign fleet: ");
    if (fleet.ships == 1) {
        text += de ? "1 Schiff" : "1 ship";
    } else {
        text += std::format("{} {}", fleet.ships, de ? "Schiffe" : "ships");
    }
    if (fleet.eta >= 0) {
        text += de ? std::format("\nAnkunft in {} Runde{}", fleet.eta, fleet.eta == 1 ? "" : "n")
                   : std::format("\nArrives in {} turn{}", fleet.eta, fleet.eta == 1 ? "" : "s");
    }
    return text;
}

std::string colony_tooltip(render::Point at, const sim::ColonyView& view, Language language) {
    if (kColonyJobs.contains(at)) {
        return job_line(view, static_cast<std::size_t>((at.y - kColonyJobs.y) / kColonyRowHeight), language);
    }
    if (at.x < kProductionRowX || at.x >= kProductionRowX + kProductionRowWidth) {
        return {};
    }
    for (std::size_t row = 0; row < sim::kProductionKinds; ++row) {
        if (at.y >= kProductionRowY[row] && at.y < kProductionRowY[row] + kColonyRowHeight - 2) {
            return production_line(view, kProductionRowKind[row], language);
        }
    }
    return {};
}

std::string colonies_list_tooltip(render::Point at, const ColoniesListState& state, const sim::ColoniesListView& view,
                                  Language language) {
    if (kListIcons.contains(at)) {
        const auto row = std::ranges::find_if(view.rows, [&](const sim::ColoniesListRow& r) {
            return static_cast<std::int32_t>(r.colony) == state.selected;
        });
        return row == view.rows.end()
                   ? std::string{}
                   : production_line(row->view, static_cast<std::size_t>((at.y - kListIcons.y) / kListIconPitch),
                                     language);
    }
    const std::int32_t down = at.y - kListFieldTop;
    if (down < 0 || down >= kListFieldHeight * static_cast<std::int32_t>(kListRows)) {
        return {};
    }
    const std::size_t index = state.first + static_cast<std::size_t>(down / kListFieldHeight);
    if (index >= state.order.size() || state.order[index] >= view.rows.size()) {
        return {};
    }
    for (std::size_t job = 0; job < sim::kJobCount; ++job) {
        if (at.x >= kListPopX[job] && at.x < kListPopLimit[job]) {
            const sim::ColonyView& colony = view.rows[state.order[index]].view;
            return job_line(colony, job, language) + "\n" + production_line(colony, job, language);
        }
    }
    return {};
}

}  // namespace openmoo2::ui
