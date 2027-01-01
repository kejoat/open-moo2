// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The tactical combat screen (issues #185, #187, docs/re/tactical-combat-screen.md): the three parallax layers of the
// space background, the planet, the ships with their facing and engine animation, the ring round the selected ship,
// the pointer's cell box and the bottom panel (frame, buttons, the scan-line fills). The texts of the panel (ship name,
// weapon list, systems list), the portrait and the radar come from ui/tactical_panel.hpp.
//
// With a whole battle state (TacticalRun) the screen plays the battle: the sim's port (sim/tactical.hpp) plays the
// computer's ships, and for a ship of the human player the screen turns clicks and keys into the sim's orders
// (sim::TacticalOrder); it never changes the state itself. AUTO hands the player's side to the computer until AUTO is
// pressed again. What happens is shown as animations (ui/tactical_anim.hpp) before the next ship acts.
//
// The battle comes from a "set-up" (TacticalSetup): the original's combat records as far as the screen reads them. A
// text file describes one (parse_tactical_setup; format in the RE doc); later the campaign layer will fill it from a
// save and the combat set-up code.
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "openmoo2/audio/game_audio.hpp"
#include "openmoo2/core/comfort_features.hpp"
#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/sim/tactical.hpp"
#include "openmoo2/sim/tactical_events.hpp"
#include "openmoo2/sim/tactical_moves.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/battle_light.hpp"
#include "openmoo2/ui/battle_tiles.hpp"
#include "openmoo2/ui/box_zoom.hpp"
#include "openmoo2/ui/live_language.hpp"
#include "openmoo2/ui/screen.hpp"
#include "openmoo2/ui/tactical_effects.hpp"
#include "openmoo2/ui/tactical_options.hpp"
#include "openmoo2/ui/tactical_panel.hpp"

