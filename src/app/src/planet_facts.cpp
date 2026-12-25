// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "planet_facts.hpp"

#include <array>
#include <cstdlib>
#include <format>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/core/game_format.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/save/colonies_list.hpp"
#include "openmoo2/save/planets_list.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/titled_box.hpp"

namespace openmoo2::app {
namespace {

// A string of the H table; "" when missing.
std::string h_text(Session& session, std::size_t number) {
    if (auto h = session.assets->h_strings()) {
        if (auto s = (*h)->at(number)) {
            return std::string{*s};
        }
    }
    return {};
}

}  // namespace

// The box with the facts of the planet in this orbit.
ui::Transition planet_facts_box(Session& session, std::size_t star, std::uint8_t orbit) {
    constexpr std::size_t kTitle = 0x178, kPopulation = 0x170, kFood = 0x171, kIndustry = 0x172, kResearch = 0x173;
    constexpr std::size_t kNoUpkeep = 0x174, kUpkeepLess = 0x189, kUpkeepMore = 0x18A;
    constexpr std::size_t kNoWorker = 0x176, kWorkerMore = 0x18B, kWorkerLess = 0x18C;
    // Right edges of the second column; the original's box is ten pixels narrower without a percentage.
    constexpr std::int32_t kNumberRight = 317, kNothingRight = 320, kPercentRight = 330, kNarrower = 10;
    if (!session.save || !session.rules || star >= session.save->stars.size() || orbit >= sim::kOrbitSlots) {
        return ui::Transition::stay();
    }
    OPENMOO2_LOG_DEBUG("app", "planet facts: star {} orbit {}", star, orbit);
    const std::uint16_t planet = session.save->stars[star].orbit[orbit];
    auto facts = save::to_planet_facts(*session.save, session.viewer, planet, session.rules->economy, session.save_name,
                                       session_view_options(session));
    auto art = ui::load_notice_box_art(*session.assets);
    auto fonts = session.assets->fonts();
    if (!facts || !art || !fonts) {
        OPENMOO2_LOG_WARN("app", "facts of planet {}: {}", planet,
                          !facts ? facts.error().message
                          : !art ? art.error()
                                 : fonts.error());
        return ui::Transition::stay();
    }
    std::size_t place = 0;
    for (std::size_t k = 0; k <= orbit; ++k) {
        place += session.save->stars[star].orbit[k] != 0xFFFFU ? 1U : 0U;
    }
    const std::string name = std::format("{} {}", session.save->stars[star].name, save::roman_planet_number(place));
    std::vector<ui::BoxRow> rows;
    const auto number = [&](std::size_t label, std::int32_t value) {
        rows.push_back({.label = h_text(session, label), .value = std::to_string(value), .right = kNumberRight});
    };
    const auto percent = [&](std::int32_t value, std::size_t none, std::size_t more, std::size_t less) {
        if (value == 0) {
            rows.push_back({.label = h_text(session, none), .value = "--", .right = kNothingRight});
        } else {
            rows.push_back({.label = h_text(session, value > 0 ? more : less),
                            .value = std::format("{}%", std::abs(value)),
                            .right = kPercentRight});
        }
    };
    const sim::PlanetProspects& p = facts->prospects;
    number(kPopulation, facts->max_population);
    number(kFood, p.food_x2 / 2);
    if (p.food_x2 % 2 != 0 && rule_option_on(session, "fix.ui.planet_numbers")) {
        rows.back().value += ".5";  // the original cuts the half off (#847)
    }
    number(kIndustry, p.industry);
    number(kResearch, p.research);
    percent(p.maintenance, kNoUpkeep, kUpkeepMore, kUpkeepLess);
    percent(p.worker, kNoWorker, kWorkerMore, kWorkerLess);
    if (p.maintenance == 0 && p.worker == 0) {
        for (ui::BoxRow& row : rows) {
            row.right -= kNarrower;
        }
    }
    auto box = std::make_unique<ui::TitledBoxScreen>(
        std::move(*art), std::move(*fonts),
        format_game_text(h_text(session, kTitle), std::array<FormatArg, 1>{std::string_view{name}}), std::string{},
        ui::kNoticeTextBaseMap, ui::BoxPlace::map);
    box->set_rows(std::move(rows));
    return ui::Transition::push(std::move(box));
}

}  // namespace openmoo2::app
