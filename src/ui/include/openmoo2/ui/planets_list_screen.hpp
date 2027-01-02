// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The planets list screen, read-only (issue #133, milestone M3), Classic presentation: what the original draws, in its
// order (docs/re/planets-list.md): the background picture with the column headings, per row the planet picture and its
// name, climate, gravity, minerals and size texts, the small star map, the scroll bar, the sort priority buttons, the
// five display restrictions, the two SEND buttons and RETURN. SEND COLONY SHIP and SEND OUTPOST SHIP send the colonise
// order (#146, #204 through the handler the app installs); the sort buttons, the restrictions and the scrolling work as
// in the original.
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/sim/planets_list_view.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/frame_bar.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/pass_clock.hpp"
#include "openmoo2/ui/screen.hpp"
#include "openmoo2/ui/scroll_bar.hpp"
#include "openmoo2/ui/wide_lists.hpp"

namespace openmoo2::ui {

// Positions of the Classic planets list (640x480), the original's coordinates.
inline constexpr std::size_t kPlanetRows = 8;
// The rows' vertical offsets from the first one (row r starts at kPlanetRowTop + delta[r]); the last entry ends the
// table (the clip of the last row reaches to it).
inline constexpr std::array<std::int32_t, kPlanetRows + 1> kPlanetRowDelta{0, 55, 109, 164, 219, 274, 329, 383, 479};
inline constexpr std::int32_t kPlanetRowTop = 39;
inline constexpr std::int32_t kPlanetFieldLeft = 18;  // mouse field of a row: x 18..414, y 36 + delta .. 86 + delta
inline constexpr std::int32_t kPlanetFieldRight = 414;
inline constexpr std::int32_t kPlanetFieldTop = 36;
inline constexpr std::int32_t kPlanetFieldBottom = 86;
inline constexpr std::int32_t kPlanetTrackTop = 38;  // the scroll thumb's track: 407 pixels from here
inline constexpr std::int32_t kPlanetTrackLength = 407;
inline constexpr std::int32_t kPlanetVisible = 8;
inline constexpr std::array<std::int32_t, sim::kPlanetsSortCount> kPlanetSortX{441, 501, 567};
inline constexpr std::int32_t kPlanetSortY = 200;
inline constexpr std::size_t kPlanetFilterCount = 5;
inline constexpr std::array<std::int32_t, kPlanetFilterCount> kPlanetFilterY{266, 289, 312, 335, 358};
inline constexpr std::int32_t kPlanetFilterX = 441;
inline constexpr render::Point kPlanetColonyButtonAt{454, 386};
inline constexpr render::Point kPlanetOutpostButtonAt{454, 413};
inline constexpr render::Point kPlanetReturnAt{454, 440};
inline constexpr render::Point kPlanetUpAt{422, 16};
inline constexpr render::Point kPlanetDownAt{421, 448};
inline constexpr render::Point kPlanetTrackAt{421, 37};
inline constexpr render::Rect kPlanetBarField{418, 37, 16, 408};  // the mouse field of the scroll bar
inline constexpr render::Point kPlanetFrameBarAt{418, 12};        // the corner of the bar in the frame (Remake, #2986)
inline constexpr render::Rect kPlanetMapBox{443, 17, 180, 116};   // the small star map
inline constexpr render::Point kPlanetScanTextAt{533,
                                                 143};  // the star name line under the map: centre x, top of its box

// The display restrictions in screen order, top to bottom.
enum class PlanetsFilter : std::uint8_t { no_enemy, normal_gravity, non_hostile, mineral_rich, in_range };

// Texts the screen needs from the player's data: the E and H string tables.
struct PlanetsListTexts {
    std::shared_ptr<const formats::StringTable> e{};
    std::shared_ptr<const formats::StringTable> h{};

