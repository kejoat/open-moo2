// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The player's orders to its leaders (docs/re/leaders-screen.md "Actions", issue #247): hire, pool, dismiss and assign
// on the leaders screen, and the answer to a leader's offer after a turn. The original works on the records while the
// screen is open and compares with the state at opening (travel times, recalculations on leaving), so one visit of the
// screen is one order with all its steps. Pure integer code, no I/O (ADR 0005).
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/sim/galaxy.hpp"
#include "openmoo2/sim/leaders_screen_view.hpp"
#include "openmoo2/sim/record_table.hpp"
#include "openmoo2/sim/turn.hpp"

namespace openmoo2::sim {

// hire: an offered leader enters the service for its price. pool: the leader leaves its post for the officer pool.
// dismiss: the leader leaves the empire (an offered one is sent away). assign: to ship `target` (an officer) or to the
// viewer's colonies at star `target` (a colony leader); the leader that holds the post goes to the pool. ask: the box
// "hire him?" was opened, whatever the answer; Classic only, because the original draws there (#1399).
enum class LeaderAction : std::uint8_t { hire, pool, dismiss, assign, ask };

// One click of the leaders screen.
struct LeaderStep {
    LeaderAction action = LeaderAction::hire;
    std::uint8_t leader = 0;   // leader record 0..66
    std::uint16_t target = 0;  // assign only: ship slot or star
    friend bool operator==(const LeaderStep&, const LeaderStep&) = default;
};

// One visit of the leaders screen: its steps in order. Refused as a whole when one step is not possible.
struct LeaderOrders {
    std::vector<LeaderStep> steps{};
    friend bool operator==(const LeaderOrders&, const LeaderOrders&) = default;
};

// The answer to the leader that offered to join in the last turn: yes = hired for its price; no = the leader stays in
// the list as "for hire" (30 turns).
struct AnswerLeaderOffer {
    bool accept = false;
    friend bool operator==(const AnswerLeaderOffer&, const AnswerLeaderOffer&) = default;
};

// What the original notes for every leader when the screen opens: the travel times of the visit follow from it.
struct LeaderVisit {
    struct Entry {
        std::uint8_t status = 0xFF;
        std::int16_t place = -1;  // ship slot or star; a colony leader in the pool or on offer counts as at the capital
        std::int8_t timer = 0;
    };
    std::array<Entry, kLeaderSlotCount> at{};
};
[[nodiscard]] LeaderVisit open_leader_visit(const TurnState& state, PlayerId player);

// The turns leader `lid` needs to ship slot / star `target` (0x98E4B, 0x98F42): from the pool or on offer none at the
// capital's star, otherwise 5; back to the place it had when the screen opened the turns that were left then.
[[nodiscard]] int leader_travel_turns(const TurnState& state, const LeaderRules& rules, const LeaderVisit& visit,
                                      PlayerId player, int lid, int target);

// What leader `lid` brings along when `player` hires it now (#704), by the rule of the hire itself (0x99223). Reads
// only.
[[nodiscard]] LeaderGifts leader_gifts(const TurnState& state, const TurnRules& rules, PlayerId player, int lid);

// The leader waiting for the player's answer (player +0x5A1), or nullopt.
[[nodiscard]] std::optional<int> pending_leader_offer(const TurnState& state, PlayerId player);

// Why a step cannot be done; `message` in own words with the values involved.
enum class LeaderRefusal : std::uint8_t { none, bad_leader, not_possible, cannot_afford, bad_ship, bad_star };
struct LeaderOrderResult {
    LeaderRefusal refusal = LeaderRefusal::none;
    std::string message{};
    std::int32_t bc = 0;  // BC paid, or BC missing with cannot_afford
    [[nodiscard]] bool ok() const noexcept { return refusal == LeaderRefusal::none; }
};

// Runs the steps on `state`; with `leave` also what leaving the screen does (pooled leaders become idle, the empire is
// recalculated). Stops at the first impossible step: then `state` is half done and the caller drops it.
[[nodiscard]] LeaderOrderResult run_leader_steps(TurnState& state, const TurnRules& rules, PlayerId player,
                                                 const std::vector<LeaderStep>& steps, bool leave);
[[nodiscard]] LeaderOrderResult answer_leader_offer(TurnState& state, const TurnRules& rules, PlayerId player,
                                                    bool accept);

}  // namespace openmoo2::sim
