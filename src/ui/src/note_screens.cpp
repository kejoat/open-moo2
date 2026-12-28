// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/note_screens.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <utility>

#include "metal_list.hpp"
#include "openmoo2/core/key_texts.hpp"
#include "openmoo2/core/log.hpp"
#include "text_edit_draw.hpp"

namespace openmoo2::ui {
namespace {

// Places in the panels, in pixels.
constexpr std::int32_t kWide = kNotesPanel.extra.w;
constexpr std::int32_t kScrollLeft = 344 + (kWide - 106);
constexpr std::int32_t kRuleDown = kMetalFirstRow + static_cast<std::int32_t>(kNotesRowsVisible) * kMetalRowPitch + 5;
constexpr std::int32_t kSignX = 36, kStarX = 56, kTextX = 190, kTextRight = kScrollLeft - 8;
constexpr std::int32_t kEditSignRow = 1;  // the first sign's row in the editor
constexpr std::int32_t kEditTextRow = 7;
constexpr std::size_t kEditLines = 4;  // of the text that are seen at once
constexpr std::int32_t kEditTextX = 96;

// The letters of the marks as pixels of the program's own, 5 wide and 7 high (bit 4 = the left column): the fonts'
// letters are taller than a mark's inside and lay on its frame (#1893).
struct MarkLetter {
    char letter;
    std::array<std::uint8_t, 7> rows;
};
constexpr std::array<MarkLetter, 7> kMarkLetters{{
    {'A', {0b01110, 0b10001, 0b10001, 0b11111, 0b10001, 0b10001, 0b10001}},
    {'B', {0b11110, 0b10001, 0b10001, 0b11110, 0b10001, 0b10001, 0b11110}},
    {'D', {0b11110, 0b10001, 0b10001, 0b10001, 0b10001, 0b10001, 0b11110}},
    {'N', {0b10001, 0b11001, 0b11001, 0b10101, 0b10011, 0b10011, 0b10001}},
    {'S', {0b01111, 0b10000, 0b10000, 0b01110, 0b00001, 0b00001, 0b11110}},
    {'V', {0b10001, 0b10001, 0b10001, 0b10001, 0b10001, 0b01010, 0b00100}},
    {'X', {0b10001, 0b10001, 0b01010, 0b00100, 0b01010, 0b10001, 0b10001}},
}};
constexpr render::Point kMarkLetterAt{3, 2};  // one column of black left and right of it at least, one row above, below

// Top of a row of the editor.
std::int32_t edit_row_top(std::int32_t row) noexcept {
    return kNotePanel.at.y + kMetalFirstRow + row * kMetalRowPitch;
}

// Pixels for a line of the text, and the whole field.
std::int32_t edit_text_room() noexcept {
    return kNotePanel.rect().w - 130;
}
render::Rect edit_text_rect() noexcept {
    return {kNotePanel.at.x + kEditTextX - 4, edit_row_top(kEditTextRow), edit_text_room() + 8,
            static_cast<std::int32_t>(kEditLines) * kMetalRowPitch};
}

// A note in one line: its line breaks as blanks.
std::string in_one_line(std::string text) {
    std::ranges::replace(text, '\n', ' ');
    return text;
}

}  // namespace

TextLook note_sign_look(NoteSign sign) noexcept {
    constexpr std::array<TextLook, kNoteSignCount> kLooks{{
        {.font = 2, .shade = {30, 6, 2}, .body = {63, 20, 12}},    // attack
        {.font = 2, .shade = {10, 14, 30}, .body = {34, 44, 63}},  // defend
        {.font = 2, .shade = {4, 18, 4}, .body = {22, 56, 22}},    // settle
        {.font = 2, .shade = {30, 30, 4}, .body = {63, 63, 24}},   // avoid
        {.font = 2, .shade = {26, 26, 28}, .body = {56, 56, 58}},  // own
    }};
    return kLooks[std::min(static_cast<std::size_t>(sign), kNoteSignCount - 1)];
}

void draw_note_mark(NativePainter& painter, render::Point at, NoteSign sign, Language language) {
    const TextLook look = note_sign_look(sign);
    render::Framebuffer8& pixels = painter.surface().pixels();
    pixels.fill_rect({at.x, at.y, kNoteMarkSize.w, kNoteMarkSize.h}, painter.colour(look.body));
    pixels.fill_rect({at.x + 1, at.y + 1, kNoteMarkSize.w - 2, kNoteMarkSize.h - 2}, painter.colour({0, 0, 0}));
    const char letter = note_sign_letter(sign, language == Language::german);
    const auto found = std::ranges::find(kMarkLetters, letter, &MarkLetter::letter);
    if (found == kMarkLetters.end()) {
        OPENMOO2_LOG_WARN("ui", "note mark: no pixels for the letter {}", letter);
        return;
    }
    const std::uint8_t ink = painter.colour(look.body);
    for (std::int32_t y = 0; y < static_cast<std::int32_t>(found->rows.size()); ++y) {
        for (std::int32_t x = 0; x < 5; ++x) {
            if ((found->rows[static_cast<std::size_t>(y)] >> (4 - x) & 1) != 0) {
                pixels.put({at.x + kMarkLetterAt.x + x, at.y + kMarkLetterAt.y + y}, ink);
            }
        }
    }
}

void draw_note_words(NativePainter& painter, render::Point near, const render::ClipRect& area, const MapNote& note,
                     Language language) {
    std::string words{note_sign_name(note.sign, language == Language::german)};
    if (!note.text.empty()) {
        words += ": " + in_one_line(note.text);
    }
    const TextLook look = note_sign_look(note.sign);
    words = shortened(painter, look, words, area.x2 - area.x1 - 8);
    const std::int32_t width = painter.width(look, words) + 8;
    constexpr std::int32_t kHeight = 14;
    const std::int32_t x = std::clamp(near.x - width / 2, area.x1, std::max(area.x1, area.x2 - width));
    const std::int32_t y = near.y + kHeight > area.y2 ? near.y - 2 * kHeight : near.y;
    render::Framebuffer8& pixels = painter.surface().pixels();
    pixels.fill_rect({x, y, width, kHeight}, painter.colour(look.body));
    pixels.fill_rect({x + 1, y + 1, width - 2, kHeight - 2}, painter.colour({0, 0, 0}));
    painter.text(look, {x + 4, y + 3}, words);
}

std::string note_strip_words(Language language, const KeyBindings& keys) {
    constexpr Bilingual kMake{"{notes} or a click: write a note for this star",
                              "{notes} oder Klick: Notiz zu diesem Stern schreiben"};
    constexpr Bilingual kClick{"A click: write a note for this star", "Klick: Notiz zu diesem Stern schreiben"};
    const bool key = !key_of_action("notes", keys, language).empty();
    return with_keys((key ? kMake : kClick).in(language), keys, language, KeyForm::brief);
}

void draw_note_strip(NativePainter& painter, const MetalArt& art, render::Rect strip, const MapNote* note,
                     Language language, const KeyBindings& keys) {
    draw_socket(painter, art, strip);
    render::Framebuffer8& pixels = painter.surface().pixels();
    pixels.fill_rect(strip, painter.colour({0, 0, 0}));
    const std::int32_t y = strip.y + (strip.h - 8) / 2;
    if (note == nullptr) {
        painter.text(metal_list::kDim, {strip.x + strip.w / 2, y}, note_strip_words(language, keys), TextPlace::centre);
        return;
    }
    draw_note_mark(painter, {strip.x + 4, strip.y + (strip.h - kNoteMarkSize.h) / 2}, note->sign, language);
    std::string words{note_sign_name(note->sign, language == Language::german)};
    if (!note->text.empty()) {
        words += ": " + in_one_line(note->text);
    }
    const TextLook look = note_sign_look(note->sign);
    painter.text(look, {strip.x + 20, y}, shortened(painter, look, words, strip.w - 24));
}

render::Rect note_sign_rect(std::size_t sign) noexcept {
    const render::Rect list = kNotePanel.list();
    return {list.x, edit_row_top(kEditSignRow + static_cast<std::int32_t>(sign)), list.w, kMetalRowPitch};
}

render::Rect note_button_rect(std::size_t index) noexcept {
    constexpr std::array<std::int32_t, 3> kCentres{110, 258, 406};
    return kNotePanel.button(kCentres[std::min<std::size_t>(index, 2)], 130);
}

render::Rect notes_row_rect(std::size_t visible_row) noexcept {
    const render::Rect list = kNotesPanel.list();
    return {list.x, kNotesPanel.at.y + kMetalFirstRow + static_cast<std::int32_t>(visible_row) * kMetalRowPitch,
            kNotesPanel.at.x + kScrollLeft - 2 - list.x, kMetalRowPitch};
}

render::Rect notes_button_rect(std::size_t index) noexcept {
    return kNotesPanel.button(index == 0 ? 160 : 340, 144);
}

render::Rect notes_scroll_rect() noexcept {
    const render::Rect list = kNotesPanel.list();
    return {kNotesPanel.at.x + kScrollLeft, list.y + 2, kScrollBarWidth, kRuleDown - 2 - (list.y - kNotesPanel.at.y)};
}

// ---- the editor ------------------------------------------------------------------------------------------------

// The editor of one star's note; `done` gets the note, or nothing to delete it.
NoteEditScreen::NoteEditScreen(std::shared_ptr<const MetalArt> art, Language language, std::string star_name,
                               MapNote note, bool exists, Done done)
    : art_(std::move(art)),
      language_(language),
      star_name_(std::move(star_name)),
      note_(std::move(note)),
      done_(std::move(done)),
      buttons_({note_button_rect(0), note_button_rect(1), note_button_rect(2)}) {
    buttons_.enable(1, exists);
    OPENMOO2_LOG_DEBUG("ui", "note editor: opened, existing note {}", exists);
}

// OK, Delete and Cancel.
Transition NoteEditScreen::press(std::size_t button) {
    OPENMOO2_LOG_DEBUG("ui", "note editor: button {}, sign {}", button, static_cast<int>(note_.sign));
    if (button < 2 && done_) {
        done_(button == 0 ? std::optional<MapNote>{note_} : std::nullopt);
    }
    return Transition::pop();
}

std::string_view note_edit_hint(Language language) noexcept {
    constexpr Bilingual kHint{"Tab: sign. Shift + Enter: new line. Enter: keep.",
                              "Tab: Zeichen. Umschalt + Enter: neue Zeile. Enter: speichern."};
    return kHint.in(language);
}

std::vector<TextLine> NoteEditScreen::lines() const {
    return text_lines(note_.text, edit_text_room(), look_width(art_ ? art_->fonts.get() : nullptr, metal_list::kLit));
}

void NoteEditScreen::show_cursor() {
    const std::vector<TextLine> all = lines();
    const std::size_t at = line_of(all, edit_.cursor(note_.text));
    const std::size_t lowest = all.size() > kEditLines ? all.size() - kEditLines : 0;
    first_line_ = std::min({first_line_, at, lowest});
    if (at >= first_line_ + kEditLines) {
        first_line_ = at + 1 - kEditLines;
    }
}

bool NoteEditScreen::move_line(bool down, bool mark) {
    const std::vector<TextLine> all = lines();
    const std::size_t cursor = edit_.cursor(note_.text);
    const std::size_t at = line_of(all, cursor);
    if (down ? at + 1 >= all.size() : at == 0) {
        return false;
    }
    const TextLine& to = all[down ? at + 1 : at - 1];
    const TextWidth width = look_width(art_ ? art_->fonts.get() : nullptr, metal_list::kLit);
    const std::string_view text = note_.text;
    const std::int32_t x = width(text.substr(all[at].from, cursor - all[at].from));
    edit_.put(note_.text,
              std::min(to.from + sign_at(text.substr(to.from, to.to - to.from), x, width), last_place(text, to)), mark);
    return true;
}

std::size_t NoteEditScreen::place_at(render::Point at) const {
    const std::vector<TextLine> all = lines();
    const std::int32_t row = (at.y - edit_text_rect().y) / kMetalRowPitch;
    const std::int64_t line = static_cast<std::int64_t>(first_line_) + (at.y < edit_text_rect().y ? -1 : row);
    const TextLine& on =
        all[static_cast<std::size_t>(std::clamp(line, std::int64_t{0}, static_cast<std::int64_t>(all.size()) - 1))];
    const std::size_t place = on.from + sign_at(std::string_view{note_.text}.substr(on.from, on.to - on.from),
                                                at.x - kNotePanel.at.x - kEditTextX,
                                                look_width(art_ ? art_->fonts.get() : nullptr, metal_list::kLit));
    return std::min(place, last_place(note_.text, on));
}

bool NoteEditScreen::drag_from(render::Point press) const {
    return edit_text_rect().contains(press);
}

// Keys choose the sign and type the text; clicks choose the sign or set the cursor.
Transition NoteEditScreen::handle(const InputEvent& e) {
    if (e.type == InputEvent::Type::key_down) {
        const auto sign = static_cast<std::size_t>(note_.sign);
        const bool several = lines().size() > 1;
        const bool erasing = std::exchange(erasing_, false);
        switch (e.key) {
            case Key::escape:
                return Transition::pop();
            case Key::enter:
                if (!e.shift) {
                    return press(0);
                }
                break;
            case Key::del:
                if (note_.text.empty()) {  // no letter to take away: the note itself, as its button
                    erasing_ = erasing;
                    return buttons_.enabled(1) && !erasing ? press(1) : Transition::stay();
                }
                erasing_ = true;
                break;
            case Key::up:
            case Key::down:
                if (several) {
                    move_line(e.key == Key::down, e.shift);
                    show_cursor();
                    return Transition::stay();
                }
                [[fallthrough]];
            case Key::tab: {
                const bool back = e.key == Key::up || (e.key == Key::tab && e.shift);
                note_.sign = static_cast<NoteSign>((sign + (back ? kNoteSignCount - 1 : 1)) % kNoteSignCount);
                return Transition::stay();
            }
            case Key::home:
            case Key::end:
                if (several && !e.ctrl) {  // of the line; with Ctrl of the whole text
                    const std::vector<TextLine> all = lines();
                    const TextLine& on = all[line_of(all, edit_.cursor(note_.text))];
                    edit_.put(note_.text, e.key == Key::home ? on.from : last_place(note_.text, on), e.shift);
                    return Transition::stay();
                }
                break;
            default:
                break;
        }
        edit_.key(note_.text, e, own_text_rule(text_tools(), kNoteTextMax, true), text_tools());
        show_cursor();
        return Transition::stay();
    }
    if (edit_.mouse(e, edit_text_rect(), note_.text, [this](render::Point at) { return place_at(at); })) {
        show_cursor();
        return Transition::stay();
    }
    const bool held = buttons_.active();
    if (const auto clicked = buttons_.handle(e)) {
        return press(*clicked);
    }
    if (held || buttons_.active() || e.type != InputEvent::Type::mouse_down) {
        return Transition::stay();
    }
    if (e.button == MouseButton::right) {
        return Transition::pop();
    }
    for (std::size_t k = 0; e.button == MouseButton::left && k < kNoteSignCount; ++k) {
        if (note_sign_rect(k).contains(e.pos)) {
            note_.sign = static_cast<NoteSign>(k);
        }
    }
    return Transition::stay();
}

ClickSound NoteEditScreen::click_sound(render::Point at) const {
    if (const auto b = buttons_.at(at)) {
        return buttons_.enabled(*b) ? ClickSound::button : ClickSound::none;
    }
    for (std::size_t k = 0; k < kNoteSignCount; ++k) {
        if (note_sign_rect(k).contains(at)) {
            return ClickSound::field;
        }
    }
    return ClickSound::none;
}

void NoteEditScreen::draw(Surface& surface) {
    if (!art_) {
        return;
    }
    surface.clear_clip();
    const MetalArt& art = *art_;
    const bool german = language_ == Language::german;
    NativePainter painter(surface, art.palette, art.fonts.get());
    const MetalPanel& panel = kNotePanel;
    constexpr Bilingual kTitle{"Note", "Notiz"};
    draw_metal_panel(painter, art, panel, kTitle.in(language_), 0);
    const std::int32_t left = panel.at.x + 40;
    painter.text(metal_list::kLit, {left, edit_row_top(0) + 4},
                 shortened(painter, metal_list::kLit, star_name_, panel.rect().w - 80));
    for (std::size_t k = 0; k < kNoteSignCount; ++k) {
        const auto sign = static_cast<NoteSign>(k);
        const std::int32_t top = note_sign_rect(k).y;
        draw_switch(painter, art, panel, top, note_.sign == sign);
        draw_note_mark(painter, {panel.at.x + 62, top + 3}, sign, language_);
        painter.text(note_.sign == sign ? metal_list::kLit : metal_list::kLabel, {panel.at.x + 80, top + 4},
                     note_sign_name(sign, german));
    }
    painter.text(metal_list::kLabel, {left, edit_row_top(kEditTextRow) + 4}, "Text:");
    // A long text has several lines; the one with the cursor is always seen.
    const std::vector<TextLine> all = lines();
    const std::size_t with_cursor = line_of(all, edit_.cursor(note_.text));
    for (std::size_t i = first_line_; i < std::min(all.size(), first_line_ + kEditLines); ++i) {
        const std::int32_t row = kEditTextRow + static_cast<std::int32_t>(i - first_line_);
        draw_typed_part(painter, metal_list::kLit, {panel.at.x + kEditTextX, edit_row_top(row) + 4}, note_.text, edit_,
                        all[i], i == with_cursor);
    }
    painter.text(metal_list::kDim, {left, edit_row_top(kEditTextRow + static_cast<std::int32_t>(kEditLines)) + 4},
                 note_edit_hint(language_));
    constexpr std::array<Bilingual, 3> kButtons{{{"OK", "OK"}, {"Delete", "Löschen"}, {"Cancel", "Abbrechen"}}};
    for (std::size_t i = 0; i < kButtons.size(); ++i) {
        draw_socket(painter, art, buttons_.rect(i));
        draw_button(painter, art.button, buttons_.rect(i), kButtons[i].in(language_), buttons_.held() == i,
                    buttons_.enabled(i));
    }
}

// ---- the list --------------------------------------------------------------------------------------------------

// The list of all notes on the map.
NotesScreen::NotesScreen(std::shared_ptr<const MetalArt> art, Language language, std::vector<Row> rows, Hooks hooks)
    : art_(std::move(art)),
      language_(language),
      rows_(std::move(rows)),
      hooks_(std::move(hooks)),
      scroller_(notes_scroll_rect(), kNotesRowsVisible),
      buttons_({notes_button_rect(0), notes_button_rect(1)}) {
    scroller_.set_total(rows_.size());
    OPENMOO2_LOG_DEBUG("ui", "notes: opened with {} notes", rows_.size());
}

std::optional<std::size_t> NotesScreen::row_at(render::Point at) const noexcept {
    for (std::size_t v = 0; v < kNotesRowsVisible; ++v) {
        const std::size_t i = scroller_.first() + v;
        if (i < rows_.size() && notes_row_rect(v).contains(at)) {
            return i;
        }
    }
    return std::nullopt;
}

// Goes to the star of a note, or opens its editor.
Transition NotesScreen::go(std::size_t row) {
    if (row >= rows_.size() || !hooks_.go) {
        return Transition::stay();
    }
    OPENMOO2_LOG_DEBUG("ui", "notes: going to the star of row {}", row);
    Transition next = hooks_.go(rows_[row].note.star);
    if (next.kind == Transition::Kind::push && next.next) {
        return Transition::replace(std::move(next.next));
    }
    return Transition::pop();
}

Transition NotesScreen::edit(std::size_t row) {
    if (row >= rows_.size() || !hooks_.edit) {
        return Transition::stay();
    }
    OPENMOO2_LOG_DEBUG("ui", "notes: changing row {}", row);
    edited_ = true;
    return hooks_.edit(rows_[row].note.star);
}

// NEW NOTE: the choice of a star takes the place of the list.
Transition NotesScreen::add() {
    Transition next = hooks_.add ? hooks_.add() : Transition::stay();
    if (next.kind == Transition::Kind::push && next.next) {
        return Transition::replace(std::move(next.next));
    }
    return next;
}

// Reads the rows again after the editor closed.
Transition NotesScreen::tick() {
    if (edited_ && hooks_.rows) {  // only the top screen ticks: the editor is closed
        edited_ = false;
        rows_ = hooks_.rows();
        scroller_.set_total(rows_.size());
        focus_ = std::min(focus_, rows_.empty() ? 0 : rows_.size() - 1);
    }
    return Transition::stay();
}

// Keys: Esc and b close, Enter goes, Del removes, e changes, n makes a new one; arrows and paging move the mark.
Transition NotesScreen::key(const InputEvent& e) {
    constexpr std::size_t kPage = kNotesRowsVisible - 1;
    const std::size_t last = rows_.empty() ? 0 : rows_.size() - 1;
    switch (e.key) {
        case Key::escape:
            return Transition::pop();
        case Key::enter:
            return go(focus_);
        case Key::up:
            focus_ -= focus_ > 0 ? 1 : 0;
            break;
        case Key::down:
            focus_ = std::min(focus_ + 1, last);
            break;
        case Key::page_up:
            focus_ -= std::min(focus_, kPage);
            break;
        case Key::page_down:
            focus_ = std::min(focus_ + kPage, last);
            break;
        case Key::home:
            focus_ = 0;
            break;
        case Key::end:
            focus_ = last;
            break;
        case Key::del:
            if (focus_ < rows_.size() && hooks_.erase) {
                rows_ = hooks_.erase(rows_[focus_].note.star);
                OPENMOO2_LOG_DEBUG("ui", "notes: row removed, {} left", rows_.size());
                scroller_.set_total(rows_.size());
                focus_ = std::min(focus_, rows_.empty() ? 0 : rows_.size() - 1);
            }
            break;
        case Key::character:
            if (e.character == 'b') {
                return Transition::pop();
            }
            if (e.character == 'e') {
                return edit(focus_);
            }
            if (e.character == 'n') {
                return add();
            }
            return Transition::stay();
        default:
            return Transition::stay();
    }
    scroller_.show(focus_);
    return Transition::stay();
}

// Buttons, scroll bar, hover and clicks.
Transition NotesScreen::handle(const InputEvent& e) {
    if (e.type == InputEvent::Type::key_down) {
        return key(e);
    }
    const bool held = buttons_.active();
    if (const auto clicked = buttons_.handle(e)) {
        OPENMOO2_LOG_DEBUG("ui", "notes: button {}", *clicked);
        if (*clicked == 1) {
            return Transition::pop();
        }
        return add();
    }
    if (held || buttons_.active()) {
        return Transition::stay();
    }
    if (scroller_.handle(e)) {
        // Enter, E and Del act on the marked note, so it is always one that is seen.
        const auto under = e.type == InputEvent::Type::mouse_wheel ? row_at(e.pos) : std::nullopt;
        focus_ = under.value_or(scroller_.nearest_seen(focus_));
        return Transition::stay();
    }
    if (e.type == InputEvent::Type::mouse_move) {
        focus_ = row_at(e.pos).value_or(focus_);
        return Transition::stay();
    }
    if (e.type != InputEvent::Type::mouse_down) {
        return Transition::stay();
    }
    const auto row = row_at(e.pos);
    if (e.button == MouseButton::right) {
        return row ? edit(*row) : Transition::pop();
    }
    if (e.button == MouseButton::left) {
        if (!kNotesPanel.rect().contains(e.pos)) {
            return Transition::pop();
        }
        if (row) {
            return go(*row);
        }
    }
    return Transition::stay();
}

ClickSound NotesScreen::click_sound(render::Point at) const {
    if (buttons_.at(at)) {
        return ClickSound::button;
    }
    return row_at(at) || !kNotesPanel.rect().contains(at) ? ClickSound::field : ClickSound::none;
}

// The line the keys stand on, for the mark's light.
MarkFields NotesScreen::mark_fields() const {
    MarkFields out;
    out.light = MarkLight::orange;
    if (focus_ < rows_.size() && focus_ >= scroller_.first() && focus_ - scroller_.first() < scroller_.visible()) {
        out.chosen = metal_line(kNotesPanel, notes_row_rect(focus_ - scroller_.first()), &scroller_);
    }
    return out;
}

void NotesScreen::draw(Surface& surface) {
    if (!art_) {
        return;
    }
    surface.clear_clip();
    const MetalArt& art = *art_;
    NativePainter painter(surface, art.palette, art.fonts.get());
    const MetalPanel& panel = kNotesPanel;
    constexpr Bilingual kTitle{"Notes on the map", "Notizen auf der Karte"};
    draw_metal_panel(painter, art, panel, kTitle.in(language_), 0);
    draw_metal_rule(painter, art, panel, panel.at.y + kRuleDown);
    for (std::size_t v = 0; v < kNotesRowsVisible; ++v) {
        const std::size_t i = scroller_.first() + v;
        if (i >= rows_.size()) {
            break;
        }
        const Row& row = rows_[i];
        const std::int32_t y = notes_row_rect(v).y + 4;
        const TextLook& look = i == focus_ ? metal_list::kLit : metal_list::kLabel;
        draw_note_mark(painter, {panel.at.x + kSignX, y - 2}, row.note.sign, language_);
        painter.text(look, {panel.at.x + kStarX, y}, shortened(painter, look, row.star, kTextX - kStarX - 8));
        const std::string text = row.note.text.empty()
                                     ? std::string{note_sign_name(row.note.sign, language_ == Language::german)}
                                     : in_one_line(row.note.text);
        painter.text(look, {panel.at.x + kTextX, y}, shortened(painter, look, text, kTextRight - kTextX));
    }
    if (rows_.empty()) {
        constexpr Bilingual kNone{"No notes yet.", "Noch keine Notizen."};
        painter.text(metal_list::kLabel, {panel.at.x + kStarX, notes_row_rect(0).y + 4}, kNone.in(language_));
    }
    draw_scroll_bar(surface, art.scroll, scroller_);
    constexpr Bilingual kGoHint{"Click: go to the star. Right click or E: change.",
                                "Klick: zum Stern. Rechtsklick oder E: ändern."};
    constexpr Bilingual kDelHint{"Del: remove the note. N: new note.", "Entf: Notiz löschen. N: neue Notiz."};
    painter.text(metal_list::kHint, {panel.at.x + 32, panel.at.y + kRuleDown + 8}, kGoHint.in(language_));
    painter.text(metal_list::kHint, {panel.at.x + 32, panel.at.y + kRuleDown + 21}, kDelHint.in(language_));
    constexpr std::array<Bilingual, 2> kButtons{{{"New note", "Neue Notiz"}, {"Close", "Schließen"}}};
    for (std::size_t i = 0; i < kButtons.size(); ++i) {
        draw_socket(painter, art, buttons_.rect(i));
        draw_button(painter, art.button, buttons_.rect(i), kButtons[i].in(language_), buttons_.held() == i, true);
    }
}

}  // namespace openmoo2::ui
