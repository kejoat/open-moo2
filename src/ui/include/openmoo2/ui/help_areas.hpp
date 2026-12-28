// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The help areas of the original's screens (docs/re/help-areas.md, #258): which part of a screen opens which record of
// the player's help archive on a right click. A screen answers Screen::help() with its table from here; the screen
// stack looks the pointer up before the screen gets the click (as the original does) and opens the help window
// (ui/help_window.hpp).
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "openmoo2/render/geometry.hpp"
#include "openmoo2/ui/box_scale.hpp"

namespace openmoo2::ui {

// One rectangle of a screen's help table with its record.
struct HelpArea {
    std::int16_t record = -1;                     // of the help archive; -1 = not in use
    std::int16_t x1 = 0, y1 = 0, x2 = 0, y2 = 0;  // both corners belong to it
    [[nodiscard]] constexpr bool contains(render::Point p) const noexcept {
        return p.x >= x1 && p.x <= x2 && p.y >= y1 && p.y <= y2;
    }
    friend bool operator==(const HelpArea&, const HelpArea&) = default;
};

// Where the help box stands and the colour of its text: the original decides by the number of the screen below.
enum class HelpLook : std::uint8_t {
    plain,        // the middle of the screen, the first text colour
    map,          // the middle of the galaxy map: the map and the boxes that belong to it
    main_menu,    // these have a text colour of their own
    colony,       // all colony screens
    information,  // the information screen
};

// A screen's help areas; `own` fields keep their click.
struct ScreenHelp {
    std::vector<HelpArea> areas{};
    HelpLook look = HelpLook::plain;
    std::vector<render::Rect> own{};  // places whose right click the screen keeps for itself
    // The record of the first area with the point, none in a place of the screen's own.
    [[nodiscard]] std::optional<std::size_t> record_at(render::Point at) const noexcept;
};

struct FleetPanelLayout;
struct InfoState;
enum class GameMenuPage : std::uint8_t;

// One table per screen, in the coordinates of its 640x480 frame.
namespace help {

// A screen or box with one text for all of it.
[[nodiscard]] ScreenHelp whole_screen(std::int16_t record, HelpLook look = HelpLook::plain);
inline constexpr std::int16_t kTurnSummary = 247;
inline constexpr std::int16_t kRaceReport = 263;
inline constexpr std::int16_t kPlayerAttacked = 558;
inline constexpr std::int16_t kConqueredPeople = 543;
inline constexpr std::int16_t kNewColony = 559;
inline constexpr std::int16_t kTaxRate = 560;
inline constexpr std::int16_t kPlanetChoice = 563;
inline constexpr std::int16_t kFreighters = 660;
inline constexpr std::int16_t kNamePrompt = 675;  // a name: a star over the map, the ruler of a new game
inline constexpr std::int16_t kBannerChoice = 676;
inline constexpr std::int16_t kAudience = 694;  // the whole scene while an answer or a list is open

// The help areas of each screen and its boxes.
[[nodiscard]] ScreenHelp main_menu();
[[nodiscard]] ScreenHelp new_game(int tech_level);  // the three levels of the options screen from 0
[[nodiscard]] ScreenHelp race_select();
[[nodiscard]] ScreenHelp custom_race();
[[nodiscard]] ScreenHelp game_menu(GameMenuPage page, bool over_main_menu);

// The map in canvas coordinates: the plates of the frame move with a larger canvas. `long_bar`: MapLayout::long_bar.
[[nodiscard]] ScreenHelp galaxy_map(render::Size canvas = {640, 480}, bool long_bar = false);
// The same for a box over the map whose own frame starts at the canvas pixel `frame`, and with the fleet box.
[[nodiscard]] ScreenHelp map_popup(render::Size canvas, render::Point frame, const BoxScale& boxes = {},
                                   bool long_bar = false);
[[nodiscard]] ScreenHelp fleet_panel(const FleetPanelLayout& box, render::Size canvas, render::Point frame,
                                     const BoxScale& boxes = {}, bool long_bar = false);

[[nodiscard]] ScreenHelp colony();
[[nodiscard]] ScreenHelp colony_send();
[[nodiscard]] ScreenHelp colonies();
[[nodiscard]] ScreenHelp build();
[[nodiscard]] ScreenHelp refit();
[[nodiscard]] ScreenHelp planets();
// `ships`: how many places of the grid show a ship.
[[nodiscard]] ScreenHelp fleets(std::size_t ships);
// `skill_lines`: of the four shown leaders; the area of a leader starts below them.
[[nodiscard]] ScreenHelp leaders(bool ship_page, std::span<const int> skill_lines, std::size_t ships);
[[nodiscard]] ScreenHelp ship_design(std::size_t weapons, std::size_t specials);
// The replacement boxes of the ship design; `box` is the place of the whole box, outside of it one text tells how to
// leave it. `none`: the row that empties the place, while it is in sight; the rows of the components have no record
// here.
[[nodiscard]] ScreenHelp design_part_box(bool computer, render::Rect box, render::Rect cancel, render::Rect none,
                                         render::Rect components);
[[nodiscard]] ScreenHelp design_special_box(render::Rect box, render::Rect cancel, std::optional<render::Rect> none);
// `low`: the top of the box's lower picture.
[[nodiscard]] ScreenHelp design_weapon_box(render::Rect box, std::int32_t low, bool racks,
                                           std::optional<render::Rect> none);
[[nodiscard]] ScreenHelp races();
[[nodiscard]] ScreenHelp research();
[[nodiscard]] ScreenHelp research_advisor();

// The race statistics have a text for every line of an empire: `picks` are its race values and `at` the place of its
// first line, the next ones stand `pitch` apart.
struct StatisticsHelp {
    render::Point at{};
    std::span<const std::int8_t> picks{};
    std::int32_t pitch = 13;
};
[[nodiscard]] ScreenHelp information(const InfoState& state, std::span<const StatisticsHelp> shown);

[[nodiscard]] ScreenHelp ground_combat();
// The choices of the menu that is open: their records from top to bottom, the first row's top, rows `pitch` apart and
// `height` high.
[[nodiscard]] ScreenHelp audience(std::span<const std::int16_t> choices, std::int32_t top, std::int32_t pitch,
                                  std::int32_t height);
// `lines`: the record of every weapon or special line of the panel (-1 = none), which is that of its technology.
[[nodiscard]] ScreenHelp battle(std::span<const std::int16_t> lines, bool missile_warning);

}  // namespace help
}  // namespace openmoo2::ui
