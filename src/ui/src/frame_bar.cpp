// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The scroll bar built into a metal frame (frame_bar.hpp): our own drawing, one letter for each shade.
#include "openmoo2/ui/frame_bar.hpp"

#include <algorithm>
#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "openmoo2/ui/colour_finder.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::ui {
namespace {

// The shades of grey from dark to light, then the blues of the buttons and the soft edges of their arrows.
constexpr std::string_view kGreys = "123456789abcdefghijklmnpqr";
struct Shade {
    char letter;
    formats::Vga6 colour;
};
constexpr auto kShades = std::to_array<Shade>({
    {'1', {1, 1, 2}},    {'2', {3, 3, 4}},    {'3', {4, 4, 5}},    {'4', {5, 6, 6}},    {'5', {6, 8, 8}},
    {'6', {9, 10, 10}},  {'7', {12, 12, 13}}, {'8', {14, 15, 16}}, {'9', {16, 17, 17}}, {'a', {18, 20, 21}},
    {'b', {21, 22, 22}}, {'c', {23, 24, 24}}, {'d', {25, 25, 25}}, {'e', {28, 29, 29}}, {'f', {30, 31, 31}},
    {'g', {32, 32, 32}}, {'h', {35, 36, 36}}, {'i', {37, 38, 38}}, {'j', {39, 39, 39}}, {'k', {42, 43, 43}},
    {'l', {44, 44, 44}}, {'m', {46, 46, 46}}, {'n', {48, 48, 51}}, {'p', {51, 51, 51}}, {'q', {55, 55, 55}},
    {'r', {57, 57, 57}}, {'s', {2, 5, 10}},   {'t', {4, 8, 16}},   {'y', {16, 16, 24}}, {'z', {19, 22, 26}},
    {'A', {26, 26, 31}}, {'B', {33, 33, 36}},
});

constexpr std::int32_t kRail = 3;  // columns of each rail
constexpr std::string_view kLeftRail = "7e8", kRightRail = "6c7";
constexpr std::string_view kLeftEnd = "4b8", kRightEnd = "7a4";  // the corners at both ends of the bar
constexpr std::string_view kWell = "1253333333521";
constexpr auto kInside = static_cast<std::int32_t>(kWell.size());
static_assert(kInside + 2 * kRail == kFrameBarWidth);

// A button: its upper edge, the recess, its lower edge.
constexpr std::array<std::string_view, 3> kPlateTop{"8bcdeeeeeedb8", "bikkkkkkkiihb", "dca99888999cb"};
constexpr std::string_view kRecess = "b6sttttttts59";
constexpr std::array<std::string_view, 3> kPlateFoot{"ca888888888a9", "bdeeeeeeeedb8", "7766666666654"};

// The arrow that points up, a dot where the recess shows; the one that points down is the same upside down.
constexpr std::array<std::string_view, 14> kArrow{"....A....", "...yqz...", "...AqB...", "..ymqpz..", "..BkqkB..",
                                                  "..BkpkB..", ".yjkpijz.", ".BikpihB.", "yhikpihgA", "BijmqjhgB",
                                                  "BikBzBjgB", "BiBz.zBgB", "BBz...zBB", "Az.....zA"};
constexpr std::size_t kArrowRow = 5;  // of the button

// The handle: its upper edge, the plain rows, one groove, its lower edge.
constexpr std::array<std::string_view, 3> kHandleTop{"8dbbbbbbbbb97", "dpqqpppnnmlh9", "ejkllkkjiige9"};
constexpr std::string_view kHandleRow = "behjkkjihgfd8";
constexpr std::array<std::string_view, 3> kGroove{"begeeeeeeedd8", "beb7777777bd8", "bejnnnmmllkd8"};
constexpr std::array<std::string_view, 3> kHandleFoot{"aedghhgffedb7", "9abbaaa999986", "6444444444443"};
constexpr std::int32_t kEdge = 3, kGrooves = 3, kGrooveStep = 4;  // rows of an edge; a plain row after each groove
constexpr std::int32_t kGrip = kGrooves * kGrooveStep - 1;        // rows from the first groove to the last
static_assert(kFrameBarLeastHandle == 2 * kEdge + kGrip + 2);

// The shade `steps` lighter or the lightest; a blue stays.
char lighter(char letter, std::size_t steps) {
    const std::size_t at = kGreys.find(letter);
    return at == std::string_view::npos ? letter : kGreys[std::min(at + steps, kGreys.size() - 1)];
}

// The rows of a button without its rails. Pressed, the light falls on the other edges, the recess is darker and the
// arrow stands a row lower.
std::vector<std::string> button_rows(bool points_up, bool pressed) {
    std::vector<std::string> rows(kPlateTop.begin(), kPlateTop.end());
    rows.resize(static_cast<std::size_t>(kFrameBarButtonHeight) - kPlateFoot.size(), std::string{kRecess});
    rows.insert(rows.end(), kPlateFoot.begin(), kPlateFoot.end());
    if (pressed) {
        std::ranges::reverse(rows);
        for (std::string& row : rows) {
            std::ranges::reverse(row);
            std::ranges::replace(row, 's', '1');
            std::ranges::replace(row, 't', 's');
        }
    }
    for (std::size_t i = 0; i < kArrow.size(); ++i) {
        const std::string_view line = kArrow[points_up ? i : kArrow.size() - 1 - i];
        std::string& row = rows[kArrowRow + i + (pressed ? 1 : 0)];
        const std::size_t left = (row.size() - line.size()) / 2;
        for (std::size_t x = 0; x < line.size(); ++x) {
            if (line[x] != '.') {
                row[left + x] = line[x];
            }
        }
    }
    return rows;
}

// A button with its piece of the rails as a picture. None of its dots has the number 0, which would be clear.
std::shared_ptr<const render::Sprite> button(const FrameBarArt& art, bool points_up, bool pressed) {
    auto out = std::make_shared<render::Sprite>();
    out->size = {kFrameBarWidth, kFrameBarButtonHeight};
    out->coding = render::Sprite::Coding::raw;
    const std::vector<std::string> rows = button_rows(points_up, pressed);
    for (std::size_t y = 0; y < rows.size(); ++y) {
        const bool end = y == (points_up ? 0 : rows.size() - 1);
        for (const std::string_view part :
             {end ? kLeftEnd : kLeftRail, std::string_view{rows[y]}, end ? kRightEnd : kRightRail}) {
            for (const char c : part) {
                out->bytes.push_back(art.inks.at(static_cast<std::size_t>(c)));
            }
        }
    }
    return out;
}

// Row `y` of a handle of `height` rows.
std::string_view handle_row(std::int32_t y, std::int32_t height) {
    const auto of = [](const auto& rows, std::int32_t i) { return rows.at(static_cast<std::size_t>(i)); };
    if (y < kEdge) {
        return of(kHandleTop, y);
    }
    if (y >= height - kEdge) {
        return of(kHandleFoot, y - (height - kEdge));
    }
    const std::int32_t in_grip = y - (height / 2 - kGrip / 2);
    if (in_grip >= 0 && in_grip < kGrip && in_grip % kGrooveStep < kEdge) {
        return of(kGroove, in_grip % kGrooveStep);
    }
    return kHandleRow;
}

}  // namespace