namespace openmoo2::ui {

struct BattleTileHit;

// The map is a grid of 20 x 20 pixel cells; the screen shows 32 x 18 of them above the 129 pixel panel, a larger canvas
// more columns and rows (ui/wide_tactical.hpp).
inline constexpr std::int32_t kTacticalCell = 20;
inline constexpr std::int32_t kTacticalViewCells = 32;
inline constexpr std::int32_t kTacticalViewRows = 18;
inline constexpr std::int32_t kTacticalMaxViewX = 49;  // the view's top-left cell never passes these
inline constexpr std::int32_t kTacticalMaxViewY = 50;
inline constexpr render::ClipRect kTacticalMapClip{0, 0, 639, 350};
inline constexpr render::Point kTacticalPanelAt{0, 351};
// Rows of the map above the panel on a canvas of `canvas_height` rows.
[[nodiscard]] constexpr std::int32_t tactical_map_height(std::int32_t canvas_height) noexcept {
    return kTacticalPanelAt.y + canvas_height - kScreenSize.h;
}
// The clip of the map on a canvas of any size.
[[nodiscard]] inline render::ClipRect tactical_map_clip(const Surface& surface) noexcept {
    return {0, 0, surface.width() - 1, tactical_map_height(surface.height()) - 1};
}
// How many rows of the battlefield show behind the panel's outer edge in each column (draw_behind_panel_edge).
using PanelEdge = std::vector<std::uint8_t>;
inline constexpr std::int32_t kTacticalLayerCount = 3;

// One combat record as the screen reads it (the original's 0x139-byte record, slot 0 = the planet / colony slot).
inline constexpr std::int32_t kMonsterColour = 8;

// A ship or the planet slot as the screen draws it.
struct TacticalShip {
    std::int32_t slot = 0;
    std::int32_t owner = 0;  // side; the human viewer's side is TacticalSetup::viewer
    // Picture number (sim::colour_picture) of the builder's colour: the ship picture block (CMBTSHP.LBX, 45 entries
    // each for 0..7, ship_block() for the new colours); kMonsterColour: the picture number is an entry of MONSTER.LBX.
    std::int32_t colour = 0;
    std::int32_t x = 0;  // grid cell
    std::int32_t y = 0;
    std::int32_t facing = 0;   // 0..16 in steps of 22.5 degrees, 0 = to the right
    std::int32_t hull = 0;     // hull class 0..5 (slot 0: 3)
    std::int32_t picture = 0;  // design picture number inside the colour block
    bool removed = false;      // destroyed or retreated: not drawn
    bool still = false;        // its turn is over: engines off (not part of the set-up text)
    bool charged = false;      // it has stored energy that glows round it (not part of the set-up text either)
    bool monster = false;      // built by one of the monsters' sides: all four pictures of its movement, 0 to 3
    // What special devices do to it (none of it is part of the set-up text).
    enum class Cloak : std::uint8_t { none, half, hidden };
    enum class Hold : std::uint8_t { none, field, web, hole, closing_hole };
    Cloak cloak = Cloak::none;
    Hold hold = Hold::none;
    std::int32_t tractor = -1;  // slot of the ship it holds with its beam
    bool makes_holes = false;   // one of its weapons makes black holes
    friend bool operator==(const TacticalShip&, const TacticalShip&) = default;
};

// What the screen draws of a battle: view, ships, planet and pointer box.
struct TacticalSetup {
    std::int32_t viewer = 0;       // the human side
    std::int32_t attacker = 0;     // the attacking side (its ships use colours 32..63, the others 96..127)
    std::int32_t others_from = 8;  // sides from here on are no empires (24 in a game for 13 empires)
    std::int32_t view_x = 0;       // the view's top-left cell
    std::int32_t view_y = 0;
    // How many pixels the battle's own view starts right of and below this one (a larger canvas): what an animation has
    // placed in that view moves by it.
    render::Point shift{};
    render::Size canvas{};  // the canvas a TacticalCamera placed the view for; empty = none did
    // Draw offsets of the three background layers (nebula or space, stars, small stars). Without a `layers` line they
    // are the values the original has right after it centred the view: view * (20, 80, 160) wrapped to the picture.
    std::array<std::int32_t, 2 * kTacticalLayerCount> layers{};
    bool layers_given = false;
    std::int32_t tick = 0;       // the screen's frame counter: engine animation and the ring's frame
    bool sees_cloaked = false;   // it is the viewer's turn: cloaked ships show their outlines
    bool nebula = false;         // the battle is inside a nebula: the opaque nebula picture is the first layer
    std::int32_t selected = -1;  // slot of the selected ship, -1 none
    bool ring = true;            // a ring round it: not while the computer plays the ship
    bool as_made = false;        // the panel as making the screen leaves it: tabs only with AUTO
    std::optional<std::int32_t> pulse_kept{};       // that panel's radar kept the current ship's blob of this tick
    std::optional<std::int32_t> portrait_facing{};  // the panel's portrait of that ship is older and has this facing
    std::vector<TacticalEffectOp> below{};          // beams of special devices, under all ships
    // The beams' colours where the picture gets them only after the effects (a beam frame follows): the calm
    // weakening of the effects must choose from what will show.
    std::optional<std::array<formats::Vga6, 32>> later_colours{};
    std::int32_t hover_x = -1;  // grid cell under the pointer (-1: none): the pointer's box
    std::int32_t hover_y = -1;
    std::int32_t hover_size = 1;               // edge of the box in cells
    std::optional<render::Point> hidden_at{};  // where it is (pixels of the map): its towing beams reach there
    bool hidden_flies = false;                 // the beams of a ship in flight flicker
    std::int32_t hidden = -1;                  // slot of a ship that is drawn apart (an animation), -1 none
    bool stacks_apart = false;                 // so are the stacks aimed at it
    bool over_picture = false;                 // the surface keeps its picture: no background is drawn under the ships
    std::int32_t planet_type = -1;             // CMBTPLNT.LBX picture block of the planet slot, -1 = no planet picture
    std::int32_t planet_size = 0;              // size 0..4 inside the block
    // The palette of the screen before the battle, the window in which its place was chosen: the light of a ship below
    // a shield depends on it. Without it the galaxy map's.
    std::shared_ptr<const formats::Vga6Palette> screen_before{};
    bool beams_black = false;   // the palette entries of the beams are black until one is fired
    bool all_pictures = false;  // load the ships for every facing and for both sides (a battle that is played)
    // The options panel's switches (screen only, not part of the set-up text): the grid lines over the map, and the
    // move boxes (filled rectangles of the current ship's size) under the ships.
    bool grid_lines = false;
    // The shield switch: the four arcs of the selected ship, as lines from its middle (pixels) with its facing.
    std::optional<render::Point> arcs_at{};
    int arcs_facing = 0;
    int arcs_class = 0;  // its hull class
    std::vector<render::ClipRect> legal_boxes{};
    std::map<std::int32_t, std::int32_t>
        sides{};  // side -> picture number of its colour for the palette; missing sides: from their ships
    std::vector<TacticalShip> ships{};
};

// The layer offsets after the original centred the view on (view_x, view_y) (docs/re/tactical-combat-screen.md,
// *verified* in two battles at the start; after the player scrolled they depend on the history).
[[nodiscard]] std::array<std::int32_t, 2 * kTacticalLayerCount> tactical_default_layers(std::int32_t view_x,
                                                                                        std::int32_t view_y);
// Where a ship's 59 x 60 picture lies relative to its cell's top-left corner: by hull class and facing quarter.
[[nodiscard]] render::Point tactical_ship_offset(std::int32_t hull, std::int32_t facing);
// The frame of a ship's picture (4 animation frames per facing step) and its mirroring.
struct TacticalFacing {
    std::int32_t step = 0;  // picture facing step 0..4
    bool flip_x = false;
    bool flip_y = false;
    std::int32_t quarter = 0;
};
// A facing 0..15 as a picture step and its quarter turn.
[[nodiscard]] TacticalFacing tactical_facing(std::int32_t facing);
// The engine animation frame 1, 2, 3, 2 of a ship by the screen tick and its slot.
[[nodiscard]] std::int32_t tactical_engine_frame(std::int32_t tick, std::int32_t slot);

// Reads a set-up text (docs/re/tactical-combat-screen.md "Set-up file"). Errors name the line.
[[nodiscard]] Expected<TacticalSetup, std::string> parse_tactical_setup(std::string_view text);
[[nodiscard]] std::string format_tactical_setup(const TacticalSetup& setup);

struct TacticalBeamArt;
struct TacticalEffectArt;
struct TacticalDeviceArt;
struct TacticalArt {
    unsigned language = 0;           // Assets::language()
    formats::Vga6Palette palette{};  // FONTS.LBX palette 3 with the combat palette on top, the ship colours applied
    std::shared_ptr<const formats::PaletteEntry> pointer_images{};
    std::shared_ptr<const render::FontSet> fonts{};
    std::array<std::shared_ptr<const render::Sprite>, kTacticalLayerCount> layers{};
    std::shared_ptr<const render::Sprite> panel{};
    std::shared_ptr<const render::Sprite> planet{};
    std::shared_ptr<const render::Sprite> planet_pixels{};    // the same as pixels, for the light of its shield
    std::shared_ptr<const render::Sprite> planet_portrait{};  // the small picture in the panel
    std::array<std::array<std::shared_ptr<const render::Sprite>, 4>, 3> rings{};  // [size][frame]
    // Ship pictures by (colour, picture, step, animation frame, flip x, flip y, defender), made once. A defender's
    // picture uses the colours 96..127 instead of 32..63.
    std::map<std::array<std::int32_t, 7>, std::shared_ptr<const render::Sprite>> ships{};
    std::shared_ptr<const TacticalBeamArt> beams{};  // of a battle that is played (TacticalSetup::all_pictures)
    std::array<std::vector<std::shared_ptr<const render::Sprite>>, 6> energy{};  // the same; [hull class][frame]
    std::shared_ptr<const TacticalEffectArt> effects{};                          // the same
    std::shared_ptr<const TacticalDeviceArt> devices{};                          // the same
    std::shared_ptr<const WarningBoxArt> warning{};                              // the same: refuses a boarding
};

// Loads the pictures the set-up needs.
[[nodiscard]] Expected<std::shared_ptr<const TacticalArt>, std::string> load_tactical_art(Assets& assets,
                                                                                          const TacticalSetup& setup);

// A ship on its way: where it is drawn instead of its cell, over everything else of the map.
struct TacticalMover {
    std::int32_t slot = -1;  // record
    std::int32_t x = 0;      // pixel of the whole map
    std::int32_t y = 0;
    std::int32_t facing = 0;
    std::int32_t tick = 0;  // its engine's frame
    friend bool operator==(const TacticalMover&, const TacticalMover&) = default;
};
// The picture of a record for the panel's portrait window; `facing`: another one than its own.
[[nodiscard]] std::shared_ptr<const render::Sprite> tactical_portrait(const TacticalArt& art,
                                                                      const TacticalSetup& setup, int ship,
                                                                      std::optional<std::int32_t> facing = {});
// Draws the ship that is on its way.
void draw_tactical_mover(Surface& surface, const TacticalArt& art, const TacticalSetup& setup,
                         const TacticalMover& mover);

// The panel at its place in 640 columns, without any contents.
void draw_tactical_panel_frame(Surface& panel, const TacticalArt& art);

// Draws the whole screen.
void draw_tactical(Surface& surface, const TacticalArt& art, const TacticalSetup& setup);

// Screen ticks between two rounds of an AUTO battle, and between two ships of the computer in a battle the player
// fights (after its animations).
inline constexpr std::int32_t kTacticalTicksPerRound = 10;
inline constexpr std::int32_t kTacticalTicksPerShip = 6;
inline constexpr std::int32_t kTacticalMaxRounds = 100;

// A whole battle: the state (sim/tactical.hpp, docs/tools/tactical-state.md), the explosion picture
// sizes of the player's data, the rule tables and options. `on_end` is called once when the battle has ended (a
// winner, the round limit, or a path the port does not model), with the result and the rounds played.
struct TacticalRun {
    sim::TacticalState state;
    sim::EffectPictures pictures{};
    const sim::CombatRules* combat = nullptr;
    const sim::TacticalRules* rules = nullptr;
    const sim::DesignRules* design = nullptr;         // for the armour bar of the panel
    std::shared_ptr<const TacticalPanelArt> panel{};  // the panel's contents and the boxes; null = the bare frame
    // The battle begins with the first click on AUTO, and the computer plays both sides (a recorded AUTO battle).
    bool wait_for_auto = false;
    sim::TacticalOptions options{};
    bool legal_boxes = false;  // the options panel's switches at the start: the game settings' two screen-only bytes
    bool grid = false;
    // Remake (#2427): the switch of the speed has a third place between normal and fast, and whether it stands there.
    bool three_paces = false;
    bool half_pace = false;
    sim::ColonyHits colony_hits{};  // who applies bomb hits on the colony; without it such a hit stops the battle
    std::function<void(const TacticalRun& run, int result, int rounds, std::string_view unsupported)> on_end{};
    std::function<Transition(const sim::TacticalState& state, int ship)> scan{};  // a click on a ship in scan mode
    int max_rounds = kTacticalMaxRounds;
    // A battle of the turn (#187 part 5): the screen cannot be left before the battle has ended, and it closes by
    // itself `close_after` ticks after the end (or at a click or key once the battle is over).
    bool in_turn = false;
    int close_after = 0;
    bool animations = true;                                  // off: the ships jump to their new cells
    bool right_button = true;                                // off: it turns no ship (Session::right_button)
    std::function<void(const audio::EffectOrder&)> sound{};  // plays the battle's sounds; null = silent
    bool fade_after_animation = false;                       // Remake: the last fade need not wait for another picture
    // Classic: the key Z starts the original's super-fast mode, whose rules differ (docs/re/tactical-ai.md 10). In the
    // Remake Z only leaves the pictures out.
    bool super_fast_rules = false;
    // The key Z is taken only while a ship waits for its orders, as in the original. Goes with the rules above, but a
    // Remake game in the Classic program has this alone. It also says that clicks wait: while the other side moves the
    // original has one field over the whole screen.
    bool fast_key_waits = false;
    bool shorten_names = false;  // the Remake: a name too wide for the panel's list ends in "..." (#1840)
    // The switches of the Remake's additions in use, which the player may change during the battle; null = none.
    const ComfortFeatures* comforts = nullptr;
    LiveLanguage language{};  // of the remake's own texts
    // Saving during the battle (#439): what is done is written down here; null = it is not. A battle that goes on after
    // loading brings its engine, made on `state` with the moves played, and the rounds it has had.
    std::shared_ptr<sim::TacticalMoves> moves{};
    std::unique_ptr<sim::TacticalBattle> battle{};
    int rounds = 0;
    int result = 0;  // the winner when that battle is over already and only its last box is to be shown
    // What made the boxes that still waited when the game was saved (#548), with the battle at that moment.
    std::vector<std::pair<sim::TacticalEvent, sim::TacticalState>> open_boxes{};
    std::function<Transition()> menu{};  // Escape opens it (the game menu of the Remake); null = nothing
    // Classic without fix.ui.refused_boarding_list: under the box of a refused boarding the weapon lines light up that
    // bear on what the corner of the box's own pointer stands on (docs/re/tactical-boarding.md, #615).
    bool box_lights_weapons = false;
    std::optional<std::int32_t> time_of_day{};  // a clock that stands still for the tremble of fighters (tests)
};

// For sim::play_moves before the last move of a loaded battle: keeps in `run` what that move shows in a box, when
// `open` of its boxes still waited for a click. None waited: an empty function.
[[nodiscard]] std::function<void()> keep_open_boxes(TacticalRun& run, int open);

// The set-up the screen draws for a battle state (viewer = the human side): sides, view, layer offsets, nebula, the
// planet picture of the colony slot, the current ship as the selected one, and per record its owner, empire colour
// (player byte +0x26), cell, facing, hull class, picture (+0xc4) and whether it is removed.
[[nodiscard]] TacticalSetup tactical_setup_from_state(const sim::TacticalState& state, std::int32_t viewer);
// The same with the box of the cell a pointer at `mouse` would send the current ship to (a ship of the viewer), as
// `camera` shows it (none: the battle's own view).
class TacticalCamera;
[[nodiscard]] TacticalSetup tactical_setup_at(const sim::TacticalState& state, std::int32_t viewer,
                                              std::optional<render::Point> mouse,
                                              const TacticalCamera* camera = nullptr,
                                              std::int32_t hot = kBattlePointerHot);
// The move boxes of the options panel on a canvas whose first cell is `corner`: one of the current ship's size for
// every cell it can reach.
[[nodiscard]] std::vector<render::ClipRect> tactical_legal_boxes(const sim::TacticalState& state, render::Point corner,
                                                                 render::Size canvas);
// The side of the human player in a battle state: the attacker, or the defender when only he is human.
[[nodiscard]] std::int32_t tactical_human_side(const sim::TacticalState& state);

// What a click on the map at a screen pixel means for the waiting ship.
struct TacticalPick {
    enum class What : std::uint8_t { nothing, move, ship, stack };
    What what = What::nothing;
    int index = -1;  // record (ship) or stack
    int x = 0;       // map cell
    int y = 0;
};
// `at`: the mouse position; `hot`: from there to the point that counts, right and down (pointer.hpp). `corner`: the
// cell in the corner of the screen; none: the battle's own view.
[[nodiscard]] TacticalPick tactical_pick(const sim::TacticalState& state, render::Point at,
                                         std::optional<render::Point> corner = std::nullopt,
                                         std::int32_t hot = kBattlePointerHot, bool stacks = true);
// The map cell under the pointer (its hot point).
[[nodiscard]] render::Point tactical_cell(const sim::TacticalState& state, render::Point at,
                                          std::optional<render::Point> corner = std::nullopt,
                                          std::int32_t hot = kBattlePointerHot);

class TacticalPlayer;

// The battle on the screen: input becomes orders, events become animations.
class TacticalScreen final : public Screen {
public:
    TacticalScreen(TacticalSetup setup, std::shared_ptr<const TacticalArt> art, std::unique_ptr<TacticalRun> run = {});
    ~TacticalScreen() override;
    TacticalScreen(const TacticalScreen&) = delete;
    TacticalScreen& operator=(const TacticalScreen&) = delete;
    TacticalScreen(TacticalScreen&&) = delete;
    TacticalScreen& operator=(TacticalScreen&&) = delete;

