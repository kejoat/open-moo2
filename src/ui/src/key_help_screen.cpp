// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/key_help_screen.hpp"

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

Transition KeyHelpScreen::handle(const InputEvent& event) {
    if (event.type == InputEvent::Type::key_down || event.type == InputEvent::Type::mouse_down) {
        return Transition::pop();
    }
    return Transition::stay();
}

void KeyHelpScreen::draw(Surface& surface) {
    if (!art_ || !fonts_) {
        return;
    }
    constexpr Bilingual kTitle{"Keys", "Tasten"};
    const NativePainter painter(surface, surface.palette(), fonts_.get());
    render::Point at = draw_help_box(surface, painter, *art_, kTitle.in(language_), lines_.size());
    for (const KeyHelp& line : lines_) {
        painter.text(kHelpBoxText, at,
                     bound_help_keys(Bilingual{line.keys_english, line.keys_german}.in(language_), keys_, language_));
        painter.text(kHelpBoxText, {at.x + kKeyHelpMeaningX, at.y}, Bilingual{line.english, line.german}.in(language_));
        at.y += kHelpBoxPitch;
    }
}

}  // namespace openmoo2::ui
