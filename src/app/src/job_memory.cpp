// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "job_memory.hpp"

#include <utility>

#include "openmoo2/core/log.hpp"

namespace openmoo2::app {

sim::JobMemory jobs_remembered(const Session& session, const sim::TurnState& state, const sim::TurnRules& rules) {
    if (rules.small.fix_job_memory) {
        return {};
    }
    if (session.save && session.remembered_jobs.of == session.save) {
        return session.remembered_jobs.memory;
    }
    // A loaded game: the original calculates every colony then.
    sim::EconomyState economy;
    economy.colonies = state.colonies;
    economy.planets = state.planets;
    economy.stars = state.stars;
    economy.leaders = state.leaders;
    economy.players = state.players;
    economy.events = state.events;
    economy.ships = state.ships;
    economy.num_colonies = state.num_colonies;
    economy.num_players = state.num_players;
    economy.num_ships = state.num_ships;
    economy.difficulty = state.difficulty;
    const sim::JobMemory memory = sim::memory_after_all_colonies(economy, rules.economy);
    OPENMOO2_LOG_DEBUG("app", "job memory starts as after a load: colony {}", memory.sets[1].colony);
    return memory;
}

void remember_jobs(Session& session, std::shared_ptr<const save::SaveFile> of, const sim::JobMemory& memory) {
    OPENMOO2_LOG_TRACE("app", "job memory kept: on {}, colony {}", memory.on, memory.sets[1].colony);
    session.remembered_jobs = {.of = std::move(of), .memory = memory};
}

void keep_jobs(Session& session, const std::shared_ptr<const save::SaveFile>& before) {
    if (before && session.remembered_jobs.of == before) {
        session.remembered_jobs.of = session.save;
    }
}

}  // namespace openmoo2::app
