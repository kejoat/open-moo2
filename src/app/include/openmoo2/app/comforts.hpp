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
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/app/app.hpp"
#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/sim/colonies_list_view.hpp"
#include "openmoo2/sim/player_view.hpp"
#include "openmoo2/ui/comfort_keys.hpp"
#include "openmoo2/ui/comfort_layer.hpp"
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

// What the player may have forgotten before the turn ends, as the text of the question in the session's language (in
// the fonts' codes: it may hold a planet's name); empty when every colony builds something and a research project runs.
// Never an error: what cannot be read is logged and not asked about.
[[nodiscard]] std::string forgotten_orders(const Session& session);
// The question box with that text over `map`, when the comfort `turn_warning` is on and something was forgotten; YES
// ends the turn. nullopt = end the turn at once.
[[nodiscard]] std::optional<ui::Transition> ask_before_turn(Session& session, ui::GalaxyMapScreen& map);

// Per star the parsecs to the viewer's nearest colony (overlay `distances`); empty when the game cannot be read.
[[nodiscard]] std::vector<std::int16_t> own_colony_distances(const Session& session);

// Makes room for the next AUTOSAVE (comfort setting `autosave_slots`): with `slots` > 1 AUTOSAVE becomes AUTOSAVE2,
// AUTOSAVE2 becomes AUTOSAVE3 and so on up to `slots`; the file beyond that is replaced. Sidecars move along. A file
// that cannot be moved is logged and stays, the turn goes on.
void shift_auto_saves(const Session& session, const std::filesystem::path& dir, int slots);

// The file of the quick save in the saves folder: `--auto-save-dir`, else the player's own folder; empty for a headless
// run without that option, so that a test never writes into the player's folder.
[[nodiscard]] std::filesystem::path quick_save_path(const Options& options, const Session& session);
// Writes the running game to `path` (the format of its mode). Returns the error text, empty on success.
[[nodiscard]] std::string write_quick_save(const Session& session, const std::filesystem::path& path);
// Loads `path` as the session's game and returns its galaxy map. When that fails the running game is unchanged.
[[nodiscard]] Expected<std::unique_ptr<ui::Screen>, std::string> load_into_session(const Options& options,
                                                                                   Session& session,
                                                                                   const std::filesystem::path& path);

class Comforts {
public:
    // All four outlive the object; `settings` are the effective ones (effective_comfort_settings), read at every event.
    Comforts(const Options& options, Session& session, ui::ScreenStack& stack, const ComfortSettings& settings);

    // True when the key press was a comfort's key; the screens must not get it then.
    bool key(const ui::InputEvent& event);
    // A mouse event on its way to the screens (tooltips follow the pointer). True when they must not get it: the wheel
    // over a list while `wheel_lists` is off.
    [[nodiscard]] bool mouse(const ui::InputEvent& event);
    // One step of the screen clock, after the stack's.
    void tick();
    // Draws the message over the finished picture.
    void draw(ui::Surface& surface);

    [[nodiscard]] const ui::ComfortLayer& layer() const noexcept { return layer_; }

private:
    void run(ui::ComfortAction action);
    // Closes the main screens above the galaxy map as Escape does; null when the map is not reached.
    ui::Screen* back_to_map();
    void open(ui::ComfortAction action);
    void open_help();
    void quick_save();
    void ask_quick_load();
    void jump_to_colony();
    void jump_to_fleet();
    void message(std::string_view english, std::string_view german);
    // The tooltip of the top screen at a screen point, empty = none.
    std::string tooltip(render::Point at);
    // The viewer's colonies and figures of the running game, worked out once per state; null when not readable.
    const sim::ColoniesListView* colonies();
    // Gives the galaxy map the growth and production marks of the running state, when an overlay shows them.
    void refresh_star_marks();
    // The fonts of the player's data with composed umlauts; null when no data is open.
    std::shared_ptr<const render::FontSet> fonts();

    const Options& options_;
    Session& session_;
    ui::ScreenStack& stack_;
    const ComfortSettings& settings_;
    ui::ComfortLayer layer_{};
    std::shared_ptr<const render::FontSet> fonts_{};
    std::int32_t width_ = 640;              // of the last drawn picture: the map's panel sits at its right border
    const ui::Screen* last_top_ = nullptr;  // the tooltip belongs to this screen
    std::shared_ptr<const save::SaveFile> colonies_of_{};
    std::optional<sim::ColoniesListView> colonies_{};
    const ui::Screen* marked_map_ = nullptr;  // the map that has the marks of this state
    std::shared_ptr<const save::SaveFile> marked_save_{};
    std::filesystem::path load_now_{};                // a quick load the player confirmed: done at the next tick
    std::optional<std::uint16_t> last_colony_{};      // where Tab was last
    std::optional<std::uint16_t> last_fleet_star_{};  // where Shift + Tab was last
};

}  // namespace openmoo2::app
