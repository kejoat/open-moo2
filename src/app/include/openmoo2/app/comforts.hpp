// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The comforts of the running program (#234, docs/design/comfort-features.md): what the keys of ui/comfort_keys.hpp do
// with the session and the screen stack, and the layer with the messages drawn over the screens. Nothing here changes
// a rule, a random draw or what a save holds: every action is one the player could do with the mouse. Remake mode
// only: with the settings of Classic (ComfortFeatures::none) every function leaves the event to the screens.
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/app/app.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/sim/colonies_list_view.hpp"
#include "openmoo2/sim/design_editor.hpp"
#include "openmoo2/sim/player_view.hpp"
#include "openmoo2/ui/comfort_keys.hpp"
#include "openmoo2/ui/comfort_layer.hpp"
#include "openmoo2/ui/fleet_marks.hpp"
#include "openmoo2/ui/screen_stack.hpp"

namespace openmoo2::ui {
class GalaxyMapScreen;
}

namespace openmoo2::app {

// The first colony after slot `after` that builds nothing (an empty build list, no automatic build), starting again at
// the first one; nullopt when every colony has something to do. Outposts are not in the view.
[[nodiscard]] std::optional<std::uint16_t> next_idle_colony(const sim::ColoniesListView& view,
                                                            std::optional<std::uint16_t> after) noexcept;
// The icon of the viewer's first fleet without an order at a star after star `after`, in the order of the stars,
// starting again at the first one.
[[nodiscard]] std::optional<std::size_t> next_idle_fleet(const sim::GalaxyView& view, std::uint16_t viewer,
                                                         std::optional<std::uint16_t> after) noexcept;

// Is every one of these ships at the star, or on its way or ordered there? Then there is nothing to send (#461).
[[nodiscard]] bool ships_bound_for(const save::SaveFile& save, const std::vector<std::uint16_t>& slots,
                                   std::size_t star);

// What the player may have forgotten before the turn ends, as the text of the question in the session's language (in
// the fonts' codes: it may hold a planet's name); empty when every colony builds something and a research project runs.
// Never an error: what cannot be read is logged and not asked about.
[[nodiscard]] std::string forgotten_orders(const Session& session);
// The question box with that text over `map`, when the comfort `turn_warning` is on and something was forgotten; YES
// ends the turn. nullopt = end the turn at once.
[[nodiscard]] std::optional<ui::Transition> ask_before_turn(
    Session& session, ui::GalaxyMapScreen& map, std::function<ui::Transition(ui::GalaxyMapScreen&)> on_yes = {});

// Per star the parsecs to the viewer's nearest colony (overlay `distances`); empty when the game cannot be read.
[[nodiscard]] std::vector<std::int16_t> own_colony_distances(const Session& session);

// The question before the quick save of a stardate (x 10) is loaded, UTF-8; `running` = a game would be lost.
// `shift`: what the map of a campaign adds to the date (date_shift).
[[nodiscard]] std::string quick_load_question(const Session& session, std::int64_t stardate_x10, bool running,
                                              int shift = 0);

// The Remake's comforts over the open screens: their keys, tooltips, messages and actions.
class Comforts {
public:
    // All four outlive the object; `settings` are the effective ones (effective_comfort_settings), read at every event.
    Comforts(const Options& options, Session& session, ui::ScreenStack& stack, const ComfortSettings& settings);

    // While a run of turns is on (#294) every key and every press of a button stops it and goes no further, before F10
    // or a comfort can have it (#2772): on its box, on the bare map between two turns, while a turn is worked out and
    // while a screen fades. True = the press was for the run.
    [[nodiscard]] bool interrupt_run(const ui::InputEvent& press);
    // True when the key press was a comfort's key; the screens must not get it then.
    bool key(const ui::InputEvent& event);
    // A mouse event on its way to the screens (tooltips follow the pointer). True when they must not get it: the wheel
    // over a list while `wheel_lists` is off.
    [[nodiscard]] bool mouse(const ui::InputEvent& event);
    // Once per picture and before the input: offers the open screens what the Remake adds to their buttons (#1053).
    // While Shift is held TURN shows RUN and DESIGN of the build screen FILL. `guided`: the guide of a campaign holds
    // the input, no button changes then.
    void look(bool shift, bool guided);
    // The picture lies in the window in another way (F11, a dragged edge, a setting): a tooltip would stand beside its
    // thing now, so it goes. `at`: where the resting pointer points to after a change of the window; there it comes
    // again.
    void picture_moved(std::optional<render::Point> at);
    // Called when a tip has been told, so that it does not come again (ComfortSettings::tip_wait_all_told).
    void on_tip_told(std::function<void()> told) { tip_told_ = std::move(told); }
    // Another piece of music, by its key.
    void on_next_track(std::function<void()> next) { next_track_ = std::move(next); }
    // The key of the panels of mods (mod_panels.hpp); `next` says whether the key was theirs.
    void on_mod_panels(std::function<bool()> next) { next_panel_ = std::move(next); }
    // What a panel of a mod says at a point of the picture, which goes before what the screen says there (#2846).
    // nullopt = no panel is there; an empty text = one is, so nothing under it is explained.
    void on_panel_tooltip(std::function<std::optional<std::string>(render::Point)> text) {
        panel_tooltip_ = std::move(text);
    }
    // One step of the screen clock, after the stack's.
    void tick();
    // Draws the message over the finished picture.
    // `arrow_rows`: the height of a pointer the system moves, in dots of the boxes; 0 = another one (ui::pointer_gap).
    void draw(ui::Surface& surface, std::int32_t arrow_rows = 0);

