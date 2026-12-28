// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Race picks chosen again (issue #261, docs/re/new-game.md "Race picks chosen again"): technology #62 lets an empire
// add to its race once. The screen is the custom race screen with four more picks, the government and the home world
// fixed and only some options open; the result waits in a second block of the player record and counts from the next
// turn on (turn step 4). Pure integer code.
#include <array>
#include <cstdint>
#include <optional>
#include <string>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/core/rule_file.hpp"
#include "openmoo2/sim/custom_race.hpp"
#include "openmoo2/sim/galaxy.hpp"
#include "openmoo2/sim/race_rules.hpp"

namespace openmoo2::sim {

// Declared in the turn and command headers.
struct CommandResult;
struct TurnRules;
struct TurnState;

inline constexpr int kPicksAgainBonus = 4;  // picks the technology adds to the budget

// Race costs and the stored amounts of the stat picks.
struct PicksAgainRules {
    RaceRules race{};
    // A player record holds the amount of a stat pick, not its value: entry 3 * pick + value (newgame.pick_remap).
    std::array<std::int32_t, kPickBytes> amount{};
    bool fix_owned_price = false;  // fix.newgame.mutation_choices: see PicksAgain
    // The budget of opt.newgame.race_picks_*; none = the original's. The mutation then gives its 4 picks on top of
    // what the race left of the smaller of this budget and 10 (pending_picks_again).
    std::optional<int> creation_picks{};

    // Reads them from the rule file.
    [[nodiscard]] static Expected<PicksAgainRules, std::string> from_rule_file(const RuleFile& file);
};

// The race a player record's 31 pick bytes describe, and back (the government byte keeps only its first form).
[[nodiscard]] CustomRace race_of_record(const PicksAgainRules& rules,
                                        const std::array<std::int8_t, kPickBytes>& bytes) noexcept;
[[nodiscard]] std::array<std::int8_t, kPickBytes> record_of_race(const PicksAgainRules& rules,
                                                                 const CustomRace& race) noexcept;

// The state of the screen: what the empire has (`owned`), what is taken now. `fix_owned_price` (the switch
// fix.newgame.mutation_choices): the original takes the price of the owned step of a trait with the choice of the trait
// before it in the list (for the first one: the government), so steps that fit can stay closed. With the switch the
// price is the trait's own.
class PicksAgain {
public:
    PicksAgain() = default;
    PicksAgain(const RaceRules& rules, const CustomRace& owned, bool fix_owned_price) noexcept
        : owned_(owned),
          now_(owned),
          start_(owned.picks_left(rules) + kPicksAgainBonus),
          fix_owned_price_(fix_owned_price) {}

    // The race as chosen now and as owned before.
    [[nodiscard]] const CustomRace& race() const noexcept { return now_; }
    [[nodiscard]] const CustomRace& owned() const noexcept { return owned_; }
    [[nodiscard]] int picks_left(const RaceRules& rules) const noexcept {
        return now_.picks_left(rules) + kPicksAgainBonus;
    }
    [[nodiscard]] int score_percent(const RaceRules& rules) const noexcept;

    // Whether the option reacts to a click. A penalty only when the empire has it, a bonus from the owned option
    // upwards, never the government, the home world picks and an ability the empire has; its price must fit the picks
    // left at the start, whatever was taken since.
    [[nodiscard]] bool stat_open(const RaceRules& rules, std::size_t group, std::size_t option) const noexcept;
    [[nodiscard]] bool ability_open(const RaceRules& rules, std::size_t index) const noexcept;

    // How each option is drawn.
    [[nodiscard]] PickLook stat_look(const RaceRules& rules, std::size_t group, std::size_t option) const noexcept;
    [[nodiscard]] PickLook government_look(const RaceRules& rules, std::size_t index) const noexcept;
    [[nodiscard]] PickLook ability_look(const RaceRules& rules, std::size_t index) const noexcept;

    // A click on an option; on a closed one nothing happens. A bonus that is dropped falls back to the owned option. A
    // refusal shows its message over the state of `applied`, then the result stands.
    CustomRace::Click click_stat(const RaceRules& rules, std::size_t group, std::size_t option,
                                 CustomRace* applied = nullptr) noexcept;
    CustomRace::Click click_ability(const RaceRules& rules, std::size_t index, CustomRace* applied = nullptr) noexcept;
    [[nodiscard]] bool acceptable(const RaceRules& rules) const noexcept { return picks_left(rules) >= 0; }
    // Whether clicks lead from here to a race that may be accepted: what was added is taken off again, what gives
    // picks is fetched back.
    [[nodiscard]] bool way_back(const RaceRules& rules) const noexcept;
    // After a refused ACCEPT: the screen has no other way out, so a race without a way back (prices of a mod, a race
    // that gave more back than clicks may) begins again as owned. True when it did. Never with the original's numbers.
    bool begin_again_if_stuck(const RaceRules& rules) noexcept;

    friend bool operator==(const PicksAgain&, const PicksAgain&) = default;

private:
    [[nodiscard]] int owned_price(const RaceRules& rules, std::size_t group) const noexcept;

    CustomRace owned_{};
    CustomRace now_{};
    int start_ = 0;  // the picks left when the screen opened
    bool fix_owned_price_ = true;
};

// Whether clicks can lead from `owned` to `wanted` and the screen would accept it.
[[nodiscard]] bool picks_again_possible(const RaceRules& rules, const CustomRace& owned, const CustomRace& wanted,
                                        bool fix_owned_price) noexcept;

// ACCEPT of the screen: the 31 pick bytes as the custom race screen gives them (CustomRace::to_picks).
struct ChoosePicksAgain {
    std::array<std::int8_t, kPickBytes> picks{};
    friend bool operator==(const ChoosePicksAgain&, const ChoosePicksAgain&) = default;
};

// The race of an empire that may choose now (it has the technology and did not choose yet).
[[nodiscard]] std::optional<CustomRace> pending_picks_again(const TurnState& state, const PicksAgainRules& rules,
                                                            PlayerId player);

}  // namespace openmoo2::sim
