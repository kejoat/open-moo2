#include "openmoo2/ui/star_system_popup.hpp"

#include <limits>

namespace openmoo2::ui {
namespace {

// Palette index closest to a colour (6-bit components); the popup has no art, so it picks from the screen palette.
std::uint8_t nearest_index(const formats::Vga6Palette& palette, int r, int g, int b) {
    int best = std::numeric_limits<int>::max();
    std::uint8_t index = 0;
    for (std::size_t i = 0; i < palette.size(); ++i) {
        const int dr = palette[i].r - r;
        const int dg = palette[i].g - g;
        const int db = palette[i].b - b;
        const int d = dr * dr + dg * dg + db * db;
        if (d < best) {
            best = d;
            index = static_cast<std::uint8_t>(i);
        }
    }
    return index;
}

}  // namespace

render::Rect popup_slot_rect(std::size_t slot) noexcept {
    return {kPopupBox.x + 8 + static_cast<std::int32_t>(slot) * kPopupSlotPitch, kPopupBox.y + 15, kPopupSlotSize,
            kPopupSlotSize};
}

StarSystemPopup::StarSystemPopup(sim::StarSystemView view, OpenColony open_colony)
    : view_(view), open_colony_(std::move(open_colony)) {}

Transition StarSystemPopup::handle(const InputEvent& event) {
    if (event.type == InputEvent::Type::key_down && event.key == Key::escape) {
        return Transition::pop();
    }
    if (event.type == InputEvent::Type::mouse_down && event.button == MouseButton::left) {
        for (std::size_t s = 0; s < view_.slots.size(); ++s) {
            const sim::SystemSlot& slot = view_.slots[s];
            if (slot.present && slot.own && popup_slot_rect(s).contains(event.pos) && open_colony_) {
                return open_colony_(slot.colony);
            }
        }
        return Transition::pop();
    }
    return Transition::stay();
}

void StarSystemPopup::draw(Surface& surface) {
    const formats::Vga6Palette& pal = surface.palette();
    const std::uint8_t dark = nearest_index(pal, 4, 4, 12);
    const std::uint8_t light = nearest_index(pal, 56, 56, 60);
    const std::uint8_t own = nearest_index(pal, 10, 52, 10);
    const std::uint8_t other = nearest_index(pal, 40, 20, 20);
    const std::uint8_t free = nearest_index(pal, 24, 24, 32);
    auto& px = surface.pixels();
    px.fill_rect(kPopupBox, light);
    px.fill_rect({kPopupBox.x + 2, kPopupBox.y + 2, kPopupBox.w - 4, kPopupBox.h - 4}, dark);
    for (std::size_t s = 0; s < view_.slots.size(); ++s) {
        const sim::SystemSlot& slot = view_.slots[s];
        if (!slot.present) {
            continue;
        }
        const render::Rect r = popup_slot_rect(s);
        px.fill_rect(r, slot.own ? own : (slot.colony != sim::kNoColony ? other : free));
        px.fill_rect({r.x + 3, r.y + 3, r.w - 6, r.h - 6}, dark);
        // The planet itself: a block in the centre, brighter when the planet is colonised.
        px.fill_rect({r.x + 12, r.y + 12, r.w - 24, r.h - 24}, slot.colony != sim::kNoColony ? light : free);
    }
}

}  // namespace openmoo2::ui
