// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// From a parsed save to the colonies list view (docs/re/colonies-list.md): the viewer's colonies with their rows, scan
// values, queue head and the empire readout. Only reads.
#include <cstdint>
#include <optional>
#include <string_view>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/sim/colonies_list_view.hpp"
#include "openmoo2/sim/colonist_transport.hpp"
#include "openmoo2/sim/economy.hpp"
#include "openmoo2/sim/player_view.hpp"

namespace openmoo2::save {

// Offsets inside the player record that the readout reads.
inline constexpr std::size_t kPlayerReserveOffset = 0x32;  // s32
inline constexpr std::size_t kPlayerFreightersOffset = 0x38;
inline constexpr std::size_t kPlayerResearchOffset = 0xAC;
inline constexpr std::size_t kPlayerPopulationOffset = 0xA6;
inline constexpr std::size_t kPlayerFoodOffset = 0xB0;
inline constexpr std::size_t kPlayerIncomeOffset = 0xB2;
inline constexpr std::size_t kPlayerDesignNamesOffset = 0x326;  // design records of 99 bytes, the name first

// The roman numeral the list shows after the star name: the planet's place among the star's planets (1-based), "I" to
// "V"; a larger place (not possible with 5 orbit slots) is written as a plain number.
[[nodiscard]] std::string roman_planet_number(std::size_t place);

// Fails like to_colony_view for a damaged colony of the viewer (named record, offset and value) and like
// to_economy_state for a bad table count.
[[nodiscard]] Expected<sim::ColoniesListView, SaveError> to_colonies_list_view(const SaveFile& save,
                                                                               sim::PlayerId viewer,
                                                                               const sim::EconomyRules& rules,
                                                                               std::string_view name,
                                                                               const sim::ViewOptions& options);

// The game while the colonist `pop` of `colony` and its identical ones are in the player's hand (sim::lift_colonists):
// the list shows this copy; the game itself stays as it is until they are put down.
[[nodiscard]] Expected<SaveFile, SaveError> with_colonists_lifted(const SaveFile& save, const sim::TurnRules& rules,
                                                                  sim::PlayerId viewer, std::uint16_t colony,
                                                                  std::uint8_t pop, std::string_view name = "<save>");

// The build screen of the colony is opened: its sums and its empire's are calculated anew (sim::calculate_colony), with
// the job values the game remembers and keeps in `memory` (none: without).
[[nodiscard]] Expected<SaveFile, SaveError> with_colony_calculated(const SaveFile& save, const sim::TurnRules& rules,
                                                                   sim::PlayerId viewer, std::uint16_t colony,
                                                                   std::string_view name = "<save>",
                                                                   sim::JobMemory* memory = nullptr);

// The player leaves the list with these colonists in hand: they work again, but the colony and its empire keep the sums
// without them, as the original leaves them until the next calculation (docs/re/colonies-list.md "Moving colonists").
[[nodiscard]] Expected<SaveFile, SaveError> with_colonists_put_back(const SaveFile& save, const sim::TurnRules& rules,
                                                                    sim::PlayerId viewer, std::uint16_t colony,
                                                                    std::uint8_t pop, std::string_view name = "<save>");

// sim::plan_send_colonists for a save.
[[nodiscard]] Expected<sim::SettlePlan, SaveError> plan_send_colonists(const SaveFile& save,
                                                                       const sim::TurnRules& rules,
                                                                       sim::PlayerId viewer,
                                                                       const sim::SendColonists& order,
                                                                       std::string_view name = "<save>");

// Which colonists of a colony are still in hand after some of them left or changed: the first one from `pop` on that is
// like the colonist word `like`; nullopt = none is left.
[[nodiscard]] std::optional<std::uint8_t> same_colonist_from(const SaveFile& save, std::uint16_t colony,
                                                             std::uint8_t pop, std::uint32_t like) noexcept;

// The colonists in hand are one and all that are like him behind him in the list: how many that are from `pop` on, and
// where the first one stands when the order of the list has changed (a sale mixes it, #1473): the last `count` that are
// like `like`, or all of them when there are fewer now; nullopt = none.
[[nodiscard]] std::size_t colonists_like(const SaveFile& save, std::uint16_t colony, std::uint8_t pop,
                                         std::uint32_t like) noexcept;
[[nodiscard]] std::optional<std::uint8_t> last_colonists_like(const SaveFile& save, std::uint16_t colony,
                                                              std::uint32_t like, std::size_t count) noexcept;

}  // namespace openmoo2::save
