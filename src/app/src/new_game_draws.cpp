// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Where the draws of a new game come from (new_game_draws.hpp).
#include "new_game_draws.hpp"

#include <exception>
#include <random>
#include <utility>

#include "openmoo2/core/log.hpp"

namespace openmoo2::app {

std::uint32_t system_number() {
    thread_local std::random_device source;  // as random_luck(): the operating system's on every platform
    return source();
}

NumberedDraws::NumberedDraws(std::function<std::uint32_t()> number) : number_(std::move(number)) {}

std::uint32_t NumberedDraws::next() noexcept {
    if (!failed_) {
        try {
            last_ = number_();
            return last_;
        } catch (const std::exception& e) {
            failed_ = true;
            OPENMOO2_LOG_ERROR("app", "new game: no random number from the operating system: {}", e.what());
        }
    }
    last_ = sim::rng_step(last_);
    return last_;
}

std::shared_ptr<sim::DrawSource> draws_of_new_game(const Options& options, const Session& session) {
    if (!session.net_game || !session.program_is_remake() || options.seed) {
        return nullptr;
    }
    return session.net_draws ? session.net_draws : std::make_shared<NumberedDraws>();
}

}  // namespace openmoo2::app
