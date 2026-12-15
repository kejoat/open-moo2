#pragma once
// The first screens of a new game, Classic presentation (issue #135, docs/re/new-game.md): the main menu, the new game
// options screen and the race selection. Positions and picture numbers are verified against DOSBox captures of the
// original. Not drawn: the title animation (the menu shows its last frame), the credits that roll when the menu is
// idle, the animated difficulty picture, the race description lines (they need the race pick text composer).
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/sim/new_game.hpp"
#include "openmoo2/sim/race_rules.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::ui {

// ---- main menu -------------------------------------------------------------------------------------------------

inline constexpr std::size_t kMenuButtons = 6;  // continue, load game, new game, multi player, hall of fame, quit game
enum class MenuButton : std::uint8_t { continue_game, load_game, new_game, multi_player, hall_of_fame, quit_game };
inline constexpr std::int32_t kMenuButtonX = 415;
inline constexpr std::array<std::int32_t, kMenuButtons> kMenuButtonY{172, 195, 217, 240, 262, 285};
inline constexpr std::size_t kMenuTitleFrames = 50;  // MAINMENU.LBX entry 0: frame 0 plus 49 delta frames

struct MainMenuArt {
    formats::Vga6Palette base_palette{};  // FONTS.LBX palette 5
    std::shared_ptr<const formats::PaletteEntry> pointer_images{};
    std::optional<formats::PalettePart> palette_part{};                           // MAINMENU.LBX 1: all 256 colours
    std::shared_ptr<const render::Sprite> backdrop{};                             // MAINMENU.LBX 1
    std::array<std::shared_ptr<const render::Sprite>, kMenuTitleFrames> title{};  // MAINMENU.LBX 0, frames 0..49
    // Per button: normal (entry 3 + 3 b), highlighted (+1), disabled (+2).
    std::array<std::array<std::shared_ptr<const render::Sprite>, 3>, kMenuButtons> buttons{};
    std::shared_ptr<const render::FontSet> fonts{};
};

[[nodiscard]] Expected<std::shared_ptr<const MainMenuArt>, std::string> load_main_menu_art(Assets& assets);

struct MainMenuState {
    std::optional<MenuButton> hover{};
    std::array<bool, kMenuButtons> enabled{false, false, true, true, true, true};  // see docs/re/new-game.md
};

void draw_main_menu(Surface& surface, const MainMenuArt& art, const MainMenuState& state);

class MainMenuScreen final : public Screen {
public:
    using Action = std::function<Transition(MenuButton)>;
    MainMenuScreen(std::shared_ptr<const MainMenuArt> art, Action action);
    [[nodiscard]] std::string_view name() const noexcept override { return "main-menu"; }
    Transition handle(const InputEvent& event) override;
    void draw(Surface& surface) override;
    [[nodiscard]] const MainMenuState& state() const noexcept { return state_; }

private:
    [[nodiscard]] std::optional<MenuButton> button_at(render::Point p) const;
    std::shared_ptr<const MainMenuArt> art_;
    Action action_;
    MainMenuState state_{};
    std::optional<MenuButton> pressed_{};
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
    [[nodiscard]] std::string value_text(const sim::NewGameSettings& settings, sim::OptionKind kind) const;
};

struct NewGameOptionsArt {
    formats::Vga6Palette base_palette{};  // FONTS.LBX palette 9
    std::shared_ptr<const formats::PaletteEntry> pointer_images{};
    std::optional<formats::PalettePart> frame_palette{};  // RACEOPT.LBX 0: colours 0..127
    std::shared_ptr<const render::Sprite> frame{};        // RACEOPT.LBX 0
    std::shared_ptr<const render::Sprite> backdrop{};     // NEWGAME.LBX 28
    // NEWGAME.LBX 1..3 (age), 4..8 (difficulty), 9..12 (size), 13..19 (players), 20..22 (tech level)
    std::array<std::shared_ptr<const render::Sprite>, 22> pictures{};
    std::array<std::optional<formats::PalettePart>, 3> age_palettes{};  // the ages' pictures carry colours 128..255
    std::array<std::array<std::shared_ptr<const render::Sprite>, 2>, 3> switches{};  // NEWGAME.LBX 23..25, off / on
    std::array<std::array<std::shared_ptr<const render::Sprite>, 2>, 2>
        buttons{};  // NEWGAME.LBX 26 cancel, 27 accept: normal / pressed
    std::shared_ptr<const render::FontSet> fonts{};
    OptionTexts texts{};
};

[[nodiscard]] Expected<std::shared_ptr<const NewGameOptionsArt>, std::string> load_new_game_options_art(Assets& assets);