    [[nodiscard]] std::string e_string(std::size_t number) const;
    [[nodiscard]] std::string h_string(std::size_t number) const;
};

inline constexpr std::size_t kPlanetsMapStarFrames = 5;  // the twinkle of a star on the small map

// Pictures, fonts and texts of the planets list.
struct PlanetsListArt {
    std::shared_ptr<const formats::PaletteEntry> pointer_images{};  // the mouse pointer in this screen's colours
    std::optional<formats::PalettePart> palette{};                  // part of the background picture: all 256 colours
    std::array<formats::BlendColour, formats::kFontBlendCount> blend_colours{};
    std::shared_ptr<const render::Sprite> background{};  // PLNTSUM.LBX 0
    std::array<std::shared_ptr<const render::Sprite>, sim::kPlanetsSortCount> sort_normal{};
    std::array<std::shared_ptr<const render::Sprite>, sim::kPlanetsSortCount> sort_selected{};
    std::array<std::shared_ptr<const render::Sprite>, sim::kPlanetsSortCount> sort_held{};
    std::array<std::shared_ptr<const render::Sprite>, kPlanetFilterCount> filter_off{};
    std::array<std::shared_ptr<const render::Sprite>, kPlanetFilterCount> filter_on{};
    std::array<std::shared_ptr<const render::Sprite>, 3> colony_button{};  // frames: unavailable, available, chosen
    std::array<std::shared_ptr<const render::Sprite>, 3> outpost_button{};
    // The orange words of the chosen ones, every dot of them 1: they keep their colour under the light of the keyboard.
    std::shared_ptr<const render::Sprite> colony_word{}, outpost_word{};
    std::shared_ptr<const render::Sprite> up{};
    std::shared_ptr<const render::Sprite> down{};
    std::shared_ptr<const render::Sprite> track{};
    std::shared_ptr<const render::Sprite> return_button{};
    std::shared_ptr<const render::Sprite> up_pressed{}, down_pressed{}, return_pressed{};
    std::shared_ptr<const FrameBarArt> frame_bar{};  // Remake: the bar built into the frame, with arrows of its own
    std::array<std::array<std::shared_ptr<const render::Sprite>, kPlanetsMapStarFrames>, sim::kPictureNumbers>
        map_stars{};  // 5 x 5 markers by picture number
    std::array<std::shared_ptr<const render::Sprite>, sim::kEmpireColours> ship_icons{};  // PLNTSUM 76..83 by colour
    bool new_colours = false;  // shows an empire beyond the eighth: the palette gets its colours
    std::map<std::size_t, std::shared_ptr<const render::Sprite>> planets{};  // by climate * 5 + size
    std::shared_ptr<const render::FontSet> fonts{};
    std::shared_ptr<const WarningBoxArt> warning_box{};  // the box of a map star without listed planets
    PlanetsListTexts texts{};
    bool german = false;  // for the headings of the columns the remake adds
};

// The scroll bar of the list: the original's (Classic), or the one built into the frame (Remake, #2986).
enum class PlanetsBarLook : std::uint8_t { original, in_frame };

// Loads the art for `view`. Errors name the archive, the entry and the problem. Where a mod has painted the original's
// bar anew (#2945), that one is shown.
[[nodiscard]] Expected<std::shared_ptr<const PlanetsListArt>, std::string> load_planets_list_art(
    Assets& assets, const sim::PlanetsListView& view, PlanetsBarLook bar = PlanetsBarLook::original);

// What changes while the screen is open (presentation state, not simulation).
struct PlanetsListState {
    sim::PlanetsListOrder list{};
    sim::PlanetsFilters filters{};
    sim::PlanetsSort sort = sim::PlanetsSort::climate;
    std::size_t first = 0;                    // index into list.order of the first visible row
    std::int32_t visible = kPlanetVisible;    // rows in the window (more on a tall canvas)
    std::int32_t track = kPlanetTrackLength;  // and the length of the scroll track
    std::int32_t thumb = 0;  // the scroll bar's position value (the original's; measured up from the track's end)
    std::int32_t bar_prev =
        -1;  // the scroll bar record's previous position (-1 before the first pass) and the position
    std::int32_t bar_commit =
        0;                  // of the last pass that recomputed the first row (docs/re/planets-list.md "Scroll bar")
    bool bar_held = false;  // the mouse holds the bar
    std::int32_t hover_row = -1;     // visible row under the pointer, -1 none
    std::int32_t last_row = -1;      // the row scanned last (kept while the pointer is elsewhere), -1 none
    std::int32_t scanned_star = -1;  // the star the map frames and names: that of the row or map star the pointer was
                                     // on last, -1 none (cleared when a sort or a restriction changes the list)
    bool refiltered = false;         // a restriction replaced the list since the ships were last looked at
    bool scan_by_ship = false;       // the scan came from a row a ship can reach: the line shows that ship's trip time
    std::int32_t shown_turns = -1;   // or, while a question is open, this number instead; -1 none
    std::int8_t ship_button = -1;    // -1 no SEND button chosen, 0 colony ships, 1 outpost ships
    std::uint8_t colony_button = 0;  // the SEND buttons' frames: 0 unavailable, 1 available, 2 chosen
    std::uint8_t outpost_button = 0;
    bool colony_field = true;  // the SEND buttons take a click and their key (always, but for `both_kinds_faults`)
    bool outpost_field = true;
    // The original's faults with ships of both kinds (docs/re/planets-list.md "Buttons", "Ship icons and map markers"),
    // off with fix.ui.planets_both_ships: a lit button without a field, letters on each other, the route line's start.
    bool both_kinds_faults = false;
    std::int8_t looked_at = -1;     // whose trips the list looked at last: 0 colony ships, 1 outpost ships, -1 both
    std::int32_t route_phase = 0;   // the marching colours of the route line: 0..7
    std::int32_t letter_phase = 1;  // the glow of the ships' letters: 1, 3, 1, -1, 1 ...
    std::int32_t letter_step = 1;
    std::size_t star_frame = 0;      // the scanned star twinkles: its frame
    std::int32_t warning_frame = 0;  // light frame of the open box: steps 0..6 and back, one step per pass
    std::int32_t warning_step = 1;
    bool warning_open = false;  // the warning box is up (modal: any click or key closes it)
    BoxScale boxes{};           // how it stands on the picture (#454)
    std::string warning{};      // its text
};

// The sort button and the restrictions: the original keeps them while the program runs, also for the next human at the
// computer and after loading (docs/re/planets-list.md). The start values are the original's: climate, only "in range".
struct PlanetsListChoices {
    sim::PlanetsFilters filters{};
    sim::PlanetsSort sort = sim::PlanetsSort::climate;
};

// Classic (#2039): the keys the original's table of mouse fields holds behind the fields that change their number. A
// box over the list puts its fields behind those of the list, and its first place, which stands for "no field", is
// never cleared: a key an older box or list left there is found first and does nothing. Counted from the first SEND
// field; the fields that are always there are left out (docs/re/planets-list.md "Escape and the notices over the
// list").
class PlanetsFieldTable {
public:
    void list_made(std::size_t fields);  // the list makes its SEND and icon fields; the last field is RETURN (Escape)
    void box_opens(bool question);       // a question has the keys Y and N, a notice has Escape
    [[nodiscard]] char lost_key() const noexcept;  // the key a box over the list does not hear; 0 = none
    void clear() { keys_.fill(0); }                // other screens have used the places

