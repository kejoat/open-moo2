// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "job_memory.hpp"

#include <charconv>
#include <cstdint>
#include <format>
#include <utility>

#include "openmoo2/app/rules_of_game.hpp"
#include "openmoo2/core/log.hpp"

namespace openmoo2::app {
namespace {

// The next number of `text`, taken off it; nothing when there is none from `low` to `high`.
std::optional<int> take_number(std::string_view& text, int low, int high) {
    int value = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (error != std::errc{} || value < low || value > high) {
        return std::nullopt;
    }
    text.remove_prefix(static_cast<std::size_t>(end - text.data()));
    if (text.starts_with(' ') && text.size() > 1) {
        text.remove_prefix(1);
    } else if (!text.empty()) {
        return std::nullopt;
    }
    return value;
}

}  // namespace

bool own_jobs(const Session& session) {
    return session.save && session.remembered_jobs.of == session.save;
}

std::string jobs_text(const sim::JobMemory& memory) {
    std::string out = memory.on ? "1" : "0";
    for (const sim::JobMemory::Set& set : memory.sets) {
        unsigned known = 0;
        std::string values;
        for (std::size_t kind = 0; kind < set.value.size(); ++kind) {
            if (const auto value = set.value.at(kind)) {
                known |= 1U << kind;
                values += std::format(" {}", int{*value});
            }
        }
        out += std::format(" {} {} {}{}", set.colony, set.empire, known, values);
    }
    return out;
}

std::optional<sim::JobMemory> jobs_from_text(std::string_view text) {
    constexpr int kMostColonies = 10'000, kLowest = -128, kHighest = 127, kEmpires = 255, kAllKinds = 0xFFFF;
    sim::JobMemory out;
    const auto on = take_number(text, 0, 1);
    if (!on) {
        return std::nullopt;
    }
    out.on = *on != 0;
    for (sim::JobMemory::Set& set : out.sets) {
        const auto colony = take_number(text, -1, kMostColonies);
        const auto empire = colony ? take_number(text, kLowest, kEmpires) : std::nullopt;
        const auto known = empire ? take_number(text, 0, kAllKinds) : std::nullopt;
        if (!known) {
            return std::nullopt;
        }
        set.colony = *colony;
        set.empire = *empire;
        for (std::size_t kind = 0; kind < set.value.size(); ++kind) {
            if ((static_cast<unsigned>(*known) >> kind & 1U) == 0) {
                continue;
            }
            const auto value = take_number(text, kLowest, kHighest);
            if (!value) {
                return std::nullopt;
            }
            set.value.at(kind) = static_cast<std::int8_t>(*value);
        }
    }
    return text.empty() ? std::optional{out} : std::nullopt;
}

sim::JobMemory jobs_of_game(const Session& session, sim::JobMemory memory) {
    // The rating of a Remake game begun before never used it (#975); a new one goes the original's way (#1813).
    memory.in_rating = original_ways(session);
    return memory;
}

sim::JobMemory jobs_remembered(const Session& session, const sim::TurnState& state, const sim::TurnRules& rules) {
    if (rules.small.fix_job_memory) {
        return {};
    }
    if (own_jobs(session)) {
        return jobs_of_game(session, session.remembered_jobs.memory);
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
    return jobs_of_game(session, memory);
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
