// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/comfort_layer.hpp"

#include <algorithm>
#include <vector>

#include "openmoo2/core/log.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/colour_finder.hpp"
#include "openmoo2/ui/wrapped_text.hpp"

namespace openmoo2::ui {
namespace {

// Margins of the hint and message boxes.
constexpr std::size_t kFont = 2;
constexpr std::int32_t kPadX = 7;
constexpr std::int32_t kPadY = 5;
constexpr std::int32_t kPointerGap = 14;  // the box starts this far below the pointer's tip
constexpr std::int32_t kMessageTop = 6;   // the message stands at the top edge: the buttons of windows are below

// Style, line breaking and size of a hint.
render::TextStyle hint_style() {
    render::TextStyle style;
    style.font = kFont;
    return style;
}

// The text in lines that fit the box, in the codes of the fonts.
std::vector<std::string> hint_lines(const render::FontSet& fonts, const render::TextStyle& style,
                                    std::string_view text) {
    std::vector<std::string> out;
    while (true) {
        const auto nl = text.find('\n');
        const std::string part = render::utf8_to_font_text(text.substr(0, nl));
        for (const WrappedLine& line : wrap_text(fonts, style, part, kHintTextWidth)) {
            std::string joined;
            for (const std::string& word : line.words) {
                joined += joined.empty() ? "" : " ";
                joined += word;
            }
            out.push_back(std::move(joined));
        }
        if (nl == std::string_view::npos) {
            return out;
        }
        text.remove_prefix(nl + 1);
    }
}

render::Size text_size(const render::FontSet& fonts, const render::TextStyle& style,
                       const std::vector<std::string>& lines, std::int32_t pitch) {
    render::Size size{0, static_cast<std::int32_t>(lines.size()) * pitch};
    for (const std::string& line : lines) {
        size.w = std::max(size.w, render::text_width(fonts, style, line));
    }
    return size;
}

// A dark box with a light edge and the lines.
void draw_box(Surface& surface, const render::FontSet& fonts, render::TextStyle style, render::Rect box,
              const std::vector<std::string>& lines, std::int32_t pitch) {
    // The colours of the original's dark panels, as close as the screen's palette has them.
    const ColourFinder finder(surface.palette());
    const std::uint8_t back = finder.closest({4, 4, 7});
    const std::uint8_t dark = finder.closest({10, 11, 14});
    const std::uint8_t light = finder.closest({34, 36, 42});
    surface.clear_clip();
    render::Framebuffer8& fb = surface.pixels();
    fb.fill_rect(box, back);
    fb.fill_rect({box.x, box.y, box.w, 1}, light);
    fb.fill_rect({box.x, box.y, 1, box.h}, light);
    fb.fill_rect({box.x, box.y + box.h - 1, box.w, 1}, dark);
    fb.fill_rect({box.x + box.w - 1, box.y, 1, box.h}, dark);
    style.colours.fill(finder.closest({52, 54, 58}));
    style.colours[0] = finder.closest({26, 27, 31});  // slot 0 is the soft edge of the glyphs
    for (std::size_t i = 0; i < lines.size(); ++i) {
        render::draw_text(fb, fonts, style, {box.x + kPadX, box.y + kPadY + static_cast<std::int32_t>(i) * pitch},
                          lines[i], nullptr);
    }
}

}  // namespace

// Where the hint box goes: below the pointer, above it near the bottom edge.
render::Rect hint_rect(render::Size text, render::Point at, render::Size screen) noexcept {
    render::Rect box{at.x + 4, at.y + kPointerGap, text.w + 2 * kPadX, text.h + 2 * kPadY};
    if (box.y + box.h > screen.h - 2) {
        box.y = at.y - box.h - 4;  // above the pointer instead
    }
    box.x = std::clamp(box.x, 2, std::max(2, screen.w - 2 - box.w));
    box.y = std::max(box.y, 2);
    return box;
}

// The hint at the pointer, and the message at the top.
void draw_hint(Surface& surface, const render::FontSet& fonts, std::string_view text, render::Point at) {
    const render::TextStyle style = hint_style();
    const std::int32_t pitch = fonts.faces[kFont].height + 3;
    const std::vector<std::string> lines = hint_lines(fonts, style, text);
    draw_box(surface, fonts, style, hint_rect(text_size(fonts, style, lines, pitch), at, surface.pixels().size()),
             lines, pitch);
}

void draw_message(Surface& surface, const render::FontSet& fonts, std::string_view text) {
    const render::TextStyle style = hint_style();
    const std::int32_t pitch = fonts.faces[kFont].height + 3;
    const std::vector<std::string> lines = hint_lines(fonts, style, text);
    const render::Size size = text_size(fonts, style, lines, pitch);
    const render::Size screen = surface.pixels().size();
    draw_box(surface, fonts, style,
             {(screen.w - size.w) / 2 - kPadX, kMessageTop, size.w + 2 * kPadX, size.h + 2 * kPadY}, lines, pitch);
}

// Shows a message for a while.
void ComfortLayer::message(std::string text) {
    OPENMOO2_LOG_DEBUG("ui", "message shown: {} characters", text.size());
    message_ = std::move(text);
    message_ticks_ = kMessageTicks;
}

// A moved pointer restarts the wait for a tooltip.
void ComfortLayer::pointer(render::Point at) {
    if (at.x == pointer_.x && at.y == pointer_.y) {
        return;
    }
    pointer_ = at;
    if (!tooltip_.empty() && source_ && source_(at) == tooltip_) {
        return;
    }
    tooltip_.clear();
    rest_ = 0;
}

// Hides the tooltip until the pointer moves.
void ComfortLayer::hide_tooltip() noexcept {
    tooltip_.clear();
    rest_ = -1;
}

// Removes tooltip and message.
void ComfortLayer::dismiss() noexcept {
    hide_tooltip();
    message_.clear();
    message_ticks_ = 0;
}

// Times the message out and the tooltip in.
void ComfortLayer::tick() {
    if (!access_look().messages_stay && message_ticks_ > 0 && --message_ticks_ == 0) {
        message_.clear();
    }
    if (rest_ >= 0 && ++rest_ >= kTooltipDelayTicks) {
        rest_ = -1;
        tooltip_ = source_ ? source_(pointer_) : std::string{};
        at_ = pointer_;
    }
}

// Draws both over the screen.
void ComfortLayer::draw(Surface& surface) const {
    if (!fonts_) {
        return;
    }
    if (!tooltip_.empty()) {
        draw_hint(surface, *fonts_, tooltip_, at_);
    }
    if (!message_.empty()) {
        draw_message(surface, *fonts_, message_);
    }
}

}  // namespace openmoo2::ui