    [[nodiscard]] std::string_view name() const noexcept override { return "tactical"; }
    // Boxes of the battle come up by themselves.
    [[nodiscard]] std::int64_t shown_page() const override { return box_waiting() ? 1 : ended_ ? 2 : 0; }
    // The options panel: a press on it is not meant for the map that comes back, nor the other way round.
    [[nodiscard]] std::optional<std::int64_t> binding_question() const override {
        // From the click on that opens it, so it does not come up by itself (#2479).
        return options_.shown() || options_.wanted() ? std::optional<std::int64_t>{0} : std::nullopt;
    }
    [[nodiscard]] ScreenHelp help() const override;
    Transition handle(const InputEvent& event) override;
    // Classic: held_buttons() has the left button, the right one is let go in handle().
    [[nodiscard]] PressUse press_use(render::Point /*at*/, MouseButton /*button*/) const override {
        return PressUse::own;
    }
    void press_lost() override { right_held_ = false; }
    // Every field of the original's battle acts when the mouse button is let go, where the pointer is then.
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override;
    [[nodiscard]] bool drag_from(render::Point press) const override;
    [[nodiscard]] KeyUse original_key_use(const InputEvent& key) const override;
    [[nodiscard]] ClickSound click_sound(render::Point at) const override;
    [[nodiscard]] ClickSound key_sound(const InputEvent& event) const override;
    Transition tick() override;
    void draw(Surface& surface) override;
    void guide_place(const GuideAsk& ask, GuideAnswer& answer) const override;
    [[nodiscard]] int pointer_cursor(render::Point at) const noexcept override;
    [[nodiscard]] bool wide() const noexcept override { return true; }
    [[nodiscard]] render::Size largest_canvas() const noexcept override;
    [[nodiscard]] bool shows_more(render::Size canvas, render::Size than) const override;
    [[nodiscard]] bool pointer_in_own_dots() const noexcept override { return true; }
    [[nodiscard]] std::int32_t pointer_hot(int number) const noexcept override {
        return number == kPointerNormal ? 0 : kBattlePointerHot;
    }
    void pointer_left() override { pointer_away_ = true; }

