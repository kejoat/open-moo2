// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The star system popup of the galaxy map (issue #88, docs/re/star-system-popup.md; verified against captures of the
// original): a 347x273 box next to the clicked star showing the sun, one orbit ring per planet (cut open where the
// planet sits), the planets with their light and colour shading and the owner markers, and the title. An unexplored
// star shows its description paragraph instead. The icon of one of the player's own colonies opens the colony screen
// (docs/re/colony-screen.md "Opening and leaving the screen"); the CLOSE button and Escape close the box.
// The planet under the pointer gets corner brackets and a darkened info box (docs/re/star-system-popup.md "Hover").
// The bottom bar shows one icon per fleet owner and the gate icons; hovering one shows its tooltip box (docs/re/
// star-system-popup.md "Hover texts").
#include <algorithm>
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/picture.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/sim/colony_view.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/box_drag.hpp"
#include "openmoo2/ui/growing_box.hpp"
#include "openmoo2/ui/pass_clock.hpp"
#include "openmoo2/ui/running_frames.hpp"
#include "openmoo2/ui/screen.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::ui {

inline constexpr render::Size kPopupSize{347, 273};
inline constexpr render::ClipRect kPopupClip{22, 22, 527, 421};     // the galaxy map window
inline constexpr render::Point kPopupRingAt{29, 59};                // ring and asteroid pictures, relative to the box
inline constexpr render::Point kPopupPlanetBase{172, 135};          // planet sprite corner = base + (dx, dy) - dim / 2
inline constexpr render::Rect kPopupTitle{0, 0, 348, 48};           // relative to the box: here it can be dragged
inline constexpr std::int32_t kPopupTitleRows = 43;                 // what stays in sight at the lower edge
inline constexpr render::Rect kPopupCloseButton{263, 236, 67, 23};  // relative to the box: the pressed picture's place
inline constexpr render::Point kInfoBoxAt{15, 49};                  // info box top-left, relative to the box
inline constexpr std::int32_t kInfoPitch = 13;
inline constexpr std::array<std::int32_t, 5> kPlanetDims{19, 20, 22, 22, 24};  // drawn planet width by size 0..4
inline constexpr std::array<std::uint8_t, 10> kShadingPercent{0, 4, 9, 15, 22, 30, 39, 48, 56, 64};
inline constexpr std::size_t kPlanetPaletteFirst = 192;  // colours 192..255 hold the planet palettes
inline constexpr std::size_t kPlanetPaletteCount = 64;

// The same drawing routine serves two screens: the galaxy map's popup (a framed box with a title) and the leaders
// screen's colony page (docs/re/leaders-screen.md "System display"): no frame and no title, the sun at fixed
// coordinates, the fleet strip at the bottom left and the gate icons moved up. Everything stays relative to `origin`;
// on the leaders screen the origin lies outside the box (the box is cut out of the screen by the background).
enum class PopupLayout : std::uint8_t { popup, leaders };
inline constexpr render::Point kLeadersSystemOrigin{296, -27};

// Where the box sits for a star at this screen position (four quadrants around 253 / 200, clamped to the map
// window): the top-left corner of the box.
[[nodiscard]] render::Point popup_origin(render::Point star_screen) noexcept;

// The orbit position of a planet: pixel offsets from the sun's centre and the light frame 0..31.
struct OrbitPlacement {
    std::int32_t dx = 0;
    std::int32_t dy = 0;
    std::int32_t frame = 0;
    friend bool operator==(const OrbitPlacement&, const OrbitPlacement&) = default;
};
// `star` = star number, `orbit` 0..4, `stardate_x10` = stardate x 10 (35001 at 3500.1).
[[nodiscard]] OrbitPlacement orbit_placement(std::uint32_t star, std::uint32_t orbit,
                                             std::uint32_t stardate_x10) noexcept;

