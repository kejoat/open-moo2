// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The fleet panel of the galaxy map (issue #184, docs/re/fleet-panel.md; verified against captures of the original):
// a click on a fleet icon opens a box with the fleet's ships. The viewer's own ships start marked; a click on a ship
// toggles its mark, ALL marks them all. With ships marked, moving the pointer over a star plans the trip (a dashed line
// on the map, the status line shows the arrival time or the reason the trip is refused) and a click on the star sends
// the marked ships (the `MoveShips` command). CLOSE and Escape close the panel. The extra buttons of the original
// (colonise, outpost, ...) are drawn but do nothing yet.
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/palette.hpp"
#include "openmoo2/formats/picture.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/fleet_panel_view.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/box_drag.hpp"
#include "openmoo2/ui/fleet_marks.hpp"
#include "openmoo2/ui/growing_box.hpp"
#include "openmoo2/ui/screen.hpp"
#include "openmoo2/ui/scroll_bar.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::ui {

inline constexpr std::size_t kPanelSmallMax = 9;  // more ships need the large box with a scroll bar
inline constexpr std::int32_t kPanelColumns = 3;
inline constexpr std::int32_t kPanelRows = 3;     // of the large box
inline constexpr std::int32_t kPanelTrack = 102;  // the length of its scroll track
inline constexpr std::int32_t kPanelCellPitchX = 58;
inline constexpr std::int32_t kPanelCellPitchY = 56;
inline constexpr render::Point kPanelCellAt{15, 38};  // first cell, relative to the box
inline constexpr std::int32_t kPanelButtonHeight = 32;
inline constexpr std::int32_t kPanelNameHeight = 35;
inline constexpr std::int32_t kPanelBottomHeight = 37;

// The extra buttons below CLOSE in the order the original adds and draws them.
enum class PanelButton : std::uint8_t { close, outpost, colonize, engage, transport, attack };

// Where the box and its parts stand.
struct FleetPanelLayout {
    bool large = false;
    std::int32_t rows = 1;                              // grid rows shown (large box: 3)
    std::int32_t grid_h = 56;                           // height of the grid piece
    render::Rect box{};                                 // the whole panel including the buttons
    std::vector<PanelButton> buttons{};                 // close first, then the lit extra buttons in drawing order
    [[nodiscard]] render::Rect title() const noexcept;  // where a press begins to drag the box
    [[nodiscard]] render::Point cell(std::int32_t index) const noexcept;
    [[nodiscard]] render::Rect button(std::size_t k) const noexcept;
    [[nodiscard]] render::Rect all_button() const noexcept;
    [[nodiscard]] render::Rect scroll_up() const noexcept;  // large box only
    [[nodiscard]] render::Rect scroll_down() const noexcept;
    [[nodiscard]] render::Point scroll_bar_at() const noexcept;
    [[nodiscard]] render::Rect scroll_field() const noexcept;  // the bar's mouse field
};

// What the original keeps from panel to panel: the width of the last one (200 before any). Its place on the right side
// takes that width, not its own (docs/re/fleet-panel.md "Opening and closing").
inline constexpr std::int32_t kPanelFirstWidth = 200;

// Where the box goes: the star popup's quadrant rule on the corner of the fleet's icon less 21, pushed against the map
// window's borders (x 22 / 527 - width, y 22 / 421 - height). `last_width` (Classic with the original's behaviour): on
// the right side the left edge is 527 less the width of the panel shown before, then pushed in when the box would
// pass the border; without it the edge is 527 less the box's own width (less 2 for the small box). `side` (Remake): the
// corner it has to stand in, whatever the rule says.
[[nodiscard]] FleetPanelLayout fleet_panel_layout(const sim::FleetPanelView& view, render::Point anchor,
                                                  std::optional<std::int32_t> last_width = std::nullopt,
                                                  std::optional<MapBoxSide> side = std::nullopt);

// The pictures, fonts and strings of the box.
struct FleetPanelArt {
    std::shared_ptr<const render::Sprite> name_small, name_large, grid_small, grid_large, bottom_small, bottom_large;
    std::shared_ptr<const render::Sprite> scroll_bar, selection;
    std::array<std::shared_ptr<const render::Sprite>, 2> all{};  // frames: normal, pressed
    std::shared_ptr<const render::Sprite> arrow_up, arrow_down;  // BUFFER0.LBX 58, 59 (frame 0)
    std::shared_ptr<const render::Sprite> up_pressed, down_pressed;
    // [large][PanelButton][frame]
    std::array<std::array<std::array<std::shared_ptr<const render::Sprite>, 2>, 6>, 2> buttons{};
    std::map<std::size_t, std::shared_ptr<const render::Sprite>> ships{};  // SHIPS.LBX entry -> picture
    std::optional<formats::PalettePart> ship_palette{};                    // the fleet owner's colours, from 192 on
    std::string invaders{};  // the invaders' name for the title of their fleet; no player record holds it
    std::shared_ptr<const render::FontSet> fonts{};
    std::shared_ptr<const formats::StringTable> h_strings{};
};

