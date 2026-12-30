// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The pictures of the campaign's chart (editor_chart.hpp): the cards and the pipes between them on the star field of
// the main screen, and the panel for the chosen station. Titles, buttons and plates have the game's letters, sentences
// and texts the reading font.
#include <algorithm>
#include <cstdlib>
#include <format>
#include <utility>

#include "editor_chart_places.hpp"
#include "editor_places.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/chart_art.hpp"
#include "openmoo2/ui/editor_chart.hpp"
#include "openmoo2/ui/field_mark.hpp"

namespace openmoo2::ui {

using namespace chart_spot;
using namespace editor_chart;
using namespace editor_parts;
using namespace editor_spot;
using editor::Advice;
using editor::ChartStation;
using editor::ChartWay;
using editor::StationKind;
using editor::WayKind;
using Lamp = editor::Work::Lamp;

namespace {

// Letters of the game on dark ground.
constexpr TextLook kName{.font = 2, .shade = {10, 13, 22}, .body = {34, 44, 56}, .outline = 1, .hspace = 1};
constexpr TextLook kNameLit{.font = 2, .shade = {23, 27, 32}, .body = {58, 60, 63}, .outline = 1, .hspace = 1};
constexpr TextLook kNameDim{.font = 2, .shade = {10, 10, 12}, .body = {26, 26, 30}, .outline = 1, .hspace = 1};
constexpr TextLook kLine{.font = 1, .shade = {16, 16, 18}, .body = {38, 38, 41}, .outline = 1, .hspace = 1};
constexpr TextLook kLineLit{.font = 1, .shade = {12, 18, 28}, .body = {44, 54, 61}, .outline = 1, .hspace = 1};
constexpr TextLook kLineBad{.font = 1, .shade = {22, 6, 4}, .body = {63, 34, 26}, .outline = 1, .hspace = 1};
constexpr TextLook kPlate{
    .font = 1, .shade = {48, 48, 56}, .body = {63, 63, 63}, .outline = 1, .outline_colour = {0, 0, 6}, .hspace = 1};
constexpr TextLook kLabelLook{.font = 2, .shade = {31, 17, 2}, .body = {63, 36, 4}, .outline = 1, .hspace = 1};
constexpr TextLook kSaved{.font = 2, .shade = {26, 28, 32}, .body = {44, 47, 52}, .hspace = 1};
constexpr TextLook kNotSaved{.font = 2, .shade = {30, 6, 2}, .body = {63, 28, 18}, .hspace = 1};

// The light of a way: calm, or of a defeat. Dark edge, light, bright middle.
struct Light {
    formats::Vga6 edge, mid, core;
};
constexpr std::array<Light, 2> kLights{
    {{{0, 0, 14}, {8, 12, 54}, {38, 45, 63}}, {{15, 2, 1}, {44, 9, 7}, {63, 38, 33}}}};
constexpr formats::Vga6 kOutline{2, 2, 4}, kMetalDark{12, 12, 14}, kMetal{22, 22, 26}, kMetalLight{36, 36, 41};

std::int32_t clip_top(const render::Rect& r, const render::Rect& clip) {
    return std::max(r.y, clip.y);
}
void fill(render::Framebuffer8& pixels, render::Rect r, const render::Rect& clip, std::uint8_t colour) {
    const std::int32_t left = std::max(r.x, clip.x), top = clip_top(r, clip);
    const std::int32_t right = std::min(r.x + r.w, clip.x + clip.w), bottom = std::min(r.y + r.h, clip.y + clip.h);
    if (right > left && bottom > top) {
        pixels.fill_rect({left, top, right - left, bottom - top}, colour);
    }
}
bool meets(const render::Rect& a, const render::Rect& b) {
    return a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h;
}

// Text that must not leave the chart.
void clipped_text(NativePainter& painter, const render::Rect& clip, const TextLook& look, render::Point at,
                  std::string_view text, TextPlace place = TextPlace::left) {
    painter.surface().set_clip({clip.x, clip.y, clip.x + clip.w - 1, clip.y + clip.h - 1});
    painter.text(look, at, text, place);
    painter.surface().clear_clip();
}

// One straight piece of a line: a pipe with lit slots, or where there is little room a thin one.
struct Pipe {
    NativePainter& painter;
    const ChartArt* art;
    const render::Rect& clip;
    std::int32_t thick;
    const Light& light;
    int pulse;  // the slot that is brighter now, -1 = none
    int slot = 0;

    void piece(render::Point a, render::Point b, bool turns_before, bool turns_after) {
        const bool across = a.y == b.y;
        const std::int32_t half = thick / 2, corner = half;
        const std::int32_t from = across ? std::min(a.x, b.x) : std::min(a.y, b.y);
        const std::int32_t to = across ? std::max(a.x, b.x) : std::max(a.y, b.y);
        const bool ahead = across ? b.x > a.x : b.y > a.y;
        const std::int32_t first = from + ((ahead ? turns_before : turns_after) ? corner : 0);
        const std::int32_t last = to - ((ahead ? turns_after : turns_before) ? corner : 0);
        const render::Rect whole{std::min(a.x, b.x) - half, std::min(a.y, b.y) - half, std::abs(a.x - b.x) + thick,
                                 std::abs(a.y - b.y) + thick};
        if (last <= first || !meets(whole, clip)) {
            return;
        }
        const render::Rect r = across ? render::Rect{first, a.y - half, last - first, thick}
                                      : render::Rect{a.x - half, first, thick, last - first};
        constexpr std::int32_t kWhole = 10;
        if (thick == kWhole && art != nullptr && !art->pipe.empty()) {
            constexpr std::array<PictureSpan, 1> kAcross{{{61, 118, true}}}, kRows{{{1, 11}}};
            constexpr std::array<PictureSpan, 1> kColumns{{{3, 13}}}, kDown{{{102, 142, true}}};
            if (across) {
                draw_parts(painter.surface(), art->pipe, kAcross, kRows, r, clip);
            } else {
                draw_parts(painter.surface(), art->pipe, kColumns, kDown, r, clip);
            }
        } else {
            metal(r, across);
        }
        slots(first, last, across ? a.y : a.x, across, ahead);
    }

