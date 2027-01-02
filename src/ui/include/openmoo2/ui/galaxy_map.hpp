// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The galaxy map, read-only (issue #61, milestone M3), Classic presentation: the original's static layers drawn in the
// original's order and with its clipping (docs/re/galaxy-map.md, verified pixel for pixel against DOSBox captures
// 2026-12-13): starfield, frame, nebulae, wormhole lines, star names, black holes, gate marks, movement lines (#113),
// stars, fleet icons (#108, #222), marked names and icons (#254).
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/formats/picture.hpp"
#include "openmoo2/render/smooth_sprite.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/sim/map_overlay.hpp"
#include "openmoo2/sim/player_view.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/map_bar.hpp"
#include "openmoo2/ui/map_camera.hpp"
#include "openmoo2/ui/map_glide.hpp"
#include "openmoo2/ui/map_layout.hpp"
#include "openmoo2/ui/map_marks.hpp"
#include "openmoo2/ui/map_values.hpp"
#include "openmoo2/ui/map_visit.hpp"
#include "openmoo2/ui/map_zoom.hpp"
#include "openmoo2/ui/pass_clock.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::ui {

// The research readout of the right panel (the fifth box) that opens the research box.
inline constexpr render::Rect kResearchReadout = kValueBoxes[static_cast<std::size_t>(ValueBox::research)];

// Layout of the Classic galaxy map (640x480). On a larger canvas the map window is MapLayout::area() and the buttons
// below are where MapLayout::place() puts them.
inline constexpr std::int32_t kMapOrigin = 21;  // screen x and y of the view's top-left galaxy corner
// The buttons of the map: the original's own mouse fields, read from its running program (2026-12-22, English and
// German 1.31; docs/re/input-fields.md).
inline constexpr render::Rect kGameButton{249, 5, 59, 17};  // the GAME plate of the upper frame
// The bounds around GAME (#2513), centred on the word. The moving face lies inside these bounds (#2937).
inline constexpr render::Rect kGameLight{249, 5, 61, 17};
inline constexpr render::Rect kColoniesButton{17, 434, 63, 38};
inline constexpr render::Rect kPlanetsButton{91, 434, 64, 38};
inline constexpr render::Rect kFleetsButton{167, 434, 64, 38};
inline constexpr render::Rect kZoomInButton{244, 428, 55, 16};
inline constexpr render::Rect kZoomOutButton{244, 455, 55, 19};
inline constexpr render::Rect kLeadersButton{312, 435, 68, 37};
inline constexpr render::Rect kRacesButton{386, 435, 68, 37};
inline constexpr render::Rect kInfoButton{462, 435, 65, 37};
inline constexpr render::Rect kTurnButton{544, 441, 65, 26};
// The buttons in the order of their pressed pictures (BUFFER0.LBX 1..10, second frame) and where these are drawn: those
// of the bottom bar show their whole group.
inline constexpr std::size_t kMapButtons = 10;
inline constexpr std::array<render::Rect, kMapButtons> kMapButtonFields{
    kGameButton,   kTurnButton,    kColoniesButton, kPlanetsButton, kFleetsButton,
    kZoomInButton, kZoomOutButton, kLeadersButton,  kRacesButton,   kInfoButton};
inline constexpr std::array<render::Point, kMapButtons> kMapButtonPictureAt{
    {{249, 5}, {544, 441}, {0, 425}, {0, 425}, {0, 425}, {244, 428}, {244, 455}, {306, 425}, {306, 425}, {306, 425}}};
inline constexpr std::size_t kSpriteSteps = 4;  // star sprite / nebula picture sizes (zoom steps)
inline constexpr std::size_t kStarfieldLayers = 3;
inline constexpr auto kFleetPictures = static_cast<std::size_t>(sim::kPictureNumbers);
inline constexpr std::size_t kBlackHoleFrames = 16;  // frames of a black hole picture; every frame is a whole picture
// Screen ticks (60 per second) of one black hole frame: the original steps every second timer interrupt, about 9.1
// frames a second (measured 2026-12-15: one frame every 0.1117 s), so 91 frames per 600 ticks.
inline constexpr std::uint32_t kBlackHoleFramesPer600Ticks = 91;
// icon pictures: colours 0..7, owner 8, monster owners 9..14, colours 8..12 as 16..20 (sim::colour_picture)

// BUFFER0.LBX entry of a fleet icon: colours 0..7 -> 205 + 4 * colour + (3 - step), owner 8 -> 237 + (3 - step),
// monster owners 9..14 -> 241 + 4 * (owner - 9) + step (docs/re/galaxy-map.md "Fleets"); `step` = sprite step. A new
// colour takes the entry of the old one its picture is made from.
[[nodiscard]] std::size_t fleet_icon_entry(std::uint8_t picture, std::size_t step) noexcept;

struct StarSigns;   // map_star_names.hpp
class AreaPainter;  // map_areas.hpp

// Where the seamless zoom looks (#600). MapViewport::scale is then only the scale whose letters are shown; how large
// everything else is: map_growth.hpp.
struct FineLook {
    double scale = 10.0;  // tenths of a galaxy unit per pixel
    FinePoint corner{};   // galaxy point at the window's top-left corner
    // The same of the whole galaxy: near it the pictures go to the pixels they have there (growing_place).
    std::optional<render::Point> whole_corner{};
    bool depth = false;              // the map looks deep (#1005)
    std::array<FinePoint, 3> far{};  // how far the layers of the far stars are moved, in pixels
};

