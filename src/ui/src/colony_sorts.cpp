// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The buttons of the Remake's further sort keys of the colonies list: places, pictures, the mark on the plate.
#include "openmoo2/ui/colony_sorts.hpp"

#include <algorithm>
#include <memory>
#include <string_view>

#include "openmoo2/ui/colonies_list_screen.hpp"
#include "openmoo2/ui/colour_finder.hpp"
#include "openmoo2/ui/native_look.hpp"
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
// The lit "name" picture: its ends are kept, the column after the left end fills the middle (no lettering there).
constexpr std::int32_t kEndLeft = 8;
constexpr std::int32_t kEndRight = 7;
constexpr std::int32_t kLetterTop = 6;
constexpr std::size_t kLetterFont = 2;
constexpr formats::Vga6 kLetterBody{50, 50, 52};
constexpr formats::Vga6 kLetterShade{26, 26, 30};

constexpr std::array<std::string_view, 3> kEnglish{"Morale", "Growth", "Distance"};
constexpr std::array<std::string_view, 3> kGerman{"Moral", "Wachstum", "Entfernung"};

// One button picture on a background of colour `under`: the lit plate (if `lit`) and the word.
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
                const std::int32_t source = x < kEndLeft             ? x
                                            : x >= width - kEndRight ? right + x - (width - kEndRight)
                                                                     : kEndLeft;
                to[static_cast<std::size_t>(x)] = from[static_cast<std::size_t>(source)];
            }
        }
    }
    const NativePainter painter(surface, surface.palette(), art.fonts.get());
    TextLook look{.font = kLetterFont, .shade = kLetterShade, .body = kLetterBody, .outline = 1, .bold = true};
    if (painter.width(look, word) > width - 4) {
        look.bold = false;
    }
    painter.text(look, {width / 2, kLetterTop}, word, TextPlace::centre);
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

std::shared_ptr<const render::Sprite> part_of(const ColoniesListArt& art, const render::Sprite& picture,
                                              std::int32_t width, bool words) {
    return std::make_shared<const render::Sprite>(
        make_holed_sprite(part_on(art, 0, picture, width, words), part_on(art, 1, picture, width, words)));
}

}  // namespace

std::int32_t one_row_sort_x(std::size_t button, std::int32_t extra) noexcept {
    const auto width = [](std::size_t i) {
        if (i == kSortCount - 1) {
            return kLastWidth;
        }
        return i < kSortCount ? kOriginalWidth[i] : kExtraSortWidth[i - kSortCount];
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

const std::shared_ptr<const render::Sprite>& sort_picture(const ColoniesListArt& art, std::size_t button, bool one_row,
                                                          bool lit) noexcept {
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
        const std::string_view word = art.german ? kGerman[i] : kEnglish[i];
        const auto make = [&](const render::Sprite* lit) {
            return std::make_shared<const render::Sprite>(make_holed_sprite(
                button_on(art, 0, lit, word, kExtraSortWidth[i]), button_on(art, 1, lit, word, kExtraSortWidth[i])));
        };
        art.sort_normal[kSortCount + i] = make(nullptr);
        art.sort_selected[kSortCount + i] = make(art.sort_selected.front().get());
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

void clear_sort_bar(Surface& surface, std::int32_t extra) {
    // A column without lettering between the first two words, repeated over the field (inside its frame).
    constexpr std::size_t kBlank = 139;
    constexpr std::int32_t kFieldLeft = 93, kFieldRight = 512, kTop = 446, kBottom = 471;
    for (std::int32_t y = kTop; y < kBottom; ++y) {
        const auto row = surface.pixels().row(y);
        const std::uint8_t plain = row[kBlank];
        std::ranges::fill(row.subspan(kFieldLeft, static_cast<std::size_t>(kFieldRight - kFieldLeft + extra)), plain);
    }
}

void draw_more_sorts_mark(Surface& surface) {
    constexpr render::Point kAt{79, 454};
    constexpr std::int32_t kHeight = 9;
    const ColourFinder finder(surface.palette());
    const std::uint8_t colour = finder.closest(kLetterBody);
    // A triangle pointing right, one column shorter at each end per step.
    for (std::int32_t x = 0; x <= kHeight / 2; ++x) {
        for (std::int32_t y = x; y < kHeight - x; ++y) {
            surface.pixels().row(kAt.y + y)[static_cast<std::size_t>(kAt.x + x)] = colour;
        }
    }
}

}  // namespace openmoo2::ui
