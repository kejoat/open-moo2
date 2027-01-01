// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The animations of the tactical screen (issue #252, docs/re/tactical-animations.md): flights, turns and beams. The
// battle tells what happens (sim/tactical_events.hpp) and is finished with it before anything is shown; this list keeps
// the moments as frames, and the screen shows them one after the other. Nothing here reaches back into the battle.
#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

#include "openmoo2/audio/game_audio.hpp"
#include "openmoo2/sim/tactical.hpp"
#include "openmoo2/sim/tactical_events.hpp"
#include "openmoo2/ui/box_scale.hpp"
#include "openmoo2/ui/tactical_beams.hpp"
#include "openmoo2/ui/tactical_effects.hpp"
#include "openmoo2/ui/tactical_screen.hpp"

namespace openmoo2::ui {

// One moment of the battle that several frames are drawn over.
struct TacticalScene {
    TacticalSetup setup{};
    sim::TacticalState state{};
    std::shared_ptr<const TacticalScene> radar{};  // a panel: the last flight's still picture, whose radar is on it
    std::shared_ptr<const TacticalScene> below{};  // drawn under its ships: the map of the blast that led to this one
    std::int32_t below_tick = 0;
};

struct TacticalBoardingBox;

// One queued picture of an animation: the scene and what is drawn over it.
struct TacticalFrame {
    std::shared_ptr<const TacticalScene> scene{};
    std::int32_t tick = 0;  // of the scene's picture (engines, ring, radar)
    // Drawn first: a turn in a flight keeps the still picture of the flight's start below (null: a clean background).
    std::shared_ptr<const TacticalScene> under{};
    std::int32_t under_tick = 0;
    bool list_empty = false;  // the list of weapons is a black box (the first picture of a ship that breaks up)
    bool first_turn = false;  // of the battle's first ship turn: its buttons are there, too, for the computer (#1781)
    // The panel still shows the ship as it was before the order (null: as in `scene`).
    std::shared_ptr<const TacticalScene> panel{};
    std::shared_ptr<const TacticalScene> status{};  // the ship's portrait and its bars alone are from here
    TacticalMover mover{};                          // slot -1: no ship is drawn apart
    // Where the stacks aimed at the moving ship are; null: nothing is aimed at it.
    std::shared_ptr<const sim::RecordTable> attackers{};
    // A fighter stack that is drawn apart (an attack): its units stand where the stack is, without their tremble.
    std::shared_ptr<const sim::RecordTable> fighters{};
    int fighter = -1;
    std::vector<TacticalEffectOp> below{};     // beams of special devices, under all ships
    std::vector<TacticalEffectOp> ops{};       // explosions, over the ship that is drawn apart
    std::int32_t ops_tick = 0;                 // of the engines of the ships among them
    std::optional<TacticalBeamFrame> beams{};  // drawn over everything on the map
    int wait = 0;  // timer ticks (18.2 a second) the frame stays; 0 = until the next picture of the display
    std::vector<audio::EffectOrder> effects{};  // sounds that start with the frame
    // The box after a boarding over the picture; it waits for a click (`wait` = -1) or stays `wait` ticks.
    std::shared_ptr<const TacticalBoardingBox> boarding{};
    bool modal = false;  // the frame stays until a click or a key
};

// Turns the battle's events into pictures for the screen; it only reads the battle's state.
class TacticalPlayer {
public:
    // The drawn set-up for a battle state (the screen's: viewer, the pointer's box).
    using MakeSetup = std::function<TacticalSetup(const sim::TacticalState&)>;
    explicit TacticalPlayer(MakeSetup make_setup) : make_setup_(std::move(make_setup)) {}

    // The listener for the battle (sim::TacticalBattle::on_event); the player must outlive it.
    void record(const sim::TacticalEvent& event, const sim::TacticalState& state);

    // The beams' pictures and fire points; without them a volley has the same frames from the middle of the ships.
    void set_beam_art(std::shared_ptr<const TacticalBeamArt> art) {
        beam_art_ = std::move(art);
        if (beam_art_) {
            beam_colours_ = beam_art_->first_colours;
        }
    }

