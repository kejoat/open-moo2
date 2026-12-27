// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The advisor form of the research box (docs/re/research-screen.md "The advisor dialog"): the empire's scientist fills
// the screen and the box stands 81 pixels further right in its own colours, without CANCEL. What differs from the box
// over the map is here; the slots, texts and input are those of research_screen.hpp. Whoever needs a field chosen opens
// it, after a turn or not: nothing here knows about turns.
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/palette.hpp"
#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/sim/research_view.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::ui {

struct ResearchBoxArt;

inline constexpr std::int32_t kResearchAdvisorDx = 81;         // the box stands further right ...
inline constexpr std::uint8_t kResearchAdvisorColours = 0x10;  // ... and its colours are 16 entries higher

// The scientist's picture and palettes.
struct ResearchAdvisorArt {
    render::Framebuffer8 scientist{kScreenSize};   // the whole screen behind the box
    std::vector<formats::PalettePart> palettes{};  // in the order they are applied, before the box's own part
    std::shared_ptr<const formats::PaletteEntry> pointer_images{};  // the mouse pointer in these colours
};
// The scientist of the picture set `race` (player byte +0x25). Errors name the archive, the entry and the problem.
[[nodiscard]] Expected<std::shared_ptr<const ResearchAdvisorArt>, std::string> load_research_scientist(Assets& assets,
                                                                                                       int race);
// The scientist, his colours and the black area the box's picture goes over.
void draw_research_scientist(Surface& surface, const ResearchAdvisorArt& art);

// Everything ResearchBoxScreen needs to show `view` as the advisor dialog. `without_scientist`: a scientist that cannot
// be read leaves black behind the box instead of an error (#1803).
[[nodiscard]] Expected<std::shared_ptr<const ResearchBoxArt>, std::string> load_research_advisor_art(
    Assets& assets, const sim::ResearchBoxView& view, int race, bool without_scientist = false);

}  // namespace openmoo2::ui
