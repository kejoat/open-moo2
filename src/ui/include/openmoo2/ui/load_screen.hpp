// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The Remake's page LOAD (#1800, #1802, docs/design/load-page.md) in the look of the original's dialogs
// (native-look.md): first the playthroughs, when there are several, then the saves of one, ten in sight, with their
// buttons below them; behind FOLDER the choice of the place, and a page that goes through the folders of the
// computer. Classic keeps the original's list (game_menu.hpp). The screen
// knows no files: a LoadHost of the app tells what there is, piece by piece while it is still being read.
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/ui/game_menu.hpp"
#include "openmoo2/ui/live_language.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/screen.hpp"
#include "openmoo2/ui/text_edit.hpp"

namespace openmoo2::ui {

// The parts of the page.
struct LoadArt {
    std::shared_ptr<const MetalArt> metal{};
    std::array<PixelImage, 3> icons{};  // one player, several at one computer, network
    std::string empty_line{};           // the data's text of a slot without a save, in the codes of its fonts
};
[[nodiscard]] Expected<std::shared_ptr<const LoadArt>, std::string> load_load_art(Assets& assets);

// The pages: the playthroughs (#1802), the saves of one, the places they can come from, the folders of the computer.
enum class LoadPage : std::uint8_t { games, saves, places, folders };

// A playthrough: every save of one game. The texts are in the codes of the game's fonts.
struct LoadGame {
    struct Star {
        std::int32_t x = 0, y = 0;  // in the units of the game's map
        std::uint8_t colour = 0;    // as in the save: blue, white, yellow, orange, red, brown, black
        bool own = false;
    };
    std::string title{};
    std::vector<std::string> lines{};
    std::vector<Star> stars{};  // the small map; empty = no picture
    std::size_t saves = 0;
    bool can_go = false;  // it may be changed: DELETE, RENAME
    std::string name{};   // the title as RENAME begins with it, UTF-8
};
struct LoadGames {
    std::string note{};  // UTF-8, below the list
    std::vector<LoadGame> games{};
};

// A save. The texts of `row` are in the codes of the game's fonts, all others here are UTF-8.
struct LoadLine {
    SaveRow row{};
    std::string tag{};    // which file it is: "Slot 3", "Quick", a name
    bool bright = false;  // what LOAD takes
    bool can_go = false;  // DELETE may take it
    // SAVE: the whole name, for its field; `row` may have it cut. None = it has no name to go on with.
    std::optional<std::string> name{};
};
struct LoadLines {
    std::string title{};  // the place
    std::string note{};   // below the list
    std::string path{};   // in the note's place when there is no note: of a path that is too long the end is shown
    std::vector<LoadLine> lines{};
    bool gone = false;  // the chosen playthrough has no save left: back to the playthroughs
};
// A place saves can come from.
struct LoadPlace {
    std::string title{};
    std::string about{};
};
// A line of a folder.
struct FolderLine {
    enum class Kind : std::uint8_t { folder, save };
    Kind kind = Kind::folder;
    std::string name{};
};
struct FolderLines {
    std::string path{};  // empty = the drives and places of the computer
    std::string note{};
    std::vector<FolderLine> lines{};
    bool has_parent = false;  // UP leads somewhere
    bool can_take = false;    // OPEN takes this folder
};

// What the app does for the page. Nothing here waits for a drive, and only what the player has said YES to changes a
// file.
class LoadHost {
public:
    LoadHost() = default;
    LoadHost(const LoadHost&) = delete;
    LoadHost& operator=(const LoadHost&) = delete;
    LoadHost(LoadHost&&) = delete;
    LoadHost& operator=(LoadHost&&) = delete;
    virtual ~LoadHost() = default;

