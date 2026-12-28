// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/campaign_stations_screen.hpp"

#include <algorithm>
#include <array>
#include <utility>

#include "openmoo2/core/log.hpp"
#include "openmoo2/ui/campaign_list_screen.hpp"

namespace openmoo2::ui {
namespace {

// Places in the panel, which is the one of the list of campaigns, in pixels.
constexpr MetalPanel kPanel = kCampaignPanel;
constexpr std::int32_t kWide = kPanel.extra.w - 106;
constexpr std::int32_t kScrollLeft = 344 + kWide, kTextWidth = 318 + kWide;
constexpr std::int32_t kTextDown = 4, kTextLeft = 38, kIndent = 14, kDateRoom = 120;
constexpr std::int32_t kRuleDown = kMetalFirstRow + static_cast<std::int32_t>(kStationRowsVisible) * kMetalRowPitch + 5;
constexpr std::int32_t kAboutDown = kRuleDown + 9, kAboutPitch = 14;
constexpr std::size_t kAboutLines = 9;  // with the one that says what the button does

constexpr TextLook kLabel{.font = 2,
                          .shade = {15, 5, 0},
                          .body = {63, 34, 0},
                          .outline = 4,
                          .shade_outline = formats::Vga6{15, 5, 0},
                          .hspace = 1};
constexpr TextLook kDim{.font = 2,
                        .shade = {8, 8, 9},
                        .body = {34, 34, 36},
                        .outline = 4,
                        .shade_outline = formats::Vga6{8, 8, 9},
                        .hspace = 1};
constexpr TextLook kChosen{.font = 2, .shade = {0, 14, 0}, .body = {18, 36, 14}};

}  // namespace

render::Rect station_row_rect(std::size_t visible_row) noexcept {
    const render::Rect list = kPanel.list();
    return {list.x, kPanel.at.y + kMetalFirstRow + static_cast<std::int32_t>(visible_row) * kMetalRowPitch,
            kPanel.at.x + kScrollLeft - 2 - list.x, kMetalRowPitch};
}

render::Rect station_button_rect(std::size_t index) noexcept {
    return index == 0 ? kPanel.button(122, 200) : kPanel.button(443, 100);
}

CampaignStationsScreen::CampaignStationsScreen(std::shared_ptr<const MetalArt> art, std::string title,
                                               std::vector<StationRow> rows, Language language, Take take)
    : art_(std::move(art)),
      title_(std::move(title)),
      rows_(std::move(rows)),
      language_(language),
      take_(std::move(take)),
      scroller_({kPanel.at.x + kScrollLeft, kPanel.list().y + 2, kScrollBarWidth,
                 kRuleDown - 2 - (kPanel.list().y - kPanel.at.y)},
                kStationRowsVisible),
      buttons_({station_button_rect(0), station_button_rect(1)}) {
    scroller_.set_total(rows_.size());
    buttons_.enable(0, !rows_.empty());
    OPENMOO2_LOG_DEBUG("ui", "campaign stations: opened with {} lines", rows_.size());
}

void CampaignStationsScreen::choose(std::size_t row) {
    chosen_ = row;
    scroller_.show(row);
}

Transition CampaignStationsScreen::press(std::size_t button) const {
    if (button != 0) {
        return Transition::pop();
    }
    if (rows_.empty() || !take_) {
        return Transition::stay();
    }
    OPENMOO2_LOG_DEBUG("ui", "campaign stations: line {} taken", chosen_);
    return take_(chosen_);
}

std::optional<std::size_t> CampaignStationsScreen::row_at(render::Point at) const noexcept {
    for (std::size_t v = 0; v < kStationRowsVisible; ++v) {
        if (scroller_.first() + v < rows_.size() && station_row_rect(v).contains(at)) {
            return scroller_.first() + v;
        }
    }
    return std::nullopt;
}

// Keys: arrows choose, Enter takes the chosen one, Escape goes back.
Transition CampaignStationsScreen::handle(const InputEvent& e) {
    if (e.type == InputEvent::Type::key_down) {
        switch (e.key) {
            case Key::escape:
                return Transition::pop();
            case Key::enter:
                return press(0);
            case Key::up:
                if (chosen_ > 0) {
                    choose(chosen_ - 1);
                }
                break;
            case Key::down:
                if (chosen_ + 1 < rows_.size()) {
                    choose(chosen_ + 1);
                }
                break;
            default:
                break;
        }
        return Transition::stay();
    }
    const bool button_held = buttons_.active();
    if (const auto clicked = buttons_.handle(e)) {
        return press(*clicked);
    }
    if (button_held || buttons_.active() || scroller_.handle(e) || e.type != InputEvent::Type::mouse_down) {
        return Transition::stay();
    }
    if (e.button == MouseButton::right) {
        return Transition::pop();
    }
    if (const auto row = row_at(e.pos); row && e.button == MouseButton::left) {
        choose(*row);
    }
    return Transition::stay();
}

ClickSound CampaignStationsScreen::click_sound(render::Point at) const {
    if (const auto b = buttons_.at(at)) {
        return buttons_.enabled(*b) ? ClickSound::button : ClickSound::none;
    }
    return row_at(at) || (scroller_.scrolls() && scroller_.bar().contains(at)) ? ClickSound::field : ClickSound::none;
}

// The line the keys stand on, for the mark's light.
MarkFields CampaignStationsScreen::mark_fields() const {
    MarkFields out;
    out.light = MarkLight::orange;
    if (!rows_.empty() && chosen_ >= scroller_.first() && chosen_ - scroller_.first() < scroller_.visible()) {
        out.chosen = metal_line(kPanel, station_row_rect(chosen_ - scroller_.first()), &scroller_);
    }
    return out;
}

void CampaignStationsScreen::draw(Surface& surface) {
    if (!art_) {
        return;
    }
    surface.clear_clip();
    const MetalArt& art = *art_;
    NativePainter painter(surface, art.palette, art.fonts.get());
    draw_metal_panel(painter, art, kPanel, title_, 0);
    draw_metal_rule(painter, art, kPanel, kPanel.at.y + kRuleDown);

    // Where a run stands, and its stations a little further right.
    const std::int32_t left = kPanel.at.x + kTextLeft;
    for (std::size_t v = 0; v < kStationRowsVisible && scroller_.first() + v < rows_.size(); ++v) {
        const std::size_t i = scroller_.first() + v;
        const StationRow& row = rows_[i];
        const render::Rect r = station_row_rect(v);
        const TextLook& look = chosen_ == i ? kChosen : row.go_on ? kLabel : kDim;
        const std::int32_t from = left + (row.go_on ? 0 : kIndent);
        const std::int32_t right = r.x + r.w - 8;
        if (!row.date.empty()) {
            painter.text(look, {right, r.y + kTextDown}, row.date, TextPlace::right);
        }
        painter.text(look, {from, r.y + kTextDown},
                     shortened(painter, look, row.title, right - from - (row.date.empty() ? 0 : kDateRoom)));
    }
    draw_scroll_bar(surface, art.scroll, scroller_);

    // What the button does with the chosen one, then what is behind the player there.
    constexpr Bilingual kAgain{"A new run begins here. What you have played stays as it is.",
                               "Hier beginnt ein neuer Lauf. Was du gespielt hast, bleibt."};
    constexpr Bilingual kHere{"This is where you left the story. It goes on here.",
                              "Hier hast du die Geschichte verlassen. Hier geht sie weiter."};
    const bool go_on = !rows_.empty() && rows_[chosen_].go_on;
    if (!rows_.empty()) {
        std::vector<std::string> lines = wrap_paragraphs(painter, kLabel, rows_[chosen_].about, kTextWidth, true);
        if (lines.size() + 1 > kAboutLines) {  // the last ones count most
            lines.erase(lines.begin(), lines.end() - static_cast<std::ptrdiff_t>(kAboutLines - 2));
            lines.insert(lines.begin(), "...");
        }
        std::int32_t y = kPanel.at.y + kAboutDown;
        painter.text(kChosen, {left, y}, (go_on ? kHere : kAgain).in(language_));
        for (const std::string& line : lines) {
            y += kAboutPitch;
            painter.line(kLabel, {left, y}, line);
        }
    }

    constexpr Bilingual kStart{"Start again here", "Hier neu beginnen"}, kGoOn{"Go on", "Weiterspielen"},
        kBack{"Back", "Zurück"};
    for (std::size_t i = 0; i < buttons_.count(); ++i) {
        const Bilingual& word = i == 1 ? kBack : go_on ? kGoOn : kStart;
        draw_socket(painter, art, buttons_.rect(i));
        draw_button(painter, art.button, buttons_.rect(i), word.in(language_), buttons_.held() == i,
                    buttons_.enabled(i));
    }
}

}  // namespace openmoo2::ui
