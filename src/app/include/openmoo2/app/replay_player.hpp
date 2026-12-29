// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Plays a recorded game (#300, docs/design/replay.md) in a session of its own: the running game is not touched, and
// nothing is written into a save. Every order and every turn end is checked against what was recorded.
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "openmoo2/app/app.hpp"

namespace openmoo2::app {

class ReplayPlayer {
public:
    // A player at the start of the recording; the error is a sentence for the player of the game.
    [[nodiscard]] static Expected<std::unique_ptr<ReplayPlayer>, std::string> open(const Session& running);
    // The same with a recording that is not the running game's.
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
    // Shows the start of turn `turn` (0 .. turns() - 1), playing again from the nearest kept game. After a stop, ahead
    // means: from the place where another program went on with the game (goes_on_at).
    bool go_to(std::size_t turn);
    // The same in slices, so that a window answers while a long way is played: aim() once, then play_on() until it
    // says false. The way is done, or it stopped (problem()).
    void aim(std::size_t turn);
    [[nodiscard]] std::size_t target() const noexcept { return target_; }
    bool play_on();

    // What the player should know before he watches: turns that were left out, or that may come out differently because
    // another version calculated them (#1102). Empty = nothing.
    [[nodiscard]] const std::string& notice() const noexcept { return notice_; }
    // After a stop: the turn in which another program went on with the game, from where it can be watched again. It can
    // be the turn of the stop itself.
    [[nodiscard]] std::optional<std::size_t> goes_on_at() const;
    // Where the replay differs from the recording, a sentence for the player; empty = nothing differs.
    [[nodiscard]] const std::string& problem() const noexcept { return problem_; }

private:
    // A game kept on the way, to jump back to.
    struct Kept {
        std::size_t entry = 0;
        ReplayBytes image{};
        std::optional<sim::InvaderPrices> prices{};
        std::optional<sim::JobMemory> jobs{};  // the job values of then; nothing: those of a load
        std::vector<std::string> hidden{};     // what the orders before it hide (ReplayEntry::Kind::hidden)
    };
    // Why this program cannot calculate what a part holds.
    enum class Foreign : std::uint8_t { no, rules, version, language };
    // One program's part of the recording.
    struct Part {
        std::size_t entry = 0;    // its first entry, behind the one that names the program
        std::size_t turn = 0;     // the turn it begins in
        bool begins_turn = true;  // no order of that turn stands before it
        bool has_start = false;   // the whole game stands in its entry (the first part: in the head)
        std::uint32_t stardate = 0;
        ReplayProgram by{};
        std::uint32_t language = 0;  // of the game data
        Foreign foreign = Foreign::no;
        std::vector<std::string> options{};  // the rules it was played with (#1094)
        ReplayTables tables{};               // and the tables of the game in it (#1789)
    };

    ReplayPlayer() = default;
    // Puts an image into the shadow session; fail() notes a difference.
    // `hidden`: what the orders of its turn hide by then.
    [[nodiscard]] bool load(const ReplayBytes& image, const ReplayTables& tables, std::vector<std::string> hidden = {});
    [[nodiscard]] bool take(const Kept& kept);
    [[nodiscard]] bool play(const ReplayEntry& entry);
    bool fail(const ReplayEntry& entry, std::uint32_t got, const Sha256Digest& expected);
    bool stop(std::string sentence);
    [[nodiscard]] static Foreign foreign(const ReplayProgram& by, std::string_view rules_hash, std::uint32_t language,
                                         const Session& own);
    void find_parts();
    [[nodiscard]] const Part& part_of(std::size_t entry) const;
    [[nodiscard]] const Part* next_start() const;
    [[nodiscard]] std::optional<Kept> start_of(const Part& part) const;
    [[nodiscard]] std::string where(std::uint32_t stardate) const;

    Session shadow_{};
    ReplayRecord record_{};
    // What the orders of the running game's turn hide from the others (#1617). Meant for a recording that a program
    // from before #1993 began in the middle of that turn: it does not say it itself (#1950). They stand behind the
    // notes of every recording, and of two about one thing the first counts.
    std::vector<std::string> before_orders_{};
    std::vector<std::size_t> turn_ends_{};  // the entries that end a turn
    std::vector<Part> parts_{};             // at least one
    std::map<std::size_t, Kept> kept_{};    // by turn: the game as the turn began
    std::map<std::size_t, Kept> used_{};    // by turn: the starts of parts that were gone on from in the middle of it
    std::size_t next_ = 0;
    std::size_t turn_ = 0;
    std::size_t target_ = 0;
    std::string problem_{};
    std::string notice_{};
};

}  // namespace openmoo2::app