    // Whether more was read since the last call: then the page asks again.
    [[nodiscard]] virtual bool changed() = 0;
    // Where the chosen place begins, asked once: with its playthroughs, or with the saves when it has only one.
    [[nodiscard]] virtual LoadPage first_page() = 0;
    // The one played last first. While they are read the list only gets longer at its end.
    [[nodiscard]] virtual LoadGames games() = 0;
    virtual void take_game(std::size_t game) = 0;  // its saves become the list
    // Where the taken one stands now, for the order changes when a game is saved; nullopt = not read again yet.
    [[nodiscard]] virtual std::optional<std::size_t> taken_game() const = 0;
    // The saves of the chosen playthrough, or all of the place. While they are read the list only gets longer at its
    // end.
    [[nodiscard]] virtual LoadLines saves() = 0;
    // The save on this line: into the game, or a box that says what is wrong.
    [[nodiscard]] virtual Transition load(std::size_t line) = 0;
    // The question whether the save on this line shall go; the YES deletes it.
    [[nodiscard]] virtual Transition delete_save(std::size_t line) = 0;
    // The same for a whole playthrough. Its backups may still have to be looked for: then the question comes as due().
    [[nodiscard]] virtual Transition delete_game(std::size_t game) = 0;
    // Gives it a name (UTF-8), empty = the one it has by itself; a box when that did not work.
    [[nodiscard]] virtual Transition rename_game(std::size_t game, const std::string& name) = 0;
    // The player does something else: a question that still waits for its backups does not come any more.
    virtual void give_up_question() = 0;
    // A box that had to wait for a drive; asked with every tick.
    [[nodiscard]] virtual Transition due() = 0;
    [[nodiscard]] virtual std::vector<LoadPlace> places() = 0;
    // Takes a place; the page that follows.
    [[nodiscard]] virtual LoadPage take_place(std::size_t place) = 0;
    [[nodiscard]] virtual FolderLines folder() = 0;
    virtual void enter_folder(std::size_t line) = 0;
    virtual void leave_folder() = 0;  // one up
    virtual void take_folder() = 0;   // its saves become the list
};

// What is written below the list: at most two lines, a path takes one of them. A note that does not fit there stands
// in the list itself when that is empty, so no sentence is cut off (#2093).
struct LoadNote {
    std::vector<std::string> lines{};
    bool in_list = false;
};
[[nodiscard]] LoadNote load_note(const NativePainter& painter, bool path_shown, bool list_empty, std::string_view note);

// ---- places (screen pixels) ----
// The lists have two rows of buttons; the pages behind FOLDER have one, with their list at the same place.
inline constexpr MetalPanel kLoadPanel{{141, 5}, {kMetalPieceWidth, kMetalPieceHeight}, 2};
[[nodiscard]] MetalPanel load_panel(LoadPage page) noexcept;
struct LoadRows {
    std::int32_t pitch = 1;
    std::size_t visible = 1;
};
[[nodiscard]] LoadRows load_rows(LoadPage page) noexcept;
[[nodiscard]] render::Rect load_row_rect(LoadPage page, std::size_t visible_row) noexcept;
// The first line of a playthrough: its name, also while it is typed.
[[nodiscard]] render::Rect load_name_rect(std::size_t visible_row) noexcept;
inline constexpr std::size_t kLoadNameLetters = 40;
// The buttons of a page from left to right, and where each of them stands; an empty place for one the page has not.
enum class LoadButton : std::uint8_t { load, rename, remove, folder, cancel, open, up };
[[nodiscard]] std::span<const LoadButton> load_buttons(LoadPage page) noexcept;
[[nodiscard]] render::Rect load_button_rect(LoadPage page, LoadButton button) noexcept;
// The dark field beside DELETE that says which save is meant.
[[nodiscard]] render::Rect load_slot_field() noexcept;

class LoadScreen final : public Screen {
public:
    LoadScreen(std::shared_ptr<const LoadArt> art, std::unique_ptr<LoadHost> host, Language language);
    [[nodiscard]] std::string_view name() const noexcept override { return "load-list"; }
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    [[nodiscard]] bool takes_menu_place() const noexcept override { return true; }  // over the menu of a running game
    Transition handle(const InputEvent& event) override;
    void press_lost() override;
    Transition tick() override;
    [[nodiscard]] ClickSound click_sound(render::Point at) const override;
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override { return held_list(buttons_, scroller_); }
    [[nodiscard]] bool drag_from(render::Point press) const override {
        return scroller_.track().contains(press) || (naming_ && name_field().contains(press));
    }
    [[nodiscard]] bool takes_text() const noexcept override { return naming_.has_value(); }
    [[nodiscard]] bool takes_umlauts() const noexcept override { return naming_.has_value(); }
    void other_opens() override;
    void pointer_left() override { pointed_.reset(); }
    [[nodiscard]] bool left_by_right_click(render::Point /*at*/) const override { return true; }
    [[nodiscard]] MarkFields mark_fields() const override;
    std::int32_t scroll_list(std::int32_t lines) override;
    bool show_entry(std::int64_t name) override;
    void draw(Surface& surface) override;