    // Gives the waiting ship an order; a refusal the original explains opens its message box.
    Transition order(const sim::TacticalOrder& order);
    // The Remake's key for all ships (#699): the waiting ship and every own ship that has not acted yet gets WAIT once,
    // as it comes up. `nobody`: no other side has a ship left to act, so waiting changes nothing and no order is given.
    enum class WaitAll : std::uint8_t { started, nobody, not_now };
    WaitAll let_all_wait();
    // The quiet line above the buttons that names that key (#1053, Remake), UTF-8; empty = none.
    void set_wait_line(std::string line) { wait_line_ = std::move(line); }
    [[nodiscard]] const std::string& wait_line() const noexcept { return wait_line_; }
    // ---- Playing without a mouse (Remake, #2052, tactical_light.cpp) ----
    // The places of the keys: the light on the field, the weapons with the tabs, the buttons.
    [[nodiscard]] MarkFields mark_fields() const override;
    bool walk_mark(MarkStep step) override;
    bool jump_mark(Key to) override;
    std::int32_t scroll_list(std::int32_t lines) override;
    [[nodiscard]] bool walks_on() const override;
    // Where the light is and what a press at it does: light(), and light_aim() of it. The picture, the words, the order
    // and what keeps a press from acting ask these two and nothing else.
    // The ways of the light, without any key: a cell on, to the next or the previous enemy, back to the ship whose turn
    // it is. False when it stays. A press at it is a click there (handle()).
    bool light_step(render::Point by);
    bool light_to_enemy(bool back);
    bool light_home();
    [[nodiscard]] BattleLight light() const;
    [[nodiscard]] BattleAim light_aim() const;  // what a press would act on
    [[nodiscard]] std::string light_words() const;