[[nodiscard]] Expected<std::shared_ptr<const FleetPanelArt>, std::string> load_fleet_panel_art(
    Assets& assets, const sim::FleetPanelView& view, std::uint8_t viewer_colour);

// What the status line says (the string number into the H table and its arguments are chosen by
// `fleet_panel_status`; the text is formatted from the player's own table).
struct PanelStatus {
    std::string text{};
    bool green = true;   // the trip can be ordered (or it just names the place); red = the planner refuses
    bool whole = false;  // Remake: a text too long for the field stands in two lines; the original lets it run over
};
// How the status line is written in its field of `room` columns: the original takes the narrower letter spacing, then
// the next smaller font, until the text is narrower; its smallest writing may still be too wide. With `whole` such a
// text is broken into two lines, and only what does not fit even then ends in dots.
struct PanelStatusFit {
    std::vector<std::string> lines{};
    std::size_t font = 0;
    std::int32_t spacing = 0;
};
[[nodiscard]] PanelStatusFit fit_panel_status(const render::FontSet& fonts, const std::string& text, std::int32_t room,
                                              bool whole);
[[nodiscard]] constexpr std::int32_t panel_status_room(bool large) noexcept {
    return large ? 132 : 112;
}
// A star's name and whether the viewer explored it, for the status line.
struct PanelStar {
    std::string name{};
    bool explored = false;
    bool black_hole = false;  // no goal of a trip: nothing is planned there
    bool unknown = false;     // Remake (#2221): the player does not know its name, so the line says so
};
// The panel's facts of a star of the map's view. Classic names every star, as the original's line does.
[[nodiscard]] PanelStar panel_star(const sim::StarSight& s, bool remake);
// `hover` is the star under the pointer with the planner's answer; none = no star hovered.
[[nodiscard]] PanelStatus fleet_panel_status(const FleetPanelArt& art, const sim::FleetPanelView& view,
                                             const std::vector<PanelStar>& stars, bool any_marked,
                                             std::optional<std::size_t> hover_star,
                                             const std::optional<sim::MovePlan>& plan);

// Whether the trip line is drawn and in which colour (docs/re/fleet-panel.md "Trip line").
enum class TripLineKind : std::uint8_t { none, green, red };
[[nodiscard]] TripLineKind fleet_panel_line(const std::optional<sim::MovePlan>& plan) noexcept;

// What changes while the box is open: marks and scrolling.
struct PanelState {
    std::vector<bool> marked{};
    std::int32_t first_row = 0;  // large box: first visible grid row
    ScrollBar bar{.visible = kPanelRows, .track = kPanelTrack};
    std::int32_t total_rows = 0;  // rows of ships (large box scrolls when above 3)
};

// Draws the box (not the map) for a state; `status` is the status line, `title` the title text.
void draw_fleet_panel(Surface& surface, const FleetPanelArt& art, const sim::FleetPanelView& view,
                      const FleetPanelLayout& layout, const PanelState& state, const PanelStatus& status,
                      const std::string& title);

// The title: "%s Fleet" with the race name of an empire's fleet, the first ship's name for the others.
[[nodiscard]] std::string fleet_panel_title(const FleetPanelArt& art, const sim::FleetPanelView& view);

class FleetPanel;

// A strip of our own beside the box (Remake comforts: exploring ships #301, battle forecast #303).
struct PanelFooter {
    render::Size size{};
    std::function<void(Surface&, render::Rect)> draw{};
    std::function<Transition(FleetPanel& panel)> open{};  // a click on it
};

