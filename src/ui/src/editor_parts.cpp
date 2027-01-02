// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "editor_parts.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <utility>

#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/editor_screen.hpp"
#include "openmoo2/ui/units.hpp"
#include "text_edit_draw.hpp"

namespace openmoo2::ui::editor_parts {

std::string shown_piece(editor::Piece piece, const EditorNames* names) {
    const bool sum = names != nullptr && piece.field == editor::FieldKind::count;
    return sum ? in_money(std::move(piece.text), names->money) : std::move(piece.text);
}

// ---- show me --------------------------------------------------------------------------------------------------------

using Where = editor::Target::Where;

bool can_show(const editor::Work& work, const editor::Target& target) {
    const bool of_campaign = target.where == Where::campaign || target.where == Where::texts ||
                             (target.where == Where::way && target.station.empty());
    return target.where != Where::file && (of_campaign || work.chart().find(target.station) != nullptr);
}

void open_check(EditorDesk& desk, EditorPage from) {
    EditorPlace& place = desk.place;
    CheckPlace& check = place.check;
    check.from = from;
    check.from_chart = place.from_chart;
    check.after_victory = place.after_victory;
    check.guide = place.guide;
    check.view = place.view;
    check.rules = place.rules;
    check.map = desk.work->has_map() ? desk.work->plan().map : std::string{};
}

void leave_check(EditorDesk& desk) {
    EditorPlace& place = desk.place;
    const CheckPlace& check = place.check;
    place.from_chart = check.from_chart;
    place.after_victory = check.after_victory;
    place.guide = check.guide;
    place.view = check.view;
    place.rules = check.rules;
    // A repair may have taken the open field away: the chosen goal or event stays, its fields begin anew.
    place.rules.line.clear();
    place.rules.part.clear();
    place.rules.member.clear();
    if (!check.map.empty()) {
        (void)desk.work->show_map(check.map);
    }
}

EditorPage aim_at(EditorDesk& desk, const editor::Target& target) {
    EditorPlace& place = desk.place;
    place.aim = target;
    place.focus = 0;
    if (target.where == Where::station && target.member == "reserved_leaders") {
        place.chart.leader = static_cast<int>(target.number);
    }
    const auto of_map = [&](EditorPage page) {
        if (!desk.work->show_map(target.station)) {
            place.aim = editor::Target{.where = Where::station, .station = target.station};
            return EditorPage::chart;
        }
        place.from_chart = true;
        place.guide = EditorPage::chart;
        place.after_victory = false;
        return page;
    };
    switch (target.where) {
        case Where::rule:
            if (place.rules.station != target.station) {
                place.rules = {};
                place.rules.station = target.station;
            }
            place.rules.from = EditorPage::chart;
            (void)desk.work->show_map(target.station);
            return EditorPage::rules;
        case Where::words:
            place.view = ConsoleView::words;
            return of_map(EditorPage::console);
        case Where::who:
            return of_map(EditorPage::who);
        case Where::galaxy:
            return of_map(EditorPage::galaxy);
        case Where::texts:
            place.texts = {};
            return EditorPage::texts;
        case Where::file:
        case Where::campaign:
        case Where::station:
        case Where::way:
        case Where::title:
        case Where::page:
        case Where::answer:
            break;
    }
    return EditorPage::chart;
}

std::string file_words(const editor::Target& target, bool german) {
    if (target.file.empty()) {
        return german ? "Das wird in den Dateien der Kampagne geändert." : "That is changed in the campaign's files.";
    }
    std::string out =
        std::format("{} {}", german ? "Geändert wird das in der Datei" : "That is changed in the file", target.file);
    if (target.line != 0) {
        out += std::format(", {} {}", german ? "Zeile" : "line", target.line);
    }
    return out + ".";
}

std::string cut_line(const ReadingFont& font, std::string text, std::int32_t room) {
    if (font.width(text) <= room) {
        return text;
    }
    while (!text.empty() && font.width(text + "...") > room) {
        drop_last_character(text);
    }
    return text + "...";
}

std::string fitted_sentence(const ReadingFont& font, std::string words, std::int32_t room) {
    const auto too_long = [&](const std::string& text) {
        return text_lines(text, room, font.measure()).size() > kStatusLines;
    };
    if (!too_long(words)) {
        return words;
    }
    while (!words.empty() && too_long(words + "...")) {
        drop_last_character(words);
    }
    while (words.ends_with(' ')) {
        words.pop_back();
    }
    return words + "...";
}

void draw_sentence(ReadingInk& ink, const ReadingFont& font, render::Rect status, std::int32_t left, std::int32_t right,
                   const std::string& words) {
    const std::string shown = fitted_sentence(font, words, right - left);
    const std::size_t count = text_lines(shown, right - left, font.measure()).size();
    const std::int32_t rows = static_cast<std::int32_t>(std::min(count, kStatusLines)) * font.pitch();
    ink.lines({left, status.y + (status.h - rows) / 2 + 1}, shown, right - left, kStatusLines);
}

std::unique_ptr<Screen> sentence_box(const EditorArt* art, bool german, const std::string& words) {
    if (words.empty() || art == nullptr || !art->metal || !art->metal->help) {
        return nullptr;
    }
    return std::make_unique<HelpBoxScreen>(art->metal->help, german ? "Hinweis" : "Note", words);
}

render::Rect list_button(render::Rect list, render::Rect status, render::Rect repair, bool repairs) {
    if (list.y >= status.y && list.x - status.x < kNarrowLine && !repairs) {
        list.x = repair.x + repair.w - list.w;
    }
    return list;
}

// ---- typing ---------------------------------------------------------------------------------------------------------

std::vector<TextLine> TypedField::all_lines(std::string_view text) const {
    return text_lines(text, std::max(rect.w - 8, 1), width);
}

void TypedField::show_cursor(std::string_view text, const TextEdit& edit, std::size_t& first) const {
    const std::vector<TextLine> all = all_lines(text);
    const std::size_t at = line_of(all, edit.cursor(text));
    const std::size_t seen = std::max<std::size_t>(rows, 1);
    const std::size_t lowest = all.size() > seen ? all.size() - seen : 0;
    first = std::min({first, at, lowest});
    if (at >= first + seen) {
        first = at + 1 - seen;
    }
}

std::size_t TypedField::place_at(const std::string& text, const TextEdit& edit, std::size_t first,
                                 render::Point at) const {
    if (!lines) {
        return typed_line_at({{rect.x + 4, rect.y + 4}, rect.w - 8}, text, edit, width, at);
    }
    const std::vector<TextLine> all = all_lines(text);
    const std::int64_t row = at.y < rect.y ? -1 : (at.y - rect.y) / pitch;
    const std::int64_t line = std::clamp<std::int64_t>(static_cast<std::int64_t>(first) + row, 0, std::ssize(all) - 1);
    const TextLine& on = all[static_cast<std::size_t>(line)];
    const std::size_t place =
        on.from + sign_at(std::string_view{text}.substr(on.from, on.to - on.from), at.x - rect.x - 4, width);
    return std::min(place, last_place(text, on));
}

TextEdit::Did TypedField::key(std::string& text, TextEdit& edit, const InputEvent& e, const TextRule& rule,
                              const TextTools* tools) const {
    if (lines && e.key == Key::enter) {
        return edit.insert(text, "\n", rule) ? TextEdit::Did::changed : TextEdit::Did::moved;
    }
    if (lines && (e.key == Key::up || e.key == Key::down || ((e.key == Key::home || e.key == Key::end) && !e.ctrl))) {
        const std::vector<TextLine> all = all_lines(text);
        const std::size_t cursor = edit.cursor(text), at = line_of(all, cursor);
        if (e.key == Key::home || e.key == Key::end) {
            edit.put(text, e.key == Key::home ? all[at].from : last_place(text, all[at]), e.shift);
        } else if (e.key == Key::down ? at + 1 < all.size() : at > 0) {
            const TextLine& to = all[e.key == Key::down ? at + 1 : at - 1];
            const std::string_view view = text;
            const std::int32_t x = width(view.substr(all[at].from, cursor - all[at].from));
            edit.put(text,
                     std::min(to.from + sign_at(view.substr(to.from, to.to - to.from), x, width), last_place(view, to)),
                     e.shift);
        }
        return TextEdit::Did::moved;
    }
    return edit.key(text, e, rule, tools);
}

// ---- the large pages ------------------------------------------------------------------------------------------------

std::int32_t letters_of(render::Size canvas) {
    const std::int32_t height = canvas.w < 1280 ? 7 : canvas.w < 1920 ? 8 : 9;
    return height + (!access_look().large_boxes ? 0 : canvas.w < kConsoleMiddle ? 1 : 2);
}

void draw_field_ground(NativePainter& painter, render::Rect r, formats::Vga6 ground, formats::Vga6 light) {
    render::Framebuffer8& pixels = painter.surface().pixels();
    pixels.fill_rect(r, painter.colour(light));
    pixels.fill_rect({r.x, r.y, r.w - 1, r.h - 1}, painter.colour(kEdgeDark));
    pixels.fill_rect({r.x + 1, r.y + 1, r.w - 2, r.h - 2}, painter.colour(ground));
}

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
                         painter.colour(kOpenGround));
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