// Which part of the galaxy the map shows and how large (presentation state, not simulation).
struct MapViewport {
    std::uint16_t scale = 10;  // tenths: screen pixels = galaxy units * 10 / scale (10, 15, 20 or 30)
    std::int16_t x = 0;        // galaxy coordinates of the view's top-left corner
    std::int16_t y = 0;
    std::int16_t zoom_cap = 0;      // galaxy size step 0..3 (from the save); limits the sprite step
    std::uint16_t whole_scale = 0;  // the scale that shows the whole galaxy; star names stay inside the window there
    std::uint8_t animation = 0;     // the original's animation counter 0..7: where the movement lines' pattern is
    std::uint8_t black_hole_frame = 0;  // 0..15: the frame of the black hole animation
    std::uint8_t black_hole_before =
        0;                             // the frame the pass before showed (seen below the current one while measuring)
    std::uint8_t value_pulse = 0;      // 0..8: the glow of the panel's negative values
    bool relocation_lines = true;      // the settings' switch (GameOptions::relocation_lines)
    MapMarks marks{};                  // names and icons the pointer and the open boxes mark
    bool turn_button = true;           // false: only the frame's picture of it (Screen::disables_map)
    bool lines_below_nebulae = false;  // the map's first pass, frozen by a message box
    bool first_icons = false;          // no icon plays its frames (Screen::holds_map)
    bool measuring = false;            // F9: names over the stars and marks, no movement lines
    bool movement = true;              // false: no lines and no "eta" of fleets under way (hide_movement)
    std::optional<FineLook> fine{};    // only between and beyond the original's scales with the seamless zoom (#600)
    // The signs beside the colours, placed already (GalaxyMapScreen::hold_signs); null = placed anew.
    const std::vector<StarSigns>* signs = nullptr;
    const std::vector<float>* star_most = nullptr;  // star_limits (map_growth.hpp); null = no limits
    AreaPainter* area_painter = nullptr;            // null = one for this drawing alone
    render::SmoothPainter* painter = nullptr;       // only with `fine`; null = one for this drawing alone
    std::optional<std::size_t> blink_star{};        // this star is shown at `blink_share` of its size (MapVisit)
    double blink_share = 1.0;

    // The part of the galaxy `camera` shows on the map window of `layout` (the rest as in `*this`).
    [[nodiscard]] MapViewport seen_by(const MapCamera& camera, const MapExtent& extent,
                                      const MapLayout& layout) const noexcept;
    // What the original shows after loading a save: the whole galaxy (verified 2026-12-13).
    [[nodiscard]] static MapViewport whole_galaxy(std::uint16_t max_scale, std::int16_t zoom_cap) noexcept;
    // Size step of star sprites and nebula pictures, 0 (largest) .. 3: the scale's step (up to 10, 15, 20, more ->
    // 0..3), at most the zoom cap.
    [[nodiscard]] std::size_t sprite_step() const noexcept;
    // Screen pixel of a galaxy coordinate: (g - view) * 10 / scale + 21 per axis, with the original's 16-bit wrap and
    // truncation toward zero. With `fine` the exact value rounded down, so at the original's scales it is the same.
    [[nodiscard]] render::Point to_screen(std::int32_t gx, std::int32_t gy) const noexcept;
    // The same place exactly, with its part of a pixel.
    [[nodiscard]] FinePoint to_screen_exactly(std::int32_t gx, std::int32_t gy) const noexcept;
    // The galaxy point of a screen pixel, rounded down.
    [[nodiscard]] render::Point to_galaxy(render::Point screen) const noexcept;
    // How far a name at the window's border is moved inside: 1 in the whole view, 0 zoomed in, between them on the way.
    [[nodiscard]] double names_inside() const noexcept;
};

// The colours of a text in an empire's colour (the names of its stars): colour slot 0 and all others.
struct EmpireTextColours {
    std::uint8_t shade = 0;
    std::uint8_t body = 0;
    std::array<std::uint8_t, 4> frame{};  // the body and the three lighter ones: a raised frame, from dark to light
};
[[nodiscard]] EmpireTextColours empire_text_colours(const Surface& surface, std::uint8_t colour);

// Everything the galaxy map draws, loaded once (Assets). Picture numbers: docs/re/galaxy-map.md.
struct GalaxyMapArt {
    formats::Vga6Palette base_palette{};                             // FONTS.LBX palette 0
    std::shared_ptr<const formats::PaletteEntry> pointer_images{};   // the same palette entry: the mouse pointers
    std::optional<formats::PalettePart> frame_palette{};             // palette part of the frame picture
    std::shared_ptr<const render::Sprite> frame{};                   // BUFFER0.LBX 0
    std::shared_ptr<const render::Sprite> turn_button{};             // BUFFER0.LBX 2
    std::shared_ptr<const render::Sprite> run_button{}, run_down{};  // the same with the word RUN (#1053, Remake)
    std::array<std::shared_ptr<const render::Sprite>, kMapButtons> pressed{};         // BUFFER0.LBX 1..10, second frame
    std::array<std::shared_ptr<const render::Sprite>, kStarfieldLayers> starfield{};  // STARBG.LBX 0..2
    // STARBG.LBX 6 + 4 * kind + step; only the kinds of the view are loaded (others stay empty).
    std::array<std::array<std::shared_ptr<const render::Sprite>, kSpriteSteps>, sim::kNebulaKinds> nebulae{};
    // BUFFER0.LBX 148 + 6 * class + size + step (classes 0..5; size + step = 0..5 picks one of six sizes).
    std::array<std::array<std::shared_ptr<const render::Sprite>, 6>, 6> stars{};
    // BUFFER0.LBX 184 + step, every frame is a whole picture; the frame counter runs 0..15 and wraps.
    std::array<std::array<std::shared_ptr<const render::Sprite>, kBlackHoleFrames>, kSpriteSteps> black_holes{};
    std::array<std::size_t, kSpriteSteps> black_hole_frames{};  // how many frames of each step were loaded
    std::shared_ptr<const render::FontSet> fonts{};             // FONTS.LBX entry 0 (star names)
    // Fleet icons by picture and step (only the pictures of the view are loaded), frame 0, and the four pictures
    // BUFFER0.LBX 205 + step whose sizes give the centring offsets of icons in transit.
    std::array<std::array<std::shared_ptr<const render::Sprite>, kSpriteSteps>, kFleetPictures> fleet_icons{};
    std::array<std::array<std::vector<std::shared_ptr<const render::Sprite>>, kSpriteSteps>, kFleetPictures>
        fleet_icon_frames{};  // the frames after the first: a marked icon plays them
    // BUFFER0.LBX 21 and 33, each with the small one behind it: the marks of the two kinds of gates (the second kind
    // first); only when the view has some.
    std::array<std::array<std::shared_ptr<const render::Sprite>, 2>, 2> gate_marks{};
    std::array<std::shared_ptr<const render::Sprite>, kSpriteSteps> fleet_anchors{};
    // BUFFER0.LBX 205 + (3 - step): the picture whose size centres the end of a movement line on an icon.
    std::array<std::shared_ptr<const render::Sprite>, kSpriteSteps> line_anchors{};
    char stardate_separator = '.';  // between the stardate's whole part and tenth: ',' in the German and French texts
    MapValueTexts value_texts{};    // the words of the right panel's values
    std::string eta_format{};  // the game's text with one "%d" for the turns left (H string 307), "" when not loaded
    std::string flux_text{};   // what the corner says during a hyperspace flux (H string 224), "" without one
};

