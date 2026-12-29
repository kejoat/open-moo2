// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The colony screen (issues #86, #184, #196, #244), Classic presentation: the layers the original draws, in its order
// (docs/re/colony-screen.md, verified pixel for pixel against DOSBox captures): stars, backdrop landscape, roads,
// panel, system panel, building grid, satellites, garrison, officer, population and production icons, texts and the
// buttons. The texts and the readouts beside the icon rows are in ui/colony_panel.hpp. The screen sends MoveColonists,
// CHANGE and BUY through its handlers.
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/sim/colony_view.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/colony_layout.hpp"
#include "openmoo2/ui/colony_panel.hpp"
#include "openmoo2/ui/screen.hpp"
#include "openmoo2/ui/wide_colony.hpp"
#include "openmoo2/ui/wide_landscape.hpp"

namespace openmoo2::ui {

// Positions of the Classic colony screen (640x480), the original's coordinates.
inline constexpr render::Rect kColonyPanel{0, 0, 640, 151};
inline constexpr render::Point kReturnButtonAt{556, 459};
inline constexpr render::Point kLeadersButtonAt{556, 427};
inline constexpr render::Point kChangeButtonAt{519, 123};
// BUY (COLPUPS.LBX 2, 38 x 22, drawn while the item can be bought; the frame picture holds the dim one).
inline constexpr render::Rect kColonyBuyField{590, 123, 38, 22};
inline constexpr render::Point kGovernmentIconAt{310, 32};
inline constexpr std::int32_t kSatelliteY = 162;
inline constexpr std::int32_t kSatelliteCentreX = 295;
inline constexpr std::int32_t kSatellitePitch = 50;
inline constexpr std::int32_t kPopRowX = 310;
inline constexpr std::int32_t kPopRowWidth =
    190;  // 510 - 310 - 30 / 3: a longer row is squeezed (8 icons give pitch 23, verified)
inline constexpr std::int32_t kPopFieldWidth = 200;  // the mouse field of a row
inline constexpr std::int32_t kProductionRowX = 128;
inline constexpr std::int32_t kProductionRowWidth = 167;  // a row of more than 8 icons is squeezed (301 - 128 - 20 / 3)
// The mouse fields of what the colony yields: morale, then the production rows; the title's field opens the choice
// about conquered people again while they are killed.
enum class ColonyNumber : std::uint8_t { morale, money, food, industry, research };
inline constexpr std::array<render::Rect, 5> kColonyNumberFields{
    {{310, 32, 201, 30}, {128, 32, 174, 30}, {128, 62, 174, 30}, {128, 92, 174, 30}, {128, 122, 174, 30}}};
inline constexpr render::Rect kColonyTitleField{0, 0, 640, 20};
// Production rows top to bottom: BC, food, industry, research (kinds 3, 0, 1, 2 of sim::ColonyView::production).
inline constexpr std::array<std::size_t, sim::kProductionKinds> kProductionRowKind{3, 0, 1, 2};
inline constexpr std::array<std::int32_t, sim::kProductionKinds> kProductionRowY{32, 64, 94, 124};

// Picture of a satellite building (COLONY.LBX 9 + n), nullopt for every other building id.
[[nodiscard]] std::optional<std::size_t> colony_satellite_picture(std::uint8_t building) noexcept;

// A picture and where it is drawn.
struct PlacedSprite {
    std::shared_ptr<const render::Sprite> sprite{};
    render::Point at{};
    std::shared_ptr<const render::Sprite> pressed{};  // of a button: held down
};

// Everything the colony screen draws for one colony, loaded once (Assets); positions are already worked out.
struct ColonyScreenArt {
    char auto_build_key = 'a';                                      // Classic; u with Spanish and Italian data
    ColonyPlaces places{};                                          // what the positions below are for
    formats::Vga6Palette base_palette{};                            // FONTS.LBX palette 1
    std::shared_ptr<const formats::PaletteEntry> pointer_images{};  // the same palette entry: the mouse pointers
    std::optional<formats::PalettePart> stars_palette{};            // colour 0 only
    std::optional<formats::PalettePart> backdrop_palette{};
    std::optional<formats::PalettePart> frame_palette{};
    std::shared_ptr<const render::Sprite> stars{};     // COLONY2.LBX 49
    std::shared_ptr<const render::Sprite> backdrop{};  // PLANETS.LBX type * 3 + scenery
    std::shared_ptr<const render::Sprite> frame{};     // COLPUPS.LBX 5, or 6 while a pop is unemployed
    // The landscape continued at both sides (ui/wide_landscape.hpp), drawn in its place on a wide canvas.
    std::shared_ptr<const render::Sprite> wide_backdrop{};
    // The rows above it on a higher canvas, only for a landscape with a painted sky (continue_sky).
    std::shared_ptr<const render::Sprite> high_sky{};
    ColonyLayout layout{};
    // BLDG<n>.LBX entry of each non-empty cell: a full-screen sprite drawn at (0,0) that already holds its place.
    std::array<std::array<std::shared_ptr<const render::Sprite>, kGridSide>, kGridSide> buildings{};
    std::vector<std::shared_ptr<const render::Sprite>> roads{};  // COLROADS.LBX segments in drawing order, at (0,0)
    // What the pictures of the outermost roads and buildings leave out beside the 640 columns (colony_edge_roads,
    // colony_edge_cells); `at` counts from the landscape's corner.
    struct EdgePart {
        PlacedSprite part{};
        bool right = false;
    };
    std::vector<EdgePart> edge_roads{};
    std::array<EdgePart, 2> edge_buildings{};
    // COLVEGGI.LBX plants per cell (drawn bottom-centred: `at` is the top-left corner), before the cell's building.
    std::array<std::array<std::vector<PlacedSprite>, kGridSide>, kGridSide> plants{};
    std::vector<PlacedSprite> satellites{};
    std::vector<PlacedSprite> pops{};        // RACEICON.LBX icons of the employed pops, row by job
    std::vector<PlacedSprite> production{};  // COLONY2.LBX unit / ten icons of the four rows
    // Production row (0..3) and slot of one icon.
    struct RowSlot {
        std::uint8_t row = 0;
        std::int32_t slot = 0;
    };
    std::vector<RowSlot> production_slot{};                              // the place of each entry of `production`
    std::array<std::int32_t, sim::kProductionKinds> production_count{};  // what each row is squeezed for
    std::array<formats::BlendColour, formats::kFontBlendCount> blend_colours{};  // FONTS.LBX entry 0
    PlacedSprite government{};
    PlacedSprite change_button{};
    PlacedSprite return_button{};
    PlacedSprite leaders_button{};               // empty sprite while an officer is assigned
    std::vector<std::uint8_t> pop_index{};       // the colonist behind each entry of `pops`
    std::vector<std::uint8_t> satellite_slot{};  // the satellite slot behind each entry of `satellites`
    // The texts and readouts (ui/colony_panel.hpp); null where only the landscape is wanted.
    std::shared_ptr<const ColonyPanelArt> panel{};
};

// One slot of a production icon row. `produced` = the kind's own unit / ten picture (COLONY2.LBX), `imported` = the
// dim "shipped in" picture of the kind, `shortage` = that picture outlined (what is still missing). `kind` is the
// picture kind (0 food, 1 industry, 2 research, 3 BC); the food row also holds industry icons.
enum class IconStyle : std::uint8_t { gap, produced, imported, shortage };

struct IconSlot {
    IconStyle style = IconStyle::gap;
    std::uint8_t kind = 0;
    bool ten = false;
    friend bool operator==(const IconSlot&, const IconSlot&) = default;
};

// The icons of one production row.
struct ProductionIcons {
    std::vector<IconSlot> slots{};   // drawing order, one entry per slot incl. the gaps
    std::int32_t squeeze_count = 0;  // the icon count the original squeezes the row for (counts its gaps differently)
};

// The icon row of production kind `kind`, from the colony record's fields as the original's row routine reads them
// (docs/re/colony-screen.md "Production rows"): the spent part (tens then units), the pollution icons of the industry
// row or the industry icons of the food row, a gap, a gap, and then either the left-over part as produced icons or,
// when food is shipped in, the shipped-in icons and the icons still missing. Verified against captures for food
// (surplus, shipped in), industry (pollution, ten icon), BC and research; the shortage picture is a hypothesis.
[[nodiscard]] ProductionIcons production_icons(const sim::ColonyView& view, std::size_t kind);

// Loads the art for `view`. Errors name the archive, the entry and the problem. `layout`: the grid, the satellites and
// the plants of the colony as they were placed before (the original places them only when the screen opens); without it
// they are placed for `view`.
[[nodiscard]] Expected<std::shared_ptr<const ColonyScreenArt>, std::string> load_colony_screen_art(
    Assets& assets, const sim::ColonyView& view, const sim::ColonyPanelView* panel = nullptr,
    const ColonyLayout* layout = nullptr);

// Moves everything but the larger pictures to its place on a canvas of another size.
void place_colony_art(ColonyScreenArt& art, const ColonyPlaces& places);

// The colony's landscape continued at both sides (ui/wide_landscape.hpp), made from the player's picture at run time.
// The colony and the build screen show the same place and take it from here, so they look the same; the last few are
// kept (made again only for another picture or palette). Null without a backdrop.
[[nodiscard]] std::shared_ptr<const render::Sprite> wide_colony_backdrop(const ColonyScreenArt& art);
// The rows above that picture, or above the original's own when not `wide`; null where the stars are seen. Kept too.
[[nodiscard]] std::shared_ptr<const render::Sprite> high_colony_sky(const ColonyScreenArt& art, bool wide);

// The landscape layers of `art` (backdrop, roads, buildings) for a screen that shows only them, with the landscape's
// corner at `corner` on the canvas, on the continued landscape. Drawn with draw_colony_backdrop-like layers.
[[nodiscard]] std::shared_ptr<const ColonyScreenArt> colony_landscape_art(const ColonyScreenArt& art,
                                                                          render::Point corner);

// The BLDG<n>.LBX sprites of a grid's buildings. Errors name the archive, the entry and the problem.
using BuildingSprites = std::array<std::array<std::shared_ptr<const render::Sprite>, kGridSide>, kGridSide>;
[[nodiscard]] Expected<BuildingSprites, std::string> load_building_sprites(Assets& assets, const ColonyLayout& layout);
// What the buildings of the two outermost cells leave out beside the 640 columns.
[[nodiscard]] Expected<std::array<ColonyScreenArt::EdgePart, 2>, std::string> load_edge_buildings(
    Assets& assets, const ColonyLayout& layout);

// The layers, separate so tests and the comparison with captures can call each alone. draw_colony_backdrop starts the
// frame (black, palette, stars, backdrop); the rest draw on top, in the original's order.
void draw_colony_backdrop(Surface& surface, const ColonyScreenArt& art);
void draw_colony_panel(Surface& surface, const ColonyScreenArt& art);
void draw_colony_roads(Surface& surface, const ColonyScreenArt& art);  // after the backdrop, before the panel
// Each cell's plants, then its building; `darkened` = the building or satellite under the pointer.
void draw_colony_buildings(Surface& surface, const ColonyScreenArt& art, const ColonyHover& darkened = {});
void draw_colony_satellites(Surface& surface, const ColonyScreenArt& art, const ColonyHover& darkened = {});
void draw_colony_readouts(Surface& surface, const ColonyScreenArt& art, const ColonyFrameState& state = {});
void draw_colony_buttons(Surface& surface, const ColonyScreenArt& art, const ColonyFrameState& state = {});
// What the pointer is over and the text that names it (empty for nothing).
[[nodiscard]] ColonyHover colony_hover_at(const ColonyScreenArt& art, render::Point at);
[[nodiscard]] std::string colony_hover_text(const ColonyScreenArt& art, const ColonyHover& hover);
void draw_colony_screen(Surface& surface, const ColonyScreenArt& art, const ColonyFrameState& state = {});

// The screen of one colony; the app supplies the orders as callbacks.
class ColonyScreen final : public Screen {
public:
    // `buy` is called with the colony slot when BUY is clicked; the app checks, asks and sends the buy command
    // (issues #184, #193) and answers with the box to show, if any. `change` opens the build screen (CHANGE).
    using Buy = std::function<Transition(std::uint16_t colony)>;
    using Change = std::function<Transition(std::uint16_t colony)>;
    ColonyScreen(sim::ColonyView view, std::shared_ptr<const ColonyScreenArt> art, Buy buy = {}, Change change = {});