// One planet of the box, everything loaded and positioned.
struct PopupPlanet {
    std::uint8_t orbit = 0;
    std::uint8_t kind = 3;  // 1 asteroid field, 2 gas giant, 3 planet
    OrbitPlacement place{};
    std::int32_t dim = 0;                                         // drawn width (kPlanetDims)
    render::Point corner{};                                       // sprite top-left relative to the box
    std::shared_ptr<const formats::Picture> picture{};            // frame count and the 22-colour palette part
    std::vector<std::shared_ptr<const render::Sprite>> frames{};  // every frame of the planet picture
    std::vector<std::shared_ptr<const render::Sprite>> masks{};   // the 31 shading frames (empty for asteroid fields)
    std::shared_ptr<const render::Sprite> ring{};
    std::shared_ptr<const render::Sprite> marker{};
    render::Point marker_corner{};
    std::uint8_t marker_colour = 0;  // the owner's colour number, for the accessibility sign (#297)
    bool own = false;                // a colony or an outpost of the viewer: a click on it does something
    std::uint16_t colony = sim::kNoColony;
    std::vector<std::string> info{};        // the hover box's lines (top to bottom)
    std::vector<std::int32_t> info_gaps{};  // extra pixels above each line (same size as info)
    std::uint8_t bracket_base = 6;  // first screen colour of the bracket's ramp (6: no colony, else the owner's colour)
    std::uint8_t bracket_colour = 0;  // the owner's colour number: a new one is made from the ramp of an old one
};

// The tooltip box of a strip or gate icon: the lines are the player's own data (strings of the data's language).
struct PopupTip {
    enum class Kind : std::uint8_t {
        fleet,    // title (racial fleet label) and one indented line per ship kind
        monster,  // the name of the fleet's first ship, one line
        gate,     // a paragraph that wraps at the width of its label
    };
    Kind kind = Kind::fleet;
    std::string title{};
    std::vector<std::string> lines{};
    std::string label{};  // gate: the label without the owners (its width limits the paragraph)
    std::string text{};   // gate: the label followed by the owners and a closing bracket
    std::array<std::uint8_t, 8> colours{};
};

// One icon of the bottom strip (a fleet of one empire or monster owner) or a gate icon.
struct PopupIcon {
    std::uint8_t owner = 0;
    std::uint8_t colour = 8;  // the owner's picture number (sim::colour_picture); 8 = none (gates)
    std::shared_ptr<const render::Sprite> sprite{};  // frame 0
    render::Point corner{};                          // relative to the box
    // Every frame of a strip icon: the hovered icon plays them (a non-hovered one shows frame 0 every time).
    std::vector<std::shared_ptr<const render::Sprite>> frames{};
    render::Rect field{};  // the mouse field, relative to the box
    std::optional<PopupTip> tip{};
};

// What the pointer is on and the animation phases (the original keeps them in its picture buffers).
struct PopupHover {
    std::optional<std::size_t> planet{};  // index into art.planets
    std::optional<std::size_t> ship{};    // index into art.ships
    std::optional<std::size_t> gate{};    // index into art.gates
    std::uint32_t bracket_frame = 0;      // frame 0..6 of the bracket picture (it pulses)
    std::uint32_t icon_frame = 1;         // frame of the hovered fleet icon
};

// Everything the box draws, loaded once.
struct StarSystemPopupArt {
    std::shared_ptr<RunningFrames> running = std::make_shared<RunningFrames>();  // shared by every window
    PopupLayout layout = PopupLayout::popup;
    bool ring_cut_now = false;  // the ring's gap has the planet's present frame, not that of the pass before
    bool explored = false;
    bool new_colours = false;  // shows an empire beyond the eighth: the palette gets its colours
    std::shared_ptr<const render::Sprite> frame{};
    std::shared_ptr<const render::Sprite> close_pressed{};          // CLOSE while the button is held on it
    std::vector<std::shared_ptr<const render::Sprite>> brackets{};  // the hover corner brackets, every frame
    std::shared_ptr<const render::Sprite> sun{};
    render::Point sun_corner{};
    bool sun_after_planets = false;
    std::vector<PopupPlanet> planets{};  // back to front (ascending sprite y, as the original sorts them)
    std::shared_ptr<const render::FontSet> fonts{};
    std::string title{};
    std::string description{};  // the unexplored star's paragraph
    // The panel over an explored black hole with a guard ("Monster panel"); `frame` empty: no panel.
    struct GuardPanel {
        std::shared_ptr<const render::Sprite> frame{};
        std::shared_ptr<const render::Sprite> picture{};
        std::string title{};
        std::string text{};
    } guard{};
    std::string special_line{};      // the right-aligned line at the bottom right of the system display (a wormhole)
    std::vector<PopupIcon> ships{};  // the fleet strip, in owner order (the draw order)
    std::vector<PopupIcon> gates{};
};