// The palette the galaxy map is shown in (its base palette with the frame's colours): the menus of a running game are
// made for it (menu_colours.hpp).
[[nodiscard]] Expected<formats::Vga6Palette, std::string> galaxy_map_palette(Assets& assets);
// Loads the art for `view`. Errors name the archive, the entry and the problem.
[[nodiscard]] Expected<std::shared_ptr<const GalaxyMapArt>, std::string> load_galaxy_map_art(
    Assets& assets, const sim::GalaxyView& view);

// Parallax offsets of the three starfield layers (screen pixels, 0..639 / 0..479); all 0 after a load.
using Parallax = std::array<render::Point, kStarfieldLayers>;

// The quality-of-life overlays of the map (#170, docs/design/overlays.md): which are on and what they show. Drawn on
// top of the original's layers, only where an overlay is on; with none on the picture is the original's, pixel for
// pixel.
// The overlay switches and their data.
struct MapOverlays {
    OverlaySettings settings{};
    sim::MapOverlayView data{};
};

// Sizes the overlays place their marks by: the width of a star's picture and the height of the star names.
[[nodiscard]] std::int32_t star_sprite_width(std::size_t step, std::uint8_t size) noexcept;
[[nodiscard]] std::int32_t map_name_height(const GalaxyMapArt& art, const MapViewport& viewport) noexcept;

// The eight corners of the scanner range outline around a star, in galaxy units: the original measures a distance as
// the larger axis difference plus half the smaller one, so equal-distance points form an octagon, not a circle.
[[nodiscard]] std::array<render::Point, 8> scan_outline(std::int32_t cx, std::int32_t cy, std::int32_t radius) noexcept;

// Draws the static layers into the surface (sets the screen palette too). Separate from the screen class so tests and
// the comparison with captures can call it directly. `overlays` null = the original's picture.
// The dashed trip line the fleet panel shows while the pointer is over a star (docs/re/fleet-panel.md "Trip line"):
// from the centre of fleet icon `icon` to star `star`, green when the trip can be ordered, red when it is refused.
// Which icon and star the fleet panel's trip line joins.
struct TripLine {
    std::size_t icon = 0;
    std::size_t star = 0;
    bool green = true;
};

// What the line between two stars says (docs/re/galaxy-map.md "Distances").
struct StarDistance {
    std::string text{};
    bool blocked = false;  // by a black hole: the text is red
};

// A surface larger than 640x480 shows a larger map window (MapLayout); `wide_frame` is then the continued frame
// picture for that size (null = it is made anew for this drawing).
// Returns the style of the last text of the right panel (draw_map_values).
render::TextStyle draw_galaxy_map(Surface& surface, const GalaxyMapArt& art, const sim::GalaxyView& view,
                                  const MapViewport& viewport, const Parallax& parallax = {},
                                  const MapOverlays* overlays = nullptr, const TripLine* trip = nullptr,
                                  const WideFrame* wide_frame = nullptr);

// The map screen: draws the galaxy and hands every click to the handlers the app sets.
class GalaxyMapScreen final : public Screen {
public:
    GalaxyMapScreen(sim::GalaxyView view, MapViewport viewport, std::shared_ptr<const GalaxyMapArt> art);

    [[nodiscard]] std::string_view name() const noexcept override { return "galaxy-map"; }
    [[nodiscard]] ScreenHelp help() const override {
        return help::galaxy_map({canvas_width(), canvas_height()}, long_bar());
    }
    // Escape closes the map (and so ends the read-only game); a left click logs the galaxy point under the mouse.
    Transition handle(const InputEvent& event) override;
    void press_lost() override { navigator_.end_drag(); }
    [[nodiscard]] bool ends_turn_at(render::Point at) const override;
    [[nodiscard]] bool drag_from(render::Point /*press*/) const override { return navigator_.dragged(); }
    [[nodiscard]] KeyUse original_key_use(const InputEvent& key) const override {
        return key.key == Key::enter ? KeyUse::click : KeyUse::own;
    }
    // The pattern of the movement lines, the marks and the glow of the values move one step in every pass of the
    // original (one timer tick, 18.2 a second; measured, docs/re/animation-speeds.md).
    Transition tick() override;
    void tick_below(std::optional<render::Point> pointer) override;
    void draw(Surface& surface) override;
    void guide_place(const GuideAsk& ask, GuideAnswer& answer) const override;
    [[nodiscard]] std::vector<render::Rect> own_flights() const;  // of the player's ships, in the picture
    [[nodiscard]] bool wide() const noexcept override { return true; }
    [[nodiscard]] render::Size largest_canvas() const noexcept override { return kMapLargestCanvas; }
    // There is always more room between the stars, or more of them in sight.
    [[nodiscard]] bool shows_more(render::Size /*canvas*/, render::Size /*than*/) const override { return true; }

