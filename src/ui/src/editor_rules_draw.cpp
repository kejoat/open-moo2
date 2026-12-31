// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The pictures of the page "goals and events" of the campaign editor (editor_rules.hpp): the star map with the marks of
// what speaks of a star, the time line, the list, and the sentences of the chosen one in the reading font.
#include <algorithm>
#include <format>
#include <utility>

#include "editor_places.hpp"
#include "editor_rules_places.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/editor_chart.hpp"
#include "openmoo2/ui/field_mark.hpp"
#include "openmoo2/ui/tutorial_marks.hpp"

namespace openmoo2::ui {

using namespace editor_parts;
using namespace editor_rules;
using namespace editor_spot;
using namespace rules_spot;
using editor::Advice;
using editor::LineKind;
using editor::Rule;
using editor::RuleKind;
using editor::SlotKind;
using Lamp = editor::Work::Lamp;

namespace {

constexpr TextLook kLabelLook{.font = 2, .shade = {31, 17, 2}, .body = {63, 36, 4}, .outline = 1, .hspace = 1};
constexpr TextLook kTurnLook{.font = 1, .shade = {16, 16, 18}, .body = {42, 42, 46}, .outline = 1, .hspace = 1};
constexpr TextLook kSaved{.font = 2, .shade = {26, 28, 32}, .body = {44, 47, 52}, .hspace = 1};
constexpr TextLook kNotSaved{.font = 2, .shade = {30, 6, 2}, .body = {63, 28, 18}, .hspace = 1};

// What each kind looks like on the map, on the time line and in the list: another colour and another shape.
constexpr formats::Vga6 kMust{24, 62, 24}, kMay{22, 40, 63}, kDefeat{63, 20, 14}, kEvent{63, 52, 12},
    kStart{44, 46, 52};
constexpr formats::Vga6 kMarkEdge{0, 0, 4}, kMarkLit{63, 63, 63};

formats::Vga6 colour_of(const Rule& r) {
    switch (r.ref.kind) {
        case RuleKind::goal:
            return r.must ? kMust : kMay;
        case RuleKind::defeat:
            return kDefeat;
        case RuleKind::event:
            return kEvent;
        case RuleKind::start:
            break;
    }
    return kStart;
}

// A mark of nine pixels: a round one for a goal, a cross for a defeat, a diamond for an event, a square for the start,
// a flag for the last turn of a goal.
void draw_mark(NativePainter& painter, const Rule& rule, render::Point at, bool lit, bool limit = false) {
    constexpr std::array<std::string_view, 9> kRound{".........", "..#####..", ".#######.", ".#######.", ".#######.",
                                                     ".#######.", ".#######.", "..#####..", "........."};
    constexpr std::array<std::string_view, 9> kCross{".........", ".##...##.", ".###.###.", "..#####..", "...###...",
                                                     "..#####..", ".###.###.", ".##...##.", "........."};
    constexpr std::array<std::string_view, 9> kDiamond{"....#....", "...###...", "..#####..", ".#######.", "#########",
                                                       ".#######.", "..#####..", "...###...", "....#...."};
    constexpr std::array<std::string_view, 9> kSquare{".........", ".#######.", ".#######.", ".#######.", ".#######.",
                                                      ".#######.", ".#######.", ".#######.", "........."};
    constexpr std::array<std::string_view, 9> kFlag{"..#......", "..####...", "..######.", "..######.", "..####...",
                                                    "..#......", "..#......", "..#......", "..#......"};
    const auto& shape = limit                               ? kFlag
                        : rule.ref.kind == RuleKind::goal   ? kRound
                        : rule.ref.kind == RuleKind::defeat ? kCross
                        : rule.ref.kind == RuleKind::event  ? kDiamond
                                                            : kSquare;
    render::Framebuffer8& pixels = painter.surface().pixels();
    const std::uint8_t edge = painter.colour(lit ? kMarkLit : kMarkEdge), body = painter.colour(colour_of(rule));
    for (const bool inner : {false, true}) {
        for (std::int32_t y = 0; y < 9; ++y) {
            for (std::int32_t x = 0; x < 9; ++x) {
                if (shape[static_cast<std::size_t>(y)][static_cast<std::size_t>(x)] != '#') {
                    continue;
                }
                if (inner) {
                    pixels.put({at.x + x, at.y + y}, body);
                } else {
                    pixels.fill_rect({at.x + x - 1, at.y + y, 3, 1}, edge);
                    pixels.fill_rect({at.x + x, at.y + y - 1, 1, 3}, edge);
                }
            }
        }
    }
}

}  // namespace

void MapRulesScreen::heard(std::string_view text, std::int32_t width, std::int32_t room) const {
    if (heard_) {
        heard_(text, width, room);
    }
}

void MapRulesScreen::draw_map(NativePainter& painter, const Places& at) {
    const editor::GalaxyFacts* g = galaxy();
    NativePainter stars(painter.surface(), art_->stars.colours, art_->metal->fonts.get());
    backdrop_->draw_sky(stars, art_->stars, at.map);
    if (g == nullptr || g->stars.empty()) {
        ReadingInk ink(painter, *at.font, kWords);
        const std::string words =
            say({"The stars of this map cannot be shown here. Places are chosen from a list.",
                 "Die Sterne dieser Karte sind hier nicht zu sehen. Orte werden aus einer Liste gewählt."});
        ink.lines({at.map.x + 20, at.map.y + 20}, words, at.map.w - 40, 4);
        return;
    }
    // The homes, then the places by their names; those of the chosen one are brighter.
    constexpr formats::Vga6 kOwn{24, 54, 24}, kRival{63, 30, 24}, kPlace{40, 44, 52}, kChosenPlace{63, 60, 30};
    std::vector<StarMapName> names;
    const JsonValue* empires = in_map({std::string{"empires"}});
    int rival = 0;
    for (const JsonValue& e : empires != nullptr ? empires->items : std::vector<JsonValue>{}) {
        const JsonValue *control = e.find("control"), *id = e.find("id");
        const bool own = control != nullptr && control->is_string() && control->string == "human";
        const int star = editor::home_of(*g, own ? 0 : ++rival);
        if (star >= 0 && id != nullptr && id->is_string()) {
            names.push_back({star, own ? say({"you", "du"}) : empire_name(id->string), own ? kOwn : kRival, true});
        }
    }
    const Rule* rule = chosen();
    struct Spoken {
        int star = -1;
        std::vector<const Rule*> by{};
    };
    std::vector<Spoken> spoken;
    const JsonValue* places = in_map({std::string{"places"}});
    for (const JsonValue& p : places != nullptr ? places->items : std::vector<JsonValue>{}) {
        const JsonValue *star = p.find("star"), *id = p.find("id");
        if (star == nullptr || !star->is_integer() || star->integer < 0 || star->integer >= std::ssize(g->stars) ||
            id == nullptr || !id->is_string()) {
            continue;
        }
        const int number = static_cast<int>(star->integer);
        const bool lit = rule != nullptr && std::ranges::find(rule->places, id->string) != rule->places.end();
        const bool home = std::ranges::find(names, number, &StarMapName::star) != names.end();
        if (!home || p.find("name") != nullptr) {
            names.push_back({number, editor::place_words(work().document(), station(), id->string, said_names_),
                             lit ? kChosenPlace : kPlace, false});
        }
        Spoken here{number};
        for (const Rule& r : rules()) {
            if (std::ranges::find(r.places, id->string) != r.places.end()) {
                here.by.push_back(&r);
            }
        }
        spoken.push_back(std::move(here));
    }
    constexpr std::int32_t kLargeMap = 300, kLargestMap = 480;
    const StarMapLook look{.larger = at.map.h < kLargeMap     ? std::size_t{0}
                                     : at.map.h < kLargestMap ? std::size_t{1}
                                                              : std::size_t{2},
                           .sky = true};
    draw_star_map(stars, art_->stars, *g, at.map, names, look);
    for (const Spoken& s : spoken) {
        // Beside the star, at its left where the map ends.
        constexpr std::size_t kMost = 4;
        const render::Point p = star_map_at(*g, at.map, s.star);
        const auto count = static_cast<std::int32_t>(std::min(s.by.size(), kMost));
        const std::int32_t width = count * 12;
        const bool right = p.x + 11 + width < at.map.x + at.map.w;
        for (std::int32_t i = 0; i < count; ++i) {
            const Rule& r = *s.by[static_cast<std::size_t>(i)];
            draw_mark(painter, r,
                      {right ? p.x + 11 + i * 12 : p.x - 11 - width + i * 12, std::max(p.y - 12, at.map.y + 2)},
                      rule != nullptr && r.ref == rule->ref);
        }
    }
    const auto mark = [&](int star) {
        const render::Point p = star_map_at(*g, at.map, star);
        draw_tutorial_mark(painter, art_->marks.get(),
                           {.kind = TutorialMarkKind::star, .place = {p.x - 11, p.y - 11, 23, 23}}, ticks_);
    };
    // The star of the open field, and the one the keys or the pointer are at.
    if (const std::string open = place_of_field(); !open.empty() && places != nullptr) {
        for (const JsonValue& p : places->items) {
            const JsonValue *star = p.find("star"), *id = p.find("id");
            if (id != nullptr && id->string == open && star != nullptr && star->is_integer() && star->integer >= 0 &&
                star->integer < std::ssize(g->stars)) {
                mark(static_cast<int>(star->integer));
            }
        }
    }
    if (keys_ && place_->focus == kMap && cursor_star_ >= 0) {
        const render::Point p = star_map_at(*g, at.map, cursor_star_);
        draw_field_mark(painter.surface(), {p.x - 11, p.y - 11, 23, 23});
    } else if (!keys_ && seen_star_ >= 0) {
        mark(seen_star_);
    }
}

void MapRulesScreen::draw_time(NativePainter& painter, const Places& at) {
    render::Framebuffer8& pixels = painter.surface().pixels();
    pixels.fill_rect(at.time, painter.colour(kStripGround));
    pixels.fill_rect({at.time.x, at.time.y, at.time.w, 1}, painter.colour(kEdgeLight));
    const bool lit = keys_ && place_->focus == kTimeLine;
    const std::int32_t line = at.time.y + at.time.h - 16, from = turn_at(at, 0), to = turn_at(at, turns_shown());
    pixels.fill_rect({from, line, to - from + 1, 1}, painter.colour(lit ? kMarkLit : kChosenEdge));
    // Numbers as close as they have room.
    constexpr std::array<int, 9> kSteps{5, 10, 20, 50, 100, 200, 500, 1000, 2000};
    int step = kSteps.back();
    for (const int s : kSteps) {
        constexpr std::int32_t kRoom = 36;
        if (static_cast<std::int64_t>(to - from) * s / std::max(turns_shown(), 1) >= kRoom) {
            step = s;
            break;
        }
    }
    for (int turn = 0; turn <= turns_shown(); turn += step) {
        const std::int32_t x = turn_at(at, turn);
        pixels.fill_rect({x, line - 2, 1, 5}, painter.colour(kChosenEdge));
        if (turn > 0) {
            painter.text(kTurnLook, {x, line + 5}, std::format("{}", turn), TextPlace::centre);
        }
    }
    const Rule* rule = chosen();
    const std::vector<Mark> all = marks(at);
    // The chosen one lies over the others.
    for (const bool top : {false, true}) {
        for (const Mark& m : all) {
            const Rule& r = rules()[m.rule];
            const bool own = rule != nullptr && r.ref == rule->ref;
            if (own != top) {
                continue;
            }
            draw_mark(painter, r, {m.rect.x, m.rect.y}, own, m.limit);
            if (own) {
                const int turn = dragging_ && drag_turn_ ? *drag_turn_ : m.limit ? r.until : r.turn;
                pixels.fill_rect({m.rect.x + 4, m.rect.y + 9, 1, std::max(line - m.rect.y - 9, 0)},
                                 painter.colour(kMarkLit));
                const std::string words = std::format("{} {}", say({"turn", "Spielzug"}), turn);
                const std::int32_t width = painter.width(kLabelLook, words);
                const bool right = m.rect.x + 14 + width < at.time.x + at.time.w;
                painter.text(kLabelLook, {right ? m.rect.x + 13 : m.rect.x - 4 - width, m.rect.y}, words);
            }
        }
    }
}

void MapRulesScreen::draw_rows(NativePainter& painter, const Places& at) {
    const RulesPlace& p = place_->rules;
    const std::vector<Row>& all = rows();
    render::Framebuffer8& pixels = painter.surface().pixels();
    draw_field_ground(painter, {at.list.x - 1, at.list.y - 1, at.list.w + 2, at.list.h + 2}, kBoxGround, kEdgeLight);
    // Its heading: what the list is about, and the letters that are looked for.
    constexpr std::array<Bilingual, 9> kHeadings{{{"Goals and events", "Ziele und Ereignisse"},
                                                  {"What is to be done?", "Was ist zu tun?"},
                                                  {"What happens?", "Was geschieht?"},
                                                  {"What loses the map?", "Was verliert die Karte?"},
                                                  {"What is there at the start?", "Was ist am Anfang da?"},
                                                  {"What must be so, too?", "Was muss noch gelten?"},
                                                  {"What else happens?", "Was geschieht noch?"},
                                                  {"What belongs to it?", "Was gehört dazu?"},
                                                  {"", ""}}};
    const std::string heading = p.open == Open::value ? question() : say(kHeadings[static_cast<std::size_t>(p.open)]);
    const std::int32_t room = (taking() ? at.close.x : at.saved.x - (at.tabs.empty() ? 116 : 0)) - at.heading.x - 10;
    if (taking()) {
        ReadingInk ink(painter, *at.font, kAnswer);
        const std::string words =
            p.find.empty() ? heading
                           : std::format("{} \"{}\"", say({"With these letters:", "Mit diesen Buchstaben:"}), p.find);
        ink.line({at.heading.x, at.heading.y + (at.heading.h - at.font->pitch()) / 2}, cut_line(*at.font, words, room));
        heard(words, p.find.empty() ? at.font->width(words) : 0, room);
    } else {
        painter.text(editor_places::kHeading, {at.heading.x, at.heading.y + 5}, heading);
        heard(heading, painter.width(editor_places::kHeading, heading), room);
    }
    const auto fit = static_cast<std::size_t>(std::max(at.list.h / at.row_pitch, 1));
    const std::size_t first = std::min(first_row(), all.size());
    const std::int32_t bar = all.size() > fit ? 6 : 0;
    ReadingInk plain(painter, *at.font, kWords), bright(painter, *at.font, kFieldWords),
        quiet(painter, *at.font, kQuiet), green(painter, *at.font, kAnswer);
    if (all.empty()) {
        const std::string words = taking()
                                      ? say({"Nothing here has these letters.", "Nichts hier hat diese Buchstaben."})
                                      : say({"There is nothing here yet. Add a goal or an event.",
                                             "Hier ist noch nichts. Füge ein Ziel oder ein Ereignis hinzu."});
        plain.lines({at.list.x + 6, at.list.y + 3}, words, at.list.w - 12, 3);
    }
    for (std::size_t i = first; i < std::min(all.size(), first + fit); ++i) {
        const Row& row = all[i];
        const render::Rect r{at.list.x, at.list.y + static_cast<std::int32_t>(i - first) * at.row_pitch,
                             at.list.w - bar, at.row_pitch};
        const std::int32_t text = r.y + (r.h - at.font->pitch()) / 2;
        if (row.heading) {
            painter.text(kLabelLook, {r.x + 5, r.y + (r.h - 10) / 2 + 1}, row.text);
            heard(row.text, painter.width(kLabelLook, row.text), r.w - 10);
            continue;
        }
        const Rule* rule = taking() ? nullptr : &rules()[row.number];
        const bool chosen_row = taking() ? i == p.row : p.rule == rule->ref;
        const bool lit = chosen_row && keys_ && place_->focus == (taking() ? kPick : kList);
        if (chosen_row && (lit || !taking())) {
            pixels.fill_rect(r, painter.colour(lit ? kLitGround : kOpenGround));
        }
        std::int32_t left = r.x + 6;
        if (rule != nullptr) {
            draw_mark(painter, *rule, {left, r.y + (r.h - 9) / 2}, chosen_row);
            left += 15;
        } else {
            left += 8;
        }
        const std::int32_t words = r.x + r.w - left - 4;
        ReadingInk& ink = !row.enabled ? quiet : row.on ? green : chosen_row ? bright : plain;
        ink.line({left, text}, cut_line(*at.font, row.text, words));
        if (taking() && p.open != Open::value) {
            heard(row.text, at.font->width(row.text), words);
        }
    }
    if (bar > 0) {
        const auto count = static_cast<std::int32_t>(all.size());
        const std::int32_t height = std::max(at.list.h * static_cast<std::int32_t>(fit) / count, 8);
        const std::int32_t top = (at.list.h - height) * static_cast<std::int32_t>(first) /
                                 std::max(count - static_cast<std::int32_t>(fit), 1);
        pixels.fill_rect({at.list.x + at.list.w - 5, at.list.y, 4, at.list.h}, painter.colour(kEdgeDark));
        pixels.fill_rect({at.list.x + at.list.w - 5, at.list.y + top, 4, height}, painter.colour(kEdgeLight));
    }
}

void MapRulesScreen::draw_sentences(NativePainter& painter, const Places& at) {
    const Rule* rule = chosen();
    if (rule == nullptr) {
        return;
    }
    const Flow& f = flow(at);
    const std::int32_t scroll = place_->rules.scroll, bottom = at.sentences.y + at.sentences.h;
    const auto y_of = [&](std::int32_t y) { return at.sentences.y + y - scroll; };
    const std::int32_t rows = at.font->pitch() + 3;
    const editor::RuleLine* line = chosen_line();
    render::Framebuffer8& pixels = painter.surface().pixels();
    for (const Flow::Handle& h : f.handles) {
        const bool own = line == &rule->lines[h.line];
        const std::int32_t top = std::max(y_of(h.rect.y - 1), at.sentences.y), end = std::min(y_of(h.bottom), bottom);
        if (own && end > top) {
            pixels.fill_rect({at.sentences.x, top, at.sentences.w - 6, end - top}, painter.colour(kChosenGround));
        }
    }
    ReadingInk plain(painter, *at.font, kWords), quiet(painter, *at.font, kQuiet), warn(painter, *at.font, kWarn);
    for (const Flow::Word& w : f.words) {
        if (const std::int32_t y = y_of(w.at.y); y >= at.sentences.y && y + rows - 2 <= bottom) {
            (w.by_hand ? warn : w.head ? quiet : plain).line({at.sentences.x + w.at.x, y}, w.text);
        }
    }
    if (f.bottom > at.sentences.h) {
        const std::int32_t height = std::max(at.sentences.h * at.sentences.h / f.bottom, 10);
        const std::int32_t top = (at.sentences.h - height) * scroll / std::max(f.bottom - at.sentences.h, 1);
        pixels.fill_rect({at.sentences.x + at.sentences.w - 4, at.sentences.y, 4, at.sentences.h},
                         painter.colour(kEdgeDark));
        pixels.fill_rect({at.sentences.x + at.sentences.w - 4, at.sentences.y + top, 4, height},
                         painter.colour(kEdgeLight));
    }
}

void MapRulesScreen::draw_answer(NativePainter& painter, const Places& at) {
    render::Framebuffer8& pixels = painter.surface().pixels();
    pixels.fill_rect({at.answer.x, at.answer.y - 3, at.answer.w, 1}, painter.colour(kEdgeLight));
    ReadingInk ink(painter, *at.font, kAnswer);
    const std::string words = question();
    const std::size_t count = ink.lines({at.answer.x, at.answer.y}, words, at.answer.w, 2);
    heard(words, count > 2 ? at.answer.w + 1 : 0, at.answer.w);
    const Field f = open_field();
    if (f.slot == nullptr) {
        return;
    }
    if (f.slot->kind == SlotKind::amount || f.slot->kind == SlotKind::whole) {
        const editor::RuleNumber n = editor::number_in(*f.part, *f.slot);
        const std::string text = std::format(
            "{}{}", n.values[n.levels ? std::min<std::size_t>(place_->rules.level, 2) : 0], n.share ? " %" : "");
        ReadingInk bright(painter, *at.font, kFieldWords);
        const std::int32_t left = at.less.x + at.less.w + kSocket, room = at.more.x - kSocket - left;
        const std::int32_t width = at.font->width(text);
        bright.line({left + (room - width) / 2, at.less.y + (at.less.h - at.font->pitch()) / 2}, text);
        heard(text, width, room);
        return;
    }
    if (const auto t = typed_of(f); t && t->what == Typed::What::place) {
        const auto letters =
            std::ranges::count_if(t->text, [](char c) { return (static_cast<unsigned char>(c) & 0xC0U) != 0x80U; });
        const std::string text = std::format("{} {} {}", letters, say({"of", "von"}), t->most);
        ReadingInk quiet(painter, *at.font, kQuiet);
        const std::int32_t left = at.name.x + at.name.w + 8;
        heard(text, quiet.line({left, at.name.y + 2}, text), at.answer.x + at.answer.w - left);
    }
}

void MapRulesScreen::draw_status(NativePainter& painter, const Places& at) {
    std::vector<Spot> buttons;
    status_spots(buttons, at);
    std::int32_t right = at.status.x + at.status.w - kEdge;
    for (const Spot& s : buttons) {
        if (s.rect.y >= at.status.y) {  // in a small window the button of the list stands beside the tabs
            right = std::min(right, s.rect.x - kEdge);
        }
    }
    const bool trouble = work().lamp() == Lamp::outside || work().lamp() == Lamp::not_saved;
    const std::vector<editor::Point> all = points();
    const Advice::Kind kind = all.empty() ? Advice::Kind::fine : all[std::min(point_, all.size() - 1)].kind;
    const int star = keys_ && place_->focus == kMap ? cursor_star_ : keys_ ? -1 : seen_star_;
    const bool plain = !note_.empty() || kind == Advice::Kind::fine || (galaxy() != nullptr && star >= 0);
    ReadingInk ink(painter, *at.font, trouble ? kWrong : plain ? kAnswer : kind == Advice::Kind::look ? kWarn : kWrong);
    const std::int32_t left = at.status.x + kEdge;
    std::string words = status();
    std::size_t count = text_lines(words, right - left, at.font->measure()).size();
    if (const std::string point = all.empty() ? std::string{} : said(all[std::min(point_, all.size() - 1)].text);
        count > 2 && !point.empty() && words.starts_with(point)) {  // the counter goes, not the end of the sentence
        words = point;
        count = text_lines(words, right - left, at.font->measure()).size();
    }
    editor_parts::draw_sentence(ink, *at.font, at.status, left, right, words);
    heard(words, count > 2 ? right - left + 1 : 0, right - left);
    if (at.tabs.empty() && taking()) {
        return;  // CLOSE stands there; what went wrong with saving is said in the line above
    }
    const std::string lamp = say(lamp_words(work().lamp()));
    const std::int32_t beside = at.tabs.empty()               ? at.saved.x - 110
                                : at.list_all.y < at.status.y ? at.list_all.x + at.list_all.w + kSocket
                                                              : at.tabs.back().x + at.tabs.back().w + kSocket;
    constexpr std::int32_t kClear = 4;  // the metal round the button before it, and a gap (#2828)
    const std::int32_t room = at.saved.x - beside - kClear;
    painter.text(trouble ? kNotSaved : kSaved, {at.saved.x, at.saved.y + 4}, shortened(painter, kSaved, lamp, room),
                 TextPlace::right);
    heard(lamp, painter.width(kSaved, lamp), room);
}

void MapRulesScreen::draw_spot(NativePainter& painter, NativePainter& metal, const Places& at, const Spot& s) {
    const MetalArt& art = *art_->metal;
    const bool lit = keys_ && place_->focus == s.id;
    switch (s.kind) {
        case Spot::Kind::button:
            draw_socket(metal, art, s.rect);
            draw_button(metal, art.button, s.rect, s.label, (held_ == s.id && inside_) || (s.on && !lit), s.enabled);
            if (s.id == kUp || s.id == kDown) {  // an arrow: the game's letters have none
                const std::int32_t sunk = held_ == s.id && inside_ ? 1 : 0, x = s.rect.x + s.rect.w / 2 + sunk;
                const std::uint8_t colour = metal.colour({4, 4, 6});  // on a dimmed face, too, as the words are (#2338)
                for (std::int32_t i = 0; i < 5; ++i) {
                    const std::int32_t row = s.id == kUp ? i : 4 - i;
                    painter.surface().pixels().fill_rect({x - i, s.rect.y + 7 + row + sunk, 2 * i + 1, 1}, colour);
                }
            }
            break;
        case Spot::Kind::lamp: {
            if (s.id >= kHandle) {  // where a line is taken hold of
                const std::uint8_t colour = painter.colour(lit ? kMarkLit : s.on ? kFieldWords : kEdgeLight);
                const std::int32_t x = s.rect.x + 4, y = s.rect.y + s.rect.h / 2 - 3;
                if (lit) {
                    painter.surface().pixels().fill_rect({s.rect.x, s.rect.y, s.rect.w - 1, s.rect.h},
                                                         painter.colour(kLitGround));
                }
                for (std::int32_t i = 0; i < 4; ++i) {
                    painter.surface().pixels().fill_rect({x + i, y + i, 1, 7 - 2 * i}, colour);
                }
                break;
            }
            metal.lamp(art.switches[s.on ? 1 : 0], {s.rect.x, s.rect.y + 2});
            ReadingInk ink(painter, *at.font, s.on ? kFieldWords : kWords);
            const std::int32_t width = ink.line({s.rect.x + 26, s.rect.y + (s.rect.h - at.font->pitch()) / 2}, s.label);
            heard(s.label, width, s.rect.w - 26);
            break;
        }
        case Spot::Kind::field: {
            const Flow& f = flow(at);
            const Flow::FieldAt& field = f.fields[static_cast<std::size_t>(s.id - kRuleField)];
            const bool missing = chosen()->lines[field.line].pieces[field.piece].missing;
            draw_field_ground(painter, s.rect,
                              lit    ? kLitGround
                              : s.on ? kOpenGround
                                     : kFieldGround,
                              s.on ? kChosenEdge : kEdgeLight);
            ReadingInk ink(painter, *at.font, missing ? kWrong : kFieldWords);
            ink.line({s.rect.x + 4, s.rect.y + 1}, cut_line(*at.font, s.label, s.rect.w - 8));
            break;
        }
        case Spot::Kind::text:
        case Spot::Kind::area: {
            const bool typing = place_->focus == s.id;
            const auto t = typed_of(open_field());
            const std::string text = t ? t->text : std::string{};
            if (s.kind == Spot::Kind::text) {
                (void)draw_read_line(painter, *at.font, s.rect, text, typing ? place_->edit : TextEdit{}, typing);
                break;
            }
            const TypedField field{.rect = at.text,
                                   .width = at.font->measure(),
                                   .lines = true,
                                   .pitch = at.font->pitch(),
                                   .rows = at.text_rows};
            const std::size_t end = draw_read_lines(painter, *at.font, field, text, typing ? place_->edit : TextEdit{},
                                                    place_->rules.first_line, typing);
            if (const std::size_t count = field.all_lines(text).size(); count > at.text_rows) {
                ReadingInk quiet(painter, *at.font, kQuiet);
                quiet.line({at.text.x, at.drop.y + 2}, std::format("{} / {}", end, count));
            }
            break;
        }
        case Spot::Kind::key:
        case Spot::Kind::map:
            break;  // drawn with the frame and with the page
    }
}

void MapRulesScreen::draw(Surface& surface) {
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
    if (at.map.w > 0) {
        draw_map(painter, at);
        draw_time(painter, at);
    }
    // The strips lie inside the window, so the frame comes after them.
    const auto strip = [&](render::Rect r) {
        pixels.fill_rect(r, painter.colour(kStripGround));
        pixels.fill_rect({r.x, r.y, r.w, 1}, painter.colour(kEdgeLight));
    };
    strip(at.status);
    if (at.adds_row.w > 0) {
        strip({at.adds_row.x - kEdge, at.adds_row.y, at.adds_row.w + 2 * kEdge, at.adds_row.h});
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
    const editor::ChartStation* map = work().chart().find(station());
    backdrop_->draw_frame(surface, painter, *art_->frame, at.frame,
                          map != nullptr && !map->title.empty() ? map->title : work().plan().title, held);
    if (at.list.w > 0) {
        draw_rows(painter, at);
    }
    if (at.sentences.w > 0 && !taking()) {
        draw_sentences(painter, at);
    }
    if (at.answer.w > 0 && !taking()) {
        draw_answer(painter, at);
    }
    if (at.adds_row.w > 0) {
        const std::string label = say({"Add:", "Dazu:"});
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
}

}  // namespace openmoo2::ui
