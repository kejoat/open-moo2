// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "original_map_keys.hpp"

#include <array>
#include <memory>
#include <string>
#include <utility>

#include "fleet_handlers.hpp"
#include "map_boxes.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/core/game_format.hpp"
#include "openmoo2/core/game_options.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/save/trip_planner.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/empire_fields.hpp"
#include "openmoo2/sim/fleet_orders.hpp"
#include "openmoo2/sim/movement.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/message_box.hpp"

namespace openmoo2::app {
namespace {

// H strings.
constexpr std::size_t kHToUnexplored = 133;
constexpr std::size_t kHFirstSwitch = 166;  // the names of the eight switches
constexpr std::size_t kHOneRelocation = 209;
constexpr std::size_t kHNoRelocation = 210;
constexpr std::size_t kHGameSaved = 211;
constexpr std::size_t kHAllRelocated = 221;
constexpr std::size_t kHOn = 231;
constexpr std::size_t kHOff = 232;
constexpr std::size_t kHBlocked = 234;
constexpr std::size_t kHParsecs = 235;

// A string of the H table.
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

// A notice box over the map.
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
    OPENMOO2_LOG_DEBUG("app", "map key F10: save at once");
    if (const std::string error = write_auto_save(session); !error.empty()) {
        OPENMOO2_LOG_WARN("app", "F10: {}", error);
        const bool german = session.language == Language::german;
        return map_notice(session, render::utf8_to_font_text((german ? "Das Spiel konnte nicht gespeichert werden: "
                                                                     : "The game could not be saved: ") +
                                                             error));
    }
    return map_notice(session, h_text(session, kHGameSaved));
}

// Star record: where the new ships of each empire go, one star number per empire, 0xFFFF = they stay.
std::size_t relocation_count(const Session& session) {
    constexpr std::size_t kRelocations = 0x54;
    std::size_t count = 0;
    for (std::size_t i = 0; session.save && i < session.save->star_count && i < session.save->stars.size(); ++i) {
        count += sim::empire_u16(session.save->stars[i].raw, kRelocations, session.viewer) != 0xFFFF ? 1U : 0U;
    }
    return count;
}

// F4 with two or more relocations: the star clicked becomes the goal of all of them. As the original, nothing is
// checked (a goal behind a black hole or without a colony is taken); fix.ui.relocate_unexplored refuses an unexplored
// star with the message of the fleets screen.
ui::Transition relocate_all(Session& session, std::size_t star) {
    OPENMOO2_LOG_DEBUG("app", "map key: all relocations to star {}", star);
    if (rule_option_on(session, "fix.ui.relocate_unexplored") && session.save) {
        const auto state = save::to_turn_state(*session.save, session.save_name);
        if (state && sim::relocation_goal_issue(*state, *session_turn_rules(session), session.viewer, -1,
                                                static_cast<int>(star), nullptr) == sim::RelocationIssue::unexplored) {
            OPENMOO2_LOG_DEBUG("app", "map key: star {} is not explored: refused", star);
            return session.assets ? warning_box(session, h_text(session, kHToUnexplored)) : ui::Transition::stay();
        }
    }
    const auto result = issue_command(
        session, sim::Command{.player = session.viewer,
                              .order = sim::RelocateShips{.from = -1, .to = static_cast<std::int16_t>(star)}});
    if (!result.ok()) {
        return ui::Transition::stay();
    }
    const std::string_view name{session.save->stars[star].name};
    return map_notice(session, format_game_text(h_text(session, kHAllRelocated), std::array<FormatArg, 1>{name}));
}

// Alt+F1 .. F8: a switch of the settings dialog. Alt+F4 has no switch: the original shows the word for "on" alone.
// Alt+F9 and Alt+F10 ask about the slot used last: load it, save into it (#951).
ui::Transition key_with_alt(Session& session, int key) {
    constexpr std::array<bool GameOptions::*, 8> kSwitches{
        &GameOptions::turn_summary,       &GameOptions::turn_wait,
        &GameOptions::enemy_moves,        nullptr,
        &GameOptions::auto_select_ships,  &GameOptions::animations,
        &GameOptions::auto_select_colony, &GameOptions::relocation_lines};
    constexpr int kLoadLast = 9, kSaveLast = 10;
    if ((key == kLoadLast || key == kSaveLast) && session.last_slot_question) {
        return session.last_slot_question(key == kLoadLast);
    }
    if (key < 1 || key > static_cast<int>(kSwitches.size())) {
        return ui::Transition::stay();
    }
    const auto k = static_cast<std::size_t>(key - 1);
    if (kSwitches[k] == nullptr) {
        return map_notice(session, " " + h_text(session, kHOn));
    }
    bool& value = session.options.*kSwitches[k];
    value = !value;
    OPENMOO2_LOG_DEBUG("app", "map key: switch {} now {}", key, value);
    if (session.remember_options) {
        session.remember_options(session.options);
    }
    return map_notice(session, h_text(session, kHFirstSwitch + k) + " " + h_text(session, value ? kHOn : kHOff));
}

}  // namespace

// The original's function keys on the map (distance, relocation, switches, saving and loading at once).
ui::GalaxyMapScreen::OriginalKeys original_map_keys(Session& session) {
    return {.own_star = [&session](std::size_t star) { return has_own_colony(session, star); },
            .relocations =
                [&session] {
                    return map_notice(
                        session, h_text(session, relocation_count(session) == 1 ? kHOneRelocation : kHNoRelocation));
                },
            .relocation_count = [&session] { return relocation_count(session); },
            .relocate_all = [&session](std::size_t star) { return relocate_all(session, star); },
            .with_alt = [&session](int key) { return key_with_alt(session, key); },
            .distance = [&session](std::size_t from, std::size_t to) { return star_distance(session, from, to); },
            .save = [&session] { return save_at_once(session); }};
}

}  // namespace openmoo2::app