struct NewGameOptionsState {
    sim::NewGameSettings settings{};
    std::optional<std::size_t> pressed_button{};  // 0 cancel, 1 accept while the left button is held on it
};

void draw_new_game_options(Surface& surface, const NewGameOptionsArt& art, const NewGameOptionsState& state);

class NewGameOptionsScreen final : public Screen {
public:
    using Accept = std::function<Transition(const sim::NewGameSettings&)>;
    NewGameOptionsScreen(std::shared_ptr<const NewGameOptionsArt> art, Accept accept);
    [[nodiscard]] std::string_view name() const noexcept override { return "new-game-options"; }
    Transition handle(const InputEvent& event) override;
    void draw(Surface& surface) override;
    [[nodiscard]] const NewGameOptionsState& state() const noexcept { return state_; }

private:
    [[nodiscard]] std::optional<std::size_t> button_at(render::Point p) const;
    std::shared_ptr<const NewGameOptionsArt> art_;
    Accept accept_;
    NewGameOptionsState state_{};
};

// ---- race selection --------------------------------------------------------------------------------------------

inline constexpr std::size_t kRaceButtons = 14;  // 13 premade races, then custom
inline constexpr std::int32_t kRaceButtonLeftX = 351;
inline constexpr std::int32_t kRaceButtonRightX = 477;
inline constexpr std::int32_t kRaceButtonTop = 90;
inline constexpr std::int32_t kRaceButtonPitch = 48;
inline constexpr std::int32_t kRaceButtonWidth = 123;
inline constexpr std::int32_t kRaceButtonHeight = 45;
inline constexpr std::size_t kDefaultRaceHighlight = 6;      // hypothesis: the first highlight of a fresh game
inline constexpr render::Point kRaceDescriptionAt{50, 391};  // first line of the description under the portrait
inline constexpr std::int32_t kRaceDescriptionWidth = 295;   // wrap width: the data allows 292..297

[[nodiscard]] render::Point race_button_origin(std::size_t button) noexcept;

struct RaceSelectArt {
    formats::Vga6Palette base_palette{};  // FONTS.LBX palette 9
    std::shared_ptr<const formats::PaletteEntry> pointer_images{};
    std::optional<formats::PalettePart> frame_palette{};  // RACEOPT.LBX 0
    std::shared_ptr<const render::Sprite> frame{};
    std::shared_ptr<const render::Sprite> title{};                                // RACESEL.LBX 33
    std::shared_ptr<const render::Sprite> portrait_frame{};                       // RACESEL.LBX 0
    std::array<std::shared_ptr<const render::Sprite>, kRaceButtons> portraits{};  // RACESEL.LBX 15 + n
    std::array<std::optional<formats::PalettePart>, kRaceButtons> portrait_palettes{};
    std::array<std::array<std::shared_ptr<const render::Sprite>, 2>, kRaceButtons> buttons{};  // RACESEL.LBX 1 + n
    std::shared_ptr<const render::FontSet> fonts{};
    // The wrapped description lines of each premade race (the custom button has none).
    std::array<std::vector<std::string>, kRaceButtons> descriptions{};
};

// `rules` gives the amounts the description prints; the texts come from the data's own tables.
[[nodiscard]] Expected<std::shared_ptr<const RaceSelectArt>, std::string> load_race_select_art(
    Assets& assets, const sim::RaceRules& rules);

// Greedy word wrap at spaces: a line is as wide as fits `width` pixels (font `font` of `fonts`, advance sum).
[[nodiscard]] std::vector<std::string> wrap_text(const render::FontSet& fonts, std::size_t font, std::string_view text,
                                                 std::int32_t width);

struct RaceSelectState {
    std::size_t highlight = kDefaultRaceHighlight;  // the button last under the pointer
};

void draw_race_select(Surface& surface, const RaceSelectArt& art, const RaceSelectState& state);

