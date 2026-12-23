// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/galaxy_settings_screen.hpp"

#include <algorithm>
#include <utility>

#include "openmoo2/core/log.hpp"
#include "openmoo2/ui/rules_screen.hpp"

namespace openmoo2::ui {
namespace {

// Places of the rows, steps, buttons and help text.
constexpr std::int32_t kNameX = 58;
constexpr std::int32_t kStepX = 232;
constexpr std::int32_t kStepsWidth = 366;  // a row's steps share it: three as wide as 122 pixels, four narrower
constexpr std::int32_t kRowTop = 56;
constexpr std::int32_t kRowPitch = 28;
constexpr std::int32_t kRowHeight = 18;
constexpr std::int32_t kLabelOffset = 20;
constexpr std::int32_t kHelpTop = 343;
constexpr std::int32_t kHelpPitch = 13;
constexpr std::int32_t kHelpWidth = 528;
constexpr std::size_t kHelpLines = 6;
constexpr render::Point kNameBarAt{131, 0};
constexpr render::Point kTitleAt{321, 15};

// Texts of the Remake in both languages.
constexpr Bilingual kTitle{"Galaxy", "Galaxie"};
constexpr Bilingual kBack{"Back", "Zurück"};
constexpr Bilingual kOriginal{"Original", "Original"};
constexpr Bilingual kAccept{"Accept", "Weiter"};

}  // namespace

// Rectangles of a setting's row, a step and a button.
render::Rect galaxy_row_rect(std::size_t setting) noexcept {
    return {kNameX - 2, kRowTop + static_cast<std::int32_t>(setting) * kRowPitch, kStepX + kStepsWidth - kNameX,
            kRowHeight};
}
render::Rect galaxy_step_rect(std::size_t setting, std::size_t step) noexcept {
    const auto count = static_cast<std::int32_t>(std::max<std::size_t>(sim::galaxy_settings()[setting].count, 3));
    const std::int32_t pitch = kStepsWidth / count;
    return {kStepX - 2 + static_cast<std::int32_t>(step) * pitch,
            kRowTop + static_cast<std::int32_t>(setting) * kRowPitch, pitch - 4, kRowHeight};
}
render::Rect galaxy_button_rect(std::size_t index) noexcept {
    return index == 1 ? console_middle_button() : rules_button_rect(index == 0 ? 0 : 1);
}

// The galaxy settings of a new game, starting from the enabled rule changes.
GalaxySettingsScreen::GalaxySettingsScreen(std::shared_ptr<const ConsoleArt> art, std::vector<std::string> enabled,
                                           Accept accept, Language language)
    : art_(std::move(art)),
      enabled_(std::move(enabled)),
      accept_(std::move(accept)),
      language_(language),
      buttons_({galaxy_button_rect(0), galaxy_button_rect(1), galaxy_button_rect(2)}),
      sides_(
          [this](Surface& s) {
              if (art_) {
                  s.set_palette(art_->palette);
                  NativePainter(s, art_->palette, art_->fonts.get()).image(art_->backdrop, {0, 0});
              }
          },
          [](const render::Framebuffer8& bare, std::int32_t width) { return make_wide_pipe_frame(bare, width); },
          {galaxy_button_rect(0), galaxy_button_rect(2)}) {
    std::sort(enabled_.begin(), enabled_.end());
}

// Chooses a step of one setting.
void GalaxySettingsScreen::set_step(std::size_t setting, std::size_t step) {
    const auto settings = sim::galaxy_settings();
    if (setting < settings.size() && step < settings[setting].count) {
        sim::set_galaxy_setting(enabled_, settings[setting], step);
        OPENMOO2_LOG_DEBUG("ui", "galaxy settings: setting {} step {}", setting, step);
        cursor_ = setting;
    }
}

// Back to the original's values.
void GalaxySettingsScreen::reset() {
    OPENMOO2_LOG_TRACE("ui", "galaxy settings: all back to the original");
    for (const sim::GalaxySetting& s : sim::galaxy_settings()) {
        sim::set_galaxy_setting(enabled_, s, s.original());
    }
}

// The step or row under a point.
std::optional<GalaxySettingsScreen::Place> GalaxySettingsScreen::place_at(render::Point p) const noexcept {
    for (std::size_t s = 0; s < sim::galaxy_settings().size(); ++s) {
        for (std::size_t k = 0; k < sim::galaxy_settings()[s].count; ++k) {
            if (galaxy_step_rect(s, k).contains(p)) {
                return Place{s, k};
            }
        }
    }
    return std::nullopt;
}

std::optional<std::size_t> GalaxySettingsScreen::row_at(render::Point p) const noexcept {
    for (std::size_t s = 0; s < sim::galaxy_settings().size(); ++s) {
        if (galaxy_row_rect(s).contains(p)) {
            return s;
        }
    }
    return std::nullopt;
}

// ACCEPT: hands the chosen changes on.
Transition GalaxySettingsScreen::done() const {
    OPENMOO2_LOG_DEBUG("ui", "galaxy settings accepted: {} rule changes enabled", enabled_.size());
    return accept_ ? accept_(enabled_) : Transition::stay();
}

// Opens the help box of a setting.
Transition GalaxySettingsScreen::help_at(std::size_t setting) const {
    if (!art_ || !art_->help) {
        return Transition::stay();
    }
    const sim::GalaxySetting& s = sim::galaxy_settings()[setting];
    const bool de = language_ == Language::german;
    return Transition::push(std::make_unique<HelpBoxScreen>(art_->help, std::string{de ? s.name_de : s.name_en},
                                                            std::string{de ? s.help_de : s.help_en}));
}

// Arrows move and change, Home resets, Enter accepts, Escape goes back.
Transition GalaxySettingsScreen::key(const InputEvent& e) {
    const auto settings = sim::galaxy_settings();
    const std::size_t step = sim::galaxy_setting_step(settings[cursor_], enabled_);
    switch (e.key) {
        case Key::escape:
            OPENMOO2_LOG_DEBUG("ui", "galaxy settings: left by escape");
            return Transition::pop();
        case Key::enter:
            return done();
        case Key::up:
            cursor_ = cursor_ == 0 ? 0 : cursor_ - 1;
            break;
        case Key::down:
            cursor_ = std::min(cursor_ + 1, settings.size() - 1);
            break;
        case Key::left:
            set_step(cursor_, step == 0 ? 0 : step - 1);
            break;
        case Key::right:
            set_step(cursor_, std::min(step + 1, settings[cursor_].count - 1));
            break;
        case Key::space:
            set_step(cursor_, (step + 1) % settings[cursor_].count);
            break;
        case Key::home:
            reset();
            break;
        default:
            break;
    }
    return Transition::stay();
}

// Buttons and clicks; a right click shows help or goes back.
Transition GalaxySettingsScreen::handle(const InputEvent& e) {
    if (e.type == InputEvent::Type::key_down) {
        return key(e);
    }
    const bool button_held = buttons_.active();
    if (const auto clicked = buttons_.handle(e)) {
        if (*clicked == 1) {
            reset();
            OPENMOO2_LOG_DEBUG("ui", "galaxy settings: ORIGINAL pressed");
            return Transition::stay();
        }
        OPENMOO2_LOG_DEBUG("ui", "galaxy settings: button {}", *clicked);
        return *clicked == 0 ? Transition::pop() : done();
    }
    if (button_held || buttons_.active()) {
        return Transition::stay();
    }
    if (e.type == InputEvent::Type::mouse_move) {
        if (const auto row = row_at(e.pos)) {
            cursor_ = *row;
        }
    } else if (e.type == InputEvent::Type::mouse_down && e.button == MouseButton::left) {
        if (const auto place = place_at(e.pos)) {
            set_step(place->setting, place->step);
        } else if (const auto row = row_at(e.pos)) {
            cursor_ = *row;
        }
    } else if (e.type == InputEvent::Type::mouse_down && e.button == MouseButton::right) {
        // On a setting: its help box. Anywhere else: back, as in the original's screens.
        if (const auto row = row_at(e.pos)) {
            cursor_ = *row;
            return help_at(*row);
        }
        OPENMOO2_LOG_DEBUG("ui", "galaxy settings: left by right click");
        return Transition::pop();
    }
    return Transition::stay();
}

// Which sound a click there makes.
ClickSound GalaxySettingsScreen::click_sound(render::Point at) const {
    if (buttons_.at(at)) {
        return ClickSound::button;
    }
    return place_at(at) ? ClickSound::field : ClickSound::none;
}

// Draws the rows, the help of the marked one and the buttons.
void GalaxySettingsScreen::draw(Surface& surface) {
    if (!art_) {
        return;
    }
    const ConsoleArt& art = *art_;
    surface.set_palette(art.palette);
    surface.set_pointer_images(art.pointer_images);
    surface.clear_clip();
    surface.fill(0);
    NativePainter painter(surface, art.palette, art.fonts.get());
    painter.image(art.backdrop, {0, 0});
    painter.image(art.name_bar, kNameBarAt);
    TextLook title = rules_heading_look(art.palette);
    title.outline = 0;
    painter.text(title, kTitleAt, kTitle.in(language_), TextPlace::centre);
    const bool de = language_ == Language::german;
    const auto settings = sim::galaxy_settings();
    for (std::size_t s = 0; s < settings.size(); ++s) {
        const std::int32_t y = galaxy_row_rect(s).y + 2;
        painter.text(rules_option_look(art.palette, true, s == cursor_), {kNameX, y},
                     de ? settings[s].name_de : settings[s].name_en);
        const std::size_t chosen = sim::galaxy_setting_step(settings[s], enabled_);
        for (std::size_t k = 0; k < settings[s].count; ++k) {
            const render::Point box{galaxy_step_rect(s, k).x + 2, y};
            painter.image(art.boxes[k == chosen ? 1 : 0], box);
            painter.text(rules_option_look(art.palette, k == chosen, false), {box.x + kLabelOffset, y},
                         de ? settings[s].steps[k].name_de : settings[s].steps[k].name_en);
        }
    }
    const sim::GalaxySetting& shown = settings[cursor_];
    TextLook head = rules_option_look(art.palette, true, false);
    head.font = 3;
    painter.text(head, {kNameX, kHelpTop}, de ? shown.name_de : shown.name_en);
    const TextLook text = rules_option_look(art.palette, false, false);
    const auto lines = painter.wrap(text, de ? shown.help_de : shown.help_en, kHelpWidth);
    for (std::size_t i = 0; i < lines.size() && i < kHelpLines; ++i) {
        painter.line(text, {kNameX, kHelpTop + kHelpPitch + 3 + static_cast<std::int32_t>(i) * kHelpPitch}, lines[i]);
    }
    draw_console_slot(painter);
    const std::array<Bilingual, 3> labels{kBack, kOriginal, kAccept};
    for (std::size_t i = 0; i < buttons_.count(); ++i) {
        draw_button(painter, art.button, buttons_.rect(i), labels[i].in(language_), buttons_.held() == i, true);
    }
}

}  // namespace openmoo2::ui
