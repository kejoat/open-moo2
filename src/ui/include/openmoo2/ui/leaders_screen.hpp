// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The leaders screen, read-only (issue #151, milestone M3), Classic presentation: what the original draws, in its order
// (docs/re/leaders-screen.md): the viewer's ship officers or colony leaders as four panels (portrait, name, hire cost
// or upkeep, status line, skills with their values), the two page tabs, the star map, the star line of the colony page
// and the buttons. The screen changes nothing: HIRE, POOL, DISMISS and the assignment of a leader are drawn in their
// state but not offered. The star system display and the ship icon grid are drawn since #154 (docs/re/leaders-screen.md
// "Open" lists what is left).
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/sim/leader_rules.hpp"
#include "openmoo2/sim/leaders_screen_view.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/fleets_screen.hpp"
#include "openmoo2/ui/screen.hpp"
#include "openmoo2/ui/star_system_popup.hpp"

namespace openmoo2::ui {

// Positions of the Classic leaders screen (640x480), the original's coordinates.
inline constexpr std::int32_t kLeaderPanelPitch = 109;  // panel s starts at 34 + 109 s
inline constexpr std::int32_t kLeaderPanelTop = 34;
inline constexpr render::Point kLeaderBoxAt{300, 12};  // the page's box picture (ship icon grid / star system display)
inline constexpr render::Rect kLeaderMapBox{306, 235, 318, 169};  // the small star map
inline constexpr FleetsMapLayout kLeaderFleetMap{kLeaderMapBox, 506000 / 318, 400000 / 169};
inline constexpr render::Point kLeaderGridAt{302,
                                             19};  // top-left of the first grid cell (5 columns of 62, 3 rows of 60)
inline constexpr std::int32_t kLeaderGridColumns = 5;
inline constexpr std::int32_t kLeaderGridRows = 3;
inline constexpr render::Point kLeaderColonyTabAt{7, 10};
inline constexpr render::Point kLeaderShipTabAt{160, 10};
inline constexpr render::Point kLeaderHireAt{313, 441};
inline constexpr render::Point kLeaderPoolAt{388, 441};
inline constexpr render::Point kLeaderDismissAt{463, 441};
inline constexpr render::Point kLeaderReturnAt{538, 441};
inline constexpr render::Point kLeaderPrevAt{327, 205};
inline constexpr render::Point kLeaderNextAt{568, 205};
inline constexpr render::Point kLeaderStarLineAt{466, 210};  // centre x and top of the star line of the colony page
inline constexpr render::Point kLeaderScanLineAt{466,
                                                 418};  // centre x and top of the scanned star's line under the map

// Texts the screen needs from the player's data: the E and H string tables.
struct LeadersTexts {
    std::shared_ptr<const formats::StringTable> e{};
    std::shared_ptr<const formats::StringTable> h{};

