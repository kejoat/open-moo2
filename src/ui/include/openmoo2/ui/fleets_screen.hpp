// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The fleets screen (issues #153, #248), Classic presentation: what the original draws, in its order
// (docs/re/fleets-screen.md): the background picture, the line and the data panel of what the pointer is on, the small
// star map with the fleet icons and the trip lines, the grid of the ships of one fleet (four columns, five rows, a
// scroll bar for more), the buttons in their lit or dimmed state and the ship-colour palette. Orders (move, scrap,
// relocate) go out as simulation commands through FleetsHooks; without hooks the screen only shows.
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/fleets_view.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/fleet_marks.hpp"
#include "openmoo2/ui/fleets_panel.hpp"
#include "openmoo2/ui/live_language.hpp"
#include "openmoo2/ui/pass_clock.hpp"
#include "openmoo2/ui/screen.hpp"
#include "openmoo2/ui/scroll_bar.hpp"
#include "openmoo2/ui/wide_fleets.hpp"

namespace openmoo2::ui {

// Positions of the Classic fleets screen (640x480), the original's coordinates.
inline constexpr render::Rect kFleetsMapBox{15, 52, 305, 182};  // the small star map (the stars are clipped to it)
inline constexpr std::int32_t kFleetsGridColumns = 4;
inline constexpr std::int32_t kFleetsGridRows = 5;
inline constexpr std::int32_t kFleetsGridShips = kFleetsGridColumns * kFleetsGridRows;  // FleetsLayout: more when wide
inline constexpr std::int32_t kFleetsCellLeft = 347;  // top-left of the first grid cell
inline constexpr std::int32_t kFleetsCellTop = 53;
inline constexpr std::int32_t kFleetsCellStepX = 62;
inline constexpr std::int32_t kFleetsCellStepY = 60;
inline constexpr std::int32_t kFleetsCellSize = 57;  // a ship picture is centred in a 57 x 57 cell
inline constexpr render::Point kFleetsAllAt{348, 380};
inline constexpr render::Point kFleetsRelocateAt{441, 380};
inline constexpr render::Point kFleetsScrapAt{549, 380};
inline constexpr render::Point kFleetsLeadersAt{342, 430};
inline constexpr render::Point kFleetsReturnAt{556, 430};
inline constexpr render::Point kFleetsSupportAt{425, 435};
inline constexpr render::Point kFleetsCombatAt{487, 435};
inline constexpr render::Point kFleetsUpAt{606, 59};
inline constexpr render::Point kFleetsDownAt{605, 325};
inline constexpr render::Point kFleetsThumbAt{605, 86};
inline constexpr std::int32_t kFleetsTrack = 234;                              // the scroll track's length
inline constexpr render::Rect kFleetsBarField{605, 86, 15, kFleetsTrack + 1};  // its mouse field
inline constexpr render::Point kFleetsPrevAt{19, 249};
inline constexpr render::Point kFleetsNextAt{283, 249};
inline constexpr auto kFleetsSmallPictures = static_cast<std::size_t>(sim::kPictureNumbers);  // FleetSight::picture
inline constexpr std::size_t kFleetsSmallFrames = 11;

// Where the small star map sits and how it scales: the fleets screen and the leaders screen's ship page draw the same
// icons on maps of their own size (the divisors are 506000 / width and 400000 / height, docs/re/fleets-screen.md).
struct FleetsMapLayout {
    render::Rect box{};
    std::int32_t divisor_x = 0;
    std::int32_t divisor_y = 0;
};
inline constexpr FleetsMapLayout kFleetsMapLayout{kFleetsMapBox, 506000 / 305, 400000 / 182};

// The mouse field of a star on such a map, 12 x 13 pixels around the star's place `x`, `y` in the galaxy. Its scale
// differs a little from the marker's, as in the original.
[[nodiscard]] render::Rect small_map_star_field(const FleetsMapLayout& map, std::int32_t map_scale, std::int32_t x,
                                                std::int32_t y);
// Which of the stars' fields has the pointer, -1 none. Where they overlap the original takes the first one of its
// table (`first_counts`), the Remake the star whose middle is nearest: its galaxies can be much more crowded.
[[nodiscard]] std::int32_t star_field_at(std::span<const render::Rect> fields, render::Point at, bool first_counts);

// The pictures and texts of the fleets screen.
struct FleetsArt {
    formats::Vga6Palette base_palette{};  // FONTS.LBX palette 0
    std::shared_ptr<const formats::PaletteEntry> pointer_images{};
    std::array<formats::BlendColour, formats::kFontBlendCount> blend_colours{};
    std::shared_ptr<const render::Sprite> background{};
    std::shared_ptr<const render::Sprite> dim_all{}, dim_relocate{}, dim_scrap{}, dim_leaders{};
    // The second frames of FLEET.LBX 2..12 (entry - 2): the buttons held down.
    std::array<std::shared_ptr<const render::Sprite>, 11> pressed{};
    std::shared_ptr<const render::Sprite> relocate_on{};                       // RELOCATE while the mode is on
    std::array<std::shared_ptr<const render::Sprite>, 2> support{}, combat{};  // frames: off, on
    std::shared_ptr<const render::Sprite> scanned_box{}, selected_box{};
    std::shared_ptr<const render::Sprite> thumb{};
    std::array<std::shared_ptr<const render::Sprite>, sim::kPictureNumbers> map_stars{};  // 5 x 5 markers
    // [picture][frame] of the small fleet icons.
    std::array<std::array<std::shared_ptr<const render::Sprite>, kFleetsSmallFrames>, kFleetsSmallPictures>
        small_icons{};
    // Ship pictures by SHIPS.LBX entry (colour block x 50 + picture) and the palette part of each colour block.
    std::map<std::size_t, std::shared_ptr<const render::Sprite>> ships{};
    std::array<std::optional<formats::PalettePart>, sim::kPictureNumbers> ship_palettes{};  // by picture number
    bool new_colours = false;  // shows an empire beyond the eighth: the palette gets its colours
    std::map<std::uint8_t, std::shared_ptr<const render::Sprite>> portraits{};  // of the ships' officers, by number
    FleetsTexts texts{};
};

// Whether a star or a fleet of the small map belongs to an empire beyond the eighth.
[[nodiscard]] bool fleets_show_new_colours(const sim::FleetsView& view) noexcept;
// Loads the art for `view`. Errors name the archive, the entry and the problem.
[[nodiscard]] Expected<std::shared_ptr<const FleetsArt>, std::string> load_fleets_art(Assets& assets,
                                                                                      const sim::FleetsView& view);

// What a click on a star does (docs/re/fleets-screen.md "Relocation").
enum class FleetsMode : std::uint8_t {
    orders,        // the selected ships go there
    relocate,      // RELOCATE: the first click picks the star whose new ships leave, the second their destination
    relocate_all,  // F5: one click sends every relocation of the empire there
};

// What changes while the screen is open (presentation state, not simulation).
struct FleetsState {
    std::int32_t icon = -1;      // the fleet icon whose ships the grid shows, -1 none
    std::int32_t first_row = 0;  // first visible grid row
    ScrollBar bar{.visible = kFleetsGridRows, .track = kFleetsTrack};
    std::int32_t hover_ship = -1;  // index of the ship the pointer was on last (the original keeps it), -1 none
    std::int32_t hover_star = -1;  // the star the line under the map names; kept like the ship
    std::int32_t hover_icon = -1;  // the fleet icon the line under the map describes
    std::vector<bool> selected{};  // per ship of the shown fleet
    bool support = true;           // the two filters: colony, outpost and transport ships ...
    bool combat = true;            // ... and warships
    FleetsMode mode = FleetsMode::orders;
    std::int32_t relocate_from = -1;      // FleetsMode::relocate: the star picked first
    std::optional<sim::MovePlan> plan{};  // the trip of the selected ships to `hover_star`
    std::uint32_t flash_frame = 0;        // frame of the shown fleet's blinking icon on the map
    std::uint32_t line_phase = 0;         // the moving pattern of the lines (0..7)
    bool original_words = true;           // draw_fleets_star_line
};

// The ships of the shown fleet the filters let through, as indexes into it: the grid's cells.
[[nodiscard]] std::vector<std::size_t> fleets_listed(const sim::FleetsView& view, const FleetsState& state);

// The state on entering: the first own fleet shown, scrolled to the top, nothing selected.
[[nodiscard]] FleetsState fleets_initial_state(const sim::FleetsView& view);

// The shown fleet is the viewer's own.
// The bar of a damaged warship (`width` x 5) with its top left corner at `at`: what is left in green, the rest in red.
void draw_damage_bar(Surface& surface, const sim::FleetsShip& ship, render::Point at, std::int32_t width);
[[nodiscard]] bool fleets_shows_own(const sim::FleetsView& view, const FleetsState& state);
// The top-left corner of a grid cell (0..19) at 640 columns.
[[nodiscard]] render::Point fleets_cell_at(std::int32_t cell);
// The field of a star the pointer can hit; the lines end in its middle.
[[nodiscard]] render::Rect fleets_star_field(const sim::FleetsView& view, std::size_t index);

// The map position of a star's marker centre.
[[nodiscard]] render::Point fleets_star_at(const sim::FleetsView& view, std::size_t index);
// The top-left corner of the small icon of fleet `icon` on the map (docs/re/fleets-screen.md "Small icons").
[[nodiscard]] render::Point fleets_icon_at(const sim::FleetsView& view, const FleetsArt& art, std::size_t icon,
                                           const FleetsMapLayout& layout = kFleetsMapLayout);
// The field of that icon the pointer can hit: a pixel wider and higher than the picture, empty without a picture.
[[nodiscard]] render::Rect fleets_icon_field(const sim::FleetsView& view, const FleetsArt& art, std::size_t icon,
                                             const FleetsMapLayout& layout = kFleetsMapLayout);

// The courses of the fleets on their way on a small map: dashed lines from the icon to the star, the viewer's green,
// the others' red where the view names their destination. `phase` 0..7 moves the pattern.
void fleets_draw_courses(Surface& surface, const FleetsArt& art, const sim::FleetsView& view,
                         const FleetsMapLayout& layout, std::uint32_t phase);

// The fleet icons of the small map, the last of the list first, then the icon of fleet `shown` (-1 none) again in the
// frame `flash_frame` (it blinks).
void fleets_draw_small_icons(Surface& surface, const FleetsArt& art, const sim::FleetsView& view,
                             const FleetsMapLayout& layout, std::int32_t shown, std::uint32_t flash_frame,
                             bool icons_first = true);

// One ship picture centred in the grid cell whose top-left corner is `cell`.
void fleets_draw_ship(Surface& surface, const FleetsArt& art, const sim::FleetsShip& ship, render::Point cell);

// The palette part of the shown fleet's colour (a viewer's own fleet; colours 192..239).
void fleets_apply_ship_palette(Surface& surface, const FleetsArt& art, const sim::FleetsView& view, std::int32_t icon);

// `wide_background`: the picture in the layout's size; null = the original's.
void draw_fleets(Surface& surface, const FleetsArt& art, const sim::FleetsView& view, const FleetsState& state,
                 const FleetsLayout& layout = {}, const render::Framebuffer8* wide_background = nullptr);

// The screen itself is in fleets_actions.cpp.
// What the screen needs from the app. Everything optional: without a handler the click does nothing.
struct FleetsHooks {
    enum class Box : std::uint8_t { notice, warning };  // the original's box kinds 0 and 3
    // Changes with every order, turn or load: the screen then takes `load`'s new view.
    std::function<std::uint64_t()> revision{};
    std::function<std::optional<std::pair<sim::FleetsView, std::shared_ptr<const FleetsArt>>>()> load{};
    std::function<std::optional<sim::MovePlan>(const std::vector<std::uint16_t>& ships, std::size_t star)> plan{};
    std::function<sim::CommandResult(sim::Command command)> order{};
    std::function<sim::ScrapFacts(const std::vector<std::uint16_t>& ships)> scrap_facts{};
    std::function<sim::RelocationIssue(int from)> relocation_start{};
    // `monster` gets the name of the guardian at the star, when one is there.
    std::function<sim::RelocationIssue(int from, int to, std::string& monster)> relocation_goal{};
    std::function<Transition(Box kind, std::string text)> box{};
    // A YES / NO question; a screen `answer` pushes takes the question's place.
    std::function<Transition(std::string text, std::function<Transition(bool yes)> answer)> ask{};
    std::function<Transition(std::vector<ScrapReport> reports)> reports{};
    std::function<Transition()> leaders{};
    std::function<Transition(std::uint16_t ship)> ship_window{};  // a right click on an own ship
    std::function<void(bool support, bool combat)> filters{};     // the player changed the filters
    // fix.ui.values_in_sentences: the question about the officer of a scrapped ship names him and the ship where the
    // Spanish and Italian sentences want them.
    bool fix_values_in_sentences = true;
    bool fix_scrap_message = true;   // fix.ui.scrap_message: no message without a technology, each named once
    bool fix_scroll_bar = true;      // fix.ui.fleet_scroll_bar: right after another fleet, too
    bool original_fields = false;    // Classic: of two stars close together the first of the table takes the pointer
    bool black_hole_first = false;   // Classic: a click on a black hole is refused also when no ship is marked (#1776)
    bool names_unknown_star = true;  // Classic: the box about a black hole names the goal also when nobody knows it
    bool english_joint = true;       // the same box joins text and goal with the program's "to"; else the goal is first
    bool fix_relocate_all = true;    // fix.ui.relocate_unexplored: F5 refuses what the RELOCATE button refuses
};

// The fleets screen: scan fleets and stars, mark ships, move, relocate and scrap.
class FleetsScreen final : public Screen {
public:
    FleetsScreen(sim::FleetsView view, std::shared_ptr<const FleetsArt> art, FleetsHooks hooks = {});

