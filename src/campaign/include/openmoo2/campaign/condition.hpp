// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A condition of a campaign as its author wrote it, and the numbers that may differ by level (docs/design/campaign.md).
// Goals, events, links and the steps of a guide use it. `line` = the line in campaign.json.
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/sim/mission.hpp"

namespace openmoo2::campaign {

// How hard the player wants it.
enum class Level : std::uint8_t { easy, normal, hard };
inline constexpr std::size_t kLevels = 3;
[[nodiscard]] std::string_view to_string(Level level) noexcept;
[[nodiscard]] std::optional<Level> parse_level(std::string_view name) noexcept;

// A number, or one per level.
struct Number {
    std::array<std::int64_t, kLevels> values{};
    [[nodiscard]] std::int64_t at(Level level) const noexcept { return values[static_cast<std::size_t>(level)]; }
};
[[nodiscard]] constexpr Number same_number(std::int64_t value) noexcept {
    return {{value, value, value}};
}

// What a condition looks at: the running game, or the answers at the start (start.hpp). The latter are decided before
// the first map; what is left of them then is `always` or `never`. The simulation knows only the first kind.
enum class Asks : std::uint8_t { game, chosen, race_pick, always, never };

// A condition with the author's ids; the kinds are the simulation's.
struct Condition {
    sim::ConditionKind kind = sim::ConditionKind::all;
    Asks asks = Asks::game;
    std::vector<int> values{};  // chosen: the values (`number` = the option); race_pick: the options (`number` = pick)
    std::string who{}, whom{}, place{};
    std::string ref{};  // the variable, the goal, the ship group, the event or the scene
    int number = -1;
    std::vector<int> also{};  // building: one of these does as well
    int hull = -1;
    Number amount = same_number(1);
    bool of_start = false;     // `amount` is per cent of what there was at the start of the map
    bool since_start = false;  // only what has come since the start of the map
    sim::GoalState state = sim::GoalState::reached;
    sim::TreatyKind treaty = sim::TreatyKind::non_aggression;
    std::vector<Condition> parts{};
    std::uint32_t line = 0;
};

// "Not" of something that is counted from the start of the map on: true from the first turn, and once it is not true
// any more it never will be again.
[[nodiscard]] inline bool only_from_start(const Condition& c) noexcept {
    return c.asks == Asks::game && c.kind == sim::ConditionKind::negation && c.parts.size() == 1 &&
           c.parts.front().asks == Asks::game && sim::counts_from_start(c.parts.front().kind);
}

}  // namespace openmoo2::campaign
