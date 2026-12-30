// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// How the tutorial marks a place (#527, docs/design/tutorial.md "Marks"): with what the game itself uses there, slowly
// going on and off. A caller names the kind of place; there is never a drawn frame. With "calm pictures" a mark stands
// still, and then, or with the signs for colour-blind players, the game's corner brackets are added everywhere. A guide
// may show light instead of the brackets (#2501): a ring round a star, a rounded frame round everything else.
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::ui {

// The kinds of places a mark knows.
enum class TutorialMarkKind : std::uint8_t {
    button,     // the letters of its own lit or pressed picture come and go, on its letters
    star,       // the brackets of the star box; the map itself lets the name glow
    planet,     // the same brackets, as under the pointer in the star box
    fleet,      // the same, close round the icon; the map itself plays the icon's frames
    figure,     // a readout with its picture: gets brighter
    line,       // the words of a list line: get brighter
    colonists,  // the people of a row: get brighter
};

// One marked place, in pixels of the picture; `on_boxes`: in those of the boxes over it, whose dots may be larger
// (#454).
struct TutorialMark {
    TutorialMarkKind kind = TutorialMarkKind::button;
    render::Rect place{};
    // Of a button: its lit picture and where that is drawn; only what lies in `place` shows. Without one the place
    // gets brighter. The sprite belongs to the screen below and is only good until that screen changes.
    const render::Sprite* lit = nullptr;
    render::Point lit_at{};
    // The button goes down as a whole, with its lamps (the plates of the map's bar): the picture is shown or not.
    bool sinks = false;
    // What gets brighter, when that is not all of `place` (the people without the lines between their rows).
    std::vector<render::Rect> parts{};
    bool on_boxes = false;
    // Of a star on the map: where its ring may be seen (the map without its frame), and the boxes that lie over it.
    std::optional<render::Rect> ring_in{};
    std::vector<render::Rect> ring_out{};
    // The player's choice (#2501): light instead of the brackets, round every kind of place.
    bool light = false;
    // Of a line in a list: the place its letters fill. The frame of light stands close round them, for what can be
    // clicked is often larger than what one sees.
    std::optional<render::Rect> words{};
    // Where the frame stands when that is not close round `place`: the line it follows, round the whole cell of a list
    // (#2613) or round several buttons (#2617). Such a mark has it in every look, as corners or as light.
    std::optional<render::Rect> frame{};
    // It stands in the frame of the mark beside it and has none of its own.
    bool framed = false;
    // The window the place lies in, when others stand beside it: the light goes no further.
    std::optional<render::Rect> light_in{};
};

// The corner brackets of the star box: one picture a brightness, the strongest first; -1 or the step of the ramp.
struct TutorialMarkArt {
    static constexpr std::int32_t kRamp = 9;  // steps of the brackets' colours
    std::vector<PixelImage> brackets{};
};
[[nodiscard]] Expected<std::shared_ptr<const TutorialMarkArt>, std::string> load_tutorial_mark_art(Assets& assets);

inline constexpr std::int32_t kMarkLevels = 8;     // 0 = as if not marked, 8 = fully lit
inline constexpr std::uint32_t kMarkPeriod = 156;  // screen ticks from bright to bright: 2.6 seconds
// How strong a mark is `tick` ticks after it appeared: it begins lit. Always lit with "calm pictures".
[[nodiscard]] std::int32_t mark_level(std::uint32_t tick) noexcept;

// With "calm pictures" the map does not move to a star and the star does not blink (#1010): a steady ring of light
// round the mark says where it is (#2463). It lies behind the stars, the names and the boxes over the map, and never on
// the map's frame. The same ring marks the star where the player chose light, then it comes and goes with the mark.
// Nothing without either, or without `ring_in`.
void draw_star_ring(NativePainter& painter, const TutorialMark& mark, std::uint32_t tick = 0);
// All the ring round a mark at `place` can touch.
[[nodiscard]] render::Rect star_ring_area(const render::Rect& place) noexcept;
// All the light round a mark can touch, be it the ring or the frame; empty for a mark without light.
[[nodiscard]] render::Rect mark_light_area(const TutorialMark& mark) noexcept;

// The line of one frame round places that stand side by side, whose own frames would overlap (#2617). It keeps out of
// `others`, the buttons beside them. In any order. None for a single place, for places apart, or with another button
// between them.
[[nodiscard]] std::optional<render::Rect> common_frame(std::vector<render::Rect> places,
                                                       std::span<const render::Rect> others);

// Draws the mark over the finished picture. `art` null: without brackets.
void draw_tutorial_mark(NativePainter& painter, const TutorialMarkArt* art, const TutorialMark& mark,
                        std::uint32_t tick);

}  // namespace openmoo2::ui
