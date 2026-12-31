// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A turn that stands in the middle, in a battle or at a question, as a save keeps it (#439, docs/design/battle-save.md,
// section TURN of the Remake's save). The save holds the game before the turn and, here, everything the player has
// answered and ordered since; loading plays the turn again up to that place, which gives the same bytes, and goes on.
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/core/game_options.hpp"
#include "openmoo2/sim/economy.hpp"
#include "openmoo2/sim/invaders.hpp"
#include "openmoo2/sim/tactical_moves.hpp"

namespace openmoo2::app {

struct Session;

// One thing the turn has asked for so far.
struct TurnStep {
    enum class Kind : std::uint8_t {
        answer,  // a question (BattleQuestion::Kind in `question`) and its answer
        drop,    // the player lets the next bomb fall, in a bombing that is still open
        battle,  // a tactical battle
    };
    Kind kind = Kind::answer;
    int question = 0;
    std::pair<int, int> answer{-1, -1};
    std::shared_ptr<sim::TacticalMoves> moves{};  // battle
    bool given_up = false;                        // battle: the screen could not end it, the auto-resolve fought it
};

struct TurnRecord {
    // What the turn started with and no save holds otherwise.
    GameOptions options{};  // the switches the turn reads
    int council_winner = -1;
    std::optional<sim::InvaderPrices> invader_prices{};
    std::optional<sim::JobMemory> jobs{};  // the remembered job values (#1028); nothing = those of a load
    std::vector<TurnStep> steps{};
    // Human battles with Tactical Combat on, counted from one. Older turns set them all up for the screen.
    std::vector<int> calculated{};
    // The question that is open has already left its line in the message log.
    bool told = false;

    // The running turn: it waits for the player now, and `check` is the checksum of what it waits with (empty = none).
    bool waits = false;
    std::function<std::string()> check{};

    // Read from a save: the turn plays the steps again. `saved_check` is what must come out.
    bool again = false;
    std::string saved_check{};
    bool broken = false;  // the lines are no record of a turn
    // The steps are being played again, the turn is not yet where it was saved. A turn that ends like this never came
    // there (`missed`, #547): the record does not belong to it, and nothing of the turn may count. A save made before
    // the turn has started holds the record as it was read (#1182).
    bool replaying = false;
    bool missed = false;
    // It waits on the map for a file of the game data (#541): saves hold it, no order changes the game, TURN goes on.
    bool kept = false;
};

// The lines of the section TURN; empty when no turn waits or the game does not save it (Classic, the switch is off).
[[nodiscard]] std::vector<std::string> turn_record_lines(const Session& session);
[[nodiscard]] std::vector<std::string> format_turn_record(const TurnRecord& record);
// Reads them; the error names the line.
[[nodiscard]] Expected<TurnRecord, std::string> parse_turn_record(std::span<const std::string> lines);

// The checksum of a battle in the line `check`. `older`: as programs before #1636 wrote it, without the values of the
// empires after the eighth and without half-filled hangars; where there are none, both are the same.
[[nodiscard]] std::string battle_check(const sim::TacticalState& state, bool older = false);

}  // namespace openmoo2::app
