// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Where the draws of a new game come from (#2595). A game at one computer has a seed, and the original's generator
// makes all of it from that one number. In a game for people at several computers nobody may learn more from his own
// stars than they show, so every draw of its set-up gets a number of its own from the operating system.
#include <cstdint>
#include <functional>
#include <memory>

#include "openmoo2/app/app.hpp"
#include "openmoo2/sim/rng.hpp"

namespace openmoo2::app {

// 32 bits from the operating system. Throws std::exception when it has none.
[[nodiscard]] std::uint32_t system_number();

// A source that asks `number` for every draw. When that throws, it goes on by steps of the generator, so that whoever
// draws comes to an end, and says so in failed(): what was made with it must not be played.
class NumberedDraws final : public sim::DrawSource {
public:
    explicit NumberedDraws(std::function<std::uint32_t()> number = system_number);
    [[nodiscard]] std::uint32_t next() noexcept override;
    [[nodiscard]] bool failed() const noexcept override { return failed_; }

private:
    std::function<std::uint32_t()> number_;
    std::uint32_t last_ = 0;
    bool failed_ = false;
};

// The source of the draws of the game that is made now. Null = it has a seed: every game at one computer and all of
// Classic. In a network game --seed counts only without a window, for tests.
[[nodiscard]] std::shared_ptr<sim::DrawSource> draws_of_new_game(const Options& options, const Session& session);

}  // namespace openmoo2::app
