// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// From a parsed save to the diplomacy screen view (docs/re/diplomacy-screen.md): the viewer's list of empires (met ones
// in empire order, then eliminated ones; at most seven) with the facts of their panels, and the viewer's spy values.
// Only reads.
#include <optional>
#include <string_view>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/save/colony_state.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/planets_list.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/sim/audience_view.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/diplomacy_rules.hpp"
#include "openmoo2/sim/economy_rules.hpp"
#include "openmoo2/sim/espionage_rules.hpp"
#include "openmoo2/sim/races_screen_view.hpp"
#include "openmoo2/sim/report_view.hpp"
#include "openmoo2/sim/research_rules.hpp"

namespace openmoo2::save {

// Player record fields the screen reads (docs/re/diplomacy.md section 1, docs/re/formats/save.md).
inline constexpr std::size_t kPlayerEliminatedOffset = 0x24;
inline constexpr std::size_t kPlayerLeaderNameOffset = 0x01;
inline constexpr std::size_t kPlayerContactOffset = 0x584;       // + other: met
inline constexpr std::size_t kPlayerTradeBcOffset = 0x5A4;       // + 2 x other: s16
inline constexpr std::size_t kPlayerResearchRpOffset = 0x5C6;    // + 2 x other: s16
inline constexpr std::size_t kPlayerAttitudeOffset = 0x617;      // + other: s8
inline constexpr std::size_t kPlayerTradeFlagOffset = 0x62F;     // + other
inline constexpr std::size_t kPlayerResearchFlagOffset = 0x637;  // + other
inline constexpr std::size_t kPlayerTributeOffset = 0x63F;       // + 2 x other: s16
inline constexpr std::size_t kPlayerSpiesOffset = 0xE57;         // + other: count (low 6 bits) and mode (top 2 bits)
inline constexpr std::size_t kPlayerIgnoreMaskOffset = 0xE60;
inline constexpr std::size_t kPlayerCouncilVoteOffset =
    0xE72;  // s8: the empire this one votes for in the council, -1 nobody
inline constexpr std::size_t kPlayerRestrictedPickOffset = 0x8B2;  // race pick: the audience menu is the restricted one
inline constexpr std::size_t kPlayerPersonalityOffset = 0x27;      // 0..6: the first word of the title
inline constexpr std::size_t kPlayerObjectiveOffset = 0x28;        // 0..5: the second word of the title (100 = human)
inline constexpr std::size_t kLeaderNameFieldLength = 20;

// Fails like to_turn_state for a bad table count.
[[nodiscard]] Expected<sim::RacesView, SaveError> to_races_view(
    const SaveFile& save, sim::PlayerId viewer, const sim::EconomyRules& economy, const sim::ResearchRules& research,
    const sim::DiplomacyRules& diplomacy, const sim::EspionageRules& espionage, std::string_view name = "<save>");

// The audience with `other` (an empire index) of the viewer: which entries of the menu are usable, whether the empire
// talks at all, the greeting's kind and the names (docs/re/diplomacy-audience.md). Only reads.
[[nodiscard]] Expected<sim::AudienceView, SaveError> to_audience_view(const SaveFile& save, sim::PlayerId viewer,
                                                                      std::size_t other,
                                                                      const sim::DiplomacyRules& diplomacy,
                                                                      const sim::ResearchRules& research,
                                                                      std::string_view name = "<save>");

// What `command` would do to the save (on a copy: the save is not changed): the result with the answer, the reply and a
// counter-offer. The audience scene asks for it before it shows a counter-offer. Only reads.
[[nodiscard]] Expected<sim::CommandResult, SaveError> preview_command(const SaveFile& save, const sim::TurnRules& rules,
                                                                      const sim::Command& command,
                                                                      std::string_view name = "<save>");

// The colour number of a cross in the system picker's map: -1 white, 0..7 an empire colour, 9 the kind 6 picture. The
// original never names the owner of a brown star; `brown_too` does (fix.ui.star_and_planet_icons).
[[nodiscard]] std::int8_t picker_dot_colour(std::uint8_t star_kind, bool holder_shown, std::uint8_t holder_colour,
                                            bool brown_too = false) noexcept;

// Fills the system pickers of `view` (the stars the empire may hand over, the stars the player may hand over, the
// stars' names) and the demand 7 / gift 3 entries' flags; needs the rule tables for the supply range. Only reads the
// save. Returns the error when the save cannot be turned into a game state.
[[nodiscard]] std::optional<SaveError> add_system_offers(sim::AudienceView& view, const SaveFile& save,
                                                         const sim::TurnRules& rules, std::string_view name = "<save>",
                                                         const sim::ViewOptions& options = {});

// The race report of the empire `empire`: its portrait data, title words, its spies at the save's current player (the
// one who looks) and the races it is allied or at war with (docs/re/diplomacy-report.md). Only reads.
[[nodiscard]] Expected<sim::ReportView, SaveError> to_report_view(const SaveFile& save, std::size_t empire,
                                                                  std::string_view name = "<save>");

}  // namespace openmoo2::save
