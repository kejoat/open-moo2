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
#include "openmoo2/ui/text_input.hpp"

namespace openmoo2::ui {
namespace {

// Places in the panels, in pixels.
constexpr std::int32_t kWide = kNotesPanel.extra.w;
constexpr std::int32_t kScrollLeft = 344 + (kWide - 106);
constexpr std::int32_t kRuleDown = kMetalFirstRow + static_cast<std::int32_t>(kNotesRowsVisible) * kMetalRowPitch + 5;
constexpr std::int32_t kSignX = 36, kStarX = 56, kTextX = 190, kTextRight = kScrollLeft - 8;
constexpr std::int32_t kEditSignRow = 1;  // the first sign's row in the editor
constexpr std::int32_t kEditTextRow = 7;

// Top of a row of the editor.
std::int32_t edit_row_top(std::int32_t row) noexcept {
    return kNotePanel.at.y + kMetalFirstRow + row * kMetalRowPitch;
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
    painter.text(look, {at.x + kNoteMarkSize.w / 2 + 1, at.y + 2},
                 std::string(1, note_sign_letter(sign, language == Language::german)), TextPlace::centre);
}

void draw_note_words(NativePainter& painter, render::Point near, const render::ClipRect& area, const MapNote& note,
                     Language language) {
    std::string words{note_sign_name(note.sign, language == Language::german)};
    if (!note.text.empty()) {
        words += ": " + note.text;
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
        words += ": " + note->text;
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

// Keys choose the sign and type the text; clicks choose the sign.
Transition NoteEditScreen::handle(const InputEvent& e) {
    if (e.type == InputEvent::Type::key_down) {
        const auto sign = static_cast<std::size_t>(note_.sign);
        switch (e.key) {
            case Key::escape:
                return Transition::pop();
            case Key::enter:
                return press(0);
            case Key::del:
                return buttons_.enabled(1) ? press(1) : Transition::stay();
            case Key::up:
                note_.sign = static_cast<NoteSign>((sign + kNoteSignCount - 1) % kNoteSignCount);
                break;
            case Key::down:
            case Key::tab:
                note_.sign = static_cast<NoteSign>((sign + 1) % kNoteSignCount);
                break;
            default:
                type_into(note_.text, e, kNoteTextMax);
                break;
        }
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
    // A long text goes on in a second and third line; the end with the cursor is always shown.
    const auto lines = painter.wrap(metal_list::kLit, note_.text + "_", panel.rect().w - 130);
    const std::size_t first = lines.size() > 3 ? lines.size() - 3 : 0;
    for (std::size_t i = first; i < lines.size(); ++i) {
        painter.line(metal_list::kLit,
                     {left + 56, edit_row_top(kEditTextRow + static_cast<std::int32_t>(i - first)) + 4}, lines[i]);
    }
    constexpr Bilingual kHint{"Type the text. Up / Down: sign. Enter: keep.",
                              "Text tippen. Auf / Ab: Zeichen. Enter: speichern."};
    painter.text(metal_list::kDim, {left, edit_row_top(kEditTextRow + 4) + 4}, kHint.in(language_));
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
                                     : row.note.text;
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
