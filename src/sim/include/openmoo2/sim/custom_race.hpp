// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The custom race of the new-game flow (issue #143, docs/re/new-game.md "Custom race"): the picks a player chooses on
// the custom race screen with a budget, and how they become the 31 pick bytes of a race. Pure integer code; the
// costs come from the race rule table (RaceRules).
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>

#include "openmoo2/sim/race_rules.hpp"

namespace openmoo2::sim {

inline constexpr int kCustomRaceBudget = 10;        // picks a race starts with
inline constexpr int kCustomRacePenaltyLimit = 10;  // the options that give picks back may give 10 in all

// What a campaign allows for an own race (#994, Remake only); without one these are the original's numbers and nothing
// is closed.
struct RaceLimits {
    int picks = kCustomRaceBudget;
    int give_back = kCustomRacePenaltyLimit;
    // The race that is accepted keeps to `give_back` as a whole; the original only refuses clicks beyond it, so a race
    // of the game whose picks the sheet begins with may have more.
    bool strict = false;
    // The rule "picks for your own race" (opt.newgame.race_picks_*) changed `picks`: the score then counts as with
    // the original's 10, so the same race scores the same whatever the budget.
    bool score_from_original = false;
    // Closed options, a bit each: per stat group and for the government by index, for the abilities by number.
    std::array<std::uint8_t, kStatGroups> stat{};
    std::uint8_t government = 0;
    std::uint32_t ability = 0;

    // Closes a pick by the number of its byte (see CustomRace), or one option of it: the group's 1..3, the government
    // 0..3, for the home 1 rich and -1 poor.
    void close(int pick, std::optional<int> option) noexcept;
    friend bool operator==(const RaceLimits&, const RaceLimits&) = default;
};

// The picks the rule opt.newgame.race_picks_* gives a race that is put together; none = the rule is off (10).
[[nodiscard]] std::optional<int> chosen_race_picks(std::span<const std::string> enabled) noexcept;
// The limits of the custom race screen of a new game of the Remake with these switches.
[[nodiscard]] RaceLimits race_limits_of(std::span<const std::string> enabled) noexcept;

// The prices of the race picks as the 64 bytes the score screen reads them from (RACESTUF.LBX entry 6 of the player's
// data has the original's): the stat options at 3 * group + option, the governments from 27, the abilities from 31.
[[nodiscard]] std::array<std::uint8_t, 64> race_cost_record(const RaceRules& rules) noexcept;

// Whether any race keeps to these limits: a government that is not closed, paid by the picks and by weak sides within
// `give_back`.
[[nodiscard]] bool any_race_fits(const RaceRules& rules, const RaceLimits& limits);

// How an option of the custom race screen looks and acts: a box that is empty (not affordable), filled (free to take)
// or bright (taken).
enum class PickLook : std::uint8_t { available, selected, disabled };

// The custom race screen's options in the order of its columns: 9 stat groups (3 options each), the government (4),
// 22 abilities. pick byte numbers: stat group g = pick 1 + g, government = pick 0 (2 * index), ability a = pick 10 + a
// (the poor home, a = 6, is pick 15 with the value -1).
struct CustomRace {
    std::array<std::uint8_t, kStatGroups> stat{};  // 0 = none, 1..3 = the option taken
    std::uint8_t government = 1;                   // 0..3; the default after "clear" is the dictatorship (index 1)
    std::array<bool, kAbilityOptions> ability{};
    RaceLimits limits{};

    // The race of a premade race's 31 pick bytes (what the screen opens with after choosing a picture).
    [[nodiscard]] static CustomRace from_picks(const std::array<std::int8_t, kPickBytes>& picks) noexcept;
    [[nodiscard]] std::array<std::int8_t, kPickBytes> to_picks() const noexcept;

    // Picks left: the budget minus the cost of everything taken (negative = overspent).
    [[nodiscard]] int picks_left(const RaceRules& rules) const noexcept;
    // The score the screen shows in percent: 100 plus 10 for every pick left, never below 0. With the rule's budget:
    // 100 plus 10 for every one of the original's 10 picks that is not spent, never below 100 (as the final score).
    [[nodiscard]] int score_percent(const RaceRules& rules) const noexcept;

    // An option looks closed when it costs more than the picks left (`bonus` = picks beyond the normal budget), when it
    // would take the penalties beyond their limit, and a food option while the rock_eater ability is taken.
    [[nodiscard]] PickLook stat_look(const RaceRules& rules, std::size_t group, std::size_t option,
                                     int bonus = 0) const noexcept;
    [[nodiscard]] PickLook government_look(const RaceRules& rules, std::size_t index, int bonus = 0) const noexcept;
    [[nodiscard]] PickLook ability_look(const RaceRules& rules, std::size_t index, int bonus = 0) const noexcept;
    // The ability that cannot be taken together with `index`, or kAbilityOptions.
    [[nodiscard]] static std::size_t opposite(std::size_t index) noexcept;

    // A click: a stat option replaces the one taken in its group and is dropped by a second click; the government is a
    // choice of exactly one; an ability toggles, taking one of a pair (low / heavy gravity, rich / poor home,
    // machine_body / rock_eater, diplomacy malus / bonus, free_research / random_research) drops the other. A click is
    // accepted whatever the budget says (verified: the screen lets the picks go negative; it only greys the options
    // that cost more than the picks left). Two clicks are refused with a message and change nothing (verified
    // 2026-12-16, docs/re/new-game.md "Accept checks"): one that would take the sum of the picks given back by the
    // penalties (every taken option with a negative cost, of any column) beyond kCustomRacePenaltyLimit, and a click on
    // a food group option while the rock_eater ability is taken. Taking the rock_eater ability empties the food group.
    // A campaign may close options: refused_closed, nothing changes.
    enum class Click : std::uint8_t { done, refused_penalties, refused_rock_eater, refused_closed };
    // `applied` (optional) receives the state with the refused click applied: the original's screen shows it while
    // the message box is open (picks readout), then the kept state returns.
    Click click_stat(const RaceRules& rules, std::size_t group, std::size_t option,
                     CustomRace* applied = nullptr) noexcept;
    Click click_government(const RaceRules& rules, std::size_t index, CustomRace* applied = nullptr) noexcept;
    Click click_ability(const RaceRules& rules, std::size_t index, CustomRace* applied = nullptr) noexcept;
    void clear() noexcept;  // the "clear" button: nothing taken, the dictatorship (or the first government not closed)
    // Takes away what the limits close (the picks of the picture's race may have it).
    void drop_closed() noexcept;
    // The sum of the picks the taken options give back, as a positive number (0 = none).
    [[nodiscard]] int penalties(const RaceRules& rules) const noexcept;
    // Whether they are more than a campaign allows (RaceLimits::strict).
    [[nodiscard]] bool gives_too_much(const RaceRules& rules) const noexcept {
        return limits.strict && penalties(rules) > limits.give_back;
    }
    // Whether the race may be accepted: no picks overspent (verified: the accept button refuses otherwise).
    [[nodiscard]] bool acceptable(const RaceRules& rules) const noexcept { return picks_left(rules) >= 0; }

    friend bool operator==(const CustomRace&, const CustomRace&) = default;
};

// Whether the custom race screen with these limits can give `picks` when it has opened with those of `start` (the
// picture's race): for picks that come from another computer (#2877).
[[nodiscard]] bool race_can_be_made(const RaceRules& rules, const RaceLimits& limits,
                                    const std::array<std::int8_t, kPickBytes>& picks,
                                    const std::array<std::int8_t, kPickBytes>& start) noexcept;

}  // namespace openmoo2::sim