// Options of the box. Classic with the bug-fix option `fix.popup.colony_ship_count` off sets
// `colony_ship_stack_leftover` (docs/re/original-bugs.md, #167); the default prints the real count.
struct PopupOptions {
    bool colony_ship_stack_leftover = false;
    // The star report of an arrival (docs/re/colonise-question.md): the title is this text (already formatted)
    // instead of the system's name line.
    std::string title_override{};
    // The choice of a target for a battle cuts the rings like the leaders screen (docs/re/star-system-popup.md).
    bool ring_cut_now = false;
};

// Where the arrival report's box stands: centred on the screen (not at the star as the popup of a click).
inline constexpr render::Point kArrivalReportOrigin{147, 104};

// The number the original prints in a plural colony ship line of the fleet tooltip: its formatter gets no count, so
// "%2d" reads the first four bytes of the line buffer, which still hold the previous text (the last class line, else
// the title), as a little-endian 32-bit integer. Bytes missing from a text shorter than four are taken as 0
// (stand-in: the original has stale stack bytes there; never seen). Verified live (2026-12-15, #167).
[[nodiscard]] std::int32_t stack_leftover_count(std::string_view previous_text) noexcept;

// Loads everything the box of `view` draws. Errors name the archive, the entry and the problem.
[[nodiscard]] Expected<std::shared_ptr<const StarSystemPopupArt>, std::string> load_star_system_popup_art(
    Assets& assets, const sim::StarSystemView& view, PopupLayout layout = PopupLayout::popup,
    const PopupOptions& options = {});

// Draws the box with its top-left corner at `origin` (clip: the map window). `frame_counter` is the original's global
// popup frame counter: planet frame = counter % frame count. The screen palette gets colours 192..255.
// `hover`: the planet under the pointer (brackets and info box), the fleet or gate icon (tooltip) and the frames.
// The mouse field of a planet relative to the box. It is wider than the picture by one pixel and stands beside it: two
// pixels right and down in the box over the map, one pixel left and up on the leaders screen (0xA1C74 with the offsets
// of its callers).
[[nodiscard]] render::Rect popup_planet_field(const StarSystemPopupArt& art, const PopupPlanet& planet) noexcept;

// Where the corner brackets of a planet stand when the box is at `origin`: round the picture's middle, whatever the
// field is. 35 x 35, the size of their picture.
[[nodiscard]] render::Rect popup_planet_brackets(const PopupPlanet& planet, render::Point origin,
                                                 render::Size picture = {35, 35}) noexcept;

// The orbit whose ellipse is the nearest to a point, relative to the point the original measures from (171, 134 of the
// box); none near the sun and far outside. An asteroid belt is under the pointer along its whole orbit (0xEBFCB).
[[nodiscard]] std::optional<std::uint8_t> popup_orbit_at(render::Point from_centre) noexcept;
inline constexpr render::Point kPopupOrbitCentre{171, 134};

// The original's first picture of a system after it was loaded (docs/re/leaders-screen.md "The first pass").
struct PopupFirstPass {
    bool no_planets = false;                     // neither planets nor orbits, only the marks of the colonies
    const StarSystemPopupArt* fleets = nullptr;  // the system whose fleet icons still stand there; null = its own
};

void draw_star_system_popup(Surface& surface, const StarSystemPopupArt& art, render::Point origin,
                            std::uint32_t frame_counter, const PopupHover& hover = {},
                            const PopupFirstPass& first = {});

// Colours 192..255 of `palette` as the box of `art` sets them: those of its planets.
void popup_planet_colours(const StarSystemPopupArt& art, formats::Vga6Palette& palette);
// The same for one planet picture with its palette part, in a game with more than eight empires: their colours in
// `palette` stay. Returns the entry of every value of the picture.
[[nodiscard]] std::array<std::uint8_t, 256> planet_colours_beside_empires(const formats::PalettePart& part,
                                                                          formats::Vga6Palette& palette);