    // Remake: zoom and scroll (docs/design/widescreen.md). The app owns the camera, so it outlives this screen (a turn
    // end makes a new one); it must live as long as the screen. Null = the whole galaxy, always.
    void set_camera(MapCamera* camera);
    // Remake (#600): the setting for the seamless zoom, read all the time like the overlays. Null = off.
    void set_seamless(const bool* on);
    [[nodiscard]] bool takes_wheel_parts() const noexcept override { return seamless(); }
    // Remake (#1005): whether the map looks deep with it, read all the time. Null = off.
    void set_depth(const bool* on) noexcept { depth_ = on; }
    // A zoomed-in map shows this galaxy point in its middle, as far as the limits allow; at once.
    void centre_on(render::Point galaxy);
    // True while the seamless zoom moves the map.
    [[nodiscard]] bool gliding() const noexcept { return seamless_shown_ && glide_.moving(); }
    // Remake (#1010): the map comes closer to a star, the star pulses, the map goes back to where it was (to the whole
    // galaxy, if the star was not in the window). Without the setting for the seamless zoom, too. False when there is
    // no such thing: in Classic, with calm pictures, for an unknown star.
    bool visit(std::size_t star);
    [[nodiscard]] bool visiting() const noexcept { return visit_.has_value(); }
    // Ends it at once, with the map where it would have ended.
    void end_visit();
    // Classic: the original's own zoom (map_zoom.hpp). The app owns the view for the same reason; with it the two ZOOM
    // buttons, the keys + and - and the right button work as in the original, and there is no camera.
    void set_zoom(MapZoomView* zoom);
    // 1 when the event is ZOOM + (button or key), -1 for ZOOM -, else 0.
    [[nodiscard]] int zoom_request(const InputEvent& event) const;
    // The step the frame of the zoom choice stands for (map_zoom.hpp zoom_step_scale).
    [[nodiscard]] std::int32_t zoom_step() const noexcept { return zoom_step_; }
    void set_zoom_step(std::int32_t step) noexcept { zoom_step_ = step; }
    void zoom_into(const render::ClipRect& frame);
    // Zoom and scroll input in canvas pixels; true when the event moved or grabbed the map. Also called by the fleet
    // panel for input outside its box.
    bool navigate(const InputEvent& event);
    // One tick of scrolling at the window's edge (Remake, #437), `direction` -1, 0 or 1 per axis; true when the view
    // moved. Nothing without the camera (Classic), while dragging, or while a box disables the map.
    bool scroll_edge(render::Point direction);

    [[nodiscard]] const MapViewport& viewport() const noexcept { return viewport_; }
    // Comparison with captures: the original's counters run from the program's start, so a capture shows any phase of
    // them. A value given here stays at every drawing, whatever this screen's clock does.
    struct HeldCounters {
        std::optional<std::uint8_t> lines{};       // MapViewport::animation
        std::optional<std::uint8_t> pulse{};       // MapViewport::value_pulse
        std::optional<std::uint8_t> black_hole{};  // MapViewport::black_hole_frame, also black_hole_before
        std::optional<std::uint8_t> black_hole_before{};
    };
    void hold_counters(const HeldCounters& held) noexcept;
    [[nodiscard]] const GalaxyMapArt* art() const noexcept { return art_.get(); }
    // Whether a fleet of `view` has an icon that was not loaded with the map, and pictures loaded for such a view.
    [[nodiscard]] bool lacks_icons(const sim::GalaxyView& view) const noexcept;
    void set_art(std::shared_ptr<const GalaxyMapArt> art);
    // Remake: the pictures for what the map shows, loaded again when a mod has changed them.
    using ArtSource = std::function<std::shared_ptr<const GalaxyMapArt>(const sim::GalaxyView&)>;
    void set_art_source(ArtSource source) { art_source_ = std::move(source); }
    void pictures_changed() override;
    // What a box over the map does with a click or key that is not its own (docs/re/galaxy-map.md "With a box open").
    [[nodiscard]] BoxPass pass_for(const InputEvent& event);
    // The click on TURN or the original's key for it.
    [[nodiscard]] bool ends_turn(const InputEvent& event) const;
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override;
    [[nodiscard]] bool has_field_at(render::Point at) const override;
    [[nodiscard]] ClickSound click_sound(render::Point at) const override;
    // Opens the star's box as a click on it does.
    [[nodiscard]] Transition open_star(std::size_t star);

    // The original's keys (Classic; the Remake has its own, comfort_keys.hpp): C P F L R I T for the buttons, F1 / F2
    // for the next and previous own fleet, F5 / F6 for the stars with an own colony, F4 for the relocations (with two
    // or more the next star clicked becomes the goal of all; a right click or another function key ends that, the
    // pointer of the choice stays until a screen opens), Alt+F1 .. F8 for settings, Alt+F9 and F10 for
    // the slot used last.
    struct OriginalKeys {
        std::function<bool(std::size_t star)> own_star{};  // the player has a colony there
        std::function<Transition()> relocations{};         // what F4 says with fewer than two
        std::function<std::size_t()> relocation_count{};
        std::function<Transition(std::size_t star)> relocate_all{};
        std::function<Transition(int key)> with_alt{};                             // Alt and a function key
        std::function<StarDistance(std::size_t from, std::size_t to)> distance{};  // F9 measures it
        std::function<Transition()> save{};                                        // F10
    };
    void set_original_keys(OriginalKeys keys) { original_keys_ = std::move(keys); }

