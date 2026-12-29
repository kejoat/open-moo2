// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/turn_summary_screen.hpp"

#include <algorithm>
#include <cstdint>
#include <format>
#include <utility>

#include "openmoo2/core/log.hpp"
#include "openmoo2/render/paragraph.hpp"

namespace openmoo2::ui {
namespace {

// Places of the turn summary window.
constexpr std::string_view kArchive = "TURNSUM.LBX";
constexpr render::Point kWindowAt{84, 51};
constexpr render::Point kUpAt{441, 95};
constexpr render::Point kDownAt{441, 353};
constexpr render::Point kCloseAt{242, 374};
constexpr render::Rect kWindowField{84, 51, 381, 343};  // a click outside closes the window
constexpr render::Rect kUpField{441, 95, 11, 15};
constexpr render::Rect kDownField{441, 353, 11, 15};
constexpr render::Rect kCloseField{242, 374, 65, 19};

constexpr std::int32_t kBulletX = 105;
constexpr std::int32_t kTextX = 118;
constexpr std::int32_t kTextWidth = 320;
constexpr std::int32_t kRowLeft = 92;  // the rows' fields (the original's field table)
constexpr std::int32_t kRowRight = 399;
constexpr std::int32_t kListTop = 103;
constexpr std::int32_t kListBottom = 373;
constexpr std::int32_t kRowGap = 8;
// The original counts a row's height in whole tens of its printed height.
constexpr std::int32_t kPrintedLine = 17;
constexpr std::int32_t kHeightStep = 10;
constexpr std::size_t kFont = 4;
constexpr std::string_view kBullet = "^";  // the font's diamond

// Palette indices of the map's palette, darkest first.
constexpr std::array<std::uint8_t, formats::kFontColourSlots> kNormal{0x6E, 0x72, 0x71, 0x71, 0x71, 0x72, 0x72, 0x73};
constexpr std::array<std::uint8_t, formats::kFontColourSlots> kChosen{0x6E, 0x75, 0x74, 0x73, 0x74, 0x74, 0x75, 0x76};

// The style of a row, chosen or not.
render::ParagraphStyle row_style(bool chosen) {
    render::ParagraphStyle style;
    style.font = kFont;
    style.colours.fill(chosen ? kChosen : kNormal);
    style.outline_style = 0;
    return style;
}

}  // namespace

// The window's pictures and fonts.
Expected<std::shared_ptr<const TurnSummaryArt>, std::string> load_turn_summary_art(Assets& assets) {
    auto art = std::make_shared<TurnSummaryArt>();
    auto window = assets.sprite(kArchive, 0, 0);
    if (!window) {
        return Unexpected<std::string>{window.error()};
    }
    art->window = *window;
    const std::array<std::array<std::shared_ptr<const render::Sprite>, 2>*, 3> buttons{&art->arrow_up, &art->arrow_down,
                                                                                       &art->close};
    for (std::size_t b = 0; b < buttons.size(); ++b) {
        for (std::size_t frame = 0; frame < 2; ++frame) {
            auto sprite = assets.sprite(kArchive, b + 1, frame);
            if (!sprite) {
                return Unexpected<std::string>{sprite.error()};
            }
            (*buttons[b])[frame] = *sprite;
        }
    }
    auto fonts = assets.fonts();
    if (!fonts) {
        return Unexpected<std::string>{fonts.error()};
    }
    art->fonts = *fonts;
    return std::shared_ptr<const TurnSummaryArt>{std::move(art)};
}

// Spreads the rows over pages by their height.
std::vector<SummaryRowPlace> place_summary_rows(const std::vector<std::size_t>& line_counts) {
    std::vector<SummaryRowPlace> out;
    int page = 0;
    std::int32_t y = kListTop;
    for (const std::size_t lines : line_counts) {
        const std::int32_t height = static_cast<std::int32_t>(lines) * kPrintedLine / kHeightStep * kHeightStep;
        if (y + height + kRowGap > kListBottom && !out.empty()) {
            ++page;
            y = kListTop;
        }
        out.push_back({page, y, height});
        y += height + kRowGap;
    }
    return out;
}

// Colonists on their way: how many, where to and when.
std::string settler_row(const std::string& planet, int count, int turns, std::int64_t stardate, char date_separator,
                        bool colony_there, Language language) {
    const std::int64_t there = stardate + turns;
    const std::string date = std::format("{}{}{}", there / 10, date_separator, there % 10);
    if (language == Language::german) {
        const std::string when = turns == 1 ? "im nächsten Spielzug" : std::format("in {} Spielzügen", turns);
        return std::format(
            "{} {} {} {}", count, count == 1 ? "Kolonist erreicht" : "Kolonisten erreichen", planet,
            render::utf8_to_font_text(std::format("{} ({}){}.", when, date,
                                                  colony_there ? "" : ", aber deine Kolonie dort gibt es nicht mehr")));
    }
    const std::string when = turns == 1 ? "next turn" : std::format("in {} turns", turns);
    return std::format("{} {} {} {} ({}){}.", count, count == 1 ? "colonist reaches" : "colonists reach", planet, when,
                       date, colony_there ? "" : ", but your colony there is gone");
}

// The turn summary; `open_row` is called for a clicked row.
TurnSummaryScreen::TurnSummaryScreen(std::shared_ptr<const TurnSummaryArt> art, std::vector<std::string> rows,
                                     RowHandler open_row)
    : art_(std::move(art)), rows_(std::move(rows)), open_row_(std::move(open_row)) {
    std::vector<std::size_t> lines;
    for (const std::string& row : rows_) {
        lines.push_back(
            art_ && art_->fonts
                ? std::max<std::size_t>(
                      1, render::layout_paragraph(*art_->fonts, row_style(false), row, kTextWidth).lines.size())
                : 1);
    }
    places_ = place_summary_rows(lines);
    OPENMOO2_LOG_DEBUG("ui", "turn summary: opened with {} rows", rows_.size());
}

// The row under a point on the page shown.
std::optional<std::size_t> TurnSummaryScreen::row_at(render::Point at) const {
    if (at.x < kRowLeft || at.x > kRowRight) {
        return std::nullopt;
    }
    for (std::size_t i = 0; i < places_.size(); ++i) {
        if (places_[i].page == page_ && at.y >= places_[i].y && at.y < places_[i].y + places_[i].height) {
            return i;
        }
    }
    return std::nullopt;
}

// Pages back or forth, stopping at the ends.
void TurnSummaryScreen::turn_page(int step) {
    page_ = std::clamp(page_ + step, 0, pages() - 1);
    // The arrow is gone on the last page that way: its mark goes to the other one, never to CLOSE.
    if (page_ == (step > 0 ? pages() - 1 : 0) && pages() > 1 &&
        marked_name() == MarkFields::button_name(step > 0 ? kDownField : kUpField)) {
        set_marked(0, MarkFields::button_name(step > 0 ? kUpField : kDownField));
    }
    OPENMOO2_LOG_DEBUG("ui", "turn summary: page {} of {}", page_ + 1, pages());
}

// The fields that act when the button is let go.
std::vector<HeldButton> TurnSummaryScreen::held_buttons() const {
    if (!art_) {
        return {};
    }
    std::vector<HeldButton> out;
    if (page_ > 0) {  // an arrow without a page there is switched off (verified in the field table)
        out.push_back(held_button(art_->arrow_up[1], {kUpField.x, kUpField.y}));
    }
    if (page_ + 1 < pages()) {
        out.push_back(held_button(art_->arrow_down[1], {kDownField.x, kDownField.y}));
    }
    out.push_back(held_button(art_->close[1], {kCloseField.x, kCloseField.y}));
    // The rows and the picture around the window have fields without a picture: they act on the release too.
    for (std::size_t i = 0; i < rows_.size(); ++i) {
        if (places_[i].page == page_) {
            out.push_back({.field = {kRowLeft, places_[i].y, kRowRight - kRowLeft + 1, places_[i].height}});
        }
    }
    constexpr std::int32_t kFar = 4000;  // a larger canvas too
    out.push_back({.field = {-kFar, -kFar, kFar + kWindowField.x, 2 * kFar}});
    out.push_back({.field = {kWindowField.x + kWindowField.w, -kFar, kFar, 2 * kFar}});
    out.push_back({.field = {-kFar, -kFar, 2 * kFar, kFar + kWindowField.y}});
    out.push_back({.field = {-kFar, kWindowField.y + kWindowField.h, 2 * kFar, kFar}});
    return out;
}

MarkFields TurnSummaryScreen::mark_fields() const {
    // As wide as the text, which is wider than the field of its row; the middle lies in the field.
    constexpr std::int32_t kLeft = kBulletX - 5;
    // The line in the dark field of the window, with half of the space to its neighbours; beside an arrow it ends
    // there. Both arrows are painted on the window, also when there is only one page.
    constexpr std::int32_t kFieldLeft = 92, kFieldRight = 456, kRoom = 3;
    const auto line = [&](const SummaryRowPlace& row) {
        render::Rect r{kFieldLeft, row.y - kRoom, kFieldRight - kFieldLeft, row.height + 2 * kRoom};
        const bool arrow = !render::intersect(r, kUpField).empty() || !render::intersect(r, kDownField).empty();
        r.w = arrow ? kUpField.x - kFieldLeft : r.w;
        return r;
    };
    MarkFields out;
    out.light = MarkLight::green;
    for (std::size_t i = 0; i < rows_.size(); ++i) {
        if (places_[i].page == page_) {
            out.add({kLeft, places_[i].y, kTextX + kTextWidth + 2 - kLeft, places_[i].height},
                    static_cast<std::int64_t>(i));
            out.lit_rows.push_back(line(places_[i]));
        }
    }
    if (page_ > 0) {
        out.page_up = kUpField;
        out.add_step(kUpField);
    }
    if (page_ + 1 < pages()) {
        out.page_down = kDownField;
        out.add_step(kDownField);
    }
    out.add_button(kCloseField);
    return out;
}

// Escape, paging keys and wheel; clicks: close, arrows, a row.
Transition TurnSummaryScreen::handle(const InputEvent& event) {
    switch (event.type) {
        case InputEvent::Type::key_down:
            if (event.key == Key::escape) {
                OPENMOO2_LOG_DEBUG("ui", "turn summary: closed by escape");
                return Transition::pop();
            }
            if (event.key == Key::page_up || event.key == Key::up) {
                turn_page(-1);
            } else if (event.key == Key::page_down || event.key == Key::down) {
                turn_page(1);
            }
            return Transition::stay();
        case InputEvent::Type::mouse_wheel:
            turn_page(event.wheel > 0 ? -1 : 1);
            return Transition::stay();
        case InputEvent::Type::mouse_move:
            if (const auto row = row_at(event.pos)) {
                chosen_ = *row;
            }
            return Transition::stay();
        case InputEvent::Type::mouse_down:
            break;
        default:
            return Transition::stay();
    }
    if (event.button != MouseButton::left) {
        return Transition::stay();
    }
    if (kCloseField.contains(event.pos) || !kWindowField.contains(event.pos)) {
        OPENMOO2_LOG_DEBUG("ui", "turn summary: closed by click");
        return Transition::pop();
    }
    if (kUpField.contains(event.pos)) {
        turn_page(-1);
    } else if (kDownField.contains(event.pos)) {
        turn_page(1);
    } else if (const auto row = row_at(event.pos)) {
        chosen_ = *row;
        if (open_row_) {
            OPENMOO2_LOG_DEBUG("ui", "turn summary: row {} opened", *row);
            return open_row_(*row);
        }
    }
    return Transition::stay();
}

void TurnSummaryScreen::draw(Surface& surface) {
    if (!art_) {
        return;
    }
    surface.clear_clip();
    const auto put = [&surface](const std::shared_ptr<const render::Sprite>& sprite, render::Point at) {
        if (sprite) {
            surface.draw(*sprite, at);
        }
    };
    put(art_->window, kWindowAt);
    put(art_->arrow_up[0], kUpAt);
    put(art_->arrow_down[0], kDownAt);
    put(art_->close[0], kCloseAt);
    if (!art_->fonts) {
        return;
    }
    for (std::size_t i = 0; i < rows_.size(); ++i) {
        if (places_[i].page != page_) {
            continue;
        }
        const render::ParagraphStyle style = row_style(i == chosen_);
        render::TextStyle bullet;
        bullet.font = style.font;
        bullet.colours = style.colours[0];
        bullet.outline_style = 0;
        render::draw_text(surface.pixels(), *art_->fonts, bullet, {kBulletX, places_[i].y}, kBullet, nullptr);
        render::draw_paragraph(surface.pixels(), *art_->fonts,
                               render::layout_paragraph(*art_->fonts, style, rows_[i], kTextWidth),
                               {kTextX, places_[i].y}, nullptr);
    }
}

}  // namespace openmoo2::ui
