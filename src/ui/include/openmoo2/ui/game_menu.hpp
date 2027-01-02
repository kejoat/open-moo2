// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The original's game menu (the GAME button of the map) with its settings, load and save pages, and the load list of
// the main menu (docs/re/game-menu.md). The screen knows no files: the app hands it the lists and the actions.
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/core/game_options.hpp"
#include "openmoo2/formats/font.hpp"
#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/formats/picture.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/frame_sides.hpp"
#include "openmoo2/ui/menu_colours.hpp"
#include "openmoo2/ui/menu_letters.hpp"
#include "openmoo2/ui/menu_pictures.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/pass_clock.hpp"
#include "openmoo2/ui/screen.hpp"
#include "openmoo2/ui/surface.hpp"
#include "openmoo2/ui/text_edit.hpp"

namespace openmoo2::ui {

inline constexpr std::size_t kSaveRows = 10;

// The pages of the game menu panel.
enum class GameMenuPage : std::uint8_t { main, settings, load, save };

// One line pair of a list. The texts are ready to draw, in the codes of the game's fonts.
struct SaveRow {
    enum class State : std::uint8_t { empty, ready, damaged, network };
    State state = State::empty;
    std::string name{};
    std::string stardate{};
    std::string date{};
    std::uint8_t icon = 0;  // 0 one player, 1 at one computer, 2 network or modem
};
struct SaveRows {
    std::string label{};  // what the list shows, under the page number when there are several lists
    std::array<SaveRow, kSaveRows> rows{};
};

inline constexpr render::Point kGameMenuAt{144, 25};  // the panels' corner over the map (279 x 378)

// The first page of the Remake's menu (#538, menu_pictures.hpp): a wider panel with twelve buttons, those of the
// settings among them. The other pages are the original's.
struct RemakeGameMenu {
    std::shared_ptr<const render::Sprite> panel{};  // with the buttons as they stand
    std::array<MenuFaces<std::shared_ptr<const render::Sprite>>, kGameMenuWords.size()> buttons{};
    Language language{};          // of its words
    bool different_text = false;  // their second lettering (#2978)
};
inline constexpr std::int32_t kGameMenuSliderWidth = 156;
inline constexpr std::int32_t kGameMenuSliderMax = 155;
inline constexpr std::int32_t kGameMenuSlideSteps = 14;
// With the switch "Epilepsy friendly": ticks of the 60 a second between two ways of the panel. Of 20 to 60 the
// fewest with which no quarter of a view flashes more than twice a second, however quickly it opens and closes (#2641).
inline constexpr std::uint32_t kGameMenuRest = 55;
inline constexpr std::size_t kSaveNameKeys = 30;          // characters the name field takes
inline constexpr std::int32_t kSaveNameWidth = 200;       // and the pixels they may fill
inline constexpr std::int32_t kSaveNameCursorTicks = 16;  // the cursor is on and off for this long each

// The panel's pictures and texts.
struct GameMenuArt {
    bool main_menu = false;  // the load list over the main menu's backdrop: the only page it has
    formats::Vga6Palette palette{};
    // Over a running game: the map's palette, which the pictures and text colours are made for; unset = main menu.
    std::optional<formats::Vga6Palette> made_for{};
    std::shared_ptr<const formats::PaletteEntry> pointer_images{};
    std::optional<formats::PalettePart> backdrop_palette{};
    std::shared_ptr<const render::Sprite> backdrop{};
    std::shared_ptr<const render::Sprite> bare_backdrop{};          // the same without the monitor, for a wide canvas
    std::array<std::shared_ptr<const render::Sprite>, 4> panels{};  // by GameMenuPage
    using Button = std::array<std::shared_ptr<const render::Sprite>, 2>;  // up, pressed
    std::array<Button, 6> main_buttons{};                                 // save, load, new, quit, settings, return
    std::shared_ptr<const render::Sprite> volume_bar{};
    std::array<std::shared_ptr<const render::Sprite>, 2> check{};  // off, on
    Button accept{};
    std::array<Button, 2> load_buttons{};  // load, cancel
    std::array<Button, 2> save_buttons{};  // save, cancel
    std::array<std::shared_ptr<const render::Sprite>, 3> icons{};
    std::shared_ptr<const render::FontSet> fonts{};
    std::shared_ptr<const WarningBoxArt> warning{};
    std::array<std::string, kGameOptionCount> option_texts{};
    std::string empty_slot{};                        // the text of a slot without a save
    std::shared_ptr<const RemakeGameMenu> remake{};  // null = Classic: the original's first page
};
// `main_menu` = the original's load list of the main menu, else the menu of a running game. `remake`: the language of
// the Remake's first page; unset = the original's. `different_text`: the setting, for that page only. Errors name the
// missing data.
[[nodiscard]] Expected<std::shared_ptr<const GameMenuArt>, std::string> load_game_menu_art(
    Assets& assets, bool main_menu, std::optional<Language> remake = std::nullopt, bool different_text = false);

// Every button of the four pages.
enum class GameMenuButton : std::uint8_t {
    save,
    load,
    new_game,
    quit,
    settings,
    close,
    accept,   // settings page
    confirm,  // LOAD / SAVE of the lists
    cancel,
};

// A save name being typed.
struct SaveNameEdit {
    std::size_t row = 0;
    std::string text{};
    std::size_t cursor = 0;
    bool touched = false;             // a key was pressed: the first one, backspace, clears the old name
    bool cursor_lit = false;          // the blinking line under the cursor's place
    std::optional<TextEdit> field{};  // Remake: cursor and marking, in the place of `cursor`
};

// What changes while the menu is open.
struct GameMenuState {
    GameMenuPage page = GameMenuPage::main;
    std::optional<GameMenuButton> pressed{};
    std::optional<std::size_t> active{};  // Remake: the button of the first page that is held or chosen with the arrows
    bool only_pages = false;  // Remake: opened away from the map: saving, loading, a new game and quitting are dimmed
    std::int32_t music = kGameMenuSliderMax;  // slider positions 0 .. kGameMenuSliderMax
    std::int32_t effects = kGameMenuSliderMax;
    GameOptions options{};
    bool save_shut = false;       // SAVE is dimmed: this game cannot be saved (a campaign, #532)
    std::string more_settings{};  // Remake: the line that opens the remake's own settings; empty = none (Classic)
    bool fresh_names = false;  // Remake: a name typed into an empty or damaged slot takes the place of its text (#453)
    std::vector<SaveRows> lists{};  // the load page shows one at a time, the save page always the first
    std::size_t list = 0;
    int last_slot = 0;  // 1 .. 10: drawn bright in the first list; 0 = none
    std::optional<SaveNameEdit> edit{};
    std::optional<std::int32_t> slide{};  // rows of the panel that have come out; empty = all
};

// `sides`: draws the main menu's painting (the part of it behind the box on a wide canvas).
// `colours`: keeps the recoloured pictures from one frame to the next; null = made for this call.
void draw_game_menu(Surface& surface, const GameMenuArt& art, const GameMenuState& state,
                    const FrameSides* sides = nullptr, MenuColours* colours = nullptr);

// The rows of the panel that are out after step 1 .. kGameMenuSlideSteps of the opening.
[[nodiscard]] std::int32_t game_menu_slide(std::int32_t height, std::int32_t step) noexcept;

// What the app does for the menu.
struct GameMenuActions {
    // A save of list `list`, row `row` (0-based): the transition into the game, or a box with what went wrong.
    std::function<Transition(std::size_t list, std::size_t row)> load{};
    // Writes the game under `name` (empty = the player gave none); empty = written (the menu closes), else the box
    // to show.
    std::function<std::optional<Transition>(std::size_t row, const std::string& name)> save{};
    std::function<bool()> saved_later{};  // whether a box over the menu has written the game after all: the menu closes
    std::function<std::vector<SaveRows>()> lists{};  // read again whenever a list page opens
    std::function<int()> last_slot{};
    std::function<std::pair<int, int>()> levels{};  // the volumes as they are, percent
    std::function<Transition()> new_game{};         // the question before it
    std::function<Transition()> quit{};
    std::function<Transition()> no_save{};  // why SAVE is dimmed (GameMenuState::save_shut)
    std::function<void(bool effects, int percent, bool released)> volume{};
    std::function<void()> keep_volumes{};  // the button is let go beside the bar it has moved: no sample
    std::function<void(const GameOptions&)> options{};
    std::function<Transition()> load_page{};      // Remake: LOAD opens a page of its own (load_screen.hpp)
    std::function<Transition()> save_page{};      // the same for SAVE (save_screen.hpp)
    std::function<Transition()> more_settings{};  // the remake's own settings (GameMenuState::more_settings)
    // Remake: a page of the settings, which comes back here. `over_map`: the menu lies over the map and nothing else.
    std::function<Transition(MenuWord page, bool over_map)> page{};
    std::function<Transition(MenuWord word)> explain{};  // Remake: the help box of a button (right click)
    // A click on a slot that holds nothing to load.
    std::function<Transition(std::size_t list, std::size_t row)> not_loadable{};
};

// The game menu: save, load, settings, new game, quit.
class GameMenuScreen final : public Screen {
public:
    GameMenuScreen(std::shared_ptr<const GameMenuArt> art, GameMenuState start, GameMenuActions actions);
    [[nodiscard]] std::string_view name() const noexcept override {
        return art_->main_menu ? "load-list" : "game-menu";
    }
    [[nodiscard]] bool takes_text() const noexcept override { return state_.edit.has_value(); }
    [[nodiscard]] ScreenHelp help() const override;
    [[nodiscard]] bool opaque() const noexcept override { return art_->main_menu; }
    [[nodiscard]] bool gives_place() const noexcept override { return !art_->main_menu; }  // to a page of settings
    [[nodiscard]] std::optional<LiveBox> live_box() const override;
    // Classic: a key pressed while the panel moves counts afterwards, in the window that is open then (#2603).
    [[nodiscard]] bool only_works() const override { return closing_ || state_.slide.has_value(); }
    Transition handle(const InputEvent& event) override;
    // Classic: held buttons and volume bars are drawn and followed here.
    [[nodiscard]] PressUse press_use(render::Point /*at*/, MouseButton button) const override {
        return button == MouseButton::left ? PressUse::own : PressUse::waits;
    }
    void press_lost() override;
    Transition tick() override;
    [[nodiscard]] KeyUse original_key_use(const InputEvent& key) const override {
        if (state_.edit) {
            return KeyUse::own;
        }
        const bool pages = key.key == Key::page_up || key.key == Key::page_down;  // between several lists: not there
        return key.key == Key::enter ? KeyUse::click : pages ? KeyUse::nothing : KeyUse::own;
    }
    [[nodiscard]] bool drag_from(render::Point press) const override {
        return volume_moved_ || name_field().contains(press);
    }
    // The lists of LOAD and SAVE: every slot, the two buttons, the arrows between several lists. The first page
    // has keys of its own (remake_key).
    [[nodiscard]] MarkFields mark_fields() const override;
    [[nodiscard]] std::optional<render::Point> lit_point() const override;  // the button its arrows have chosen
    void draw(Surface& surface) override;
    [[nodiscard]] ClickSound click_sound(render::Point at) const override;
    [[nodiscard]] ClickSound key_sound(const InputEvent& event) const override;
    void other_opens() override {
        if (state_.edit && state_.edit->field) {
            state_.edit->field->end_drag();
        }
    }
    [[nodiscard]] const GameMenuState& state() const noexcept { return state_; }
    // Whether the first page has the buttons of the settings.
    [[nodiscard]] bool has_pages() const noexcept { return art_->remake != nullptr; }
    // Remake: opened by F10 away from the map (GameMenuState::only_pages).
    void set_only_pages(bool on) noexcept { state_.only_pages = on; }
    // Remake: the pictures again, for another language of the windows or another lettering (`different_text` = the
    // setting); both can change on one of the pages.
    void set_art_source(std::function<std::shared_ptr<const GameMenuArt>()> source,
                        std::function<bool()> different_text = {}) {
        source_ = std::move(source);
        different_text_ = std::move(different_text);
    }
    void pictures_changed() override;
    // The button of the Remake's first page under a point; its word is what the tooltip explains.
    [[nodiscard]] std::optional<MenuWord> word_at(render::Point at) const;
    // Over the main menu: its painting as wide as the menu shows it.
    [[nodiscard]] const FrameSides* sides() const noexcept override { return art_->main_menu ? &sides_ : nullptr; }
    [[nodiscard]] bool fills_height() const noexcept override { return art_->main_menu; }

private:
    // Input, page changes, slots, sliders and option switches.
    Transition key(const InputEvent& event);
    Transition edit_key(const InputEvent& event);
    // The Remake's first page.
    [[nodiscard]] bool remake_page() const noexcept { return art_->remake && state_.page == GameMenuPage::main; }
    [[nodiscard]] std::optional<std::size_t> remake_button_at(render::Point at) const;
    [[nodiscard]] bool usable(std::size_t button) const noexcept;
    Transition remake_key(const InputEvent& event);
    Transition press_remake(std::size_t button);
    void hold(render::Point at);  // the field under the pointer is the held one
    void hold_or_drag(render::Point at);
    void keep_volumes();
    void press(render::Point at);
    Transition release(render::Point at);
    Transition act(GameMenuButton button);
    void open_page(GameMenuPage page);
    [[nodiscard]] bool slides() const noexcept;
    Transition close();
    Transition load_row(std::size_t row);
    Transition save_chosen();
    [[nodiscard]] bool nameless(const SaveRow& row) const noexcept;
    void start_edit(std::size_t row);
    void type(char c);
    // Remake: the place of the name being typed, empty when there is none; an event for it, false = not the field's.
    [[nodiscard]] render::Rect name_field() const;
    bool edit_name(const InputEvent& event);
    void drag(render::Point at, bool released);
    void end_drag();  // where the slider stands: something else begins
    [[nodiscard]] std::optional<int> slider_at(render::Point at) const;
    void toggle(std::size_t option);
    void turn_list(bool forward);
    [[nodiscard]] std::optional<GameMenuButton> button_at(render::Point at) const;
    [[nodiscard]] std::optional<std::size_t> row_at(render::Point at) const;
    [[nodiscard]] bool on_pager(render::Point at) const;

