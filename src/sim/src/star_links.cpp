// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The net of bands between the stars of an empire (#698, docs/design/map-areas.md "Corridors"). Whole numbers and
// galaxy places only, so the net is the same wherever the map looks.
#include <algorithm>
#include <cstdint>
#include <tuple>
#include <vector>

#include "openmoo2/sim/map_overlay.hpp"

namespace openmoo2::sim {
namespace {

constexpr std::int64_t kLongest = std::int64_t{kLinkParsecs} * kUnitsPerParsec;
constexpr std::int64_t kFree = kUnitsPerParsec;  // a band stays that far from another empire's stars

struct Place {
    std::int64_t x = 0;
    std::int64_t y = 0;
    friend bool operator==(const Place&, const Place&) = default;
};

Place place_of(const GalaxyView& view, std::uint16_t star) {
    return {view.stars[star].x, view.stars[star].y};
}

std::int64_t squared(Place a, Place b) noexcept {
    return (a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y);
}

// On which side of the line from a to b the place p is.
std::int64_t side(Place a, Place b, Place p) noexcept {
    return (b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x);
}

// True when p is less than kFree away from the line between a and b.
bool touches(Place a, Place b, Place p) noexcept {
    const std::int64_t length = squared(a, b);
    const std::int64_t along = (p.x - a.x) * (b.x - a.x) + (p.y - a.y) * (b.y - a.y);
    if (along <= 0 || along >= length) {
        return std::min(squared(a, p), squared(b, p)) < kFree * kFree;
    }
    const std::int64_t off = side(a, b, p);
    return off * off < kFree * kFree * length;
}

bool cross(Place a, Place b, Place c, Place d) noexcept {
    const auto apart = [](std::int64_t p, std::int64_t q) { return (p < 0 && q > 0) || (p > 0 && q < 0); };
    return apart(side(a, b, c), side(a, b, d)) && apart(side(c, d, a), side(c, d, b));
}

}  // namespace

std::vector<StarLink> star_links(const GalaxyView& view, const std::vector<HeldStar>& held) {
    struct Wish {
        std::int64_t length = 0;
        StarLink link{};
    };
    std::vector<Wish> wishes;
    for (std::size_t i = 0; i < held.size(); ++i) {
        const Place a = place_of(view, held[i].star);
        for (std::size_t j = i + 1; j < held.size(); ++j) {
            const Place b = place_of(view, held[j].star);
            const std::int64_t length = squared(a, b);
            if (held[j].colour != held[i].colour || length == 0 || length > kLongest * kLongest) {
                continue;
            }
            const bool in_the_way = std::ranges::any_of(held, [&](const HeldStar& h) {
                const Place p = place_of(view, h.star);
                return h.colour == held[i].colour ? squared(a, p) < length && squared(b, p) < length : touches(a, b, p);
            });
            if (!in_the_way) {
                wishes.push_back({length, {held[i].star, held[j].star, held[i].colour}});
            }
        }
    }
    std::ranges::sort(wishes, {}, [](const Wish& w) { return std::tuple(w.length, w.link.from, w.link.to); });
    std::vector<StarLink> out;
    // The wormholes first: they lie below.
    for (const HeldStar& h : held) {
        const std::uint16_t end = view.stars[h.star].wormhole_to;
        const auto other = std::ranges::find(held, end, &HeldStar::star);
        if (other == held.end() || other->colour != h.colour) {
            continue;
        }
        const bool there = std::ranges::any_of(out, [&](const StarLink& l) { return l.from == end && l.to == h.star; });
        if (!there) {
            out.push_back({h.star, end, h.colour});
        }
    }
    // Then the neighbours, the shortest band first.
    const auto first = static_cast<std::ptrdiff_t>(out.size());
    for (const Wish& w : wishes) {
        const Place a = place_of(view, w.link.from);
        const Place b = place_of(view, w.link.to);
        if (std::none_of(out.begin() + first, out.end(), [&](const StarLink& l) {
                return cross(a, b, place_of(view, l.from), place_of(view, l.to));
            })) {
            out.push_back(w.link);
        }
    }
    return out;
}

}  // namespace openmoo2::sim