    [[nodiscard]] LoadPage page() const noexcept { return page_; }
    [[nodiscard]] const LoadGames& games() const noexcept { return games_; }
    [[nodiscard]] std::size_t chosen_game() const noexcept { return chosen_; }
    [[nodiscard]] const LoadLines& saves() const noexcept { return saves_; }
    [[nodiscard]] const std::vector<LoadPlace>& places() const noexcept { return places_; }
    [[nodiscard]] const FolderLines& folder() const noexcept { return folder_; }
    [[nodiscard]] std::size_t first_line() const noexcept { return scroller_.first(); }
    // The save LOAD takes and the field beside DELETE names: the one that is lit by the mark or by the pointer, else
    // the bright one.
    [[nodiscard]] std::optional<std::size_t> meant_line() const noexcept;
    // DELETE was pressed: the next click on a save asks whether it shall go, instead of loading it.
    [[nodiscard]] bool deleting() const noexcept { return deleting_; }
    // The name that is typed for the chosen playthrough; none = nothing is typed.
    [[nodiscard]] std::optional<std::string> naming() const {
        return naming_ ? std::optional{naming_->text} : std::nullopt;
    }

private:
    void open(LoadPage page);
    void refresh();
    void follow_mark();
    [[nodiscard]] std::optional<std::size_t> lit_line() const noexcept;
    void light_taken();
    [[nodiscard]] std::size_t line_count() const noexcept;
    Transition back();
    Transition press(LoadButton button);
    void set_buttons();
    void enable(LoadButton button, bool on);
    void choose_to_delete(bool on);
    void start_naming();
    Transition end_naming(bool keep);
    [[nodiscard]] render::Rect name_field() const;
    bool edit_name(const InputEvent& event);
    [[nodiscard]] Transition asked(Transition box);
    Transition click_row(std::size_t line);
    Transition load(std::size_t line);
    [[nodiscard]] std::optional<std::size_t> bright_line() const noexcept;
    [[nodiscard]] std::optional<std::size_t> row_at(render::Point at) const noexcept;
    Transition key(const InputEvent& event);
    Transition click_game(std::size_t game, const InputEvent& event);
    void open_game();
    [[nodiscard]] Bilingual word_of(LoadButton button) const noexcept;
    [[nodiscard]] char key_of(LoadButton button) const noexcept;
    void draw_games(NativePainter& painter) const;
    void draw_saves(NativePainter& painter) const;
    void draw_places(NativePainter& painter) const;
    void draw_folder(NativePainter& painter) const;

    std::shared_ptr<const LoadArt> art_;
    std::unique_ptr<LoadHost> host_;
    LiveLanguage language_;
    LoadPage page_ = LoadPage::saves;
    LoadPage before_places_ = LoadPage::saves;  // where FOLDER was pressed
    bool through_games_ = false;                // the page with the playthroughs was shown: CANCEL leads back to it
    LoadGames games_{};
    std::size_t chosen_ = 0;                // the playthrough LOAD opens
    bool owes_taken_ = false;               // back on the playthroughs, the one he was in is not read again yet
    std::optional<std::size_t> clicked_{};  // the one clicked last: the second click of a double click opens it
    LoadLines saves_{};
    std::vector<LoadPlace> places_{};
    FolderLines folder_{};
    ListScroller scroller_;
    ButtonRow buttons_;  // in the order of load_buttons(page_)
    bool deleting_ = false;
    struct Naming {
        std::string text{};
        TextEdit edit{};
    };
    std::optional<Naming> naming_{};
    std::optional<std::size_t> pointed_{};       // the line under the pointer, until the keys take over
    std::optional<std::int64_t> mark_before_{};  // the mark as follow_mark() saw it last
    // False: the second click of a double click that opened this page belongs to the page before.
    bool clicked_here_ = false;
};

}  // namespace openmoo2::ui