std::shared_ptr<const FrameBarArt> make_frame_bar(const formats::Vga6Palette& palette) {
    auto art = std::make_shared<FrameBarArt>();
    const ColourFinder finder(palette);
    for (const Shade& shade : kShades) {
        art->inks.at(static_cast<std::size_t>(shade.letter)) = finder.closest(shade.colour);
    }
    art->up = button(*art, true, false);
    art->down = button(*art, false, false);
    art->up_pressed = button(*art, true, true);
    art->down_pressed = button(*art, false, true);
    return art;
}

FrameBarHandle shown_handle(FrameBarHandle handle, std::int32_t track) noexcept {
    const std::int32_t height = std::min(std::max(handle.height, kFrameBarLeastHandle), std::max(track, 0));
    const std::int32_t way = track - handle.height, shown_way = track - height;
    const std::int32_t top = std::clamp(handle.top, 0, std::max(way, 0));
    return {.top = way > 0 && height != handle.height ? (top * shown_way + way / 2) / way : top, .height = height};
}

void draw_frame_bar(Surface& surface, const FrameBarArt& art, const FrameBarPlace& place, FrameBarHandle handle,
                    bool held) {
    constexpr std::size_t kHeldLight = 2;  // shades
    const FrameBarHandle shown = shown_handle(handle, place.track);
    const auto line = [&](std::int32_t x, std::int32_t y, std::string_view letters, std::size_t light) {
        for (const char c : letters) {
            surface.pixels().put({x++, y}, art.inks.at(static_cast<std::size_t>(lighter(c, light))));
        }
    };
    for (std::int32_t y = place.track_top() - 1; y < place.down().y; ++y) {
        line(place.at.x, y, kLeftRail, 0);
        const std::int32_t in_handle = y - place.track_top() - shown.top;
        if (in_handle >= 0 && in_handle < shown.height) {
            line(place.at.x + kRail, y, handle_row(in_handle, shown.height), held ? kHeldLight : 0);
        } else {
            line(place.at.x + kRail, y, kWell, 0);
        }
        line(place.at.x + kRail + kInside, y, kRightRail, 0);
    }
    render::draw_sprite(surface.pixels(), *art.up, place.up(), nullptr);
    render::draw_sprite(surface.pixels(), *art.down, place.down(), nullptr);
}

}  // namespace openmoo2::ui