    // The home star prompt of a new game names the player's own home star. Its number is needed: the home stars of
    // other empires in sight have an owner's colour too.
    void rename_star(std::size_t star, const std::string& name);
    // The overlays to draw (Modern comfort settings, docs/design/overlays.md): `settings` is read at every drawing, so
    // the settings screen acts at once; `data` is the view's derived data. Null settings = none.
    void set_overlays(const OverlaySettings* settings, sim::MapOverlayView data);
    // The figures again after an order, together with set_view.
    void renew_overlays(sim::MapOverlayView data);
    // The settings' switch for the relocation lines, read at every drawing like the overlays. Null = on.
    void set_relocation_lines(const bool* lines) { relocation_lines_ = lines; }
    // New figures after an order changed a colony (the growth and production marks).
    void set_star_colonies(std::vector<sim::StarColonies> colonies) {
        overlays_.data.colonies = std::move(colonies);
        has_star_colonies_ = true;
    }
    [[nodiscard]] bool has_star_colonies() const noexcept { return has_star_colonies_; }  // was told, also of none
    [[nodiscard]] const std::vector<sim::StarColonies>& star_colonies() const noexcept {
        return overlays_.data.colonies;
    }

    // A screen that opens over the map once, at the first tick (the new game's home star name prompt).
    using StartPrompt = std::function<Transition(GalaxyMapScreen&)>;
    void set_start_prompt(StartPrompt prompt) { start_prompt_ = std::move(prompt); }
    [[nodiscard]] bool has_start_prompt() const noexcept { return static_cast<bool>(start_prompt_); }
    [[nodiscard]] const StartPrompt& start_prompt() const noexcept { return start_prompt_; }

    // Whether the map draws its picture of the TURN button. The original's main screen does so, but the windows after a
    // turn, the dialogs of a battle and the name prompt of a new game open before it has run: they stand over a map
    // with the frame's own picture (docs/re/galaxy-map.md "TURN button"). True again when the map ticks without a
    // prompt.
    void set_turn_picture(bool shown) noexcept { turn_picture_ = shown; }
    [[nodiscard]] bool turn_picture() const noexcept { return turn_picture_; }

    // What a left click on a star does (the star's table index and its screen position): the app opens the star system
    // popup. Without a handler a click on a star only logs it.
    using StarHandler = std::function<Transition(std::size_t star, render::Point star_screen)>;
    void set_star_handler(StarHandler handler) { star_handler_ = std::move(handler); }
    // What a left click on the COLONIES button does (the app pushes the colonies list); without a handler nothing.
    using ColoniesHandler = std::function<Transition()>;
    void set_colonies_handler(ColoniesHandler handler) { colonies_handler_ = std::move(handler); }
    // The GAME button and Escape open the game menu; without a handler Escape closes the map.
    // `escape_opens`: Escape opens it too (Remake); in the original Escape does nothing on the map, only G and the
    // button.
    void set_game_handler(std::function<Transition()> handler, bool escape_opens) {
        game_handler_ = std::move(handler);
        escape_opens_game_ = escape_opens;
    }
    // The same for the PLANETS button (the app pushes the planets list).
    using PlanetsHandler = std::function<Transition()>;
    void set_planets_handler(PlanetsHandler handler) { planets_handler_ = std::move(handler); }
    // The star of the box that lies over the map.
    // Classic, behind the windows of a turn: the fleets under way stand there without line and "eta", during the
    // battles (#1763) and after the turn until no window is left (#1780).
    void hide_movement() noexcept { viewport_.movement = false; }
    void show_movement() noexcept { viewport_.movement = true; }
    [[nodiscard]] bool movement_shown() const noexcept { return viewport_.movement; }
    [[nodiscard]] std::optional<std::size_t> box_star() const { return box_above() ? box_above()->star : std::nullopt; }
    // The same for the LEADERS button (the app pushes the leaders screen).
    using LeadersHandler = std::function<Transition()>;
    void set_leaders_handler(LeadersHandler handler) { leaders_handler_ = std::move(handler); }
    // The same for the RACES button (the app pushes the diplomacy screen).
    using DiplomacyHandler = std::function<Transition()>;
    void set_diplomacy_handler(DiplomacyHandler handler) { diplomacy_handler_ = std::move(handler); }
    // The same for the INFO button (the app pushes the information screen).
    using InfoHandler = std::function<Transition()>;
    void set_info_handler(InfoHandler handler) { info_handler_ = std::move(handler); }
    // The same for the FLEETS button (the app pushes the fleets screen).
    using FleetsHandler = std::function<Transition()>;
    void set_fleets_handler(FleetsHandler handler) { fleets_handler_ = std::move(handler); }

    // The D key (the remake has no build list screen, which holds the original's DESIGN button): the app pushes the
    // ship design screen of the current player.
    using DesignHandler = std::function<Transition()>;
    void set_design_handler(DesignHandler handler) { design_handler_ = std::move(handler); }

    // Remake (#1892): DESIGN and CODEX in the bar, where the window has room for both (long_bar_fits). DESIGN does what
    // the D key does, so it needs that handler.
    struct BarButtons {
        std::function<bool()> shown{};  // the switches, asked all the time
        std::function<Transition()> codex{};
        std::function<Transition(BarButton)> explain{};  // a right click
    };
    void set_bar_buttons(BarButtons buttons);
    [[nodiscard]] bool long_bar() const noexcept { return map_layout_.long_bar; }
    [[nodiscard]] const MapLayout* shown_map() const noexcept override { return &map_layout_; }
    [[nodiscard]] std::optional<BarButton> bar_button_at(render::Point at) const noexcept;

