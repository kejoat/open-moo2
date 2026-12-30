// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Watching a recorded game (#300, docs/design/replay.md): the galaxy map of the replay with a bar of its own over the
// map's buttons. Nothing of the map below can be clicked. Remake only.
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "openmoo2/app/replay_player.hpp"
#include "openmoo2/core/key_bindings.hpp"
#include "openmoo2/ui/live_language.hpp"
#include "openmoo2/ui/map_layout.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/replay_bar.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::app {

// The buttons under the replay.
enum class ReplayButton : std::uint8_t { play, back_ten, back, forward, forward_ten, speed, view, leave };
inline constexpr std::size_t kReplayButtons = 8;
inline constexpr int kReplaySpeeds = 3;
inline constexpr int kReplayViewAll = -1;

// What a key press does in the replay; nullopt = nothing. The key that opened it on the map (it arrives here as V, also
// the player's own one) leaves while the game runs and changes the view after its end, once for each press (#2428).
[[nodiscard]] std::optional<ReplayButton> replay_key(const ui::InputEvent& event, bool game_over) noexcept;
// The speed the key "-" leads to, one step slower and never round (#2566); nullopt = another key.
[[nodiscard]] std::optional<int> replay_slower(const ui::InputEvent& event, int speed) noexcept;
// The name of the player's key that leaves the replay, or changes the view after the end; empty = none does.
[[nodiscard]] std::string replay_leaving_key(const KeyBindings& keys, Language language);

// The replay screen over the running game, or a box that says why the game cannot be watched.
[[nodiscard]] ui::Transition open_replay(Session& session);

// Shows a recorded game turn by turn.
class ReplayScreen final : public ui::Screen {
public:
    // Of the running game; the error is a sentence for the player.
    [[nodiscard]] static Expected<std::unique_ptr<ReplayScreen>, std::string> open(const Session& running);

    [[nodiscard]] std::string_view name() const noexcept override { return "replay"; }
    // Space stops and goes on.
    [[nodiscard]] std::optional<std::size_t> stepped_line() const override { return 0; }
    [[nodiscard]] bool wide() const noexcept override { return true; }
    // As large as the map it shows.
    [[nodiscard]] render::Size largest_canvas() const noexcept override { return ui::kMapLargestCanvas; }
    ui::Transition handle(const ui::InputEvent& event) override;
    ui::Transition tick() override;
    void draw(ui::Surface& surface) override;
    void press_lost() override { row_.let_go(); }

    [[nodiscard]] ReplayPlayer& player() noexcept { return *player_; }
    [[nodiscard]] bool playing() const noexcept { return playing_; }
    [[nodiscard]] int speed() const noexcept { return speed_; }
    // The empire shown, or kReplayViewAll (the whole map, only after the game's end).
    [[nodiscard]] int view() const noexcept { return view_; }
    // The line above the buttons.
    [[nodiscard]] std::string status() const;
    [[nodiscard]] render::Rect button(ReplayButton b) const;
    [[nodiscard]] std::string label(ReplayButton b) const;
    // What the pointer reads on the view and on Leave, with the player's own key; empty elsewhere.
    [[nodiscard]] std::string tooltip(render::Point at, const KeyBindings& keys) const;
    // The map below the bar, null when it could not be built.
    [[nodiscard]] ui::Screen* map() const noexcept { return map_.get(); }
    void press(ReplayButton b);

private:
    ReplayScreen(std::unique_ptr<ReplayPlayer> player, std::shared_ptr<const ui::MetalArt> art, std::uint16_t viewer);
    void refresh();
    void renew_buttons();  // which of them can be pressed now
    [[nodiscard]] bool enabled(ReplayButton b) const;
    void look_at_language();  // the words follow the player's choice while the window is open (#1296)
    // A sentence of the player that nobody has read yet, as a box; stay() without one.
    ui::Transition tell();
    // Sets out for a turn; a long way is played on by tick(), so that the window answers.
    void travel(std::size_t turn);
    void arrived();
    void canvas_changed() override;

    std::unique_ptr<ReplayPlayer> player_;
    std::shared_ptr<const ui::MetalArt> art_;
    std::unique_ptr<ui::Screen> map_{};
    int view_ = 0;
    int empires_ = 1;
    int speed_ = 0;
    int ticks_ = 0;
    bool playing_ = false;
    bool on_the_way_ = false;  // to player_->target()
    bool leaving_ = false;
    bool notice_told_ = false;  // the sentence before the start was shown
    std::string told_{};        // the last stop that was told in a box
    ui::ReplayBarPlaces places_{};
    ui::PixelImage bar_{};  // the metal of the bar at this canvas, made at the first drawing
    ui::ButtonRow row_;
    ui::LiveLanguage language_;
};

}  // namespace openmoo2::app
