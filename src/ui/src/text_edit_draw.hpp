// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// How a text field of the Remake looks (text_edit.hpp): the marked part on dark blue, the cursor as the line under its
// place that the original's fields have.
#include <string>

#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/surface.hpp"
#include "openmoo2/ui/text_edit.hpp"

namespace openmoo2::ui {

inline constexpr formats::Vga6 kMarkColour{4, 14, 34};  // behind what is marked

// Pixels of a name in a style of the game's fonts.
[[nodiscard]] TextWidth name_width(const render::FontSet& fonts, const render::TextStyle& style);
// The marked part of a name, drawn before its letters.
void draw_name_mark(Surface& surface, const render::FontSet& fonts, const render::TextStyle& style, render::Point at,
                    const std::string& name, const TextEdit& edit);
// The mark, the letters and with `lit` the cursor.
void draw_edited_name(Surface& surface, const render::FontSet& fonts, const render::TextStyle& style, render::Point at,
                      const std::string& name, const TextEdit& edit, bool lit);

// A field in a window of the metal look: the place of its letters and the pixels it has.
struct FieldPlace {
    render::Point at{};
    std::int32_t room = 0;
    // What takes a click: a little more than the letters.
    [[nodiscard]] render::Rect field() const noexcept { return {at.x - 4, at.y - 4, room + 8, 16}; }
};
// Pixels of a UTF-8 text in this look, without a painter.
[[nodiscard]] TextWidth look_width(const render::FontSet* fonts, const TextLook& look);
// One line; a long one shows the part with the cursor.
void draw_typed_line(NativePainter& painter, const TextLook& look, const FieldPlace& place, const std::string& text,
                     const TextEdit& edit);
// The byte of `text` under a point of that line.
[[nodiscard]] std::size_t typed_line_at(const FieldPlace& place, const std::string& text, const TextEdit& edit,
                                        const TextWidth& width, render::Point point);
// A piece of the text at its place, with its part of the marking and with the cursor when it stands there.
void draw_typed_part(NativePainter& painter, const TextLook& look, render::Point at, const std::string& text,
                     const TextEdit& edit, TextLine part, bool cursor);

}  // namespace openmoo2::ui