    // What a left click on the TURN button does: the app ends the turn and replaces the map by one
    // that shows the new state. Without a handler nothing happens.
    using TurnHandler = std::function<Transition()>;
    void set_turn_handler(TurnHandler handler) { turn_handler_ = std::move(handler); }
    [[nodiscard]] bool known_before() const override { return true; }
    // While `run` is set the button shows RUN, and a click runs turns instead of ending one (#1053, Remake).
    void set_run(TurnHandler run) { run_handler_ = art_ && art_->run_button ? std::move(run) : TurnHandler{}; }
    [[nodiscard]] bool shows_run() const noexcept { return static_cast<bool>(run_handler_); }
    // Opens the panel of fleet icon `icon` as a click on it does (Shift + N, #234); a zoomed-in map moves there
    // first.
    [[nodiscard]] Transition open_fleet(std::size_t icon);
    [[nodiscard]] render::Point panel_anchor(std::size_t icon) const;  // decides the corner of the fleet panel
    // Ends the turn as a click on TURN does (the T key, #234).
    [[nodiscard]] Transition press_turn() { return turn_handler_ ? turn_handler_() : Transition::stay(); }
    // Several humans at one computer (docs/re/hotseat.md): a small banner in the upper frame for everyone whose turn is
    // over. While one human is left the banners fly, else they hang still.
    struct DoneBanners {
        static constexpr std::size_t kFrames = 8, kStill = 5;
        std::vector<std::array<std::shared_ptr<const render::Sprite>, kFrames>> banners{};
        bool flying = false;
    };
    void set_done_banners(DoneBanners banners) { done_banners_ = std::move(banners); }

    // While this says yes the map presses TURN by itself as soon as it is open, as the original does after the player's
    // empire surrendered. Once per map, so a turn that cannot run does not repeat for ever.
    using TurnDemand = std::function<bool()>;
    void set_turn_demand(TurnDemand demand) { turn_demand_ = std::move(demand); }

    // A left click on the research readout of the right panel (kResearchReadout) opens the research box
    // (docs/re/research-screen.md section 5); the app installs the handler. Without one the click does nothing.
    using ResearchHandler = std::function<Transition()>;
    void set_research_handler(ResearchHandler handler) { research_handler_ = std::move(handler); }

    // Where the right panel's values come from: asked at every drawing, so they follow every order and turn at once.
    using ValuesSource = std::function<std::optional<sim::MapValues>()>;
    void set_values_source(ValuesSource source) { values_source_ = std::move(source); }
    // Takes the figures now, not only at the next drawing.
    void take_values() {
        if (values_source_) {
            view_.values = values_source_();
        }
    }
    // A left click on one of the pictures of the right panel (docs/re/galaxy-map.md "The boxes behind the panel
    // values"); the research readout goes to the research handler instead.
    using ValueBoxHandler = std::function<Transition(ValueBox box)>;
    void set_value_box_handler(ValueBoxHandler handler) { value_box_handler_ = std::move(handler); }
    // How the map was drawn last: its palette, and the style of the panel's last text.
    [[nodiscard]] const formats::Vga6Palette& screen_palette() const noexcept { return screen_palette_; }
    [[nodiscard]] const render::TextStyle& panel_text_style() const noexcept { return panel_text_style_; }

    // True when a fleet or monster icon covers the screen point. A click on such a point does not open the star
    // popup (verified in the original, #117: stars whose icon covers the star centre do not open it). The fleet
    // icons of the map (#108) install the test with their rectangles; without one every click picks a star.
    using IconHit = std::function<bool(render::Point screen)>;
    void set_icon_hit(IconHit hit) { icon_hit_ = std::move(hit); }