    [[nodiscard]] std::string e_string(std::size_t number) const;
    [[nodiscard]] std::string h_string(std::size_t number) const;
};

struct LeadersArt {
    formats::Vga6Palette base_palette{};
    std::shared_ptr<const formats::PaletteEntry> pointer_images{};
    std::array<formats::BlendColour, formats::kFontBlendCount> blend_colours{};
    std::shared_ptr<const render::Sprite> background{};                 // OFFICER.LBX 0
    std::shared_ptr<const render::Sprite> fleet_box{};                  // 1
    std::shared_ptr<const render::Sprite> colony_box{};                 // 2
    std::array<std::shared_ptr<const render::Sprite>, 2> colony_tab{};  // frames: normal, chosen
    std::array<std::shared_ptr<const render::Sprite>, 2> ship_tab{};
    std::shared_ptr<const render::Sprite> prev{};
    std::shared_ptr<const render::Sprite> next{};
    std::shared_ptr<const render::Sprite> hire{};
    std::shared_ptr<const render::Sprite> pool{};
    std::shared_ptr<const render::Sprite> dismiss{};
    std::shared_ptr<const render::Sprite> return_button{};
    std::shared_ptr<const render::Sprite> dull_hire{};
    std::shared_ptr<const render::Sprite> dull_pool{};
    std::shared_ptr<const render::Sprite> dull_dismiss{};
    std::map<std::size_t, std::shared_ptr<const render::Sprite>> portraits{};       // by record
    std::map<std::size_t, std::shared_ptr<const render::Sprite>> dark_portraits{};  // by record
    std::array<std::shared_ptr<const render::Sprite>, 27> skill_icons{};
    std::array<std::shared_ptr<const render::Sprite>, 11> map_stars{};
    // The system displays of the colony page by star number (docs/re/leaders-screen.md "System display").
    std::map<std::uint16_t, std::shared_ptr<const StarSystemPopupArt>> systems{};
    std::shared_ptr<const FleetsArt> fleets{};  // the ship page: ship pictures and small fleet icons
    std::shared_ptr<const render::FontSet> fonts{};
    LeadersTexts texts{};
    sim::LeaderRules rules{};
};

// Loads the art for `view`. Errors name the archive, the entry and the problem.
[[nodiscard]] Expected<std::shared_ptr<const LeadersArt>, std::string> load_leaders_art(Assets& assets,
                                                                                        const sim::LeadersView& view,
                                                                                        const sim::LeaderRules& rules);

// What changes while the screen is open (presentation state, not simulation).
struct LeadersState {
    std::size_t page = 1;            // 0 ship officers, 1 colony leaders (the original starts on the colony page)
    std::int16_t star = -1;          // the star the colony page shows
    std::int32_t hover = -1;         // the panel under the pointer, -1 none
    std::int16_t chosen = -1;        // the chosen star (its box flashes while it is also the displayed one), -1 none
    std::int32_t scanned = -1;       // the star the pointer was last on (it keeps it when the pointer leaves), -1 none
    std::int32_t fleet_icon = -1;    // the ship page: the fleet icon whose ships the grid shows, -1 none
    std::int32_t first_row = 0;      // the ship page: first visible row of the grid
    std::uint32_t fleet_flash = 0;   // frame of the shown fleet's blinking icon on the map
    std::int32_t flash = 2;          // the chosen star box's colour step (the original's flash value, 2 on entering)
    std::int32_t flash_incr = 0;     // passes since the last change of direction (0..24)
    std::int32_t flash_dir = 1;      // +1 or -1
    std::uint32_t system_frame = 0;  // the system display's planet rotation counter (the original's global counter)
    PopupHover system_hover{};       // the planet under the pointer and the bracket frame
};

[[nodiscard]] LeadersState leaders_initial_state(const sim::LeadersView& view);

// The flash of the chosen star's box after one drawn pass (docs/re/leaders-screen.md "Flash"): the counter grows by
// one; at 25 it turns the direction round and starts again from 0; the value steps by the direction at every fifth.
void leaders_advance_flash(LeadersState& state) noexcept;

// Draws the whole screen (separate from the screen class so tests and the comparison with captures can call it).
void draw_leaders(Surface& surface, const LeadersArt& art, const sim::LeadersView& view, const LeadersState& state);

class LeadersScreen final : public Screen {
public:
    LeadersScreen(sim::LeadersView view, std::shared_ptr<const LeadersArt> art);

    [[nodiscard]] std::string_view name() const noexcept override { return "leaders"; }
    Transition handle(const InputEvent& event) override;
    void draw(Surface& surface) override;

    [[nodiscard]] const LeadersState& state() const noexcept { return state_; }
    // For the pixel tests: the rotation counter of the system display (a capture shows any value).
    void set_system_frame(std::uint32_t frame) noexcept {
        state_.system_frame = frame;
        state_.fleet_flash = frame;
    }
    // Shows the system of a star of the viewer (as a click on its marker does; for the pixel tests).
    void show_star(std::int16_t star) noexcept {
        state_.star = star;
        state_.chosen = star;
    }

private:
    sim::LeadersView view_;
    std::shared_ptr<const LeadersArt> art_;
    LeadersState state_{};
};

}  // namespace openmoo2::ui