    // The colours that the last beams have left on the screen.
    [[nodiscard]] const std::array<formats::Vga6, 32>& colours() const noexcept { return beam_colours_; }

    // The pictures of the explosions, for the number of their frames.
    void set_effect_art(std::shared_ptr<const TacticalEffectArt> art);

    // Off: nothing is recorded, the screen shows the result at once.
    void enable(bool on) { on_ = on; }
    [[nodiscard]] bool enabled() const noexcept { return on_; }
    // Remake (#2427): leave out half of what the fast animations leave out (sim::shown_at_half_pace).
    void set_half_pace(bool on) noexcept { half_pace_ = on; }
    [[nodiscard]] bool half_pace() const noexcept { return half_pace_; }
    // The screen's tick when nothing is queued; the frames count on from it.
    void set_tick(std::int32_t tick) {
        if (frames_.empty()) {
            tick_ = tick;
        }
    }
    [[nodiscard]] std::int32_t tick() const noexcept { return tick_; }

    [[nodiscard]] bool empty() const noexcept { return frames_.empty(); }
    [[nodiscard]] std::size_t size() const noexcept { return frames_.size(); }
    [[nodiscard]] const TacticalFrame& front() const { return frames_.front(); }
    void pop() { frames_.pop_front(); }
    // The one behind the front; null = there is none yet.
    [[nodiscard]] const TacticalFrame* next() const noexcept { return frames_.size() > 1 ? &frames_[1] : nullptr; }
    // Take the closing fades after the last picture. A new sound still waits for its own picture.
    [[nodiscard]] std::vector<audio::EffectOrder> take_fades();
    // Result boxes that still wait for a click.
    [[nodiscard]] int open_boxes() const noexcept;
    // Keeps only the last `count` of the waiting boxes and no other frame (a loaded battle, #548).
    void keep_boxes(int count);
    // The battle goes on after loading: its first ship turn is over, whichever ship the first panel names (#1781).
    void goes_on() noexcept { first_over_ = true; }
    void clear();

    // Ships without a drive turn at the start of a side's turn, after the panel was drawn for the ship whose turn it
    // is. The original draws the portrait again only when it makes the whole screen again (an order that moves, turns
    // or fires, a click on the radar, the next ship; not SCAN, BOARD, scrolling or a weapon's
    // switch), so until then it shows the facing from before (#252). The facing the portrait of `ship` still shows;
    // none: its own.
    [[nodiscard]] std::optional<int> portrait_facing(int ship) const;
    void panel_drawn() { old_facing_.reset(); }

private:
    // The state without the ship `hidden`; the panel still shows it with its old facing `panel_facing` (the original
    // draws the panel only before the turn).
    [[nodiscard]] std::shared_ptr<const TacticalScene> scene(const sim::TacticalState& state, int hidden,
                                                             int panel_facing);
    [[nodiscard]] static std::shared_ptr<const sim::RecordTable> attackers(const sim::TacticalState& state, int ship);

    [[nodiscard]] TacticalSetup setup_of(const sim::TacticalState& state) const;
    // The state as it is, with everything in its place.
    [[nodiscard]] std::shared_ptr<const TacticalScene> whole(const sim::TacticalState& state);
    // The same without a ship that is drawn apart; the stacks aimed at it are drawn with the others.
    [[nodiscard]] std::shared_ptr<const TacticalScene> without(const sim::TacticalState& state, int ship);
    // What drawing the picture does to the palette.
    void use_colours(int entry);
    [[nodiscard]] TacticalFrame frame_of(const sim::TacticalState& state, int wait);
    [[nodiscard]] TacticalVolley volley_of(const sim::TacticalEvent& event, const sim::TacticalState& state) const;
    [[nodiscard]] static TacticalBeamShip beam_ship(const TacticalScene& scene, int slot);
    // The frames of an explosion's picture.
    [[nodiscard]] int pictures(int entry) const;
    // Every second picture is left out with the faster flight and in network games.
    [[nodiscard]] static bool fast(const sim::TacticalState& state) {
        return state.super_fast == 1 || state.network != 0;
    }
    // The picture after `k` where the fast animations show every `every`-th one.
    [[nodiscard]] int next_picture(int k, const sim::TacticalState& state, int every) const {
        if (fast(state)) {
            return k + every;
        }
        do {
            ++k;
        } while (half_pace_ && !sim::shown_at_half_pace(k, every));
        return k;
    }