// More than eight empires: when the fleets' icons would run into the gates or out of the strip (last column `end`),
// they stand closer, in the order in which they are drawn, and each answers where it is not covered.
void fit_ship_strip(std::vector<PopupIcon>& ships, std::int32_t end);

// Which planet, fleet icon or gate icon the pointer is on in a box drawn at `origin` (the original keeps the last
// matching planet field; fleet and gate fields win over planets, a belt comes last). Keeps the animation phases of
// `previous`. `belt_shift`: how far the place where a belt answers lies beside its picture (kLeadersBeltShift).
[[nodiscard]] PopupHover popup_hover_at(const StarSystemPopupArt& art, render::Point origin, render::Point pos,
                                        const PopupHover& previous, render::Point belt_shift = {});
// The same in a window that keeps on showing what the pointer was on last, while it is on nothing (Classic, #1775).
[[nodiscard]] PopupHover popup_hover_kept(const StarSystemPopupArt& art, render::Point origin, render::Point pos,
                                          const PopupHover& previous);
// The original's leaders screen looks for belts round (477, 151), the middle of the star box at its place there, not
// round the sun it draws at (467, 107).
inline constexpr render::Point kLeadersBeltShift{10, 44};
// Whether what is pointed at is a planet with a field of its own in the original: a belt has none.
[[nodiscard]] bool popup_planet_has_field(const StarSystemPopupArt& art, const PopupHover& on) noexcept;

// The places of such a box for a player without a mouse (docs/design/play-without-mouse.md): its planets by orbit, then
// what else is wanted, each where popup_hover_at finds exactly it. `seen`: the part of the screen in which they count.
struct PopupMarks {
    render::Rect seen{0, 0, kScreenSize.w, kScreenSize.h};
    bool ships = false;
    bool gates = false;
};
// The names of the places (MarkFields::names).
inline constexpr std::int64_t kPopupShipName = 100;  // + the owner; a planet has its orbit, 0 to 4
inline constexpr std::int64_t kPopupGateName = 200;  // + the number of the icon
[[nodiscard]] MarkFields popup_mark_fields(const StarSystemPopupArt& art, render::Point origin, const PopupMarks& what);
// The mark begins on the place with this name, if there is one.
void begin_mark_at(MarkFields& fields, std::optional<std::int64_t> name) noexcept;

// Classic (#1034): the original looks for a belt under the pointer once before it has drawn the new box, so round the
// corner of the box it drew last ({0, 0} before the first one). The belt of the new star found there; none: nullopt.
[[nodiscard]] std::optional<std::size_t> popup_belt_by_corner(const StarSystemPopupArt& art, render::Point corner,
                                                              render::Point pointer) noexcept;

// One pass of the original later: the pulse of the brackets of a hovered planet and the frames of a hovered fleet icon.
void popup_advance_animation(const StarSystemPopupArt& art, PopupHover& hover) noexcept;

// The lines a paragraph breaks into (the original's printer: breaks at spaces, a word wider than the line is split).
[[nodiscard]] std::vector<std::string> wrap_paragraph(const render::FontSet& fonts, const render::TextStyle& style,
                                                      std::string_view text, std::int32_t max_width);

// The box over the galaxy map: hover, CLOSE, clicks on own colonies and fleet icons.
class StarSystemPopup final : public MapBoxScreen {
public:
    // `open_colony` is called with the colony index of an own colony or outpost that was clicked; it returns the
    // transition (the app pushes the colony screen or the notice of an outpost, or stays when it could not be built).
    using OpenColony = std::function<Transition(std::uint16_t colony)>;
    StarSystemPopup(std::shared_ptr<const StarSystemPopupArt> art, render::Point origin, OpenColony open_colony);
    // A right click on a planet (not a gas giant or asteroid field): the box with the facts of the planet of this
    // orbit.
    using PlanetFacts = std::function<Transition(std::uint8_t orbit)>;
    void set_planet_facts(PlanetFacts facts) { planet_facts_ = std::move(facts); }

