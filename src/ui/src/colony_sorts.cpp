// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The Remake's further sort keys of the colonies list: places, pictures, the mark on the plate, a colony's people.
#include "openmoo2/ui/colony_sorts.hpp"

#include <algorithm>
#include <memory>
#include <string_view>
#include <vector>

#include "openmoo2/ui/colonies_list_screen.hpp"
#include "openmoo2/ui/colour_finder.hpp"
#include "openmoo2/ui/lettering.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/pop_icons.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::ui {
namespace {

// The bar's dark field: from the first button to the right edge of the last one at 640 columns.
constexpr std::int32_t kBarLeft = kListSortX.front();
constexpr std::int32_t kBarWidth = 427;
constexpr std::array<std::int32_t, kSortCount> kOriginalWidth{50, 78, 42, 63, 66, 86, 36};
// In one row the last button and the row end before the field's frame.
constexpr std::int32_t kRowWidth = 423;
constexpr std::int32_t kLastWidth = 32;
// The lit "name" picture: its first columns are the bar's own frame and are left out (#499: a grey line beside the lit
// button); the columns up to kEndLeft make the left end, the last of them fills the middle (no lettering there), the
// right end is kept.
constexpr std::int32_t kBarFrame = 4;
constexpr std::int32_t kEndLeft = 8;
constexpr std::int32_t kEndRight = 7;
constexpr std::int32_t kLetterTop = 8;
// The colours of the painted words beside them, chosen or not.
constexpr formats::Vga6 kLetterBody{49, 49, 49};
constexpr formats::Vga6 kLetterRing{18, 18, 18};
constexpr formats::Vga6 kLitBody{49, 52, 63};
constexpr formats::Vga6 kLitRing{15, 14, 46};

constexpr std::array<std::string_view, 4> kEnglish{"Morale", "Growth", "Distance", "People"};
constexpr std::array<std::string_view, 4> kGerman{"Moral", "Wachstum", "Entfernung", "Volk"};

// One button picture on a background of colour `under`: the lit plate (if `lit`) and the word in our lettering.
render::Framebuffer8 button_on(const ColoniesListArt& art, std::uint8_t under, const render::Sprite* lit,
                               std::string_view word, std::int32_t width) {
    const render::Size size{width, art.sort_normal.front()->size.h};
    Surface surface;
    surface.apply(*art.palette);
    surface.fill(under);
    if (lit != nullptr) {
        Surface plate;
        plate.apply(*art.palette);
        plate.fill(under);
        plate.draw(*lit, {0, 0});
        const std::int32_t right = lit->size.w - kEndRight;
        for (std::int32_t y = 0; y < size.h; ++y) {
            const auto from = plate.pixels().row(y);
            const auto to = surface.pixels().row(y);
            for (std::int32_t x = 0; x < width; ++x) {
                const std::int32_t source =
                    x >= width - kEndRight ? right + x - (width - kEndRight) : std::min(x + kBarFrame, kEndLeft);
                to[static_cast<std::size_t>(x)] = from[static_cast<std::size_t>(source)];
            }
        }
    }
    NativePainter painter(surface, surface.palette(), art.fonts.get());
    const LetterWord letters = fitted_word(word, kTabLetters, width - kSortWordRoom);
    const LetterLook look{.body = lit != nullptr ? kLitBody : kLetterBody,
                          .ring = lit != nullptr ? kLitRing : kLetterRing};
    draw_word(painter, letters, look, {(width - letters.size.w) / 2, kLetterTop});
    render::Framebuffer8 out(size, 0);
    for (std::int32_t y = 0; y < size.h; ++y) {
        std::ranges::copy(surface.pixels().row(y).first(static_cast<std::size_t>(width)), out.row(y).begin());
    }
    return out;
}

// The first `width` columns of a picture of the original, on a background of colour `under`; `words` leaves out the
// bar's dark blue behind the lettering.
render::Framebuffer8 part_on(const ColoniesListArt& art, std::uint8_t under, const render::Sprite& picture,
                             std::int32_t width, bool words) {
    Surface surface;
    surface.apply(*art.palette);
    surface.fill(under);
    surface.draw(picture, {0, 0});
    render::Framebuffer8 out({width, picture.size.h}, 0);
    for (std::int32_t y = 0; y < picture.size.h; ++y) {
        const auto from = surface.pixels().row(y);
        for (std::size_t x = 0; x < static_cast<std::size_t>(width); ++x) {
            const formats::Vga6& c = surface.palette()[from[x]];
            const bool field = words && c.b > c.r + 4 && c.r < 16;
            out.row(y)[x] = field ? under : from[x];
        }
    }
    return out;
}

std::shared_ptr<const render::Sprite> button_picture(const ColoniesListArt& art, const render::Sprite* lit,
                                                     std::string_view word, std::int32_t width) {
    return std::make_shared<const render::Sprite>(
        make_holed_sprite(button_on(art, 0, lit, word, width), button_on(art, 1, lit, word, width)));
}

std::shared_ptr<const render::Sprite> part_of(const ColoniesListArt& art, const render::Sprite& picture,
                                              std::int32_t width, bool words) {
    return std::make_shared<const render::Sprite>(
        make_holed_sprite(part_on(art, 0, picture, width, words), part_on(art, 1, picture, width, words)));
}

}  // namespace

