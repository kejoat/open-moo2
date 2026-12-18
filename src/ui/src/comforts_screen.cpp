// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/comforts_screen.hpp"

#include <algorithm>
#include <string>

#include "openmoo2/ui/wrapped_text.hpp"

namespace openmoo2::ui {
namespace {

// The same look as the first page of the settings (settings_screen.cpp).
enum Colour : std::uint8_t {
    kBackdrop = 0,
    kPanel = 1,
    kBorder = 2,
    kText = 3,
    kTextDim = 4,
    kFocus = 5,
    kTrack = 6,
    kFill = 7,
    kButton = 8,
    kAccent = 9,
    kStarDim = 10,
};

constexpr std::size_t kFont = 3;
constexpr render::Rect kPanelRect{100, 14, 440, 452};
constexpr int kRowTop = 58;
constexpr int kRowPitch = 21;
constexpr int kLabelX = 120;
constexpr int kValueX = 452;
constexpr render::Rect kBack{255, 424, 130, 28};
constexpr int kHelpY = 386;
constexpr int kHelpWidth = 400;

bool heading(const ComfortRow& row) noexcept {
    return row.kind == ComfortRow::Kind::heading;
}

bool* flag_of(ComfortSettings& v, const ComfortRow& row) noexcept {
    switch (row.kind) {
        case ComfortRow::Kind::comfort:
            return &(v.comforts.*(kComfortFlags[row.index].member));
        case ComfortRow::Kind::overlay:
            return &(v.overlays.*(kMoreOverlayFlags[row.index].member));
        default:
            return nullptr;
    }
}

}  // namespace

std::vector<ComfortRow> comfort_rows() {
    std::vector<ComfortRow> rows;
    rows.push_back({ComfortRow::Kind::heading, 0});
    for (std::size_t i = 0; i < kComfortFlags.size(); ++i) {
        rows.push_back({ComfortRow::Kind::comfort, i});
    }
    rows.push_back({ComfortRow::Kind::autosave_slots, 0});
    rows.push_back({ComfortRow::Kind::heading, 1});
    for (std::size_t i = 0; i < kMoreOverlayFlags.size(); ++i) {
        rows.push_back({ComfortRow::Kind::overlay, i});
    }
    return rows;
}

std::string_view comfort_row_label(const ComfortRow& row, Language language) noexcept {
    const bool de = language == Language::german;
    switch (row.kind) {
        case ComfortRow::Kind::heading:
            return row.index == 0 ? (de ? "Bedienung" : "Controls")
                                  : (de ? "Zusätzliche Anzeigen" : "More information on the screens");
        case ComfortRow::Kind::comfort:
            return de ? kComfortFlags[row.index].german : kComfortFlags[row.index].english;
        case ComfortRow::Kind::overlay:
            return de ? kMoreOverlayFlags[row.index].german : kMoreOverlayFlags[row.index].english;
        case ComfortRow::Kind::autosave_slots:
            return de ? "Anzahl automatischer Spielstände" : "Auto-save files to keep";
    }
    return {};
}

std::string_view comfort_row_help(const ComfortRow& row, Language language) noexcept {
    const bool de = language == Language::german;
    switch (row.kind) {
        case ComfortRow::Kind::heading:
            return {};
        case ComfortRow::Kind::comfort:
            return de ? kComfortFlags[row.index].help_german : kComfortFlags[row.index].help_english;
        case ComfortRow::Kind::overlay:
            return de ? kMoreOverlayFlags[row.index].help_german : kMoreOverlayFlags[row.index].help_english;
        case ComfortRow::Kind::autosave_slots:
            return de ? "So viele Runden hält \"Automatisch speichern\" zurück; der älteste Stand wird ersetzt."
                      : "How many turns \"Auto-save every turn\" keeps; the oldest file is replaced.";
    }
    return {};
}

bool comfort_row_step(ComfortSettings& values, const ComfortRow& row, int direction) noexcept {
    if (row.kind == ComfortRow::Kind::autosave_slots) {
        int& slots = values.comforts.autosave_slots;
        const int next = std::clamp(slots + (direction > 0 ? 1 : -1), kAutosaveSlotsMin, kAutosaveSlotsMax);
        const bool changed = next != slots;
        slots = next;
        return changed;
    }
    bool* flag = flag_of(values, row);
    if (flag == nullptr || *flag == (direction > 0)) {
        return false;
    }
    *flag = direction > 0;
    return true;
}

void comfort_row_toggle(ComfortSettings& values, const ComfortRow& row) noexcept {
    if (row.kind == ComfortRow::Kind::autosave_slots) {
        if (!comfort_row_step(values, row, 1)) {
            values.comforts.autosave_slots = kAutosaveSlotsMin;
        }
    } else if (bool* flag = flag_of(values, row)) {
        *flag = !*flag;
    }
}

ComfortsScreen::ComfortsScreen(std::shared_ptr<const render::FontSet> fonts, ComfortSettings values, Changed changed)
    : fonts_(std::move(fonts)), values_(std::move(values)), changed_(std::move(changed)), rows_(comfort_rows()) {
    select_next(0);
}

render::Rect ComfortsScreen::row_rect(std::size_t index) const noexcept {
    if (index >= rows_.size()) {
        return kBack;
    }
    return {kPanelRect.x + 10, kRowTop + static_cast<int>(index) * kRowPitch, kPanelRect.w - 20, kRowPitch};
}

void ComfortsScreen::select_next(int direction) noexcept {
    const std::size_t count = rows_.size() + 1;
    const std::size_t step = direction < 0 ? count - 1 : 1;
    if (direction != 0) {
        selected_ = (selected_ + step) % count;
    }
    while (selected_ < rows_.size() && heading(rows_[selected_])) {
        selected_ = (selected_ + step) % count;
    }
}

std::optional<std::size_t> ComfortsScreen::row_at(render::Point at) const noexcept {
    for (std::size_t i = 0; i <= rows_.size(); ++i) {
        if (row_rect(i).contains(at) && (i == rows_.size() || !heading(rows_[i]))) {
            return i;
        }
    }
    return std::nullopt;
}

Transition ComfortsScreen::handle(const InputEvent& e) {
    const auto act = [&]() -> Transition {
        if (selected_ >= rows_.size()) {
            return Transition::pop();
        }
        comfort_row_toggle(values_, rows_[selected_]);
        if (changed_) {
            changed_(values_);
        }
        return Transition::stay();
    };
    if (e.type == InputEvent::Type::key_down) {
        switch (e.key) {
            case Key::escape:
                return Transition::pop();
            case Key::up:
                select_next(-1);
                break;
            case Key::down:
            case Key::tab:
                select_next(e.shift ? -1 : 1);
                break;
            case Key::left:
            case Key::right:
                if (selected_ < rows_.size() &&
                    comfort_row_step(values_, rows_[selected_], e.key == Key::right ? 1 : -1) && changed_) {
                    changed_(values_);
                }
                break;
            case Key::enter:
            case Key::space:
                return act();
            default:
                break;
        }
        return Transition::stay();
    }
    const auto row = row_at(e.pos);
    if (e.type == InputEvent::Type::mouse_move && row) {
        selected_ = *row;
    } else if (e.type == InputEvent::Type::mouse_down && e.button == MouseButton::right) {
        return Transition::pop();
    } else if (e.type == InputEvent::Type::mouse_down && e.button == MouseButton::left && row) {
        selected_ = *row;
        return act();
    }
    return Transition::stay();
}

void ComfortsScreen::draw(Surface& s) {
    formats::Vga6Palette pal{};
    const auto set = [&](std::uint8_t i, std::uint8_t r, std::uint8_t g, std::uint8_t b) { pal[i] = {r, g, b}; };
    set(kBackdrop, 2, 3, 8);
    set(kPanel, 6, 8, 16);
    set(kBorder, 22, 30, 50);
    set(kText, 56, 58, 63);
    set(kTextDim, 34, 38, 48);
    set(kFocus, 12, 18, 36);
    set(kTrack, 10, 12, 22);
    set(kFill, 24, 44, 63);
    set(kButton, 14, 20, 38);
    set(kAccent, 63, 52, 20);
    set(kStarDim, 14, 16, 26);
    s.set_palette(pal);
    s.set_pointer_images(nullptr);
    s.clear_clip();
    render::Framebuffer8& fb = s.pixels();
    fb.fill(kBackdrop);
    const render::Size screen = fb.size();
    for (int i = 0; i < 70; ++i) {
        fb.put({(i * 97 + 31) % screen.w, (i * 53 + 17) % screen.h}, i % 5 == 0 ? kText : kStarDim);
    }
    const auto frame = [&](render::Rect r, std::uint8_t c) {
        fb.fill_rect({r.x, r.y, r.w, 1}, c);
        fb.fill_rect({r.x, r.y + r.h - 1, r.w, 1}, c);
        fb.fill_rect({r.x, r.y, 1, r.h}, c);
        fb.fill_rect({r.x + r.w - 1, r.y, 1, r.h}, c);
    };
    fb.fill_rect(kPanelRect, kPanel);
    frame(kPanelRect, kBorder);
    if (!fonts_) {
        return;
    }
    render::TextStyle style;
    style.font = kFont;
    const auto text = [&](render::Point at, std::string_view str, std::uint8_t colour) {
        style.colours.fill(colour);
        render::draw_text(fb, *fonts_, style, at, render::utf8_to_font_text(str), nullptr);
    };
    const auto width = [&](std::string_view str) {
        return render::text_width(*fonts_, style, render::utf8_to_font_text(str));
    };
    const bool de = values_.language == Language::german;
    const std::string_view title = de ? "Komfort" : "Comforts";
    text({kPanelRect.x + (kPanelRect.w - width(title)) / 2, kPanelRect.y + 14}, title, kAccent);
    fb.fill_rect({kPanelRect.x + 20, kPanelRect.y + 38, kPanelRect.w - 40, 1}, kBorder);
    for (std::size_t i = 0; i < rows_.size(); ++i) {
        const ComfortRow& row = rows_[i];
        const render::Rect band = row_rect(i);
        const std::string_view label = comfort_row_label(row, values_.language);
        if (heading(row)) {
            text({kLabelX, band.y + 6}, label, kAccent);
            continue;
        }
        const bool focus = i == selected_;
        if (focus) {
            fb.fill_rect(band, kFocus);
        }
        text({kLabelX + 12, band.y + 5}, label, focus ? kText : kTextDim);
        if (row.kind == ComfortRow::Kind::autosave_slots) {
            text({kValueX + 4, band.y + 5}, std::to_string(values_.comforts.autosave_slots), kText);
            continue;
        }
        const bool on = *flag_of(values_, row);
        const render::Rect box{kValueX, band.y + 3, 14, 14};
        fb.fill_rect(box, kTrack);
        frame(box, focus ? kAccent : kBorder);
        if (on) {
            fb.fill_rect({box.x + 4, box.y + 4, 6, 6}, kFill);
        }
        text({box.x + 24, band.y + 5}, on ? (de ? "An" : "On") : (de ? "Aus" : "Off"), on ? kText : kTextDim);
    }
    if (selected_ < rows_.size()) {
        const std::string help = render::utf8_to_font_text(comfort_row_help(rows_[selected_], values_.language));
        std::int32_t y = kHelpY;
        for (const WrappedLine& line : wrap_text(*fonts_, style, help, kHelpWidth)) {
            std::string joined;
            for (const std::string& word : line.words) {
                joined += joined.empty() ? "" : " ";
                joined += word;
            }
            style.colours.fill(kTextDim);
            render::draw_text(fb, *fonts_, style, {kLabelX, y}, joined, nullptr);
            y += 15;
        }
    }
    const bool back = selected_ >= rows_.size();
    fb.fill_rect(kBack, back ? kFocus : kButton);
    frame(kBack, back ? kAccent : kBorder);
    const std::string_view label = de ? "Zurück" : "Back";
    text({kBack.x + (kBack.w - width(label)) / 2, kBack.y + 7}, label, kText);
}

}  // namespace openmoo2::ui