    static constexpr char kEscape = 27;
    static constexpr std::size_t kPlaces = 32;  // two SEND fields, two icons in each of the eight rows and a box
    std::uint32_t stardate = 0;                 // of the last visit: what a turn leaves in the table is not known

private:
    std::array<char, kPlaces> keys_{};
    std::size_t fields_ = 0;
};

// The state on entering: the list built and sorted for `choices`, scrolled to the top with the thumb at the top.
[[nodiscard]] PlanetsListState planets_list_initial_state(const sim::PlanetsListView& view,
                                                          const PlanetsListChoices& choices = {});

// The centre of a star's marker on the small map (galaxy coordinates scaled into the map box).
[[nodiscard]] render::Point map_star_at(const sim::PlanetsListView& view, std::size_t index,
                                        const render::Rect& box = kPlanetMapBox);
// Its mouse field, 6 x 6 pixels; the scale differs a little from the marker's, as in the original.
[[nodiscard]] render::Rect map_star_field(const sim::PlanetsListView& view, std::size_t index,
                                          const render::Rect& box = kPlanetMapBox);

// Sets the SEND buttons and the send choice the way the original does when the screen opens and after every click on a
// row that has a ship to send. Without a free ship both are dark and take no click, but the choice stays until the list
// is opened again, so the next row asks whether to re-route a ship that has a course.
void planets_list_reset_buttons(PlanetsListState& state, const sim::PlanetsListView& view);
// The repair of that check after an order (fix.ui.planets_send_choice): the kind `chosen` stays while such a ship is
// free; when the last one has its order nothing is chosen, so no click sends another kind unasked.
void planets_list_keep_choice(PlanetsListState& state, const sim::PlanetsListView& view, std::int8_t chosen);

// One drawing pass of the original's generic vertical scroll bar: a position that moved more than half a thumb since
// the last recomputation, or that had to be clamped to the track, makes the first row follow from the position (so a
// click on a map star that jumps a few rows keeps the row but clamps the position, which then moves the row back).
void planets_list_bar_frame(PlanetsListState& state);

// Another canvas: `visible` rows and a track of another length; the first row stays where the list allows it.
void planets_list_resize(PlanetsListState& state, std::int32_t visible, std::int32_t track);

// The thumb's height for `count` listed planets.
[[nodiscard]] std::int32_t planets_thumb_height(std::size_t count, std::int32_t visible = kPlanetVisible,
                                                std::int32_t track = kPlanetTrackLength) noexcept;
// Scrolls by `rows` (negative = up) with the original's step arithmetic; sorts and restrictions go through
// `planets_list_set_filters` / `planets_list_set_sort`.
void planets_list_scroll(PlanetsListState& state, std::int32_t rows);
// Switches a restriction and rebuilds the list like the original (only a changed number of planets replaces and sorts
// the list), then fixes the first row and the thumb.
void planets_list_toggle_filter(PlanetsListState& state, const sim::PlanetsListView& view, PlanetsFilter filter);
// A command took planets out of the view (a colony founded from the list, Remake only): the rows hold indices into the
// view, so they are moved to the same planets in the new one and the vanished planets leave the list.
void planets_list_view_changed(PlanetsListState& state, const sim::PlanetsListView& before,
                               const sim::PlanetsListView& now);
// Scrolls the list to the first listed planet of `star` (a click on the star map); false when it has none.
// `exact` (Remake): the planet is always among the rows; the original's rounding scrolls past it in a long list.
bool planets_list_show_star(PlanetsListState& state, const sim::PlanetsListView& view, std::size_t star,
                            bool exact = false);
// Sets the sort key and sorts the list anew.
void planets_list_set_sort(PlanetsListState& state, const sim::PlanetsListView& view, sim::PlanetsSort sort);

// What a canvas larger than the original's adds: the layout, the background picture at its size and the parsecs to the
// nearest own colony by star (sim::kNoDistance = none).
struct PlanetsListWide {
    PlanetsListLayout layout{};
    const render::Framebuffer8* background = nullptr;
    const std::vector<std::int16_t>* parsecs = nullptr;
};

// The name of a monster by its owner number (9 = the guardian of the special star, 10..14 the others) from the game
// data; empty for another owner or without the texts.
[[nodiscard]] std::string monster_name(Assets& assets, int owner);
// The monsters of the list get the names of the game data instead of those in their ship records, like the original:
// a save made with another language shows them translated (verified for the guardian with an English save).
void name_planet_guards(sim::PlanetsListView& view, Assets& assets);

// Draws the whole screen (separate from the screen class so tests and the comparison with captures can call it).
void draw_planets_list(Surface& surface, const PlanetsListArt& art, const sim::PlanetsListView& view,
                       const PlanetsListState& state, const PlanetsListWide& wide = {});

// The planets list: rows, small map, restrictions, sort keys and sending ships.
class PlanetsListScreen final : public Screen {
public:
    PlanetsListScreen(sim::PlanetsListView view, std::shared_ptr<const PlanetsListArt> art);

