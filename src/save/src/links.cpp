// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Finds a number in a save that leads out of the table it stands for (links.hpp). Measured on 30,155 saves of the
// original and of this program: records in use never have one; the free ones and the exceptions named below do.
#include "openmoo2/save/links.hpp"

#include <algorithm>

#include "openmoo2/core/log.hpp"

namespace openmoo2::save {
namespace {

constexpr std::uint16_t kNone = 0xFFFF;
constexpr int kLastModeWithStar = 2;  // ships: 0 at the star, 1 on the way (500 + star), 2 ordered (1000 + star)
constexpr int kModeStep = 500;

std::optional<BrokenLink> found(const BrokenLink& link) {
    OPENMOO2_LOG_DEBUG("save", "broken link: record {} of kind {} names {} of kind {}, there are {}", link.record,
                       static_cast<int>(link.kind), link.number, static_cast<int>(link.names), link.count);
    return link;
}

}  // namespace

std::optional<BrokenLink> broken_link(const SaveFile& save) {
    using enum RecordKind;
    const std::size_t stars = std::min<std::size_t>(save.star_count, save.stars.size());
    const std::size_t planets = std::min<std::size_t>(save.planet_count, save.planets.size());
    const std::size_t colonies = std::min<std::size_t>(save.header.colony_slot_high_water, save.colonies.size());
    for (std::size_t s = 0; s < stars; ++s) {
        for (const std::uint16_t p : save.stars[s].orbit) {
            if (p != kNone && p >= planets) {
                return found({.kind = star, .record = s, .names = planet, .number = p, .count = planets});
            }
        }
    }
    for (std::size_t p = 0; p < planets; ++p) {
        const Planet& record = save.planets[p];
        if (record.star >= stars) {
            return found({.kind = planet, .record = p, .names = star, .number = record.star, .count = stars});
        }
        // A colony that was lost may still be named: only a number outside the table is wrong.
        if (record.colony != kNone && record.colony >= save.colonies.size()) {
            return found(
                {.kind = planet, .record = p, .names = colony, .number = record.colony, .count = save.colonies.size()});
        }
    }
    for (std::size_t c = 0; c < colonies; ++c) {
        const Colony& record = save.colonies[c];
        if (!record.used()) {
            continue;
        }
        if (record.owner >= save.player_count) {
            return found(
                {.kind = colony, .record = c, .names = empire, .number = record.owner, .count = save.player_count});
        }
        if (record.planet >= planets) {
            return found({.kind = colony, .record = c, .names = planet, .number = record.planet, .count = planets});
        }
    }
    for (std::size_t k = 0; k < save.ships.size() && k < save.ship_count; ++k) {
        const Ship& record = save.ships[k];
        if (record.mode > kLastModeWithStar) {
            continue;  // free, in a build list or lost: the number is a rest
        }
        // The number behind the last star is the invaders' home.
        const int to = static_cast<std::int16_t>(record.star_or_trip) - record.mode * kModeStep;
        if (to < 0 || static_cast<std::size_t>(to) > stars) {
            return found({.kind = ship, .record = k, .names = star, .number = to, .count = stars});
        }
    }
    return std::nullopt;
}

}  // namespace openmoo2::save
