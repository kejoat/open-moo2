// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/settings_screen.hpp"

#include <algorithm>
#include <cstdlib>
#include <format>
#include <optional>

#include "openmoo2/ui/comforts_screen.hpp"

namespace openmoo2::ui {
namespace {

// Own palette (6-bit VGA values): index -> colour.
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
constexpr int kRowTop = 60;
constexpr int kRowPitch = 22;
constexpr int kLabelX = 120;
constexpr int kControlX = 290;
constexpr int kTrackWidth = 160;
constexpr int kChoiceWidth = 58;
constexpr int kLanguageWidth = 84;
constexpr int kButtonY = 424;
constexpr int kButtonW = 130;
constexpr int kButtonH = 28;
constexpr int kMoreButtonW = 100;

bool is_slider(SettingsRow r) {
    return r <= SettingsRow::voice_volume;
}
bool is_choice(SettingsRow r) {
    return r == SettingsRow::fade_speed || r == SettingsRow::animation_speed;
}
bool is_language(SettingsRow r) {
    return r == SettingsRow::language;
}
bool is_widescreen(SettingsRow r) {
    return r == SettingsRow::widescreen;
}
bool is_box(SettingsRow r) {
    return r >= SettingsRow::skip_intro && r <= SettingsRow::overlay_list_growth;
}

int& volume_of(ComfortSettings& v, SettingsRow r) {
    return r == SettingsRow::music_volume     ? v.music_volume
           : r == SettingsRow::effects_volume ? v.effects_volume
                                              : v.voice_volume;
}

template <std::size_t N>
bool step_choice(int& value, const std::array<SettingsChoice, N>& choices, int direction) {
    if (direction > 0) {
        for (const SettingsChoice& c : choices) {
            if (c.value > value) {
                value = c.value;
                return true;
            }
        }
    } else {
        for (std::size_t i = N; i-- > 0;) {
            if (choices[i].value < value) {
                value = choices[i].value;
                return true;
            }
        }
    }
    return false;
}

// The listed choice that is closest to a value (what is shown as selected).
template <std::size_t N>
std::size_t nearest_choice(int value, const std::array<SettingsChoice, N>& choices) {
    std::size_t best = 0;
    for (std::size_t i = 1; i < N; ++i) {
        if (std::abs(choices[i].value - value) < std::abs(choices[best].value - value)) {
            best = i;
        }
    }
    return best;
}

bool* flag_of(ComfortSettings& v, SettingsRow r) {
    switch (r) {
        case SettingsRow::skip_intro:
            return &v.skip_intro;
        case SettingsRow::auto_save_every_turn:
            return &v.auto_save_every_turn;
        case SettingsRow::ship_initiative:
            return &v.ship_initiative;
        case SettingsRow::overlay_scan_range:
            return &v.overlays.scan_range;
        case SettingsRow::overlay_colony_badges:
            return &v.overlays.colony_badges;
        case SettingsRow::overlay_fleet_ships:
            return &v.overlays.fleet_ships;
        case SettingsRow::overlay_arrivals:
            return &v.overlays.arrivals;
        case SettingsRow::overlay_list_growth:
            return &v.overlays.list_growth;
        default:
            return &v.video_letterbox;
    }
}

bool inside(const render::Rect& r, render::Point p) {
    return p.x >= r.x && p.y >= r.y && p.x < r.x + r.w && p.y < r.y + r.h;
}

std::string_view row_label(SettingsRow r, Language lang) {
    if (lang == Language::german) {
        switch (r) {
            case SettingsRow::music_volume:
                return "Musiklautstärke";
            case SettingsRow::effects_volume:
                return "Lautstärke der Effekte";
            case SettingsRow::voice_volume:
                return "Sprachlautstärke";
            case SettingsRow::fade_speed:
                return "Überblendungen";
            case SettingsRow::animation_speed:
                return "Animationstempo";
            case SettingsRow::skip_intro:
                return "Intro überspringen";
            case SettingsRow::auto_save_every_turn:
                return "Automatisch speichern";
            case SettingsRow::video_letterbox:
                return "Videos vergrößern";
            case SettingsRow::ship_initiative:
                return "Kampf: Schiffsinitiative";
            case SettingsRow::overlay_scan_range:
                return "Karte: Scanreichweite";
            case SettingsRow::overlay_colony_badges:
                return "Karte: Kolonieanzahl";
            case SettingsRow::overlay_fleet_ships:
                return "Karte: Schiffszahlen";
            case SettingsRow::overlay_arrivals:
                return "Karte: Ankunftsrunden";
            case SettingsRow::overlay_list_growth:
                return "Liste: Wachstum";
            case SettingsRow::widescreen:
                return "Breitbild";
            case SettingsRow::language:
                return "Sprache";
            case SettingsRow::defaults:
                return "Standard";
            case SettingsRow::more:
                return "Mehr...";
            case SettingsRow::close:
                return "Schließen";
        }
        return {};
    }
    switch (r) {
        case SettingsRow::music_volume:
            return "Music volume";
        case SettingsRow::effects_volume:
            return "Sound effects volume";
        case SettingsRow::voice_volume:
            return "Voice volume";
        case SettingsRow::fade_speed:
            return "Screen fades";
        case SettingsRow::animation_speed:
            return "Animation speed";
        case SettingsRow::skip_intro:
            return "Skip the intro videos";
        case SettingsRow::auto_save_every_turn:
            return "Auto-save every turn";
        case SettingsRow::video_letterbox:
            return "Scale up videos";
        case SettingsRow::ship_initiative:
            return "Battle: ship initiative";
        case SettingsRow::overlay_scan_range:
            return "Map: scanner range";
        case SettingsRow::overlay_colony_badges:
            return "Map: colony counts";
        case SettingsRow::overlay_fleet_ships:
            return "Map: fleet ship counts";
        case SettingsRow::overlay_arrivals:
            return "Map: arrival turns";
        case SettingsRow::overlay_list_growth:
            return "List: pop and growth";
        case SettingsRow::widescreen:
            return "Widescreen";
        case SettingsRow::language:
            return "Language";
        case SettingsRow::defaults:
            return "Defaults";
        case SettingsRow::more:
            return "More...";
        case SettingsRow::close:
            return "Close";
    }
    return {};
}

}  // namespace

render::Rect settings_row_rect(SettingsRow row) noexcept {
    const auto i = static_cast<int>(row);
    if (row == SettingsRow::defaults) {
        return {kSettingsPanel.x + 30, kButtonY, kButtonW, kButtonH};
    }
    if (row == SettingsRow::close) {
        return {kSettingsPanel.x + kSettingsPanel.w - 30 - kButtonW, kButtonY, kButtonW, kButtonH};
    }
    if (row == SettingsRow::more) {
        return {kSettingsPanel.x + (kSettingsPanel.w - kMoreButtonW) / 2, kButtonY, kMoreButtonW, kButtonH};
    }
    return {kSettingsPanel.x + 10, kRowTop + i * kRowPitch, kSettingsPanel.w - 20, kRowPitch};
}

render::Rect settings_volume_track() noexcept {
    return {kControlX, 0, kTrackWidth, 0};
}

render::Rect settings_choice_rect(std::size_t index) noexcept {
    return {kControlX + static_cast<int>(index) * kChoiceWidth, 0, kChoiceWidth - 2, 18};
}

render::Rect settings_language_rect(std::size_t index) noexcept {
    return {kControlX + static_cast<int>(index) * kLanguageWidth, 0, kLanguageWidth - 2, 18};
}

bool settings_step(ComfortSettings& values, SettingsRow row, int direction) noexcept {
    if (is_widescreen(row)) {
        const int next = std::clamp(static_cast<int>(values.widescreen) + direction, 0, 2);
        if (next == static_cast<int>(values.widescreen)) {
            return false;
        }
        values.widescreen = static_cast<Widescreen>(next);
        return true;
    }
    if (is_language(row)) {
        const Language want = direction > 0 ? Language::german : Language::english;
        if (values.language == want) {
            return false;
        }
        values.language = want;
        return true;
    }
    if (is_slider(row)) {
        int& v = volume_of(values, row);
        const int next =
            std::clamp(direction > 0 ? (v / kSettingsVolumeStep + 1) * kSettingsVolumeStep
                                     : ((v + kSettingsVolumeStep - 1) / kSettingsVolumeStep - 1) * kSettingsVolumeStep,
                       kVolumeMin, kVolumeMax);
        if (next == v) {
            return false;
        }
        v = next;
        return true;
    }
    if (row == SettingsRow::fade_speed) {
        return step_choice(values.fade_speed, kFadeChoices, direction);
    }
    if (row == SettingsRow::animation_speed) {
        return step_choice(values.animation_speed, kAnimationChoices, direction);
    }
    if (is_box(row)) {
        bool* f = flag_of(values, row);
        const bool want = direction > 0;
        if (*f == want) {
            return false;
        }
        *f = want;
        return true;
    }
    return false;
}

std::optional<SettingsRow> settings_row_at(render::Point at) noexcept {
    for (int i = 0; i < kSettingsRowCount; ++i) {
        const auto row = static_cast<SettingsRow>(i);
        if (inside(settings_row_rect(row), at)) {
            return row;
        }
    }
    return std::nullopt;
}

bool settings_click(ComfortSettings& values, render::Point at) noexcept {
    const std::optional<SettingsRow> row = settings_row_at(at);
    if (!row) {
        return false;
    }
    const render::Rect band = settings_row_rect(*row);
    if (is_slider(*row)) {
        const render::Rect track = settings_volume_track();
        if (at.x < track.x - 4 || at.x > track.x + track.w + 4) {
            return false;
        }
        const int pos = std::clamp(at.x - track.x, 0, track.w);
        const int next = (pos * 100 / track.w + kSettingsVolumeStep / 2) / kSettingsVolumeStep * kSettingsVolumeStep;
        int& v = volume_of(values, *row);
        if (v == next) {
            return false;
        }
        v = next;
        return true;
    }
    if (is_choice(*row)) {
        const std::size_t n = kFadeChoices.size();
        for (std::size_t i = 0; i < n; ++i) {
            render::Rect r = settings_choice_rect(i);
            r.y = band.y + 4;
            if (inside(r, at)) {
                int& v = *row == SettingsRow::fade_speed ? values.fade_speed : values.animation_speed;
                const int next = *row == SettingsRow::fade_speed ? kFadeChoices[i].value : kAnimationChoices[i].value;
                if (v == next) {
                    return false;
                }
                v = next;
                return true;
            }
        }
        return false;
    }
    if (is_widescreen(*row)) {
        for (std::size_t i = 0; i < 3; ++i) {
            render::Rect r = settings_choice_rect(i);
            r.y = band.y + 4;
            if (inside(r, at)) {
                const bool differs = values.widescreen != static_cast<Widescreen>(i);
                values.widescreen = static_cast<Widescreen>(i);
                return differs;
            }
        }
        return false;
    }
    if (is_language(*row)) {
        for (std::size_t i = 0; i < 2; ++i) {
            render::Rect r = settings_language_rect(i);
            r.y = band.y + 4;
            if (inside(r, at)) {
                const Language next = i == 0 ? Language::english : Language::german;
                if (values.language == next) {
                    return false;
                }
                values.language = next;
                return true;
            }
        }
        return false;
    }
    if (is_box(*row)) {
        if (at.x < kControlX - 4 || at.x > kControlX + 120) {
            return false;
        }
        bool* f = flag_of(values, *row);
        *f = !*f;
        return true;
    }
    return false;
}

SettingsScreen::SettingsScreen(std::shared_ptr<const render::FontSet> fonts, ComfortSettings initial,
                               SettingsHandler handler)
    : fonts_(std::move(fonts)), values_(initial), handler_(std::move(handler)) {}

void SettingsScreen::reset_to_defaults() {
    ComfortSettings fresh = default_comfort_settings();
    fresh.language = values_.language;  // the language is not reset: the player would lose the way back
    fresh.last_rules_classic = values_.last_rules_classic;
    fresh.last_rules_remake = values_.last_rules_remake;
    values_ = std::move(fresh);
}

void SettingsScreen::changed() {
    if (handler_) {
        handler_(values_, false);
    }
}

Transition SettingsScreen::close() {
    if (handler_) {
        handler_(values_, true);
    }
    return Transition::pop();
}

// The page of the comforts changes the same values; this screen stays below it and passes every change on.
Transition SettingsScreen::open_more() {
    return Transition::push(std::make_unique<ComfortsScreen>(fonts_, values_, [this](const ComfortSettings& v) {
        values_ = v;
        changed();
    }));
}

Transition SettingsScreen::handle(const InputEvent& e) {
    const auto select_step = [&](int d) {
        const int n = (static_cast<int>(selected_) + d + kSettingsRowCount) % kSettingsRowCount;
        selected_ = static_cast<SettingsRow>(n);
    };
    if (e.type == InputEvent::Type::key_down) {
        switch (e.key) {
            case Key::escape:
                return close();
            case Key::function:
                if (e.number == 10) {
                    return close();
                }
                break;
            case Key::up:
                select_step(-1);
                break;
            case Key::down:
            case Key::tab:
                select_step(1);
                break;
            case Key::left:
            case Key::right:
                if (settings_step(values_, selected_, e.key == Key::right ? 1 : -1)) {
                    changed();
                }
                break;
            case Key::enter:
            case Key::space:
                if (selected_ == SettingsRow::close) {
                    return close();
                }
                if (selected_ == SettingsRow::more) {
                    return open_more();
                }
                if (selected_ == SettingsRow::defaults) {
                    reset_to_defaults();
                    changed();
                } else if (is_box(selected_)) {
                    bool* f = flag_of(values_, selected_);
                    *f = !*f;
                    changed();
                } else if (is_widescreen(selected_)) {
                    if (!settings_step(values_, selected_, 1)) {
                        values_.widescreen = Widescreen::off;
                    }
                    changed();
                } else if (is_language(selected_)) {
                    values_.language = values_.language == Language::german ? Language::english : Language::german;
                    changed();
                } else if (is_choice(selected_)) {
                    // Space cycles; wraps from the last choice to the first.
                    if (!settings_step(values_, selected_, 1)) {
                        (selected_ == SettingsRow::fade_speed ? values_.fade_speed : values_.animation_speed) =
                            selected_ == SettingsRow::fade_speed ? kFadeChoices.front().value
                                                                 : kAnimationChoices.front().value;
                    }
                    changed();
                }
                break;
            default:
                break;
        }
        return Transition::stay();
    }
    if (e.type == InputEvent::Type::mouse_move) {
        if (const auto row = settings_row_at(e.pos)) {
            selected_ = *row;
        }
        if (dragging_ && is_slider(selected_)) {
            ComfortSettings before = values_;
            render::Point p{e.pos.x, settings_row_rect(selected_).y + 4};
            if (settings_click(values_, p) && !(before == values_)) {
                changed();
            }
        }
        return Transition::stay();
    }
    if (e.type == InputEvent::Type::mouse_up) {
        dragging_ = false;
        return Transition::stay();
    }
    if (e.type == InputEvent::Type::mouse_down && e.button == MouseButton::left) {
        const auto row = settings_row_at(e.pos);
        if (!row) {
            return Transition::stay();
        }
        selected_ = *row;
        if (*row == SettingsRow::close) {
            return close();
        }
        if (*row == SettingsRow::more) {
            return open_more();
        }
        if (*row == SettingsRow::defaults) {
            reset_to_defaults();
            changed();
            return Transition::stay();
        }
        dragging_ = is_slider(*row);
        if (settings_click(values_, e.pos)) {
            changed();
        }
    }
    return Transition::stay();
}

void SettingsScreen::draw(Surface& s) {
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
    // A few fixed "stars" behind the panel keep the backdrop from being a flat colour.
    for (int i = 0; i < 70; ++i) {
        const int x = (i * 97 + 31) % 640;
        const int y = (i * 53 + 17) % 480;
        fb.put({x, y}, i % 5 == 0 ? kText : kStarDim);
    }
    fb.fill_rect(kSettingsPanel, kPanel);
    const auto frame = [&](render::Rect r, std::uint8_t c) {
        fb.fill_rect({r.x, r.y, r.w, 1}, c);
        fb.fill_rect({r.x, r.y + r.h - 1, r.w, 1}, c);
        fb.fill_rect({r.x, r.y, 1, r.h}, c);
        fb.fill_rect({r.x + r.w - 1, r.y, 1, r.h}, c);
    };
    frame(kSettingsPanel, kBorder);

    const bool de = values_.language == Language::german;
    // The remake's own texts are UTF-8; the fonts get Latin-1 codes with composed umlauts
    // (render::with_composed_umlauts).
    const auto text = [&](render::Point at, std::string_view str, std::uint8_t colour) {
        render::TextStyle ts;
        ts.font = kFont;
        ts.colours.fill(colour);
        render::draw_text(fb, *fonts_, ts, at, render::utf8_to_font_text(str), nullptr);
    };
    const auto width = [&](std::string_view str) {
        render::TextStyle ts;
        ts.font = kFont;
        return render::text_width(*fonts_, ts, render::utf8_to_font_text(str));
    };
    const std::string_view title = de ? "Einstellungen" : "Settings";
    text({kSettingsPanel.x + (kSettingsPanel.w - width(title)) / 2, kSettingsPanel.y + 14}, title, kAccent);
    fb.fill_rect({kSettingsPanel.x + 20, kSettingsPanel.y + 38, kSettingsPanel.w - 40, 1}, kBorder);

    for (int i = 0; i < kSettingsRowCount; ++i) {
        const auto row = static_cast<SettingsRow>(i);
        const render::Rect band = settings_row_rect(row);
        const bool focus = row == selected_;
        if (row >= SettingsRow::defaults) {
            fb.fill_rect(band, focus ? kFocus : kButton);
            frame(band, focus ? kAccent : kBorder);
            const std::string_view label = row_label(row, values_.language);
            text({band.x + (band.w - width(label)) / 2, band.y + 7}, label, kText);
            continue;
        }
        if (focus) {
            fb.fill_rect(band, kFocus);
        }
        const int ty = band.y + 6;
        text({kLabelX, ty}, row_label(row, values_.language), focus ? kText : kTextDim);
        if (is_slider(row)) {
            const int v = volume_of(values_, row);
            const render::Rect track = settings_volume_track();
            const render::Rect bar{track.x, band.y + 10, track.w, 8};
            fb.fill_rect(bar, kTrack);
            fb.fill_rect({bar.x, bar.y, bar.w * v / 100, bar.h}, kFill);
            fb.fill_rect({bar.x + bar.w * v / 100 - 1, bar.y - 3, 3, bar.h + 6}, kText);
            text({track.x + track.w + 14, ty}, std::format("{}%", v), kText);
        } else if (is_language(row)) {
            static constexpr std::array<std::string_view, 2> kNames{"English", "Deutsch"};
            for (std::size_t c = 0; c < kNames.size(); ++c) {
                render::Rect r = settings_language_rect(c);
                r.y = band.y + 4;
                const bool sel = (c == 1) == (values_.language == Language::german);
                fb.fill_rect(r, sel ? kFill : kTrack);
                text({r.x + (r.w - width(kNames[c])) / 2, r.y + 3}, kNames[c], sel ? kBackdrop : kTextDim);
            }
        } else if (is_widescreen(row)) {
            static constexpr std::array<std::string_view, 3> kNames{"Off", "Crisp", "Fill"};
            static constexpr std::array<std::string_view, 3> kNamesDe{"Aus", "Scharf", "Voll"};
            for (std::size_t c = 0; c < kNames.size(); ++c) {
                render::Rect r = settings_choice_rect(c);
                r.y = band.y + 4;
                const bool sel = values_.widescreen == static_cast<Widescreen>(c);
                const std::string_view label = de ? kNamesDe[c] : kNames[c];
                fb.fill_rect(r, sel ? kFill : kTrack);
                text({r.x + (r.w - width(label)) / 2, r.y + 3}, label, sel ? kBackdrop : kTextDim);
            }
        } else if (is_choice(row)) {
            const bool fade = row == SettingsRow::fade_speed;
            const std::size_t sel = fade ? nearest_choice(values_.fade_speed, kFadeChoices)
                                         : nearest_choice(values_.animation_speed, kAnimationChoices);
            for (std::size_t c = 0; c < kFadeChoices.size(); ++c) {
                render::Rect r = settings_choice_rect(c);
                r.y = band.y + 4;
                static constexpr std::array<std::string_view, 4> kFadeDe{"Aus", "Ruhig", "Normal", "Flott"};
                static constexpr std::array<std::string_view, 4> kAnimationDe{"Ruhig", "Normal", "Flott", "Rasant"};
                const std::string_view label = de ? (fade ? kFadeDe[c] : kAnimationDe[c])
                                                  : (fade ? kFadeChoices[c].label : kAnimationChoices[c].label);
                fb.fill_rect(r, c == sel ? kFill : kTrack);
                text({r.x + (r.w - width(label)) / 2, r.y + 3}, label, c == sel ? kBackdrop : kTextDim);
            }
        } else {
            ComfortSettings copy = values_;
            const bool on = *flag_of(copy, row);
            const render::Rect box{kControlX, band.y + 6, 16, 16};
            fb.fill_rect(box, kTrack);
            frame(box, focus ? kAccent : kBorder);
            if (on) {
                fb.fill_rect({box.x + 4, box.y + 4, 8, 8}, kFill);
            }
            text({box.x + 26, ty}, on ? (de ? "An" : "On") : (de ? "Aus" : "Off"), on ? kText : kTextDim);
        }
    }
    text({kLabelX, kButtonY - 29},
         de ? "Überlagerungen zeigen mehr Informationen und ändern nie ein Ergebnis."
            : "Overlays show more information and never change a result.",
         kTextDim);
    text({kLabelX, kButtonY - 15},
         de ? "Intro und Videogröße gelten ab dem nächsten Start." : "Intro and video scaling apply at the next start.",
         kTextDim);
}

}  // namespace openmoo2::ui
