// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Small marks of the colony screen: morale faces and the no-farming text.
#include "openmoo2/ui/colony_marks.hpp"

#include <algorithm>
#include <cstdlib>

#include "openmoo2/render/text.hpp"

namespace openmoo2::ui {
namespace {

// Governments without morale, and the most faces.
constexpr std::uint8_t kFirstUnfeelingGovernment = 6;
constexpr std::int32_t kMostFaces = 20;

}  // namespace

// How many faces and which kind.
MoraleFaces morale_faces(std::int8_t morale, std::uint8_t government) noexcept {
    const int value = morale / 2;  // towards zero, as the original divides
    if (government >= kFirstUnfeelingGovernment) {
        return {};
    }
    return {.count = std::min<std::int32_t>(std::abs(value), kMostFaces), .good = value > 0};
}

// Distance between pictures that must fit up to `limit`.
std::int32_t squeezed_step(std::int32_t start, std::int32_t limit, std::int32_t pitch, std::int32_t count) noexcept {
    return std::min(pitch, std::max(1, (limit - start - pitch / 3) / std::max(1, count)));
}

// The row of faces.
void draw_morale_faces(Surface& surface, const render::Sprite& face, std::int32_t count, render::Point at,
                       std::int32_t limit, std::int32_t pitch) {
    const std::int32_t step = squeezed_step(at.x, limit, pitch, count);
    for (std::int32_t i = 0; i < count; ++i) {
        surface.draw(face, {at.x + step * i, at.y});
    }
}

// The text where farmers would stand, squeezed and centred.
void draw_no_farming_text(Surface& surface, const render::FontSet& fonts, const render::ParagraphStyle& style,
                          std::string_view text, const render::Rect& box) {
    render::ParagraphLayout layout = render::squeeze_paragraph(fonts, style, text, box.w, box.h);
    render::TextStyle ts;
    ts.font = layout.style.font;
    ts.hspace = layout.style.hspace;
    for (render::ParagraphLine& line : layout.lines) {
        std::int32_t width = 0;
        for (const render::ParagraphRun& run : line.runs) {
            width = std::max(width, run.x + render::text_width(fonts, ts, run.text));
        }
        for (render::ParagraphRun& run : line.runs) {
            run.x += (box.w - width) / 2;
        }
    }
    const auto& clip = surface.clip();
    render::draw_paragraph(surface.pixels(), fonts, layout, {box.x, box.y}, clip ? &*clip : nullptr);
}

}  // namespace openmoo2::ui