    // The stored screen's pulse and ships for the frames that follow.
    void keep_pulse();
    void over_stored(TacticalFrame& frame) const;
    void in_turn(TacticalFrame& frame, const sim::TacticalState& state);
    // Tells the new sounds of an event where they come from (#1979): those behind the first `waiting` ones in the
    // frames from `known` on and in pending_.
    void place_sounds(const sim::TacticalEvent& event, const sim::TacticalState& state, std::size_t known,
                      std::size_t waiting);
    // record() without the beam colours, then one recorder for each kind of event.
    void record_event(const sim::TacticalEvent& event, const sim::TacticalState& state);
    void record_volley(const sim::TacticalEvent& event, const sim::TacticalState& state);
    void record_stacks(const sim::TacticalEvent& event, const sim::TacticalState& state);
    void record_break_up(const sim::TacticalEvent& event, const sim::TacticalState& state);
    void record_device(const sim::TacticalEvent& event, const sim::TacticalState& state);
    void record_cloak(const sim::TacticalEvent& event, const sim::TacticalState& state);
    void record_teleport(const sim::TacticalEvent& event, const sim::TacticalState& state);
    void record_leave(const sim::TacticalEvent& event, const sim::TacticalState& state);
    void record_bombs(const sim::TacticalEvent& event, const sim::TacticalState& state);
    void record_blast(const sim::TacticalEvent& event, const sim::TacticalState& state);

