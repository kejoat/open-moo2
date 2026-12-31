// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The picture of the table of all texts (editor_texts.hpp): rows with the place and both languages in the reading font,
// and below them the two fields, inside the frame of the main screen.
#include <algorithm>
#include <array>
#include <utility>

#include "editor_places.hpp"
#include "editor_texts_places.hpp"
#include "openmoo2/ui/editor_texts.hpp"
#include "openmoo2/ui/field_mark.hpp"

namespace openmoo2::ui {

using namespace editor_parts;
using namespace editor_spot;
using namespace editor_texts;
using namespace texts_spot;
using Lamp = editor::Work::Lamp;

namespace {

constexpr TextLook kSaved{.font = 2, .shade = {26, 28, 32}, .body = {44, 47, 52}, .hspace = 1};
constexpr TextLook kNotSaved{.font = 2, .shade = {30, 6, 2}, .body = {63, 28, 18}, .hspace = 1};

// The beginning of a text on one line; more than fits is not looked at.
std::string first_line(std::string_view text) {
    constexpr std::size_t kMost = 400;  // bytes, more than any column shows
    std::size_t end = std::min(text.size(), kMost);
    while (end < text.size() && end > 0 && (static_cast<unsigned char>(text[end]) & 0xC0U) == 0x80U) {
        --end;
    }
    std::string out{text.substr(0, end)};
    std::ranges::replace(out, '\n', ' ');
    return out;
}

}  // namespace

void TextsScreen::heard(std::string_view text, std::int32_t width, std::int32_t room) const {
    if (heard_) {
        heard_(text, width, room);
    }
}

void TextsScreen::draw_rows(NativePainter& painter, const Places& at) {
    render::Framebuffer8& pixels = painter.surface().pixels();
    const ReadingFont& font = *at.font;
    draw_field_ground(painter, {at.list.x - 1, at.list.y - 1, at.list.w + 2, at.list.h + 2}, kBoxGround, kEdgeLight);
    ReadingInk plain(painter, font, kWords), bright(painter, font, kFieldWords), quiet(painter, font, kAnswer),
        gap(painter, font, kWarn);
    const editor::TextTable& all = table();
    // The heads of the columns.
    const std::int32_t head = at.list.y - font.pitch() - 4;
    const std::array<std::string, 3> heads{say({"Where", "Wo"}), said(editor::language_name(all.main)),
                                           all.other.empty() ? std::string{} : said(editor::language_name(all.other))};
    for (std::size_t i = 0; i < heads.size(); ++i) {
        quiet.line({at.columns[i], head}, cut_line(font, heads[i], at.widths[i]));
    }
    const std::size_t rows = fit(at), first = std::min(place_->texts.first, all.rows.size());
    for (std::size_t i = first; i < std::min(all.rows.size(), first + rows); ++i) {
        const editor::TextRow& row = all.rows[i];
        const render::Rect r{at.list.x, at.list.y + static_cast<std::int32_t>(i - first) * at.row, at.list.w, at.row};
        const bool on = i == chosen(), lit = on && keys_ && place_->focus == kTexts;
        if (on) {
            pixels.fill_rect(r, painter.colour(lit ? kLitGround : kOpenGround));
        }
        const std::int32_t y = r.y + 2;
        ReadingInk& ink = on ? bright : plain;
        (on ? bright : quiet).line({at.columns[0], y}, cut_line(font, station_of(row), at.widths[0]));
        ink.line({at.columns[1], y}, cut_line(font, first_line(row.words), at.widths[1]));
        if (all.other.empty()) {
            continue;
        }
        if (row.there) {
            ink.line({at.columns[2], y}, cut_line(font, first_line(row.other), at.widths[2]));
        } else if (row.optional) {  // the player reads the other text of the guide then: no gap
            const std::string none = say({"(can be left out)", "(kann fehlen)"});
            quiet.line({at.columns[2], y}, none);
            heard(none, font.width(none), at.widths[2]);
        } else {  // colour never stands alone
            const std::string none = say({"(missing)", "(fehlt)"});
            gap.line({at.columns[2], y}, none);
            heard(none, font.width(none), at.widths[2]);
        }
    }
    if (all.rows.size() > rows) {
        const auto count = static_cast<std::int32_t>(all.rows.size()), shown = static_cast<std::int32_t>(rows);
        const std::int32_t height = std::max(at.list.h * shown / count, 8);
        const std::int32_t top = (at.list.h - height) * static_cast<std::int32_t>(first) / std::max(count - shown, 1);
        pixels.fill_rect({at.list.x + at.list.w - 5, at.list.y, 4, at.list.h}, painter.colour(kEdgeDark));
        pixels.fill_rect({at.list.x + at.list.w - 5, at.list.y + top, 4, height}, painter.colour(kEdgeLight));
    }
}

void TextsScreen::draw_fields(NativePainter& painter, const Places& at) {
    const editor::TextRow* r = row();
    if (r == nullptr) {
        return;
    }
    const editor::TextTable& all = table();
    const ReadingFont& font = *at.font;
    ReadingInk quiet(painter, font, kAnswer);
    for (const bool main : {true, false}) {
        const std::size_t side = main ? 0 : 1;
        const render::Rect& label = at.labels[side];
        if (!main && all.other.empty()) {
            const std::string words = say({"A second language?", "Eine zweite Sprache?"});
            quiet.line({label.x, label.y}, words);
            heard(words, font.width(words), label.w);
            continue;
        }
        const std::string language = said(editor::language_name(main ? all.main : all.other));
        const std::string words = main ? std::format("{} - {}", language, station_of(*r)) : language;
        quiet.line({label.x, label.y}, cut_line(font, words, label.w));
        const TypedField field = field_of(main, at);
        const bool typing = place_->focus == (main ? kMainText : kOtherText);
        const std::string& text = main ? r->words : r->other;
        const TextEdit edit = typing ? place_->edit : TextEdit{};
        if (field.lines) {
            (void)draw_read_lines(painter, font, field, text, edit, typing ? place_->texts.first_line : std::size_t{0},
                                  typing);
        } else {
            (void)draw_read_line(painter, font, field.rect, text, edit, typing);
        }
    }
}

void TextsScreen::draw_status(NativePainter& painter, const Places& at) {
    std::int32_t right = at.status.x + at.status.w - kEdge;
    for (const Spot& s : spots()) {
        if (s.kind == Spot::Kind::button && s.rect.y >= at.status.y) {
            right = std::min(right, s.rect.x - kEdge);
        }
    }
    const bool trouble = work().lamp() == Lamp::outside || work().lamp() == Lamp::not_saved;
    const bool gaps = note_.empty() && !table().other.empty() && table().missing() > 0;
    ReadingInk ink(painter, *at.font, trouble ? kWrong : gaps ? kWarn : kAnswer);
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

void TextsScreen::draw(Surface& surface) {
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
    const std::string heading = say({"All texts", "Alle Texte"});
    painter.text(editor_places::kHeading, at.heading, heading);
    heard(heading, painter.width(editor_places::kHeading, heading), at.other.x - kSocket - at.heading.x);
    draw_rows(painter, at);
    draw_fields(painter, at);
    draw_status(painter, at);
    key = 0;
    std::array<ConsoleKey, 2> ends{};
    for (const Spot& s : all) {
        std::int32_t drawn = 0;
        const ConsoleKey look{s.label, held_ == s.id && inside_, s.enabled, &drawn};
        if (s.kind == Spot::Kind::button) {
            draw_socket(metal, *art_->metal, s.rect);
            draw_button(metal, art_->metal->button, s.rect, s.label, look.held, s.enabled);
        } else if (s.kind != Spot::Kind::key) {
            continue;  // the list and the fields are drawn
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
