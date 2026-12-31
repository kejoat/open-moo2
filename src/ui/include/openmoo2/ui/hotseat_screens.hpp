// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The screens of a game of several people at one computer (docs/re/hotseat.md, issue #291): the multi-player set-up
// behind the main menu's button, the box that collects the human players, and the choice of the next player, which
// stands between two turns and hides the game of the player before.
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/palette.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/frame_sides.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::ui {

// The full-screen console picture, the palette and the fonts every one of these screens stands on (MULTIGM.LBX 0,
// FONTS.LBX palette 11).
struct MultiplayerArt {
    formats::Vga6Palette palette{};
    std::shared_ptr<const formats::PaletteEntry> pointer_images{};
    std::shared_ptr<const render::FontSet> fonts{};
    std::shared_ptr<const render::Sprite> console{};
};

// ---- multi-player set-up ---------------------------------------------------------------------------------------

// The ways to play together and the buttons of the set-up screen.
enum class MultiplayerMode : std::uint8_t { network, modem, null_modem, hotseat };
enum class MultiplayerButton : std::uint8_t { start, load, join, comm, cancel, service };
inline constexpr std::size_t kMultiplayerModes = 4;
inline constexpr std::size_t kMultiplayerButtons = 6;

// Pictures of the multi-player set-up screen.
struct MultiplayerSetupArt {
    MultiplayerArt base{};
    std::shared_ptr<const render::Sprite> panel{};                                                    // entry 1
    std::array<std::array<std::shared_ptr<const render::Sprite>, 2>, kMultiplayerModes> modes{};      // 2..5
    std::array<std::array<std::shared_ptr<const render::Sprite>, 3>, kMultiplayerButtons> buttons{};  // 7..10, 6, 256
};
[[nodiscard]] Expected<std::shared_ptr<const MultiplayerSetupArt>, std::string> load_multiplayer_setup_art(
    Assets& assets);

// A button that has no use with the mode is dark: joining at one computer, the line settings without a line.
[[nodiscard]] bool multiplayer_button_enabled(MultiplayerMode mode, MultiplayerButton button) noexcept;

// Chooses how several people play together.
class MultiplayerSetupScreen final : public Screen {
public:
    using Action = std::function<Transition(MultiplayerMode, MultiplayerButton)>;
    MultiplayerSetupScreen(std::shared_ptr<const MultiplayerSetupArt> art, MultiplayerMode mode, Action action);
    [[nodiscard]] std::string_view name() const noexcept override { return "multiplayer-setup"; }
    Transition handle(const InputEvent& event) override;
    void press_lost() override { pressed_.reset(); }
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override;
    // The kinds of game and the buttons that can be pressed for the chosen one.
    [[nodiscard]] MarkFields mark_fields() const override;
    void draw(Surface& surface) override;
    [[nodiscard]] const FrameSides* sides() const noexcept override { return &sides_; }
    [[nodiscard]] render::Size largest_canvas() const noexcept override { return kPipeFrameCanvas; }
    [[nodiscard]] MultiplayerMode mode() const noexcept { return mode_; }

private:
    Transition press(MultiplayerButton button);
    [[nodiscard]] std::optional<std::size_t> button_at(render::Point p) const;
    std::shared_ptr<const MultiplayerSetupArt> art_;
    MultiplayerMode mode_;
    Action action_;
    std::optional<std::size_t> pressed_{};
    FrameSides sides_;
};

// ---- the saves of games for several (Classic) --------------------------------------------------------------------

inline constexpr std::size_t kMultiplayerSaveRows = 10;

// One row: the texts are ready to draw, in the codes of the game's fonts.
struct MultiplayerSaveRow {
    bool loadable = false;  // a game for several; any other row is dark
    std::uint8_t icon = 0;  // 0 one player or empty, 1 at one computer, 2 network or modem
    std::string name{};
    std::string stardate{};
    std::string date{};
};

// Its pictures.
struct MultiplayerLoadArt {
    MultiplayerArt base{};
    std::shared_ptr<const render::Sprite> panel{};                 // entry 255
    std::shared_ptr<const render::Sprite> cancel_held{};           // entry 257, frame 1
    std::shared_ptr<const render::Sprite> cancel{};                // its frame 0: the field
    std::array<std::shared_ptr<const render::Sprite>, 3> icons{};  // entries 258..260
};
[[nodiscard]] Expected<std::shared_ptr<const MultiplayerLoadArt>, std::string> load_multiplayer_load_art(
    Assets& assets);

// Its colours: the console's palette with sixteen greens of its own.
[[nodiscard]] formats::Vga6Palette multiplayer_load_palette(const MultiplayerArt& art);

// The list behind LOAD in the multi-player set-up (docs/re/hotseat.md): one click on a row chooses it.
class MultiplayerLoadScreen final : public Screen {
public:
    using Rows = std::array<MultiplayerSaveRow, kMultiplayerSaveRows>;
    using Choose = std::function<Transition(std::size_t row)>;  // also for a dark row
    using Cancel = std::function<Transition()>;
    MultiplayerLoadScreen(std::shared_ptr<const MultiplayerLoadArt> art, Rows rows, Choose choose, Cancel cancel);
    [[nodiscard]] std::string_view name() const noexcept override { return "multiplayer-load"; }
    Transition handle(const InputEvent& event) override;
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override;  // a row loads when the button is let go on it
    void press_lost() override { pressed_ = false; }
    Transition tick() override;
    void draw(Surface& surface) override;
    [[nodiscard]] const FrameSides* sides() const noexcept override { return &sides_; }
    [[nodiscard]] render::Size largest_canvas() const noexcept override { return kPipeFrameCanvas; }

private:
    [[nodiscard]] render::Point corner() const noexcept;
    [[nodiscard]] std::optional<std::size_t> row_at(render::Point p) const;
    [[nodiscard]] bool on_cancel(render::Point p) const;
    std::shared_ptr<const MultiplayerLoadArt> art_;
    Rows rows_;
    Choose choose_;
    Cancel cancel_;
    std::optional<std::size_t> hover_{};
    bool pressed_ = false;
    int pulse_ = 0;
    int direction_ = 1;
    int ticks_ = 0;
    FrameSides sides_;
};

// ---- the human players of a new game ---------------------------------------------------------------------------

// Buttons of the human players' box.
enum class HotseatButton : std::uint8_t { add_human, begin, cancel };

// Its pictures.
struct HotseatSetupArt {
    MultiplayerArt base{};
    std::shared_ptr<const render::Sprite> panel{};                                  // entry 11
    std::array<std::array<std::shared_ptr<const render::Sprite>, 2>, 3> buttons{};  // 12..14: up, pressed
};
[[nodiscard]] Expected<std::shared_ptr<const HotseatSetupArt>, std::string> load_hotseat_setup_art(Assets& assets);

// Collects the human players of a new game.
class HotseatSetupScreen final : public Screen {
public:
    using Action = std::function<Transition(HotseatButton)>;
    // `random` (#705): a "?" stands for the computer players instead of their numbers.
    HotseatSetupScreen(std::shared_ptr<const HotseatSetupArt> art, int humans, int players, Action action,
                       bool random = false);
    [[nodiscard]] std::string_view name() const noexcept override { return "hotseat-setup"; }
    Transition handle(const InputEvent& event) override;
    void press_lost() override { pressed_.reset(); }
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override;
    // Its three buttons.
    [[nodiscard]] MarkFields mark_fields() const override;
    void draw(Surface& surface) override;
    [[nodiscard]] const FrameSides* sides() const noexcept override { return &sides_; }
    [[nodiscard]] render::Size largest_canvas() const noexcept override { return kPipeFrameCanvas; }

private:
    [[nodiscard]] std::optional<std::size_t> button_at(render::Point p) const;
    std::shared_ptr<const HotseatSetupArt> art_;
    int humans_;
    int players_;
    bool random_;
    Action action_;
    std::optional<std::size_t> pressed_{};
    FrameSides sides_;
};

// ---- the next player -------------------------------------------------------------------------------------------

// One human who is still in the game.
struct SeatRow {
    std::uint16_t empire = 0;
    std::uint8_t race = 0;
    std::uint8_t banner = 0;
    bool done = false;   // his turn is over: no banner, a darker line, no click
    std::string text{};  // ruler, race and score, as the data's text builds it
};

// Pictures of the next-player box.
struct NextPlayerArt {
    MultiplayerArt base{};
    std::shared_ptr<const render::Sprite> top{};     // entry 19, the part with the title and the first row
    std::shared_ptr<const render::Sprite> row{};     // entry 20, one for every further row
    std::shared_ptr<const render::Sprite> bottom{};  // entry 21
    std::vector<std::shared_ptr<const render::Sprite>> banners{};  // per row
};
[[nodiscard]] Expected<std::shared_ptr<const NextPlayerArt>, std::string> load_next_player_art(
    Assets& assets, const std::vector<SeatRow>& rows);

// What the console says while somebody waits for people at other computers (network play). The texts are in the codes
// of the game's fonts.
struct OthersView {
    struct Row {
        std::uint8_t banner = 0;
        std::string name{};
        std::string state{};
        bool strong = false;  // the one the others wait for
        friend bool operator==(const Row&, const Row&) = default;
    };
    std::string title{};
    std::string line{};
    std::vector<Row> rows{};
    friend bool operator==(const OthersView&, const OthersView&) = default;
};

// A button below that list, for the computer that decides; its word in UTF-8.
struct ConsoleButton {
    std::string word{};
    bool enabled = true;
    friend bool operator==(const ConsoleButton&, const ConsoleButton&) = default;
};
inline constexpr std::size_t kConsoleButtons = 4;  // as many have room

// So many ticks the call to the next human takes no input: what comes then was meant for the screen before it. Every
// press in that time starts them again.
inline constexpr int kCallDeafTicks = 45;  // three quarters of a second
// Remake: the console without anything of the game, with a line for the human who has to come to the computer (a
// question of a battle while the turn runs); a click, Enter, Space or Escape closes it, after a moment in which it
// takes none. Without a line it only hides the map.
class HandOverScreen final : public Screen {
public:
    // `follow`: what closing it leads to; unset = the screen below.
    HandOverScreen(MultiplayerArt art, std::string ruler, std::uint8_t banner, std::string line,
                   std::function<Transition()> follow = {})
        : art_(std::move(art)),
          follow_(std::move(follow)),
          ruler_(std::move(ruler)),
          line_(std::move(line)),
          banner_(banner),
          sides_(pipe_frame_sides(art_.console)) {}
    [[nodiscard]] std::string_view name() const noexcept override { return "hand-over"; }
    // Its moment without input is for the people, not a picture that moves.
    [[nodiscard]] bool scales_with_animation_speed() const noexcept override { return false; }
    Transition handle(const InputEvent& event) override;
    void press_lost() override {
        pressed_ = false;
        held_.reset();
    }
    Transition tick() override;
    [[nodiscard]] Covered goes_on_covered() override { return {.next = watch_ ? watch_() : Transition::stay()}; }
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override;
    [[nodiscard]] MarkFields mark_fields() const override;  // its buttons, when it has some
    void draw(Surface& surface) override;
    [[nodiscard]] const FrameSides* sides() const noexcept override { return &sides_; }
    [[nodiscard]] render::Size largest_canvas() const noexcept override { return kPipeFrameCanvas; }

    [[nodiscard]] const std::string& line() const noexcept { return line_; }
    [[nodiscard]] const std::string& ruler() const noexcept { return ruler_; }
    // Network play: asked in every tick what comes, because it depends on people at other computers. A click then does
    // not close the console.
    void watch(std::function<Transition()> watch) { watch_ = std::move(watch); }
    [[nodiscard]] bool waits_for_others() const override { return watch_ != nullptr; }
    // What the program has to say meanwhile, in the codes of the fonts, "" = nothing; it stands below the name.
    void notice(std::function<std::string()> notice) { notice_ = std::move(notice); }
    [[nodiscard]] std::string noticed() const { return notice_ ? notice_() : std::string{}; }
    // What the others do; asked in every tick and drawn while nobody is called.
    void tell(std::function<OthersView()> others) {
        tell_ = std::move(others);
        others_ = tell_();
    }
    [[nodiscard]] const OthersView& others() const noexcept { return others_; }
    // Buttons under that list, asked for in every tick; `press` hears which one it was. Without `face` nobody sees or
    // presses them.
    void offer(std::shared_ptr<const ButtonArt> face, std::function<std::vector<ConsoleButton>()> buttons,
               std::function<Transition(std::size_t)> press) {
        face_ = std::move(face);
        ask_buttons_ = std::move(buttons);
        press_ = std::move(press);
        buttons_ = ask_buttons_();
    }
    [[nodiscard]] const std::vector<ConsoleButton>& buttons() const noexcept { return buttons_; }
    [[nodiscard]] static render::Rect button_rect(std::size_t button) noexcept;

private:
    void draw_others(Surface& surface) const;
    void draw_buttons(Surface& surface) const;
    [[nodiscard]] std::optional<std::size_t> button_at(render::Point p) const;
    MultiplayerArt art_;
    std::shared_ptr<const ButtonArt> face_{};
    std::function<std::vector<ConsoleButton>()> ask_buttons_{};
    std::function<Transition(std::size_t)> press_{};
    std::vector<ConsoleButton> buttons_{};
    std::optional<std::size_t> held_{};  // the button pressed now ...
    bool inside_ = false;                // ... and whether the pointer is still on it
    std::function<Transition()> follow_;
    std::function<Transition()> watch_{};
    std::function<std::string()> notice_{};
    std::function<OthersView()> tell_{};
    OthersView others_{};
    std::string ruler_;
    std::string line_;
    std::uint8_t banner_;
    bool pressed_ = false;       // the left button went down on this screen
    int deaf_ = kCallDeafTicks;  // ticks until it takes input
    FrameSides sides_;
};
[[nodiscard]] Expected<MultiplayerArt, std::string> load_multiplayer_art(
    Assets& assets, std::uint8_t banner = 0);  // the colour number of the player whose name stands there
// The same for the call to the computer, which hides a game and so must always come: what is missing is left out
// (black instead of the console).
[[nodiscard]] MultiplayerArt load_hand_over_art(Assets& assets, std::uint8_t banner = 0);

// The box between two turns where the next human clicks their own line.
class NextPlayerScreen final : public Screen {
public:
    using Choose = std::function<Transition(std::uint16_t empire)>;
    NextPlayerScreen(std::shared_ptr<const NextPlayerArt> art, std::vector<SeatRow> rows, Choose choose);
    [[nodiscard]] std::string_view name() const noexcept override { return "next-player"; }
    Transition handle(const InputEvent& event) override;
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override;  // the open lines and their banners
    void press_lost() override { pressed_.reset(); }
    Transition tick() override;
    void draw(Surface& surface) override;
    [[nodiscard]] const FrameSides* sides() const noexcept override { return &sides_; }
    [[nodiscard]] render::Size largest_canvas() const noexcept override { return kPipeFrameCanvas; }
    // The box has a row for every human (lower ones above ten) and stands in the middle of all rows.
    [[nodiscard]] FrameRows frame_rows() const noexcept override { return {.all = true}; }
    [[nodiscard]] const std::vector<SeatRow>& rows() const noexcept { return rows_; }
    // The pulse of the line under the pointer: its colours move by -2 .. 2 (tests set the step).
    void set_pulse(int offset) noexcept { pulse_ = offset; }
    void set_hover(std::optional<std::size_t> row) noexcept { hover_ = row; }
    // As HandOverScreen. But it stands only where somebody here still has to play, for whom the others wait anyway: so
    // it does not count as waiting for others, and boxes open over it.
    void watch(std::function<Transition()> watch) { watch_ = std::move(watch); }
    [[nodiscard]] Covered goes_on_covered() override { return {.next = watch_ ? watch_() : Transition::stay()}; }
    // One place for every human whose turn is open.
    [[nodiscard]] MarkFields mark_fields() const override;

private:
    [[nodiscard]] std::optional<std::size_t> row_at(render::Point p) const;
    [[nodiscard]] render::Rect line_of(std::size_t row) const noexcept;  // the field of a line beside its banner
    [[nodiscard]] std::int32_t top() const noexcept;
    [[nodiscard]] std::int32_t pitch() const noexcept;
    std::shared_ptr<const NextPlayerArt> art_;
    std::vector<SeatRow> rows_;
    Choose choose_;
    std::function<Transition()> watch_{};
    std::optional<std::size_t> hover_{};
    std::optional<std::size_t> pressed_{};
    int pulse_ = 0;
    int direction_ = 1;
    int ticks_ = 0;
    FrameSides sides_;
};

}  // namespace openmoo2::ui