    MakeSetup make_setup_;
    std::shared_ptr<const TacticalBeamArt> beam_art_{};
    std::shared_ptr<const TacticalEffectArt> effect_art_{};
    std::array<formats::Vga6, 32> beam_colours_{};  // what the last volley left
    int beam_balls_ = 0;
    bool on_ = true;
    bool half_pace_ = false;
    std::int32_t tick_ = 0;
    std::deque<TacticalFrame> frames_{};
    // The flight that is being recorded.
    int flying_ = -1;
    int x_ = 0;  // where the ship is (map pixels)
    int y_ = 0;
    int start_facing_ = 0;
    bool held_ = false;            // the ship is towed or tows one: the whole picture is drawn for every step
    std::int32_t still_tick_ = 0;  // the tick of the flight's still background
    std::shared_ptr<const TacticalScene> background_{};
    // The still picture of the computer's last flight: it stays the stored screen until the screen is made again.
    std::shared_ptr<const TacticalScene> stored_{};
    std::int32_t stored_tick_ = 0;
    std::shared_ptr<const TacticalScene> made_{};   // the panel as the whole screen was last made
    std::shared_ptr<const TacticalScene> lists_{};  // but for its lists, which the picture after a shot renews
    bool shot_ = false;                             // the computer's ship has fired since the lists were made
    struct OldFacing {
        int ship = -1;
        int facing = 0;
    };
    std::optional<OldFacing> old_facing_{};
    int first_ship_ = -1;      // the ship of the battle's first turn, as the first panel names it (#1781)
    bool first_over_ = false;  // a panel was made for another ship since
    bool opened_ = false;      // the battle has shown a picture
    int turned_ = -1;          // the ship that has just turned a step where it is; stacks that reach it hit it now
    std::shared_ptr<RunningFrames> running_ = std::make_shared<RunningFrames>();  // fields that run on over battles
    int turning_ = -1;  // a ship that turns where it is, and what the panel showed before
    std::shared_ptr<const TacticalScene> before_turn_{};
    std::shared_ptr<const TacticalScene> before_fire_{};  // what the panel shows during a volley
    std::shared_ptr<const TacticalScene> bars_{};  // but for the ship's status after a beam was thrown back at it
    sim::TacticalEvent blast_{};                   // the blast that is being recorded
    bool answered_ = false;  // the current ship has shot at the stacks: its lists are drawn again (word 0x1918f4)
    std::shared_ptr<const TacticalScene> blast_scene_{};
    std::int32_t blast_tick_ = 0;
    std::shared_ptr<const TacticalScene> blast_stored_{};  // the map of the last blast, until the screen is made anew
    std::int32_t blast_stored_tick_ = 0;
    std::vector<audio::EffectOrder> pending_{};  // sounds for the next frame
};

// The tabs of the panel and the light of AUTO. The original makes the screen without the tabs, and AUTO shows the
// switch of the player at the screen; every picture with AUTO on for the current ship then draws both over it, by a
// word that is only set after the ship's first picture. `known`: the state the panel shows, `as_made`: it is as the
// screen was made.
struct TacticalAutoLook {
    bool tabs = true;
    bool pressed = false;
    friend bool operator==(const TacticalAutoLook&, const TacticalAutoLook&) = default;
};
[[nodiscard]] TacticalAutoLook tactical_auto_look(const sim::TacticalState& now, const sim::TacticalState& known,
                                                  bool as_made, int shown, int viewer);

struct BattleTilePlan;
class BattleOpenTabs;
// What the tiles of a wide panel are drawn with (ui/battle_tiles_view.hpp).
struct TacticalFrameWindows {
    const BattleTilePlan* plan = nullptr;  // null: the original's panel
    const BattleOpenTabs* tabs = nullptr;
    const sim::TacticalBattle* battle = nullptr;  // for distances and numbers, also while something moves
    Language language = Language::english;
    std::size_t first_waiting = 0;  // how far the lists of ships and of special systems are scrolled
    std::size_t first_special = 0;
};
// What is drawn besides the art of the map.
// The art a picture of a battle state is drawn with.
struct TacticalFrameArt {
    const TacticalArt* map = nullptr;
    const TacticalPanelArt* panel = nullptr;  // null: the bare panel and no stacks
    const sim::CombatRules* combat = nullptr;
    const sim::DesignRules* design = nullptr;
    bool specials = false;      // the specials tab is on
    std::optional<bool> tab{};  // the lit tab, where the list is still the other one's (#347)
    std::int32_t clock = 0;     // the time of day for the tremble of fighters, hundredths of a second
    TacticalFrameWindows windows{};
    BoxScale boxes{};            // the boarding box over a battle with smaller dots (#454)
    bool first_turn = false;     // see TacticalFrame::first_turn
    bool hide_cloaked = false;   // the Remake: the panel tells nothing of a hidden enemy ship that has its turn
    bool shorten_names = false;  // the Remake: a name too wide for the panel's list ends in "..." (#1840)
    bool box_apart = false;      // draw_tactical_frame() leaves the boarding box to draw_tactical_frame_box()
    render::Size canvas{};       // moments recorded for another one are fitted to it; empty = drawn as they are
};
// The map with the stacks and the panel of a battle state: what the screen shows when nothing moves. `battle` and
// `target` light the weapons that reach what is under the pointer; `in_panel`: the panel shows the ship and the view of
// this moment.
void draw_tactical_state(Surface& surface, const TacticalFrameArt& art, const TacticalSetup& setup,
                         const sim::TacticalState& state, int shown, const sim::TacticalBattle* battle,
                         TacticalTarget target, const TacticalScene* in_panel = nullptr,
                         const TacticalScene* status = nullptr);
void draw_tactical_frame(Surface& surface, const TacticalFrameArt& art, const TacticalFrame& frame);
void draw_tactical_frame_box(Surface& surface, const TacticalFrameArt& art, const TacticalFrame& frame);

}  // namespace openmoo2::ui
