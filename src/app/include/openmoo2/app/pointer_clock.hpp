// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The original's small clock at the pointer (#2477, docs/re/mouse-pointer.md "The clock"): four pictures, and one
// counter for the whole run of the program. A game read or written and a turn that starts by itself each move it one of
// 16 steps, so the picture changes with every fourth. It does not move while one of them lasts. In the Remake a long
// turn that the player ends has it as well: one step each time its sign comes (#2506).
#include <cstdint>
#include <string_view>

namespace openmoo2::app {

class PointerClock {
public:
    static constexpr int kFirstPicture = 7;  // pointer numbers 7 to 10
    static constexpr int kStepsPerPicture = 4;
    static constexpr int kSteps = 16;

    // The picture of the next step.
    [[nodiscard]] constexpr int next() const noexcept { return kFirstPicture + (counter_ % kSteps) / kStepsPerPicture; }
    // A wait that ends before anybody sees it: the clock goes on, the pointer stays what it is.
    constexpr void count() noexcept { counter_ = static_cast<std::uint8_t>(counter_ % kSteps + 1); }
    // The clock hangs at the pointer from here on, with the picture of this step, until hide().
    constexpr void show() noexcept {
        number_ = next();
        count();
    }
    constexpr void hide() noexcept { number_ = 0; }
    [[nodiscard]] constexpr bool shown() const noexcept { return number_ != 0; }
    [[nodiscard]] constexpr int number() const noexcept { return number_; }  // 0 = not shown
    // The same clock among the pictures of a battle, 15 to 18: there 7 to 10 are the headings of a ship.
    [[nodiscard]] static constexpr int in_battle(int number) noexcept { return number + 8; }
    // Whether this number is the clock, among the pictures of a battle or of any other screen.
    [[nodiscard]] static constexpr bool is_clock(int number, bool battle) noexcept {
        const int first = battle ? in_battle(kFirstPicture) : kFirstPicture;
        return number >= first && number < first + kSteps / kStepsPerPicture;
    }
    // Whether the clock of turns that start by themselves stays over this screen: the map, its note and the turn. Any
    // other one has a pointer of its own, as in the original.
    [[nodiscard]] static constexpr bool stays_over(std::string_view screen) noexcept {
        return screen == "galaxy-map" || screen == "turn-note" || screen == "turn-battles";
    }

private:
    std::uint8_t counter_ = 0;
    int number_ = 0;
};

}  // namespace openmoo2::app