    // A click on a fleet icon (number into the view's fleet list, the star's screen point or the icon's for a fleet
    // between stars). The app opens the fleet panel; without a handler the click does nothing.
    using FleetHandler = std::function<Transition(GalaxyMapScreen& map, std::size_t icon, render::Point anchor)>;
    void set_fleet_handler(FleetHandler handler) { fleet_handler_ = std::move(handler); }
    // The star under a screen point (the nearest within the pick radius), nullopt when none or an icon covers it.
    [[nodiscard]] std::optional<std::size_t> star_at(render::Point at) const;
    [[nodiscard]] std::optional<std::size_t> icon_at(render::Point at) const;
    // ---- Without a mouse (docs/design/play-without-mouse.md "The galaxy map") ----
    // Five areas: GAME, the stars and fleets, the numbers of the right panel, the bar, TURN.
    [[nodiscard]] MarkFields mark_fields() const override;
    bool walk_mark(MarkStep step) override;
    // A star or a fleet of the map, also outside of its window. `at`: where a click meets it and nothing else.
    struct Spot {
        std::int64_t name = 0;  // a star has its number, a fleet kFleetSpot and its first ship
        render::Point at{};
        render::Rect lit{};  // what lights up
        bool seen = false;   // in the window of the map
    };
    static constexpr std::int64_t kFleetSpot = 1000;
    static constexpr std::int64_t kNoSpot = 2'000'000;  // the middle of the map while nothing is in sight
    [[nodiscard]] const std::vector<Spot>& spots() const;
    // The stars alone, for a fleet that looks for its goal: there a star wins over the icon beside it.
    [[nodiscard]] const std::vector<Spot>& star_spots() const;
    // How often the last search for them compared a point with the icon of a fleet (for the tests, #1956).
    [[nodiscard]] std::size_t spot_compares() const noexcept { return spot_compares_; }
    // How often the signs of the resting map were placed: once per change of what they depend on (#2096).
    [[nodiscard]] std::size_t sign_layouts() const noexcept { return sign_layouts_; }
    // The nearest of them that way from `from`; when it lies near the edge of the window or outside, the map moves
    // along. `free` says which count; none = there is nothing that way.
    std::optional<std::int64_t> walk(std::int64_t from, MarkStep step, bool stars_only,
                                     const std::function<bool(const Spot&)>& free = {});
    // Where the light begins: the star it was on last, else the home star. The app keeps the first over a turn.
    void set_light(std::optional<std::size_t>* last, std::optional<std::size_t> home) noexcept {
        light_ = last;
        home_ = home;
    }
    // The star the fleet panel's mark stands on: the map lights it, for it can lie beside the panel's own picture.
    void light_star(std::optional<std::size_t> star) noexcept { lit_star_ = star; }
    // The top-left corner of a fleet's icon on the map; nullopt for a fleet without one.
    [[nodiscard]] std::optional<render::Point> icon_position(std::size_t icon) const;
    [[nodiscard]] const sim::GalaxyView& view() const noexcept { return view_; }
    [[nodiscard]] render::Size icon_size(std::size_t icon) const;  // of its picture at this zoom
    // Marks a star and a fleet as the pointer does while it is on none (the tutorial, #527); nullopt = no longer.
    void point_out(std::optional<std::size_t> star, std::optional<std::size_t> fleet) noexcept {
        pointed_star_ = star;
        pointed_fleet_ = fleet;
    }
    // Replaces the galaxy view after an order changed the ships.
    void set_view(sim::GalaxyView view) {
        view_ = std::move(view);
        star_most_old_ = true;
        ++view_number_;
        apply_selection();
    }
    // Called at every tick while the map is the top screen: the app replaces the view after orders on other screens.
    void set_refresh(std::function<void(GalaxyMapScreen&)> refresh) { refresh_ = std::move(refresh); }
    // The fleet whose panel is open (a number into the view's fleet list): its course is drawn although the viewer
    // would not see it otherwise (docs/re/galaxy-map.md "Movement lines"). nullopt clears the selection.
    void set_selected_fleet(std::optional<std::size_t> icon) {
        selected_ = icon;
        apply_selection();
    }
    void set_trip_line(std::optional<TripLine> line) { trip_ = line; }
    // Classic (#1035): a star box and a fleet panel leave their colours (192 and up) in the original's palette, where
    // the dimming of the zoom choice finds them, until another screen has been open. `change` puts them in.
    void leave_colours(const std::function<void(formats::Vga6Palette&)>& change);
    [[nodiscard]] const formats::Vga6Palette* left_palette() const noexcept {
        return left_palette_ ? &*left_palette_ : nullptr;
    }
    void shown_again() override { left_palette_.reset(); }
    void other_opens() override {
        navigator_.end_drag();
        if (marked_name() == MarkFields::button_name(map_layout_.place(kTurnButton))) {
            forget_mark();  // whoever comes back begins on the map: one Enter too many ends no turn
        }
    }
    [[nodiscard]] render::Point pointer() const noexcept { return pointer_; }  // in canvas pixels
    // Drawn over the finished map (Remake, the player's own notes #304); `pointer` in canvas pixels, none while a box
    // lies over the map. Unset = the original's picture.
    using Decoration = std::function<void(Surface&, const GalaxyMapScreen&, std::optional<render::Point> pointer)>;
    void set_decoration(Decoration decoration) { decoration_ = std::move(decoration); }
    // The part of the canvas that shows the galaxy.
    [[nodiscard]] render::ClipRect map_area() const noexcept { return map_layout_.area(); }
    [[nodiscard]] int pointer_cursor(render::Point at) const noexcept override;

protected:
    void canvas_changed() override;

private:
    // Input: keys and clicks, zoom, the walks over fleets and stars.
    [[nodiscard]] MapExtent extent() const noexcept;
    Transition respond(const InputEvent& event);
    Transition original_key(const InputEvent& event);
    Transition zoom(int direction);
    Transition next_fleet(bool forward);
    Transition next_own_star(bool forward);
    std::optional<OriginalKeys> original_keys_{};
    bool relocating_ = false;  // the next star clicked is the goal of every relocation
    bool relocate_pointer_ = false;
    std::optional<std::uint16_t> last_fleet_ship_{};  // where F1 / F2 and F5 / F6 go on
    std::optional<std::size_t> last_star_{};
    std::optional<sim::PlayerId> walk_owner_{};  // F1 / F2 pressed over the panel of this empire's fleet
    MapZoomView* zoom_ = nullptr;
    std::int32_t zoom_step_ = 0;
    render::Point pointer_{};
    std::optional<formats::Vga6Palette> left_palette_{};
    void look();  // takes the viewport and the parallax from the camera
    [[nodiscard]] bool in_window(std::size_t star) const;
    // The seamless zoom (#600). The camera holds the goal, the glide what is shown on the way there.
    [[nodiscard]] bool seamless() const noexcept {
        return camera_ != nullptr && (visit_ || (seamless_ != nullptr && *seamless_));
    }
    void tick_visit();
    // A visit moves only the glide: the camera keeps what the player looked at.
    std::optional<MapVisit> visit_{};
    bool visit_whole_ = false;                // it ends with the whole galaxy
    void follow_glide();                      // the camera and the viewport after the glide changed
    void look_fine(const MapExtent& extent);  // the viewport for what the glide shows
    bool navigate_fine(const InputEvent& event, bool free_ground);
    void rest_glide();                     // a box opens at a star: the map stays where it is
    void hold_signs(render::Size canvas);  // the signs keep their places beside their stars while it glides
    render::TextStyle draw_map(Surface& surface, const MapViewport& viewport);
    void draw_old_pictures(Surface& surface);  // the last ones fade into the new ones
    const bool* seamless_ = nullptr;
    const bool* depth_ = nullptr;
    std::vector<float> star_most_{};  // for the view shown; worked out again when it changes
    bool star_most_old_ = true;
    bool seamless_shown_ = false;  // the viewport comes from the glide
    MapGlide glide_{};
    // The pictures before the last change of their size, and the ticks since.
    struct OldPictures {
        std::uint16_t scale = 0;
        std::int32_t ticks = 0;
    };
    std::optional<OldPictures> old_pictures_{};
    std::vector<std::int16_t> mixed_{};                     // colours between two others, found once per fade
    std::shared_ptr<std::vector<StarSigns>> held_signs_{};  // relative to their stars
    std::shared_ptr<std::vector<StarSigns>> placed_signs_{};
    std::uint16_t held_scale_ = 0;
    void run_clock(std::optional<render::Point> pointer);
    void mark_pointer(std::optional<render::Point> pointer);  // which star or icon the pointer is on
    MapCamera* camera_ = nullptr;
    MapNavigator navigator_{};
    MapLayout map_layout_{};
    std::optional<WideFrame> wide_frame_{};
    std::array<render::Sprite, kMapButtons> wide_pressed_{};  // the pressed buttons of a continued frame
    std::array<render::Sprite, kBarButtons.size()> bar_pressed_{};
    BarButtons bar_buttons_{};
    std::shared_ptr<const BarParts> bar_parts_{};
    void mend_frame();  // art_ from given_, with our words in the bar (#2626, Remake)
    // In picture order, then the two extra buttons. Another frame or size needs fresh masks.
    std::array<MapLayout::BarShape, kMapButtons + kBarButtons.size()> faces_{};
    std::optional<MapLayout> faces_of_{};
    void make_faces();
    void look_at_bar();  // whether it is the long one now
    void make_frame();   // the pictures for a canvas larger than the original's
    IconHit icon_hit_{};
    ValuesSource values_source_{};
    std::function<void(GalaxyMapScreen&)> refresh_{};
    FleetHandler fleet_handler_{};
    std::optional<TripLine> trip_{};
    std::optional<std::size_t> selected_{};
    // The places of the mark, found anew when the picture of the map has changed.
    struct SpotsOf {
        std::uint32_t view = 0;
        const GalaxyMapArt* art = nullptr;
        render::Size canvas{};
        std::array<double, 4> look{};  // scale and corner, and whether they are the seamless zoom's
        friend bool operator==(const SpotsOf&, const SpotsOf&) = default;
    };
    void find_spots() const;
    void bring_near(render::Point at);  // moves the map until the point is well inside its window
    [[nodiscard]] render::Point middle_of_map() const noexcept;
    [[nodiscard]] std::optional<std::size_t> spot_star(std::int64_t name) const;
    mutable std::optional<SpotsOf> spots_of_{};
    mutable std::vector<Spot> spots_{};
    mutable std::vector<Spot> star_spots_{};
    mutable std::size_t spot_compares_ = 0;
    std::uint32_t view_number_ = 0;
    // What the places of the resting map's signs depend on (#2096): placing them anew for every picture cost
    // milliseconds with a large galaxy.
    struct SignsOf {
        SpotsOf map{};
        std::array<double, 5>
            look{};  // what `map` lacks: the letters' scale, the whole view's, the zoom cap and corner
        Language language = Language::english;
        bool limited = false;  // star_most: large stars are held back
        friend bool operator==(const SignsOf&, const SignsOf&) = default;
    };
    [[nodiscard]] SpotsOf picture_of_map() const noexcept;
    std::optional<SignsOf> signs_of_{};
    std::size_t sign_layouts_ = 0;
    std::optional<std::size_t>* light_ = nullptr;
    std::optional<std::size_t> home_{};
    std::optional<std::size_t> lit_star_{};
    std::optional<std::size_t> pointed_star_{};  // point_out
    std::optional<std::size_t> pointed_fleet_{};
    // Marks the selected fleet in the view.
    void apply_selection() {
        for (std::size_t i = 0; i < view_.fleets.size(); ++i) {
            view_.fleets[i].selected = selected_ && *selected_ == i;
        }
    }
    Decoration decoration_{};
    StartPrompt start_prompt_{};
    bool turn_picture_ = true;
    StarHandler star_handler_{};
    ColoniesHandler colonies_handler_{};
    std::function<Transition()> game_handler_{};
    bool escape_opens_game_ = false;
    bool has_star_colonies_ = false;
    ResearchHandler research_handler_{};
    ValueBoxHandler value_box_handler_{};
    formats::Vga6Palette screen_palette_{};
    render::TextStyle panel_text_style_{};
    PlanetsHandler planets_handler_{};
    LeadersHandler leaders_handler_{};
    DiplomacyHandler diplomacy_handler_{};
    FleetsHandler fleets_handler_{};
    InfoHandler info_handler_{};
    DesignHandler design_handler_{};
    TurnHandler turn_handler_{};
    TurnHandler run_handler_{};
    DoneBanners done_banners_{};
    TurnDemand turn_demand_{};
    sim::GalaxyView view_;
    MapViewport viewport_;
    std::uint16_t saved_scale_ = 0;  // MapViewport::whole_scale as the save has it
    Parallax parallax_{};
    const OverlaySettings* overlay_settings_ = nullptr;
    const bool* relocation_lines_ = nullptr;
    MapOverlays overlays_{};
    std::uint32_t ticks_ = 0;  // screen ticks (black hole frames)
    PassClock passes_{};
    void apply_held_counters() noexcept;
    HeldCounters held_{};
    std::uint32_t pass_count_ = 0;  // passes of the original since the screen opened
    std::shared_ptr<const GalaxyMapArt> art_;
    std::shared_ptr<const GalaxyMapArt> given_{};  // the art as loaded
    ArtSource art_source_{};
    std::shared_ptr<const GalaxyMapArt> plates_{};  // the same without the bar's words (mend_frame)
    render::SmoothPainter painter_{};               // for the pictures of art_
    std::shared_ptr<AreaPainter> area_painter_{};
};

}  // namespace openmoo2::ui
