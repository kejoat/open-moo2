// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What the comforts draw over the finished picture of the screens (#234, docs/design/comfort-features.md): a short
// message near the bottom ("Game saved") and the tooltip of the thing the pointer rests on. Both use the player's
// fonts and the closest colours of the palette the screen below has set, so they fit every screen. No input goes here.
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>

#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::ui {

inline constexpr std::int32_t kTooltipDelayTicks = 30;  // half a second of rest
inline constexpr std::int32_t kMessageTicks = 150;      // two and a half seconds
inline constexpr std::int32_t kHintTextWidth = 230;     // longer lines are wrapped

// The frame of a hint box for a text of the given size: below and right of `at`, moved so that it stays inside the
// picture and never lies under the pointer.
[[nodiscard]] render::Rect hint_rect(render::Size text, render::Point at, render::Size screen) noexcept;

// Draws a small box with `text` (UTF-8, '\n' = a new line) for the pointer position `at`.
void draw_hint(Surface& surface, const render::FontSet& fonts, std::string_view text, render::Point at);
// The same box, centred near the lower edge of the picture.
void draw_message(Surface& surface, const render::FontSet& fonts, std::string_view text);

// Tooltips and short messages drawn over every screen.
class ComfortLayer {
public:
    // The text for a screen point, empty = none. Asked when the pointer has rested and again when it moves.
    using Source = std::function<std::string(render::Point)>;

    // Fonts with composed umlauts (render::with_composed_umlauts). Nothing is drawn without them.
    void set_fonts(std::shared_ptr<const render::FontSet> fonts) { fonts_ = std::move(fonts); }
    [[nodiscard]] bool has_fonts() const noexcept { return fonts_ != nullptr; }
    void set_source(Source source) { source_ = std::move(source); }

    void message(std::string text);
    [[nodiscard]] const std::string& shown_message() const noexcept { return message_; }
    [[nodiscard]] const std::string& shown_tooltip() const noexcept { return tooltip_; }

    // The pointer moved: a tooltip stays while the new point has the same text, else it goes away.
    void pointer(render::Point at);
    // A click, a key or another screen: the tooltip goes away until the pointer moves and rests again.
    void hide_tooltip() noexcept;
    // The player goes on: the message goes away too.
    void dismiss() noexcept;
    void tick();
    void draw(Surface& surface) const;

private:
    std::shared_ptr<const render::FontSet> fonts_{};
    Source source_{};
    std::string message_{};
    std::int32_t message_ticks_ = 0;
    std::string tooltip_{};
    render::Point at_{};  // where the tooltip was opened
    render::Point pointer_{-1, -1};
    std::int32_t rest_ = -1;  // ticks since the last move, -1 = not waiting
};

}  // namespace openmoo2::ui
