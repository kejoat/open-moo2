// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "text_edit_draw.hpp"

#include <algorithm>

#include "openmoo2/ui/colour_finder.hpp"

namespace openmoo2::ui {
namespace {

constexpr formats::Vga6 kMarkColour{4, 14, 34};

}  // namespace

// ---- names in the game's fonts ---------------------------------------------------------------------------------

TextWidth name_width(const render::FontSet& fonts, const render::TextStyle& style) {
    return [&fonts, style](std::string_view text) { return render::text_width(fonts, style, text); };
}

void draw_name_mark(Surface& surface, const render::FontSet& fonts, const render::TextStyle& style, render::Point at,
                    const std::string& name, const TextEdit& edit) {
    const auto [from, to] = edit.marked(name);
    if (from == to) {
        return;
    }
    const TextWidth width = name_width(fonts, style);
    const std::string_view text = name;
    const std::int32_t left = width(text.substr(0, from));
    surface.pixels().fill_rect(
        {at.x + left - 1, at.y - 1, width(text.substr(0, to)) - left + 1, fonts.faces[style.font].height + 1},
        ColourFinder(surface.palette()).closest(kMarkColour));
}

void draw_edited_name(Surface& surface, const render::FontSet& fonts, const render::TextStyle& style, render::Point at,
                      const std::string& name, const TextEdit& edit, bool lit) {
    draw_name_mark(surface, fonts, style, at, name, edit);
    const std::size_t cursor = edit.cursor(name);
    if (lit && cursor < name.size()) {
        const std::int32_t left = name_width(fonts, style)(std::string_view{name}.substr(0, cursor));
        render::draw_text(surface.pixels(), fonts, style, {at.x + left, at.y}, "_", nullptr);
    }
    render::draw_text(surface.pixels(), fonts, style, at, lit && cursor == name.size() ? name + "_" : name, nullptr);
}

// ---- texts of the Remake's windows -----------------------------------------------------------------------------

TextWidth look_width(const render::FontSet* fonts, const TextLook& look) {
    return [fonts, look](std::string_view text) {
        if (fonts == nullptr) {
            return std::int32_t{0};
        }
        render::TextStyle style;
        style.font = look.font;
        style.hspace = look.hspace;
        return render::text_width(*fonts, style, render::utf8_to_font_text(text));
    };
}

void draw_typed_part(NativePainter& painter, const TextLook& look, render::Point at, const std::string& text,
                     const TextEdit& edit, TextLine part, bool cursor) {
    const std::string_view all = text;
    const auto left_of = [&](std::size_t place) {
        return painter.width(look, all.substr(part.from, place - part.from));
    };
    const auto [from, to] = edit.marked(text);
    const std::size_t begin = std::max(from, part.from);
    const std::size_t end = std::min(to, part.to);
    if (from != to && begin <= end && to > part.from) {
        // A line break inside the marking shows as a small piece behind the line.
        const std::int32_t behind = to > part.to && part.to < text.size() ? 3 : 0;
        const std::int32_t left = left_of(begin);
        painter.surface().pixels().fill_rect({at.x + left - 1, at.y - 2, left_of(end) - left + 1 + behind, 12},
                                             painter.colour(kMarkColour));
    }
    const std::string piece{all.substr(part.from, part.to - part.from)};
    const std::size_t place = edit.cursor(text);
    const bool at_end = cursor && place == part.to;
    if (cursor && !at_end) {
        painter.text(look, {at.x + left_of(place), at.y + 1}, "_");
    }
    painter.text(look, at, at_end ? piece + "_" : piece);
}

void draw_typed_line(NativePainter& painter, const TextLook& look, const FieldPlace& place, const std::string& text,
                     const TextEdit& edit) {
    const TextWidth width = [&](std::string_view piece) { return painter.width(look, piece); };
    const LineView view = line_view(text, edit.cursor(text), place.room, width);
    const std::int32_t lead = view.lead.empty() ? 0 : painter.text(look, place.at, view.lead);
    draw_typed_part(painter, look, {place.at.x + lead, place.at.y}, text, edit, {view.from, view.to}, true);
}

std::size_t typed_line_at(const FieldPlace& place, const std::string& text, const TextEdit& edit,
                          const TextWidth& width, render::Point point) {
    const LineView view = line_view(text, edit.cursor(text), place.room, width);
    const std::int32_t x = point.x - place.at.x - (view.lead.empty() ? 0 : width(view.lead));
    if (x < 0) {  // pulled over the left edge: on to what is hidden there
        return previous_sign(text, view.from);
    }
    const std::string_view seen = std::string_view{text}.substr(view.from, view.to - view.from);
    const std::size_t at = view.from + sign_at(seen, x, width);
    return at == view.to && x > width(seen) + 2 ? next_sign(text, at) : at;
}

}  // namespace openmoo2::ui