    [[nodiscard]] std::string_view name() const noexcept override { return "planets-list"; }
    // None while the warning box is open (docs/re/help-areas.md).
    [[nodiscard]] ScreenHelp help() const override { return state_.warning_open ? ScreenHelp{} : layout_.help(); }
    [[nodiscard]] bool wide() const noexcept override { return true; }
    [[nodiscard]] render::Size largest_canvas() const noexcept override { return kLargestListCanvas; }
    [[nodiscard]] bool shows_more(render::Size canvas, render::Size than) const override {
        return entries_.fills(PlanetsListLayout::for_canvas(canvas).rows(), PlanetsListLayout::for_canvas(than).rows(),
                              [this] { return state_.list.order.size(); });
    }
    [[nodiscard]] const PlanetsListLayout& layout() const noexcept { return layout_; }
    Transition handle(const InputEvent& event) override;
    // Classic: the scroll bar follows the button.
    [[nodiscard]] PressUse press_use(render::Point at, MouseButton button) const override;
    void press_lost() override { bar_hold_.let_go(); }
    [[nodiscard]] KeyUse original_key_use(const InputEvent& key) const override {
        return state_.warning_open ? one_field_key(key, true) : original_letters(key, "12345co+-");
    }
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override;
    [[nodiscard]] bool has_field_at(render::Point at) const override;
    [[nodiscard]] ClickSound click_sound(render::Point at) const override;
    [[nodiscard]] ClickSound key_sound(const InputEvent& event) const override;
    // The lines in sight with their ship icons, the sort buttons, restrictions, SEND buttons, RETURN.
    [[nodiscard]] MarkFields mark_fields() const override;
    std::int32_t scroll_list(std::int32_t lines) override;
    bool show_entry(std::int64_t name) override;
    Transition tick() override;
    [[nodiscard]] bool drag_from(render::Point /*press*/) const override { return bar_hold_.held(); }
    void draw(Surface& surface) override;
    [[nodiscard]] std::function<void(Surface&)> inner_box() const override;
    void guide_place(const GuideAsk& ask, GuideAnswer& answer) const override;
    // The planet's picture on line `row` with its name: the middle of the picture is the middle of it (#1812).
    [[nodiscard]] render::Rect planet_place(std::size_t row) const;

