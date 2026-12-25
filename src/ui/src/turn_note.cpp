// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/turn_note.hpp"

#include <array>
#include <format>

#include "openmoo2/core/game_format.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/render/blend.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/map_layout.hpp"

namespace openmoo2::ui {
namespace {

constexpr std::size_t kHNote = 0xE9;  // "<empire>, stardate <whole>.<tenth>"
constexpr std::size_t kTurnPressedEntry = 12;
constexpr render::Point kTurnPressedAt{544, 441};
constexpr std::size_t kNoteFont = 3;
constexpr std::int32_t kFontHeight = 13;  // the height the original asks of its font 3

// A filled rectangle of one colour, both corners inside.
void line(Surface& surface, render::Point from, render::Point to, std::uint8_t colour) {
    for (std::int32_t y = from.y; y <= to.y; ++y) {
        for (std::int32_t x = from.x; x <= to.x; ++x) {
            surface.pixels().put({x, y}, colour);
        }
    }
}

// Darkens the inside and draws the raised frame: the light lines on top and at the right, the dark ones left and below,
// in this order, so the corners come out as the original's.
void draw_frame(Surface& surface, render::Point a, render::Point b, const std::array<std::uint8_t, 4>& shades) {
    if (const render::BlendTable* table = surface.blend_table()) {
        for (std::int32_t y = a.y + 1; y < b.y; ++y) {
            for (std::int32_t x = a.x + 1; x < b.x; ++x) {
                surface.pixels().put({x, y}, table->apply(0, surface.pixels().at({x, y})));
            }
        }
    }
    const auto shade = [&shades](std::size_t step) { return shades.at(step); };
    line(surface, a, {b.x, a.y}, shade(3));
    line(surface, {b.x, a.y}, b, shade(3));
    line(surface, {a.x + 1, a.y + 1}, {b.x - 1, a.y + 1}, shade(2));
    line(surface, {b.x - 1, a.y + 1}, {b.x - 1, b.y - 1}, shade(2));
    line(surface, {a.x, a.y + 1}, {a.x, b.y}, shade(0));
    line(surface, {a.x, b.y}, b, shade(0));
    line(surface, {a.x + 1, a.y + 1}, {a.x + 1, b.y - 1}, shade(1));
    line(surface, {a.x + 1, b.y - 1}, {b.x - 1, b.y - 1}, shade(1));
}

// The note in the middle of the map window.
void draw_note(Surface& surface, const TurnNoteArt& art) {
    const MapLayout layout = MapLayout::for_canvas(surface.pixels().size());
    const EmpireTextColours colours = empire_text_colours(surface, art.colour);
    render::TextStyle style;
    style.font = kNoteFont;
    style.colours.fill(colours.body);
    style.colours[0] = colours.shade;
    // Centred in the map window; the frame lies two pixels inside the box that is measured.
    const std::int32_t w = render::text_width(*art.fonts, style, art.text) + 8;
    const std::int32_t h = kFontHeight + 4;
    const render::Point at{(506 - w) / 2 + 21 + layout.extra() / 2, (400 - h) / 2 + 21 + layout.extra_rows() / 2};
    draw_frame(surface, {at.x + 2, at.y + 2}, {at.x + 2 + w, at.y + 2 + h}, colours.frame);
    render::draw_text(surface.pixels(), *art.fonts, style, {at.x + 8, at.y + 6}, art.text, nullptr);
}

}  // namespace

Expected<std::shared_ptr<const TurnNoteArt>, std::string> load_turn_note_art(Assets& assets, std::string_view empire,
                                                                             std::uint8_t colour,
                                                                             std::uint32_t stardate_x10) {
    auto art = std::make_shared<TurnNoteArt>();
    auto fonts = assets.fonts();
    auto blends = assets.blend_colours();
    auto h = assets.h_strings();
    auto turn = assets.sprite("BUFFER0.LBX", kTurnPressedEntry, 0);
    if (!fonts || !blends || !h || !turn) {
        return Unexpected<std::string>{std::format("note between two turns: {}", !fonts    ? fonts.error()
                                                                                 : !blends ? blends.error()
                                                                                 : !h      ? h.error()
                                                                                           : turn.error())};
    }
    const auto format = (*h)->at(kHNote);
    art->fonts = *fonts;
    art->blend_colours = *blends;
    art->turn_pressed = *turn;
    art->colour = colour;
    art->text = format_game_text(format ? std::string_view{*format} : std::string_view{},
                                 std::array<FormatArg, 3>{empire, static_cast<std::int32_t>(stardate_x10 / 10),
                                                          static_cast<std::int32_t>(stardate_x10 % 10)});
    return std::shared_ptr<const TurnNoteArt>{std::move(art)};
}

// The turn note in the middle of the map, with the turn button held.
void draw_turn_note(Surface& surface, const TurnNoteArt& art, const BoxScale& boxes) {
    surface.clear_clip();
    surface.set_blend_colours(art.blend_colours);
    if (art.turn_pressed) {
        surface.draw(*art.turn_pressed, MapLayout::for_canvas(surface.pixels().size()).moved(kTurnPressedAt));
    }
    draw_over(surface, boxes, [&](Surface& on) { draw_note(on, art); });
}

// Tells the handler whether to go on, and closes.
Transition TurnNoteScreen::close(bool go_on) {
    if (done_) {
        OPENMOO2_LOG_DEBUG("ui", "turn note: closed, go on {}", go_on);
        done_(go_on);
    }
    return Transition::pop();
}

// A key or click stops the run of turns.
Transition TurnNoteScreen::handle(const InputEvent& event) {
    const bool stop = event.type == InputEvent::Type::key_down || event.type == InputEvent::Type::mouse_down;
    return stop ? close(false) : Transition::stay();
}

// After its time it closes and the next turn follows.
Transition TurnNoteScreen::tick() {
    return ++ticks_ >= kTicks ? close(true) : Transition::stay();
}

}  // namespace openmoo2::ui
