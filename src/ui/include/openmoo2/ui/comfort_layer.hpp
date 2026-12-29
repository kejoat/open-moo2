// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What the comforts draw over the finished picture of the screens (#234, docs/design/comfort-features.md): a short
// message at the upper edge ("Game saved") and the tooltip of the thing the pointer rests on. Both use the player's
// fonts and the closest colours of the palette the screen below has set, so they fit every screen. No input goes here.
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/box_scale.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::ui {

inline constexpr std::int32_t kTooltipDelayTicks = 30;  // half a second of rest
inline constexpr std::int32_t kMessageTicks = 150;      // two and a half seconds, the shortest a message stays
inline constexpr std::int32_t kMessageLetterTicks = 4;  // a longer one: fifteen letters a second
inline constexpr std::int32_t kHintTextWidth = 230;     // longer lines are wrapped

inline constexpr std::int32_t kPointerGap = 14;  // a hint begins this far below the pointer's tip
// The same for a pointer of another size (#2425), in dots of the boxes: lower by what the 24 rows of the original's
// picture grow at `percent`, and never above the end of our own arrow, which is `arrow_rows` high (0 = not shown).
[[nodiscard]] std::int32_t pointer_gap(int percent, std::int32_t arrow_rows) noexcept;

// The frame of a hint box for a text of the given size: below and right of `at`, moved so that it stays inside the
// picture and never lies under the pointer.
// `gap`: how far below the pointer's tip it begins (pointer_gap).
[[nodiscard]] render::Rect hint_rect(render::Size text, render::Point at, render::Size screen,
                                     std::int32_t gap = kPointerGap) noexcept;

// With "Larger boxes" (#893): how many times larger messages and tooltips are, as the question boxes in a picture of
// this size (box_zoom.hpp).
[[nodiscard]] std::int32_t larger_hint(render::Size screen) noexcept;
// Where a hint box stands and how many times its size it is shown.
struct HintPlace {
    render::Rect box{};
    std::int32_t factor = 1;
    friend bool operator==(const HintPlace&, const HintPlace&) = default;
};
// A tooltip about the thing `about` with the pointer at `at`, up to `factor` times as large: a larger one stands beside
// the thing and never on it; where that has no room, it is the small one as ever.
[[nodiscard]] HintPlace tooltip_place(render::Size text, render::Point at, render::Rect about, render::Size screen,
                                      std::int32_t factor, std::int32_t gap = kPointerGap) noexcept;
// A message at the upper edge; a larger one that would cover something of `about` stands elsewhere, or stays small.
[[nodiscard]] HintPlace message_place(render::Size text, render::Size screen, std::span<const render::Rect> about,
                                      std::int32_t factor) noexcept;

// Draws a small box with `text` (UTF-8, '\n' = a new line) for the pointer position `at`.
// `boxes`: how boxes stand on the picture (#454); places are pixels of the picture.
void draw_hint(Surface& surface, const render::FontSet& fonts, std::string_view text, render::Point at,
               render::Rect about = {}, std::int32_t factor = 1, const BoxScale& boxes = {},
               std::int32_t gap = kPointerGap);
// The same box at the upper edge of the picture.
void draw_message(Surface& surface, const render::FontSet& fonts, std::string_view text,
                  std::span<const render::Rect> about = {}, std::int32_t factor = 1, const BoxScale& boxes = {});

// Lays such a message over a finished picture, whose palette is gone: the sign that a turn is being worked out (#2121).
// `factor`: dots of the picture per dot of the box. `top_taken`: a message stands at the upper edge already, so this
// one goes to the lower edge. Returns its place.
render::Rect lay_message(render::Rgba32Image& picture, const render::FontSet& fonts, std::string_view text,
                         std::int32_t factor, bool top_taken);

// Tooltips and short messages drawn over every screen.
class ComfortLayer {
public:
    // The text for a screen point, empty = none. Asked when the pointer has rested and again when it moves.
    using Source = std::function<std::string(render::Point)>;

    // Fonts with composed umlauts (render::with_composed_umlauts). Nothing is drawn without them.
    void set_fonts(std::shared_ptr<const render::FontSet> fonts) { fonts_ = std::move(fonts); }
    [[nodiscard]] bool has_fonts() const noexcept { return fonts_ != nullptr; }
    void set_source(Source source) { source_ = std::move(source); }

    // `about`: the places of the picture the message speaks of, which a larger box leaves free.
    void message(std::string text, std::vector<render::Rect> about = {});
    [[nodiscard]] const std::string& shown_message() const noexcept { return message_; }
    [[nodiscard]] const std::string& shown_tooltip() const noexcept { return tooltip_; }

    // The pointer moved: a tooltip stays while the new point has the same text, else it goes away.
    void pointer(render::Point at);
    // A click, a key or another screen: the tooltip goes away until the pointer moves and rests again.
    void hide_tooltip() noexcept;
    // The picture lies in the window in another way: the tooltip goes, its place was one of the old picture. `at`: what
    // the resting pointer points to now; there it comes again.
    void picture_moved(std::optional<render::Point> at);
    // The player goes on: the message goes away too.
    void dismiss() noexcept;
    void tick();
    void draw(Surface& surface, const BoxScale& boxes = {}, std::int32_t gap = kPointerGap) const;

private:
    [[nodiscard]] render::Rect thing_at(render::Point at) const;

    std::shared_ptr<const render::FontSet> fonts_{};
    Source source_{};
    std::string message_{};
    std::int32_t message_ticks_ = 0;
    std::vector<render::Rect> message_about_{};
    std::string tooltip_{};
    render::Point at_{};            // where the tooltip was opened
    render::Rect tooltip_about_{};  // the thing it explains, as far as the source gives the same text
    render::Point pointer_{-1, -1};
    std::int32_t rest_ = -1;  // ticks since the last move, -1 = not waiting
};

}  // namespace openmoo2::ui
