#pragma once
// The colony screen, read-only (issue #86, milestone M3), Classic presentation: the layers the original draws, in its
// order (docs/re/colony-screen.md, verified pixel for pixel against DOSBox captures 2026-12-15): stars, backdrop
// landscape, panel frame, building grid, satellites, population and production icons, government icon and the
// RETURN / CHANGE / LEADERS buttons. Not drawn yet (hooks marked in colony_screen.cpp): all texts (they wait for the
// text drawing of #74), the darkened panel background and every translucent (blend) pixel, roads and vegetation, the
// system panel, military icons, officer portrait, morale faces, the current-production panel, the mouse pointer. The
// screen never changes the save: the original compacts the production queue when it is left, we do not.
#include <array>
#include <cstdint>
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
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::ui {

// Positions of the Classic colony screen (640x480), the original's coordinates.
inline constexpr render::Rect kColonyPanel{0, 0, 640, 150};
inline constexpr render::Point kReturnButtonAt{556, 459};
inline constexpr render::Point kLeadersButtonAt{556, 427};
inline constexpr render::Point kChangeButtonAt{519, 123};
inline constexpr render::Point kGovernmentIconAt{310, 32};
inline constexpr std::int32_t kSatelliteY = 162;
inline constexpr std::int32_t kSatelliteCentreX = 295;
inline constexpr std::int32_t kSatellitePitch = 50;
inline constexpr std::int32_t kPopRowX = 310;
inline constexpr std::int32_t kPopRowWidth = 200;  // a longer row is squeezed (hypothesis, see colony_screen.cpp)
inline constexpr std::int32_t kProductionRowX = 128;
inline constexpr std::int32_t kProductionRowWidth = 162;  // a row of more than 8 icons is squeezed
// Production rows top to bottom: BC, food, industry, research (kinds 3, 0, 1, 2 of sim::ColonyView::production).
inline constexpr std::array<std::size_t, sim::kProductionKinds> kProductionRowKind{3, 0, 1, 2};
inline constexpr std::array<std::int32_t, sim::kProductionKinds> kProductionRowY{32, 64, 94, 124};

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
    std::vector<PlacedSprite> satellites{};
    std::vector<PlacedSprite> pops{};        // RACEICON.LBX icons of the employed pops, row by job
    std::vector<PlacedSprite> production{};  // COLONY2.LBX unit / ten icons of the four rows
    PlacedSprite government{};
    PlacedSprite change_button{};
    PlacedSprite return_button{};
    PlacedSprite leaders_button{};  // empty sprite while an officer is assigned
};

// One slot of a production icon row: a gap, a unit icon or a ten icon.
enum class IconSlot : std::uint8_t { gap, unit, ten };

// The icon slots of a production row in drawing order: the part spent on the spot (tens then units), a gap when both
// parts exist, the net part (tens then units); a row with neither shows its total. Verified for the BC row (spent 3,
// net 12), food (spent 8), industry (6) and research (9); the general rule is a hypothesis.
[[nodiscard]] std::vector<IconSlot> production_slots(const sim::ProductionRow& row);

// Loads the art for `view`. Errors name the archive, the entry and the problem.
[[nodiscard]] Expected<std::shared_ptr<const ColonyScreenArt>, std::string> load_colony_screen_art(
    Assets& assets, const sim::ColonyView& view);

// The layers, separate so tests and the comparison with captures can call each alone. draw_colony_backdrop starts the
// frame (black, palette, stars, backdrop); the rest draw on top, in the original's order.
void draw_colony_backdrop(Surface& surface, const ColonyScreenArt& art);
void draw_colony_panel(Surface& surface, const ColonyScreenArt& art);
void draw_colony_buildings(Surface& surface, const ColonyScreenArt& art);
void draw_colony_satellites(Surface& surface, const ColonyScreenArt& art);
void draw_colony_readouts(Surface& surface, const ColonyScreenArt& art);
void draw_colony_buttons(Surface& surface, const ColonyScreenArt& art);
void draw_colony_screen(Surface& surface, const ColonyScreenArt& art);

class ColonyScreen final : public Screen {
public:
    ColonyScreen(sim::ColonyView view, std::shared_ptr<const ColonyScreenArt> art);

    [[nodiscard]] std::string_view name() const noexcept override { return "colony"; }
    // RETURN (the button, Enter or Escape) goes back; nothing else changes anything.
    Transition handle(const InputEvent& event) override;
    void draw(Surface& surface) override;

    [[nodiscard]] const sim::ColonyView& view() const noexcept { return view_; }

private:
    sim::ColonyView view_;
    std::shared_ptr<const ColonyScreenArt> art_;
};

}  // namespace openmoo2::ui