    // How many ships the player let wait one by one in this battle.
    [[nodiscard]] int single_waits() const noexcept { return single_waits_; }
    // The Remake's keys for the tabs of the panel (#1015): opens the next one of a side that is not seen.
    void open_next_tab(bool own);

    [[nodiscard]] const TacticalSetup& setup() const noexcept { return setup_; }
    // Remake: what the switch of the weapon under a point of the canvas does now; empty elsewhere.
    [[nodiscard]] std::string tooltip(render::Point at) const;
    // Who works at the pace between (#2427): the battle that tells its steps, and the player of the pictures.
    struct HalfPace {
        bool steps = false;
        bool pictures = false;
        friend bool operator==(const HalfPace&, const HalfPace&) = default;
    };
    [[nodiscard]] HalfPace half_pace_told() const;
    [[nodiscard]] bool auto_on() const noexcept;      // the computer plays the viewer's side, or the one that moves
    [[nodiscard]] bool waiting() const;               // a ship of the human player waits for an order
    [[nodiscard]] render::Point shown_view() const;   // the first cell of the view in the picture that is drawn now
    [[nodiscard]] bool animating() const noexcept;    // frames of an animation are still to be shown
    [[nodiscard]] bool box_waiting() const noexcept;  // a box (after a boarding) waits for a click or a key
    [[nodiscard]] bool ended() const noexcept { return ended_; }
    // The list on the screen is the specials one; it may be older than the lit tab.
    [[nodiscard]] bool listed_specials() const;
    // What the panel shows as the target: under the pointer, or the ship it was on last while it is on the tiles.
    [[nodiscard]] TacticalTarget target() const;
    [[nodiscard]] const TacticalOptionsPanel& options() const noexcept { return options_; }
    [[nodiscard]] const TacticalRun* run() const noexcept { return run_.get(); }
    // What the weapon list is lit for under the box of a refused boarding.
    [[nodiscard]] const std::optional<TacticalTarget>& box_target() const noexcept { return box_target_; }

protected:
    void canvas_changed() override;
    void pointer_changed() override;

private:
    [[nodiscard]] bool playable() const noexcept;
    void start();
    void advance();
    void show_next_frame();
    [[nodiscard]] bool view_rests() const noexcept;  // "Epilepsy friendly": it has just jumped and stays for a moment
    void note_view();
    void note_move(const sim::TacticalMove& move);
    void close_box_sound();  // the boarding box fades its sound out when it closes
    void pass_on();          // WAIT for the ships of `to_pass_`
    void note_boxes();       // writes down how many boxes and which ships still wait, for a save
    void update();
    bool bring_into_view();  // the Remake: the ship whose turn has come is looked at (#1096)
    void finish_if_over();
    void scroll_at_edge();
    Transition press_auto();
    Transition press_fast();  // the key Z
    [[nodiscard]] int auto_side() const noexcept;
    Transition press(TacticalButton button);
    Transition retreat_by_mouse();
    Transition click_options(const TacticalOptionsHit& hit);
    Transition self_destruct();
    void flip(TacticalSwitch which);
    void flip_pace();  // the speed with three places
    void show_pace();  // tells the battle and the animations of it
    void apply_switches(TacticalSetup& setup, const sim::TacticalState& state) const;
    Transition click_map(render::Point at);
    Transition click_panel(render::Point at, bool off_group);
    void click_tab(bool specials, bool off_group);
    Transition turn_towards(render::Point at);
    Transition show_current();
    Transition board(int ship);
    Transition notice(int message);
    Transition own_notice(std::string_view text);                      // one of the remake's own texts
    Transition refused(sim::TacticalRefusal refusal, bool also_hard);  // also_hard: a second box names the hard shield
    Transition ask(std::string question, const sim::TacticalOrder& order, bool close_options = false,
                   bool weighs = false);  // weighs: ConfirmBoxScreen::set_weighs
    // The one place that knows which point of the shown pointer counts on the map.
    [[nodiscard]] std::int32_t hot() const noexcept { return system_pointer() ? kSystemPointerHot : kBattlePointerHot; }
    [[nodiscard]] TacticalPick pick(render::Point at) const { return pick(at, hot()); }
    [[nodiscard]] TacticalPick pick(render::Point at, std::int32_t from_mouse) const;
    [[nodiscard]] TacticalTarget last_target() const;
    [[nodiscard]] BattleTilePlan tiles() const;                   // those of a wide panel
    [[nodiscard]] bool on_options_plate(render::Point at) const;  // its plate takes a click there
    void draw_wait_line(Surface& surface, const BattleTilePlan& plan) const;
    // Rows the panel stands lower than in the original, and a point of the canvas in the original's rows of the panel.
    [[nodiscard]] std::int32_t down() const noexcept { return canvas_height() - kScreenSize.h; }
    [[nodiscard]] render::Point in_panel_rows(render::Point at) const noexcept { return {at.x, at.y - down()}; }
    Transition click_tile(const BattleTileHit& hit, render::Point at);
    void scroll_by(render::Point cells);  // the view, as the pointer at the edge does
    [[nodiscard]] render::Point way_left(render::Point way) const;
    // The light (tactical_light.cpp).
    bool note_hand(const InputEvent& event);  // keys or the mouse? false: the event is not for this screen
    [[nodiscard]] bool light_on_field() const;
    [[nodiscard]] BattleHidden hidden_ships() const;
    [[nodiscard]] render::Rect light_place() const;  // pixels of the canvas, above the panel
    [[nodiscard]] bool light_in_sight() const;
    void put_light(const BattleLight& light);
    bool follow_turn();         // another ship has its turn, or what the light was on is gone; true: the view has moved
    void keep_light_in_view();  // the player has moved the view: the light comes along at its edge
    void aim_at_ships();        // SCAN or BOARD was lit by a key
    [[nodiscard]] bool pressed_too_soon(const InputEvent& event);
    Transition ask_retreat();
    [[nodiscard]] std::size_t systems_listed() const;
    void add_weapon_places(MarkFields& out) const;
    void add_button_places(MarkFields& out) const;
    void add_option_places(MarkFields& out) const;
    void draw_light_words(Surface& surface) const;