    [[nodiscard]] const PlanetsListState& state() const noexcept { return state_; }
    [[nodiscard]] const sim::PlanetsListView& view() const noexcept { return view_; }
    [[nodiscard]] const PlanetsListArt& art() const noexcept { return *art_; }

    // A click on a row while a SEND button is chosen orders the nearest ship of that kind to the row's planet
    // (docs/re/planets-list.md "Sending ships"): the handler gets the ship's slot, the star and the planet number.
    // The handler returns what opens over the list (the original's confirmation and message boxes, issue #204).
    using Send = std::function<Transition(std::uint16_t ship, std::uint16_t star, std::uint16_t planet)>;
    void set_send_handler(Send send) { send_ = std::move(send); }
    // A click on a row's ship icon (a ship with a colonise order for that planet) asks whether to undo the order: the
    // handler gets the ship as the list knows it and the planet.
    using Undo = std::function<Transition(const sim::PlanetsListShip& ship, const sim::PlanetsListPlanet& planet)>;
    void set_undo_handler(Undo undo) { undo_ = std::move(undo); }
    // Classic, while the question about an order to undo is open: the line under the map shows the turns of the way
    // back, because the original has one place for the trip it planned last (seen 2026-12-24).
    void show_turns(std::int32_t turns) { state_.shown_turns = turns; }
    // Classic: the icons take clicks only after the list has sent a ship (or asked about one) during this visit, the
    // outpost icon's mouse field lies beside its picture, and the row's nearest ship is meant. A ship that had its
    // order when the list opened is nobody's nearest ship until the list looks at its kind again (after a question), so
    // its icon only says that the order cannot be undone (#1002). Remake (default): every icon takes a click where it
    // is drawn and means the ship it stands for.
    void set_original_orders(bool on);
    // The original's faults with a colony ship and an outpost ship at the same time (fix.ui.planets_both_ships off).
    void set_both_kinds_faults(bool on);
    // Off (the original): after each order the kind of ship is chosen anew (planets_list_keep_choice).
    void set_keep_send_choice(bool on) noexcept { keep_send_choice_ = on; }
    // What the box says after a click on an unexplored star of the small map (fix.ui.unexplored_star_name); empty = the
    // original's sentence, which tells the star's name. Both languages: F10 may change it while the list is open.
    void set_unexplored_text(std::string english, std::string german) {
        unexplored_text_ = {std::move(english), std::move(german)};
    }
    // Classic: opens with the sort order and the restrictions of the last visit and writes every change back.
    void keep_choices(std::shared_ptr<PlanetsListChoices> kept);
    // Classic: the table the boxes over the list look into; called last, when the ships of the view are set.
    void keep_fields(std::shared_ptr<PlanetsFieldTable> fields);
    // After an order the app hands over the rebuilt view and pictures (nullopt = nothing changed since).
    struct Update {
        sim::PlanetsListView view;
        std::shared_ptr<const PlanetsListArt> art;
        std::vector<std::int16_t> parsecs{};  // the distances for set_overlays; empty = as before
    };
    using Refresh = std::function<std::optional<Update>()>;
    void set_refresh(Refresh refresh) { refresh_ = std::move(refresh); }
    // The overlay `distances` (Modern comfort setting, read at every drawing; null = none): per star the parsecs to the
    // nearest own colony.
    void set_overlays(const OverlaySettings* settings, std::vector<std::int16_t> parsecs) {
        overlays_ = settings;
        parsecs_ = std::move(parsecs);
    }

protected:
    void canvas_changed() override;

private:
    OpeningCount entries_{};
    // The original's list does not wait in its loop (5.7 passes a timer tick at the measured speed of the computer):
    // the list moves once a timer tick, our choice (docs/re/animation-speeds.md). The warning box waits two ticks a
    // pass.
    PassClock passes_{};
    PassClock box_passes_{PassClock::kHalfTimerPasses};
    Transition handle_input(const InputEvent& event);
    Transition handle_event(const InputEvent& event);
    void press_send(bool outpost);             // SEND COLONY SHIP or SEND OUTPOST SHIP
    void toggle_filter(PlanetsFilter filter);  // a restriction; fix.ui.planets_send_choice keeps the kind of ship
    // The row at a place of the pointer.
    void hover_at(render::Point at);
    [[nodiscard]] std::int32_t row_at(render::Point at) const;
    // Scans the planet of the row under the pointer, once per row.
    void scan_hovered_row();
    [[nodiscard]] std::optional<Transition> icon_clicked(render::Point at);
    void register_icon_fields();
    void store_choices() const;  // a sort button or a restriction was used

