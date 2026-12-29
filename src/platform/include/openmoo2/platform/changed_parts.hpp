// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What of a large picture has changed since the last one (#2408): only that goes to the graphics card, and not more at
// once than fits between two pictures of the monitor. The picture is cut into bands of rows; each knows from which to
// which column it differs. Pure, no SDL.
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/render/geometry.hpp"

namespace openmoo2::platform {

inline constexpr std::int32_t kBandRows = 64;

// Columns of a band; from == to: nothing.
struct BandPart {
    std::int32_t from = 0;
    std::int32_t to = 0;
    [[nodiscard]] bool empty() const noexcept { return from >= to; }
    void join(const BandPart& other) noexcept;
    friend bool operator==(const BandPart&, const BandPart&) = default;
};
using Bands = std::vector<BandPart>;

// Every band whole.
[[nodiscard]] Bands whole_bands(render::Size size);
// Makes `to` equal to `from` and says where it was not. Pictures of another size differ everywhere.
[[nodiscard]] Bands take_changes(const render::Rgba32Image& from, render::Rgba32Image& to);

// What one texture still has to get.
class PartsToSend {
public:
    // The texture is new: everything.
    void all(render::Size size);
    void add(const Bands& changed);
    [[nodiscard]] bool done() const noexcept;
    // The next part, of at most `most` bytes but never less than one band; gone from the list. None = done.
    [[nodiscard]] std::optional<render::Rect> next(std::size_t most);

private:
    render::Size size_{};
    Bands bands_;
};

}  // namespace openmoo2::platform
