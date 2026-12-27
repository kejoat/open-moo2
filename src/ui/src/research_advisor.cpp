// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/research_advisor.hpp"

#include <cstddef>
#include <format>
#include <utility>

#include "openmoo2/core/log.hpp"
#include "openmoo2/ui/pointer.hpp"
#include "openmoo2/ui/research_screen.hpp"

namespace openmoo2::ui {

// The room and scientist of a race's research advisor.
Expected<std::shared_ptr<const ResearchAdvisorArt>, std::string> load_research_scientist(Assets& assets, int race) {
    constexpr int kLateStartRace = 7;  // this race's scientist stands ready only in a later picture
    constexpr std::size_t kLateStartFrame = 17;
    const auto fail = [](const std::string& what) { return Unexpected<std::string>{"research advisor: " + what}; };
    auto art = std::make_shared<ResearchAdvisorArt>();
    const std::string archive = std::format("SR_R{:X}_SC.LBX", race & 0xFF);
    for (std::size_t f = 0; f <= (race == kLateStartRace ? kLateStartFrame : 0); ++f) {
        auto frame = assets.sprite(archive, 0, f);
        if (!frame) {
            return fail(frame.error());
        }
        render::draw_sprite(art->scientist, **frame, {0, 0}, nullptr);
    }
    auto own = assets.picture(archive, 0);
    auto room = assets.picture("SCIENCE.LBX", 0);
    if (!own || !room) {
        return fail(!own ? own.error() : room.error());
    }
    for (const auto& picture : {*own, *room}) {
        if (picture->palette) {
            art->palettes.push_back(*picture->palette);
        }
    }
    constexpr std::size_t kPointerEntry = 13;
    art->pointer_images = pointer_of_picture(assets, "TECHSEL.LBX", kPointerEntry);
    return std::shared_ptr<const ResearchAdvisorArt>{std::move(art)};
}

// Draws the scientist and blanks the right half for the lists.
void draw_research_scientist(Surface& surface, const ResearchAdvisorArt& art) {
    surface.pixels() = art.scientist;
    surface.set_pointer_images(art.pointer_images);
    for (const formats::PalettePart& part : art.palettes) {
        surface.apply(part);
    }
    surface.pixels().fill_rect({165, 4, 468, 469}, 0);
}

// The advisor's art plus the research box's.
Expected<std::shared_ptr<const ResearchBoxArt>, std::string> load_research_advisor_art(Assets& assets,
                                                                                       const sim::ResearchBoxView& view,
                                                                                       int race,
                                                                                       bool without_scientist) {
    auto scientist = load_research_scientist(assets, race);
    if (!scientist && without_scientist) {
        OPENMOO2_LOG_WARN("ui", "research advisor without the scientist: {}", scientist.error());
        auto bare = std::make_shared<ResearchAdvisorArt>();
        if (auto room = assets.picture("SCIENCE.LBX", 0); room && (*room)->palette) {
            bare->palettes.push_back(*(*room)->palette);  // the room's colours: the box's letters use some of them
        }
        scientist = std::shared_ptr<const ResearchAdvisorArt>{std::move(bare)};
    }
    if (!scientist) {
        return Unexpected<std::string>{scientist.error()};
    }
    return load_research_box_art(assets, view, std::move(*scientist));
}

}  // namespace openmoo2::ui
