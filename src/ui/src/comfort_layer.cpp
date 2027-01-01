// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/comfort_layer.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <iterator>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "openmoo2/core/log.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/box_zoom.hpp"
#include "openmoo2/ui/colour_finder.hpp"
#include "openmoo2/ui/map_names.hpp"
#include "openmoo2/ui/wrapped_text.hpp"

namespace openmoo2::ui {
namespace {

// Margins of the hint and message boxes.
constexpr std::size_t kFont = 2;
constexpr std::int32_t kPadX = 7;
constexpr std::int32_t kPadY = 5;
constexpr std::int32_t kEdge = 2;        // between a box and the picture's edge, or the thing it is about
constexpr std::int32_t kMessageTop = 6;  // the message stands at the top edge: the buttons of windows are below
constexpr std::int32_t kButtonBar = 58;  // the map's buttons and the frame below them stay free
// The colours of the original's dark panels.
constexpr formats::Vga6 kBack{4, 4, 7}, kDark{10, 11, 14}, kLight{34, 36, 42};
constexpr formats::Vga6 kLetters{52, 54, 58}, kSoftEdge{26, 27, 31};

// Style, line breaking and size of a hint.
render::TextStyle hint_style() {
    render::TextStyle style;
    style.font = kFont;
    return style;
}

// A single word in parts that fit the box: the path of a folder can be wider. Broken after the last folder that fits,
// else between two letters; of a very long one the middle is left out (#2923).
void add_broken(std::vector<std::string>& out, const render::FontSet& fonts, const render::TextStyle& style,
                std::string line) {
    constexpr std::size_t kMostParts = 8, kBegin = 4;
    std::vector<std::string> parts;
    // As wrap_text() has it: the gap after the last letter does not count.
    const std::int32_t most = kHintTextWidth + style.hspace.value_or(fonts.faces[style.font].hspace);
    while (render::text_width(fonts, style, line) > most) {
        std::size_t fits = 1;
        while (fits < line.size() &&
               render::text_width(fonts, style, std::string_view{line}.substr(0, fits + 1)) <= most) {
            ++fits;
        }
        const std::size_t folder = line.find_last_of("/\\", fits - 1);
        const std::size_t end = folder == std::string::npos || folder == 0 ? fits : folder + 1;
        parts.push_back(line.substr(0, end));
        line.erase(0, end);
    }
    parts.push_back(std::move(line));
    if (parts.size() > kMostParts) {
        const auto first = parts.begin() + static_cast<std::ptrdiff_t>(kBegin);
        const auto last = parts.end() - static_cast<std::ptrdiff_t>(kMostParts - kBegin - 1);
        parts.insert(parts.erase(first, last), "...");
    }
    std::ranges::move(parts, std::back_inserter(out));
}

// The text in lines that fit the box, in the codes of the fonts.
std::vector<std::string> lines_of(const render::FontSet& fonts, const render::TextStyle& style, std::string_view text) {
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
            if (line.words.size() > 1) {  // it fits: the blanks have no letter's gap there, so it may measure more here
                out.push_back(std::move(joined));
            } else {
                add_broken(out, fonts, style, std::move(joined));
            }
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
    // The colours as close as the screen's palette has them.
    const ColourFinder finder(surface.palette());
    const std::uint8_t back = finder.closest(kBack);
    const std::uint8_t dark = finder.closest(kDark);
    const std::uint8_t light = finder.closest(kLight);
    surface.clear_clip();
    render::Framebuffer8& fb = surface.pixels();
    fb.fill_rect(box, back);
    fb.fill_rect({box.x, box.y, box.w, 1}, light);
    fb.fill_rect({box.x, box.y, 1, box.h}, light);
    fb.fill_rect({box.x, box.y + box.h - 1, box.w, 1}, dark);
    fb.fill_rect({box.x + box.w - 1, box.y, 1, box.h}, dark);
    style.colours.fill(finder.closest(kLetters));
    style.colours[0] = finder.closest(kSoftEdge);  // slot 0 is the soft edge of the glyphs
    for (std::size_t i = 0; i < lines.size(); ++i) {
        render::draw_text(fb, fonts, style, {box.x + kPadX, box.y + kPadY + static_cast<std::int32_t>(i) * pitch},
                          lines[i], nullptr);
    }
}

// A text broken into lines, ready to be drawn in its box.
class Hint {
public:
    Hint(const render::FontSet& fonts, std::string_view text)
        : fonts_(fonts), pitch_(fonts.faces[kFont].height + 3), lines_(lines_of(fonts, style_, text)) {}

