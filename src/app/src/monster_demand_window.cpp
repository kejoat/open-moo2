// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The question of the battle step for a human whose colony a monster has reached: pay it or be attacked (issue #262).
#include <array>
#include <cstdint>
#include <format>
#include <string_view>
#include <utility>

#include "battle_questions.hpp"
#include "openmoo2/core/game_format.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/save/colonies_list.hpp"
#include "openmoo2/sim/battles.hpp"
#include "openmoo2/ui/empire_look.hpp"
#include "openmoo2/ui/monster_demand_screen.hpp"
#include "shown_names.hpp"
#include "switch_asks.hpp"
#include "translated_sentences.hpp"

namespace openmoo2::app {
namespace {

// E strings: what the monster says (money, the leader's name, the star), and the notice for its own star.
constexpr std::size_t kEDemand = 0x22B, kEChooseStar = 0x1D0, kESameStar = 0x240;
constexpr int kPlayerReserve = 0x32;

}  // namespace

// Builds the dialog; the answer goes to `reply`.
Expected<std::unique_ptr<ui::Screen>, std::string> monster_demand_screen(Session& session, const BattleQuestion& q,
                                                                         const save::SaveFile& game,
                                                                         std::function<void(BattleAnswer)> reply) {
    if (!session.rules) {
        return Unexpected<std::string>{"the monster's dialog: no rule tables are loaded"};
    }
    OPENMOO2_LOG_TRACE("app", "monster demand for player {} at star {}", q.human, q.star);
    auto e = session.assets->e_strings();
    auto art = ui::load_monster_demand_art(*session.assets, game.players.size() > ui::kDataColours);
    auto map = save::to_colonies_list_view(game, static_cast<std::uint16_t>(q.human), play_rules(session)->economy,
                                           session.save_name, session_view_options(session));
    if (!e || !art || !map) {
        return Unexpected<std::string>{!e ? e.error() : !art ? art.error() : map.error().message};
    }
    const auto star = static_cast<std::size_t>(q.star);
    const auto human = static_cast<std::size_t>(q.human);
    if (star >= game.stars.size() || human >= game.players.size() || map->stars.empty()) {
        return Unexpected<std::string>{
            std::format("the monster's dialog: star {} of {}, player {} of {}, {} on the map", q.star,
                        game.stars.size(), q.human, game.players.size(), map->stars.size())};
    }
    const auto text = [&e](std::size_t number) {
        const auto s = (*e)->at(number);
        return s ? std::string{*s} : std::string{};
    };
    const std::string_view leader = game.players[human].leader;
    const std::array<FormatArg, 3> facts{sim::kMonsterDemand, leader, std::string_view{game.stars[star].name}};
    ui::MonsterDemandScreen::Model model;
    model.texts = {format_game_text(text(kEDemand), facts),
                   format_game_text(text(kEChooseStar), std::array<FormatArg, 1>{leader}),
                   no_money_answer(session, text, sim::kMonsterDemand, leader, game.stars[star].name)};
    model.same_star = text(kESameStar);
    model.can_pay = static_cast<std::int32_t>(q.tables->players.u32(q.human, kPlayerReserve)) >= sim::kMonsterDemand;
    model.star = star;
    // The original names every star of the small map; fix.ui.unexplored_star_name: not those the player does not know
    // (#1548).
    if (unexplored_names_hidden(session)) {
        show_names(session, *map);
    } else {
        for (std::size_t s = 0; s < map->stars.size() && s < game.stars.size(); ++s) {
            map->stars[s].name = game.stars[s].name;
        }
    }
    model.map = std::move(*map);
    model.text_style = q.panel_style;
    model.answer = [reply = std::move(reply)](int chosen) {
        OPENMOO2_LOG_DEBUG("app", "monster demand: answer {}", chosen);
        reply({chosen, -1});
    };
    return std::unique_ptr<ui::Screen>{std::make_unique<ui::MonsterDemandScreen>(std::move(*art), std::move(model))};
}

}  // namespace openmoo2::app