std::string_view further_sort_word(std::size_t further, bool german) noexcept {
    return (german ? kGerman : kEnglish)[std::min(further, kEnglish.size() - 1)];
}

std::int32_t one_row_sort_x(std::size_t button, std::int32_t extra) noexcept {
    const auto& further = extra >= kBoldRowNeed ? kRowSortWidth : kNarrowSortWidth;
    const auto width = [&further](std::size_t i) {
        if (i == kSortCount - 1) {
            return kLastWidth;
        }
        return i < kSortCount ? kOriginalWidth[i] : further[i - kSortCount];
    };
    std::int32_t all = 0;
    for (std::size_t i = 0; i < kAllSortCount; ++i) {
        all += width(i);
    }
    // The free columns are shared between the gaps.
    const std::int32_t spare = std::max(kRowWidth + extra - all, 0);
    std::int32_t x = kBarLeft;
    for (std::size_t i = 0; i < button; ++i) {
        x += width(i);
    }
    return x + spare * static_cast<std::int32_t>(button) / static_cast<std::int32_t>(kAllSortCount - 1);
}

std::int32_t page_sort_x(std::size_t further, std::int32_t extra) noexcept {
    std::int32_t all = 0;
    for (const std::int32_t w : kExtraSortWidth) {
        all += w;
    }
    const std::int32_t gap = (kBarWidth + extra - all) / static_cast<std::int32_t>(kExtraSortWidth.size() + 1);
    std::int32_t x = kBarLeft + gap;
    for (std::size_t i = 0; i < further && i < kExtraSortWidth.size(); ++i) {
        x += kExtraSortWidth[i] + gap;
    }
    return x;
}

const std::shared_ptr<const render::Sprite>& sort_picture(const ColoniesListArt& art, std::size_t button,
                                                          const ColoniesListLayout& layout, bool lit) noexcept {
    const bool one_row = layout.sorts_in_one_row();
    if (one_row && button >= kSortCount) {
        const bool bold = layout.extra() >= kBoldRowNeed;
        const std::size_t i = button - kSortCount;
        const auto& own = bold ? (lit ? art.row_selected[i] : art.row_normal[i])
                               : (lit ? art.narrow_selected[i] : art.narrow_normal[i]);
        if (own) {
            return own;
        }
    }
    if (one_row && button < kSortCount) {
        if (!lit && art.sort_words[button]) {
            return art.sort_words[button];
        }
        if (lit && button == kSortCount - 1 && art.sort_last_lit) {
            return art.sort_last_lit;
        }
    }
    return lit ? art.sort_selected[button] : art.sort_normal[button];
}

bool sort_shown(std::size_t button, const ColoniesListLayout& layout, bool more) noexcept {
    if (!layout.extra_sorts) {
        return button < kSortCount;
    }
    return layout.sorts_in_one_row() || (button >= kSortCount) == more;
}

