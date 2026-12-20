// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// From a parsed save to the state of the turn loop (docs/re/turn-sequence.md, issue #141): the seven record tables,
// the counts, the stardate, the options and the generator state of the save, plus the globals the ports read from the
// tail of the file (event options, council session, game mode). Only reads.
#include <optional>
#include <string_view>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/sim/turn.hpp"

namespace openmoo2::save {

inline constexpr std::size_t kGameModeOffset = 0x2D;        // u8: 0 one human, 1 several at one computer, 2, 3 network
inline constexpr std::size_t kEventOptionOffset = 0x3233C;  // u8: random events option
inline constexpr std::size_t kInvaderOptionOffset = 0x3240D;   // u8: race 13 attacks option (tail copy)
inline constexpr std::size_t kCouncilSessionOffset = 0x32840;  // u16: session, also the diplomacy mode global
inline constexpr std::size_t kCouncilNextOffset = 0x32842;     // s16: turn of the next council
inline constexpr std::size_t kLastEventOffset = 0x3284A;       // u32: stardate x 10 of the last random event
inline constexpr std::size_t kEventDelayOffset = 0x3284E;      // u16: evaluations since the last event (counts up to 5)
inline constexpr std::size_t kInvaderStateOffset =
    0x32850;  // 0x42 bytes: counter, two resource pools (s16 each), then the fields below
inline constexpr std::size_t kInvaderDefenseOffset = 0x32856;     // s16 x 9: ships of the home defence by size
inline constexpr std::size_t kInvaderBuiltOffset = 0x32868;       // s16 x 9: ships built for attacks
inline constexpr std::size_t kInvaderDeployedOffset = 0x3287A;    // s16 x 9: of these, sent out
inline constexpr std::size_t kInvaderStoppedOffset = 0x3288C;     // u8: not 0 = no more attacks
inline constexpr std::size_t kInvaderLastAttackOffset = 0x3288D;  // u32: stardate x 10 of the last wave
inline constexpr std::size_t kHistoryIndexOffset =
    0x31C06;  // u16: next history write position = turn number (wraps at 350)
inline constexpr std::size_t kHistoryScaleOffset =
    0x31C08;  // u16 x 4: graph scales (population, buildings, ships, tech)
inline constexpr std::size_t kSpyReportCountOffset = 0x31C10;  // u16, then 50 records of 19 bytes
inline constexpr std::size_t kSpyReportsOffset = 0x31C12;
inline constexpr std::size_t kReportsDoneOffset = 0x31FC8;   // u8 bit mask per empire: the report probe found nothing
inline constexpr std::size_t kColoniseDoneOffset = 0x31FD1;  // u8 x 9: one bit per star, no colonise question left
inline constexpr std::size_t kColoniseDoneBytes = 9;
inline constexpr std::size_t kInterestingOffset = 0x31FC9;  // u8 x 8: per empire "something happened" flags
inline constexpr std::size_t kStardateHighOffset = 0x2B;    // u16 of the header: high half of the stardate x 10
inline constexpr std::size_t kGalaxySizeOffset = 0x104;     // u8 of the header: 0 small .. 4 huge

// Fails like to_economy_state (too short, count or difficulty out of range); the message names file, offset, value.
// The generator state of the save is the start of the turn; the stardate of the last random event and the evaluation
// counter come from the save's tail.
[[nodiscard]] Expected<sim::TurnState, SaveError> to_turn_state(const SaveFile& save, std::string_view name = "<save>");

// The reverse of to_turn_state() (issue #174): writes the seven record tables, the counts, the generator state (as
// apply_economy_state), the stardate (header u32 at 0x29) and the tail globals the turn changes (last event stamp,
// event delay, council session, winner and next council turn) of `after` into `save`. Only what differs from the state
// read from the same save is written, so an unchanged state changes nothing (round trip: byte-identical file). Not
// written: effects, notes and the port shells' runtime tables (AI data, nebulae), which are not in a save. Fails like
// apply_economy_state (count_out_of_range) or when the stardate does not fit 32 bits; on an error `save` is unchanged.
[[nodiscard]] std::optional<SaveError> apply_turn_state(SaveFile& save, const sim::TurnState& after,
                                                        std::string_view name = "<save>");

}  // namespace openmoo2::save
