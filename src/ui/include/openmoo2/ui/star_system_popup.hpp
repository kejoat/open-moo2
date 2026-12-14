#pragma once
// The star system popup of the galaxy map: opens when a star is clicked, one icon per orbit slot; the icon of one of
// the player's own colonies opens the colony screen (docs/re/colony-screen.md "Opening and leaving the screen").
// PLACEHOLDER (issue #86): the original's popup pictures and positions were not examined yet, so this one draws plain
// boxes (one per slot, own colonies marked) over the map, with the same behaviour: a click on an own colony opens its
// screen, any other click or Escape closes the popup. It owns no art and draws no texts.
#include <cstdint>
#include <functional>

#include "openmoo2/render/geometry.hpp"
#include "openmoo2/sim/colony_view.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::ui {

inline constexpr render::Rect kPopupBox{150, 170, 250, 70};
inline constexpr std::int32_t kPopupSlotSize = 40;
inline constexpr std::int32_t kPopupSlotPitch = 48;

// The box of orbit slot `s` (0..4).
[[nodiscard]] render::Rect popup_slot_rect(std::size_t slot) noexcept;

class StarSystemPopup final : public Screen {
public:
    // `open_colony` is called with the colony index of an own colony that was clicked; it returns the transition (the
    // app pushes the colony screen, or stays when the screen could not be built).
    using OpenColony = std::function<Transition(std::uint16_t colony)>;
    StarSystemPopup(sim::StarSystemView view, OpenColony open_colony);

    [[nodiscard]] std::string_view name() const noexcept override { return "star-system-popup"; }
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    Transition handle(const InputEvent& event) override;
    void draw(Surface& surface) override;

private:
    sim::StarSystemView view_;
    OpenColony open_colony_;
};

}  // namespace openmoo2::ui