// What the screen needs from the app. Everything optional; without a handler the panel only marks and closes.
struct FleetPanelHooks {
    // The map star under a canvas point (nullopt when none), the stars' names and explored flags, their screen points.
    std::function<std::optional<std::size_t>(render::Point)> star_at{};
    std::function<std::optional<sim::MovePlan>(const std::vector<std::uint16_t>& ships, std::size_t star)> plan{};
    // Sends the marked ships of `fleet` (all ships in grid order); `unmarked` is the grid place of the first ship that
    // stays. Returns the fleet the panel shows next, with no ship marked; nullopt when the order was refused.
    std::function<std::optional<sim::FleetPanelView>(const std::vector<std::uint16_t>& ships, std::size_t star,
                                                     const std::vector<std::uint16_t>& fleet,
                                                     std::optional<std::size_t> unmarked)>
        order{};
    // The colonise and outpost buttons: what opens in place of the panel.
    std::function<Transition(const FleetPanel& panel, bool outpost)> settle{};
    // The engage, transport and attack buttons; the app reads the marks from the panel and gives it its new view.
    std::function<Transition(FleetPanel& panel, PanelButton button)> war{};
    // Zoom and scroll of the map below (Remake): gets the input outside the box in canvas pixels, true = used.
    std::function<bool(const InputEvent& event)> navigate{};
    // Without a mouse: the stars in sight with the canvas point where a click meets them, the next one that way (the
    // map moves along; no `from` = from the middle of the map; `free` leaves out what the box covers), and which one
    // the map lights up.
    std::function<std::vector<std::pair<std::size_t, render::Point>>()> stars_in_sight{};
    std::function<std::optional<std::size_t>(std::optional<std::size_t> from, MarkStep step,
                                             const std::function<bool(render::Point)>& free)>
        next_star{};
    std::function<void(std::optional<std::size_t> star)> light_star{};
    std::function<bool()> map_dragged{};  // the drag passed to `navigate` has moved the map
    // Input outside the box that belongs to the map below (GalaxyMapScreen::pass_for, canvas pixels).
    std::function<BoxPass(const InputEvent& event)> pass{};
    std::function<bool()> long_bar{};                         // GalaxyMapScreen::long_bar
    std::function<Transition(std::size_t star)> open_star{};  // a star clicked while no ship can be sent there
    std::function<Transition()> reopen{};                     // the panel comes back after the screen that hid it
    // The map draws the planned trip as a dashed line from the fleet icon to the star.
    std::function<void(TripLineKind kind, std::size_t star)> set_line{};
    std::function<void()> closed{};  // the panel is gone (the map's selected fleet ends)
    // A refused order's explanation (the original's message box).
    std::function<Transition(std::string)> message{};
    // A right click on an own ship: the window with its data (ui/ship_window.hpp).
    std::function<Transition(FleetPanel& panel, std::uint16_t ship)> ship_window{};
    std::vector<PanelStar> stars{};
    // Remake comforts: the strip beside the box (asked for again whenever it is needed) and a mark on a ship's cell.
    std::function<std::optional<PanelFooter>(const FleetPanel& panel, std::optional<std::size_t> hover_star)> footer{};
    std::function<void(Surface&, render::Point cell, std::uint16_t ship)> cell_mark{};
    bool whole_status = false;  // Remake: PanelStatus::whole
    // The switch "Mouse wheel scrolls lists"; none = the wheel scrolls the ships.
    const bool* wheel_lists = nullptr;
    // The width of the last panel, shared by the panels of a session (`kPanelFirstWidth` at first); set = the
    // original's place on the right side, none = the fixed place (fix.ui.panel_place).
    std::shared_ptr<std::int32_t> last_width{};
    bool movable = false;   // Classic: the box can be dragged by its title (#986, box_drag.hpp)
    bool whole_bar = true;  // the Remake: the scroll bar of a very large fleet (ScrollBar::whole, #1796)
};

// The fleet box over the galaxy map: mark ships and send them to a star.
class FleetPanel final : public MapBoxScreen {
public:
    FleetPanel(sim::FleetPanelView view, std::shared_ptr<const FleetPanelArt> art, render::Point anchor,
               FleetPanelHooks hooks);

