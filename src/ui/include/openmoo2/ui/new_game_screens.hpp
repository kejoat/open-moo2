// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The first screens of a new game, Classic presentation (issues #135, #142, #143, #144, docs/re/new-game.md): the main
// menu, the new game options screen, the race selection (with the race description lines), the custom race screen, the
// ruler name dialog and the banner colour screen. Positions and picture numbers are verified against DOSBox captures of
// the original, the credit roll of the main menu included. Not drawn: the fade between screens (the screens switch at
// once).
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

#include "openmoo2/audio/game_audio.hpp"
#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/render/paragraph.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/sim/custom_race.hpp"
#include "openmoo2/sim/last_race.hpp"
#include "openmoo2/sim/new_game.hpp"
#include "openmoo2/sim/race_description.hpp"
#include "openmoo2/sim/race_rules.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/campaign_note.hpp"
#include "openmoo2/ui/frame_sides.hpp"
#include "openmoo2/ui/live_language.hpp"
#include "openmoo2/ui/menu_letters.hpp"
#include "openmoo2/ui/menu_pictures.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/pass_clock.hpp"
#include "openmoo2/ui/screen.hpp"
#include "openmoo2/ui/text_edit.hpp"
#include "openmoo2/ui/wide_paintings.hpp"

namespace openmoo2::ui {

// ---- main menu -------------------------------------------------------------------------------------------------

inline constexpr std::size_t kMenuButtons = 6;  // continue, load game, new game, multi player, hall of fame, quit game
// The buttons of the main menu; the last three are the Remake's.
enum class MenuButton : std::uint8_t {
    continue_game,
    load_game,
    new_game,
    multi_player,
    hall_of_fame,
    quit_game,
    campaign,
    options,
    mods
};
inline constexpr std::size_t kAllMenuButtons = 9;
inline constexpr std::int32_t kMenuButtonX = 415;
inline constexpr std::array<std::int32_t, kMenuButtons> kMenuButtonY{172, 195, 217, 240, 262, 285};
inline constexpr std::size_t kMenuTitleFrames = 50;  // MAINMENU.LBX entry 0: frame 0 plus 49 delta frames

// The Remake's nine buttons on the higher monitor (#539, menu_pictures.hpp), as pictures to draw and as pixels for the
// opening.
struct RemakeMainMenu {
    MonitorButtons pixels{};
    std::array<MenuFaces<std::shared_ptr<const render::Sprite>>, kMainMenuRows.size()> buttons{};
    Language language{};  // of their words
};

// How the credit roll is written: the original has other values for each language (docs/re/new-game.md "Main menu").
struct CreditStyle {
    std::size_t font = 3;
    std::int32_t spacing = 1;
    std::int32_t names_x = 194;  // left edge of the second column
};

// Pictures, font and credit rows of the main menu.
struct MainMenuArt {
    formats::Vga6Palette base_palette{};  // FONTS.LBX palette 5
    std::shared_ptr<const formats::PaletteEntry> pointer_images{};
    std::optional<formats::PalettePart> palette_part{};                           // MAINMENU.LBX 1: all 256 colours
    std::shared_ptr<const render::Sprite> backdrop{};                             // MAINMENU.LBX 1
    std::array<std::shared_ptr<const render::Sprite>, kMenuTitleFrames> title{};  // MAINMENU.LBX 0, frames 0..49
    // Per button: normal (entry 3 + 3 b), highlighted (+1), disabled (+2).
    std::array<std::array<std::shared_ptr<const render::Sprite>, 3>, kMenuButtons> buttons{};
    std::shared_ptr<const render::FontSet> fonts{};
    // The credit roll's rows: the left and the right text of each (the data's own words), and how they are written.
    std::vector<std::pair<std::string, std::string>> credit_rows{};
    CreditStyle credit_style{};
    std::shared_ptr<const RemakeMainMenu> remake{};  // null = Classic: the original's six buttons
    std::string version_text{"Version 1.31"};        // main_menu_version() for the mode
};

// The text at the lower right of the main menu, the same in both languages: Classic has the original's, the Remake the
// number of this program (#2642).
[[nodiscard]] std::string main_menu_version(bool remake);

// `remake`: the language of the Remake's menu; unset = Classic. Pictures of another size than the original's (a mod)
// keep the six buttons.
[[nodiscard]] Expected<std::shared_ptr<const MainMenuArt>, std::string> load_main_menu_art(
    Assets& assets, std::optional<Language> remake = std::nullopt);

// The credit roll (docs/re/new-game.md "Main menu"): it starts 1.8 s after the menu opens and moves 2 pixels up every
// 0.165 s; row j of the text has its top at 422 + 14 j - 2 * step.
inline constexpr std::int32_t kCreditStartTicks = 107;           // screen ticks (60 a second) until the first step
inline constexpr std::int32_t kCreditStepsPer60000Ticks = 6069;  // steps per 60,000 ticks: 6.069 a second
// The roll runs on in a loop: two cycles measured 87.59 s apart (6.069 steps a second = 531.6 steps; the last row
// leaves the window with step 521, then the original waits); the remake restarts every 532 steps. A language with more
// rows (German: 59 for 57) has a longer cycle.
inline constexpr std::int32_t kCreditRowPitch = 14;
inline constexpr std::int32_t kCreditFirstRowTop = 422;
inline constexpr render::ClipRect kCreditClip{66, 179, 354, 422};  // right under the title (#950)
// Remake (#530): the first row starts here, hidden by the frame and its device, and the upper rows fade.
inline constexpr std::int32_t kCreditHiddenTop = 450;
inline constexpr std::int32_t kCreditFadeRows = 28;
// Its way is longer by the hidden part and so is its cycle: otherwise the last row would vanish on its way out.
[[nodiscard]] constexpr std::int32_t credit_cycle_steps(std::size_t rows, bool behind) noexcept {
    constexpr std::int32_t kGoneBelow = 243, kWait = 11;  // the way of the first row up to the upper edge, in pixels
    const std::int32_t last = (kGoneBelow + kCreditRowPitch * static_cast<std::int32_t>(rows)) / 2 + 1;
    return last + kWait + (behind ? (kCreditHiddenTop - kCreditFirstRowTop) / 2 : 0);
}
inline constexpr std::int32_t kCreditLeftX = 66;

// The opening (docs/re/new-game.md "The opening"): the monitor with the buttons moves in from the right edge, one
// picture per tick of the original's timer. The last picture is the finished menu.
inline constexpr std::size_t kMenuOpeningPictures = kMenuTitleFrames - 1;
inline constexpr std::size_t kMenuMoveSoundPicture = 5;   // the sound of the movement begins with this picture
inline constexpr std::size_t kMenuStopSoundPicture = 46;  // it ends and the one of the stop begins

// What the main menu shows now.
struct MainMenuState {
    std::optional<std::size_t> opening{};  // the picture of the opening, empty = the finished menu
    std::optional<MenuButton> hover{};
    // By MenuButton, see docs/re/new-game.md.
    std::array<bool, kAllMenuButtons> enabled{false, false, true, true, true, true, true, true, true};
    std::int32_t credit_step = -1;  // -1 = the roll has not started
    bool credits_behind = false;    // Remake: the roll comes out from behind the frame and fades at the top (#530)
};

// The buttons that the menu shows, from top to bottom, with their places on the 640x480 picture.
struct MainMenuButtonPlace {
    MenuButton button{};
    render::Rect rect{};
    const MenuFaces<std::shared_ptr<const render::Sprite>>* faces = nullptr;
};
[[nodiscard]] std::vector<MainMenuButtonPlace> main_menu_buttons(const MainMenuArt& art);

// `wide`: the finished background (the painting with the title and the menu's monitor) for `places`; without it the
// original's is drawn.
void draw_main_menu(Surface& surface, const MainMenuArt& art, const MainMenuState& state,
                    const MainMenuPlaces& places = {}, const render::Framebuffer8* wide = nullptr);

// The main menu: buttons with hot keys over the credit roll.
class MainMenuScreen final : public Screen {
public:
    using Action = std::function<Transition(MenuButton)>;
    MainMenuScreen(std::shared_ptr<const MainMenuArt> art, Action action);
    [[nodiscard]] std::string_view name() const noexcept override { return "main-menu"; }
    [[nodiscard]] ClickSound click_sound(render::Point at) const override;
    [[nodiscard]] ClickSound key_sound(const InputEvent& event) const override;
    [[nodiscard]] ScreenHelp help() const override;
    Transition handle(const InputEvent& event) override;
    void press_lost() override { held_ = false; }
    Transition tick() override;
    [[nodiscard]] KeyUse original_key_use(const InputEvent& key) const override {
        return key.key == Key::enter ? KeyUse::click : KeyUse::own;
    }
    void shown_again() override;
    void draw(Surface& surface) override;
    [[nodiscard]] bool wide() const noexcept override { return true; }
    [[nodiscard]] bool fills_height() const noexcept override { return true; }
    [[nodiscard]] const MainMenuState& state() const noexcept { return state_; }
    using Sound = std::function<void(const audio::EffectOrder&)>;
    // The menu begins with its opening: the first menu of a run (#473). With "calm pictures" it does not.
    // `n_starts_new_game`: in the Remake N does during the opening what it does after it (#491); Classic leaves it out.
    void start_opening(Sound sound, bool n_starts_new_game = false);
    // A button without use is grey and cannot be pressed: Continue and Load without saves.
    void set_enabled(MenuButton button, bool enabled) { state_.enabled[static_cast<std::size_t>(button)] = enabled; }
    // Remake: the credits come out from behind the frame (#530); Classic cuts them in empty space as the original.
    void set_credits_behind(bool on) noexcept { state_.credits_behind = on; }
    // While a box stands over the menu there are no credits; afterwards they begin anew (#528).
    void rest_credits(bool on) noexcept {
        if (on) {
            shown_again();
        }
    }
    // Remake: the help box of a button that the player's help texts do not know (right click).
    using Explain = std::function<Transition(MenuWord word)>;
    void set_explain(Explain explain) { explain_ = std::move(explain); }
    // Remake: the pictures again, for another language of the windows (it can change on one of the pages).
    void set_art_source(std::function<std::shared_ptr<const MainMenuArt>()> source) { source_ = std::move(source); }
    void pictures_changed() override;
    // The Remake's button under a point, dimmed ones too; its word is what the tooltip explains.
    [[nodiscard]] std::optional<MenuWord> word_at(render::Point at) const;
    [[nodiscard]] std::optional<render::Point> lit_point() const override;  // Remake: the middle of the lit button

protected:
    void canvas_changed() override;

private:
    [[nodiscard]] std::optional<MenuButton> button_at(render::Point p) const;
    Transition opening_input(const InputEvent& event);
    Transition key(const InputEvent& event);
    void end_opening(bool skipped);
    void play(audio::Effect effect, audio::EffectOrder::Kind kind = audio::EffectOrder::Kind::play) const;
    std::shared_ptr<const MainMenuArt> art_;
    Action action_;
    MainMenuState state_{};
    std::vector<MainMenuButtonPlace> buttons_{};
    Explain explain_{};
    std::function<std::shared_ptr<const MainMenuArt>()> source_{};
    MainMenuPlaces places_{};
    // For a canvas wider than 640 columns, in the Remake for every one; made when first drawn.
    void look_at_painting();
    void make_background();
    render::Framebuffer8 bare_{};                 // the original's painting without the monitor
    formats::Palette colours_{};                  // its colours
    bool known_ = false;                          // it can stand whole in the middle (menu_space.hpp)
    render::Framebuffer8 wide_bare_{};            // the wide background without the monitor
    render::Framebuffer8 painting_{};             // the same with the monitor
    std::optional<std::size_t> shown_opening_{};  // the picture of the opening in it
    bool held_ = false;                           // the left mouse button went down on this screen
    bool opening_takes_n_ = false;                // Remake: N skips the opening and starts a new game
    std::int32_t ticks_ = 0;
    Sound sound_{};
    PassClock opening_clock_{};
};

// ---- new game options ------------------------------------------------------------------------------------------

inline constexpr render::Point kOptionsBackdropAt{15, 5};
inline constexpr std::array<render::Point, sim::kOptionKinds> kOptionPictureAt{
    {{136, 124}, {291, 124}, {446, 124}, {136, 264}, {291, 264}}};
inline constexpr std::int32_t kOptionPictureSize = 65;
inline constexpr std::array<render::Point, 3> kOptionSwitchAt{{{395, 264}, {395, 300}, {395, 335}}};
inline constexpr render::Point kOptionsCancelAt{115, 391};
inline constexpr render::Point kOptionsAcceptAt{433, 392};

// What the options screen needs of the player's text: E string numbers of the value names.
struct OptionTexts {
    std::shared_ptr<const formats::StringTable> e{};
    // The Italian original builds the words for small and medium in one buffer: the smallest galaxy reads as medium.
    bool small_reads_medium = false;
    // `by_lot`: the limits of a random number of empires before a campaign; zeros = 2 to `settings.players`.
    [[nodiscard]] std::string value_text(const sim::NewGameSettings& settings, sim::OptionKind kind,
                                         std::pair<int, int> by_lot = {}) const;
};

// Pictures and texts of the game options page.
struct NewGameOptionsArt {
    formats::Vga6Palette base_palette{};  // FONTS.LBX palette 9
    std::shared_ptr<const formats::PaletteEntry> pointer_images{};
    std::optional<formats::PalettePart> frame_palette{};  // RACEOPT.LBX 0: colours 0..127
    std::shared_ptr<const render::Sprite> frame{};        // RACEOPT.LBX 0
    std::shared_ptr<const render::Sprite> backdrop{};     // NEWGAME.LBX 28
    // NEWGAME.LBX 1..3 (age), 4..8 (difficulty), 9..12 (size), 13..19 (players), 20..22 (tech level)
    std::array<std::shared_ptr<const render::Sprite>, 22> pictures{};
    // 9 to 13 players, made from the pictures of the others (ui/more_empires_art.hpp)
    std::array<std::shared_ptr<const render::Sprite>, sim::kMostPlayers - sim::kMaxPlayersChoice> more_players{};
    std::shared_ptr<const render::Sprite> random_players{};             // a question mark of the same stone (#705)
    std::array<std::optional<formats::PalettePart>, 3> age_palettes{};  // the ages' pictures carry colours 128..255
    std::array<std::array<std::shared_ptr<const render::Sprite>, 2>, 3> switches{};  // NEWGAME.LBX 23..25, off / on
    std::array<std::array<std::shared_ptr<const render::Sprite>, 2>, 2>
        buttons{};  // NEWGAME.LBX 26 cancel, 27 accept: normal / pressed
    std::shared_ptr<const render::FontSet> fonts{};
    OptionTexts texts{};
    std::shared_ptr<const HelpBoxArt> help{};  // Remake: the box that explains the number of empires (#647)
};

[[nodiscard]] Expected<std::shared_ptr<const NewGameOptionsArt>, std::string> load_new_game_options_art(
    Assets& assets, bool small_reads_medium = false);

// What the options screen shows as chosen.
struct NewGameOptionsState {
    sim::NewGameSettings settings{};
    std::optional<std::size_t> pressed_button{};  // 0 cancel, 1 accept while the left button is held on it
    std::pair<int, int> by_lot{};                 // before a campaign: the limits of a random number of empires (#2636)
};

// Here and below: `sides` draws the frame of pipes, larger on a larger canvas; without it the original's picture.
void draw_new_game_options(Surface& surface, const NewGameOptionsArt& art, const NewGameOptionsState& state,
                           const FrameSides* sides = nullptr);

// Difficulty, galaxy and the three switches before a new game; CANCEL pops, ACCEPT calls on.
class NewGameOptionsScreen final : public Screen {
public:
    using Accept = std::function<Transition(const sim::NewGameSettings&)>;
    NewGameOptionsScreen(std::shared_ptr<const NewGameOptionsArt> art, Accept accept);
    // What is chosen when it opens (a campaign that shows this screen).
    void set_settings(const sim::NewGameSettings& settings) { state_.settings = settings; }
    [[nodiscard]] std::string_view name() const noexcept override { return "new-game-options"; }
    [[nodiscard]] ClickSound click_sound(render::Point at) const override;
    [[nodiscard]] ScreenHelp help() const override;
    Transition handle(const InputEvent& event) override;
    Transition tick() override;
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override;
    [[nodiscard]] KeyUse original_key_use(const InputEvent& key) const override {
        return key.key == Key::enter ? KeyUse::click : KeyUse::own;
    }
    // Every option with its picture and plate, the switches, CANCEL and ACCEPT; it begins on ACCEPT.
    [[nodiscard]] MarkFields mark_fields() const override;
    void draw(Surface& surface) override;
    void guide_place(const GuideAsk& ask, GuideAnswer& answer) const override;
    [[nodiscard]] const FrameSides* sides() const noexcept override { return &sides_; }
    [[nodiscard]] render::Size largest_canvas() const noexcept override { return kPipeFrameCanvas; }
    [[nodiscard]] const NewGameOptionsState& state() const noexcept { return state_; }
    // The choices the page opens with: those accepted last (#952). To be called before offer_more_empires().
    void start_with(const sim::NewGameSettings& settings) { state_.settings = settings; }
    // Remake (#647): up to 13 empires, as many as the galaxy of the chosen size with these generator settings holds.
    // `room` is kept up to date for the windows that follow. Without this call the window is the original's.
    void offer_more_empires(std::shared_ptr<sim::EmpireRoom> room, const sim::GalaxyOptions& galaxy, Language language);
    // The language of our windows and the generator's settings may change while this one is open: F10 leads to the
    // pages of the settings.
    using Now = std::function<std::pair<Language, sim::GalaxyOptions>()>;
    void follow(Now now) { now_ = std::move(now); }
    // Remake, before a campaign (#994): only these values can be chosen, everything else says who has set it.
    void limit(OptionLimits limits);
    // A page without limits, because a guide leads through it: what the plate of a random number shows.
    void show_lot(std::pair<int, int> by_lot) { state_.by_lot = by_lot; }
    // The tooltip (comfort `tooltips`) at a screen point; "" = none.
    [[nodiscard]] std::string tooltip(render::Point at) const;

private:
    // After another size or number: what fits, and the sentence about it.
    void settle_empires();
    [[nodiscard]] bool number_changed() const;
    // The same page before a campaign.
    [[nodiscard]] std::vector<int> open_values(std::size_t option) const;
    [[nodiscard]] int room_limited() const;  // for how many empires there is room
    void step_limited(std::size_t option, int by);
    Transition handle_limited(const InputEvent& event);
    void fit_limited();   // the number of empires after another size or other rules
    void look_limited();  // asks `now_`
    [[nodiscard]] std::string limited_tooltip(render::Point at) const;
    void look_again();  // asks `now_` and whether a window over this one changed the number in `room_`