std::int32_t draw_read_line(NativePainter& painter, const ReadingFont& font, render::Rect field,
                            const std::string& text, const TextEdit& edit, bool typing) {
    draw_field_ground(painter, field, kAreaGround, kEdgeLight);
    ReadingInk ink(painter, font, kFieldWords);
    // A long text shows the part with the cursor; a click counts by the same part.
    const TextWidth width = font.measure();
    const LineView view = line_view(text, edit.cursor(text), field.w - 8, width);
    const std::int32_t lead = ink.line({field.x + 4, field.y + 2}, view.lead);
    draw_read_part(painter, ink, {field.x + 4 + lead, field.y + 2}, text, edit, {view.from, view.to}, typing);
    return lead + width(std::string_view{text}.substr(view.from, view.to - view.from));
}

std::size_t draw_read_lines(NativePainter& painter, const ReadingFont& font, const TypedField& field,
                            const std::string& text, const TextEdit& edit, std::size_t first, bool typing) {
    draw_field_ground(painter, field.rect, kAreaGround, kEdgeLight);
    const std::vector<TextLine> all = field.all_lines(text);
    const std::size_t cursor = line_of(all, edit.cursor(text));
    ReadingInk ink(painter, font, kFieldWords);
    const std::size_t end = std::min(all.size(), first + field.rows);
    for (std::size_t i = std::min(first, end); i < end; ++i) {
        draw_read_part(painter, ink,
                       {field.rect.x + 4, field.rect.y + 2 + static_cast<std::int32_t>(i - first) * field.pitch}, text,
                       edit, all[i], typing && i == cursor);
    }
    return end;
}