    TacticalSetup setup_;
    std::unique_ptr<TacticalCamera> camera_;
    TacticalSetup given_{};  // a set-up without a battle, as it was given
    std::shared_ptr<const TacticalArt> art_;
    std::unique_ptr<TacticalRun> run_;
    std::unique_ptr<TacticalPlayer> player_;  // before the battle, which tells it what happens
    std::unique_ptr<sim::TacticalBattle> battle_;
    std::optional<render::Point> mouse_{};
    bool pointer_away_ = false;  // out of the window since then: `mouse_` is where it was last, nothing scrolls
    std::optional<TacticalTarget> box_target_{};  // while the box of a refused boarding is open
    bool specials_ = false;                       // the specials tab of the panel
    // A tab let go beside it lights at once, but the list stays until the panel is made again (#347): the list still
    // drawn and the ship it is of.
    std::optional<std::pair<int, bool>> old_list_{};
    TacticalOptionsPanel options_{};
    [[nodiscard]] bool on_battlefield(render::Point at) const noexcept;
    PanelEdge panel_edge_{};                 // Remake: where the battlefield shows behind the panel's edge
    Surface higher_{};                       // the picture it is drawn on, kept from frame to frame
    std::optional<BoxZoom> options_zoom_{};  // where the panel was drawn enlarged (#297, larger boxes)
    bool right_held_ = false;                // the right mouse button went down on the map
    int series_clicks_ = 1;                  // of the last press of a mouse button: 2 and more = a double click
    int retreated_ship_ = -1;                // the ship this series of clicks has sent away with RETREAT
    bool fast_ = false;                      // no pauses between the computer's ships (key z)
    bool scan_open_ = false;      // the window of a scanned ship is open: the panel shows nothing under the pointer
    BattleListScroll waiting_{};  // of the tile with the ships still to move
    BattleListScroll listed_{};   // of the tile with the special systems
    BattleOpenTabs open_tabs_{};  // of the tiles of a wide panel
    // The ship the pointer was on last: the target's tiles show it while the pointer is on the panel, for their tabs.
    std::optional<std::pair<int, int>> pointed_at_{};  // the ship, and whose turn it was
    int clicked_ship_ = -1;  // the own ship a click on the map is just choosing: the player sees it, the view stays
    int looked_after_ = -1;  // the ship whose turn it is and that bring_into_view() has seen to
    std::vector<int> to_pass_{};  // ships that get WAIT when they come up in this round (let_all_wait)
    std::string wait_line_{};
    int single_waits_ = 0;
    std::optional<BattleLight> light_{};  // where it was put; none: on the ship whose turn it is. Ask light()
    BattleAim aim_seen_{};                // what the light was for when the player saw it last
    bool by_light_ = false;               // the player goes by keys: the light counts, not the pointer
    bool by_key_ = false;                 // what is handled now comes from a key
    bool look_at_light_ = false;          // it has moved by itself: the view goes there when it has to
    std::int64_t seen_from_ = 0;          // the tick from which a press may count: it stands for something else now
    int light_turn_ = -1;                 // the ship for whose turn it was put home
    int chosen_ship_ = -1;                // the ship an order of the player has just chosen
    PressRest turn_rest_{};               // a letter meant for the ship before does nothing to the next one
    PressRest box_rest_{};                // nor does a key close a box that has just come up
    std::optional<render::Point> seen_view_{};  // after the last tick
    std::uint32_t view_came_ = 0;               // access_clock() at its last jump
    int scrolled_ = 0;                          // passes the pointer has been at the screen's edge
    bool ended_ = false;
    std::int32_t wait_ = 0;
    std::int64_t ticks_ = 0;         // screen ticks (60 a second)
    std::int32_t timer_ = 0;         // timer ticks (18.2 a second) since the screen opened
    std::int32_t frame_until_ = -1;  // timer tick that ends the shown frame; -1 = the next screen tick does
    bool frame_shown_ = false;       // the first frame of the list is on the screen
    std::int32_t since_end_ = 0;
    int result_ = 0;
    int rounds_ = 0;
};

}  // namespace openmoo2::ui
