// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/mods_screen.hpp"

#include <algorithm>
#include <array>
#include <utility>

#include "openmoo2/core/log.hpp"

namespace openmoo2::ui {
namespace {

// Places in the panel, in pixels.
constexpr std::int32_t kWide = kModsPanel.extra.w;
constexpr std::int32_t kScrollLeft = 344 + (kWide - 106);
constexpr std::int32_t kTextDown = 4, kSwitchLeft = 38, kTitleLeft = 66;
constexpr std::int32_t kRuleDown = kMetalFirstRow + static_cast<std::int32_t>(kModRowsVisible) * kMetalRowPitch + 5;
constexpr std::int32_t kAboutDown = kRuleDown + 9, kLinesDown = kAboutDown + 18;
constexpr std::int32_t kLinePitch = 14, kLineWidth = 318 + (kWide - 106);
constexpr std::size_t kLines = 9;
constexpr std::int32_t kSignsRoom = 170;  // columns the signs of a mod may take
constexpr std::int32_t kCheckWide = 190, kCheckGap = 12;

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
constexpr TextLook kChosen{.font = 2, .shade = {0, 14, 0}, .body = {18, 36, 14}};

constexpr std::array<Bilingual, kModsButtons> kButtonWords{
    {{"Up", "Höher"}, {"Down", "Tiefer"}, {"Details", "Details"}, {"Back", "Zurück"}}};

}  // namespace

render::Rect mod_row_rect(std::size_t visible_row) noexcept {
    const render::Rect list = kModsPanel.list();
    return {list.x, kModsPanel.at.y + kMetalFirstRow + static_cast<std::int32_t>(visible_row) * kMetalRowPitch,
            kModsPanel.at.x + kScrollLeft - 2 - list.x, kMetalRowPitch};
}

render::Rect mod_switch_rect(std::size_t visible_row) noexcept {
    const render::Rect row = mod_row_rect(visible_row);
    return {row.x, row.y, kModsPanel.at.x + kTitleLeft - 4 - row.x, row.h};
}

render::Rect mods_button_rect(ModsButton button) noexcept {
    constexpr std::int32_t kFirst = 88, kPitch = 113, kWidth = 100;
    return kModsPanel.button(kFirst + static_cast<std::int32_t>(button) * kPitch, kWidth);
}

render::Rect mods_text_rect() noexcept {
    return {kModsPanel.at.x + kSwitchLeft, kModsPanel.at.y + kLinesDown, kLineWidth,
            static_cast<std::int32_t>(kLines) * kLinePitch};
}

render::Rect mods_check_rect() noexcept {
    return {kModsPanel.at.x + kSwitchLeft + kLineWidth - kCheckWide, kModsPanel.at.y + kAboutDown - 2, kCheckWide,
            kLinesDown - kAboutDown - 2};
}

ModsScreen::ModsScreen(std::shared_ptr<const MetalArt> art, std::vector<ModRow> rows, std::string nothing,
                       Language language, Actions actions)
    : art_(std::move(art)),
      nothing_(std::move(nothing)),
      language_(language),
      actions_(std::move(actions)),
      scroller_({kModsPanel.at.x + kScrollLeft, kModsPanel.list().y + 2, kScrollBarWidth,
                 kRuleDown - 2 - (kModsPanel.list().y - kModsPanel.at.y)},
                kModRowsVisible),
      buttons_({mods_button_rect(ModsButton::up), mods_button_rect(ModsButton::down),
                mods_button_rect(ModsButton::details), mods_button_rect(ModsButton::back)}) {
    take(std::move(rows));
    OPENMOO2_LOG_DEBUG("ui", "mods: opened with {} mods", rows_.size());
}

// The list anew, with the same row chosen as far as there is one.
void ModsScreen::take(std::vector<ModRow> rows) {
    rows_ = std::move(rows);
    scroller_.set_total(rows_.size());
    if (rows_.empty()) {
        chosen_.reset();
        for (const ModsButton b : {ModsButton::up, ModsButton::down, ModsButton::details}) {
            buttons_.enable(static_cast<std::size_t>(b), false);
        }
        return;
    }
    choose(std::min(chosen_.value_or(0), rows_.size() - 1));
}

// What has become known; list, mark and scroll bar stay where they are.
Transition ModsScreen::tick() {
    if (actions_.later) {
        if (auto rows = actions_.later(); rows && rows->size() == rows_.size()) {
            rows_ = std::move(*rows);
        }
    }
    return Transition::stay();
}

void ModsScreen::choose(std::size_t row) {
    chosen_ = row;
    scroller_.show(row);
    buttons_.enable(static_cast<std::size_t>(ModsButton::up), row > 0);
    buttons_.enable(static_cast<std::size_t>(ModsButton::down), row + 1 < rows_.size());
    buttons_.enable(static_cast<std::size_t>(ModsButton::details), true);
}

Transition ModsScreen::toggle(std::size_t row) {
    choose(row);
    // One that stopped working while it was on can still be switched off.
    if (actions_.toggle && (rows_[row].usable || rows_[row].on)) {
        if (actions_.ask && !rows_[row].on) {
            if (auto question = actions_.ask(row, [this, row] { take(actions_.toggle(row)); })) {
                return std::move(*question);
            }
        }
        take(actions_.toggle(row));
    }
    return Transition::stay();
}

void ModsScreen::move(bool down) {
    if (!chosen_ || !actions_.move || (down ? *chosen_ + 1 >= rows_.size() : *chosen_ == 0)) {
        return;
    }
    const std::size_t to = down ? *chosen_ + 1 : *chosen_ - 1;
    std::vector<ModRow> rows = actions_.move(*chosen_, down);
    chosen_ = to;  // the mark stays on the mod that was moved
    take(std::move(rows));
}

Transition ModsScreen::press(ModsButton button) {
    switch (button) {
        case ModsButton::up:
        case ModsButton::down:
            move(button == ModsButton::down);
            break;
        case ModsButton::details:
            if (chosen_ && art_ && art_->help) {
                return Transition::push(
                    std::make_unique<HelpBoxScreen>(art_->help, rows_[*chosen_].title, rows_[*chosen_].details));
            }
            break;
        case ModsButton::back:
            return Transition::pop();
    }
    return Transition::stay();
}

Transition ModsScreen::read_all() const {
    if (!cut_ || !read_) {
        return Transition::stay();
    }
    return chosen_ ? read_(rows_[*chosen_].title, rows_[*chosen_].text) : read_({}, nothing_);
}

bool ModsScreen::has_check() const noexcept {
    return chosen_ && !rows_[*chosen_].check.empty();
}

std::optional<std::size_t> ModsScreen::row_at(render::Point at) const noexcept {
    for (std::size_t v = 0; v < kModRowsVisible; ++v) {
        const std::size_t i = scroller_.first() + v;
        if (i < rows_.size() && mod_row_rect(v).contains(at)) {
            return i;
        }
    }
    return std::nullopt;
}

// Keys: arrows choose, with Shift they move the mod, as - and + do; Enter or Space switches it, D opens
// its details; Escape goes back.
Transition ModsScreen::key(const InputEvent& e) {
    switch (e.key) {
        case Key::escape:
            return Transition::pop();
        case Key::enter:
        case Key::space:
            if (chosen_) {
                return toggle(*chosen_);
            }
            break;
        case Key::up:
        case Key::down: {
            const bool down = e.key == Key::down;
            if (e.shift) {
                move(down);
            } else if (chosen_ && (down ? *chosen_ + 1 < rows_.size() : *chosen_ > 0)) {
                choose(down ? *chosen_ + 1 : *chosen_ - 1);
            }
            break;
        }
        case Key::character:
            if (e.character == '+' || e.character == '-') {
                move(e.character == '+');
            } else if (e.character == 'r') {
                return read_all();
            } else if (e.character == 'd') {
                return press(ModsButton::details);
            }
            break;
        default:
            break;
    }
    return Transition::stay();
}

Transition ModsScreen::handle(const InputEvent& e) {
    if (e.type == InputEvent::Type::key_down) {
        return key(e);
    }
    const bool button_held = buttons_.active();
    if (const auto clicked = buttons_.handle(e)) {
        return press(static_cast<ModsButton>(*clicked));
    }
    if (button_held || buttons_.active() || scroller_.handle(e) || e.type != InputEvent::Type::mouse_down) {
        return Transition::stay();
    }
    // The short check number opens DETAILS, where the whole one stands, with either button (#1713).
    if ((e.button == MouseButton::left || e.button == MouseButton::right) && has_check() &&
        mods_check_rect().contains(e.pos)) {
        return press(ModsButton::details);
    }
    if (e.button == MouseButton::right) {
        return Transition::pop();
    }
    if (e.button != MouseButton::left) {
        return Transition::stay();
    }
    if (cut_ && mods_text_rect().contains(e.pos)) {
        return read_all();
    }
    if (const auto row = row_at(e.pos)) {
        if (mod_switch_rect(*row - scroller_.first()).contains(e.pos)) {
            return toggle(*row);
        } else {
            choose(*row);
        }
    }
    return Transition::stay();
}

ClickSound ModsScreen::click_sound(render::Point at) const {
    if (const auto b = buttons_.at(at)) {
        return buttons_.enabled(*b) ? ClickSound::button : ClickSound::none;
    }
    const bool field = row_at(at).has_value() || (scroller_.scrolls() && scroller_.bar().contains(at)) ||
                       (has_check() && mods_check_rect().contains(at)) || (cut_ && mods_text_rect().contains(at));
    return field ? ClickSound::field : ClickSound::none;
}

// The line the keys stand on, for the mark's light.
MarkFields ModsScreen::mark_fields() const {
    MarkFields out;
    out.light = MarkLight::orange;
    if (chosen_ && *chosen_ >= scroller_.first() && *chosen_ - scroller_.first() < scroller_.visible()) {
        out.chosen = metal_line(kModsPanel, mod_row_rect(*chosen_ - scroller_.first()), &scroller_);
    }
    return out;
}

void ModsScreen::draw(Surface& surface) {
    if (!art_) {
        return;
    }
    surface.clear_clip();
    const MetalArt& art = *art_;
    NativePainter painter(surface, art.palette, art.fonts.get());
    const MetalPanel& panel = kModsPanel;
    draw_metal_panel(painter, art, panel, "Mods", 0);
    draw_metal_rule(painter, art, panel, panel.at.y + kRuleDown);

    // The switches, the titles and the signs of what is in each.
    const std::int32_t left = panel.at.x + kSwitchLeft;
    for (std::size_t v = 0; v < kModRowsVisible && scroller_.first() + v < rows_.size(); ++v) {
        const std::size_t i = scroller_.first() + v;
        const ModRow& row = rows_[i];
        const render::Rect r = mod_row_rect(v);
        painter.lamp(art.switches[row.on ? 1 : 0], {left, r.y + 3});
        const TextLook& look = chosen_ == i ? kChosen : row.usable ? kLabel : kDim;
        const std::int32_t right = r.x + r.w - 8;
        const std::string signs = shortened(painter, kDim, row.signs, kSignsRoom);
        const std::int32_t taken = painter.text(kDim, {right, r.y + kTextDown}, signs, TextPlace::right);
        const std::int32_t title = panel.at.x + kTitleLeft;
        painter.text(look, {title, r.y + kTextDown}, shortened(painter, look, row.title, right - taken - 10 - title));
    }
    draw_scroll_bar(surface, art.scroll, scroller_);

    // The chosen one: who made it, what it does.
    const auto paragraph = [&](const TextLook& look, std::string_view text) {
        auto lines = wrap_paragraphs(painter, look, text, kLineWidth);
        const auto row = [&](std::size_t i) {
            return render::Point{left, panel.at.y + kLinesDown + static_cast<std::int32_t>(i) * kLinePitch};
        };
        cut_ = lines.size() > kLines;
        if (cut_) {  // the last row says that there is more, and how to read it (#2001)
            lines.resize(kLines - 1);
            std::string& last = lines.back();
            while (!last.empty() && painter.line_width(look, last + " ...") > kLineWidth) {
                last.pop_back();
            }
            last += " ...";
            constexpr Bilingual kMore{"Click here or press R to read all of it.",
                                      "Ein Klick hier oder die Taste R zeigt alles."};
            painter.text(kChosen, row(kLines - 1), kMore.in(language_));
        }
        for (std::size_t i = 0; i < lines.size(); ++i) {
            painter.line(look, row(i), lines[i]);
        }
    };
    if (chosen_) {
        // Author, version and licence, and at the right the check number, which they must not push away.
        std::int32_t room = kLineWidth;
        if (const std::string& number = rows_[*chosen_].check; !number.empty()) {
            constexpr Bilingual kNumber{"Check number ", "Prüfzahl "};
            const std::string shown = std::string{kNumber.in(language_)} + number;
            room -= painter.text(kCheck, {left + kLineWidth, panel.at.y + kAboutDown + 2}, shown, TextPlace::right) +
                    kCheckGap;
        }
        painter.text(kDim, {left, panel.at.y + kAboutDown}, shortened(painter, kDim, rows_[*chosen_].about, room));
        paragraph(kLabel, rows_[*chosen_].text);
    } else {
        paragraph(kLabel, nothing_);
    }

    for (std::size_t i = 0; i < kModsButtons; ++i) {
        draw_socket(painter, art, buttons_.rect(i));
        draw_button(painter, art.button, buttons_.rect(i), kButtonWords[i].in(language_), buttons_.held() == i,
                    buttons_.enabled(i));
    }
}

}  // namespace openmoo2::ui
