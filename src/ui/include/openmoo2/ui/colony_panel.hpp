// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The texts and readouts of the colony screen (issue #244, docs/re/colony-screen.md "Texts and readouts"): title and
// population line, system panel, garrison row, officer panel, morale faces, production panel, the name of what is under
// the pointer and the colonists carried at the pointer. colony_screen.cpp draws them between its own layers in the
// original's order. Every text comes from the player's own data.
#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/sim/colony_panel_view.hpp"
#include "openmoo2/sim/colony_view.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/surface.hpp"
#include "openmoo2/ui/wide_colony.hpp"

namespace openmoo2::ui {

// The original's coordinates (640x480).
inline constexpr render::Point kSystemPanelAt{7, 24};  // the lines are kSystemPanelPitch apart
inline constexpr std::int32_t kSystemPanelPitch = 24;
inline constexpr render::Point kTransportButtonAt{307, 159};  // while a colonist is without work
inline constexpr render::Point kOfficerFrameAt{544, 351};
inline constexpr render::Rect kOfficerField{550, 357, 74, 89};
inline constexpr render::Rect kAutobuildField{525, 26, 106, 12};
inline constexpr std::int32_t kGarrisonPitch = 30;
inline constexpr std::int32_t kScreenBottom = 479;

// What the pointer is over.
struct ColonyHover {
    enum class Kind : std::uint8_t { none, building, satellite, garrison, pop };
    Kind kind = Kind::none;
    std::uint8_t a = 0;  // building: grid cell (a, b); satellite: slot; garrison: 0 infantry, 1 vehicles; pop: index
    std::uint8_t b = 0;
    friend bool operator==(const ColonyHover&, const ColonyHover&) = default;
};

// A hovered picture is drawn darkened in every other phase of this many hundredths of a second.
inline constexpr std::uint32_t kColonyBlink = 30;

// What changes while the screen is open. `clock` counts hundredths of a second, the original's clock.
struct ColonyFrameState {
    std::uint32_t clock = 0;
    ColonyHover hover{};
    bool carrying = false;  // the player has picked up colonists: the idle ones hang at the pointer
    std::optional<render::Point> pointer{};
    bool choosing = false;  // under the box with the colonies and the boxes after it: CHANGE and BUY are not lit
};

// A picture of the panel and where it is drawn.
struct ColonyPanelSprite {
    std::shared_ptr<const render::Sprite> sprite{};
    render::Point at{};
    std::shared_ptr<const render::Sprite> pressed{};  // of a button: held down
};

// One drawn group of the garrison row: `count` icons from slot `first`, or one icon and the number when `numbered`.
struct GarrisonGroup {
    std::shared_ptr<const render::Sprite> sprite{};
    std::uint8_t kind = 0;  // 0 infantry, 1 vehicles
    std::int32_t count = 0;
    std::int32_t first = 0;
    std::int32_t slots = 0;
    bool numbered = false;
    std::int32_t rows = 0;                                // ColonyPlaces::bottom_y
    [[nodiscard]] render::Point corner() const noexcept;  // of the first icon
    [[nodiscard]] render::Rect field() const noexcept;    // the mouse field
};

// The garrison row for `marines` infantry and `armour` vehicle units, without pictures: infantry
// first, a kind without units takes no slot. More units than fit into `width` at full step are shown as a number.
[[nodiscard]] std::vector<GarrisonGroup> garrison_row(std::int32_t marines, std::int32_t armour,
                                                      std::int32_t width = 260);

// Fills the panel's texts from the player's data.
struct ColonyPanelTexts {
    std::shared_ptr<const formats::StringTable> e{};
    std::shared_ptr<const formats::StringTable> h{};
    std::shared_ptr<const std::vector<std::string>> tech{};
    unsigned language = 0;             // Assets::language()
    Assets::QueuedShipNames queued{};  // what a mod calls the support ships in the queue
    [[nodiscard]] std::string e_string(std::size_t number) const;
    [[nodiscard]] std::string building_name(std::uint8_t id) const;  // the building's own name
    [[nodiscard]] std::string cell_name(std::uint8_t id) const;      // houses and ruins share one name each
    [[nodiscard]] std::string planet_name(const sim::ColonyPanelView& view) const;
    [[nodiscard]] std::string title(const sim::ColonyPanelView& view) const;
    [[nodiscard]] std::string population(const sim::ColonyPanelView& view) const;
    [[nodiscard]] std::string planet_line(const sim::PanelPlanet& planet) const;
    [[nodiscard]] std::string item_name(const sim::QueueHead& head) const;
    // The text of the garrison: how many units of a kind (0 infantry, 1 vehicles).
    [[nodiscard]] std::string garrison(const sim::ColonyPanelView& view, std::uint8_t kind) const;
    // The text of a colonist: conquered, race, job; another order in the Italian data.
    [[nodiscard]] std::string colonist(const sim::ColonyPanelView& view, const sim::PopSight& pop) const;
};

// Everything the readouts draw for one colony.
struct ColonyPanelArt {
    ColonyPlaces places{};  // what the positions below are for
    sim::ColonyPanelView view{};
    std::vector<sim::PopSight> pops{};  // the colonists, for their names
    std::shared_ptr<const render::FontSet> fonts{};
    ColonyPanelTexts texts{};
    std::vector<ColonyPanelSprite> system{};                        // planet pictures and the marks of the five lines
    std::array<render::Rect, sim::kOrbitSlots> planet_field{};      // the mouse fields of the planet pictures
    std::vector<std::shared_ptr<const render::Sprite>> own_mark{};  // frames of the mark at the colony's own line
    std::vector<GarrisonGroup> garrison{};
    std::vector<ColonyPanelSprite> morale{};
    ColonyPanelSprite officer_frame{};
    ColonyPanelSprite officer_portrait{};
    ColonyPanelSprite product{};                                   // ship, colonist, spy or satellite
    std::shared_ptr<const render::Sprite> product_building{};      // drawn by the bottom centre of its pixels
    std::array<ColonyPanelSprite, 2> progress{};                   // the bar's two parts
    ColonyPanelSprite buy_button{};                                // only while the item can be bought
    ColonyPanelSprite transport_button{};                          // empty while every colonist works
    std::shared_ptr<const render::Sprite> carried_mark{};          // at the pointer
    std::vector<std::shared_ptr<const render::Sprite>> carried{};  // the idle colonists
};

[[nodiscard]] Expected<std::shared_ptr<const ColonyPanelArt>, std::string> load_colony_panel_art(
    Assets& assets, const sim::ColonyView& colony, const sim::ColonyPanelView& view);
// Moves everything to its place on a canvas of another size.
void place_colony_panel(ColonyPanelArt& art, const ColonyPlaces& places);

// RACEICON.LBX entry of one colonist: with the tool of his job (an idle one keeps the tool of the old job),
// conquered, native, android.
[[nodiscard]] std::size_t colonist_picture(const sim::PopSight& pop) noexcept;

// The colonists in the order the original draws them: ordinary ones, natives, androids; each first the unconquered
// ones; by empire number (9, 0 .. 8); by place in the list. Indices into `pops`.
[[nodiscard]] std::vector<std::size_t> colonist_order(const std::vector<sim::PopSight>& pops);

// Darkens an area to half its brightness with the screen's own blend table (the original's blend class 0).
void darken_area(Surface& surface, const render::Rect& area);

// Draws a picture darkened (blend class 2) without its translucent pixels, inside the clip rectangle: what is under
// the pointer, every other blink phase.
void draw_darkened(Surface& surface, const render::Sprite& sprite, render::Point at);

// Draws a building with the bottom centre of its pixels at `at` (one row below the last one), without its translucent
// pixels, cut at `window`: the item a colony builds, here and on the build screen.
void draw_product_building(Surface& surface, const render::Sprite& sprite, render::Point at,
                           const render::ClipRect& window);

// The parts, each drawn over what is there, in the original's places.
void draw_colony_system_panel(Surface& surface, const ColonyPanelArt& art);
void draw_colony_garrison(Surface& surface, const ColonyPanelArt& art);
void draw_colony_officer(Surface& surface, const ColonyPanelArt& art);
void draw_colony_morale(Surface& surface, const ColonyPanelArt& art);
void draw_colony_no_farming(Surface& surface, const ColonyPanelArt& art);
void draw_colony_title(Surface& surface, const ColonyPanelArt& art, std::uint32_t clock);
void draw_colony_product(Surface& surface, const ColonyPanelArt& art);
void draw_colony_own_mark(Surface& surface, const ColonyPanelArt& art, std::uint32_t clock);
// The line at the bottom that names what is under the pointer.
void draw_colony_hover_text(Surface& surface, const ColonyPanelArt& art, const std::string& text);
// A colony's name in the send box, squeezed into `width` x `height`; `alarm` = in red.
void draw_colony_label(Surface& surface, const ColonyPanelArt& art, const std::string& text, bool alarm,
                       render::Point at, std::int32_t width, std::int32_t height);
// The idle colonists at the pointer.
void draw_colony_carried(Surface& surface, const ColonyPanelArt& art, render::Point pointer);

// The original's blinking: frame 0 .. `frames` - 1 of a picture that changes every `period` hundredths of a second.
[[nodiscard]] constexpr std::uint32_t colony_cycle(std::uint32_t clock, std::uint32_t period,
                                                   std::uint32_t frames) noexcept {
    return clock / period % frames;
}

}  // namespace openmoo2::ui