    [[nodiscard]] std::string_view name() const noexcept override { return "fleets"; }
    [[nodiscard]] ScreenHelp help() const override;
    [[nodiscard]] bool wide() const noexcept override { return true; }
    [[nodiscard]] render::Size largest_canvas() const noexcept override { return kLargestListCanvas; }
    // By the largest fleet: the player goes from one to the other.
    [[nodiscard]] bool shows_more(render::Size canvas, render::Size than) const override;
    [[nodiscard]] const FleetsLayout& layout() const noexcept { return layout_; }
    Transition handle(const InputEvent& event) override;
    // Classic: a ship is marked at the press, the scroll bar follows the button.
    [[nodiscard]] PressUse press_use(render::Point at, MouseButton button) const override;
    void press_lost() override {
        drag_.reset();
        bar_hold_.let_go();
    }
    [[nodiscard]] KeyUse original_key_use(const InputEvent& key) const override {
        return key.key == Key::enter ? KeyUse::click : KeyUse::own;
    }
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override;
    // The ships in sight, the buttons, and the stars while a click on one does something, else the fleets of the map.
    [[nodiscard]] MarkFields mark_fields() const override;
    // A star means something else in each mode, and once the first star of a relocation is picked.
    [[nodiscard]] std::int64_t shown_page() const override {
        return static_cast<std::int64_t>(state_.mode) * 65536 + state_.relocate_from;
    }
    // While relocations are ordered a right click on the map ends one, or the mode: it explains nothing.
    [[nodiscard]] bool left_by_right_click(render::Point at) const override {
        return state_.mode == FleetsMode::relocate && kFleetsMapBox.contains(at);
    }
    std::int32_t scroll_list(std::int32_t lines) override;
    Transition tick() override;
    [[nodiscard]] bool drag_from(render::Point /*press*/) const override {
        return bar_hold_.held() || drag_.has_value();
    }
    void other_opens() override { drag_.reset(); }  // its release goes there: no more marks by the pointer
    void draw(Surface& surface) override;
    [[nodiscard]] int pointer_cursor(render::Point at) const noexcept override;
    [[nodiscard]] ClickSound click_sound(render::Point at) const override;
    [[nodiscard]] ClickSound key_sound(const InputEvent& event) const override;