class RaceSelectScreen final : public Screen {
public:
    // Called with the premade race number 0..12; the custom button gives 13 (no custom race screen yet).
    using Choose = std::function<Transition(std::uint8_t race)>;
    RaceSelectScreen(std::shared_ptr<const RaceSelectArt> art, Choose choose);
    [[nodiscard]] std::string_view name() const noexcept override { return "race-select"; }
    Transition handle(const InputEvent& event) override;
    void draw(Surface& surface) override;
    [[nodiscard]] const RaceSelectState& state() const noexcept { return state_; }

private:
    [[nodiscard]] std::optional<std::size_t> button_at(render::Point p) const;
    std::shared_ptr<const RaceSelectArt> art_;
    Choose choose_;
    RaceSelectState state_{};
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
inline constexpr std::int32_t kRulerCursorBlinkTicks = 30;  // hypothesis: half a second on, half a second off

struct RulerNameArt {
    formats::Vga6Palette base_palette{};  // FONTS.LBX palette 9
    std::shared_ptr<const formats::PaletteEntry> pointer_images{};
    std::optional<formats::PalettePart> frame_palette{};     // RACEOPT.LBX 0: colours 0..127
    std::optional<formats::PalettePart> portrait_palette{};  // RACESEL.LBX 15 + race: colours 128..255 stay loaded
    std::optional<formats::PalettePart> dialog_palette{};    // INBOX.LBX 0: the 32 colours the dialog is drawn with
    std::shared_ptr<const render::Sprite> frame{};           // RACEOPT.LBX 0
    std::shared_ptr<const render::Sprite> dialog{};          // INBOX.LBX 0, frame 0
    std::shared_ptr<const render::Sprite> accept{};          // INBOX.LBX 1, frame 0
    std::shared_ptr<const render::FontSet> fonts{};
    std::string title{};  // message 26 of KENTEXT1.LBX in the data's language
};

[[nodiscard]] Expected<std::shared_ptr<const RulerNameArt>, std::string> load_ruler_name_art(Assets& assets,
                                                                                             std::uint8_t race);

struct RulerNameState {
    std::string name{};
    bool cursor_on = false;
};

void draw_ruler_name(Surface& surface, const RulerNameArt& art, const RulerNameState& state);

// Whether `name` may take one more character: its text width (font 3) is below kRulerNameWidthLimit.
[[nodiscard]] bool ruler_name_has_room(const RulerNameArt& art, const std::string& name);

class RulerNameScreen final : public Screen {
public:
    // Called with the finished name (the empty name is allowed, as in the original).
    using Accept = std::function<Transition(const std::string& name)>;
    RulerNameScreen(std::shared_ptr<const RulerNameArt> art, std::string default_name, Accept accept);
    [[nodiscard]] std::string_view name() const noexcept override { return "ruler-name"; }
    Transition handle(const InputEvent& event) override;
    Transition tick() override;
    void draw(Surface& surface) override;
    [[nodiscard]] const RulerNameState& state() const noexcept { return state_; }

private:
    [[nodiscard]] bool on_accept(render::Point p) const;
    std::shared_ptr<const RulerNameArt> art_;
    Accept accept_;
    RulerNameState state_{};
    bool pressed_ = false;
    std::int32_t ticks_ = 0;
};

// ---- banner colour ---------------------------------------------------------------------------------------------

inline constexpr render::Point kBannerPanelAt{55, 67};
// Top-left corner of the eight banners (two rows of four; the pictures differ by a pixel in size).
inline constexpr std::array<render::Point, sim::kBannerCount> kBannerAt{
    {{96, 145}, {220, 145}, {344, 145}, {467, 145}, {96, 281}, {220, 281}, {344, 281}, {467, 281}}};
inline constexpr std::size_t kBannerFirstEntry = 34;  // RACESEL.LBX: 8 * race + colour

struct BannerArt {
    formats::Vga6Palette base_palette{};  // FONTS.LBX palette 9
    std::shared_ptr<const formats::PaletteEntry> pointer_images{};
    std::optional<formats::PalettePart> frame_palette{};  // RACEOPT.LBX 0
    std::optional<formats::PalettePart> panel_palette{};  // RACESEL.LBX 32: colours 128..255
    std::shared_ptr<const render::Sprite> frame{};
    std::shared_ptr<const render::Sprite> panel{};                                   // RACESEL.LBX 32
    std::array<std::shared_ptr<const render::Sprite>, sim::kBannerCount> banners{};  // the race's emblem in 8 colours
};

[[nodiscard]] Expected<std::shared_ptr<const BannerArt>, std::string> load_banner_art(Assets& assets,
                                                                                      std::uint8_t race);

void draw_banner_select(Surface& surface, const BannerArt& art);

class BannerScreen final : public Screen {
public:
    // Called with the chosen banner colour 0..7.
    using Choose = std::function<Transition(std::uint8_t colour)>;
    BannerScreen(std::shared_ptr<const BannerArt> art, Choose choose);
    [[nodiscard]] std::string_view name() const noexcept override { return "banner-select"; }
    Transition handle(const InputEvent& event) override;
    void draw(Surface& surface) override;

private:
    [[nodiscard]] std::optional<std::size_t> banner_at(render::Point p) const;
    std::shared_ptr<const BannerArt> art_;
    Choose choose_;
    std::optional<std::size_t> pressed_{};
};

}  // namespace openmoo2::ui
