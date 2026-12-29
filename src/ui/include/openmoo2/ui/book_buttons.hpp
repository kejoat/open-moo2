// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The button row of the encyclopedia and of its technology tree (#2413): the button that leads to and fro stands in the
// exact middle of both, Back and Close stand at the same places, and the tree has two small ones in the room between.
#include <cstdint>

#include "openmoo2/render/geometry.hpp"
#include "openmoo2/ui/native_look.hpp"

namespace openmoo2::ui {

struct BookButtons {
    render::Rect back{};
    render::Rect previous{};  // <
    render::Rect centre{};    // Tech tree, or Pages
    render::Rect next{};      // >
    render::Rect close{};
};

// Their places on a panel; the outer ones still fit on the narrowest canvas.
[[nodiscard]] inline BookButtons book_buttons(const MetalPanel& panel) noexcept {
    constexpr std::int32_t kWidth = 130;
    constexpr std::int32_t kSmall = 36;
    constexpr std::int32_t kOuter = 226;         // from the middle to the middle of Back and Close
    constexpr std::int32_t kInner = kOuter / 2;  // half-way between two large ones
    const std::int32_t middle = panel.rect().w / 2;
    return {.back = panel.button(middle - kOuter, kWidth),
            .previous = panel.button(middle - kInner, kSmall),
            .centre = panel.button(middle, kWidth),
            .next = panel.button(middle + kInner, kSmall),
            .close = panel.button(middle + kOuter, kWidth)};
}

}  // namespace openmoo2::ui
