// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What stands in the columns the colonies list and the planets list get on a wide canvas (ui/wide_lists.hpp,
// docs/design/widescreen.md): only figures the player sees elsewhere in the game too.
#include <cstddef>
#include <cstdint>

#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/sim/colonies_list_view.hpp"
#include "openmoo2/ui/lettering.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/screen.hpp"
#include "openmoo2/ui/surface.hpp"
#include "openmoo2/ui/wide_lists.hpp"

namespace openmoo2::ui {

struct ColoniesListArt;
struct ColoniesListState;

// What a colony has left of an output after its upkeep (0 food, 1 industry, 2 research, 3 BC): the number in the
// column.
[[nodiscard]] inline int colony_left_over(const sim::ColoniesListRow& row, std::size_t kind) {
    const sim::ProductionRow& made = row.view.production.at(kind);
    return static_cast<int>(static_cast<std::int16_t>(made.total)) - made.spent;
}

[[nodiscard]] constexpr render::Point moved(render::Point p, std::int32_t dx) noexcept {
    return {p.x + dx, p.y};
}

// Draws a box that knows the original's 640x480 only into the middle of the surface.
template <typename Draw>
void in_middle(Surface& surface, const Draw& draw) {
    if (surface.pixels().size() == kScreenSize) {
        draw(surface);
        return;
    }
    const render::Point corner{frame_left(surface.width(), 0), frame_top(surface.height(), 0)};
    Surface frame;
    frame.take_frame(surface, corner);
    draw(frame);
    frame.give_frame(surface, corner);
}

// The heading of an added column: the long word where it fits, else the short one.
struct ColumnHeading {
    Bilingual words{};
    Bilingual brief{};
};
// Letters and colours of a column heading, as the painted headings of its screen.
struct HeadingLook {
    LetterStyle letters{};
    LetterLook colours{};
};
// In capitals of the size the picture's own headings have, around `middle`.
void draw_column_heading(Surface& surface, const ColumnHeading& heading, Language language, const HeadingLook& look,
                         render::Point middle, std::int32_t width);

// Headings and figures of the added columns. Four kinds of output, the pollution and the morale have the game's own
// pictures as headings.
void draw_colony_columns(Surface& surface, const ColoniesListArt& art, const sim::ColoniesListView& view,
                         const ColoniesListState& state, const ColoniesListLayout& layout);

inline constexpr ColumnHeading kPopulationHeading{{"Population", "Bevölkerung"}, {"Pop.", "Bev."}};
inline constexpr ColumnHeading kDistanceHeading{{"Distance", "Entfernung"}, {"Dist.", "Entf."}};
inline constexpr ColumnHeading kSpecialHeading{{"Special", "Besonderes"}, {"Special", "Besond."}};
inline constexpr ColumnHeading kOwnerHeading{{"Owner", "Besitzer"}, {"Owner", "Besitzer"}};

}  // namespace openmoo2::ui