    // F12 (#2819): where the picture of the window is now; `file` empty = it could not be written. `in_pictures`: in
    // the folder OpenMOO2 of the player's pictures. Over a film nobody would see it: it comes when the film is over
    // (#2856), for the last of several pictures.
    void tell_window_picture(const std::filesystem::path& file, bool in_pictures);

    [[nodiscard]] const ui::ComfortLayer& layer() const noexcept { return layer_; }
    // The fonts of the player's data with composed umlauts; null when no data is open.
    [[nodiscard]] std::shared_ptr<const render::FontSet> fonts();

private:
    bool take_key(const ui::InputEvent& event);
    // The action a key or button asked for.
    void run(ui::ComfortAction action);
    // Closes the main screens above the galaxy map as Escape does; null when the map is not reached.
    ui::Screen* back_to_map();
    void open(ui::ComfortAction action);
    void open_help();
    void open_book();       // the encyclopedia (#305)
    void all_ships_wait();  // in a battle (#699)
    // The single actions.
    void quick_save();
    [[nodiscard]] bool chooses_a_save() const;  // the player is about to load a save he has read about
    void ask_quick_load();
    void take_back_order();
    void look_who_plays();  // forgets the places of the two jumps when they belong to another human or another game
    void jump_to_colony();
    void jump_to_fleet();
    // The keys of a fleet's ships (#296) on the fleet panel or the fleets screen.
    void mark_ships(ui::FleetMark what);
    void send_to_last_destination();
    void toggle_exploring();
    // Filling ship designs (design_fill.cpp).
    void fill_ship(sim::DesignEditor& design);
    bool press_fill_ship();
    void fill_designs();
    void tell_game_designs();
    void look_at_design(const ui::Screen* top);  // says it once when a design screen opens that only shows (#2460)
    void show_tip();                             // the tip after the third single WAIT of a battle
    // "Shift + W: all ships wait" with the player's own key; empty without one.
    [[nodiscard]] std::string key_line(std::string_view action, std::string_view english,
                                       std::string_view german) const;
    // `what`: for the log. `star`: the one the message names.
    void message(std::string_view what, std::string_view english, std::string_view german,
                 std::optional<std::size_t> star = std::nullopt);
    // What a message is about on the picture: the panel of the fleet and the star with its name.
    [[nodiscard]] std::vector<render::Rect> message_places(std::optional<std::size_t> star) const;
    // The tooltip of the top screen at a screen point, empty = none.
    std::string tooltip(render::Point at);
    // The viewer's colonies and figures of the running game, worked out once per state; null when not readable.
    const sim::ColoniesListView* colonies();
    // Gives the galaxy map the growth and production marks of the running state, when an overlay shows them.
    void refresh_star_marks();
    void show_run_note();
    void show_kept_picture();  // what F12 has to say after a film

    const Options& options_;
    Session& session_;
    ui::ScreenStack& stack_;
    const ComfortSettings& settings_;
    ui::ComfortLayer layer_{};
    std::shared_ptr<const render::FontSet> fonts_{};
    render::Size picture_{640, 480};        // of the last drawn picture: the map's panel sits at its right border
    const ui::Screen* last_top_ = nullptr;  // the tooltip belongs to this screen
    bool guided_ = false;
    bool design_told_ = false;  // look_at_design() has said it since the map was last in front
    int since_input_ = 0;       // ticks without a key or a click: a tip waits for a pause
    std::function<void()> next_track_{};
    std::function<bool()> next_panel_{};
    std::function<std::optional<std::string>(render::Point)> panel_tooltip_{};
    std::function<void()> tip_told_{};
    std::shared_ptr<const save::SaveFile> colonies_of_{};
    std::optional<sim::ColoniesListView> colonies_{};
    std::shared_ptr<const save::SaveFile> marked_save_{};  // the game whose marks the map has
    std::filesystem::path load_now_{};                     // a quick load the player confirmed: done at the next tick
    struct KeptPicture {
        std::filesystem::path file{};
        bool in_pictures = false;
    };
    std::optional<KeptPicture> kept_picture_{};       // taken in a film that still runs (#2856)
    std::weak_ptr<void> load_question_{};             // the question before it stands (#1133)
    std::optional<std::uint16_t> seat_{};             // the human the two places below belong to
    std::shared_ptr<const OwnFiles> game_{};          // and the game: every one has its own (#1452)
    std::optional<std::uint16_t> last_colony_{};      // where N was last
    std::optional<std::uint16_t> last_fleet_star_{};  // where Shift + N was last
};

}  // namespace openmoo2::app
