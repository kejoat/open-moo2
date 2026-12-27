// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The Remake's page LOAD (#1800, docs/design/load-page.md) in the look of the original's dialogs (native-look.md): the
// saves of one place, ten in sight, with LOAD, FOLDER and CANCEL below them; behind FOLDER the choice of the place, and
// a page that goes through the folders of the computer. Classic keeps the original's list (game_menu.hpp). The screen
// knows no files: a LoadHost of the app tells what there is, piece by piece while it is still being read.
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/ui/game_menu.hpp"
#include "openmoo2/ui/live_language.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::ui {

// The parts of the page.
struct LoadArt {
    std::shared_ptr<const MetalArt> metal{};
    std::array<PixelImage, 3> icons{};  // one player, several at one computer, network
    std::string empty_line{};           // the data's text of a slot without a save, in the codes of its fonts
};
[[nodiscard]] Expected<std::shared_ptr<const LoadArt>, std::string> load_load_art(Assets& assets);

// The pages: the saves, the places they can come from, the folders of the computer.
enum class LoadPage : std::uint8_t { saves, places, folders };

// A save. The texts of `row` are in the codes of the game's fonts, all others here are UTF-8.
struct LoadLine {
    SaveRow row{};
    std::string tag{};    // which file it is: "Slot 3", "Quick", a name
    bool bright = false;  // what LOAD takes
};
struct LoadLines {
    std::string title{};  // the place
    std::string note{};   // below the list
    std::vector<LoadLine> lines{};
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
    bool can_take = false;    // CHOOSE takes this folder
};

// What the app does for the page. Nothing here waits for a drive, and nothing changes a file.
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
    // The saves of the chosen place. While they are read the list only gets longer at its end.
    [[nodiscard]] virtual LoadLines saves() = 0;
    // The save on this line: into the game, or a box that says what is wrong.
    [[nodiscard]] virtual Transition load(std::size_t line) = 0;
    [[nodiscard]] virtual std::vector<LoadPlace> places() = 0;
    // Takes a place; the page that follows.
    [[nodiscard]] virtual LoadPage take_place(std::size_t place) = 0;
    [[nodiscard]] virtual FolderLines folder() = 0;
    virtual void enter_folder(std::size_t line) = 0;
    virtual void leave_folder() = 0;  // one up
    virtual void take_folder() = 0;   // its saves become the list
};

// ---- places (screen pixels) ----
inline constexpr MetalPanel kLoadPanel{{141, 22}, {kMetalPieceWidth, kMetalPieceHeight}};
struct LoadRows {
    std::int32_t pitch = 1;
    std::size_t visible = 1;
};
[[nodiscard]] LoadRows load_rows(LoadPage page) noexcept;
[[nodiscard]] render::Rect load_row_rect(LoadPage page, std::size_t visible_row) noexcept;
// 0 left, 1 middle, 2 right. The page with the places has the right one alone.
[[nodiscard]] render::Rect load_button_rect(std::size_t index) noexcept;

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
    [[nodiscard]] bool drag_from(render::Point press) const override { return scroller_.track().contains(press); }
    [[nodiscard]] bool left_by_right_click(render::Point /*at*/) const override { return true; }
    [[nodiscard]] MarkFields mark_fields() const override;
    std::int32_t scroll_list(std::int32_t lines) override;
    bool show_entry(std::int64_t name) override;
    void draw(Surface& surface) override;

    [[nodiscard]] LoadPage page() const noexcept { return page_; }
    [[nodiscard]] const LoadLines& saves() const noexcept { return saves_; }
    [[nodiscard]] const std::vector<LoadPlace>& places() const noexcept { return places_; }
    [[nodiscard]] const FolderLines& folder() const noexcept { return folder_; }
    [[nodiscard]] std::size_t first_line() const noexcept { return scroller_.first(); }

private:
    void open(LoadPage page);
    void refresh();
    [[nodiscard]] std::size_t line_count() const noexcept;
    Transition back();
    Transition press(std::size_t button);
    Transition click_row(std::size_t line);
    Transition load(std::size_t line);
    [[nodiscard]] std::optional<std::size_t> bright_line() const noexcept;
    [[nodiscard]] std::optional<std::size_t> row_at(render::Point at) const noexcept;
    Transition key(const InputEvent& event);
    [[nodiscard]] std::array<Bilingual, 3> button_words() const noexcept;
    void draw_saves(NativePainter& painter) const;
    void draw_places(NativePainter& painter) const;
    void draw_folder(NativePainter& painter) const;

    std::shared_ptr<const LoadArt> art_;
    std::unique_ptr<LoadHost> host_;
    LiveLanguage language_;
    LoadPage page_ = LoadPage::saves;
    LoadLines saves_{};
    std::vector<LoadPlace> places_{};
    FolderLines folder_{};
    ListScroller scroller_;
    ButtonRow buttons_;
    // False: the second click of a double click that opened this page belongs to the page before.
    bool clicked_here_ = false;
};

}  // namespace openmoo2::ui
