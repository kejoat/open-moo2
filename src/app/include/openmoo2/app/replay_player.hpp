// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Plays a recorded game again (#300, docs/design/replay.md) in a session of its own, which has no save folder and no
// comforts: nothing it does reaches the player's saves or the running game.
#include <cstddef>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "openmoo2/app/app.hpp"
#include "openmoo2/app/replay_record.hpp"

namespace openmoo2::app {

// Plays a recorded game again in a session of its own (#300).
class ReplayPlayer {
public:
    // Of the running game. The error is a sentence for the player, in the session's language.
    [[nodiscard]] static Expected<std::unique_ptr<ReplayPlayer>, std::string> open(const Session& running);
    // As open(), for a record that is already in hand (`running` gives the data, the rules and the language).
    [[nodiscard]] static Expected<std::unique_ptr<ReplayPlayer>, std::string> open(const Session& running,
                                                                                   ReplayRecord record);

    [[nodiscard]] Session& session() noexcept { return shadow_; }
    [[nodiscard]] const ReplayRecord& record() const noexcept { return record_; }

    // The turns that can be shown: the one the recording starts in and one after every recorded turn end.
    [[nodiscard]] std::size_t turns() const noexcept { return turn_ends_.size() + 1; }
    [[nodiscard]] std::size_t turn() const noexcept { return turn_; }
    [[nodiscard]] bool at_end() const noexcept { return next_ >= record_.entries.size(); }
    // The recording saw the end of the game: the whole map may be shown.
    [[nodiscard]] bool game_over() const noexcept;

    // Plays the next entry. False when there is none or the replay does not fit (problem()).
    bool step();
    // Plays up to and including the next turn end (or to the end of the recording).
    bool next_turn();
    // Shows the start of turn `turn` (0 .. turns() - 1), playing again from the nearest kept game.
    bool go_to(std::size_t turn);
    // Where the replay differs from the recording, a sentence for the player; empty = nothing differs.
    [[nodiscard]] const std::string& problem() const noexcept { return problem_; }

private:
    // A game kept on the way, to jump back to.
    struct Kept {
        std::size_t entry = 0;
        ReplayBytes image{};
        std::optional<sim::InvaderPrices> prices{};
        std::optional<sim::JobMemory> jobs{};  // what the turn left (#1028); nothing = as after a load
    };

    ReplayPlayer() = default;
    // Puts an image into the shadow session; fail() notes a difference.
    [[nodiscard]] bool load(const ReplayBytes& image);
    bool fail(const ReplayEntry& entry, std::uint32_t got);

    Session shadow_{};
    ReplayRecord record_{};
    std::vector<std::size_t> turn_ends_{};  // the entries that end a turn
    std::map<std::size_t, Kept> kept_{};    // by turn
    std::size_t next_ = 0;
    std::size_t turn_ = 0;
    std::string problem_{};
    std::string other_build_{};  // a sentence when another build of this version recorded the game
};

}  // namespace openmoo2::app