    [[nodiscard]] std::string_view name() const noexcept override { return "fleet-panel"; }
    [[nodiscard]] ScreenHelp help() const override {
        return help::fleet_panel(layout_, whole_picture(), {frame_x(), frame_y()}, box_scale(),
                                 hooks_.long_bar && hooks_.long_bar());
    }
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    Transition handle(const InputEvent& event) override;
    // Classic: a ship is marked at the press, the scroll bar follows the button.
    [[nodiscard]] PressUse press_use(render::Point at, MouseButton button) const override;
    void press_lost() override {
        drag_.let_go();
        bar_hold_.let_go();
    }
    [[nodiscard]] KeyUse original_key_use(const InputEvent& key) const override {
        return key.key == Key::enter ? KeyUse::click : KeyUse::own;
    }
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override;
    // Two areas: the ships with the buttons, and the stars the ships can go to.
    [[nodiscard]] MarkFields mark_fields() const override;
    bool walk_mark(MarkStep step) override;
    std::int32_t scroll_list(std::int32_t lines) override;
    [[nodiscard]] ClickSound click_sound(render::Point at) const override;
    Transition uncovered() override;
    // While the box is dragged the map's background stands still below it (0x84DB2).
    [[nodiscard]] std::optional<LiveBox> live_box() const override {
        return drag_.held() ? std::nullopt : std::optional{LiveBox{.box = layout_.box}};
    }
    [[nodiscard]] bool takes_beside(render::Point at) const override {
        const auto strip = footer_for(std::nullopt);
        return strip && strip->second.contains(at);
    }
    [[nodiscard]] bool holds_map() const noexcept override { return drag_.held(); }
    // The scroll bar, or the map panned from the ground beside the box.
    [[nodiscard]] bool drag_from(render::Point /*press*/) const override {
        return bar_hold_.held() || (map_press_ && hooks_.map_dragged && hooks_.map_dragged());
    }
    void draw(Surface& surface) override;
    void guide_place(const GuideAsk& ask, GuideAnswer& answer) const override;

    [[nodiscard]] const PanelState& state() const noexcept { return state_; }
    [[nodiscard]] const FleetPanelLayout& layout() const noexcept { return layout_; }
    [[nodiscard]] std::vector<std::uint16_t> marked_slots() const;
    [[nodiscard]] const sim::FleetPanelView& view() const noexcept { return view_; }
    [[nodiscard]] std::vector<std::uint16_t> slots() const;  // every ship of the panel in grid order
    // The fleet after an order of the buttons; the marks stay when it still has the same number of ships.
    void show(sim::FleetPanelView view);
    void clear_marks();  // the panel that comes back after an order has no ship marked
    // The panel anew after the ships got orders from outside it (as `reopen`).
    Transition renew() { return hooks_.reopen ? hooks_.reopen() : Transition::stay(); }
    // Where the footer strip is, when there is one.
    [[nodiscard]] std::optional<std::pair<PanelFooter, render::Rect>> footer() const { return footer_for(hover_star_); }
    // The keys of #296: false when the ships take no orders or none fits.
    bool mark(FleetMark what);
    // The marked ships go to the star, as after a click on it (with the same boxes when they cannot).
    Transition send_to(std::size_t star);
    // Keep the place after an order, including a resize since opening.
    [[nodiscard]] render::Point map_anchor() const noexcept { return in_picture(anchor_); }
    [[nodiscard]] render::Point place() const noexcept { return {layout_.box.x, layout_.box.y}; }
    void set_place(render::Point place) noexcept;

private:
    // New ships, closing, the trip plan and the input helpers.
    void set_view(sim::FleetPanelView view);
    [[nodiscard]] FleetPanelLayout layout_at_anchor(std::optional<MapBoxSide> side = std::nullopt) const;
    render::Rect reanchor(render::Point anchor, std::optional<MapBoxSide> side) override;
    [[nodiscard]] render::Point corner() const noexcept override { return place(); }
    Transition close();
    [[nodiscard]] bool takes_orders() const noexcept { return view_.own() && view_.takes_orders; }
    [[nodiscard]] BoxPass pass_of(const InputEvent& event) const;
    void hover(std::optional<std::size_t> star);
    // The strip as it is with the pointer on `star`.
    [[nodiscard]] std::optional<std::pair<PanelFooter, render::Rect>> footer_for(std::optional<std::size_t> star) const;
    // The map below works in canvas pixels, the panel in those of its own frame.
    [[nodiscard]] std::optional<std::size_t> star_under(render::Point at) const;
    [[nodiscard]] std::optional<std::size_t> cell_at(render::Point p) const;  // the ship whose cell is at the point
    bool move_map(const InputEvent& event);
    void scroll(std::int32_t rows);
    bool hold_bar(const InputEvent& event);
    bool pull_aside(const InputEvent& event);
    sim::FleetPanelView view_;
    std::shared_ptr<const FleetPanelArt> art_;
    render::Point anchor_{};
    FleetPanelHooks hooks_{};
    FleetPanelLayout layout_{};
    PanelState state_{};
    BarHold bar_hold_{};
    bool map_press_ = false;  // the last left press went to the map's navigation
    BoxDrag drag_{};
    std::optional<render::Point> place_{};
    bool all_marked_ = false;  // what ALL did last: it marks and unmarks in turn
    std::optional<std::size_t> hover_star_{};
    std::optional<std::size_t> hover_ship_{};  // its name takes the place of the status line
    std::optional<sim::MovePlan> plan_{};
};

}  // namespace openmoo2::ui
