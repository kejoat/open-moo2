// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/key_help_screen.hpp"

#include <algorithm>

#include "openmoo2/ui/key_map.hpp"
#include "openmoo2/ui/native_look.hpp"

namespace openmoo2::ui {

std::vector<KeyHelp> active_key_help(const ComfortFeatures& on) {
    std::vector<KeyHelp> out;
    for (const KeyHelp& line : key_help()) {
        if (line.on == nullptr || on.*(line.on)) {
            out.push_back(line);
        }
    }
    return out;
}

KeyHelpScreen::KeyHelpScreen(std::shared_ptr<const NoticeBoxArt> art, std::shared_ptr<const render::FontSet> fonts,
                             const ComfortFeatures& on, Language language, const KeyBindings& keys)
    : art_(std::move(art)), fonts_(std::move(fonts)), lines_(active_key_help(on)), keys_(keys), language_(language) {}

void KeyHelpScreen::scroll(std::int32_t rows) noexcept {
    const std::size_t last = lines_.size() > kKeyHelpRows ? lines_.size() - kKeyHelpRows : 0;
    const auto to = static_cast<std::int64_t>(first_) + rows;
    first_ = static_cast<std::size_t>(std::clamp<std::int64_t>(to, 0, static_cast<std::int64_t>(last)));
}

Transition KeyHelpScreen::handle(const InputEvent& event) {
    if (lines_.size() > kKeyHelpRows) {
        constexpr std::int32_t kPage = kKeyHelpRows - 1;
        if (event.type == InputEvent::Type::mouse_wheel) {
            scroll(-event.wheel * ListScroller::kWheelRows);
            return Transition::stay();
        }
        if (event.type == InputEvent::Type::key_down) {
            switch (event.key) {
                case Key::up:
                    scroll(-1);
                    return Transition::stay();
                case Key::down:
                    scroll(1);
                    return Transition::stay();
                case Key::page_up:
                    scroll(-kPage);
                    return Transition::stay();
                case Key::page_down:
                    scroll(kPage);
                    return Transition::stay();
                default:
                    break;
            }
        }
    }
    if (event.type == InputEvent::Type::key_down || event.type == InputEvent::Type::mouse_down) {
        return Transition::pop();
    }
    return Transition::stay();
}

void KeyHelpScreen::draw(Surface& surface) {
    if (!art_ || !fonts_) {
        return;
    }
    constexpr Bilingual kShort{"Keys", "Tasten"};
    constexpr Bilingual kLong{"Keys (wheel, arrows: more)", "Tasten (Mausrad, Pfeile: mehr)"};
    const Bilingual& title = lines_.size() > kKeyHelpRows ? kLong : kShort;
    const std::size_t shown = std::min(lines_.size(), kKeyHelpRows);
    const NativePainter painter(surface, surface.palette(), fonts_.get());
    render::Point at = draw_help_box(surface, painter, *art_, title.in(language_), shown);
    for (const KeyHelp& line : std::span(lines_).subspan(first_, shown)) {
        painter.text(kHelpBoxText, at,
                     bound_help_keys(Bilingual{line.keys_english, line.keys_german}.in(language_), keys_, language_));
        painter.text(kHelpBoxText, {at.x + kKeyHelpMeaningX, at.y}, Bilingual{line.english, line.german}.in(language_));
        at.y += kHelpBoxPitch;
    }
}

}  // namespace openmoo2::ui
