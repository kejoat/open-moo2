// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What the original shows after a turn on top of the galaxy map (docs/re/turn-reports.md section 1, issue #257): the
// part of its probe that depends on the game's state. Each function names the window that comes next or nothing and
// changes nothing; reading a window is a command (`ReadReport`), because the original changes the game with it.
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/research_rules.hpp"
#include "openmoo2/sim/turn.hpp"

namespace openmoo2::sim {

// A finished research field: the scene of the empire's scientist shows its applications, then the next field is chosen.
// With ResearchRules::repeat_each_tech an ordinary field gives one application at a time: only the new one is named.
struct Breakthrough {
    std::uint8_t field = 0;
    std::vector<std::uint16_t> apps{};  // the applications of the field the empire has now; empty = no scene
    bool one_by_one = false;            // `apps` is the one new application; the field may still be open
    friend bool operator==(const Breakthrough&, const Breakthrough&) = default;
};
// Set while the breakthrough of `player` was not shown yet (player byte +0x30).
[[nodiscard]] std::optional<Breakthrough> next_breakthrough(const TurnState& state, const ResearchRules& rules,
                                                            PlayerId player);

// The report of a star where ships of the empire arrived first, with what they found there.
struct ArrivalReport {
    std::uint8_t star = 0;
    // The picture and text in the box over the system display, 0 = none: 4 and 5, 6, 10, 11 = the star's own special,
    // 2, 3, 7, 8 = what the first visitor took (markers 50..89 of star byte +0x28). 8 is an officer who joins.
    std::uint8_t special = 0;
    std::int16_t leader = -1;  // special 8: the leader who waits there; reading the report hires or frees him
    friend bool operator==(const ArrivalReport&, const ArrivalReport&) = default;
};
// `leaders_only`: the next one that tells of a leader who waits at the star.
[[nodiscard]] std::optional<ArrivalReport> next_arrival_report(const TurnState& state, PlayerId player,
                                                               bool leaders_only = false);
// What the choice of a planet at `star` tells instead of that report (0xC8D56), nothing when no ship arrived there: the
// original takes the arrival mark away as that window opens, so no report of the star follows (#1753).
[[nodiscard]] std::optional<ArrivalReport> arrival_at(const TurnState& state, PlayerId player, int star);

// The ambassador of another empire has something to say (player byte +0x657 + viewer of that empire): the number of
// the message in the diplomacy texts. A statement is marked as read (`ReadReport`), a message that asks something
// (`is_proposal_message`) is answered (`AnswerEmpire`).
struct EmpireMessage {
    std::uint8_t empire = 0;
    std::uint8_t message = 0;
    friend bool operator==(const EmpireMessage&, const EmpireMessage&) = default;
};
[[nodiscard]] std::optional<EmpireMessage> next_empire_message(const TurnState& state, PlayerId player);
// True for the messages that end with a question to the player (the original's scene then has a menu).
[[nodiscard]] bool is_proposal_message(int message) noexcept;
// Looks at every waiting message once more, since a request can be older than what it is about: one that no longer fits
// (a pact with an enemy, help in a war that is over) is taken back (fix.diplomacy.outdated_requests), and nobody is
// asked for or promised what the giver does not have by now (fix.diplomacy.only_own_goods). Nothing without the two.
void settle_requests(TurnState& state, const TurnRules& rules);
// Takes every waiting request back: after a refused ruling of the council nothing asked before it counts.
void drop_requests(TurnState& state);

// What the audience scene draws from the game's generator when it opens, before anything else happens (recorded in the
// original, docs/re/turn-reports.md section 1): one of three tunes for an empire without a theme of its own, then the
// text twice; the second wording is the one on the screen. With 0 wordings nothing is drawn.
struct MessageDraws {
    std::uint8_t tune = 0;     // 0..2
    std::uint8_t wording = 0;  // 0..wordings - 1
    friend bool operator==(const MessageDraws&, const MessageDraws&) = default;
};
MessageDraws draw_message_scene(Rng& rng, std::uint8_t wordings) noexcept;

// The technologies (best first) an empire that wants to exchange (message 0x65) lets the player choose from.
[[nodiscard]] std::vector<std::uint16_t> empire_request_techs(TurnState& state, const DiplomacyRules& diplomacy,
                                                              const ResearchRules& research, PlayerId player,
                                                              int empire);

// The leader of the empire who reached a new level (leader byte +0x38), lowest number first.
[[nodiscard]] std::optional<std::uint8_t> next_leader_level(const TurnState& state, PlayerId player);

// What a spy did: a technology stolen or a building destroyed, told to the empire he works for (`own`) and to the
// victim. The first record of `TurnState::spy_reports` that the empire has not seen.
struct SpyDeed {
    std::uint8_t record = 0;
    bool own = false;
    bool sabotage = false;
    std::uint8_t other = 0;    // own: the victim; else the empire that is told to have done it (it may be framed)
    std::int8_t framed = -1;   // own only: the empire that is blamed
    std::uint16_t tech = 0;    // theft
    std::uint16_t planet = 0;  // sabotage
    std::uint8_t building = 0;
    friend bool operator==(const SpyDeed&, const SpyDeed&) = default;
};
[[nodiscard]] std::optional<SpyDeed> next_spy_deed(const TurnState& state, PlayerId player);

// The colony with conquered people nobody has decided about (colony +0x12F = 4); its screen opens and asks.
[[nodiscard]] std::optional<std::uint16_t> next_conquered_colony(const TurnState& state, PlayerId player);

// The colony with an empty build queue whose screen opens next (highest number first).
[[nodiscard]] std::optional<std::uint16_t> next_idle_colony(const TurnState& state, PlayerId player);

// True while one of the windows above waits for `player` (whatever `reports_done` says).
[[nodiscard]] bool turn_window_waits(const TurnState& state, PlayerId player);

// Reads everything that waits for `player` without a screen, as a player who clicks every window away: the headless
// paths and the comparisons with saves the original wrote on the map.
void read_turn_windows(TurnState& state, const TurnRules& rules, PlayerId player);

}  // namespace openmoo2::sim