    [[nodiscard]] std::string_view name() const noexcept override { return "colony"; }
    [[nodiscard]] ScreenHelp help() const override { return places().help(); }
    [[nodiscard]] bool wide() const noexcept override { return true; }
    [[nodiscard]] render::Size largest_canvas() const noexcept override { return kLandscapeLargest; }
    [[nodiscard]] const ColonyPlaces& places() const noexcept { return places_; }
    // RETURN (the button, Escape, or Enter unless set_enter_clicks) goes back; BUY calls `buy`.
    Transition handle(const InputEvent& event) override;
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override;
    // Whatever a click does something with. While colonists are carried only where they can go: the three rows, the own
    // colonies of the system and the button that asks for another one.
    [[nodiscard]] MarkFields mark_fields() const override;
    [[nodiscard]] ClickSound click_sound(render::Point at) const override;
    [[nodiscard]] HeldButton change_button() const;                   // CHANGE with its pressed picture
    [[nodiscard]] std::vector<render::Rect> colonist_places() const;  // of everyone who works, within the rows
    [[nodiscard]] bool drag_from(render::Point /*press*/) const override { return frame_.carrying; }
    void draw(Surface& surface) override;
    void guide_place(const GuideAsk& ask, GuideAnswer& answer) const override;
    void draw_over_held(Surface& surface) override;

