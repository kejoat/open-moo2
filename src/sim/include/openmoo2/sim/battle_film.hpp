// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The four moments of the battle step at which the original plays a small film for a human player (docs/re/videos.md
// "Event clips", issue #260), and what the empire that beats the guardian of the special star gets (0x980DB).
#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "openmoo2/sim/design_rules.hpp"
#include "openmoo2/sim/economy.hpp"
#include "openmoo2/sim/research_rules.hpp"

namespace openmoo2::sim {

// A film to play, who sees it and what follows it.
struct BattleFilm {
    enum class Kind : std::uint8_t {
        guardian_beaten,   // the empire beat the guardian (side 9)
        planet_destroyed,  // the empire chose to destroy the planet of a beaten colony, or lost its own that way
        colony_devoured,   // a monster of side 10 hit something at the empire's colony
        invaders_home,     // a tactical battle at the invaders' home is about to begin (0x47977)
    };
    Kind kind = Kind::guardian_beaten;
    int empire = -1;  // the human who sees it
    // guardian_beaten: what the message box after the film says.
    bool officer = false;      // the officer joined with his ship
    std::vector<int> techs{};  // the technologies gained, in the order the box lists them
};

// The officer who commands the prize ship: his leader record.
inline constexpr int kGuardianOfficer = 65;

// A default that gives an object back is a named function, not a lambda: in a debug build of MSVC the lambda of such a
// default gave nothing back (seen 2026-12-25 with base_name; taken for a mix-up with a lambda of another file).
[[nodiscard]] inline std::vector<int> no_gifts(int /*leader*/, int /*empire*/) {
    return {};
}

// The routines of other areas the reward calls.
struct GuardianRewardCalls {
    std::function<int(int empire)> officers = [](int) { return 0; };  // ship officers employed (0x9776C)
    // Gives what the leader brings; the technologies among it, which the window names with `name_gifts` (#828).
    std::function<std::vector<int>(int leader, int empire)> gifts = no_gifts;
    bool name_gifts = false;
    std::function<bool(int empire, int app)> may_get_tech = [](int, int) { return false; };  // 0xE412B
    std::function<void(int empire, int app)> gain_tech = [](int, int) {};                    // 0xE4204
};

// The head (0x63 bytes) of the prize ship's record (0x58487).
[[nodiscard]] std::array<std::uint8_t, 0x63> prize_ship_design(const std::string& name, const DesignRules* design);

// The guardian's ship record becomes a ship of the empire at the special star, with the officer unless the empire has
// `max_officers` already; then one fixed technology and up to three random ones of the same field.
[[nodiscard]] BattleFilm guardian_reward(EconomyState& state, int empire, const std::string& ship_name,
                                         int max_officers, const ResearchRules& research, const DesignRules& design,
                                         const GuardianRewardCalls& calls);

}  // namespace openmoo2::sim
