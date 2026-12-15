// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The custom race of the new-game flow (issue #143, docs/re/new-game.md "Custom race"): the picks a player chooses on
// the custom race screen with a budget, and how they become the 31 pick bytes of a race. Pure integer code; the
// costs come from the race rule table (RaceRules).
#include <array>
#include <cstdint>

#include "openmoo2/sim/race_rules.hpp"

namespace openmoo2::sim {

inline constexpr int kCustomRaceBudget = 10;  // picks a race starts with

// How an option of the custom race screen looks and acts: a box that is empty (not affordable), filled (free to take)
// or bright (taken).
enum class PickLook : std::uint8_t { available, selected, disabled };

// The custom race screen's options in the order of its columns: 9 stat groups (3 options each), the government (4),
// 22 abilities. pick byte numbers: stat group g = pick 1 + g, government = pick 0 (2 * index), ability a = pick 10 + a
// (the poor home world, a = 6, is pick 15 with the value -1).
struct CustomRace {
    std::array<std::uint8_t, kStatGroups> stat{};  // 0 = none, 1..3 = the option taken
    std::uint8_t government = 1;                   // 0..3; the default after "clear" is the dictatorship (index 1)
    std::array<bool, kAbilityOptions> ability{};

    // The race of a premade race's 31 pick bytes (what the screen opens with after choosing a picture).
    [[nodiscard]] static CustomRace from_picks(const std::array<std::int8_t, kPickBytes>& picks) noexcept;
    [[nodiscard]] std::array<std::int8_t, kPickBytes> to_picks() const noexcept;

    // Picks left: the budget minus the cost of everything taken (negative = overspent).
    [[nodiscard]] int picks_left(const RaceRules& rules) const noexcept;
    // The score the screen shows in percent: 100 plus 10 for every pick left, never below 0.
    [[nodiscard]] int score_percent(const RaceRules& rules) const noexcept;

    [[nodiscard]] PickLook stat_look(const RaceRules& rules, std::size_t group, std::size_t option) const noexcept;
    [[nodiscard]] PickLook government_look(const RaceRules& rules, std::size_t index) const noexcept;
    [[nodiscard]] PickLook ability_look(const RaceRules& rules, std::size_t index) const noexcept;

    // A click: a stat option replaces the one taken in its group and is dropped by a second click; the government is a
    // choice of exactly one; an ability toggles, taking one of a pair (low / high gravity, rich / poor home world,
    // creative / uncreative) drops the other. A click is accepted whatever the budget says (verified: the screen lets
    // the picks go negative; it only greys the options that cost more than the picks left).
    void click_stat(std::size_t group, std::size_t option) noexcept;
    void click_government(std::size_t index) noexcept;
    void click_ability(std::size_t index) noexcept;
    void clear() noexcept;  // the "clear" button: nothing taken, the dictatorship
    // Whether the race may be accepted (hypothesis: no picks overspent).
    [[nodiscard]] bool acceptable(const RaceRules& rules) const noexcept { return picks_left(rules) >= 0; }
};

}  // namespace openmoo2::sim
