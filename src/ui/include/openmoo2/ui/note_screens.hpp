// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The windows of the player's notes on the map (#304, docs/design/find-and-notes.md) in the look of the original's
// dialogs: the editor of one note and the list of all. They know no game: the app gives names and stores the changes.
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/key_bindings.hpp"
#include "openmoo2/core/map_notes.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/ui/live_language.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/screen.hpp"
#include "openmoo2/ui/text_edit.hpp"

namespace openmoo2::ui {

inline constexpr MetalPanel kNotePanel{{62, 62}, {236, 0}};
inline constexpr MetalPanel kNotesPanel{{62, 22}, {236, 58}};
inline constexpr std::size_t kNotesRowsVisible = 17;

[[nodiscard]] render::Rect note_sign_rect(std::size_t sign) noexcept;     // the editor's choice
[[nodiscard]] render::Rect note_button_rect(std::size_t index) noexcept;  // OK, delete, cancel
[[nodiscard]] render::Rect notes_row_rect(std::size_t visible_row) noexcept;
[[nodiscard]] render::Rect notes_button_rect(std::size_t index) noexcept;  // new, close
[[nodiscard]] render::Rect notes_scroll_rect() noexcept;

// The line below the text of a note that names the keys.
[[nodiscard]] std::string_view note_edit_hint(Language language) noexcept;

// Editor of one star's note: sign and text.
class NoteEditScreen final : public Screen {
public:
    // `done`: the note to store, or nullopt to remove the star's note. Not called on CANCEL.
    using Done = std::function<void(std::optional<MapNote>)>;
    NoteEditScreen(std::shared_ptr<const MetalArt> art, Language language, std::string star_name, MapNote note,
                   bool exists, Done done);

    [[nodiscard]] std::string_view name() const noexcept override { return "note-edit"; }
    [[nodiscard]] bool takes_text() const noexcept override { return true; }
    [[nodiscard]] bool takes_umlauts() const noexcept override { return true; }
    [[nodiscard]] bool takes_lines() const noexcept override { return true; }
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    Transition handle(const InputEvent& event) override;
    void press_lost() override {
        buttons_.let_go();
        edit_.end_drag();
    }
    [[nodiscard]] ClickSound click_sound(render::Point at) const override;
    void draw(Surface& surface) override;
    void other_opens() override { edit_.end_drag(); }
    // Letters are marked with the mouse: a button at the end of it is not clicked.
    [[nodiscard]] bool drag_from(render::Point press) const override;
    [[nodiscard]] const MapNote& note() const noexcept { return note_; }

private:
    Transition press(std::size_t button);
    [[nodiscard]] std::vector<TextLine> lines() const;
    void show_cursor();                    // scrolls the text until its line is seen
    bool move_line(bool down, bool mark);  // the cursor to the next line; false when there is none
    [[nodiscard]] std::size_t place_at(render::Point at) const;

    std::shared_ptr<const MetalArt> art_;
    LiveLanguage language_;
    std::string star_name_;
    MapNote note_;
    TextEdit edit_{};
    std::size_t first_line_ = 0;
    bool erasing_ = false;  // Delete was the last key and took letters: held down it does not delete the note
    Done done_;
    ButtonRow buttons_;
};

// List of the notes: go to a star, change or remove a note.
class NotesScreen final : public Screen {
public:
    struct Row {
        MapNote note{};
        std::string star{};  // the star's name as the player knows it
    };
    struct Hooks {
        std::function<Transition(std::uint16_t star)> go{};           // to the star's box; the list closes for it
        std::function<Transition(std::uint16_t star)> edit{};         // the editor, over the list
        std::function<Transition()> add{};                            // choose a star for a new note
        std::function<std::vector<Row>(std::uint16_t star)> erase{};  // removes it, gives the rows left
        std::function<std::vector<Row>()> rows{};                     // the rows again after the editor
    };
    NotesScreen(std::shared_ptr<const MetalArt> art, Language language, std::vector<Row> rows, Hooks hooks);

    [[nodiscard]] std::string_view name() const noexcept override { return "notes"; }
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    Transition handle(const InputEvent& event) override;
    void press_lost() override {
        scroller_.let_go();
        buttons_.let_go();
    }
    Transition tick() override;
    [[nodiscard]] ClickSound click_sound(render::Point at) const override;
    // A row or line counts where the button is let go (docs/re/input-fields.md): the whole screen is one field.
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override { return held_list(buttons_, scroller_); }
    [[nodiscard]] bool drag_from(render::Point press) const override { return scroller_.track().contains(press); }
    [[nodiscard]] MarkFields mark_fields() const override;  // the line its keys stand on
    void draw(Surface& surface) override;
    [[nodiscard]] const std::vector<Row>& rows() const noexcept { return rows_; }
    [[nodiscard]] std::size_t focus() const noexcept { return focus_; }
    [[nodiscard]] const ListScroller& scroller() const noexcept { return scroller_; }

private:
    [[nodiscard]] std::optional<std::size_t> row_at(render::Point at) const noexcept;
    Transition go(std::size_t row);
    Transition edit(std::size_t row);
    Transition add();
    Transition key(const InputEvent& event);

    std::shared_ptr<const MetalArt> art_;
    LiveLanguage language_;
    std::vector<Row> rows_;
    Hooks hooks_;
    std::size_t focus_ = 0;
    bool edited_ = false;  // the editor is open: the rows are read again when it is gone
    ListScroller scroller_;
    ButtonRow buttons_;
};

// The colour of a sign (map mark, list, editor).
[[nodiscard]] TextLook note_sign_look(NoteSign sign) noexcept;
// The mark of a note at a screen point (its top left corner) and, with `text`, the note's words beside it.
inline constexpr render::Size kNoteMarkSize{11, 11};
void draw_note_mark(NativePainter& painter, render::Point at, NoteSign sign, Language language);
// The words of a note in a plate that stays inside `area`.
void draw_note_words(NativePainter& painter, render::Point near, const render::ClipRect& area, const MapNote& note,
                     Language language);
// The strip below (or above) a star's box: the note of the star, or the way to make one (note_strip_words).
void draw_note_strip(NativePainter& painter, const MetalArt& art, render::Rect strip, const MapNote* note,
                     Language language, const KeyBindings& keys);
// "B or a click: ..." with the player's key; without a key only the click.
[[nodiscard]] std::string note_strip_words(Language language, const KeyBindings& keys);

}  // namespace openmoo2::ui
