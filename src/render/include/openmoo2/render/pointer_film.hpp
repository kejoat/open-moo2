// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A mouse pointer of our own that may move (#2426, #2440): small pictures with transparency, shown one after the other,
// and one of them in the size the window needs. The dot that clicks is the same in all of them. No SDL.
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include "openmoo2/formats/palette.hpp"
#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/render/geometry.hpp"

namespace openmoo2::render {

// How many dots of the game's picture a side of a pointer takes at 100 percent in the Remake (#2981; 16 from #2620 on,
// which was too small): as many as the original's pictures have. Drawings of 32 dots take the same room (#2818).
inline constexpr std::int32_t kPointerDots = 24;

struct PointerFilm {
    std::vector<Rgba32Image> pictures{};  // square, all of one size, at least one
    std::chrono::milliseconds each{100};  // how long one is shown
    Point hot{};                          // the dot that clicks
    std::int32_t dots = kPointerDots;     // on a side, whatever size the pictures themselves have

    [[nodiscard]] std::chrono::milliseconds length() const noexcept {
        return each * static_cast<std::int64_t>(pictures.size());
    }
};
using PointerFilmPtr = std::shared_ptr<const PointerFilm>;

// The largest side in pixels of the window: more is not safe on every system.
inline constexpr std::int32_t kMostPointerSide = 256;
// The smallest: below it nobody can tell what a drawing shows (#2620). Only small windows come so far down.
inline constexpr std::int32_t kFewestPointerSide = 12;  // not an empire

// The picture `since` the beginning: `once` from its first to its last, then `then` over and over. `once` may be null.
struct PointerPicture {
    const PointerFilm* film = nullptr;
    std::size_t at = 0;
    friend bool operator==(const PointerPicture&, const PointerPicture&) = default;
};
[[nodiscard]] PointerPicture pointer_picture(const PointerFilm* once, const PointerFilm& then,
                                             std::chrono::milliseconds since) noexcept;

// The side in window pixels of a pointer of `dots` dots, where a dot takes `rows_shown` / `rows` pixels (a picture of
// so many rows, shown so high), in percent of that. At 100 percent a whole number of pixels for each dot where that is
// not more than an eighth away, so the drawings keep their hard edges.
[[nodiscard]] std::int32_t pointer_side(std::int32_t dots, std::int32_t rows, std::int32_t rows_shown,
                                        int percent) noexcept;

// A square picture with `side` pixels on each side: whole blocks where that divides, else every pixel is the mean of
// what lies under it. Transparent dots give no colour to their neighbours.
[[nodiscard]] Rgba32Image pointer_in_size(const Rgba32Image& picture, std::int32_t side);
// Where the dot `hot` of a picture `from` wide lies in one that is `side` wide: its middle.
[[nodiscard]] Point pointer_hot_in_size(Point hot, std::int32_t from, std::int32_t side) noexcept;

// Lays a picture with transparency over an opaque one, for the pictures of test runs; parts outside are left out.
void lay_pointer_over(Rgba32Image& to, const Rgba32Image& pointer, Point at) noexcept;

}  // namespace openmoo2::render