    // How the box works with the map below it; without them it is modal.
    struct MapHooks {
        // Input outside the box that belongs to the map (GalaxyMapScreen::pass_for, canvas pixels).
        std::function<BoxPass(const InputEvent& event)> pass{};
        // A click on the ship icon of `owner` in the strip: the fleet panel, pushed.
        std::function<Transition(std::uint8_t owner)> open_fleet{};
        std::function<Transition()> reopen{};  // the box comes back after the screen that hid it
        std::optional<std::size_t> star{};     // the star of the box: the map marks its name
        std::function<bool()> long_bar{};      // GalaxyMapScreen::long_bar
        bool movable = false;                  // Classic: the title can be dragged (#986, box_drag.hpp)
    };
    void set_map_hooks(MapHooks hooks) { map_ = std::move(hooks); }

    // Classic: names the belt the original finds by mistake while the box opens (popup_belt_by_corner), until the mouse
    // moves. `corner` is where the last box was drawn; this one writes its own place there. `pointer`: in the box's
    // frame.
    void open_like_original(std::shared_ptr<render::Point> corner, render::Point pointer);

    // A strip outside the box with something of the Remake (the player's note of the star, #304). Unset = none.
    struct Footer {
        render::Rect rect{};  // in the box's own frame
        std::function<void(Surface&, render::Rect)> draw{};
        std::function<Transition()> open{};  // a left click on it, or its key
    };
    void set_footer(Footer footer) { footer_ = std::move(footer); }
    [[nodiscard]] Transition open_footer() { return footer_.open ? footer_.open() : Transition::stay(); }
    [[nodiscard]] render::Point origin() const noexcept { return origin_; }
    [[nodiscard]] const StarSystemPopupArt& art() const noexcept { return *art_; }
    [[nodiscard]] const PopupHover& hover() const noexcept { return hover_; }

    [[nodiscard]] std::string_view name() const noexcept override { return "star-system-popup"; }
    [[nodiscard]] ScreenHelp help() const override {
        return help::map_popup(whole_picture(), {frame_x(), frame_y()}, box_scale(), map_.long_bar && map_.long_bar());
    }
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    Transition handle(const InputEvent& event) override;
    // Classic: either button pulls the box aside by its title (#986).
    [[nodiscard]] PressUse press_use(render::Point at, MouseButton /*button*/) const override {
        return map_.movable && title().contains(at) ? PressUse::own : PressUse::waits;
    }
    void press_lost() override {
        drag_.let_go();
        close_held_ = close_lit_ = false;
    }
    [[nodiscard]] KeyUse original_key_use(const InputEvent& key) const override {
        return key.key == Key::enter ? KeyUse::click : KeyUse::own;
    }
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override;
    // Every planet, fleet and gate, also those a click does nothing with: the mark tells about them as the pointer
    // does.
    [[nodiscard]] MarkFields mark_fields() const override;
    [[nodiscard]] render::Rect close_field() const noexcept {
        return {origin_.x + kPopupCloseButton.x, origin_.y + kPopupCloseButton.y, kPopupCloseButton.w,
                kPopupCloseButton.h};
    }
    [[nodiscard]] ClickSound click_sound(render::Point at) const override;
    Transition uncovered() override {
        Transition back = map_.reopen ? map_.reopen() : Transition::stay();
        if (auto* again = dynamic_cast<StarSystemPopup*>(back.next.get())) {
            (void)again->stand_on(side_of_map_box(origin_));
        }
        return back;
    }
    // While the box is dragged the map's background stands still below it, without the mark of the star (0x84DB2).
    [[nodiscard]] std::optional<LiveBox> live_box() const override {
        return map_.pass && !drag_.held() ? std::optional{LiveBox{.box = shown(), .star = map_.star}} : std::nullopt;
    }
    [[nodiscard]] bool takes_beside(render::Point at) const override {
        return footer_.open && footer_.rect.contains(at);
    }
    [[nodiscard]] bool holds_map() const noexcept override { return drag_.held(); }
    Transition tick() override;
    void draw(Surface& surface) override;
    void guide_place(const GuideAsk& ask, GuideAnswer& answer) const override;

private:
    render::Rect reanchor(render::Point anchor, std::optional<MapBoxSide> side) override;
    [[nodiscard]] render::Point corner() const noexcept override { return origin_; }
    [[nodiscard]] render::Rect title() const noexcept;  // where a press begins to drag the box
    // The part of the box inside the map window: pushed down it looks out with its title only.
    [[nodiscard]] render::Rect shown() const noexcept {
        return {origin_.x, origin_.y, kPopupSize.w, std::min(kPopupSize.h, kPopupClip.y2 + 1 - origin_.y)};
    }
    std::shared_ptr<const StarSystemPopupArt> art_;
    render::Point origin_;
    BoxDrag drag_{};
    OpenColony open_colony_;
    PlanetFacts planet_facts_{};
    bool close_held_ = false;  // the left button went down on CLOSE
    bool close_lit_ = false;   // ... and the pointer is on it
    MapHooks map_{};
    Footer footer_{};
    PassClock passes_{};
    PopupHover hover_{};
    std::shared_ptr<render::Point> corner_drawn_{};  // Classic: where the last box stood, for the next one
    std::optional<render::Point> opened_at_{};       // the pointer while the belt named at the opening is shown
};

