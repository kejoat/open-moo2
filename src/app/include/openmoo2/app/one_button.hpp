// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Remake (#1601): Ctrl with the left mouse button is the right one, for a mouse, pen or switch with one button only.
// The press decides; its release belongs to it, whichever of the two is let go first.
#include <cstdint>
#include <optional>

#include "openmoo2/ui/input.hpp"

namespace openmoo2::app {

class OneButton {
public:
    // The button (SDL's number: 1 left, 3 right) that a press or a release of `used` stands for.
    [[nodiscard]] std::uint8_t button(std::uint8_t used, bool press, bool ctrl, bool classic) noexcept {
        constexpr std::uint8_t kLeft = 1, kRight = 3;
        if (used != kLeft) {
            return used;
        }
        if (press) {
            right_ = ctrl && !classic;
        }
        return right_ ? kRight : kLeft;
    }

private:
    bool right_ = false;
};

// The program's button for a press or release of SDL's button `used`; none for a button at the side of the mouse.
[[nodiscard]] inline std::optional<ui::MouseButton> program_button(OneButton& one, std::uint8_t used, bool press,
                                                                   bool ctrl, bool classic) noexcept {
    switch (one.button(used, press, ctrl, classic)) {
        case 1:
            return ui::MouseButton::left;
        case 2:
            return ui::MouseButton::middle;
        case 3:
            return ui::MouseButton::right;
        default:
            return std::nullopt;
    }
}

}  // namespace openmoo2::app