// ---- the frame ------------------------------------------------------------------------------------------------------

void Backdrop::draw_sky(NativePainter& painter, const StarMapArt& art, render::Rect area) {
    render::Framebuffer8& pixels = painter.surface().pixels();
    if (sky_at_ == area) {
        pixels.blit(sky_, {area.x, area.y});
        return;
    }
    draw_star_sky(painter, art, area);
    sky_at_ = area;
    sky_.resize({area.w, area.h});
    for (std::int32_t y = 0; y < area.h; ++y) {
        const auto from =
            pixels.row(area.y + y).subspan(static_cast<std::size_t>(area.x), static_cast<std::size_t>(area.w));
        std::ranges::copy(from, sky_.row(y).begin());
    }
}

void Backdrop::draw_frame(Surface& surface, NativePainter& painter, const ConsoleFrameArt& art,
                          const ConsoleFrame& frame, std::string_view title, std::optional<std::size_t> held) {
    const std::int32_t width = console_title_width(painter, frame, title);
    if (!frame_ || !(frame_->frame == frame) || frame_->title != width || frame_->held != held) {
        const PixelImage made = console_frame_picture(art, frame, width, held);
        frame_.emplace();
        frame_->frame = frame;
        frame_->title = width;
        frame_->held = held;
        frame_->picture.pixels.resize(made.size);
        frame_->picture.opaque.assign(made.pixels.size(), 0);
        const auto to = frame_->picture.pixels.pixels();
        for (std::size_t i = 0; i < made.pixels.size(); ++i) {
            if (made.pixels[i] != PixelImage::kClear) {
                to[i] = static_cast<std::uint8_t>(made.pixels[i]);
                frame_->picture.opaque[i] = 1;
            }
        }
    }
    draw_wide_frame(surface.pixels(), frame_->picture);
    draw_console_title(painter, frame, title);
}

