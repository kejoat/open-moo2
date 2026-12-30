// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The field list of one research branch: the window that a click on a branch header opens over the research box or the
// advisor dialog (docs/re/research-screen.md "Field list"). It shows every field of the branch that is not finished
// with its apps, page by page. A part of ResearchBoxScreen, not a screen of its own.
#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/sim/research_view.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/research_advisor.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::ui {

// The two forms of the research dialog: the box over the galaxy map, and the advisor dialog (research_advisor.hpp).
enum class ResearchMode : std::uint8_t { box, advisor };

// Colour sets of the dialog's fonts (palette indices of the dialog's palette part, one per font colour slot).
using ResearchColours = std::array<std::uint8_t, 8>;
inline constexpr ResearchColours kResearchNormal{0xE1, 0xE4, 0xE4, 0xE4, 0xE3, 0xE3, 0xE4, 0xE5};
inline constexpr ResearchColours kResearchHover{0xE1, 0xE7, 0xE7, 0xE7, 0xE5, 0xE6, 0xE7, 0xE8};
inline constexpr ResearchColours kResearchTarget{0xE1, 0xE8, 0xE8, 0xE8, 0xE7, 0xE8, 0xE8, 0xE8};
// Text colours by entry state.
struct ResearchColourSets {
    ResearchColours normal{};
    ResearchColours hover{};
    ResearchColours target{};
    ResearchColours closed{};  // the list's lines that cannot be chosen now
};
[[nodiscard]] const ResearchColourSets& research_colours(ResearchMode mode) noexcept;

// Left edge of the dialog: 80 over the map, 161 beside the scientist.
[[nodiscard]] constexpr std::int32_t research_dialog_x(ResearchMode mode) noexcept {
    return 80 + (mode == ResearchMode::box ? 0 : kResearchAdvisorDx);
}

// Palette index of the hover outline and brackets over the map; the advisor dialog uses 0xFF.
inline constexpr std::uint8_t kResearchHighlightColour = 0xEF;
[[nodiscard]] constexpr std::uint8_t research_highlight_colour(ResearchMode mode) noexcept {
    return mode == ResearchMode::box ? kResearchHighlightColour : std::uint8_t{0xFF};
}

// Box, return button and scroll arrows of the list.
struct ResearchListPictures {
    std::shared_ptr<const render::Sprite> box{};
    std::shared_ptr<const render::Sprite> back_pressed{};
    std::array<std::shared_ptr<const render::Sprite>, 2> up{};  // plain, pressed
    std::array<std::shared_ptr<const render::Sprite>, 2> down{};
};
[[nodiscard]] Expected<ResearchListPictures, std::string> load_research_list_pictures(Assets& assets,
                                                                                      ResearchMode mode);

// One technology line of the list.
struct ResearchListEntryArt {
    std::string text{};  // with the bullet character of the original's font in front
    std::uint16_t app = 0;
    sim::ResearchListState state = sim::ResearchListState::closed;
};
// One field with its technologies and its place.
struct ResearchListGroupArt {
    std::string title{};
    sim::ResearchListState state = sim::ResearchListState::closed;
    std::int32_t cost = 0;  // of the project
    std::vector<ResearchListEntryArt> entries{};
    std::size_t page = 0;
    std::int32_t y = 0;  // of the title
};
// The groups of one open list.
struct ResearchListArt {
    std::string title{};
    std::vector<ResearchListGroupArt> groups{};
    std::size_t pages = 1;
};
// Puts the groups on pages from the top downwards; a group never breaks over two pages.
void lay_out_research_list(ResearchListArt& list);

// Which list is open and what is hovered or held.
struct ResearchListState {
    enum class Part : std::uint8_t { none, up, down, back };
    std::size_t slot = 0;  // the branch's screen position
    std::size_t page = 0;
    std::optional<std::pair<std::size_t, std::size_t>> hover{};  // group and entry under the pointer
    Part pressed = Part::none;
    bool marked = false;  // the bent mark in front of `hover`, while its help is open
};

// Places, for the list of screen position `slot`: it covers the other half of the dialog.
[[nodiscard]] render::Point research_list_at(ResearchMode mode, std::size_t slot) noexcept;
[[nodiscard]] render::Rect research_list_up_rect(ResearchMode mode, std::size_t slot) noexcept;
[[nodiscard]] render::Rect research_list_down_rect(ResearchMode mode, std::size_t slot) noexcept;
// The entry of the shown page at a screen pixel.
[[nodiscard]] std::optional<std::pair<std::size_t, std::size_t>> research_list_entry_at(const ResearchListArt& list,
                                                                                        ResearchMode mode,
                                                                                        const ResearchListState& state,
                                                                                        render::Point at) noexcept;
// The fields of the shown page's entries, in their order.
[[nodiscard]] std::vector<render::Rect> research_list_fields(const ResearchListArt& list, ResearchMode mode,
                                                             const ResearchListState& state);

// The bent mark in front of a line: from row `top` down to the middle row of the line, its foot `length` pixels long.
void draw_research_mark(render::Framebuffer8& fb, std::int32_t x, std::int32_t top, std::int32_t row,
                        std::int32_t length, std::uint8_t colour);
void draw_research_list(Surface& surface, const render::FontSet& fonts, const ResearchListPictures& pictures,
                        const ResearchListArt& list, ResearchMode mode, const ResearchListState& state);

}  // namespace openmoo2::ui
