// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The light on the field of a battle (#2052, Remake, docs/design/play-without-mouse.md "The battle"): where it stands,
// what it stands on, and the ways it can go. Pure functions on the battle's state, without keys, so a controller can
// use the same ones. The screen (tactical_light.cpp) keeps the light and gives the orders.
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/sim/tactical.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::ui {

// Where the light stands: the cell it points at (the middle of the ship that would fly there), and the ship or the
// stack of missiles or fighters it was put on.
struct BattleLight {
    render::Point cell{};
    int ship = -1;   // a record; not the ship whose turn it is, unless SCAN or BOARD is lit
    int stack = -1;  // a stack
    friend bool operator==(const BattleLight&, const BattleLight&) = default;
};

// What a press there would act on.
struct BattleAim {
    enum class What : std::uint8_t {
        nothing,  // out of reach, or taken
        own,      // the ship whose turn it is
        move,     // it flies to `to`
        ship,
        stack
    };
    What what = What::nothing;
    int index = -1;        // record or stack
    render::Point to{};    // move: the ship's new cell (its top left one)
    render::Rect cells{};  // what lights up, in cells of the field
    friend bool operator==(const BattleAim&, const BattleAim&) = default;
};

// Whether a ship is hidden from the player: nothing may tell of it (#470).
using BattleHidden = std::function<bool(int ship)>;

// The cells a ship covers; slot 0 is the planet. An empty rectangle for a number that is no record.
[[nodiscard]] render::Rect battle_ship_cells(const sim::TacticalState& state, int ship);
// SCAN or BOARD is lit: a press is for ships then.
[[nodiscard]] bool battle_picks_ships(const sim::TacticalState& state) noexcept;

// The light on a ship's middle.
[[nodiscard]] BattleLight battle_light_on(const sim::TacticalState& state, int ship);
// The light on a cell: on the ship that is there, if any.
[[nodiscard]] BattleLight battle_light_at(const sim::TacticalState& state, render::Point cell,
                                          const BattleHidden& hidden);
[[nodiscard]] BattleAim battle_aim(const sim::TacticalState& state, const BattleLight& light,
                                   const BattleHidden& hidden);
// Where a light that was put somewhere stands by now. Everything that shows it, says what a press does or lets it act
// asks this, so all of them mean the same place: a stack is followed on its way while a weapon would fire at it, else
// the light stands on `light.cell`, where it was last. None: what it was on is gone, or something else has come there;
// it never goes on to another ship.
[[nodiscard]] std::optional<BattleLight> battle_light_now(const sim::TacticalBattle& battle,
                                                          const sim::TacticalState& state, const BattleLight& light,
                                                          const BattleHidden& hidden);

// A cell on in a direction; over a ship in one go, for the light looks the same on all its cells. On missiles and
// fighters of the enemy it stops when a weapon reaches them. None at the edge of the field.
[[nodiscard]] std::optional<BattleLight> battle_light_step(const sim::TacticalBattle& battle,
                                                           const sim::TacticalState& state, const BattleLight& light,
                                                           render::Point by, const BattleHidden& hidden);
// The enemies from the nearest to the ship whose turn it is to the farthest; behind the ships the missiles and fighters
// a weapon reaches.
[[nodiscard]] std::vector<BattleLight> battle_light_enemies(const sim::TacticalBattle& battle,
                                                            const sim::TacticalState& state,
                                                            const BattleHidden& hidden);
// The next one of them (the previous one with `back`), round at the end; none without an enemy.
[[nodiscard]] std::optional<BattleLight> battle_light_next(const std::vector<BattleLight>& enemies,
                                                           const BattleLight& light, bool back);

// How many weapon slots would fire at a record or a stack now.
[[nodiscard]] int battle_weapons_reach(const sim::TacticalBattle& battle, int target, bool stack);
// What a press would do, in a few words (UTF-8).
[[nodiscard]] std::string battle_light_words(const sim::TacticalBattle& battle, const sim::TacticalState& state,
                                             const BattleAim& aim, Language language);

// The words beside the lit place (pixels), on whichever side there is room above row `bottom`; with `from` the way of a
// flight as a dotted line from there.
void draw_battle_light_words(Surface& surface, const render::FontSet& fonts, const std::string& utf8,
                             const render::Rect& lit, std::int32_t bottom,
                             std::optional<render::Point> from = std::nullopt);

}  // namespace openmoo2::ui