void make_extra_sort_buttons(ColoniesListArt& art) {
    if (!art.palette || !art.fonts || !art.sort_normal.front() || !art.sort_selected.front()) {
        return;
    }
    for (std::size_t i = 0; i < kExtraSortWidth.size(); ++i) {
        const std::string_view word = further_sort_word(i, art.german);
        const render::Sprite* lit = art.sort_selected.front().get();
        art.sort_normal[kSortCount + i] = button_picture(art, nullptr, word, kExtraSortWidth[i]);
        art.sort_selected[kSortCount + i] = button_picture(art, lit, word, kExtraSortWidth[i]);
        art.row_normal[i] = button_picture(art, nullptr, word, kRowSortWidth[i]);
        art.row_selected[i] = button_picture(art, lit, word, kRowSortWidth[i]);
        art.narrow_normal[i] = button_picture(art, nullptr, word, kNarrowSortWidth[i]);
        art.narrow_selected[i] = button_picture(art, lit, word, kNarrowSortWidth[i]);
    }
    for (std::size_t i = 0; i < kSortCount; ++i) {
        if (const auto& normal = art.sort_normal[i]) {
            const std::int32_t width = i == kSortCount - 1 ? std::min(normal->size.w, kLastWidth) : normal->size.w;
            art.sort_words[i] = part_of(art, *normal, width, true);
        }
    }
    if (const auto& last = art.sort_selected[kSortCount - 1]) {
        art.sort_last_lit = part_of(art, *last, std::min(last->size.w, kLastWidth), false);
    }
}

void clear_sort_bar(Surface& surface, std::int32_t extra, std::int32_t down) {
    // A column without lettering between the first two words, repeated over the field (inside its frame).
    constexpr std::size_t kBlank = 139;
    constexpr std::int32_t kFieldLeft = 93, kFieldRight = 512, kTop = 446, kBottom = 471;
    for (std::int32_t y = kTop + down; y < kBottom + down; ++y) {
        const auto row = surface.pixels().row(y);
        const std::uint8_t plain = row[kBlank];
        std::ranges::fill(row.subspan(kFieldLeft, static_cast<std::size_t>(kFieldRight - kFieldLeft + extra)), plain);
    }
}

void draw_more_sorts_mark(Surface& surface, std::int32_t down) {
    constexpr render::Point kAt{79, 454};
    constexpr std::int32_t kHeight = 9;
    const ColourFinder finder(surface.palette());
    const std::uint8_t colour = finder.closest(kLetterBody);
    // A triangle pointing right, one column shorter at each end per step.
    for (std::int32_t x = 0; x <= kHeight / 2; ++x) {
        for (std::int32_t y = x; y < kHeight - x; ++y) {
            surface.pixels().row(kAt.y + down + y)[static_cast<std::size_t>(kAt.x + x)] = colour;
        }
    }
}

ColonyPeople colony_people(const sim::ColoniesListView& view, const sim::ColoniesListRow& row,
                           const ColoniesListTexts& texts) {
    // One group per people's name; natives and androids are peoples of their own, whatever a race is called (#1481).
    struct Group {
        ColonyPeople people{};
        sim::PopKind kind = sim::PopKind::ordinary;
        std::int32_t number = 0;
        std::int32_t count = 0;
    };
    std::vector<Group> groups;
    for (const sim::PopSight& pop : row.view.pops) {
        Group g{.people = {.own = false}, .kind = pop.kind, .number = pop.race, .count = 1};
        if (pop.kind == sim::PopKind::native) {
            g.people.name = texts.e_string(kNativeWord);
            g.number = sim::kRaceCount;
        } else if (pop.kind == sim::PopKind::android) {
            g.people.name = texts.e_string(kAndroidWord);
            g.number = sim::kRaceCount + 1;
        } else {
            g.people.own = pop.empire == view.viewer;
            if (pop.empire < view.races.size()) {
                g.people.name = view.races[pop.empire];
            }
        }
        const auto same = std::ranges::find_if(
            groups, [&](const Group& o) { return o.kind == g.kind && o.people.name == g.people.name; });
        if (same == groups.end()) {
            groups.push_back(std::move(g));
        } else {
            ++same->count;
            same->people.own = same->people.own || g.people.own;
            same->number = std::min(same->number, g.number);
        }
    }
    const auto less = [](const Group& a, const Group& b) {
        if (a.count != b.count) {
            return a.count < b.count;
        }
        if (a.people.own != b.people.own) {
            return b.people.own;
        }
        return a.number > b.number;
    };
    const auto largest = std::ranges::max_element(groups, less);
    return largest == groups.end() ? ColonyPeople{} : largest->people;
}

}  // namespace openmoo2::ui
