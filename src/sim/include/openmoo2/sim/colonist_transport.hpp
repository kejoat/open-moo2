// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Sending colonists to another colony of the empire (issue #251, docs/re/colony-jobs.md "Sending colonists to another
// colony"): the check the original makes for every colonist it sends, in its order, and what each colonist meets. The
// colonies list asks its questions and prints its messages from the plan and then sends the order SendColonists.
#include <cstdint>
#include <vector>

#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/turn.hpp"

namespace openmoo2::sim {

// Why a colonist cannot go, in the order of the checks (the first one that applies counts).
enum class SettleRefusal : std::uint8_t {
    none,
    other_owner,       // the target belongs to another empire
    source_blockaded,  // an enemy blocks the star of the colony the colonist leaves
    source_closed,     // the event that cuts a star off, at the colony's star (the original gives no reason)
    source_plague,     // the plague event at the colony (the original gives no reason)
    target_outpost,
    last_colonist,  // the last colonist never leaves
    conquered,      // colonists of a conquered colony stay
    no_freighters,  // five freighters per colonist under way (only to another star)
    too_many,       // 25 colonists are under way already (only to another star)
};

// One colonist of the order, after those before it have left.
struct SettleStep {
    SettleRefusal refusal = SettleRefusal::none;
    bool no_room = false;           // the target is full (colonists under way count): the colonist would die
    bool target_blockaded = false;  // the report adds a warning
    std::uint8_t turns = 0;         // 0 = the same star, the colonist is there at once
    friend bool operator==(const SettleStep&, const SettleStep&) = default;
};

// What an order would do: the refusal of the pick-up and one step per colonist.
struct SettlePlan {
    // Not ok: the order cannot be given at all (no such colony, a colonist that cannot be picked up or cannot take the
    // job); `steps` is empty then.
    CommandResult pick_up{};
    // The colonists in the order they leave: up to the first refused one, or all of them.
    std::vector<SettleStep> steps{};
    std::uint8_t waiting = 0;  // how many colonists are picked up (the ones that do not work)
    std::uint32_t first = 0;   // the word of the first one (its job, race and origin: the report names them)
    bool job_changes = false;  // at least one of them changes its job
};

// What `order` would do colonist by colonist, whatever `order.count` says; `state` is not changed.
[[nodiscard]] SettlePlan plan_send_colonists(const TurnState& state, const TurnRules& rules, PlayerId player,
                                             const SendColonists& order);

// The colony while a player holds the colonist `pop` and its identical ones in hand: they do not work, the colony's
// production is counted without them. Not an order: the screens show the game like this until the colonists are put
// down.
// The colony and its empire's sums are calculated anew, nothing else changes: what the build screen does (0xBB1A6).
[[nodiscard]] CommandResult calculate_colony(TurnState& state, const TurnRules& rules, PlayerId player,
                                             std::uint16_t colony);
[[nodiscard]] CommandResult lift_colonists(TurnState& state, const TurnRules& rules, PlayerId player,
                                           std::uint16_t colony, std::uint8_t pop);

// The order itself (apply_command calls it).
[[nodiscard]] CommandResult send_colonists(TurnState& state, const TurnRules& rules, PlayerId player,
                                           const SendColonists& order);

}  // namespace openmoo2::sim
