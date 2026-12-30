// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The picture of the list of mistakes and gaps (editor_check.hpp): rows with a lamp, the station and the sentence in
// the reading font, inside the frame of the main screen.
#include <algorithm>
#include <array>
#include <utility>

#include "editor_check_places.hpp"
#include "editor_places.hpp"
#include "openmoo2/ui/chart_art.hpp"
#include "openmoo2/ui/editor_check.hpp"
#include "openmoo2/ui/field_mark.hpp"

namespace openmoo2::ui {

using namespace check_spot;
using namespace editor_check;
using namespace editor_parts;
using namespace editor_spot;
using editor::Advice;
using Lamp = editor::Work::Lamp;

namespace {

constexpr TextLook kSaved{.font = 2, .shade = {26, 28, 32}, .body = {44, 47, 52}, .hspace = 1};
constexpr TextLook kNotSaved{.font = 2, .shade = {30, 6, 2}, .body = {63, 28, 18}, .hspace = 1};
constexpr TextLook kSignHint{.font = 1, .shade = {12, 18, 28}, .body = {44, 54, 61}, .outline = 1, .hspace = 1};
constexpr TextLook kSignStop{.font = 1, .shade = {22, 6, 4}, .body = {63, 34, 26}, .outline = 1, .hspace = 1};

// The lamp of a row, with its sign: colour never stands alone.
void draw_row_lamp(Surface& surface, NativePainter& painter, const ChartArt* art, Advice::Kind kind, render::Point at,
                   const render::Rect& clip) {
    const bool stop = kind == Advice::Kind::stop;
    painter.text(stop ? kSignStop : kSignHint, {at.x, at.y + 3}, stop ? "!" : "?");
    constexpr std::int32_t kWide = 11, kHigh = 12, kSign = 6;
    const render::Rect to{at.x + kSign, at.y, kWide, kHigh};
    if (const PixelImage* lamp = art != nullptr ? &art->lamps[stop ? 0 : 1] : nullptr;
        lamp != nullptr && !lamp->empty()) {
        constexpr std::array<PictureSpan, 1> kColumns{{{0, kWide}}}, kRows{{{0, kHigh}}};
        draw_parts(surface, *lamp, kColumns, kRows, to, clip);
    } else {
        constexpr formats::Vga6 kRed{58, 12, 8}, kYellow{58, 50, 8};
        surface.pixels().fill_rect({to.x + 2, to.y + 2, kWide - 4, kHigh - 4}, painter.colour(stop ? kRed : kYellow));
    }
}

}  // namespace

void CheckScreen::heard(std::string_view text, std::int32_t width, std::int32_t room) const {
    if (heard_) {
        heard_(text, width, room);
    }
}

void CheckScreen::draw_rows(Surface& surface, NativePainter& painter, const Places& at) {
    render::Framebuffer8& pixels = surface.pixels();
    draw_field_ground(painter, {at.list.x - 1, at.list.y - 1, at.list.w + 2, at.list.h + 2}, kBoxGround, kEdgeLight);
    const std::vector<Row> all = rows_in(at);
    const ReadingFont& font = *at.font;
    ReadingInk plain(painter, font, kWords), bright(painter, font, kFieldWords), quiet(painter, font, kAnswer);
    if (all.empty()) {
        const std::string words = say({"Nothing is missing, and no mistake was found. The campaign can be played.",
                                       "Nichts fehlt, und kein Fehler wurde gefunden. Die Kampagne lässt sich "
                                       "spielen."});
        plain.lines({at.list.x + 8, at.list.y + 6}, words, at.list.w - 16, 3);
        return;
    }
    const std::vector<render::Rect> rects = rects_of(at, all);
    const std::int32_t pitch = font.pitch();
    std::size_t seen = 0;
    for (std::size_t i = 0; i < all.size(); ++i) {
        const render::Rect& r = rects[i];
        if (r.h <= 0) {
            continue;
        }
        ++seen;
        const Row& row = all[i];
        const bool on = i == chosen(), lit = on && keys_ && place_->focus == kPoints;
        if (on) {
            pixels.fill_rect(r, painter.colour(lit ? kLitGround : kOpenGround));
        } else {
            pixels.fill_rect({r.x, r.y + r.h - 1, r.w, 1}, painter.colour(kEdgeDark));
        }
        std::int32_t y = r.y + kRowEdge;
        draw_row_lamp(surface, painter, art_->chart.get(), row.kind, {r.x + 4, y + (pitch - 12) / 2}, at.list);
        const std::int32_t left = r.x + kLampRoom, bottom = r.y + r.h;
        ReadingInk& title = on ? bright : quiet;
        title.line({left, y}, cut_line(font, row.station, (at.station > 0 ? at.station : at.words) - 10));
        std::int32_t words = left + at.station;
        if (at.station == 0) {
            y += pitch;
            words = left;
        }
        const auto line = [&](ReadingInk& ink, const std::string& text) {
            if (y + pitch <= bottom) {
                ink.line({words, y}, text);
                heard(text, font.width(text), at.words);
            }
            y += pitch;
        };
        for (const std::string& text : row.words) {
            line(on ? bright : plain, text);
        }
        if (!row.file.empty()) {
            line(quiet, cut_line(font, row.file, at.words));
        }
    }
    if (seen < all.size()) {  // how far the list has gone
        const auto count = static_cast<std::int32_t>(all.size()), shown = static_cast<std::int32_t>(seen);
        const std::int32_t height = std::max(at.list.h * shown / count, 8);
        const std::int32_t top = (at.list.h - height) *
                                 static_cast<std::int32_t>(std::min(place_->check.first, all.size())) /
                                 std::max(count - shown, 1);
        pixels.fill_rect({at.list.x + at.list.w - 5, at.list.y, 4, at.list.h}, painter.colour(kEdgeDark));
        pixels.fill_rect({at.list.x + at.list.w - 5, at.list.y + std::min(top, at.list.h - height), 4, height},
                         painter.colour(kEdgeLight));
    }
}

void CheckScreen::draw_status(NativePainter& painter, const Places& at) {
    std::vector<Spot> buttons;
    status_spots(buttons, at);
    std::int32_t right = at.status.x + at.status.w - kEdge;
    for (const Spot& s : buttons) {
        right = std::min(right, s.rect.x - kEdge);
    }
    const bool trouble = work().lamp() == Lamp::outside || work().lamp() == Lamp::not_saved;
    const std::vector<editor::Point>& all = work().points();
    const bool plain = !note_.empty() || all.empty();
    const formats::Vga6 colour = trouble                                  ? kWrong
                                 : plain                                  ? kAnswer
                                 : all.front().kind == Advice::Kind::stop ? kWrong
                                                                          : kWarn;
    ReadingInk ink(painter, *at.font, colour);
    const std::int32_t left = at.status.x + kEdge;
    const std::string words = status();
    const std::size_t count = text_lines(words, right - left, at.font->measure()).size();
    const std::int32_t rows = static_cast<std::int32_t>(std::min<std::size_t>(count, 2)) * at.font->pitch();
    ink.lines({left, at.status.y + (at.status.h - rows) / 2 + 1}, words, right - left, 2);
    heard(words, count > 2 ? right - left + 1 : 0, right - left);
    const std::string lamp = say(lamp_words(work().lamp()));
    painter.text(trouble ? kNotSaved : kSaved, {at.saved.x, at.saved.y + 4}, shortened(painter, kSaved, lamp, 130),
                 TextPlace::right);
}

void CheckScreen::draw(Surface& surface) {
    follow_look();
    if (!art_ || !art_->metal || !art_->frame) {
        return;
    }
    surface.clear_clip();
    const Places at = places();
    surface.fill(0);
    surface.set_palette(art_->frame->colours);
    surface.set_pointer_images(art_->frame->pointer_images);
    NativePainter painter(surface, art_->frame->colours, art_->metal->fonts.get());
    NativePainter metal(surface, art_->metal->palette, art_->metal->fonts.get());
    render::Framebuffer8& pixels = surface.pixels();
    pixels.fill_rect(at.frame.work(), painter.colour(kPanelGround));
    // The strip lies inside the window, so the frame comes after it.
    pixels.fill_rect(at.status, painter.colour(kStripGround));
    pixels.fill_rect({at.status.x, at.status.y, at.status.w, 1}, painter.colour(kEdgeLight));
    const std::vector<Spot> all = spots();
    std::optional<std::size_t> held;
    std::size_t key = 0;
    for (const Spot& s : all) {
        if (s.kind == Spot::Kind::key && s.id != kPlay && s.id != kZoom && s.id != kZoom + 1) {
            held = held_ == s.id && inside_ ? std::optional{key} : held;
            ++key;
        }
    }
    backdrop_->draw_frame(surface, painter, *art_->frame, at.frame, work().plan().title, held);
    const std::string heading = say({"Mistakes and gaps", "Fehler und Lücken"});
    painter.text(editor_places::kHeading, at.heading, heading);
    heard(heading, painter.width(editor_places::kHeading, heading), at.texts.x - kSocket - at.heading.x);
    draw_rows(surface, painter, at);
    draw_status(painter, at);
    key = 0;
    std::array<ConsoleKey, 2> ends{};
    for (const Spot& s : all) {
        std::int32_t drawn = 0;
        const ConsoleKey look{s.label, held_ == s.id && inside_, s.enabled, &drawn};
        if (s.kind == Spot::Kind::button) {
            const bool lit = keys_ && place_->focus == s.id;
            draw_socket(metal, *art_->metal, s.rect);
            draw_button(metal, art_->metal->button, s.rect, s.label, look.held || (s.on && !lit), s.enabled);
        } else if (s.kind != Spot::Kind::key) {
            continue;  // the list is drawn
        } else if (s.id == kPlay) {
            draw_console_go(painter, *art_->frame, at.frame, look);
            constexpr std::int32_t kGoRoom = 45;
            heard(s.label, drawn, kGoRoom);
        } else if (s.id == kZoom || s.id == kZoom + 1) {
            ends[static_cast<std::size_t>(s.id - kZoom)] = {s.label, look.held, look.enabled};
        } else {
            draw_console_key(painter, at.frame, key, look);
            heard(s.label, drawn, at.frame.word(key).w - 6);
            ++key;
        }
    }
    draw_console_zoom(painter, *art_->frame, at.frame, ends);
}

}  // namespace openmoo2::ui
