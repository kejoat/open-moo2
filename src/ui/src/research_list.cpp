// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/research_list.hpp"

#include <algorithm>
#include <string_view>

namespace openmoo2::ui {
namespace {

constexpr std::string_view kTechSel = "TECHSEL.LBX";
constexpr std::int32_t kListY = 31;
constexpr std::int32_t kRightHalf = 205, kLeftHalf = 6;  // the list's left edge from the dialog's
constexpr std::int32_t kFieldWidth = 268, kFieldHeight = 419;
constexpr std::int32_t kTitleCentre = 134, kTitleY = 47;
constexpr render::Rect kUp{247, 77, 9, 18}, kDown{248, 398, 9, 18};  // x from the list's left edge, y on the screen
constexpr std::int32_t kBackX = 187, kBackY = 434;
constexpr std::int32_t kGroupX = 16, kGroupWidth = 223, kEntryIndent = 10, kEntryTextWidth = 213;
constexpr std::int32_t kFirstY = 73, kPageEnd = 424, kGroupGap = 8;
// Entry i below its group's title, and the height of a group by its number of entries.
constexpr std::array<std::int32_t, 5> kEntryDy{19, 34, 49, 64, 79};
// The rows that answer the pointer: the first one takes the title in.
constexpr std::array<std::int32_t, 4> kHitTop{0, 34, 49, 64}, kHitBottom{33, 48, 63, 78};
constexpr std::int32_t kMarkDx = 2, kMarkTop = 16, kMarkRow = 6,
                       kMarkLength = 7;  // the bent mark, from the group's corner
constexpr std::size_t kTitleFont = 4, kEntryFont = 3;

// Text colours of the list in the box and with the advisor.
constexpr ResearchColourSets kBoxColours{
    kResearchNormal, kResearchHover, kResearchTarget, {0xE1, 0xE5, 0xE5, 0xE5, 0xE4, 0xE5, 0xE5, 0xE5}};
constexpr ResearchColourSets kAdvisorColours{{0xF1, 0xF4, 0xF4, 0xF4, 0xF3, 0xF3, 0xF4, 0xF5},
                                             {0xF1, 0xF7, 0xF7, 0xF7, 0xF5, 0xF6, 0xF7, 0xF8},
                                             {0xF1, 0xF8, 0xF8, 0xF8, 0xF7, 0xF8, 0xF8, 0xF9},
                                             {0xF1, 0xF5, 0xF5, 0xF5, 0xF4, 0xF5, 0xF5, 0xF5}};

// Colours by an entry's state.
const ResearchColours& colours_of(const ResearchColourSets& sets, sim::ResearchListState state) noexcept {
    switch (state) {
        case sim::ResearchListState::open:
            return sets.normal;
        case sim::ResearchListState::target:
            return sets.target;
        default:
            return sets.closed;
    }
}

// One line, squeezed into its width.
void draw_line(Surface& surface, const render::FontSet& fonts, std::size_t font, const ResearchColours& colours,
               render::Point at, std::string_view text, std::int32_t width) {
    render::TextStyle style;
    style.font = font;
    style.colours = colours;
    render::draw_squeezed_text(surface.pixels(), fonts, style, at, text, width);
}

render::Rect moved(render::Rect r, std::int32_t dx) noexcept {
    r.x += dx;
    return r;
}

}  // namespace

const ResearchColourSets& research_colours(ResearchMode mode) noexcept {
    return mode == ResearchMode::box ? kBoxColours : kAdvisorColours;
}

// The list's box, return and scroll pictures for a mode.
Expected<ResearchListPictures, std::string> load_research_list_pictures(Assets& assets, ResearchMode mode) {
    const std::size_t first = mode == ResearchMode::box ? 23 : 9;  // box, RETURN, up, down
    ResearchListPictures out;
    const auto load = [&](std::shared_ptr<const render::Sprite>& to, std::size_t entry, std::size_t frame) {
        auto sprite = assets.sprite(kTechSel, entry, frame);
        if (sprite) {
            to = *sprite;
        }
        return sprite ? std::string{} : sprite.error();
    };
    for (const std::string& error :
         {load(out.box, first, 0), load(out.back_pressed, first + 1, 1), load(out.up[0], first + 2, 0),
          load(out.up[1], first + 2, 1), load(out.down[0], first + 3, 0), load(out.down[1], first + 3, 1)}) {
        if (!error.empty()) {
            return Unexpected<std::string>{error};
        }
    }
    return out;
}

// Splits the groups into pages and sets their rows.
void lay_out_research_list(ResearchListArt& list) {
    list.pages = 1;
    std::int32_t y = kFirstY;
    for (ResearchListGroupArt& group : list.groups) {
        const std::int32_t height = kEntryDy[std::min(group.entries.size(), kEntryDy.size() - 1)] + kGroupGap;
        if (y + height > kPageEnd) {
            ++list.pages;
            y = kFirstY;
        }
        group.page = list.pages - 1;
        group.y = y;
        y += height;
    }
}

// Places of a list and its scroll arrows by research slot.
render::Point research_list_at(ResearchMode mode, std::size_t slot) noexcept {
    return {research_dialog_x(mode) + (slot % 2 == 0 ? kRightHalf : kLeftHalf), kListY};
}

render::Rect research_list_up_rect(ResearchMode mode, std::size_t slot) noexcept {
    return moved(kUp, research_list_at(mode, slot).x);
}

render::Rect research_list_down_rect(ResearchMode mode, std::size_t slot) noexcept {
    return moved(kDown, research_list_at(mode, slot).x);
}

// The group and entry under a point.
std::optional<std::pair<std::size_t, std::size_t>> research_list_entry_at(const ResearchListArt& list,
                                                                          ResearchMode mode,
                                                                          const ResearchListState& state,
                                                                          render::Point at) noexcept {
    const std::int32_t left = research_list_at(mode, state.slot).x + kGroupX;
    if (at.x < left || at.x > left + kGroupWidth - kEntryIndent) {
        return std::nullopt;
    }
    for (std::size_t g = 0; g < list.groups.size(); ++g) {
        const ResearchListGroupArt& group = list.groups[g];
        for (std::size_t i = 0; group.page == state.page && i < group.entries.size() && i < kHitTop.size(); ++i) {
            if (at.y >= group.y + kHitTop[i] && at.y <= group.y + kHitBottom[i]) {
                return std::pair{g, i};
            }
        }
    }
    return std::nullopt;
}

// Where research_list_entry_at() finds each of them.
std::vector<render::Rect> research_list_fields(const ResearchListArt& list, ResearchMode mode,
                                               const ResearchListState& state) {
    const std::int32_t left = research_list_at(mode, state.slot).x + kGroupX;
    std::vector<render::Rect> out;
    for (const ResearchListGroupArt& group : list.groups) {
        for (std::size_t i = 0; group.page == state.page && i < group.entries.size() && i < kHitTop.size(); ++i) {
            out.push_back({left, group.y + kHitTop[i], kGroupWidth - kEntryIndent, kHitBottom[i] - kHitTop[i] + 1});
        }
    }
    return out;
}

// The bent line that marks a hovered entry.
void draw_research_mark(render::Framebuffer8& fb, std::int32_t x, std::int32_t top, std::int32_t row,
                        std::int32_t length, std::uint8_t colour) {
    fb.fill_rect({x, top, 1, row - top + 1}, colour);
    fb.fill_rect({x, row, length, 1}, colour);
    for (std::int32_t k = 1; k <= 3; ++k) {
        fb.put({x + length - 1 - k, row - k}, colour);
        fb.put({x + length - 1 - k, row + k}, colour);
    }
}

// The open list: title, arrows, groups and entries of the page.
void draw_research_list(Surface& surface, const render::FontSet& fonts, const ResearchListPictures& pictures,
                        const ResearchListArt& list, ResearchMode mode, const ResearchListState& state) {
    using Part = ResearchListState::Part;
    const render::Point at = research_list_at(mode, state.slot);
    const ResearchColourSets& sets = research_colours(mode);
    surface.pixels().fill_rect({at.x, at.y, kFieldWidth, kFieldHeight}, 0);  // shows through the box's corner
    if (pictures.box) {
        surface.draw(*pictures.box, at);
    }
    render::TextStyle head;
    head.font = kTitleFont;
    head.colours = sets.normal;
    render::draw_text(surface.pixels(), fonts, head,
                      {at.x + kTitleCentre - render::text_width(fonts, head, list.title) / 2, kTitleY}, list.title,
                      nullptr);
    const render::Rect up = research_list_up_rect(mode, state.slot);
    const render::Rect down = research_list_down_rect(mode, state.slot);
    if (const auto& picture = pictures.up[state.pressed == Part::up ? 1 : 0]) {
        surface.draw(*picture, {up.x, up.y});
    }
    if (const auto& picture = pictures.down[state.pressed == Part::down ? 1 : 0]) {
        surface.draw(*picture, {down.x, down.y});
    }
    const std::int32_t x = at.x + kGroupX;
    for (std::size_t g = 0; g < list.groups.size(); ++g) {
        const ResearchListGroupArt& group = list.groups[g];
        if (group.page != state.page) {
            continue;
        }
        const bool hovered = state.hover && state.hover->first == g;
        draw_line(surface, fonts, kTitleFont, hovered ? sets.hover : colours_of(sets, group.state), {x, group.y},
                  group.title, kGroupWidth);
        for (std::size_t i = 0; i < group.entries.size() && i < kHitTop.size(); ++i) {
            const ResearchListEntryArt& entry = group.entries[i];
            draw_line(surface, fonts, kEntryFont,
                      hovered && state.hover->second == i ? sets.hover : colours_of(sets, entry.state),
                      {x + kEntryIndent, group.y + kEntryDy[i]}, entry.text, kEntryTextWidth);
        }
        if (hovered && state.marked) {
            draw_research_mark(surface.pixels(), x + kMarkDx, group.y + kMarkTop,
                               group.y + kEntryDy[state.hover->second] + kMarkRow, kMarkLength,
                               research_highlight_colour(mode));
        }
    }
    if (state.pressed == Part::back && pictures.back_pressed) {
        surface.draw(*pictures.back_pressed, {at.x + kBackX, kBackY});
    }
}

}  // namespace openmoo2::ui
