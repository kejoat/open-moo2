// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/key_help_screen.hpp"

#include <string>

#include "openmoo2/render/paragraph.hpp"
#include "openmoo2/ui/colour_finder.hpp"

namespace openmoo2::ui {
namespace {

constexpr std::int32_t kTextTop = 33;  // the first text line below the top of the box (draw_notice_box)
constexpr std::int32_t kKeysX = 24;    // the two columns, from the left edge of the box
constexpr std::int32_t kMeaningX = 136;

}  // namespace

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
                             const ComfortFeatures& on, Language language)
    : art_(std::move(art)), fonts_(std::move(fonts)), lines_(active_key_help(on)), language_(language) {}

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
    // An empty notice box of the right height, then the two columns in it.
    const std::string empty_lines(lines_.size() - 1, '\n');
    draw_notice_box(surface, *art_, *fonts_, empty_lines, kNoticeTextBaseMap);
    render::ParagraphStyle probe;
    probe.font = kNoticeFont;
    const std::int32_t pitch = render::layout_paragraph(*fonts_, probe, empty_lines, kNoticeTextWidth).pitch;
    const render::Point at = notice_layout(static_cast<std::int32_t>(lines_.size()) * pitch - 1).at;
    // Readable on every screen: the closest colours of its palette, the keys a little brighter than their meaning.
    const ColourFinder finder(surface.palette());
    render::TextStyle keys;
    keys.font = kNoticeFont;
    keys.colours.fill(finder.closest({56, 57, 60}));
    keys.colours[0] = finder.closest({28, 29, 33});
    render::TextStyle meaning = keys;
    meaning.colours.fill(finder.closest({36, 39, 46}));
    meaning.colours[0] = finder.closest({19, 21, 26});
    const bool german = language_ == Language::german;
    for (std::size_t i = 0; i < lines_.size(); ++i) {
        const std::int32_t y = at.y + kTextTop + static_cast<std::int32_t>(i) * pitch;
        render::draw_text(surface.pixels(), *fonts_, keys, {at.x + kKeysX, y},
                          render::utf8_to_font_text(german ? lines_[i].keys_german : lines_[i].keys_english), nullptr);
        render::draw_text(surface.pixels(), *fonts_, meaning, {at.x + kMeaningX, y},
                          render::utf8_to_font_text(german ? lines_[i].german : lines_[i].english), nullptr);
    }
}

}  // namespace openmoo2::ui
