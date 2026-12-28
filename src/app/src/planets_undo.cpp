// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "planets_undo.hpp"

#include <algorithm>
#include <array>
#include <memory>
#include <string>
#include <utility>

#include "fleet_handlers.hpp"
#include "game_inputs.hpp"
#include "home_star.hpp"
#include "map_boxes.hpp"
#include "openmoo2/core/game_format.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/empire_fields.hpp"
#include "openmoo2/ui/message_box.hpp"

namespace openmoo2::app {

// The original's table of mouse fields may hide a key of a box over the planets list (Classic only, #2039).
void planets_box_opens(Session& session, ui::NoticeBoxScreen& box) {
    if (session.program_is_classic()) {
        if (session.planets_fields->lost_key() == ui::PlanetsFieldTable::kEscape) {
            OPENMOO2_LOG_DEBUG("app", "planets list: the notice does not hear Escape");
            box.ignore_escape();
        }
        session.planets_fields->box_opens(false);
    }
}

void planets_box_opens(Session& session, ui::ConfirmBoxScreen& box) {
    if (session.program_is_classic()) {
        box.lose_key(session.planets_fields->lost_key());
        session.planets_fields->box_opens(true);
    }
}

namespace {

constexpr std::size_t kHOutOfReachColony = 0x149, kHOutOfReachOutpost = 0x14A, kHOneTurn = 0x14B, kHTurns = 0x14C,
                      kHUndoColony = 0x14D, kHUndoOutpost = 0x14E;
constexpr std::uint8_t kOutpostKind = 4;
constexpr std::uint8_t kNoTrip = 255;
constexpr std::size_t kStarBlockade = 0x2A;  // star record: one bit per empire whose ships are locked in

// A notice box over the map.
ui::Transition message(Session& session, const std::string& text) {
    auto art = ui::load_notice_box_art(*session.assets);
    auto fonts = session.assets->fonts();
    if (!art || !fonts) {
        OPENMOO2_LOG_WARN("app", "undo of an order: {}", !art ? art.error() : fonts.error());
        return ui::Transition::stay();
    }
    auto box = std::make_unique<ui::NoticeBoxScreen>(*art, *fonts, text, ui::kNoticeTextBaseMap);
    planets_box_opens(session, *box);
    return ui::Transition::push(std::move(box));
}

}  // namespace

// The star a colony or outpost ship goes back to: where it is, else the nearest own colony, else home.
std::optional<std::uint16_t> undo_star(const Session& session, const sim::PlanetsListShip& ship) {
    if (ship.star >= 0) {
        return static_cast<std::uint16_t>(ship.star);
    }
    std::optional<std::uint16_t> best;
    std::uint8_t eta = kNoTrip;
    const std::size_t stars = std::min(ship.eta.size(), session.save ? session.save->stars.size() : 0);
    for (std::size_t s = 0; s < stars; ++s) {
        const bool blockaded = sim::empire_mask_has(session.save->stars[s].raw, kStarBlockade, session.viewer);
        if (ship.eta[s] < eta && !blockaded && has_own_colony(session, s)) {
            best = static_cast<std::uint16_t>(s);
            eta = ship.eta[s];
        }
    }
    if (!best) {
        if (const auto home = capital_star(session)) {
            best = static_cast<std::uint16_t>(*home);
        }
    }
    return best;
}

// Asks whether to take back a colonise order and sends the ship away.
ui::Transition undo_send_flow(Session& session, const sim::PlanetsListShip& ship,
                              const sim::PlanetsListPlanet& planet) {
    if (!session.save || !session.assets) {
        return ui::Transition::stay();
    }
    OPENMOO2_LOG_DEBUG("app", "undo of an order: ship {}", ship.slot);
    const bool outpost = ship.kind == kOutpostKind;
    const std::string out_of_reach =
        format_game_text(h_text_of(session, outpost ? kHOutOfReachOutpost : kHOutOfReachColony),
                         std::array<FormatArg, 1>{std::string_view{planet.name}});
    const auto star = undo_star(session, ship);
    if (!star || *star >= ship.eta.size() || ship.eta[*star] == kNoTrip) {
        return message(session, out_of_reach);
    }
    const std::int32_t eta = ship.eta[*star];
    const std::string trip =
        eta == 0 ? std::string{}
                 : format_game_text(h_text_of(session, eta == 1 ? kHOneTurn : kHTurns), std::array<FormatArg, 1>{eta});
    const std::string star_name = session.save->stars[*star].name;
    std::string question = format_game_text(
        h_text_of(session, outpost ? kHUndoOutpost : kHUndoColony),
        std::array<FormatArg, 3>{std::string_view{planet.name}, std::string_view{star_name}, std::string_view{trip}});
    auto art = ui::load_confirm_box_art(*session.assets);
    auto fonts = session.assets->fonts();
    if (!art || !fonts) {
        return cannot_open(session, !art ? art.error() : fonts.error());
    }
    auto box = std::make_unique<ui::ConfirmBoxScreen>(*art, *fonts, std::move(question), nullptr,
                                                      ui::box_text_base(ui::kQuestionKindBase, 0));
    planets_box_opens(session, *box);
    box->set_follow_up([&session, slot = ship.slot, star = *star, out_of_reach](bool yes) -> ui::Transition {
        OPENMOO2_LOG_DEBUG("app", "undo of the order of ship {}, star {}: yes={}", slot, star, yes);
        if (!yes) {
            return ui::Transition::stay();
        }
        // A move order without a planet also clears the colonise order.
        // Nothing is sent anywhere new: the key "to the last destination" keeps the player's own goal (#2025).
        const auto last = session.last_destination;
        const sim::CommandResult r = issue_command(
            session, sim::Command{.player = session.viewer,
                                  .order = sim::MoveShips{.ships = {slot}, .star = static_cast<std::uint8_t>(star)}});
        session.last_destination = last;
        // `unsupported`: no order was possible at all, which the program tells itself.
        return r.ok() || r.refusal == sim::CommandRefusal::unsupported ? ui::Transition::stay()
                                                                       : message(session, out_of_reach);
    });
    return ui::Transition::push(std::move(box));
}

}  // namespace openmoo2::app
