// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The comfort settings screen (#161, docs/design/settings.md): a remake-only screen in the remake's own style (no
// pictures of the original: a dark panel, the game's fonts, own palette). Modern presentation only. The pure parts
// (rows, steps, hit tests) are free functions so tests need no window.
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string_view>

#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::ui {

// The rows, top to bottom, then the two buttons. Keyboard focus walks this order.
enum class SettingsRow : std::uint8_t {
    music_volume,
    effects_volume,
    voice_volume,
    fade_speed,
    animation_speed,
    skip_intro,
    auto_save_every_turn,
    video_letterbox,
    ship_initiative,  // tactical battles in falling initiative (a game setting of the original)
    overlay_scan_range,
    overlay_colony_badges,
    overlay_fleet_ships,
    overlay_arrivals,
    overlay_list_growth,
    widescreen,  // choice: off / crisp / fill (#164)
    language,    // choice: English / German (#194)
    defaults,    // button: back to the original's values
    more,        // button: the page of the comforts and the further overlays (#234, ui/comforts_screen.hpp)
    close,       // button: save and leave
};
inline constexpr int kSettingsRowCount = 18;
inline constexpr int kSettingsVolumeStep = 10;

struct SettingsChoice {
    int value;
    std::string_view label;
};
inline constexpr std::array<SettingsChoice, 4> kFadeChoices{{{0, "Off"}, {50, "Slow"}, {100, "Normal"}, {200, "Fast"}}};
inline constexpr std::array<SettingsChoice, 4> kAnimationChoices{
    {{50, "Slow"}, {100, "Normal"}, {150, "Fast"}, {200, "Faster"}}};

// Layout in screen pixels.
inline constexpr render::Rect kSettingsPanel{100, 14, 440, 452};
[[nodiscard]] render::Rect settings_row_rect(SettingsRow row) noexcept;         // the band of the row (or the button)
[[nodiscard]] render::Rect settings_volume_track() noexcept;                    // x range of the sliders (same for all)
[[nodiscard]] render::Rect settings_choice_rect(std::size_t index) noexcept;    // the index-th choice segment
[[nodiscard]] render::Rect settings_language_rect(std::size_t index) noexcept;  // 0 = English, 1 = German

// Steps the row's value one step down (-1) or up (+1): volumes by 10, choices to the next listed value (a hand-edited
// value in between steps to the next listed one in that direction), booleans switch. False when nothing changed.
bool settings_step(ComfortSettings& values, SettingsRow row, int direction) noexcept;
// The row or button under a screen pixel, or none.
[[nodiscard]] std::optional<SettingsRow> settings_row_at(render::Point at) noexcept;
// A left click at `at`: sets a slider to the clicked position, picks a clicked choice, switches a clicked box. False
// when nothing changed (buttons are handled by the screen).
bool settings_click(ComfortSettings& values, render::Point at) noexcept;

// Called with the values after every change (final = false) and when the screen closes (final = true).
using SettingsHandler = std::function<void(const ComfortSettings& values, bool final)>;

class SettingsScreen final : public Screen {
public:
    SettingsScreen(std::shared_ptr<const render::FontSet> fonts, ComfortSettings initial, SettingsHandler handler);

    [[nodiscard]] std::string_view name() const noexcept override { return "settings"; }
    Transition handle(const InputEvent& event) override;
    void draw(Surface& surface) override;

    [[nodiscard]] const ComfortSettings& values() const noexcept { return values_; }
    [[nodiscard]] SettingsRow selected() const noexcept { return selected_; }

private:
    Transition close();
    Transition open_more();
    void changed();
    // The original's values for everything on the screen; the language and the remembered rule choice stay.
    void reset_to_defaults();

    std::shared_ptr<const render::FontSet> fonts_;
    ComfortSettings values_;
    SettingsHandler handler_;
    SettingsRow selected_ = SettingsRow::music_volume;
    bool dragging_ = false;  // a volume slider is being dragged with the left button
};

}  // namespace openmoo2::ui