    std::shared_ptr<const GameMenuArt> art_;
    std::function<std::shared_ptr<const GameMenuArt>()> source_{};
    std::function<bool()> different_text_{};
    GameMenuActions actions_;
    GameMenuState state_;
    // What the left button went down on.
    std::optional<std::size_t> held_row_{};
    std::optional<int> slider_{};  // the volume bar under the held pointer: 0 music, 1 effects
    bool volume_moved_ = false;    // since the button went down
    bool held_pager_ = false;
    bool held_outside_ = false;
    bool holding_ = false;  // the left button is down
    std::int32_t slide_step_ = 0;
    bool closing_ = false;
    // With `epilepsy` the panel rests between two ways (kGameMenuRest).
    [[nodiscard]] bool resting() const noexcept;
    static void note_moved() noexcept;
    Transition while_moving(const InputEvent& event);
    bool rested_ = false;             // this way has begun, or will begin, later than without the switch
    bool turn_back_ = false;          // a key meanwhile: it closes as soon as it is open, or the other way
    std::vector<InputEvent> kept_{};  // input for the menu, once it is open
    std::int32_t ticks_ = 0;
    FrameSides sides_;
    std::optional<MenuColours> colours_{};  // over a running game: the menu's colours on the palette below
};

// The original's warning box (message_box.hpp) as a screen of its own: any key or click closes it.
class WarningBoxScreen final : public Screen {
public:
    // `made_for`: the palette the box was remapped to, when it may open over a screen with another one.
    WarningBoxScreen(std::shared_ptr<const WarningBoxArt> art, std::shared_ptr<const render::FontSet> fonts,
                     std::string text, const std::optional<formats::Vga6Palette>& made_for = std::nullopt);
    [[nodiscard]] std::string_view name() const noexcept override { return "warning-box"; }
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    Transition handle(const InputEvent& event) override;
    void press_lost() override { pressed_ = false; }
    // The original's box is one field over the whole screen with the key Escape; the function keys close it, too.
    [[nodiscard]] KeyUse original_key_use(const InputEvent& key) const override { return one_field_key(key, true); }
    Transition tick() override;
    void draw(Surface& surface) override;
    // A second reason: its box follows when this one is closed.
    void set_next(std::string text) { next_ = std::move(text); }

private:
    std::string next_{};
    std::shared_ptr<const WarningBoxArt> art_;
    std::shared_ptr<const render::FontSet> fonts_;
    std::string text_;
    std::optional<MenuColours> colours_{};
    std::size_t step_ = 0;
    PassClock passes_{PassClock::kHalfTimerPasses};
    bool pressed_ = false;  // a click began here: the release of the click that opened the box does not close it
};

}  // namespace openmoo2::ui