struct FindBoxArt;  // arrival_report_screen.hpp

// The choice of a planet for a new colony or outpost (docs/re/colonise-question.md "The planet choice"): the same box
// with a title of its own; a click on any body of the star picks it.
class PlanetChoiceScreen final : public Screen {
public:
    // Classic: the facts and the corners of a planet stay when the pointer goes on to an empty place (#1775).
    void set_original(bool on) { original_ = on; }
    // What the ship found there, over the box at first (#1753): the notice about a leader, or the box of a find.
    void set_find(std::shared_ptr<const FindBoxArt> box, std::unique_ptr<Screen> leader) {
        find_ = std::move(box);
        first_ = std::move(leader);
    }
    using Pick = std::function<Transition(PlanetChoiceScreen& self, std::uint8_t orbit)>;
    using Close = std::function<Transition()>;
    PlanetChoiceScreen(std::shared_ptr<const StarSystemPopupArt> art, render::Point origin, Pick pick, Close close);

    [[nodiscard]] std::string_view name() const noexcept override { return "planet-choice"; }
    // Remake: none while the notice about a leader is open, whose right click explains a skill (#1872).
    [[nodiscard]] ScreenHelp help() const override {
        return !original_ && first_ ? ScreenHelp{} : help::whole_screen(help::kPlanetChoice, HelpLook::map);
    }
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    Transition handle(const InputEvent& event) override;
    void set_remake_input(bool on) noexcept override {
        Screen::set_remake_input(on);
        if (first_) {
            first_->set_remake_input(on);
        }
    }
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override;
    void press_lost() override {
        if (first_) {
            first_->press_lost();
        }
    }
    Transition tick() override;
    // A planet picked here is settled. Not asked yet while a find or the notice about a leader lies over it: the click
    // that closes that has not seen the choice.
    [[nodiscard]] std::optional<std::int64_t> binding_question() const override {
        return first_ || find_ ? std::nullopt : std::optional<std::int64_t>{0};
    }
    [[nodiscard]] KeyUse original_key_use(const InputEvent& key) const override {
        return key.key == Key::enter ? KeyUse::click : KeyUse::own;
    }
    void draw(Surface& surface) override;
    void guide_place(const GuideAsk& ask, GuideAnswer& answer) const override;
    [[nodiscard]] MarkFields mark_fields() const override;
    // The planet the mark begins on: one that can be picked.
    void set_likely(std::optional<std::uint8_t> orbit) noexcept { likely_ = orbit; }
    // What happens to this box once the box above it (the question about the picked planet) is gone.
    void finish(Transition next) { next_ = std::move(next); }

private:
    std::shared_ptr<const StarSystemPopupArt> art_;
    std::shared_ptr<const FindBoxArt> find_{};
    bool original_ = false;
    std::unique_ptr<Screen> first_{};
    render::Point origin_;
    Pick pick_;
    Close close_;
    PassClock passes_{};
    PopupHover hover_{};
    std::optional<std::uint8_t> likely_{};
    Transition next_{};
};

}  // namespace openmoo2::ui
