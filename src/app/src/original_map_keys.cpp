// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "original_map_keys.hpp"

#include <array>
#include <memory>
#include <string>
#include <utility>

#include "map_boxes.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/core/game_format.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/save/trip_planner.hpp"
#include "openmoo2/sim/movement.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/message_box.hpp"

namespace openmoo2::app {
namespace {

// H strings.
constexpr std::size_t kHGameSaved = 211;
constexpr std::size_t kHBlocked = 234;
constexpr std::size_t kHParsecs = 235;

std::string h_text(Session& session, std::size_t number) {
    if (session.assets) {
        if (auto h = session.assets->h_strings()) {
            if (auto s = (*h)->at(number)) {
                return std::string{*s};
            }
        }
    }
    OPENMOO2_LOG_WARN("app", "map keys: H string {} is missing", number);
    return {};
}

ui::Transition map_notice(Session& session, std::string text) {
    if (!session.assets) {
        return ui::Transition::stay();
    }
    auto art = ui::load_notice_box_art(*session.assets);
    auto fonts = session.assets->fonts();
    if (!art || !fonts) {
        OPENMOO2_LOG_WARN("app", "map keys: {}", !art ? art.error() : fonts.error());
        return ui::Transition::stay();
    }
    return ui::Transition::push(std::make_unique<ui::NoticeBoxScreen>(*art, *fonts, std::move(text),
                                                                      ui::kNoticeTextBaseMap, ui::kNoticeMapShift));
}

// F9: the way between two stars, as the crow flies, whoever could go it.
ui::StarDistance star_distance(Session& session, std::size_t from, std::size_t to) {
    if (!session.save || from >= session.save->stars.size() || to >= session.save->stars.size()) {
        return {};
    }
    if (save::star_lane_blocked(*session.save, from, to)) {
        return {.text = h_text(session, kHBlocked), .blocked = true};
    }
    const auto& a = session.save->stars[from];
    const auto& b = session.save->stars[to];
    const int parsecs = sim::Movement::parsecs_between(a.x, a.y, b.x, b.y);
    return {.text = format_game_text(h_text(session, kHParsecs), std::array<FormatArg, 1>{parsecs})};
}

// F10: the game goes to the slot of the auto-save at once.
ui::Transition save_at_once(Session& session) {
    if (const std::string error = write_auto_save(session); !error.empty()) {
        OPENMOO2_LOG_WARN("app", "F10: {}", error);
        return map_notice(session, "The game could not be saved: " + error);
    }
    return map_notice(session, h_text(session, kHGameSaved));
}

}  // namespace

ui::GalaxyMapScreen::OriginalKeys original_map_keys(Session& session) {
    return {.own_star = [&session](std::size_t star) { return has_own_colony(session, star); },
            .relocations = [&session] { return relocation_notice(session); },
            .distance = [&session](std::size_t from, std::size_t to) { return star_distance(session, from, to); },
            .save = [&session] { return save_at_once(session); }};
}

}  // namespace openmoo2::app
