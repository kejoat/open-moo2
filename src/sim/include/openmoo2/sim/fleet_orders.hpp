// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The fleet orders besides "fly to a star" (issue #248, docs/re/fleets-screen.md, docs/re/fleet-panel.md): scrapping
// ships, where a star sends its new ships, engaging a star's guardian or owner, landing transports at an own colony
// and the attack through the portal. They are orders of `sim::Command`; the questions and refusals the original's
// screens show need the facts below. Splitting a fleet is no order of its own: a MoveShips with some of its ships.
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "openmoo2/sim/galaxy.hpp"
#include "openmoo2/sim/turn.hpp"

namespace openmoo2::sim {

// SCRAP of the fleets screen: the ships (the empire's own, all at one place) are gone. At a star with an own colony
// the treasury gets a quarter of their cost, and a ship another empire built gives technologies; their officers go
// back to the pool.
struct ScrapShips {
    std::vector<std::uint16_t> ships{};
    friend bool operator==(const ScrapShips&, const ScrapShips&) = default;
};

// RELOCATE of the fleets screen: ships completed at star `from` leave for star `to` when the empire gets its turn
// report. `to` -1 ends the relocation of `from`; `from` -1 means every star of the empire that has one now.
struct RelocateShips {
    std::int16_t from = -1;
    std::int16_t to = -1;
    friend bool operator==(const RelocateShips&, const RelocateShips&) = default;
};

// The fleet panel's engage button: the empire's fleet at the star no longer holds its fire there.
struct EngageStar {
    std::uint8_t star = 0;
    friend bool operator==(const EngageStar&, const EngageStar&) = default;
};

// The fleet panel's transport button: the transports unload their marines at the own colony, in list order until its
// barracks are full; an unloaded transport is gone.
struct UnloadTransports {
    std::uint16_t colony = 0;
    std::vector<std::uint16_t> ships{};
    friend bool operator==(const UnloadTransports&, const UnloadTransports&) = default;
};

// The fleet panel's attack button: the ships leave through the portal of their star for the extra star.
struct PortalAttack {
    std::vector<std::uint16_t> ships{};
    friend bool operator==(const PortalAttack&, const PortalAttack&) = default;
};

// A new name of an own ship, typed in the window with the ship's data. Spaces around it are dropped; an empty name is
// refused (the original keeps the old one then).
inline constexpr std::size_t kShipNameMax = 15;  // characters; the record's field holds 16 bytes with the NUL
struct RenameShip {
    std::uint16_t ship = 0;
    std::string name{};
    friend bool operator==(const RenameShip&, const RenameShip&) = default;
};

// What the original tells the player before it scraps.
struct ScrapFacts {
    bool at_own_colony = false;  // the empire has a colony at the ships' star; elsewhere the value is lost
    std::int32_t value = 0;      // BC
    std::vector<std::uint16_t> officers_on{};  // the ships with an officer, in list order
};
[[nodiscard]] ScrapFacts scrap_facts(const TurnState& state, PlayerId player, const std::vector<std::uint16_t>& ships);

// Why a star cannot be picked as the start or the goal of a relocation (the original's message for each).
enum class RelocationIssue : std::uint8_t {
    none,
    black_hole,
    unexplored,
    monster,       // a guardian lives there: no start (refused without a word); as a goal the player is asked
    no_colony,     // start only
    lane_blocked,  // goal only: a black hole lies between the two stars
};
// `guard`: a monster lives there that the player is told of. The original asks its list of the ships on his map
// (0x7A47A, called by 0x75035), so a guard he does not see gives neither a refusal nor a question.
// The test of star `from` as a start.
[[nodiscard]] RelocationIssue relocation_start_issue(const TurnState& state, PlayerId player, int from, bool guard);
// The test of star `to` as a goal for ships of star `from` (-1 = no lane test).
[[nodiscard]] RelocationIssue relocation_goal_issue(const TurnState& state, const TurnRules& rules, PlayerId player,
                                                    int from, int to, bool guard);
// The star that gets the new ships of star `from`, -1 none.
[[nodiscard]] int relocation_of(const TurnState& state, PlayerId player, int from);

// Infantry an own colony has room for (colony +0x130 grows by 4 per transport until it reaches this).
[[nodiscard]] int barracks_room(const TurnState& state, const TurnRules& rules, int colony);

// The end of an empire's turn reports (0xFE793): the "new this turn" flag of its ships is cleared and the ones that
// orbit a star with a relocation get their move order. Returns the number of ships sent. The nebula pictures must be
// in `state.movement_shell` as for a move order.
int send_new_ships(TurnState& state, const TurnRules& rules, PlayerId player);

}  // namespace openmoo2::sim
