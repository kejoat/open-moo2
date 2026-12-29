// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Repairs of the original's faults of damage and special weapons (docs/re/original-bugs.md 2.6): the parts that work on
// the battle map. Each does something only with its switch.
#include <algorithm>
#include <cstdint>

#include "openmoo2/sim/tactical.hpp"

namespace openmoo2::sim {

namespace {
// Far above every volley; three times as much still fits an int.
constexpr std::int64_t kVolleyLimit = 500'000'000;
}  // namespace

// fix.combat.screen_independent_rules: the speed setting changes only the picture. Without it ships, stacks and effects
// go in longer steps, and so point defence fires less often and fewer random numbers are used (1.31).
bool TacticalBattle::fast_steps() const {
    return s_.super_fast == 1 && !options_.screen_independent_rules;
}

// Whether the screen is told step n: with the switch only every `every`-th at the faster speed, as many as before; at
// the pace between (#2427) some more.
bool TacticalBattle::step_shown(int n, int every) const {
    if (half_pace_ && s_.super_fast != 1) {
        return shown_at_half_pace(n, every);
    }
    return s_.super_fast != 1 || !options_.screen_independent_rules || n % every == every - 1;
}

// fix.combat.hidden_ship_untouchable: a fully hidden ship is out of reach for a blast.
bool TacticalBattle::out_of_reach(int i) const {
    constexpr int kHidden = 4;
    return r_.fixes.hidden_ship_untouchable && ships().u8(i, sf::cloak_state) == kHidden;
}

// opt.combat.one_shot_each: units of the trap and the strongest weapon that ship i can still fire. A bombardment fires
// them all, because nobody aims a second time there.
int TacticalBattle::single_shots(int i) const {
    int left = 0;
    for (int k = 0; k < 8 && r_.fixes.one_shot_each && c_.is_dead(i) == 0; ++k) {
        const int w = ships().i16(i, sf::weapon(k, sf::w_id));
        left += w == 0x25 || w == 0x26 ? ships().u8(i, sf::weapon(k, sf::w_shots)) : 0;
    }
    return left;
}

// fix.combat.strong_volleys: a sum of damage in the computer's plans. 1.31 keeps the low 16 bits with a sign, so from
// 32,768 to 65,535 a volley counts as less than none and then begins again at 0; with the switch it counts in full.
int TacticalBattle::volley(std::int64_t damage) const {
    if (!r_.fixes.strong_volleys) {
        return static_cast<std::int16_t>(damage & 0xFFFF);
    }
    return static_cast<int>(std::clamp<std::int64_t>(damage, -kVolleyLimit, kVolleyLimit));
}

// fix.combat.keep_target: the worth of a target the ship is to stay with, counted `times`. 1.31 cuts the result at
// 60,000, so above that the favoured target loses against any other one that is worth more than 60,000.
std::int64_t TacticalBattle::favoured(std::int64_t worth, int times) const {
    constexpr std::int64_t kMostFavoured = 60000;
    if (worth <= 0) {
        return worth;
    }
    return r_.fixes.keep_target ? worth * times : std::min(worth * times, kMostFavoured);
}

// The two reasons against boarding that 1.31 forgets for a human player.
TacticalRefusal TacticalBattle::check_board_out_of_battle(int t) const {
    if (out_of_reach(t)) {
        return TacticalRefusal::board_hidden;
    }
    return c_.devices_rest(t) ? TacticalRefusal::board_frozen : TacticalRefusal::none;
}

// Runs `shots` with ship i at the cell of pixel (x, y), where it is now in flight. 1.31 leaves its record at the cell
// where the move began until the flight has ended; fix.combat.defence_range_at_moment.
void TacticalBattle::while_at(int i, int x, int y, const std::function<void()>& shots) {
    if (!r_.fixes.defence_range_at_moment) {
        shots();
        return;
    }
    RecordTable& S = ships();
    const int from_x = S.u8(i, sf::grid_x);
    const int from_y = S.u8(i, sf::grid_y);
    S.w8(i, sf::grid_x, (x + 10) / 20);
    S.w8(i, sf::grid_y, (y + 10) / 20);
    shots();
    S.w8(i, sf::grid_x, from_x);
    S.w8(i, sf::grid_y, from_y);
}

// Defensive fire at ship i in flight at pixel (x, y) towards (ex, ey).
void TacticalBattle::overwatch_flight(int i, int x, int y, int ex, int ey) {
    while_at(i, x, y, [&] { overwatch(i, x, y, ex, ey); });
}

}  // namespace openmoo2::sim
