// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The box of a right click on a colony's name in the colonies list (docs/re/colonies-list.md "Planet summary"): a small
// picture of the planet and its facts as a formatted text.
#include <map>
#include <memory>
#include <optional>
#include <string>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/render/paragraph.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/sim/colonies_list_view.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::ui {

inline constexpr render::Point kPlanetNoteAt{229, 135};

// Frame and planet pictures of the planet note.
struct PlanetNoteArt {
    // One planet's picture with its palette.
    struct Planet {
        std::optional<formats::PalettePart> palette{};
        std::shared_ptr<const render::Sprite> picture{};
    };
    std::shared_ptr<const render::Sprite> frame{};  // COLONY2.LBX 51
    std::map<std::size_t, Planet> planets{};        // the planets of the rows, by climate * 5 + size
};
[[nodiscard]] Expected<PlanetNoteArt, std::string> load_planet_note_art(Assets& assets,
                                                                        const sim::ColoniesListView& view);

// The text of a colony of the viewer, with the E strings `strings` formats and words.
[[nodiscard]] std::string planet_note_text(const formats::StringTable& strings, const sim::ColoniesListRow& row,
                                           const std::string& race_name, bool half_food = false);

void draw_planet_note(Surface& surface, const PlanetNoteArt& art, const render::FontSet& fonts,
                      const render::ParagraphStyle& style, const sim::ColoniesListRow& row, const std::string& text);

}  // namespace openmoo2::ui
