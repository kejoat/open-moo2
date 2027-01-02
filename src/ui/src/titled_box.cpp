// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/titled_box.hpp"

#include <algorithm>
#include <utility>

#include "openmoo2/core/log.hpp"
#include "openmoo2/ui/colour_finder.hpp"
#include "openmoo2/ui/news_screen.hpp"

namespace openmoo2::ui {
namespace {

// Places and fonts of the titled box.
constexpr std::int32_t kMapBoxX = 84;
constexpr std::int32_t kMapTop = 21, kMapHeight = 400, kLeastTop = 5;
constexpr render::Point kTitleAt{190, 11};  // centre column and top, from the box's corner
constexpr std::int32_t kTitleWidth = 380;
constexpr render::Point kBodyAt{20, 42};
constexpr std::int32_t kRankingLeft = 10;  // the first name of the news' ranking, from the text's left edge
constexpr std::int32_t kRowLeft = 45;      // left edge of the rows with two columns
constexpr std::size_t kTitleFont = 5, kSmallestTitleFont = 3;
constexpr std::int32_t kTitleSpacing = 2;

// The largest font and spacing in which the title is narrower than the box.
render::TextStyle fitted_title(const render::FontSet& fonts, std::string_view title) {
    render::TextStyle style;
    style.font = kTitleFont;
    style.hspace = kTitleSpacing;
    while (render::text_width(fonts, style, title) >= kTitleWidth) {
        if (*style.hspace > 1) {
            style.hspace = *style.hspace - 1;
        } else if (style.font > kSmallestTitleFont) {
            --style.font;
            style.hspace = kTitleSpacing;
        } else {
            break;
        }
    }
    return style;
}

// A title of our own as it is printed.
struct OwnTitle {
    render::TextStyle style{};
    std::vector<std::string> lines{};
    bool large = false;
    bool fits = false;
};

// As wide as the text below it: the large letters closer together at most, then the letters of the text.
OwnTitle own_title(const render::FontSet& fonts, const std::string& title) {
    constexpr std::size_t kMostLines = 2;
    OwnTitle out{.lines = {title}, .large = true, .fits = true};
    out.style.font = kTitleFont;
    for (const std::int32_t spacing : {kTitleSpacing, 1}) {
        out.style.hspace = spacing;
        if (render::text_width(fonts, out.style, title) <= kNoticeTextWidth) {
            return out;
        }
    }
    out = {};
    out.style.font = kNoticeFont;
    out.style.outline_style = 0;
    render::ParagraphStyle body;
    body.font = kNoticeFont;
    body.outline_style = 0;
    for (const render::ParagraphLine& line : render::layout_paragraph(fonts, body, title, kNoticeTextWidth).lines) {
        std::string& printed = out.lines.emplace_back();
        for (const render::ParagraphRun& run : line.runs) {
            printed += run.text;
        }
    }
    out.fits = out.lines.size() <= kMostLines && std::ranges::all_of(out.lines, [&](const std::string& line) {
                   return render::text_width(fonts, out.style, line) <= kNoticeTextWidth;
               });
    return out;
}

}  // namespace

// Layout of the box; over the map it stands left of the panel.
NoticeLayout titled_box_layout(std::int32_t text_height, BoxPlace place) noexcept {
    NoticeLayout geo = notice_layout(text_height);
    if (place == BoxPlace::map) {
        const std::int32_t top = std::max(kLeastTop, (kMapHeight - (text_height + kNoticeExtra)) / 2 + kMapTop);
        geo.close_at.x += kMapBoxX - geo.at.x;
        geo.close_at.y += top - geo.at.y;
        geo.at = {kMapBoxX, top};
    }
    return geo;
}

std::string fitting_box_title(const render::FontSet& fonts, std::string title) {
    const auto wide = [&fonts](const std::string& text) { return !own_title(fonts, text).fits; };
    if (!wide(title)) {
        return title;
    }
    while (!title.empty() && wide(title + "...")) {
        title.pop_back();
    }
    return title + "...";
}

namespace {

// The shaded title, centred.
void draw_large_title(Surface& surface, const render::FontSet& fonts,
                      const std::array<std::uint8_t, formats::kFontColourSlots>& ramp, render::Point box,
                      std::string_view title, render::TextStyle style) {
    // The large title letters are shaded: black corners, a dark face and light edges.
    const std::uint8_t black = ColourFinder(surface.palette()).closest({0, 0, 0});
    style.colours = {black, ramp[0], ramp[2], ramp[2], ramp[2], ramp[1], ramp[1], ramp[1]};
    render::draw_text(surface.pixels(), fonts, style,
                      {box.x + kTitleAt.x - render::text_width(fonts, style, title) / 2, box.y + kTitleAt.y}, title,
                      nullptr);
}

}  // namespace

void draw_box_title(Surface& surface, const render::FontSet& fonts,
                    const std::array<std::uint8_t, formats::kFontColourSlots>& ramp, render::Point box,
                    std::string_view title) {
    draw_large_title(surface, fonts, ramp, box, title, fitted_title(fonts, title));
}

void draw_own_box_title(Surface& surface, const render::FontSet& fonts,
                        const std::array<std::uint8_t, formats::kFontColourSlots>& ramp, render::Point box,
                        std::string_view title) {
    OwnTitle own = own_title(fonts, std::string{title});
    if (own.large) {
        draw_large_title(surface, fonts, ramp, box, title, own.style);
        return;
    }
    // The small letters would be a dark shade in the colours of the large ones: they have those of the text.
    own.style.colours = ramp;
    constexpr std::int32_t kSmallPitch = 14, kAlone = 4;
    std::int32_t y = box.y + kTitleAt.y + (own.lines.size() > 1 ? 0 : kAlone);
    for (const std::string& line : own.lines) {
        render::draw_text(surface.pixels(), fonts, own.style,
                          {box.x + kTitleAt.x - render::text_width(fonts, own.style, line) / 2, y}, line, nullptr);
        y += kSmallPitch;
    }
}

// The whole box with flowing text or rows of two columns.
void draw_titled_box(Surface& surface, const NoticeBoxArt& art, const render::FontSet& fonts, std::string_view title,
                     std::string_view text, std::uint8_t text_base, BoxPlace place, std::span<const BoxRow> rows,
                     std::int32_t right, bool cut_names, bool own_title) {
    render::ParagraphStyle body;
    body.font = kNoticeFont;
    body.colours.fill(notice_text_ramp(art, surface, text_base));
    body.outline_style = 0;
    const RankedText parts = ranked_text(text);  // only the news' ranking has more than a headline
    const render::ParagraphLayout layout = render::fitted_paragraph(fonts, body, parts.headline, kNoticeTextWidth);
    const std::size_t lines = rows.empty() ? layout.lines.size() + parts.rows.size() : rows.size();
    const std::int32_t height = static_cast<std::int32_t>(lines) * layout.pitch - 1;
    NoticeLayout geo = titled_box_layout(height, place);
    geo.at.x += right;
    geo.close_at.x += right;
    draw_notice_frame_at(surface, art, geo);
    (own_title ? draw_own_box_title : draw_box_title)(surface, fonts, body.colours[0], geo.at, title);
    if (rows.empty()) {
        const render::Point at{geo.at.x + kBodyAt.x, geo.at.y + kBodyAt.y};
        render::draw_paragraph(surface.pixels(), fonts, layout, at, nullptr);
        render::TextStyle name;
        name.font = kNoticeFont;
        name.colours = body.colours[0];
        draw_ranking(surface.pixels(), fonts, name,
                     {at.x + kRankingLeft, at.y + static_cast<std::int32_t>(layout.lines.size()) * layout.pitch},
                     layout.pitch, parts, cut_names);
        return;
    }
    render::TextStyle cell;
    cell.font = kNoticeFont;
    cell.colours = body.colours[0];
    std::int32_t y = geo.at.y + kBodyAt.y;
    for (const BoxRow& row : rows) {
        render::draw_text(surface.pixels(), fonts, cell, {geo.at.x + kRowLeft, y}, row.label, nullptr);
        render::draw_text(surface.pixels(), fonts, cell,
                          {geo.at.x + row.right - render::text_width(fonts, cell, row.value), y}, row.value, nullptr);
        y += layout.pitch;
    }
}

std::vector<std::string> titled_box_pages(const render::FontSet& fonts, std::string_view text, std::size_t lines) {
    render::ParagraphStyle body;
    body.font = kNoticeFont;
    body.outline_style = 0;
    std::vector<std::string> pages;
    std::string page;
    std::size_t on_page = 0;
    const auto turn_page = [&] {
        if (!page.empty()) {
            pages.push_back(std::exchange(page, {}));
        }
        on_page = 0;
    };
    // Line by line as the author wrote them: each becomes one or more lines of the box.
    for (std::size_t at = 0; at <= text.size();) {
        const std::size_t end = std::min(text.find('\n', at), text.size());
        const std::string_view written = text.substr(at, end - at);
        at = end + 1;
        if (written == "---") {
            turn_page();
            continue;
        }
        const render::ParagraphLayout layout = render::layout_paragraph(fonts, body, written, kNoticeTextWidth);
        for (std::size_t i = 0; i < std::max<std::size_t>(layout.lines.size(), 1); ++i) {
            if (on_page == std::max<std::size_t>(lines, 1)) {
                turn_page();
            }
            page += on_page == 0 ? "" : "\n";
            if (i < layout.lines.size()) {
                for (const render::ParagraphRun& run : layout.lines[i].runs) {
                    page += run.text;
                }
            }
            ++on_page;
        }
    }
    turn_page();
    return pages.empty() ? std::vector<std::string>{std::string{}} : pages;
}

std::vector<std::string> spoken_box_pages(const render::FontSet& fonts, std::string_view text, std::string_view head,
                                          std::size_t lines) {
    std::vector<std::string> pages = titled_box_pages(fonts, text, lines);
    if (head.empty() || pages.size() < 2) {
        return pages;
    }
    render::ParagraphStyle body;
    body.font = kNoticeFont;
    body.outline_style = 0;
    const std::string before = std::string{head} + ":";
    const std::size_t taken = render::layout_paragraph(fonts, body, before, kNoticeTextWidth).lines.size();
    pages = titled_box_pages(fonts, text, lines > taken ? lines - taken : 1);
    for (std::size_t i = 1; i < pages.size(); ++i) {
        pages[i].insert(0, before + "\n");
    }
    return pages;
}

Transition in_my_place(Transition next) {
    if (next.kind == Transition::Kind::push && next.next) {
        const bool out = next.fade_out, in = next.fade_in;
        return Transition::replace(std::move(next.next)).fading(out, in);
    }
    return next.kind == Transition::Kind::restart ? std::move(next) : Transition::pop();
}

// A titled box as a screen.
TitledBoxScreen::TitledBoxScreen(std::shared_ptr<const NoticeBoxArt> art, std::shared_ptr<const render::FontSet> fonts,
                                 std::string title, std::string text, std::uint8_t text_base, BoxPlace place)
    : art_(std::move(art)),
      fonts_(std::move(fonts)),
      title_(std::move(title)),
      text_(std::move(text)),
      text_base_(text_base),
      place_(place) {}

// Any key or click closes, or goes on to the follow-up screen.
Transition TitledBoxScreen::tick() {
    rest_ = std::max(rest_ - 1, 0);
    return Transition::stay();
}

Transition TitledBoxScreen::handle(const InputEvent& event) {
    if (event.type != InputEvent::Type::key_down && event.type != InputEvent::Type::mouse_down) {
        return Transition::stay();
    }
    if (rest_ > 0 && event.type == InputEvent::Type::mouse_down) {
        return Transition::stay();
    }
    if (details_ && ((event.type == InputEvent::Type::mouse_down && event.button == MouseButton::right) ||
                     (event.type == InputEvent::Type::key_down && event.key == Key::character &&
                      (event.character == 'd' || event.character == 'D')))) {
        return in_my_place(details_());
    }
    const bool left = leave_ && event.type == InputEvent::Type::key_down && event.key == Key::escape;
    OPENMOO2_LOG_DEBUG("ui", "titled box: {}", left ? "left" : "closed");
    const std::function<Transition()>& go = left ? leave_ : follow_up_;
    return go ? in_my_place(go()) : Transition::pop();
}

void TitledBoxScreen::draw(Surface& surface) {
    if (!art_ || !fonts_) {
        return;
    }
    draw_titled_box(surface, *art_, *fonts_, title_, text_, text_base_, place_, rows_, 0, cut_names_, own_title_);
}

}  // namespace openmoo2::ui