Transition ask_version(EditorDesk& desk, const EditorHost& host) {
    desk.version_asked = true;
    const auto choice = desk.work->question();
    return choice && host.choose_version
               ? host.choose_version(*choice, [&desk](bool take) { desk.take_version = take; })
               : Transition::stay();
}

std::optional<Transition> long_words(const EditorHost& host, const std::string& title, const std::string& words) {
    constexpr std::size_t kMost = 100;  // bytes; the line at the bottom of the narrowest page has room for so many
    return words.size() > kMost && host.show_box ? std::optional{host.show_box(title, words)} : std::nullopt;
}

std::optional<Transition> on_two_versions(EditorDesk& desk, const EditorHost& host,
                                          const std::function<Transition(int id)>& press) {
    if (const auto take = std::exchange(desk.take_version, std::nullopt)) {
        desk.version_asked = false;  // when it does not count, as there is another version by now, it is asked again
        return press(*take ? editor_spot::kTakeIt : editor_spot::kKeepMine);
    }
    if (desk.work->lamp() != editor::Work::Lamp::outside) {
        desk.version_asked = false;
        return std::nullopt;
    }
    return desk.version_asked || desk.work->typing() ? std::nullopt : std::optional{ask_version(desk, host)};
}

std::optional<editor::Words> before_leaving(EditorDesk& desk, bool& anyway) {
    editor::Work& work = *desk.work;
    const bool kept = work.rescue();  // the one try: a file that was held for a moment changes nothing in between
    if (editor::Words note = work.take_note(); !note.empty()) {  // nobody would read it any more
        return note;
    }
    if ((kept && work.beside().empty()) || std::exchange(anyway, true)) {
        return std::nullopt;
    }
    return kept ? editor::Words{work.beside().en + " Once more leaves.",
                                work.beside().de + " Noch einmal verlässt den Editor."}
                : editor::Words{
                      std::format("Not saved: {} Once more leaves all the same, and the last changes are lost.",
                                  work.why().en),
                      std::format("Nicht gespeichert: {} Noch einmal verlässt den Editor trotzdem, die letzten "
                                  "Änderungen gehen verloren.",
                                  work.why().de)};
}

editor::RuleNames data_names(std::shared_ptr<const EditorNames> names) {
    const auto of = [](const auto& list, int number) {
        return number >= 0 && static_cast<std::size_t>(number) < list.size() ? list[static_cast<std::size_t>(number)]
                                                                             : std::string{};
    };
    editor::RuleNames out;
    out.race = [names, of](int race) { return of(names->races, race); };
    out.data = [names, of](editor::SlotKind kind, int number) {
        return of(kind == editor::SlotKind::technology ? names->technologies
                  : kind == editor::SlotKind::building ? names->buildings
                                                       : names->leaders,
                  number);
    };
    out.hull = [names, of](int hull) { return of(names->hulls, hull); };
    out.money = names->money;
    return out;
}

Bilingual lamp_words(const editor::Work& work) noexcept {
    const auto lamp = work.lamp();
    if (work.checking() && lamp == editor::Work::Lamp::saving) {
        return {"checking ...", "prüft ..."};
    }
    constexpr std::array<Bilingual, 5> kLamps{{{"", ""},
                                               {"saved", "gespeichert"},
                                               {"saving ...", "speichert ..."},
                                               {"not saved", "ungesichert"},
                                               {"changed outside", "außen geändert"}}};
    return kLamps[static_cast<std::size_t>(lamp)];
}

void draw_lamp_words(const NativePainter& painter, const TextLook& look, render::Point at, const std::string& words,
                     std::int32_t room,
                     const std::function<void(std::string_view, std::int32_t, std::int32_t)>& heard) {
    const auto line = [&](const std::string& text, std::int32_t down) {
        painter.text(look, {at.x, at.y + down}, shortened(painter, look, text, room), TextPlace::right);
        if (heard) {
            heard(text, painter.width(look, text), room);
        }
    };
    constexpr std::int32_t kAlone = 4, kUpper = -2, kLower = 10;  // rows below `at`
    const std::size_t blank = words.find(' ');
    if (blank == std::string::npos || painter.width(look, words) <= room) {
        line(words, kAlone);
        return;
    }
    line(words.substr(0, blank), kUpper);
    line(words.substr(blank + 1), kLower);
}

}  // namespace openmoo2::ui::editor_parts
