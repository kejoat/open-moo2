// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/campaign_list_screen.hpp"

#include <algorithm>
#include <utility>

#include "openmoo2/core/log.hpp"
#include "openmoo2/ui/tutorial_marks.hpp"

namespace openmoo2::ui {
namespace {

// Places in the panel, in pixels.
constexpr std::int32_t kWide = kCampaignPanel.extra.w;
constexpr std::int32_t kScrollLeft = 344 + (kWide - 106);
constexpr std::int32_t kTextDown = 4, kTextLeft = 38;
constexpr std::int32_t kRuleDown =
    kMetalFirstRow + static_cast<std::int32_t>(kCampaignRowsVisible) * kMetalRowPitch + 5;
constexpr std::int32_t kAboutDown = kRuleDown + 9, kSummaryDown = kAboutDown + 18;
constexpr std::int32_t kSummaryPitch = 14, kSummaryWidth = 318 + (kWide - 106);
constexpr std::size_t kSummaryLines = 7;
constexpr std::int32_t kLevelsDown = kSummaryDown + static_cast<std::int32_t>(kSummaryLines) * kSummaryPitch + 8;
constexpr std::int32_t kRunsDown = kLevelsDown + kMetalRowPitch + 7;
constexpr std::size_t kGoOn = 4, kStations = 5;  // the buttons in the list field
constexpr std::int32_t kLevelPitch = 150, kLevelText = 28;
constexpr std::int32_t kCheckWide = 190, kCheckGap = 12;

constexpr std::array<Bilingual, kCampaignLevels> kLevelNames{
    {{"Easy", "Leicht"}, {"Normal", "Normal"}, {"Hard", "Schwer"}}};

// Text colours as in the other added dialogs.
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
// The check number: as dim, in smaller letters (#1713).
constexpr TextLook kCheck{.font = 1,
                          .shade = {8, 8, 9},
                          .body = {34, 34, 36},
                          .outline = 4,
                          .shade_outline = formats::Vga6{8, 8, 9},
                          .hspace = 1};
constexpr std::size_t kCheckShort = 12;  // signs of the number in the list (S63, #1713)
constexpr TextLook kChosen{.font = 2, .shade = {0, 14, 0}, .body = {18, 36, 14}};

}  // namespace

render::Rect campaign_row_rect(std::size_t visible_row) noexcept {
    const render::Rect list = kCampaignPanel.list();
    return {list.x, kCampaignPanel.at.y + kMetalFirstRow + static_cast<std::int32_t>(visible_row) * kMetalRowPitch,
            kCampaignPanel.at.x + kScrollLeft - 2 - list.x, kMetalRowPitch};
}

render::Rect campaign_level_rect(std::size_t level) noexcept {
    return {kCampaignPanel.at.x + kTextLeft + static_cast<std::int32_t>(level) * kLevelPitch,
            kCampaignPanel.at.y + kLevelsDown, kLevelPitch, kMetalRowPitch};
}

render::Rect campaign_check_rect() noexcept {
    return {kCampaignPanel.at.x + kTextLeft + kSummaryWidth - kCheckWide, kCampaignPanel.at.y + kAboutDown - 2,
            kCheckWide, kSummaryDown - kAboutDown - 2};
}

render::Rect campaign_summary_rect() noexcept {
    return {kCampaignPanel.at.x + kTextLeft, kCampaignPanel.at.y + kSummaryDown, kSummaryWidth,
            static_cast<std::int32_t>(kSummaryLines) * kSummaryPitch};
}

std::string grouped_check_number(std::string_view number, std::size_t digits) {
    constexpr std::size_t kGroup = 4;
    number = number.substr(0, digits);
    std::string out;
    for (std::size_t at = 0; at < number.size(); at += kGroup) {
        out += (at == 0 ? "" : " ") + std::string{number.substr(at, kGroup)};
    }
    return out;
}

render::Rect campaign_button_rect(std::size_t index) noexcept {
    struct Place {
        std::int32_t centre, width;
    };
    constexpr std::array<Place, 6> kPlaces{{{72, 100}, {443, 100}, {317, 132}, {186, 108}, {92, 108}, {216, 120}}};
    const Place& p = kPlaces[std::min<std::size_t>(index, kPlaces.size() - 1)];
    if (index >= kGoOn) {
        render::Rect out = kCampaignPanel.button(p.centre, p.width);
        out.y = kCampaignPanel.at.y + kRunsDown;
        return out;
    }
    return kCampaignPanel.button(p.centre, p.width);
}

CampaignListScreen::CampaignListScreen(std::shared_ptr<const MetalArt> art, std::vector<CampaignRow> rows,
                                       std::string nothing, Language language, Start start)
    : art_(std::move(art)),
      rows_(std::move(rows)),
      nothing_(std::move(nothing)),
      language_(language),
      start_(std::move(start)),
      scroller_({kCampaignPanel.at.x + kScrollLeft, kCampaignPanel.list().y + 2, kScrollBarWidth,
                 kRuleDown - 2 - (kCampaignPanel.list().y - kCampaignPanel.at.y)},
                kCampaignRowsVisible),
      buttons_({campaign_button_rect(0), campaign_button_rect(1), campaign_button_rect(2), campaign_button_rect(3),
                campaign_button_rect(kGoOn), campaign_button_rect(kStations)}) {
    scroller_.set_total(rows_.size());
    enable_buttons();
    if (!rows_.empty()) {
        const auto first = std::ranges::find(rows_, true, &CampaignRow::playable);
        choose(first == rows_.end() ? 0 : static_cast<std::size_t>(first - rows_.begin()));
    }
    OPENMOO2_LOG_DEBUG("ui", "campaign list: opened with {} campaigns", rows_.size());
}

void CampaignListScreen::offer_editor(Editor editor) {
    editor_ = std::move(editor);
    enable_buttons();
}

void CampaignListScreen::offer_runs(Runs runs) {
    runs_ = std::move(runs);
    enable_buttons();
}

// Which buttons have something to do for the chosen campaign.
void CampaignListScreen::enable_buttons() {
    const CampaignRow none{.playable = false};
    const CampaignRow& row = chosen_ ? rows_[*chosen_] : none;
    buttons_.enable(0, row.playable);
    buttons_.enable(2, static_cast<bool>(editor_.make));
    buttons_.enable(3, editor_.change && row.own);
    buttons_.enable(kGoOn, runs_.go_on && !row.stands.empty());
    buttons_.enable(kStations, runs_.stations && row.stations);
}

bool CampaignListScreen::has_button(std::size_t button) const noexcept {
    return button < 2 || (button >= kGoOn ? static_cast<bool>(runs_.go_on) : static_cast<bool>(editor_.make));
}

void CampaignListScreen::choose(std::size_t row) {
    chosen_ = row;
    scroller_.show(row);
    enable_buttons();
    if (tab_button_ && !buttons_.enabled(*tab_button_)) {
        tab_button_.reset();
    }
    // A level this campaign does not have gives way to the next one it has.
    for (std::size_t n = 0; n < kCampaignLevels && !level_open(level_); ++n) {
        level_ = (level_ + 1) % kCampaignLevels;
    }
}

bool CampaignListScreen::level_open(std::size_t level) const noexcept {
    return !chosen_ || rows_[*chosen_].level_later || rows_[*chosen_].levels.at(level);
}

void CampaignListScreen::take_level(std::size_t level) {
    if (level_open(level) && !(chosen_ && rows_[*chosen_].level_later)) {
        level_ = level;
    }
}

Transition CampaignListScreen::start() const {
    if (!chosen_ || !rows_[*chosen_].playable || !start_) {
        return Transition::stay();
    }
    OPENMOO2_LOG_DEBUG("ui", "campaign list: start number {} at level {}", *chosen_, level_);
    return start_(*chosen_, level_);
}

bool CampaignListScreen::has_check() const noexcept {
    return details_ && chosen_ && (!rows_[*chosen_].check.empty() || !rows_[*chosen_].details.empty());
}

Transition CampaignListScreen::read_all() const {
    if (!cut_ || !read_) {
        return Transition::stay();
    }
    return chosen_ ? read_(rows_[*chosen_].title, rows_[*chosen_].summary) : read_({}, nothing_);
}

Transition CampaignListScreen::press(std::size_t button) const {
    switch (button) {
        case 0:
            return start();
        case 2:
            return editor_.make ? editor_.make() : Transition::stay();
        case 3:
            return editor_.change && chosen_ && rows_[*chosen_].own ? editor_.change(*chosen_) : Transition::stay();
        case kGoOn:
            return buttons_.enabled(kGoOn) ? runs_.go_on(*chosen_) : Transition::stay();
        case kStations:
            return buttons_.enabled(kStations) ? runs_.stations(*chosen_) : Transition::stay();
        default:
            return Transition::pop();
    }
}

Transition CampaignListScreen::tick() {
    ++ticks_;
    return Transition::stay();
}

std::optional<std::size_t> CampaignListScreen::row_at(render::Point at) const noexcept {
    for (std::size_t v = 0; v < kCampaignRowsVisible; ++v) {
        const std::size_t i = scroller_.first() + v;
        if (i < rows_.size() && campaign_row_rect(v).contains(at)) {
            return i;
        }
    }
    return std::nullopt;
}

// Keys: arrows choose, 1 to 3 the difficulty, D the check number, R the whole description, W goes on with what was
// begun, S shows its stations, Enter starts, Escape goes back. Tab goes round the buttons, and Enter presses the one it
// is at.
Transition CampaignListScreen::key(const InputEvent& e) {
    switch (e.key) {
        case Key::escape:
            return Transition::pop();
        case Key::enter:
            return press(tab_button_.value_or(0));
        case Key::tab: {
            // In the order they stand in: go on, stations, then start, change, make, back.
            constexpr std::array<std::size_t, 6> kOrder{kGoOn, kStations, 0, 3, 2, 1};
            const std::size_t count = kOrder.size();
            auto at = static_cast<std::size_t>(
                std::ranges::find(kOrder, tab_button_.value_or(e.shift ? kGoOn : std::size_t{1})) - kOrder.begin());
            for (std::size_t n = 0; n < count; ++n) {
                at = (at + (e.shift ? count - 1 : std::size_t{1})) % count;
                if (kOrder[at] < buttons_.count() && buttons_.enabled(kOrder[at])) {
                    tab_button_ = kOrder[at];
                    break;
                }
            }
            return Transition::stay();
        }
        case Key::up:
            if (chosen_ && *chosen_ > 0) {
                choose(*chosen_ - 1);
            }
            break;
        case Key::down:
            if (chosen_ && *chosen_ + 1 < rows_.size()) {
                choose(*chosen_ + 1);
            }
            break;
        case Key::character:
            if (e.character >= '1' && e.character < static_cast<char>('1' + kCampaignLevels)) {
                take_level(static_cast<std::size_t>(e.character - '1'));
            } else if (e.character == 'd' && has_check()) {
                return details_(*chosen_);
            } else if (e.character == 'r') {
                return read_all();
            } else if (e.character == 'w') {
                return press(kGoOn);
            } else if (e.character == 's') {
                return press(kStations);
            }
            break;
        default:
            break;
    }
    return Transition::stay();
}

Transition CampaignListScreen::handle(const InputEvent& e) {
    if (e.type == InputEvent::Type::key_down) {
        return key(e);
    }
    const bool button_held = buttons_.active();
    if (const auto clicked = buttons_.handle(e)) {
        return press(*clicked);
    }
    if (button_held || buttons_.active() || scroller_.handle(e)) {
        return Transition::stay();
    }
    if (e.type != InputEvent::Type::mouse_down) {
        return Transition::stay();
    }
    // The short check number explains itself to either button; a right click anywhere else goes back.
    if ((e.button == MouseButton::left || e.button == MouseButton::right) && has_check() &&
        campaign_check_rect().contains(e.pos)) {
        return details_(*chosen_);
    }
    if (e.button == MouseButton::left && cut_ && campaign_summary_rect().contains(e.pos)) {
        return read_all();
    }
    if (e.button == MouseButton::right) {
        return Transition::pop();
    }
    if (e.button != MouseButton::left) {
        return Transition::stay();
    }
    for (std::size_t l = 0; l < kCampaignLevels; ++l) {
        if (campaign_level_rect(l).contains(e.pos)) {
            take_level(l);
            return Transition::stay();
        }
    }
    if (const auto row = row_at(e.pos)) {
        choose(*row);
    }
    return Transition::stay();
}

ClickSound CampaignListScreen::click_sound(render::Point at) const {
    if (const auto b = buttons_.at(at); b && has_button(*b)) {
        return buttons_.enabled(*b) ? ClickSound::button : ClickSound::none;
    }
    bool field = row_at(at).has_value() || (scroller_.scrolls() && scroller_.bar().contains(at)) ||
                 (has_check() && campaign_check_rect().contains(at)) || (cut_ && campaign_summary_rect().contains(at));
    for (std::size_t l = 0; l < kCampaignLevels; ++l) {
        field = field || campaign_level_rect(l).contains(at);
    }
    return field ? ClickSound::field : ClickSound::none;
}

// The line the keys stand on, for the mark's light.
MarkFields CampaignListScreen::mark_fields() const {
    MarkFields out;
    out.light = MarkLight::orange;
    if (chosen_ && *chosen_ >= scroller_.first() && *chosen_ - scroller_.first() < scroller_.visible()) {
        out.chosen = metal_line(kCampaignPanel, campaign_row_rect(*chosen_ - scroller_.first()), &scroller_);
    }
    return out;
}

void CampaignListScreen::draw(Surface& surface) {
    if (!art_) {
        return;
    }
    surface.clear_clip();
    const MetalArt& art = *art_;
    NativePainter painter(surface, art.palette, art.fonts.get());
    const MetalPanel& panel = kCampaignPanel;
    constexpr Bilingual kTitle{"Campaigns", "Kampagnen"};
    draw_metal_panel(painter, art, panel, kTitle.in(language_), 0);
    draw_metal_rule(painter, art, panel, panel.at.y + kRuleDown);

    // The names.
    const std::int32_t left = panel.at.x + kTextLeft;
    for (std::size_t v = 0; v < kCampaignRowsVisible && scroller_.first() + v < rows_.size(); ++v) {
        const std::size_t i = scroller_.first() + v;
        const render::Rect r = campaign_row_rect(v);
        const TextLook& look = chosen_ == i ? kChosen : rows_[i].playable ? kLabel : kDim;
        painter.text(look, {left, r.y + kTextDown}, shortened(painter, look, rows_[i].title, r.x + r.w - 8 - left));
    }
    draw_scroll_bar(surface, art.scroll, scroller_);

    // The chosen one: who made it, what it is about.
    const auto paragraph = [&](std::string_view text) {
        auto lines = wrap_paragraphs(painter, kLabel, text, kSummaryWidth, true);
        const auto row = [&](std::size_t i) {
            return render::Point{left, panel.at.y + kSummaryDown + static_cast<std::int32_t>(i) * kSummaryPitch};
        };
        cut_ = lines.size() > kSummaryLines;
        if (cut_) {  // the last row says that there is more, and how to read it (#1843)
            lines.resize(kSummaryLines - 1);
            std::string& last = lines.back();
            while (!last.empty() && painter.line_width(kLabel, last + " ...") > kSummaryWidth) {
                last.pop_back();
            }
            last += " ...";
            constexpr Bilingual kMore{"Click here or press R to read all of it.",
                                      "Ein Klick hier oder die Taste R zeigt alles."};
            painter.text(kChosen, row(kSummaryLines - 1), kMore.in(language_));
        }
        for (std::size_t i = 0; i < lines.size(); ++i) {
            painter.line(kLabel, row(i), lines[i]);
        }
    };
    if (chosen_) {
        // Author and version, and at the right the check number, which the longest author must not push away.
        std::int32_t room = kSummaryWidth;
        if (const std::string& number = rows_[*chosen_].check; !number.empty()) {
            constexpr Bilingual kNumber{"Check number ", "Prüfzahl "};
            const std::string shown = std::string{kNumber.in(language_)} + grouped_check_number(number, kCheckShort);
            room -= painter.text(kCheck, {left + kSummaryWidth, panel.at.y + kAboutDown + 2}, shown, TextPlace::right) +
                    kCheckGap;
        } else if (!rows_[*chosen_].details.empty()) {
            constexpr Bilingual kDetails{"Details", "Details"};
            room -= painter.text(kCheck, {left + kSummaryWidth, panel.at.y + kAboutDown + 2}, kDetails.in(language_),
                                 TextPlace::right) +
                    kCheckGap;
        }
        painter.text(kDim, {left, panel.at.y + kAboutDown}, shortened(painter, kDim, rows_[*chosen_].about, room));
        paragraph(rows_[*chosen_].summary);
    } else {
        paragraph(nothing_);
    }

    // The difficulty.
    const bool later = chosen_ && rows_[*chosen_].playable && rows_[*chosen_].level_later;
    if (later) {
        constexpr Bilingual kLater{"You choose the difficulty in the next window.",
                                   "Den Schwierigkeitsgrad wählst du im nächsten Fenster."};
        const render::Rect r = campaign_level_rect(0);
        painter.text(kDim, {r.x, r.y + kTextDown}, kLater.in(language_));
    }
    for (std::size_t l = 0; l < kCampaignLevels && !later; ++l) {
        if (!level_open(l)) {
            continue;  // this campaign has no such level
        }
        const render::Rect r = campaign_level_rect(l);
        painter.lamp(art.switches[l == level_ ? 1 : 0], {r.x, r.y + 3});
        painter.text(l == level_ ? kLabel : kDim, {r.x + kLevelText, r.y + kTextDown}, kLevelNames[l].in(language_));
    }

    // Where the player stands in it, beside the two buttons.
    if (chosen_ && runs_.go_on) {
        constexpr Bilingual kNone{"Not begun yet", "Noch nicht begonnen"};
        constexpr Bilingual kDone{"Played to its end", "Zu Ende gespielt"};
        const CampaignRow& row = rows_[*chosen_];
        const render::Rect last = campaign_button_rect(kStations);
        const std::int32_t from = last.x + last.w + 14;
        const std::string stands{!row.stands.empty() ? std::string_view{row.stands}
                                                     : (row.stations ? kDone : kNone).in(language_)};
        painter.text(row.stands.empty() ? kDim : kLabel, {from, last.y + 6},
                     shortened(painter, kLabel, stands, left + kSummaryWidth - from));
    }

    constexpr std::array<Bilingual, 6> kButtons{{{"Start", "Starten"},
                                                 {"Back", "Zurück"},
                                                 {"Make your own", "Selbst bauen"},
                                                 {"Change", "Ändern"},
                                                 {"Go on", "Weiter"},
                                                 {"Stations", "Stationen"}}};
    for (std::size_t i = 0; i < buttons_.count(); ++i) {
        if (!has_button(i)) {
            continue;
        }
        draw_socket(painter, art, buttons_.rect(i));
        draw_button(painter, art.button, buttons_.rect(i), kButtons[i].in(language_), buttons_.held() == i,
                    buttons_.enabled(i));
        if (tab_button_ == i) {  // Tab is here: the button gets brighter and darker
            draw_tutorial_mark(painter, nullptr, {.kind = TutorialMarkKind::button, .place = buttons_.rect(i)}, ticks_);
        }
    }
}

}  // namespace openmoo2::ui
