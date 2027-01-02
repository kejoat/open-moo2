// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The bottom bar of the galaxy map with four buttons on each side of ZOOM instead of three (#1892, Remake): DESIGN and
// CODEX on windows from 16:9 on (docs/design/widescreen.md "Two more buttons in the bar"). The bar is put together at
// run time from the joints and the metal of the player's own picture, its words are our own letters; no picture of the
// game is in this repository. The Remake writes the same letters on the original's six buttons (#2626).
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string_view>

#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/ui/native_look.hpp"

namespace openmoo2::ui {

// The two new buttons.
enum class BarButton : std::uint8_t { design, codex };
inline constexpr std::array<BarButton, 2> kBarButtons{BarButton::design, BarButton::codex};

// The action of the player's keys that does the same (kKeyActions).
[[nodiscard]] constexpr std::string_view bar_button_action(BarButton button) noexcept {
    return button == BarButton::design ? "design" : "encyclopedia";
}

inline constexpr std::size_t kBarSide = 4;  // buttons on each side of ZOOM
inline constexpr std::size_t kLongBar = 2 * kBarSide;
inline constexpr std::size_t kPaintedBar = 6;  // the original's
// Rows of the 640x480 picture the bar takes.
inline constexpr std::int32_t kBarRow = 422, kBarRows = 58;

// True for a canvas of the shape of 16:9 or wider with room for the buttons.
[[nodiscard]] bool long_bar_fits(render::Size canvas) noexcept;

// Which button of the long bar, from the left, one of the original's is (0..5).
[[nodiscard]] constexpr std::size_t long_bar_place(std::size_t painted) noexcept {
    return painted < 3 ? painted : painted + 1;
}
// The same for a new one.
[[nodiscard]] constexpr std::size_t long_bar_place(BarButton button) noexcept {
    return button == BarButton::design ? 3 : 7;
}

// The rows of the buttons as they are painted, from the rail above them to the one below.
inline constexpr std::int32_t kBarButtonTop = 428, kBarButtonRows = 47;

// Columns of a button in one row of the 640x480 picture, `to` behind the last one.
struct BarSpan {
    std::int32_t from = 0, to = 0;
};
// The painted columns of the original's button `painted` (0..5), measured dot by dot: the leaning joints beside it and
// the rails above and below are not part of it, its upper corners are round.
[[nodiscard]] BarSpan painted_span(std::size_t painted, std::int32_t row) noexcept;

// Where the long bar of a map `width` columns wide has its parts; rows are those of the 640x480 picture.
struct LongBar {
    std::int32_t width = 640;

    // How far the original's column `x` moved to the right.
    [[nodiscard]] std::int32_t shift(std::int32_t x) const noexcept;
    // The field of a new button.
    [[nodiscard]] render::Rect field(BarButton button) const noexcept;
    // The joints left and right of button `k` (0..7) at the foot of the bar.
    [[nodiscard]] std::int32_t left(std::size_t k) const noexcept;
    [[nodiscard]] std::int32_t right(std::size_t k) const noexcept;
    // The columns of button `k` (0..7) in a row, with the outline of the painted buttons its joints come from.
    [[nodiscard]] BarSpan span(std::size_t k, std::int32_t row) const noexcept;
};

// One dot of a picture of the bar, by its place on the original's 640x480 screen; null where it has none.
using BarDots = std::function<std::uint8_t*(std::int32_t x, std::int32_t y)>;
// Those of a picture drawn at `corner`; the picture must outlive them.
[[nodiscard]] BarDots dots_of(render::Sprite& picture, render::Point corner);

// Whether the bar of this frame is the grey metal that everything below computes with: numbers 0 to 31, from dark to
// light. A mod may paint another one (#2945); that one is shown as it is, with the words its author has painted.
[[nodiscard]] bool is_grey_bar(const render::Sprite& frame);

// The map's frame picture, or one of a bar button held down (drawn at `corner`, `held` = its button 0..5), with clean
// plates instead of the painted words and with our ZOOM (Remake; Classic draws the picture as it is).
[[nodiscard]] render::Sprite without_bar_words(render::Sprite picture, render::Point corner,
                                               std::optional<std::size_t> held = std::nullopt);
// Our words onto the six clean plates; `moved`: how many columns each has moved right on a wider window.
void write_bar_words(const BarDots& dots, std::optional<std::size_t> held,
                     const std::array<std::int32_t, kPaintedBar>& moved = {});

// The painted bar, and the words of the long one.
class BarParts {
public:
    // `frame`: the map's frame picture; `pressed`: the pictures of the six buttons held down, each drawn at `at`.
    // Null when one is missing or has another size than the original's.
    [[nodiscard]] static std::shared_ptr<const BarParts> from(
        const render::Sprite* frame, std::span<const std::shared_ptr<const render::Sprite>, kPaintedBar> pressed,
        std::span<const render::Point, kPaintedBar> at);
    // The rows kBarRow.. of a map `width` columns wide; `held`: the button (0..7) that is down.
    [[nodiscard]] PixelImage bar(std::int32_t width, std::optional<std::size_t> held = std::nullopt) const;

private:
    PixelImage plain_;                          // 640 columns
    std::array<PixelImage, kPaintedBar> down_;  // the same with one button down
    std::array<PixelImage, kLongBar> words_;    // how strong the ink of each word is, 0..256
};

}  // namespace openmoo2::ui
