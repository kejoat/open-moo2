// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What was done in a battle since it began (#439, docs/design/battle-save.md): every step of the computer and every
// order, in order. A battle is computed from its set-up alone, so the same moves on the same set-up give the same
// battle, byte for byte, with the missiles in flight and the random state. This is how a save keeps a running battle.
#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/sim/tactical.hpp"

namespace openmoo2::sim {

// One thing that changed the battle, `times` times in a row.
struct TacticalMove {
    enum class Kind : std::uint8_t {
        step,             // TacticalBattle::step
        order,            // an order of a human player (give_order)
        stop_auto,        // AUTO off for side `value`
        missile_warning,  // the switches of the options panel, `value` 0 or 1
        speed,
        shields,
        legal_boxes,  // these two are the screen's only
        grid,
        super_fast,  // Classic's key Z: the mode with the original's other rules (TacticalState::fast_forward)
    };
    Kind kind = Kind::step;
    TacticalOrder order{};
    int value = 0;
    std::uint32_t times = 1;
    // The same move, however often.
    [[nodiscard]] bool same(const TacticalMove& other) const {
        return kind == other.kind && order == other.order && value == other.value;
    }
    friend bool operator==(const TacticalMove&, const TacticalMove&) = default;
};

// More steps than any battle has: a damaged save must not run for ever.
inline constexpr std::uint32_t kTacticalMaxMoves = 2'000'000;

// What a larger screen shows of the map (ui::TacticalCamera): the numbers of its columns, then those of its rows.
inline constexpr std::size_t kTacticalCameraColumns = 9;
using TacticalCameraMemory = std::array<int, kTacticalCameraColumns + 6>;

// The moves of one battle as the screen writes them down.
struct TacticalMoves {
    std::vector<TacticalMove> list{};
    // All zero: the screen is not larger than the original's. Never read by the rules.
    TacticalCameraMemory camera{};
    // Result boxes of the last move that still wait for a click (#548); the screen keeps it. Never read by the rules.
    int open_boxes = 0;
    // Ships that still get WAIT as they come up, after the Remake's key for all of them (#699, #1154); the screen keeps
    // it. Never read by the rules.
    std::vector<int> to_wait{};
    // The battle that runs, while its screen is open.
    const TacticalState* state = nullptr;

    void add(const TacticalMove& move);
    // One line per move, printable ASCII: "step 12", "order move 30 34", "order scroll 1 0 x5".
    [[nodiscard]] std::vector<std::string> lines() const;
    // Adds the move of such a line; false when it is none.
    [[nodiscard]] bool read(std::string_view line);
};

// The human player's order as the screen gives it: with the move grid made again after a message, as the original does.
TacticalRefusal give_order(TacticalBattle& battle, const TacticalOrder& order);

// Where a battle stands after the moves.
struct PlayedMoves {
    int result = 0;  // the winner check of the last round that ended
    int rounds = 0;
    bool legal_boxes = false;
    bool grid = false;
    // The battle is over: a winner, `max_rounds`, or a path the port does not have.
    bool ended = false;
    std::string problem{};  // the moves do not belong to this battle
};
// Plays the moves on a battle that has just been set up. `played` holds the two screen switches at its start.
// `before_last` is called before the last step or order, so that a screen can listen to what that one brings; switches
// may follow it.
[[nodiscard]] PlayedMoves play_moves(TacticalBattle& battle, const TacticalMoves& moves, int max_rounds,
                                     PlayedMoves played, const std::function<void()>& before_last = {});
// One of the switches kept in the battle state (missile_warning, speed, shields, super_fast).
void set_battle_switch(TacticalState& state, TacticalMove::Kind which, bool on);

}  // namespace openmoo2::sim
