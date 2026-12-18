// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The comforts of the running program (#234, docs/design/comfort-features.md): what the keys of ui/comfort_keys.hpp do
// with the session and the screen stack, and the layer with the messages drawn over the screens. Nothing here changes
// a rule, a random draw or what a save holds: every action is one the player could do with the mouse. Remake mode
// only: with the settings of Classic (ComfortFeatures::none) every function leaves the event to the screens.
#include <cstddef>
#include <memory>
#include <string>
#include <string_view>

#include "openmoo2/app/app.hpp"
#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/ui/comfort_keys.hpp"
#include "openmoo2/ui/comfort_layer.hpp"
#include "openmoo2/ui/screen_stack.hpp"

namespace openmoo2::app {

class Comforts {
public:
    // All four outlive the object; `settings` are the effective ones (effective_comfort_settings), read at every event.
    Comforts(const Options& options, Session& session, ui::ScreenStack& stack, const ComfortSettings& settings);

    // True when the key press was a comfort's key; the screens must not get it then.
    bool key(const ui::InputEvent& event);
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
    void message(std::string_view english, std::string_view german);
    // The fonts of the player's data with composed umlauts; null when no data is open.
    std::shared_ptr<const render::FontSet> fonts();

    const Options& options_;
    Session& session_;
    ui::ScreenStack& stack_;
    const ComfortSettings& settings_;
    ui::ComfortLayer layer_{};
    std::shared_ptr<const render::FontSet> fonts_{};
};

}  // namespace openmoo2::app
