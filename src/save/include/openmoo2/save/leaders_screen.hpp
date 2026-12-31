// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// From a parsed save to the leaders screen view (docs/re/leaders-screen.md): the viewer's first four ship officers and
// first four colony leaders (hired or offered, record order) with the facts of their panels, the stars of the small
// star map and the star line of the colony page. Only reads.
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/sim/economy.hpp"
#include "openmoo2/sim/leader_orders.hpp"
#include "openmoo2/sim/leader_rules.hpp"
#include "openmoo2/sim/leaders_screen_view.hpp"
#include "openmoo2/sim/player_view.hpp"

namespace openmoo2::save {

inline constexpr std::size_t kLeaderNameLength = 15;       // record +0: the name text
inline constexpr std::size_t kPlayerCapitalOffset = 0x29;  // player: planet number of the capital (s16)
inline constexpr std::size_t kStarLeaderOffset = 0x42;  // star: + empire = the empire's colony leader record, 0xFF none

// A hero who waits at a star and whom nobody has found yet names no empire in a played game (docs/re/leaders.md 7). A
// prepared save may name one: the original lists him there (Classic), the Remake does not, he gives away what waits at
// that star (#595).
enum class WaitingHeroes : std::uint8_t { listed, hidden };

// `shown_star`: a star whose system the view holds too, with or without a colony of the viewer.
// Fails like to_economy_state for a bad table count and like read_galaxy_block for a damaged galaxy block.
[[nodiscard]] Expected<sim::LeadersView, SaveError> to_leaders_view(
    const SaveFile& save, sim::PlayerId viewer, const sim::EconomyRules& economy, const sim::LeaderRules& leaders,
    std::string_view name, std::int16_t shown_star, WaitingHeroes waiting, const sim::ViewOptions& options);

// The same view after `steps` of a visit that began at `opened` (what the original shows while the screen is open: a
// leader sent to the pool counts as unassigned until the player leaves), with the travel turns of every leader. Fails
// with the rule's message when a step is not possible. `opened` is not changed.
[[nodiscard]] Expected<sim::LeadersView, SaveError> to_leaders_view_after(
    const SaveFile& opened, sim::PlayerId viewer, const sim::TurnRules& rules,
    const std::vector<sim::LeaderStep>& steps, std::string_view name, std::int16_t shown_star, WaitingHeroes waiting,
    const sim::ViewOptions& options);

// The original puts the titles of its language's leader file into every game it loads (0x7AB13): each title of `pool`
// (records of the leader file) replaces the save's, up to and with its end mark. Returns how many titles were other
// ones.
std::size_t set_leader_titles(SaveFile& save, std::span<const std::array<std::uint8_t, 59>> pool);

// The leader that waits for the viewer's answer after a turn (player +0x5A1); an empty optional without one.
[[nodiscard]] Expected<std::optional<sim::LeaderOfferView>, SaveError> to_leader_offer_view(
    const SaveFile& save, sim::PlayerId viewer, const sim::EconomyRules& economy, const sim::LeaderRules& leaders,
    std::string_view name = "<save>");

// What a leader brings along when the viewer hires it now (#704, sim::leader_gifts).
[[nodiscard]] Expected<sim::LeaderGifts, SaveError> to_leader_gifts(const SaveFile& save, sim::PlayerId viewer,
                                                                    int leader, const sim::TurnRules& rules,
                                                                    std::string_view name = "<save>");

// The same panel as a notice, also for a campaign preview. The player and leader must exist.
[[nodiscard]] sim::LeaderOfferView offer_view(sim::EconomyState& state, const sim::EconomyRules& economy,
                                               const sim::LeaderRules& leaders, int player, int leader);

// The panel of one leader of the viewer for the notice of a new level, a leader who joins or one who goes (the offer's
// fields: row, kind, gifts; the treasury is the viewer's).
[[nodiscard]] Expected<sim::LeaderOfferView, SaveError> to_leader_notice_view(const SaveFile& save,
                                                                              sim::PlayerId viewer, int leader,
                                                                              const sim::EconomyRules& economy,
                                                                              const sim::LeaderRules& leaders,
                                                                              std::string_view name = "<save>");

}  // namespace openmoo2::save
