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

namespace openmoo2::ui {

// Positions of the Classic colony screen (640x480), the original's coordinates.
inline constexpr render::Rect kColonyPanel{0, 0, 640, 151};
inline constexpr render::Point kReturnButtonAt{556, 459};
inline constexpr render::Point kLeadersButtonAt{556, 427};
inline constexpr render::Rect kOfficerField{550, 357, 74,
                                            89};  // the portrait of the star's leader, instead of the button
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
// Production rows top to bottom: BC, food, industry, research (kinds 3, 0, 1, 2 of sim::ColonyView::production).
inline constexpr std::array<std::size_t, sim::kProductionKinds> kProductionRowKind{3, 0, 1, 2};
inline constexpr std::array<std::int32_t, sim::kProductionKinds> kProductionRowY{32, 64, 94, 124};

// Picture of a satellite building (COLONY.LBX 9 + n), nullopt for every other building id.
[[nodiscard]] std::optional<std::size_t> colony_satellite_picture(std::uint8_t building) noexcept;

struct PlacedSprite {
    std::shared_ptr<const render::Sprite> sprite{};
    render::Point at{};
};

// Everything the colony screen draws for one colony, loaded once (Assets); positions are already worked out.
struct ColonyScreenArt {
    formats::Vga6Palette base_palette{};                  // FONTS.LBX palette 1
    std::optional<formats::PalettePart> stars_palette{};  // colour 0 only
    std::optional<formats::PalettePart> backdrop_palette{};
    std::optional<formats::PalettePart> frame_palette{};
    std::shared_ptr<const render::Sprite> stars{};     // COLONY2.LBX 49
    std::shared_ptr<const render::Sprite> backdrop{};  // PLANETS.LBX type * 3 + scenery
    std::shared_ptr<const render::Sprite> frame{};     // COLPUPS.LBX 5, or 6 while a pop is unemployed
    ColonyLayout layout{};
    // BLDG<n>.LBX entry of each non-empty cell: a full-screen sprite drawn at (0,0) that already holds its place.
    std::array<std::array<std::shared_ptr<const render::Sprite>, kGridSide>, kGridSide> buildings{};
    std::vector<std::shared_ptr<const render::Sprite>> roads{};  // COLROADS.LBX segments in drawing order, at (0,0)
    // COLVEGGI.LBX plants per cell (drawn bottom-centred: `at` is the top-left corner), before the cell's building.
    std::array<std::array<std::vector<PlacedSprite>, kGridSide>, kGridSide> plants{};
    std::vector<PlacedSprite> satellites{};
    std::vector<PlacedSprite> pops{};        // RACEICON.LBX icons of the employed pops, row by job
    std::vector<PlacedSprite> production{};  // COLONY2.LBX unit / ten icons of the four rows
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

// Loads the art for `view`. Errors name the archive, the entry and the problem.
[[nodiscard]] Expected<std::shared_ptr<const ColonyScreenArt>, std::string> load_colony_screen_art(
    Assets& assets, const sim::ColonyView& view, const sim::ColonyPanelView* panel = nullptr);

// The BLDG<n>.LBX sprites of a grid's buildings. Errors name the archive, the entry and the problem.
using BuildingSprites = std::array<std::array<std::shared_ptr<const render::Sprite>, kGridSide>, kGridSide>;
[[nodiscard]] Expected<BuildingSprites, std::string> load_building_sprites(Assets& assets, const ColonyLayout& layout);

// The layers, separate so tests and the comparison with captures can call each alone. draw_colony_backdrop starts the
// frame (black, palette, stars, backdrop); the rest draw on top, in the original's order.
void draw_colony_backdrop(Surface& surface, const ColonyScreenArt& art);
void draw_colony_panel(Surface& surface, const ColonyScreenArt& art);
void draw_colony_roads(Surface& surface, const ColonyScreenArt& art);  // after the backdrop, before the panel
// Each cell's plants, then its building; `darkened` = the building or satellite under the pointer.
void draw_colony_buildings(Surface& surface, const ColonyScreenArt& art, const ColonyHover& darkened = {});
void draw_colony_satellites(Surface& surface, const ColonyScreenArt& art, const ColonyHover& darkened = {});
void draw_colony_readouts(Surface& surface, const ColonyScreenArt& art, const ColonyFrameState& state = {});
void draw_colony_buttons(Surface& surface, const ColonyScreenArt& art);
// What the pointer is over and the text that names it (empty for nothing).
[[nodiscard]] ColonyHover colony_hover_at(const ColonyScreenArt& art, render::Point at);
[[nodiscard]] std::string colony_hover_text(const ColonyScreenArt& art, const ColonyHover& hover);
void draw_colony_screen(Surface& surface, const ColonyScreenArt& art, const ColonyFrameState& state = {});

class ColonyScreen final : public Screen {
public:
    // `buy` is called with the colony slot when BUY is clicked; the app checks, asks and sends the buy command
    // (issues #184, #193) and answers with the box to show, if any. `change` opens the build screen (CHANGE).
    using Buy = std::function<Transition(std::uint16_t colony)>;
    using Change = std::function<Transition(std::uint16_t colony)>;
    ColonyScreen(sim::ColonyView view, std::shared_ptr<const ColonyScreenArt> art, Buy buy = {}, Change change = {});

    [[nodiscard]] std::string_view name() const noexcept override { return "colony"; }
    // RETURN (the button, Enter or Escape) goes back; BUY calls `buy`.
    Transition handle(const InputEvent& event) override;
    void draw(Surface& surface) override;

    [[nodiscard]] const sim::ColonyView& view() const noexcept { return view_; }

    // The colonist job move (docs/re/colony-jobs.md): a click in a population row picks up the colonist under the
    // pointer (and the identical ones after it), a click in any row drops them there. `jobs` gets the colony, the pop
    // index and the job (0 farmers, 1 workers, 2 scientists) of the drop.
    using Jobs = std::function<void(std::uint16_t colony, std::uint8_t pop, std::uint8_t job)>;
    void set_jobs_handler(Jobs jobs) { jobs_ = std::move(jobs); }
    // LEADERS (drawn while no leader of the viewer serves at the star), or the panel of that leader: opens the leaders
    // screen on this star.
    using Leaders = std::function<Transition(std::uint16_t star)>;
    void set_leaders_handler(Leaders leaders) { leaders_ = std::move(leaders); }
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
    // The picked-up colonist (pop index) while the next click chooses the job, else nullopt.
    [[nodiscard]] std::optional<std::uint8_t> carried() const noexcept { return carried_; }

private:
    Transition close();
    sim::ColonyView view_;
    std::shared_ptr<const ColonyScreenArt> art_;
    Buy buy_;
    Jobs jobs_{};
    Closed closed_{};
    Leaders leaders_{};
    Refresh refresh_{};
    Opening opening_{};
    std::optional<std::uint8_t> carried_{};
    Change change_;
    ColonyFrameState frame_{};
    std::uint64_t ticks_ = 0;
};

}  // namespace openmoo2::ui