    sim::PlanetsListView view_;
    std::shared_ptr<const PlanetsListArt> art_;
    PlanetsListState state_{};
    std::shared_ptr<PlanetsListChoices> kept_{};   // null: every visit starts with the start values
    std::shared_ptr<PlanetsFieldTable> fields_{};  // null: every box hears its keys
    void open_warning(std::string text);
    bool warning_deaf_ = false;  // the open warning box does not hear Escape (Classic, #2039)
    BarHold bar_hold_{};
    Send send_{};
    Undo undo_{};
    void make_button_fields();
    void leave_out_ordered_ships();
    bool original_orders_ = false;
    std::vector<std::uint16_t> left_out_{};  // Classic: slots of the ships that had an order when the list looked
    std::vector<std::array<bool, 2>> icon_fields_{};  // Classic: [visible row][colony, outpost]
    Refresh refresh_{};
    bool keep_send_choice_ = false;
    bool had_rows_ = false;                         // the list has shown a row since it was opened
    std::array<std::string, 2> unexplored_text_{};  // English, German
    bool check_buttons_ = false;     // a row was clicked: the SEND buttons are set again once the list is on top
    render::Point pointer_{-1, -1};  // where the last mouse event was
    const OverlaySettings* overlays_ = nullptr;
    std::vector<std::int16_t> parsecs_{};
    PlanetsListLayout layout_{};
    render::Framebuffer8 wide_background_{};  // made when first needed; only on a larger canvas
};

}  // namespace openmoo2::ui