    [[nodiscard]] const FleetsState& state() const noexcept { return state_; }
    [[nodiscard]] const sim::FleetsView& view() const noexcept { return view_; }
    // The filters of the last visit: they outlast the screen (both on in a new game).
    void set_filters(bool support, bool combat);
    // The figures of the shown fleet (OverlaySettings::fleet_figures), read at every drawing; null = none.
    void set_overlays(const OverlaySettings* settings, Language language);
    [[nodiscard]] std::vector<std::uint16_t> selected_slots() const;
    // The keys of #296: false when the ships take no orders now or none fits.
    bool mark(FleetMark what);
    // The marked ships go to the star, as after a click on it.
    Transition send_to(std::size_t star);

private:
    OpeningCount entries_{};
    enum class After : std::uint8_t { nothing, move, scrap };  // what the next new view follows

    // State changes: taking new data, showing fleets, filters, scrolling, scanning.
    void canvas_changed() override;
    void refresh();
    void show_icon(std::int32_t icon);
    void next_fleet(std::int32_t step);
    void next_fleet_by_arrow(std::int32_t step);
    void toggle_filter(bool support);
    void scroll(std::int32_t rows);
    void bar_moved(std::int32_t row);  // the scroll bar was at `row`: the list follows it
    bool hold_bar(const InputEvent& event);
    void scan(render::Point at);
    void plan_trip();
    [[nodiscard]] bool own_fleet() const;
    [[nodiscard]] bool all_lit() const;
    [[nodiscard]] bool scrap_lit() const;
    [[nodiscard]] bool scrolls() const;
    [[nodiscard]] std::int32_t cell_at(render::Point at) const;  // index of the ship in the fleet, -1 none
    [[nodiscard]] std::int32_t star_at(render::Point at) const;
    [[nodiscard]] std::int32_t icon_at(render::Point at) const;
    [[nodiscard]] std::optional<render::Rect> icon_spot(std::size_t icon) const;  // none: it lies wholly under others
    // Input and the orders with their questions and messages.
    Transition press(const InputEvent& event);
    Transition click(render::Point at);
    Transition click_star(std::size_t star);
    Transition pick_relocation(int star);
    Transition finish_relocation(int from, int to, bool lane_blocked);
    [[nodiscard]] bool order_relocation(int from, int to);  // false when the game refuses
    Transition cancel_relocation(int star);
    Transition relocate_all(int star);
    void set_mode(FleetsMode mode);
    Transition scrap();
    Transition ask_next(const std::vector<std::string>& questions, std::size_t k,
                        const std::vector<std::uint16_t>& ships);
    Transition do_scrap(const std::vector<std::uint16_t>& ships);
    Transition open_leaders();
    Transition box(FleetsHooks::Box kind, std::string text) const;

    sim::FleetsView view_;
    std::shared_ptr<const FleetsArt> art_;
    FleetsHooks hooks_{};
    FleetsState state_{};
    BarHold bar_hold_{};
    std::uint64_t revision_ = 0;
    After after_ = After::nothing;
    const OverlaySettings* overlays_ = nullptr;
    LiveLanguage language_{};
    FleetsLayout layout_{};
    render::Framebuffer8 wide_background_{};
    PassClock passes_{};          // the original steps the blinking icon and the lines once a timer tick
    std::int32_t pointed_ = -1;   // the ship the pointer is on now (`hover_ship` keeps the last one)
    std::optional<bool> drag_{};  // the mark the held left button gives every ship it crosses
};

}  // namespace openmoo2::ui
