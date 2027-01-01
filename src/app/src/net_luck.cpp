// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A new state for the random numbers of a network game (net_luck.hpp).
#include "net_luck.hpp"

#include <cstdint>
#include <exception>
#include <memory>
#include <utility>

#include "job_memory.hpp"
#include "new_game_draws.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/save/save.hpp"

namespace openmoo2::app {

void take_fresh_luck(Session& session, std::string_view when) {
    if (!session.net_game || !session.guests || !session.save || !session.program_is_remake()) {
        return;
    }
    std::uint32_t fresh = session.save->header.rng_seed;
    try {
        fresh = session.net_luck ? session.net_luck(fresh) : system_number();
    } catch (const std::exception& e) {
        OPENMOO2_LOG_ERROR("app", "no random number from the operating system {}: {}", when, e.what());
        return;  // the game goes on with the state it has
    }
    if (fresh == session.save->header.rng_seed) {
        return;
    }
    const auto before = session.save;
    auto next = std::make_shared<save::SaveFile>(*before);
    next->header.rng_seed = fresh;
    session.save = std::move(next);
    keep_jobs(session, before);  // the same game
    ++session.revision;
    session.replay.catch_up(session);
    OPENMOO2_LOG_DEBUG("app", "fresh luck {}", when);
}

}  // namespace openmoo2::app
