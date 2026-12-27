// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The pictures of the page "console" of the campaign editor (editor_console.cpp): the star map in the window of the
// main screen, the goals and the words in its panel. What is read for a long time is written in the reading font,
// headings, buttons and names on the map in the game's letters.
#include <algorithm>
#include <format>

#include "editor_places.hpp"
#include "openmoo2/ui/editor_screen.hpp"
#include "openmoo2/ui/map_layout.hpp"

namespace openmoo2::ui {

using namespace editor_spot;
using namespace editor_places;
using editor::FieldKind;
using metal_list::kDim;

namespace {

// Texts on the dark ground of the panel.
constexpr formats::Vga6 kWords{45, 49, 55}, kFieldWords{58, 60, 63}, kAnswer{32, 60, 28}, kQuiet{30, 33, 38};
constexpr formats::Vga6 kWarn{62, 60, 26}, kWrong{63, 34, 26};
constexpr formats::Vga6 kPanelGround{0, 3, 4}, kStripGround{2, 4, 7}, kBoxGround{1, 4, 7}, kChosenGround{3, 8, 18},
    kAreaGround{1, 2, 4};
constexpr formats::Vga6 kFieldGround{3, 7, 22}, kOpenGround{8, 17, 46}, kLitGround{14, 30, 62};
constexpr formats::Vga6 kEdgeDark{5, 6, 8}, kEdgeLight{22, 25, 32}, kChosenEdge{30, 38, 56};
constexpr formats::Vga6 kMarkGround{8, 17, 46};
constexpr TextLook kSaved{.font = 2, .shade = {26, 28, 32}, .body = {44, 47, 52}, .hspace = 1};
constexpr TextLook kNotSaved{.font = 2, .shade = {30, 6, 2}, .body = {63, 28, 18}, .hspace = 1};

// A sunken field with a thin edge.
void draw_field_ground(NativePainter& painter, render::Rect r, formats::Vga6 ground, formats::Vga6 light) {
    render::Framebuffer8& pixels = painter.surface().pixels();
    pixels.fill_rect(r, painter.colour(light));
    pixels.fill_rect({r.x, r.y, r.w - 1, r.h - 1}, painter.colour(kEdgeDark));
    pixels.fill_rect({r.x + 1, r.y + 1, r.w - 2, r.h - 2}, painter.colour(ground));
}

// A piece of a text that is typed, with its part of the marking and with the cursor when that stands in it: a line
// under its place, as the fields of the game have it.
void draw_read_part(NativePainter& painter, ReadingInk& ink, render::Point at, const std::string& text,
                    const TextEdit& edit, TextLine part, bool cursor) {
    const ReadingFont& font = ink.font();
    const std::string_view all = text;
    const auto left_of = [&](std::size_t place) {
        return font.width(all.substr(part.from, std::min(place, part.to) - part.from));
    };
    render::Framebuffer8& pixels = painter.surface().pixels();
    const auto [from, to] = edit.marked(text);
    const std::size_t begin = std::max(from, part.from), end = std::min(to, part.to);
    if (from != to && begin <= end && to > part.from) {
        // A line break inside the marking shows as a small piece behind the line.
        const std::int32_t behind = to > part.to && part.to < text.size() ? 4 : 0;
        const std::int32_t left = left_of(begin);
        pixels.fill_rect({at.x + left - 1, at.y, left_of(end) - left + 1 + behind, font.pitch()},
                         painter.colour(kMarkGround));
    }
    ink.line(at, all.substr(part.from, part.to - part.from));
    if (cursor) {
        const std::size_t place = edit.cursor(text);
        const std::size_t next = next_sign(text, place);
        const std::int32_t left = left_of(std::max(place, part.from));
        const std::int32_t wide = place < part.to ? left_of(next) - left : font.width("n");
        pixels.fill_rect({at.x + left, at.y + font.base() + 2, std::max(wide, 3), font.height() > 8 ? 2 : 1},
                         painter.colour(kFieldWords));
    }
}

}  // namespace

// The frame as it was put together last: it changes only with the canvas, the title and a held key.
struct EditorScreen::FramePicture {
    ConsoleFrame frame{};
    std::int32_t title = -1;
    std::optional<std::size_t> held{};
    WideFrame picture{};
};

// The star field behind the map, which changes only with the map's place.
struct EditorScreen::Sky {
    render::Rect area{};
    render::Framebuffer8 picture{};
};

void EditorScreen::draw_sky(NativePainter& painter, render::Rect area) {
    render::Framebuffer8& pixels = painter.surface().pixels();
    if (sky_ && sky_->area == area) {
        pixels.blit(sky_->picture, {area.x, area.y});
        return;
    }
    draw_star_sky(painter, art_->stars, area);
    sky_ = std::make_shared<Sky>();
    sky_->area = area;
    sky_->picture.resize({area.w, area.h});
    for (std::int32_t y = 0; y < area.h; ++y) {
        const auto from =
            pixels.row(area.y + y).subspan(static_cast<std::size_t>(area.x), static_cast<std::size_t>(area.w));
        std::ranges::copy(from, sky_->picture.row(y).begin());
    }
}

void EditorScreen::draw_console_frame(Surface& surface, NativePainter& painter, const Places& at) {
    const ConsoleFrameArt& art = *art_->frame;
    std::optional<std::size_t> held;
    std::size_t key = 0;
    for (const Spot& s : spots()) {
        if (s.kind == Spot::Kind::key && s.id != kPlay && s.id != kZoom && s.id != kZoom + 1) {
            if (held_ == s.id && inside_) {
                held = key;
            }
            ++key;
        }
    }
    const std::int32_t title = console_title_width(painter, at.frame, plan().title);
    if (!picture_ || !(picture_->frame == at.frame) || picture_->title != title || picture_->held != held) {
        const PixelImage made = console_frame_picture(art, at.frame, title, held);
        picture_ = std::make_shared<FramePicture>();
        picture_->frame = at.frame;
        picture_->title = title;
        picture_->held = held;
        picture_->picture.pixels.resize(made.size);
        picture_->picture.opaque.assign(made.pixels.size(), 0);
        const auto to = picture_->picture.pixels.pixels();
        for (std::size_t i = 0; i < made.pixels.size(); ++i) {
            if (made.pixels[i] != PixelImage::kClear) {
                to[i] = static_cast<std::uint8_t>(made.pixels[i]);
                picture_->picture.opaque[i] = 1;
            }
        }
    }
    draw_wide_frame(surface.pixels(), picture_->picture);
    draw_console_title(painter, at.frame, plan().title);
}

// Each goal in a box of its own; its fields are spots and drawn as such.
void EditorScreen::draw_goals(NativePainter& painter, NativePainter& metal, const Places& at) {
    const Sentences all = sentences(at);
    if (all.bottom - at.sentence_gap > at.sentences.y + at.sentences.h && heard_) {
        heard_("goals", all.bottom, at.sentences.y + at.sentences.h);
    }
    const std::int32_t left = at.goals.x + 8, width = at.goals.w - 16;
    for (std::size_t i = 0; i < all.tops.size(); ++i) {
        const editor::Task& t = plan().tasks[i];
        const std::int32_t next = i + 1 < all.tops.size() ? all.tops[i + 1] : all.bottom;
        const bool chosen = t.id == place_->task;
        const render::Rect box{left, all.tops[i] - 5, width, next - all.tops[i] - at.sentence_gap + 7};
        draw_field_ground(painter, box, chosen ? kChosenGround : kBoxGround, chosen ? kChosenEdge : kEdgeLight);
        // Lit when it must be reached; the sentence says the same.
        metal.lamp(art_->metal->switches[t.must ? 1 : 0], {box.x + 5, all.tops[i] + (at.sentence_pitch - 14) / 2});
    }
    ReadingInk ink(painter, *at.goal_font, kWords);
    for (const SentencePart& w : all.words) {
        ink.line(w.at, w.text);
    }
    if (plan().tasks.empty()) {
        ReadingInk quiet(painter, *at.font, kWords);
        quiet.lines({left + 4, at.sentences.y},
                    say({"There is nothing to do yet. Take a card.", "Noch gibt es nichts zu tun. Nimm eine Karte."}),
                    width - 8, 3);
    }
}

void EditorScreen::draw_open_field(NativePainter& painter, const Places& at) {
    ReadingInk ink(painter, *at.font, kAnswer);
    const std::string words = field_words();
    const std::size_t count = ink.lines({at.open.x, at.open.y}, words, at.open.w, 2);
    if (heard_) {
        heard_(words, count > 2 ? at.open.w + 1 : at.open.w, at.open.w);
    }
    const editor::Task* t = chosen_task();
    if (t == nullptr) {
        return;
    }
    if (const auto number = editor::number_of(*t, place_->field); number && at.goals.w > 0) {
        const std::string text = place_->field == FieldKind::until && number->value == 0
                                     ? say({"no limit", "ohne"})
                                     : std::format("{}", number->value);
        ReadingInk bright(painter, *at.font, kFieldWords);
        const std::int32_t left = at.less.x + at.less.w, room = at.more.x - left, w = at.font->width(text);
        bright.line({left + (room - w) / 2, at.less.y + (at.less.h - at.font->pitch()) / 2}, text);
        if (heard_) {
            heard_(text, w, room);
        }
    }
    if (place_->field == FieldKind::star) {
        const auto letters =
            std::ranges::count_if(t->name, [](char c) { return (static_cast<unsigned char>(c) & 0xC0U) != 0x80U; });
        const std::string text = std::format("{} {} {}", letters, say({"of", "von"}), campaign::kStarNameLetters);
        ReadingInk quiet(painter, *at.font, kQuiet);
        const std::int32_t left = at.star_name.x + at.star_name.w + 8;
        const std::int32_t w = quiet.line({left, at.star_name.y + 2}, text);
        if (heard_) {
            heard_(text, w, at.open.x + at.open.w - left);
        }
    }
}

void EditorScreen::draw_area(NativePainter& painter, const Places& at) {
    draw_field_ground(painter, at.area, kAreaGround, kEdgeLight);
    const std::string& text = place_->after_victory ? plan().end : plan().begin;
    const std::vector<TextLine> all = area_lines();
    const std::size_t cursor = line_of(all, place_->edit.cursor(text));
    ReadingInk ink(painter, *at.font, kFieldWords);
    const std::size_t end = std::min(all.size(), first_line_ + at.area_lines);
    for (std::size_t i = std::min(first_line_, end); i < end; ++i) {
        draw_read_part(painter, ink,
                       {at.area.x + 4, at.area.y + 2 + static_cast<std::int32_t>(i - first_line_) * at.area_pitch},
                       text, place_->edit, all[i], place_->focus == kArea && i == cursor);
    }
    if (all.size() > at.area_lines) {
        const std::string more = std::format("{} / {}", end, all.size());
        painter.text(kDim, {at.area.x + at.area.w, at.area.y + at.area.h + 4}, more, TextPlace::right);
        heard(painter, kDim, more, at.area.w);
    }
}

void EditorScreen::draw_console_status(NativePainter& painter, const Places& at) {
    using Lamp = editor::Work::Lamp;
    using Kind = editor::Advice::Kind;
    std::vector<Spot> buttons;
    status_spots(buttons);
    std::int32_t right = at.status.x + at.status.w - 8;
    for (const Spot& s : buttons) {
        right = std::min(right, s.rect.x - 8);
    }
    const Kind kind = work().advice().kind;
    const bool trouble = work().lamp() == Lamp::outside || work().lamp() == Lamp::not_saved;
    ReadingInk ink(painter, *at.font,
                   trouble                                ? kWrong
                   : !note_.empty() || kind == Kind::fine ? kAnswer
                   : kind == Kind::look                   ? kWarn
                                                          : kWrong);
    const std::int32_t left = at.status.x + 8;
    const std::string words = status();
    const std::size_t count = text_lines(words, right - left, at.font->measure()).size();
    const std::int32_t rows = static_cast<std::int32_t>(std::min<std::size_t>(count, 2)) * at.font->pitch();
    ink.lines({left, at.status.y + (at.status.h - rows) / 2 + 1}, words, right - left, 2);
    if (heard_) {
        heard_(words, count > 2 ? right - left + 1 : right - left, right - left);
    }
    // Whether it is saved, above the goals.
    const std::string lamp = lamp_words();
    painter.text(trouble ? kNotSaved : kSaved, {at.saved.x, at.saved.y + 4}, lamp, TextPlace::right);
    const std::int32_t beside =
        at.tabs.empty() ? at.goals.x + 8 + painter.width(kHeading, say({"What is there to do?", "Was ist zu tun?"}))
                        : at.tabs.back().x + at.tabs.back().w;
    heard(painter, kSaved, lamp, at.saved.x - beside - 6);
}

void EditorScreen::draw_console_spot(NativePainter& painter, NativePainter& metal, const Places& at, const Spot& s) {
    const MetalArt& art = *art_->metal;
    const bool down = held_ == s.id && inside_;
    switch (s.kind) {
        case Spot::Kind::button:
            draw_socket(metal, art, s.rect);
            // Under the light of the keys the chosen tab has its dark word: orange on bright metal is hard to read.
            draw_button(metal, art.button, s.rect, s.label, down || (s.on && !(keys_ && place_->focus == s.id)),
                        s.enabled);
            break;
        case Spot::Kind::lamp: {
            if (s.id >= kHandGoal) {
                break;  // its sentence stands there already
            }
            metal.lamp(art.switches[s.on ? 1 : 0], {s.rect.x, s.rect.y + 2});
            ReadingInk ink(painter, *at.font, s.on ? kFieldWords : kWords);
            const std::int32_t width = ink.line({s.rect.x + 28, s.rect.y + (s.rect.h - at.font->pitch()) / 2}, s.label);
            if (heard_) {
                heard_(s.label, width, s.rect.w - 28);
            }
            break;
        }
        case Spot::Kind::field: {
            // The keys light the field itself: a lit ground under its bright words.
            const bool lit = keys_ && place_->focus == s.id;
            draw_field_ground(painter, s.rect,
                              lit    ? kLitGround
                              : s.on ? kOpenGround
                                     : kFieldGround,
                              s.on ? kChosenEdge : kEdgeLight);
            ReadingInk ink(painter, *at.goal_font, kFieldWords);
            ink.line({s.rect.x + 3, s.rect.y + at.field_up}, s.label);
            break;
        }
        case Spot::Kind::text: {
            draw_field_ground(painter, s.rect, kAreaGround, kEdgeLight);
            ReadingInk ink(painter, *at.font, kFieldWords);
            const std::string& text = chosen_task()->name;
            const bool typing = place_->focus == s.id;
            // A long name shows the part with the cursor; a click counts by the same part.
            const TextEdit edit = typing ? place_->edit : TextEdit{};
            const TextWidth width = at.font->measure();
            const LineView view = line_view(text, edit.cursor(text), s.rect.w - 8, width);
            const std::int32_t lead = ink.line({s.rect.x + 4, s.rect.y + 2}, view.lead);
            draw_read_part(painter, ink, {s.rect.x + 4 + lead, s.rect.y + 2}, text, edit, {view.from, view.to}, typing);
            if (heard_) {
                heard_(text, lead + width(std::string_view{text}.substr(view.from, view.to - view.from)), s.rect.w - 8);
            }
            break;
        }
        case Spot::Kind::key:
        case Spot::Kind::area:
        case Spot::Kind::map:
            break;  // drawn with the frame and with the page
    }
}

void EditorScreen::draw_console(Surface& surface) {
    if (!art_->frame) {
        return;
    }
    const Places at = console_places();
    surface.fill(0);
    surface.set_palette(art_->frame->colours);
    surface.set_pointer_images(art_->frame->pointer_images);
    NativePainter painter(surface, art_->frame->colours, art_->metal->fonts.get());
    NativePainter metal(surface, art_->metal->palette, art_->metal->fonts.get());
    // Where no map is, the ground of the panel.
    surface.pixels().fill_rect(at.frame.work(), painter.colour(kPanelGround));
    if (at.map.w > 0) {
        draw_map(painter, at.map, true);
    }
    // The strips below the map lie inside the window, so the frame comes after them.
    render::Framebuffer8& pixels = surface.pixels();
    const auto strip = [&](render::Rect r) {
        pixels.fill_rect({r.x, r.y, r.w, r.h}, painter.colour(kStripGround));
        pixels.fill_rect({r.x, r.y, r.w, 1}, painter.colour(kEdgeLight));
    };
    strip(at.status);
    if (at.cards_row.w > 0 && at.map.w > 0) {
        strip({at.map.x, at.cards_row.y, at.map.w, at.cards_row.h});
    }
    draw_console_frame(surface, painter, at);

    if (at.goals.w > 0) {
        draw_goals(painter, metal, at);
    }
    if (at.open.w > 0) {
        draw_open_field(painter, at);
    }
    if (at.words.w > 0) {
        draw_area(painter, at);
    }
    if (at.tabs.empty()) {
        painter.text(kHeading, {at.goals.x + 8, at.goals.y + 8}, say({"What is there to do?", "Was ist zu tun?"}));
        painter.text(kHeading, {at.words.x + 8, at.words.y + 8}, say({"The words", "Der Text"}));
    }
    if (at.cards_row.w > 0) {
        const std::string label = say({"Another goal:", "Noch ein Ziel:"});
        painter.text(kHeading, {at.cards_row.x, at.cards_row.y + 8}, label);
        heard(painter, kHeading, label, at.cards[0].x - at.cards_row.x - 4);
    }
    draw_console_status(painter, at);

    std::size_t key = 0;
    std::array<ConsoleKey, 2> ends{};
    const std::vector<Spot> all = spots();
    for (const Spot& s : all) {
        std::int32_t drawn = 0;
        const ConsoleKey look{s.label, held_ == s.id && inside_, s.enabled, &drawn};
        if (s.kind != Spot::Kind::key) {
            draw_console_spot(painter, metal, at, s);
        } else if (s.id == kPlay) {
            draw_console_go(painter, *art_->frame, at.frame, look);
            constexpr std::int32_t kGoRoom = 45;
            if (heard_) {
                heard_(s.label, drawn, kGoRoom);
            }
        } else if (s.id == kZoom || s.id == kZoom + 1) {
            ends[static_cast<std::size_t>(s.id - kZoom)] = {s.label, look.held, look.enabled};
        } else {
            draw_console_key(painter, at.frame, key, look);
            if (heard_) {
                heard_(s.label, drawn, at.frame.word(key).w - 6);
            }
            ++key;
        }
    }
    draw_console_zoom(painter, *art_->frame, at.frame, ends);
}

}  // namespace openmoo2::ui