    void corner(render::Point at, render::Point before, render::Point after) {
        const bool right = before.x > at.x || after.x > at.x, down = before.y > at.y || after.y > at.y;
        constexpr std::int32_t kWhole = 10;
        if (thick == kWhole && art != nullptr && !art->pipe.empty()) {
            // The rounded corners of the frame the pipes come from.
            const std::int32_t from_x = right ? 3 : 627, from_y = down ? 1 : 468;
            const std::array<PictureSpan, 1> columns{{{from_x, from_x + 11}}}, rows{{{from_y, from_y + 11}}};
            draw_parts(painter.surface(), art->pipe, columns, rows,
                       {at.x - (right ? 5 : 6), at.y - (down ? 5 : 6), 11, 11}, clip);
            return;
        }
        const std::int32_t half = thick / 2;
        const render::Rect r{at.x - half, at.y - half, thick, thick};
        fill(painter.surface().pixels(), r, clip, painter.colour(thick < 4 ? light.mid : kMetal));
    }

private:
    void metal(render::Rect r, bool across) {
        render::Framebuffer8& pixels = painter.surface().pixels();
        if (thick < 4) {
            fill(pixels, r, clip, painter.colour(light.mid));
            return;
        }
        fill(pixels, r, clip, painter.colour(kMetalDark));
        const render::Rect inner = across ? render::Rect{r.x, r.y, r.w, r.h - 1} : render::Rect{r.x, r.y, r.w - 1, r.h};
        fill(pixels, inner, clip, painter.colour(kMetal));
        const render::Rect edge = across ? render::Rect{r.x, r.y, r.w, 1} : render::Rect{r.x, r.y, 1, r.h};
        fill(pixels, edge, clip, painter.colour(kMetalLight));
    }
    // The lights sit in the middle of the pipe, one after the other.
    void slots(std::int32_t first, std::int32_t last, std::int32_t middle, bool across, bool ahead) {
        if (thick < 4) {
            return;
        }
        constexpr std::int32_t kLong = 8, kPitch = 12, kFirst = 4;
        render::Framebuffer8& pixels = painter.surface().pixels();
        const std::int32_t count = (last - first - kFirst - 2 - kLong) / kPitch + 1;
        for (std::int32_t i = 0; i < count; ++i) {
            const std::int32_t at = first + kFirst + (ahead ? i : count - 1 - i) * kPitch;
            const bool bright = slot++ == pulse;
            const auto box = [&](std::int32_t from, std::int32_t size, std::int32_t side, std::int32_t wide) {
                return across ? render::Rect{at + from, middle - 1 + side, size, wide}
                              : render::Rect{middle - 1 + side, at + from, wide, size};
            };
            if (thick > 4) {
                fill(pixels, box(-1, kLong + 2, -1, 4), clip, painter.colour(kOutline));
            }
            fill(pixels, box(0, kLong, 0, 2), clip, painter.colour(bright ? light.core : light.mid));
            fill(pixels, box(2, kLong - 4, 0, 1), clip,
                 painter.colour(bright ? formats::Vga6{63, 63, 63} : light.core));
        }
    }
};

// The head of a line at the edge of a card; `at` = its tip.
void draw_head(NativePainter& painter, const ChartArt* art, render::Point at, bool down, bool lost,
               const ChartDetail& detail, const render::Rect& clip) {
    const std::size_t kind = lost ? 1 : 0;
    constexpr std::int32_t kSmall = 6;
    if (detail.thick >= kSmall && art != nullptr && !art->head_right[kind].empty() && !art->head_down[kind].empty()) {
        if (!down) {
            const PixelImage& head = art->head_right[kind];
            const std::array<PictureSpan, 1> columns{{{0, head.size.w}}}, rows{{{0, head.size.h}}};
            draw_parts(painter.surface(), head, columns, rows,
                       {at.x - head.size.w, at.y - head.size.h / 2, head.size.w, head.size.h}, clip);
        } else {
            constexpr std::array<PictureSpan, 1> kColumns{{{0, 10}}}, kRows{{{3, 17}}};
            draw_parts(painter.surface(), art->head_down[kind], kColumns, kRows, {at.x - 5, at.y - 14, 10, 14}, clip);
        }
        return;
    }
    // A plain one: a wedge that gets narrower to its tip.
    const std::int32_t size = detail.thick >= 4 ? 5 : 3;
    const std::uint8_t colour = painter.colour(kLights[kind].core);
    for (std::int32_t i = 0; i < size; ++i) {
        const std::int32_t half = i;
        const render::Rect r = down ? render::Rect{at.x - half, at.y - 1 - i, 2 * half + 1, 1}
                                    : render::Rect{at.x - 1 - i, at.y - half, 1, 2 * half + 1};
        fill(painter.surface().pixels(), r, clip, colour);
    }
}

}  // namespace

void ChartScreen::heard(std::string_view text, std::int32_t width, std::int32_t room) const {
    if (heard_) {
        heard_(text, width, room);
    }
}

// ---- the picture ----------------------------------------------------------------------------------------------------

const PixelImage& ChartScreen::picture_of(const ChartStation& s, render::Size size) {
    const int race = work().plan().race;
    PixelImage& out = pictures_[{static_cast<int>(s.kind), s.victory, s.node, race, size.w, size.h}];
    if (out.empty() && art_->chart) {
        constexpr std::size_t kMostKept = 400;
        if (pictures_.size() > kMostKept) {
            pictures_.clear();
        }
        out = station_picture(*art_->chart, art_->stars, s.kind, s.victory, s.node, race, size);
    }
    return pictures_[{static_cast<int>(s.kind), s.victory, s.node, race, size.w, size.h}];
}

void ChartScreen::draw_lamp(Surface& surface, NativePainter& painter, Advice::Kind kind, render::Point at,
                            const render::Rect& clip) {
    const std::size_t number = kind == Advice::Kind::stop ? 0 : kind == Advice::Kind::look ? 1 : 2;
    const PixelImage* lamp = art_->chart != nullptr ? &art_->chart->lamps[number] : nullptr;
    constexpr std::int32_t kWide = 11, kHigh = 12;
    if (lamp != nullptr && !lamp->empty()) {
        constexpr std::array<PictureSpan, 1> kColumns{{{0, kWide}}}, kRows{{{0, kHigh}}};
        draw_parts(surface, *lamp, kColumns, kRows, {at.x, at.y, kWide, kHigh}, clip);
    } else {
        constexpr std::array<formats::Vga6, 3> kPlain{{{58, 12, 8}, {58, 50, 8}, {10, 44, 10}}};
        fill(surface.pixels(), {at.x + 2, at.y + 2, kWide - 4, kHigh - 4}, clip, painter.colour(kPlain[number]));
    }
    // Colour never stands alone.
    if (number < 2) {
        clipped_text(painter, clip, number == 0 ? kLineBad : kLineLit, {at.x - 5, at.y + 3}, number == 0 ? "!" : "?");
    }
}

void ChartScreen::draw_card(Surface& surface, NativePainter& painter, const Places& at, const ChartStation& s,
                            render::Rect r) {
    const ChartDetail& detail = kChartDetails[view(at).shown];
    const ChartPlace& place = place_->chart;
    const bool lit = s.id == (place.pick ? place.aim : place.station);
    // While a way asks for its target: stations it cannot lead to are dim.
    const bool closed = place.pick && !place.pick->station.empty() && view(at).closed.contains(s.id);
    const render::Rect& clip = at.chart;
    render::Framebuffer8& pixels = surface.pixels();
    const ChartArt* art = art_->chart.get();
    fill(pixels, {r.x + 1, r.y + 1, r.w - 2, r.h - 2}, clip, painter.colour(kOutline));
    if (detail.words == 0) {  // a small field in the colour of its kind, with its sign
        constexpr std::array<formats::Vga6, 5> kKinds{
            {{8, 16, 40}, {20, 20, 24}, {30, 22, 6}, {8, 30, 12}, {20, 20, 20}}};
        const formats::Vga6 ground = s.kind == StationKind::ending && !s.victory
                                         ? formats::Vga6{34, 8, 6}
                                         : kKinds[static_cast<std::size_t>(s.kind)];
        fill(pixels, r, clip, painter.colour(lit ? formats::Vga6{60, 60, 63} : kMetal));
        fill(pixels, {r.x + 1, r.y + 1, r.w - 2, r.h - 2}, clip, painter.colour(closed ? kOutline : ground));
        clipped_text(painter, clip, lit ? kNameLit : kLineLit, {r.x + 4, r.y + 5},
                     shortened(painter, kLineLit, s.title, r.w - 6));
        if (const Advice::Kind kind = lamp_of(s.id); kind != Advice::Kind::fine) {
            fill(pixels, {r.x + r.w - 5, r.y + 1, 4, 4}, clip,
                 painter.colour(kind == Advice::Kind::stop ? kWrong : kWarn));
        }
        return;
    }
    const std::int32_t top = detail.picture > 0 ? detail.picture + 8 : 0;
    if (detail.picture > 0 && art != nullptr) {
        const render::Rect inner{r.x + 4, r.y + 4, r.w - 8, detail.picture};
        if (meets(inner, clip)) {
            const PixelImage& picture = picture_of(s, {inner.w, inner.h});
            const std::array<PictureSpan, 1> columns{{{0, inner.w}}}, rows{{{0, inner.h}}};
            draw_parts(surface, picture, columns, rows, inner, clip);
        }
    }
    if (art != nullptr && !art->scan.empty()) {
        constexpr std::array<PictureSpan, 1> kAcross{{{0, 100, true}}}, kRows{{{0, 2, true}}};
        draw_parts(surface, art->scan, kAcross, kRows, {r.x + 3, r.y + top + 1, r.w - 6, r.h - top - 4}, clip);
    }
    const PixelImage* frame = art != nullptr ? &art->card[lit ? 1 : 0] : nullptr;
    if (frame != nullptr && !frame->empty()) {
        constexpr std::array<PictureSpan, 3> kAcross{{{0, 16}, {26, 31, true}, {67, 83}}};
        constexpr std::array<PictureSpan, 3> kDown{{{0, 14}, {39, 52, true}, {80, 96}}};
        draw_parts(surface, *frame, kAcross, kDown, {r.x, r.y, r.w, r.h}, clip, true);
        if (top > 0) {  // the rail between the picture and the words
            constexpr std::array<PictureSpan, 1> kRail{{{92, 96}}};
            draw_parts(surface, *frame, kAcross, kRail, {r.x, r.y + top - 4, r.w, 4}, clip);
        }
    } else {
        const std::uint8_t edge = painter.colour(lit ? kNameLit.body : kMetalLight);
        for (const render::Rect& side : {render::Rect{r.x, r.y, r.w, 1}, render::Rect{r.x, r.y + r.h - 1, r.w, 1},
                                         render::Rect{r.x, r.y, 1, r.h}, render::Rect{r.x + r.w - 1, r.y, 1, r.h}}) {
            fill(pixels, side, clip, edge);
        }
    }
    if (detail.picture > 0 && art != nullptr) {
        const std::size_t sign =
            static_cast<std::size_t>(s.kind) + (s.kind == StationKind::ending && !s.victory ? 1 : 0);
        if (s.kind != StationKind::unknown && !art->signs[sign].empty()) {
            const PixelImage& image = art->signs[sign];
            const std::array<PictureSpan, 1> columns{{{0, image.size.w}}}, rows{{{0, image.size.h}}};
            draw_parts(surface, image, columns, rows,
                       {r.x + 5, r.y + top - 4 - image.size.h, image.size.w, image.size.h}, clip);
        }
    }
    TextLook title = closed ? kNameDim : lit ? kNameLit : kName;
    constexpr std::int32_t kHighWords = 36;  // room for larger letters
    const std::int32_t larger = detail.words >= kHighWords ? 1 : 0;
    title.font += static_cast<std::size_t>(larger);
    clipped_text(painter, clip, title, {r.x + 7, r.y + top + 5}, shortened(painter, title, s.title, r.w - 13));
    clipped_text(painter, clip, lit ? kLineLit : kLine, {r.x + 7, r.y + top + 18 + 4 * larger},
                 shortened(painter, kLine, closed ? say({"a circle", "ein Kreis"}) : line_of(s), r.w - 32));
    draw_lamp(surface, painter, lamp_of(s.id), {r.x + r.w - 17, r.y + r.h - 16}, clip);
}

void ChartScreen::draw_chart_area(Surface& surface, NativePainter& painter, const Places& at) {
    const View& v = view(at);
    const ChartDetail& detail = kChartDetails[v.shown];
    const render::Point corner{at.chart.x - place_->chart.scroll.x, at.chart.y - place_->chart.scroll.y};
    const render::Rect& clip = at.chart;
    const ChartArt* art = art_->chart.get();
    const auto placed = [&](render::Point p) { return render::Point{p.x + corner.x, p.y + corner.y}; };
    constexpr std::uint32_t kTicksPerSlot = 3;
    constexpr int kSlots = 14;
    const int pulse = access_look().calm ? -1 : static_cast<int>(ticks_ / kTicksPerSlot % kSlots);
    for (const ChartLine& line : v.drawing.lines) {
        // A light runs along the ways of the chosen station.
        const bool own = line.way.station == place_->chart.station;
        Pipe pipe{painter, art, clip, detail.thick, kLights[line.lost ? 1 : 0], own ? pulse : -1};
        const std::size_t count = line.corners.size();
        for (std::size_t i = 0; i + 1 < count; ++i) {
            pipe.piece(placed(line.corners[i]), placed(line.corners[i + 1]), i > 0, i + 2 < count);
        }
        for (std::size_t i = 1; i + 1 < count; ++i) {
            pipe.corner(placed(line.corners[i]), placed(line.corners[i - 1]), placed(line.corners[i + 1]));
        }
    }
    for (std::size_t i = 0; i < chart().stations.size(); ++i) {
        render::Rect r = v.drawing.cards[i];
        r.x += corner.x;
        r.y += corner.y;
        if (meets(r, clip)) {
            draw_card(surface, painter, at, chart().stations[i], r);
        }
    }
    for (const ChartLine& line : v.drawing.lines) {
        draw_head(painter, art, placed(line.corners.back()), line.down, line.lost, detail, clip);
    }
    // Where a line can be taken hold of; a way that leads nowhere yet shows it by a red one.
    for (const ChartSocket& s : v.drawing.sockets) {
        const render::Point p = placed(s.at);
        if (detail.words == 0 || (!s.open && s.way.station != place_->chart.station)) {
            continue;
        }
        const bool red = s.open || s.lost;
        fill(surface.pixels(), {p.x - 3, p.y - 3, 7, 7}, clip, painter.colour(kMetalLight));
        fill(surface.pixels(), {p.x - 2, p.y - 2, 5, 5}, clip, painter.colour(kOutline));
        fill(surface.pixels(), {p.x - 1, p.y - 1, 3, 3}, clip, painter.colour(kLights[red ? 1 : 0].core));
    }
    // The words of the ways, on plates of their own.
    for (const ChartLine& line : v.drawing.lines) {
        const render::Point begin = placed(line.corners.front());
        const render::Rect near{begin.x - 100, begin.y - 20, 200, 40};
        if (detail.words == 0 || !meets(near, clip)) {
            continue;
        }
        const render::Rect r = plate_at(at, line);
        const std::string word = plate_word(line.way, r.w - 10);
        if (word.empty()) {
            continue;
        }
        const std::size_t kind = line.lost ? 1 : 0;
        const bool lit = place_->chart.pick == line.way || (!keys_ && seen_way_ == line.way);
        if (art != nullptr && !art->plate[kind].empty() && !art->plate_end[kind].empty()) {
            constexpr std::array<PictureSpan, 2> kFront{{{2, 8}, {71, 72, true}}};
            constexpr std::array<PictureSpan, 1> kEnd{{{134, 140}}};
            constexpr std::array<PictureSpan, 3> kRows{{{0, 5}, {10, 11, true}, {17, 22}}};
            draw_parts(surface, art->plate[kind], kFront, kRows, {r.x, r.y, r.w - 6, r.h}, clip);
            draw_parts(surface, art->plate_end[kind], kEnd, kRows, {r.x + r.w - 6, r.y, 6, r.h}, clip);
        } else {
            fill(surface.pixels(), r, clip, painter.colour(kMetalLight));
            fill(surface.pixels(), {r.x + 1, r.y + 1, r.w - 2, r.h - 2}, clip, painter.colour(kLights[kind].edge));
        }
        TextLook look = kPlate;
        look.body = lit ? formats::Vga6{63, 50, 12} : look.body;
        clipped_text(painter, clip, look, {r.x + r.w / 2, r.y + 4}, word, TextPlace::centre);
    }
    if (chart().stations.empty()) {
        ReadingInk ink(painter, *at.font, kWords);
        ink.lines({clip.x + 20, clip.y + 20},
                  say({"There is no station yet. Add a map.", "Noch gibt es keine Station. Nimm eine Karte."}),
                  clip.w - 40, 2);
    }
    if (drag_ == Drag::way && moved_ && pulled_) {  // the line that is pulled now
        if (const auto from = socket(*pulled_)) {
            const ChartWay* way = editor::find_way(chart(), *pulled_);
            const bool lost = way != nullptr && way->kind == WayKind::lost;
            const std::uint8_t colour = painter.colour(kLights[lost ? 1 : 0].core);
            fill(surface.pixels(), {std::min(from->x, pointer_.x), from->y - 1, std::abs(pointer_.x - from->x) + 1, 2},
                 clip, colour);
            fill(surface.pixels(), {pointer_.x - 1, std::min(from->y, pointer_.y), 2, std::abs(pointer_.y - from->y)},
                 clip, colour);
        }
    } else if (drag_ == Drag::card && moved_) {  // where the card would stand
        const editor::Cell cell = v.drawing.cell_at({pointer_.x - corner.x, pointer_.y - corner.y}, detail);
        const render::Rect r{
            corner.x + kChartMargin.w + (cell.column - v.drawing.first.column) * (detail.card.w + detail.gap.w),
            corner.y + kChartMargin.h + (cell.row - v.drawing.first.row) * (detail.card.h + detail.gap.h),
            detail.card.w, detail.card.h};
        const std::uint8_t colour = painter.colour(kFieldWords);
        for (const render::Rect& side : {render::Rect{r.x, r.y, r.w, 2}, render::Rect{r.x, r.y + r.h - 2, r.w, 2},
                                         render::Rect{r.x, r.y, 2, r.h}, render::Rect{r.x + r.w - 2, r.y, 2, r.h}}) {
            fill(surface.pixels(), side, clip, colour);
        }
    }
    // An arrow at each edge behind which the story goes on.
    const std::uint8_t more = painter.colour(kAnswer);
    const ChartPlace& place = place_->chart;
    const std::int32_t mid_x = clip.x + clip.w / 2, mid_y = clip.y + clip.h / 2;
    for (std::int32_t i = 0; i < 6; ++i) {
        const std::int32_t half = i;
        if (place.scroll.x > 0) {
            surface.pixels().fill_rect({clip.x + 2 + i, mid_y - half, 1, 2 * half + 1}, more);
        }
        if (place.scroll.x + clip.w < v.drawing.size.w) {
            surface.pixels().fill_rect({clip.x + clip.w - 3 - i, mid_y - half, 1, 2 * half + 1}, more);
        }
        if (place.scroll.y > 0) {
            surface.pixels().fill_rect({mid_x - half, clip.y + 2 + i, 2 * half + 1, 1}, more);
        }
        if (place.scroll.y + clip.h < v.drawing.size.h) {
            surface.pixels().fill_rect({mid_x - half, clip.y + clip.h - 3 - i, 2 * half + 1, 1}, more);
        }
    }
}

// The small chart: a line for each station in the order of the way, what lies beside the main way a little further in.
void ChartScreen::draw_list(Surface& surface, NativePainter& painter, const Places& at) {
    const View& v = view(at);
    const std::int32_t pitch = at.font->pitch() + kListGap;
    const std::int32_t rows = at.chart.h / pitch;
    const auto first = static_cast<std::size_t>(std::max(place_->chart.scroll.y / pitch, 0));
    std::vector<std::size_t> number(chart().stations.size(), 0);
    for (std::size_t i = 0; i < v.order.size(); ++i) {
        number[v.order[i]] = i + 1;
    }
    const auto number_of = [&](const std::string& id) {
        const auto s = std::ranges::find(chart().stations, id, &ChartStation::id);
        return number[static_cast<std::size_t>(s - chart().stations.begin())];
    };
    ReadingInk ink(painter, *at.font, kWords), bright(painter, *at.font, kFieldWords), quiet(painter, *at.font, kQuiet),
        wrong(painter, *at.font, kWrong);
    const ChartPlace& place = place_->chart;
    for (std::size_t i = first; i < std::min(v.order.size(), first + static_cast<std::size_t>(rows)); ++i) {
        const ChartStation& s = chart().stations[v.order[i]];
        const render::Rect r{at.chart.x + 4, at.chart.y + static_cast<std::int32_t>(i - first) * pitch, at.chart.w - 8,
                             pitch};
        const bool lit = s.id == (place.pick ? place.aim : place.station);
        const bool closed = place.pick && v.closed.contains(s.id);
        if (lit) {
            draw_field_ground(painter, r, keys_ && place_->focus == kChart ? kLitGround : kChosenGround, kChosenEdge);
        }
        draw_lamp(surface, painter, lamp_of(s.id), {r.x + 10, r.y + (pitch - 12) / 2}, at.chart);
        const std::int32_t text = r.y + kListGap / 2;
        const std::string count = std::format("{}", i + 1);
        const std::int32_t numbers = r.x + 26, names = numbers + at.font->width("000") + 8 + v.indent[i] * 12;
        (lit ? bright : ink).line({numbers + at.font->width("000") - at.font->width(count), text}, count);
        // What comes after it, by the numbers of the lines.
        std::string on;
        for (const ChartWay& w : s.ways) {
            if (w.to.empty() && !w.open()) {
                continue;
            }
            const std::string to = w.to.empty() ? std::string{"?"} : std::format("{}", number_of(w.to));
            const std::string name = w.kind == WayKind::answer && w.only_if.en.empty()
                                         ? std::format("{}", &w - s.ways.data() + 1)
                                         : way_name(w, true);
            on += on.empty() ? "" : ", ";
            on += name.empty() ? std::format("{} {}", say({"then", "dann"}), to) : std::format("{} > {}", name, to);
        }
        const std::int32_t right = r.x + r.w - 6;
        const auto cut = [&](std::string t, std::int32_t room) {
            if (at.font->width(t) <= room) {
                return t;
            }
            while (!t.empty() && at.font->width(t + "...") > room) {
                drop_last_character(t);
            }
            return t + "...";
        };
        constexpr std::int32_t kWaysPart = 38;  // per cent of the line
        on = cut(std::move(on), r.w * kWaysPart / 100);
        const bool open = std::ranges::any_of(s.ways, &ChartWay::open);
        (open ? wrong : lit ? bright : quiet).line({right - at.font->width(on), text}, on);
        const std::int32_t room = right - at.font->width(on) - 10 - names;
        const std::string kind = std::format(" ({})", closed ? say({"a circle", "ein Kreis"}) : line_of(s));
        const std::string title = cut(s.title, room);
        const std::int32_t width = (closed ? quiet : lit ? bright : ink).line({names, text}, title);
        if (width + at.font->width(kind) <= room) {
            (lit ? bright : quiet).line({names + width, text}, kind);
        }
    }
    if (v.order.size() > static_cast<std::size_t>(rows)) {
        const std::string seen =
            std::format("{} - {} / {}", first + 1, std::min(v.order.size(), first + static_cast<std::size_t>(rows)),
                        v.order.size());
        painter.text(metal_list::kDim, {at.saved.x - 90, at.saved.y + 4}, seen, TextPlace::right);
    }
}

// ---- the panel ------------------------------------------------------------------------------------------------------

void ChartScreen::draw_station(NativePainter& painter, const Places& at) {
    const ChartStation* s = chosen();
    const std::int32_t left = at.station.x + kEdge;
    if (at.tabs.empty()) {
        painter.text(editor_places::kHeading, {left, at.station.y + 8}, say({"The station", "Die Station"}));
    }
    ReadingInk ink(painter, *at.font, kWords), quiet(painter, *at.font, kQuiet), warn(painter, *at.font, kWarn);
    if (s == nullptr) {
        ink.lines({left, at.station.y + kHeadingRows + 12},
                  say({"Choose a station in the picture.", "Wähle eine Station im Bild."}), at.station.w - 2 * kEdge,
                  2);
        return;
    }
    const auto label = [&](render::Point p, const std::string& words, std::int32_t room) {
        painter.text(kLabelLook, p, words);
        heard(words, painter.width(kLabelLook, words), room);
    };
    constexpr std::array<Bilingual, 5> kNames{{{"Name of the map", "Name der Karte"},
                                               {"Name of the scene", "Name der Szene"},
                                               {"Name of the choice", "Name der Entscheidung"},
                                               {"Name of the ending", "Name des Endes"},
                                               {"Name", "Name"}}};
    label({at.title.x, at.title.y - 11}, say(kNames[static_cast<std::size_t>(s->kind)]), at.title.w);
    if (at.by_hand.w > 0) {
        const std::string words = say({"Something here was made by hand. It stays as it is.",
                                       "Hier wurde etwas von Hand gemacht. Es bleibt, wie es ist."});
        const std::size_t count = warn.lines({at.by_hand.x, at.by_hand.y}, words, at.by_hand.w, 2);
        heard(words, count > 2 ? at.by_hand.w + 1 : 0, at.by_hand.w);
    }
    if (at.picture.w > 0) {
        const render::Rect inner{at.picture.x + 6, at.picture.y + 6, at.picture.w - 13, at.picture.h - 12};
        const editor::Plan* plan = work().plan_of(s->id);
        if (const editor::GalaxyFacts* galaxy = work().galaxy_of_map(s->id); plan != nullptr && galaxy != nullptr) {
            // The map's own galaxy with the homes in it.
            constexpr formats::Vga6 kOwn{24, 54, 24}, kRival{63, 30, 24};
            std::vector<StarMapName> names;
            for (int e = 0; e <= static_cast<int>(plan->rivals.size()); ++e) {
                if (const int star = editor::home_of(*galaxy, e); star >= 0) {
                    names.push_back(
                        {star,
                         e == 0 ? say({"you", "du"}) : race_name(plan->rivals[static_cast<std::size_t>(e) - 1].race),
                         e == 0 ? kOwn : kRival, true});
                }
            }
            NativePainter stars(painter.surface(), art_->stars.colours, art_->metal->fonts.get());
            draw_star_map(stars, art_->stars, *galaxy, inner, names, {});
        } else {
            const PixelImage& picture = picture_of(*s, {inner.w, inner.h});
            const std::array<PictureSpan, 1> columns{{{0, inner.w}}}, rows{{{0, inner.h}}};
            draw_parts(painter.surface(), picture, columns, rows, inner, at.picture);
        }
        if (art_->chart && !art_->chart->window.empty()) {
            constexpr std::array<PictureSpan, 3> kAcross{{{0, 12}, {53, 56, true}, {67, 79}}};
            constexpr std::array<PictureSpan, 3> kDown{{{0, 10}, {20, 23, true}, {68, 77}}};
            draw_parts(painter.surface(), art_->chart->window, kAcross, kDown, at.picture, at.picture, true);
        }
    }
    if (s->kind == StationKind::map && at.facts.h > 0) {
        ink.lines({at.facts.x, at.facts.y}, facts_of(*s), at.facts.w,
                  static_cast<std::size_t>(at.facts.h / at.font->pitch()));
    }
    if (at.page_row.w > 0) {
        const std::size_t page = s->pages == 0 ? 0 : std::min(place_->chart.page, s->pages - 1) + 1;
        const std::string words =
            std::format("{} {} {} {}", say({"Page", "Seite"}), page, say({"of", "von"}), s->pages);
        const std::int32_t room = at.page_buttons[0].x - at.page_row.x - kSocket - 2;
        // A page not everybody sees says when, as far as there is room.
        const editor::Words only_if = editor::page_of(work().document(), *s, place_->chart.page).only_if;
        if (only_if.en.empty()) {
            label({at.page_row.x, at.page_row.y + 6}, words, room);
        } else {
            painter.text(kLabelLook, {at.page_row.x, at.page_row.y + 6},
                         shortened(painter, kLabelLook,
                                   std::format("{}: {} {}", page, say({"if", "wenn"}), said(only_if)), room));
        }
    }
    if (s->kind == StationKind::choice) {
        label({at.area.x, at.area.y - 11}, say({"The question", "Die Frage"}), at.area.w);
        const std::string answers = say({"The answers, and where they lead", "Die Antworten, und wohin sie führen"});
        label({at.area.x, at.answers_top + 2}, answers, at.station.w - 2 * kEdge);
    }
    for (std::size_t i = 0; i < at.way_names.size(); ++i) {
        const render::Rect& r = at.way_names[i];
        const ChartWay& way = s->ways[at.first_way + i];
        const bool plain = way.only_if.en.empty() && way.kind != WayKind::result;
        const std::string words = way_name(way, false);
        painter.text(kLabelLook, {r.x, r.y + (r.h - 10) / 2 + 1}, shortened(painter, kLabelLook, words, r.w));
        if (plain) {  // the author's own words may be cut, the status line has all of them
            heard(words, painter.width(kLabelLook, words), r.w);
        }
    }
    if (at.area.w > 0) {
        const editor::ChartText text = editor::page_of(work().document(), *s, place_->chart.page);
        const TypedField field = field_of(kPage, at);
        const bool typing = place_->focus == kPage;
        const std::size_t end = draw_read_lines(painter, *at.font, field, text.words,
                                                typing ? place_->edit : TextEdit{}, place_->chart.first_line, typing);
        const std::size_t count = field.all_lines(text.words).size();
        if (count > at.area_rows) {  // how much of it is seen, in the corner of the field
            const std::string more = std::format("{} / {}", end, count);
            const std::int32_t width = at.font->width(more);
            const render::Point p{at.area.x + at.area.w - width - 4, at.area.y + at.area.h - at.font->pitch() - 1};
            painter.surface().pixels().fill_rect({p.x - 3, p.y, width + 5, at.font->pitch()},
                                                 painter.colour(kAreaGround));
            quiet.line(p, more);
        }
    }
}

void ChartScreen::draw_campaign(NativePainter& painter, const Places& at) {
    const std::int32_t left = at.campaign.x + kEdge;
    if (at.tabs.empty()) {
        painter.text(editor_places::kHeading, {left, at.campaign.y + 8}, say({"The campaign", "Die Kampagne"}));
    }
    const auto label = [&](render::Point p, Bilingual words) {
        painter.text(kLabelLook, p, say(words));
        heard(say(words), painter.width(kLabelLook, say(words)), at.campaign.w - 2 * kEdge);
    };
    label({at.campaign_title.x, at.campaign_title.y - 11}, {"Name of the campaign", "Name der Kampagne"});
    if (!at.starts.empty()) {
        label({at.starts[0].x, at.starts[0].y - 11}, {"The story begins with", "Die Geschichte beginnt mit"});
    }
    label({left, at.stories_top + 2}, {"Ready-made stories", "Fertige Geschichten"});
    constexpr std::array<Bilingual, editor::kStories> kAbout{{{"your map and an ending", "deine Karte und ein Ende"},
                                                              {"one after the other", "eine nach der anderen"},
                                                              {"two maps, two endings", "zwei Karten, zwei Enden"},
                                                              {"three maps and scenes", "drei Karten und Szenen"},
                                                              {"one map, two endings", "eine Karte, zwei Enden"}}};
    ReadingInk ink(painter, *at.font, kWords), quiet(painter, *at.font, kQuiet), warn(painter, *at.font, kWarn);
    for (std::size_t i = 0; i < at.story_words.size(); ++i) {
        const render::Rect& r = at.story_words[i];
        const std::string words = say(kAbout[i]);
        const auto most = static_cast<std::size_t>(std::max(r.h / at.font->pitch(), 1));
        const std::size_t count = text_lines(words, r.w, at.font->measure()).size();
        const std::int32_t rows = static_cast<std::int32_t>(std::min(count, most)) * at.font->pitch();
        ink.lines({r.x, r.y + (r.h - rows) / 2}, words, r.w, most);
        heard(words, count > most ? r.w + 1 : 0, r.w);
    }
    if (at.campaign_note.h > 0) {
        const bool by_hand = chart().by_hand || std::ranges::any_of(chart().stations, &ChartStation::by_hand);
        const auto most = static_cast<std::size_t>(at.campaign_note.h / at.font->pitch());
        const std::string words =
            by_hand ? say({"This campaign has parts that were made by hand. They stay as they are, so there are no "
                           "ready-made stories for it.",
                           "In dieser Kampagne wurde einiges von Hand gemacht. Das bleibt, wie es ist, darum gibt es "
                           "für sie keine fertigen Geschichten."})
                    : say({"Your first map stays in each of them.", "Deine erste Karte bleibt in jeder davon."});
        const std::size_t count =
            (by_hand ? warn : quiet).lines({at.campaign_note.x, at.campaign_note.y}, words, at.campaign_note.w, most);
        heard(words, count > most ? at.campaign_note.w + 1 : 0, at.campaign_note.w);
    }
}

void ChartScreen::draw_status(NativePainter& painter, const Places& at) {
    std::vector<Spot> buttons;
    status_spots(buttons, at);
    std::int32_t right = at.status.x + at.status.w - kEdge;
    for (const Spot& s : buttons) {
        if (s.rect.y >= at.status.y) {  // in a small window the button of the list stands beside the tabs
            right = std::min(right, s.rect.x - kEdge);
        }
    }
    const bool trouble = work().lamp() == Lamp::outside || work().lamp() == Lamp::not_saved;
    const editor::Point* p = point();
    const Advice::Kind kind = p != nullptr ? p->kind : Advice::Kind::fine;
    const bool plain = !note_.empty() || kind == Advice::Kind::fine || place_->chart.pick;
    ReadingInk ink(painter, *at.font, trouble ? kWrong : plain ? kAnswer : kind == Advice::Kind::look ? kWarn : kWrong);
    const std::int32_t left = at.status.x + kEdge;
    std::string words = status();
    std::size_t count = text_lines(words, right - left, at.font->measure()).size();
    if (count > 2 && p != nullptr &&
        words.starts_with(said(p->text))) {  // the counter goes, not the end of the sentence
        words = said(p->text);
        count = text_lines(words, right - left, at.font->measure()).size();
    }
    const std::int32_t rows = static_cast<std::int32_t>(std::min<std::size_t>(count, 2)) * at.font->pitch();
    ink.lines({left, at.status.y + (at.status.h - rows) / 2 + 1}, words, right - left, 2);
    heard(words, count > 2 ? right - left + 1 : 0, right - left);
    const std::string lamp = say(lamp_words(work().lamp()));
    // Beside the tabs of a narrow panel "saved" has room, the longer words only a lamp.
    const std::int32_t beside = at.tabs.empty()               ? at.saved.x - 110
                                : at.list_all.y < at.status.y ? at.list_all.x + at.list_all.w + kSocket
                                                              : at.tabs.back().x + at.tabs.back().w + kSocket;
    painter.text(trouble ? kNotSaved : kSaved, {at.saved.x, at.saved.y + 4},
                 shortened(painter, kSaved, lamp, at.saved.x - beside), TextPlace::right);
}

void ChartScreen::draw_spot(NativePainter& painter, NativePainter& metal, const Places& at, const Spot& s) {
    const MetalArt& art = *art_->metal;
    const bool lit = keys_ && place_->focus == s.id;
    switch (s.kind) {
        case Spot::Kind::button:
            draw_socket(metal, art, s.rect);
            draw_button(metal, art.button, s.rect, s.label, (held_ == s.id && inside_) || (s.on && !lit), s.enabled);
            break;
        case Spot::Kind::lamp: {
            metal.lamp(art.switches[s.on ? 1 : 0], {s.rect.x, s.rect.y + 2});
            ReadingInk ink(painter, *at.font, s.on ? kFieldWords : kWords);
            const std::int32_t width = ink.line({s.rect.x + 28, s.rect.y + (s.rect.h - at.font->pitch()) / 2}, s.label);
            heard(s.label, width, s.rect.w - 28);
            break;
        }
        case Spot::Kind::field: {
            draw_field_ground(painter, s.rect,
                              lit    ? kLitGround
                              : s.on ? kOpenGround
                                     : kFieldGround,
                              s.on ? kChosenEdge : kEdgeLight);
            const bool start = s.id >= kStart;
            const std::size_t number = static_cast<std::size_t>(s.id - (start ? kStart : kWay));
            const ChartWay* way = editor::find_way(chart(), {start ? std::string{} : place_->chart.station, number});
            // A small arrow: the way leads there.
            const bool lost = way != nullptr && way->kind == WayKind::lost, open = way != nullptr && way->open();
            const std::uint8_t colour = painter.colour(kLights[lost || open ? 1 : 0].core);
            const std::int32_t mid = s.rect.y + s.rect.h / 2;
            for (std::int32_t i = 0; i < 4; ++i) {
                painter.surface().pixels().fill_rect({s.rect.x + 5 + i, mid - 3 + i, 1, 7 - 2 * i}, colour);
            }
            ReadingInk ink(painter, *at.font, open ? kWrong : kFieldWords);
            std::string words = s.label;
            const std::int32_t room = s.rect.w - 18;
            while (!words.empty() && at.font->width(words) > room) {
                drop_last_character(words);
            }
            ink.line({s.rect.x + 14, s.rect.y + (s.rect.h - at.font->pitch()) / 2 + 1}, words);
            break;
        }
        case Spot::Kind::text: {
            const bool typing = place_->focus == s.id;
            std::string text;
            if (s.id == kCampaignTitle) {
                text = work().plan().title;
            } else if (const ChartStation* station = chosen()) {
                text =
                    s.id == kStationTitle
                        ? station->title
                        : editor::answer_of(work().document(), *station, static_cast<std::size_t>(s.id - kReply)).words;
            }
            (void)draw_read_line(painter, *at.font, s.rect, text, typing ? place_->edit : TextEdit{}, typing);
            if (!typing && s.id >= kReply && s.id < kWay &&
                place_->chart.answer == static_cast<std::size_t>(s.id - kReply)) {
                // The answer that REMOVE IT is about.
                painter.surface().pixels().fill_rect({s.rect.x, s.rect.y, 2, s.rect.h}, painter.colour(kAnswer));
            }
            break;
        }
        case Spot::Kind::key:
        case Spot::Kind::area:
        case Spot::Kind::map:
            break;  // drawn with the frame and with the page
    }
}

void ChartScreen::draw(Surface& surface) {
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
    if (at.chart.w > 0 && !at.list) {
        backdrop_->draw_sky(painter, art_->stars, at.chart);
        draw_chart_area(surface, painter, at);
    }
    // The strips below the chart lie inside the window, so the frame comes after them.
    const auto strip = [&](render::Rect r) {
        pixels.fill_rect(r, painter.colour(kStripGround));
        pixels.fill_rect({r.x, r.y, r.w, 1}, painter.colour(kEdgeLight));
    };
    strip(at.status);
    if (at.adds_row.w > 0) {
        strip({at.chart.x, at.adds_row.y, at.chart.w, at.adds_row.h});
    }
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
    if (at.list) {
        draw_list(surface, painter, at);
    }
    if (at.station.w > 0) {
        draw_station(painter, at);
    }
    if (at.campaign.w > 0) {
        draw_campaign(painter, at);
    }
    if (at.adds_row.w > 0) {
        const std::string label = place_->chart.pick ? say({"There:", "Dort:"}) : say({"Add:", "Dazu:"});
        painter.text(editor_places::kHeading, {at.adds_row.x, at.adds_row.y + 8}, label);
        heard(label, painter.width(editor_places::kHeading, label), at.adds[0].x - at.adds_row.x - kSocket);
    }
    draw_status(painter, at);
    key = 0;
    std::array<ConsoleKey, 2> ends{};
    for (const Spot& s : all) {
        std::int32_t drawn = 0;
        const ConsoleKey look{s.label, held_ == s.id && inside_, s.enabled, &drawn};
        if (s.kind != Spot::Kind::key) {
            draw_spot(painter, metal, at, s);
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
    // The keys are at a card: light alone shows it. In the list the line itself is lit.
    if (keys_ && place_->focus == kChart && !at.list) {
        if (const auto r = card(place_->chart.pick ? place_->chart.aim : place_->chart.station)) {
            draw_field_mark(surface, *r);
        }
    }
    if (held_ && *held_ >= kAdd && *held_ < kOverview && at.chart.contains(pointer_)) {  // carried onto the chart
        const auto under = std::ranges::find(all, *held_, &Spot::id);
        painter.text(kNameLit, {pointer_.x + 12, pointer_.y - 4}, std::format("+ {}", under->label));
    }
}

}  // namespace openmoo2::ui
