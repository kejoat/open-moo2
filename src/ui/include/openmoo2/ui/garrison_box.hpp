// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The garrison box of the colony screen (docs/re/colony-screen.md "Garrison box"): a click on the troops shows their
// items and bonuses and one column for tanks, infantry and militia each, as the summary boxes of the ground combat
// screen do. Any click or key closes it.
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
#include "openmoo2/render/text.hpp"
#include "openmoo2/sim/ground.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/ground_screen.hpp"
#include "openmoo2/ui/screen.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::ui {

inline constexpr std::size_t kGarrisonColumns = 3;

// Pictures of the garrison box.
struct GarrisonBoxArt {
    std::shared_ptr<const render::FontSet> fonts{};
    std::shared_ptr<const render::Sprite> frame{};
    std::optional<formats::PalettePart> palette{};
    std::array<std::shared_ptr<const render::Sprite>, kGarrisonColumns> icons{};
    std::uint8_t colour = 0;
};

[[nodiscard]] Expected<std::shared_ptr<const GarrisonBoxArt>, std::string> load_garrison_box(Assets& assets,
                                                                                             const GroundSideArt& side);

// The box with a colony's ground troops.
class GarrisonBox final : public Screen {
public:
    // `block` is the colony's side block (sim::garrison_block), `texts` side 1 holds its class names.
    GarrisonBox(std::shared_ptr<const GarrisonBoxArt> art, GroundTexts texts, std::vector<GroundLine> lines,
                const sim::ground::Block& block);
    [[nodiscard]] std::string_view name() const noexcept override { return "garrison-box"; }
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    [[nodiscard]] ScreenHelp help() const override { return help::colony_send(); }
    Transition handle(const InputEvent& event) override;
    // A click counts where and when the button is let go, as in the original.
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override { return {held_everywhere()}; }
    // The original's field has no key at all, not even Escape; F1 to F10 close the box all the same (#1672).
    [[nodiscard]] KeyUse original_key_use(const InputEvent& key) const override {
        return key.key == Key::escape ? KeyUse::nothing : one_field_key(key, true);
    }
    void draw(Surface& surface) override;

private:
    std::shared_ptr<const GarrisonBoxArt> art_;
    GroundTexts texts_;
    std::vector<GroundLine> lines_;
    sim::ground::Block block_;
};

}  // namespace openmoo2::ui