    [[nodiscard]] render::Size size() const { return text_size(fonts_, style_, lines_, pitch_); }
    // At its own size, or drawn beside the picture and every pixel repeated.
    void draw(Surface& surface, const HintPlace& place) const {
        if (place.factor <= 1) {
            draw_box(surface, fonts_, style_, place.box, lines_, pitch_);
            return;
        }
        const render::Size small{place.box.w / place.factor, place.box.h / place.factor};
        Surface box;
        box.take_frame(surface, {place.box.x, place.box.y}, small);  // for its colours
        draw_box(box, fonts_, style_, {0, 0, small.w, small.h}, lines_, pitch_);
        surface.clear_clip();
        for (std::int32_t y = 0; y < small.h; ++y) {
            for (std::int32_t x = 0; x < small.w; ++x) {
                surface.pixels().fill_rect(
                    {place.box.x + x * place.factor, place.box.y + y * place.factor, place.factor, place.factor},
                    box.pixels().at({x, y}));
            }
        }
    }

private:
    const render::FontSet& fonts_;
    render::TextStyle style_ = hint_style();
    std::int32_t pitch_ = 0;
    std::vector<std::string> lines_;
};

}  // namespace

std::vector<std::string> hint_lines(const render::FontSet& fonts, std::string_view utf8) {
    return lines_of(fonts, hint_style(), utf8);
}

std::int32_t pointer_gap(int percent, std::int32_t arrow_rows) noexcept {
    constexpr std::int32_t kRows = 24;
    return arrow_rows > 0 ? std::max(kPointerGap, arrow_rows)
                          : kPointerGap + std::max(0, kRows * (percent - 100) / 100);
}

// Where the hint box goes: below the pointer, above it near the bottom edge.
render::Rect hint_rect(render::Size text, render::Point at, render::Size screen, std::int32_t gap) noexcept {
    render::Rect box{at.x + 4, at.y + gap, text.w + 2 * kPadX, text.h + 2 * kPadY};
    if (box.y + box.h > screen.h - 2) {
        box.y = at.y - box.h - 4;  // above the pointer instead
    }
    box.x = std::clamp(box.x, 2, std::max(2, screen.w - 2 - box.w));
    box.y = std::max(box.y, 2);
    return box;
}

std::int32_t larger_hint(render::Size screen) noexcept {
    constexpr render::Rect kQuestion{0, 0, 313, 227};  // the question box (message_box.hpp)
    const auto zoom = zoom_for(kQuestion, screen);
    return zoom ? zoom->factor : 1;
}

HintPlace tooltip_place(render::Size text, render::Point at, render::Rect about, render::Size screen,
                        std::int32_t factor, std::int32_t gap) noexcept {
    if (about.empty()) {
        about = {at.x, at.y, 1, 1};
    }
    for (std::int32_t n = factor; n > 1; --n) {
        const std::int32_t w = (text.w + 2 * kPadX) * n;
        const std::int32_t h = (text.h + 2 * kPadY) * n;
        const std::int32_t x = std::clamp(at.x + 4, kEdge, std::max(kEdge, screen.w - kEdge - w));
        const std::int32_t y = std::clamp(at.y - h / 2, kEdge, std::max(kEdge, screen.h - kEdge - h));
        const std::array<render::Point, 4> places{
            {{x, std::max(about.y + about.h + kEdge, at.y + gap)},  // below the thing
             {x, std::min(about.y - kEdge, at.y - 4) - h},          // above it
             {std::max(about.x + about.w + kEdge, at.x + gap), y},  // beside it
             {std::min(about.x - kEdge, at.x - 4) - w, y}}};
        for (const render::Point p : places) {
            if (p.x >= kEdge && p.y >= kEdge && p.x + w <= screen.w - kEdge && p.y + h <= screen.h - kEdge) {
                return {{p.x, p.y, w, h}, n};
            }
        }
    }
    return {hint_rect(text, at, screen, gap), 1};
}

HintPlace message_place(render::Size text, render::Size screen, std::span<const render::Rect> about,
                        std::int32_t factor) noexcept {
    for (std::int32_t n = factor; n > 1; --n) {
        const std::int32_t w = (text.w + 2 * kPadX) * n;
        const std::int32_t h = (text.h + 2 * kPadY) * n;
        for (const std::int32_t y : {kMessageTop, screen.h - kButtonBar - h}) {
            const render::Rect box{(screen.w - w) / 2, y, w, h};
            if (box.x >= kEdge && y >= kMessageTop && y + h <= screen.h - kEdge &&
                std::ranges::none_of(about, [&](const render::Rect& r) { return overlaps(box, r); })) {
                return {box, n};
            }
        }
    }
    return {{(screen.w - text.w) / 2 - kPadX, kMessageTop, text.w + 2 * kPadX, text.h + 2 * kPadY}, 1};
}

namespace {

// The size of the picture the places are worked out in.
render::Size boxes_picture(const Surface& surface, const BoxScale& boxes) {
    return boxes.factor > 1 ? boxes.picture : surface.pixels().size();
}

// A place on the boxes' picture, on the whole one.
HintPlace on_whole(const HintPlace& place, const BoxScale& boxes) {
    return boxes.factor > 1 ? HintPlace{boxes.to_whole(place.box), place.factor * boxes.factor} : place;
}

}  // namespace

// The hint at the pointer, and the message at the top.
void draw_hint(Surface& surface, const render::FontSet& fonts, std::string_view text, render::Point at,
               render::Rect about, std::int32_t factor, const BoxScale& boxes, std::int32_t gap) {
    const Hint hint(fonts, text);
    if (boxes.factor > 1) {
        at = boxes.to_box(at);
        about = about.empty() ? about : boxes.to_box(about);
    }
    hint.draw(surface,
              on_whole(tooltip_place(hint.size(), at, about, boxes_picture(surface, boxes), factor, gap), boxes));
}

void draw_message(Surface& surface, const render::FontSet& fonts, std::string_view text,
                  std::span<const render::Rect> about, std::int32_t factor, const BoxScale& boxes) {
    const Hint hint(fonts, text);
    std::vector<render::Rect> free(about.begin(), about.end());
    if (boxes.factor > 1) {
        std::ranges::transform(free, free.begin(), [&](const render::Rect& r) { return boxes.to_box(r); });
    }
    hint.draw(surface, on_whole(message_place(hint.size(), boxes_picture(surface, boxes), free, factor), boxes));
}

// Shows a message for a while.
void ComfortLayer::message(std::string text, std::vector<render::Rect> about) {
    message_about_ = std::move(about);
    OPENMOO2_LOG_DEBUG("ui", "message shown: {} characters", text.size());
    message_ = std::move(text);
    message_ticks_ = std::max(kMessageTicks, static_cast<std::int32_t>(message_.size()) * kMessageLetterTicks);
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

void ComfortLayer::picture_moved(std::optional<render::Point> at) {
    hide_tooltip();
    if (at) {
        pointer_ = *at;
        rest_ = 0;
    }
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
        tooltip_about_ = !tooltip_.empty() && access_look().large_boxes ? thing_at(at_) : render::Rect{};
    }
}

// How far the thing under a point reaches: the points in its row and column that have the same tooltip.
render::Rect ComfortLayer::thing_at(render::Point at) const {
    constexpr std::int32_t kFarthest = 400;
    const auto reach = [&](std::int32_t dx, std::int32_t dy) {
        std::int32_t n = 0;
        while (n < kFarthest && source_({at.x + dx * (n + 1), at.y + dy * (n + 1)}) == tooltip_) {
            ++n;
        }
        return n;
    };
    const std::int32_t left = reach(-1, 0), up = reach(0, -1);
    return {at.x - left, at.y - up, left + reach(1, 0) + 1, up + reach(0, 1) + 1};
}

// Draws both over the screen.
void ComfortLayer::draw(Surface& surface, const BoxScale& boxes, std::int32_t gap) const {
    if (!fonts_) {
        return;
    }
    const std::int32_t factor = access_look().large_boxes ? larger_hint(boxes_picture(surface, boxes)) : 1;
    if (!tooltip_.empty()) {
        draw_hint(surface, *fonts_, tooltip_, at_, tooltip_about_, factor, boxes, gap);
    }
    if (!message_.empty()) {
        draw_message(surface, *fonts_, message_, message_about_, factor, boxes);
    }
}

}  // namespace openmoo2::ui