    std::shared_ptr<const NewGameOptionsArt> art_;
    Accept accept_;
    NewGameOptionsState state_{};
    FrameSides sides_;
    std::shared_ptr<sim::EmpireRoom> room_{};  // null: the original's 2 to 8
    sim::GalaxyOptions galaxy_{};
    LiveLanguage language_ = Language::english;
    Now now_{};
    std::optional<OptionLimits> limits_{};
    int room_seen_ = 0;  // room_limited() when the number was fitted last
    int wanted_ = 0;     // the number of empires the player took last; a smaller galaxy may hold fewer
};

// ---- race selection --------------------------------------------------------------------------------------------

inline constexpr std::size_t kRaceButtons = 14;  // 13 premade races, then custom
inline constexpr std::int32_t kRaceButtonLeftX = 351;
inline constexpr std::int32_t kRaceButtonRightX = 477;
inline constexpr std::int32_t kRaceButtonTop = 90;
inline constexpr std::int32_t kRaceButtonPitch = 48;
inline constexpr std::int32_t kRaceButtonWidth = 123;
inline constexpr std::int32_t kRaceButtonHeight = 45;
inline constexpr std::size_t kDefaultRaceHighlight = 3;      // at first, with the pointer beside the buttons (#1654)
inline constexpr render::Point kRaceDescriptionAt{50, 391};  // first line of the description under the portrait
inline constexpr std::int32_t kRaceDescriptionWidth = 295;   // the width the original gives its printer (0x5C190)

[[nodiscard]] render::Point race_button_origin(std::size_t button) noexcept;

inline constexpr render::Point kRaceTitleAt{366, 52};
inline constexpr render::Point kRacePictureTitleAt{367, 48};

// Pictures and descriptions of the race selection.
struct RaceSelectArt {
    formats::Vga6Palette base_palette{};  // FONTS.LBX palette 9
    std::shared_ptr<const formats::PaletteEntry> pointer_images{};
    std::optional<formats::PalettePart> frame_palette{};  // RACEOPT.LBX 0
    std::shared_ptr<const render::Sprite> frame{};
    std::shared_ptr<const render::Sprite> title{};          // RACESEL.LBX 33
    std::shared_ptr<const render::Sprite> picture_title{};  // RACESEL.LBX 29 (custom race: pictures)
    render::Point title_at = kRaceTitleAt;
    render::Point picture_title_at = kRacePictureTitleAt;
    std::shared_ptr<const render::Sprite> portrait_frame{};                       // RACESEL.LBX 0
    std::array<std::shared_ptr<const render::Sprite>, kRaceButtons> portraits{};  // RACESEL.LBX 15 + n
    std::array<std::optional<formats::PalettePart>, kRaceButtons> portrait_palettes{};
    std::array<std::array<std::shared_ptr<const render::Sprite>, 2>, kRaceButtons> buttons{};  // RACESEL.LBX 1 + n
    std::shared_ptr<const render::FontSet> fonts{};
    // The wrapped description lines of each premade race (the custom button has none).
    std::array<render::ParagraphLayout, kRaceButtons> descriptions{};
    // Several people at one computer: the note in the portrait's window when another one has the race (#291).
    render::ParagraphLayout taken_note{};
    render::ParagraphStyle note_style{};  // of that note, for the one of a campaign
    // The last button of the picture choice: the custom race used last (PATCH13.LBX 1), its sentence and name (#844).
    std::array<std::shared_ptr<const render::Sprite>, 2> last_race_button{};  // null = not offered
    render::ParagraphLayout last_race_description{};
    std::string last_race_name{};
};

// `rules` gives the amounts the description prints; the texts come from the data's own tables.
[[nodiscard]] Expected<std::shared_ptr<const RaceSelectArt>, std::string> load_race_select_art(
    Assets& assets, const sim::RaceRules& rules);
// As above for the picture choice, with the button for the custom race used last. `halves`: sim::describe_race.
[[nodiscard]] Expected<std::shared_ptr<const RaceSelectArt>, std::string> load_race_select_art(
    Assets& assets, const sim::RaceRules& rules, const sim::LastRace& last, sim::Halves halves);

inline constexpr render::Point kLastRaceNameAt{197, 42};  // the middle of its first line

// What the race selection shows.
struct RaceSelectState {
    std::size_t highlight = kDefaultRaceHighlight;  // the button last under the pointer
    // The custom button opens this variant: the title asks for a race picture, there is no custom button and no
    // description (verified 2026-12-15).
    bool picture_mode = false;
    // The screen fades in without the portrait; the portrait is drawn right after the fade (verified 2026-12-16).
    bool portrait_visible = true;
    std::array<bool, kRaceButtons> taken{};   // races another human has chosen: a note for the portrait, no click
    std::array<bool, kRaceButtons> closed{};  // races a campaign does not allow (#994): dark, with a note, no click
    render::ParagraphLayout closed_note{};
    bool lit = true;  // a click on a taken race puts its button's light out
};

void draw_race_select(Surface& surface, const RaceSelectArt& art, const RaceSelectState& state,
                      const FrameSides* sides = nullptr);

// Picks a premade race; with `picture_mode` only the picture for a custom one.
class RaceSelectScreen final : public Screen {
public:
    // Called with the premade race number 0..12; the custom button and the one of the last custom race give 13.
    using Choose = std::function<Transition(std::uint8_t race)>;
    RaceSelectScreen(std::shared_ptr<const RaceSelectArt> art, Choose choose, bool picture_mode = false);
    [[nodiscard]] std::string_view name() const noexcept override { return "race-select"; }
    [[nodiscard]] ClickSound click_sound(render::Point at) const override;
    [[nodiscard]] ScreenHelp help() const override { return help::race_select(); }
    Transition handle(const InputEvent& event) override;
    // The pointer may stand on a button already (#1654). A race that was given stays lit until the hand moves.
    void first_look(render::Point pointer) override {
        if (!race_given_) {
            point(pointer);
        }
    }
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override;
    [[nodiscard]] KeyUse original_key_use(const InputEvent& key) const override {
        return key.key == Key::enter ? KeyUse::click : KeyUse::own;
    }
    // The races that are free.
    [[nodiscard]] MarkFields mark_fields() const override;
    void draw(Surface& surface) override;
    void guide_place(const GuideAsk& ask, GuideAnswer& answer) const override;
    [[nodiscard]] const FrameSides* sides() const noexcept override { return &sides_; }
    [[nodiscard]] render::Size largest_canvas() const noexcept override { return kPipeFrameCanvas; }
    [[nodiscard]] const RaceSelectState& state() const noexcept { return state_; }
    // The race whose portrait shows at first (a campaign that names one).
    void set_highlight(std::size_t race) noexcept {
        state_.highlight = race < kRaceButtons ? race : state_.highlight;
        race_given_ = true;
    }
    // Opens the screen as the original does after the options: the portrait appears with the first tick (after the
    // fade-in, which does not tick the screen).
    void hide_portrait_until_tick() noexcept {
        state_.portrait_visible = false;
        portrait_pending_ = true;
    }
    Transition tick() override;
    // Several people at one computer: the races the others have, and what Escape does (nothing when unset).
    void set_seat(const std::array<bool, kRaceButtons>& taken, std::function<Transition()> cancel) {
        state_.taken = taken;
        cancel_ = std::move(cancel);
    }
    // Remake, before a campaign (#994): the races it does not allow, and what stands in the place of their portrait
    // (in both languages: the player may choose the other one while the window is open).
    void set_closed(const std::array<bool, kRaceButtons>& closed, Bilingual note);

private:
    void lay_note();  // the note of the closed races in the language of now
    Bilingual closed_words_{};
    std::optional<Language> closed_in_{};  // the language it was laid out in
    [[nodiscard]] std::optional<std::size_t> button_at(render::Point p) const;
    void point(render::Point p);  // the button under the pointer lights up, beside them the last one stays
    // The buttons shown: the picture choice has the last one only for the custom race used last.
    [[nodiscard]] std::size_t buttons() const noexcept {
        return kRaceButtons - (state_.picture_mode && !art_->last_race_button[0] ? 1 : 0);
    }
    std::shared_ptr<const RaceSelectArt> art_;
    Choose choose_;
    std::function<Transition()> cancel_{};
    RaceSelectState state_{};
    bool portrait_pending_ = false;
    bool race_given_ = false;
    FrameSides sides_;
};

// ---- ruler name ------------------------------------------------------------------------------------------------

// The dialog that follows the race selection (docs/re/new-game.md "Ruler name"): the dialog picture and its accept
// button (INBOX.LBX) are drawn with their colours mapped to the nearest colours of the screen palette, so the look
// depends on the race's portrait colours (128..255).
inline constexpr render::Point kRulerDialogAt{177, 125};
inline constexpr render::Point kRulerAcceptAt{273, 225};
inline constexpr render::Point kRulerNameAt{221, 186};
inline constexpr std::int32_t kRulerTitleCentreX = 320;
inline constexpr std::int32_t kRulerTitleY = 147;
inline constexpr std::int32_t kRulerCursorY = 196;
inline constexpr std::int32_t kRulerCursorWidth = 8;
// A character is accepted while the text width before it is below this many pixels (verified: 102 accepts, 103 not).
inline constexpr std::int32_t kRulerNameWidthLimit = 103;
// Remake: the letters the save keeps of a ruler's name. Narrow ones could pass the width with more; the original's box
// asks for the width alone, and so does Classic.
inline constexpr std::size_t kRulerNameMaxChars = 19;
inline constexpr std::int32_t kRulerCursorBlinkTicks = 30;  // hypothesis: half a second on, half a second off

// The text field of the two name boxes (docs/re/new-game.md "Ruler name dialog"), in Classic as the original has it
// (#955): a click on the field takes the name, one beside it ends the typing, and then letters and Enter do nothing;
// Backspace as the first key empties the field. The Remake goes on typing and takes one letter away.
struct NameField {
    bool original = false;
    bool typing = true;
    bool first_key = true;
    // The left mouse button went down or up, on the field or beside it.
    void touched(bool on_field) noexcept { typing = typing && (on_field || !original); }
    [[nodiscard]] bool takes_name(bool on_field) const noexcept { return on_field && original; }
    // `whole`: with Ctrl held, which empties the field at any time, as in the original (#1398).
    void backspace(std::string& name, bool whole) {
        if ((std::exchange(first_key, false) && original) || whole) {
            name.clear();
        } else if (!name.empty()) {
            name.pop_back();
        }
    }
};
// The two fields, measured from the corner of the box.
inline constexpr render::Rect kRulerNameField{34, 54, 103, 27};
inline constexpr render::Rect kStarNameField{34, 54, 82, 27};

// Pictures and title of the dialog that asks the ruler's name.
struct RulerNameArt {
    formats::Vga6Palette base_palette{};  // FONTS.LBX palette 9
    std::shared_ptr<const formats::PaletteEntry> pointer_images{};
    std::optional<formats::PalettePart> frame_palette{};     // RACEOPT.LBX 0: colours 0..127
    std::optional<formats::PalettePart> portrait_palette{};  // RACESEL.LBX 15 + race: colours 128..255 stay loaded
    std::optional<formats::PalettePart> dialog_palette{};    // INBOX.LBX 0: the 32 colours the dialog is drawn with
    std::shared_ptr<const render::Sprite> frame{};           // RACEOPT.LBX 0
    std::shared_ptr<const render::Sprite> frame_cover{};     // after a custom race: over the frame's lower end
    std::shared_ptr<const render::Sprite> dialog{};          // INBOX.LBX 0, frame 0
    std::shared_ptr<const render::Sprite> accept{};          // INBOX.LBX 1, frame 0
    std::shared_ptr<const render::FontSet> fonts{};
    std::string title{};  // message 26 of KENTEXT1.LBX in the data's language
};

// `after_custom_race`: the picture and colours of the custom race screen stay behind the dialog, as in the original.
[[nodiscard]] Expected<std::shared_ptr<const RulerNameArt>, std::string> load_ruler_name_art(
    Assets& assets, std::uint8_t race, bool after_custom_race = false);

// What the name entry shows.
struct RulerNameState {
    std::string name{};
    bool cursor_on = false;
    TextEdit edit{};  // Remake: cursor and marking; in Classic the cursor is always at the end
};

void draw_ruler_name(Surface& surface, const RulerNameArt& art, const RulerNameState& state,
                     const FrameSides* sides = nullptr);

// Whether `name` may take one more character: its text width (font 3) is below kRulerNameWidthLimit.
[[nodiscard]] bool ruler_name_has_room(const RulerNameArt& art, const std::string& name);

// The ruler name dialog after the race selection.
class RulerNameScreen final : public Screen {
public:
    // Called with the finished name, without blanks at its ends. An empty one means the proposed name (#953).
    using Accept = std::function<Transition(const std::string& name)>;
    RulerNameScreen(std::shared_ptr<const RulerNameArt> art, std::string default_name, Accept accept);
    [[nodiscard]] std::string_view name() const noexcept override { return "ruler-name"; }
    [[nodiscard]] ClickSound click_sound(render::Point at) const override;
    void set_original_field(bool on) noexcept { field_.original = on; }  // Classic, see NameField
    // What Escape does: back to the races or to the sheet of a custom race (0x5D2BB). Unset = nothing.
    void set_cancel(std::function<Transition()> cancel) { cancel_ = std::move(cancel); }
    [[nodiscard]] ScreenHelp help() const override { return help::whole_screen(help::kNamePrompt); }
    [[nodiscard]] bool takes_text() const noexcept override { return field_.typing; }
    [[nodiscard]] KeyUse original_key_use(const InputEvent& key) const override {
        return key.key == Key::enter && !field_.typing ? KeyUse::click : KeyUse::own;
    }
    [[nodiscard]] bool drag_from(render::Point press) const override;  // marking letters
    Transition handle(const InputEvent& event) override;
    void press_lost() override {
        pressed_ = false;
        state_.edit.end_drag();
    }
    Transition tick() override;
    void draw(Surface& surface) override;
    void guide_place(const GuideAsk& ask, GuideAnswer& answer) const override;
    [[nodiscard]] const FrameSides* sides() const noexcept override { return &sides_; }
    [[nodiscard]] render::Size largest_canvas() const noexcept override { return kPipeFrameCanvas; }
    void other_opens() override { state_.edit.end_drag(); }
    [[nodiscard]] const RulerNameState& state() const noexcept { return state_; }

private:
    [[nodiscard]] render::Rect name_field() const;  // where the mouse reaches the name, from the corner of the box
    [[nodiscard]] bool on_accept(render::Point p) const;
    Transition finish();
    std::shared_ptr<const RulerNameArt> art_;
    Accept accept_;
    std::function<Transition()> cancel_{};
    std::string proposed_{};
    RulerNameState state_{};
    NameField field_{};
    bool pressed_ = false;
    std::int32_t ticks_ = 0;
    FrameSides sides_;
};

// ---- home star name prompt -------------------------------------------------------------------------------------

// The prompt over the galaxy map at the start of a game (docs/re/new-game.md "Home star name prompt"): the ruler
// dialog's pictures (INBOX.LBX) at another place, colours matched to the screen palette of the map. The screen is a
// popup: the map stays drawn below (and stands still).
inline constexpr render::Point kHomePromptAt{131, 146};
inline constexpr render::Point kHomePromptAcceptAt{227, 246};
inline constexpr render::Point kHomePromptNameAt{175, 207};
inline constexpr std::int32_t kHomePromptTitleCentreX = 274;
inline constexpr std::int32_t kHomePromptTitleY = 168;
inline constexpr std::int32_t kHomePromptCursorY = 217;
// One more character while the text before it has at most this width and fewer than so many characters (verified,
// docs/re/new-game.md); the star's record holds no more.
inline constexpr std::int32_t kHomePromptWidthLimit = 112;
inline constexpr std::size_t kHomePromptMaxChars = 14;

// Where the star name prompt sits (the original's input box takes its corner as an argument; every other position
// follows from it: ACCEPT at +(96, 100), the name at +(44, 61), the title centred in the dialog's 288 pixels at y +
// 22). Over a screen whose palette differs from the map's (the landing scene) the original remaps the text colours like
// the pictures: dialog colours 12, 24 and 19 looked up in the screen palette with its colour search.
struct StarPromptPlace {
    render::Point at{131, 146};
    bool remap_text = false;
};
inline constexpr StarPromptPlace kHomePromptPlace{{131, 146}, false};
inline constexpr StarPromptPlace kLandingPromptPlace{{177, 125}, true};  // after a landing (issue #205)

// Pictures and title of the star name prompt.
struct HomePromptArt {
    std::optional<formats::PalettePart> dialog_palette{};  // INBOX.LBX 0: the 32 colours the dialog is drawn with
    std::shared_ptr<const render::Sprite> dialog{};        // INBOX.LBX 0, frame 0
    std::shared_ptr<const render::Sprite> accept{};        // INBOX.LBX 1, frame 0
    std::shared_ptr<const render::Sprite> accept_held{};   // its frame 1: the lettering is lit while it is held (#954)
    std::shared_ptr<const render::FontSet> fonts{};
    std::string title{};  // the data's own prompt text (H string 257, or 256 for a colony's star)
};

// `title_string` is the H string of the title: 257 "home star" (default), 256 for the star of a new colony.
[[nodiscard]] Expected<std::shared_ptr<const HomePromptArt>, std::string> load_home_prompt_art(
    Assets& assets, std::size_t title_string = 257);

// Draws the dialog over what the surface already shows (the galaxy map, or the landing scene).
void draw_home_prompt(Surface& surface, const HomePromptArt& art, const RulerNameState& state,
                      const StarPromptPlace& place = kHomePromptPlace);

// Names the home star (or a new colony's star) in a popup over the map.
class HomeStarPromptScreen final : public Screen {
public:
    // Called with the finished name.
    using Accept = std::function<Transition(const std::string& name)>;
    HomeStarPromptScreen(std::shared_ptr<const HomePromptArt> art, std::string default_name, Accept accept,
                         StarPromptPlace place = kHomePromptPlace);
    [[nodiscard]] std::string_view name() const noexcept override { return "home-star-prompt"; }
    [[nodiscard]] ClickSound click_sound(render::Point at) const override;
    // What follows when the old name stays (Escape, an empty name); unset = the prompt just closes.
    void set_name_kept(std::function<Transition()> follow) { name_kept_ = std::move(follow); }
    void set_original_field(bool on) noexcept { field_.original = on; }  // Classic, see NameField
    [[nodiscard]] bool takes_text() const noexcept override { return field_.typing; }
    [[nodiscard]] KeyUse original_key_use(const InputEvent& key) const override {
        return key.key == Key::enter && !field_.typing ? KeyUse::click : KeyUse::own;
    }
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override;
    [[nodiscard]] bool drag_from(render::Point press) const override;  // marking letters
    [[nodiscard]] ScreenHelp help() const override { return help::whole_screen(help::kNamePrompt, HelpLook::map); }
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    Transition handle(const InputEvent& event) override;
    void press_lost() override {
        pressed_ = false;
        state_.edit.end_drag();
    }
    Transition tick() override;
    void draw(Surface& surface) override;
    void guide_place(const GuideAsk& ask, GuideAnswer& answer) const override;
    void other_opens() override { state_.edit.end_drag(); }
    [[nodiscard]] const RulerNameState& state() const noexcept { return state_; }

private:
    Transition finish();
    [[nodiscard]] render::Rect name_field() const;  // where the mouse reaches the name, from the corner of the box
    [[nodiscard]] render::Rect accept_field() const;
    std::shared_ptr<const HomePromptArt> art_;
    Accept accept_;
    std::function<Transition()> name_kept_{};
    StarPromptPlace place_{};
    RulerNameState state_{};
    NameField field_{};
    std::shared_ptr<const render::Sprite> held_{};  // ACCEPT pressed, in the screen's colours
    bool pressed_ = false;
    std::int32_t ticks_ = 0;
};

// ---- banner colour ---------------------------------------------------------------------------------------------

inline constexpr render::Point kBannerPanelAt{55, 67};
// Top-left corner of the eight banners (two rows of four; the pictures differ by a pixel in size).
inline constexpr std::array<render::Point, sim::kBannerCount> kBannerAt{
    {{96, 145}, {220, 145}, {344, 145}, {467, 145}, {96, 281}, {220, 281}, {344, 281}, {467, 281}}};
inline constexpr std::size_t kBannerFirstEntry = 34;  // RACESEL.LBX: 8 * race + colour
// The same for a game of `count` banners: more than eight stand in three rows (Remake, ui/more_empires_art.hpp).
[[nodiscard]] render::Point banner_at_place(std::size_t banner, std::size_t count) noexcept;

// Pictures of the banner colour choice.
struct BannerArt {
    formats::Vga6Palette base_palette{};  // FONTS.LBX palette 9
    std::shared_ptr<const formats::PaletteEntry> pointer_images{};
    std::optional<formats::PalettePart> frame_palette{};  // RACEOPT.LBX 0
    std::optional<formats::PalettePart> panel_palette{};  // RACESEL.LBX 32: colours 128..255
    std::shared_ptr<const render::Sprite> frame{};
    std::shared_ptr<const render::Sprite> frame_cover{};  // after a custom race: over the frame's lower end
    std::shared_ptr<const render::Sprite> panel{};        // RACESEL.LBX 32, with more than eight banners made from it
    std::vector<std::shared_ptr<const render::Sprite>> banners{};  // the race's emblem in 8 or 13 colours
    std::shared_ptr<const render::FontSet> fonts{};                // for the colours' names (`access_signs`)
};

// `after_custom_race`: as for the ruler name. `count`: 8, or 13 for a game of more empires (sim::banner_count).
[[nodiscard]] Expected<std::shared_ptr<const BannerArt>, std::string> load_banner_art(
    Assets& assets, std::uint8_t race, bool after_custom_race = false, std::size_t count = sim::kBannerCount);

using BannersTaken = std::array<bool, sim::kMostPlayers>;
// `taken`: the colours of the other humans at one computer; their places stay empty.
void draw_banner_select(Surface& surface, const BannerArt& art, const BannersTaken& taken = {},
                        const FrameSides* sides = nullptr);

// Picks one of the free banner colours.
class BannerScreen final : public Screen {
public:
    // Called with the chosen banner colour 0..7, or 0..12.
    using Choose = std::function<Transition(std::uint8_t colour)>;
    BannerScreen(std::shared_ptr<const BannerArt> art, Choose choose);
    // As RaceSelectScreen::set_seat.
    void set_seat(const BannersTaken& taken, std::function<Transition()> cancel) {
        taken_ = taken;
        cancel_ = std::move(cancel);
    }
    [[nodiscard]] std::string_view name() const noexcept override { return "banner-select"; }
    [[nodiscard]] ClickSound click_sound(render::Point at) const override;
    [[nodiscard]] ScreenHelp help() const override { return help::whole_screen(help::kBannerChoice); }
    Transition handle(const InputEvent& event) override;
    void press_lost() override { held_ = false; }
    [[nodiscard]] KeyUse original_key_use(const InputEvent& key) const override {
        return key.key == Key::enter ? KeyUse::click : KeyUse::own;
    }
    // The banners that are free.
    [[nodiscard]] MarkFields mark_fields() const override;
    void draw(Surface& surface) override;
    void guide_place(const GuideAsk& ask, GuideAnswer& answer) const override;
    [[nodiscard]] const FrameSides* sides() const noexcept override { return &sides_; }
    [[nodiscard]] render::Size largest_canvas() const noexcept override { return kPipeFrameCanvas; }

private:
    [[nodiscard]] std::optional<std::size_t> banner_at(render::Point p) const;
    std::shared_ptr<const BannerArt> art_;
    Choose choose_;
    BannersTaken taken_{};
    std::function<Transition()> cancel_{};
    bool held_ = false;  // the left mouse button went down on this screen
    FrameSides sides_;
};

// ---- custom race -----------------------------------------------------------------------------------------------

// The custom race screen (docs/re/new-game.md "Custom race"): the race selection with the custom button shows the
// pictures first (no description, "select race picture"), a click opens this screen with the picks of the picture's
// race.
inline constexpr std::array<std::int32_t, 3> kCustomBoxX{60, 234, 422};        // the option boxes' columns
inline constexpr std::array<std::int32_t, 3> kCustomCostRight{205, 393, 594};  // right edge of the cost numbers
inline constexpr std::int32_t kCustomFirstBoxY = 72;
inline constexpr std::int32_t kCustomGroupPitch = 75;   // rows of stat groups
inline constexpr std::int32_t kCustomOptionPitch = 13;  // options of a group
inline constexpr std::int32_t kCustomAbilityPitch = 16;
inline constexpr std::int32_t kCustomHeadingY = 50;
inline constexpr render::Point kCustomNameBarAt{131, 0};
inline constexpr render::Point kCustomNameAt{258, 15};
inline constexpr render::Rect kCustomNameField{248, 15, 151, 15};
inline constexpr render::Point kCustomClearAt{76, 448};
inline constexpr render::Point kCustomAcceptAt{506, 448};

// The three kinds of race picks.
enum class CustomOptionKind : std::uint8_t { stat, government, ability };
// One pick of the race sheet and its place.
struct CustomOption {
    CustomOptionKind kind = CustomOptionKind::stat;
    std::size_t group = 0;   // stat group, 0 for the others
    std::size_t index = 0;   // option in the group (stat 0..2, government 0..3, ability 0..21)
    std::size_t column = 0;  // 0..2
    render::Point box{};     // top-left of the option box
};
// The 49 options in screen order: 9 stat groups x 3, 4 governments, 22 abilities.
[[nodiscard]] const std::array<CustomOption, 9 * 3 + 4 + 22>& custom_options();

// Pictures, names and rules of the custom race sheet.
struct CustomRaceArt {
    formats::Vga6Palette base_palette{};  // FONTS.LBX palette 9
    std::shared_ptr<const formats::PaletteEntry> pointer_images{};
    std::optional<formats::PalettePart> background_palette{};  // RACEOPT.LBX 4: colours 0..159
    std::optional<formats::PalettePart> portrait_palette{};    // left from the picture choice, under the 160 colours
    std::shared_ptr<const render::Sprite> background{};        // RACEOPT.LBX 4
    std::shared_ptr<const render::Sprite> name_bar{};          // PATCH13.LBX 0
    std::array<std::shared_ptr<const render::Sprite>, 3> boxes{};  // RACEOPT.LBX 1 (available, selected), 5 (disabled)
    std::array<std::shared_ptr<const render::Sprite>, 2> buttons{};          // RACEOPT.LBX 2 clear, 3 accept
    std::array<std::shared_ptr<const render::Sprite>, 2> pressed_buttons{};  // the same entries, frame 1
    std::shared_ptr<const render::FontSet> fonts{};
    std::vector<std::string> names{};  // the pick name list (content::load_pick_names)
    std::string race_name{};           // the picture's race (E string 645 + race)
    sim::RaceRules rules{};
    std::shared_ptr<const WarningBoxArt> warning_box{};  // the refusal box (WARNING.LBX), on the screen's palette
    // The refusal texts (messages 73, 74, 75 of KENTEXT.LBX in the data's language): rock_eater food, penalty limit,
    // accept with picks below 0.
    std::array<std::string, 3> refusals{};
};

// `last_race`: opened with the button of the last custom race, whose portrait is the custom button's.
[[nodiscard]] Expected<std::shared_ptr<const CustomRaceArt>, std::string> load_custom_race_art(
    Assets& assets, const sim::RaceRules& rules, std::uint8_t race, bool after_picture_choice = true,
    bool last_race = false);

inline constexpr std::size_t kCustomNameMaxChars = 14;    // the name field takes at most 14 characters ...
inline constexpr std::int32_t kCustomNameMaxWidth = 152;  // ... whose advances (with the new one) sum to 152 at most

// What the custom race screen shows.
struct CustomRaceState {
    sim::CustomRace race{};  // what the screen shows (while a refusal box is open: the refused click applied)
    std::string name{};
    bool editing_name = false;
    // Remake: cursor and marking, and whether the cursor is lit (the original shows none here).
    TextEdit edit{};
    bool cursor_on = false;
    // The refusal box: empty text = closed. The lights step 0..6 and back, one step per drawn pass.
    std::string warning{};
    std::int32_t warning_frame = 0;
    std::int32_t warning_step = 1;
};

// Whether another character of `name` fits the name field.
[[nodiscard]] bool custom_name_has_room(const CustomRaceArt& art, const std::string& name, char next);

void draw_custom_race(Surface& surface, const CustomRaceArt& art, const CustomRaceState& state,
                      const FrameSides* sides = nullptr);

// The sheet of options that the custom race screen and the one after technology #62 share (picks_again_screen.hpp):
// background, headings, options, the two buttons and the counters. `look` gives the look of an option's text and of its
// box.
struct RaceOptionLook {
    sim::PickLook text = sim::PickLook::available;
    sim::PickLook box = sim::PickLook::available;
};
void draw_race_sheet(Surface& surface, const CustomRaceArt& art,
                     const std::function<RaceOptionLook(const CustomOption&)>& look, int picks, int score,
                     const FrameSides* sides = nullptr);
// The option under `at`: 10 rows from the top of its box, from the box to the cost; the original has gaps between them.
[[nodiscard]] render::Rect custom_option_field(const CustomOption& option);
// The option's line as it lights up under the mark: the field with a little room round it.
[[nodiscard]] render::Rect custom_option_line(const CustomOption& option);
[[nodiscard]] const CustomOption* custom_option_at(render::Point at);

// The custom race: picks by clicking, a name, CLEAR and ACCEPT, refusal boxes.
class CustomRaceScreen final : public Screen {
public:
    // Called with the finished race (31 pick bytes) and its name.
    using Accept = std::function<Transition(const std::array<std::int8_t, sim::kPickBytes>& picks, const std::string&)>;
    // `name`: the race's name at the start, unset = that of the race whose picture it has.
    CustomRaceScreen(std::shared_ptr<const CustomRaceArt> art, const sim::CustomRace& start, Accept accept,
                     const std::optional<std::string>& name = std::nullopt);
    // What Escape does (nothing when unset): back to the race selection.
    void set_cancel(std::function<Transition()> cancel) { cancel_ = std::move(cancel); }
    // Of the program's own refusals (a pick a campaign has closed).
    void set_language(Language language) noexcept { language_ = language; }
    [[nodiscard]] std::string_view name() const noexcept override { return "custom-race"; }
    [[nodiscard]] ClickSound click_sound(render::Point at) const override;
    [[nodiscard]] bool takes_text() const noexcept override { return state_.editing_name; }
    // None while a warning stands over the sheet: the original switches its help off as long as the box is open
    // (0x77991).
    [[nodiscard]] ScreenHelp help() const override {
        return state_.warning.empty() ? help::custom_race() : ScreenHelp{};
    }
    Transition handle(const InputEvent& event) override;
    void press_lost() override { state_.edit.end_drag(); }
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override;
    [[nodiscard]] bool drag_from(render::Point press) const override;  // marking letters
    Transition tick() override;
    [[nodiscard]] KeyUse original_key_use(const InputEvent& key) const override {
        if (!state_.warning.empty()) {
            return one_field_key(key, true);  // no letter closes the refusal, and none reaches the sheet
        }
        return key.key == Key::enter && !state_.editing_name ? KeyUse::click : KeyUse::own;
    }
    [[nodiscard]] ClickSound key_sound(const InputEvent& event) const override;
    // Every line of the sheet, the name, CLEAR and ACCEPT; none while a warning is open.
    [[nodiscard]] MarkFields mark_fields() const override;
    void draw(Surface& surface) override;
    [[nodiscard]] std::function<void(Surface&)> inner_box() const override;
    [[nodiscard]] const FrameSides* sides() const noexcept override { return &sides_; }
    [[nodiscard]] render::Size largest_canvas() const noexcept override { return kPipeFrameCanvas; }
    // The name plate stays on the upper rail, the buttons on the lower one.
    [[nodiscard]] FrameRows frame_rows() const noexcept override { return kNamePlateRows; }
    void other_opens() override { state_.edit.end_drag(); }
    [[nodiscard]] const CustomRaceState& state() const noexcept { return state_; }

private:
    [[nodiscard]] render::Rect name_field() const;  // where the mouse reaches the name
    bool edit_name(const InputEvent& event);        // Remake: true when the event was the name field's
    std::int32_t blink_ = 0;
    Transition accept();
    [[nodiscard]] render::Rect field(std::size_t button) const;  // 0 clear, 1 accept
    void refuse(std::size_t message, const sim::CustomRace& shown);
    void refuse(std::string text, const sim::CustomRace& shown);
    [[nodiscard]] std::string too_much_given_back() const;
    std::shared_ptr<const CustomRaceArt> art_;
    Accept accept_;
    std::function<Transition()> cancel_{};
    CustomRaceState state_{};
    PassClock passes_{PassClock::kHalfTimerPasses};
    sim::CustomRace kept_{};     // the race to return to when the refusal box closes
    std::string name_before_{};  // the name when its typing began; Escape gives it back
    LiveLanguage language_ = Language::english;
    FrameSides sides_;
};

}  // namespace openmoo2::ui