    [[nodiscard]] const sim::ColonyView& view() const noexcept { return view_; }
    // The morale the faces show, in steps of 5 %; nothing without the panel.
    [[nodiscard]] std::optional<int> morale() const {
        return art_ && art_->panel ? std::optional<int>{art_->panel->view.morale} : std::nullopt;
    }

    // What the clicks do: the app sends the commands and answers with the box or screen to show
    // (docs/re/colony-jobs.md, docs/re/colony-screen.md "Orders on the screen"). An empty function = a click there does
    // nothing.
    struct Actions {
        // A colonist and the identical ones after him stop working; false = he cannot be picked up (`next` says why).
        struct Picked {
            bool carrying = false;
            Transition next{};
        };
        std::function<Picked(std::uint16_t colony, std::uint8_t pop)> pick_up{};
        // The idle colonists go to `job` (0 farmers, 1 workers, 2 scientists; sim::kKeepJob = back to their old jobs).
        std::function<Transition(std::uint16_t colony, std::int8_t job)> drop{};
        // A click on a planet of the system panel while colonists are carried; `to` is empty when nobody lives there.
        std::function<Transition(std::uint16_t colony, std::optional<std::uint16_t> to)> send{};
        // The button that asks for the colony to send the idle colonists to; `pointer` is where the mouse is.
        std::function<Transition(std::uint16_t colony, render::Point pointer)> transport{};
        std::function<Transition(std::uint16_t colony, std::uint8_t building, bool satellite)> sell{};
        // The boxes that explain: a number of the panel, a building or satellite (right click), the garrison.
        std::function<Transition(std::uint16_t colony, ColonyNumber number)> number{};
        std::function<Transition(std::uint16_t colony, std::uint8_t building)> describe{};
        std::function<Transition(std::uint16_t colony)> garrison{};
        // The question about the conquered people, asked again from the title.
        std::function<Transition(std::uint16_t colony)> conquered{};
        // LEADERS, or the portrait of the leader who serves at the star in its place.
        std::function<Transition(std::uint16_t colony)> leaders{};
        std::function<Transition(std::uint16_t colony, bool autobuild)> autobuild{};
        // These leave the colony (the close handler has run): another own colony of the panel, the next or previous
        // one.
        std::function<Transition(std::uint16_t from, std::uint16_t to)> go_to{};
        std::function<Transition(std::uint16_t from, bool forward)> next{};
    };
    void set_actions(Actions actions) { actions_ = std::move(actions); }
    // Enter clicks at the pointer, as everywhere in the original (Classic), instead of leaving the screen.
    void set_enter_clicks(bool on) noexcept { enter_clicks_ = on; }
    // The screen is leaving: the app applies the original's rule for an empty queue (issue #199).
    using Closed = std::function<void(std::uint16_t colony)>;
    void set_close_handler(Closed closed) { closed_ = std::move(closed); }
    // After a command the app hands over the colony's new view and pictures (nullopt = nothing changed since).
    struct Update {
        sim::ColonyView view;
        std::shared_ptr<const ColonyScreenArt> art;
    };
    using Refresh = std::function<std::optional<Update>()>;
    void set_refresh(Refresh refresh) { refresh_ = std::move(refresh); }
    // A box the screen opens over itself on its first tick: the original's notice on entry (a new colony's "place
    // your orders" after the landing scene, docs/re/colonise-question.md).
    using Opening = std::function<Transition()>;
    void set_opening(Opening opening) { opening_ = std::move(opening); }
    Transition tick() override;
    // Colonists hang at the pointer: the next click chooses their job or their colony.
    [[nodiscard]] bool carrying() const noexcept { return frame_.carrying; }
    // While colonists are carried their mark takes the pointer's place.
    [[nodiscard]] int pointer_cursor(render::Point at) const noexcept override;

private:
    void canvas_changed() override;
    // Takes over pictures made for 640 columns.
    void take(std::shared_ptr<const ColonyScreenArt> art);
    // Leaving the screen, taking new state and the input.
    Transition close();
    void leave();
    void renew();
    Transition press(render::Point at);
    Transition click(render::Point at);
    Transition right_click(render::Point at);
    Transition key(const InputEvent& event);
    // The screen lies under a box until its next tick: nothing is under the pointer and no colonist hangs at it.
    Transition covered(Transition next);
    // Notes where the pointer finds each building and satellite, for the mark (after every change of the art).
    void find_buildings();
    // The mark goes to the last colonist of a job, where those that were carried stand now.
    void mark_row(std::uint8_t job);
    // True while a colonist is out of work, that is in hand.
    [[nodiscard]] bool idle() const noexcept;
    sim::ColonyView view_;
    ColonyPlaces places_{};
    std::shared_ptr<const ColonyScreenArt> given_;  // as the app made it
    std::shared_ptr<const ColonyScreenArt> art_;    // the same, placed for the canvas
    // The larger pictures, kept as long as they are made from the same ones.
    struct WidePicture {
        std::shared_ptr<const render::Sprite> from{};
        render::Size size{};
        std::shared_ptr<const render::Sprite> picture{};
    };
    WidePicture wide_backdrop_{};
    WidePicture wide_frame_{};
    WidePicture high_sky_{};
    Buy buy_;
    Actions actions_{};
    Closed closed_{};
    Refresh refresh_{};
    Opening opening_{};
    bool covered_ = false;
    bool enter_clicks_ = false;
    Change change_;
    ColonyFrameState frame_{};
    // A building or satellite with a help text, and a point where the pointer is on it and on nothing else.
    struct Standing {
        ColonyHover what{};
        render::Point at{};
    };
    std::vector<Standing> standing_{};
    std::uint8_t carried_from_ = 0;  // the job of the colonists in hand
    std::uint64_t ticks_ = 0;
};

}  // namespace openmoo2::ui
