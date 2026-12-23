// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A save's players, generator and game settings as sim::ResearchState.
#include "openmoo2/save/research_state.hpp"

#include "openmoo2/save/economy_state.hpp"

namespace openmoo2::save {

Expected<sim::ResearchState, SaveError> to_research_state(const SaveFile& save, std::string_view name) {
    auto eco = to_economy_state(save, name);  // validates the file
    if (!eco) {
        return Unexpected{eco.error()};
    }
    const auto& raw = save.header.raw;
    sim::ResearchState s;
    s.players = eco->players;
    s.num_players = eco->num_players;
    s.rng = eco->rng;
    s.options.invader_attacks = raw[kInvadersOffset];
    s.options.difficulty = eco->difficulty;
    s.options.tactical_combat_off = raw[kTacticalOffOffset];
    s.options.civilization_level = raw[kCivilizationOffset];
    s.options.stardate_x10 = static_cast<std::int64_t>(raw[kStardateOffset]) |
                             (static_cast<std::int64_t>(raw[kStardateOffset + 1]) << 8) |
                             (static_cast<std::int64_t>(raw[kStardateOffset + 2]) << 16) |
                             (static_cast<std::int64_t>(raw[kStardateOffset + 3]) << 24);
    return s;
}

}  // namespace openmoo2::save
