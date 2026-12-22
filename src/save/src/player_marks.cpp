// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/save/player_marks.hpp"

#include <algorithm>

namespace openmoo2::save {
namespace {

constexpr int kEmpires = 8;
constexpr std::uint8_t kNoOrbit = 0xFF;

bool is_empire(int empire) noexcept {
    return empire >= 0 && empire < kEmpires;
}

std::uint8_t* info_byte(SaveFile& save, int empire) {
    const auto index = static_cast<std::size_t>(empire);
    return is_empire(empire) && index < save.players.size() ? &save.players[index].raw[kPlayerInfoScreenOffset]
                                                            : nullptr;
}

std::uint8_t& noted_orbit(Star& star, int empire) {
    return star.raw[kStarLastColonyOffset + static_cast<std::size_t>(empire)];
}

// The colony on an orbit of the star, whoever owns it.
std::optional<std::uint16_t> colony_on(const SaveFile& save, const Star& star, std::size_t orbit) {
    if (orbit >= star.orbit.size() || star.orbit[orbit] >= save.planets.size()) {
        return std::nullopt;
    }
    const std::uint16_t colony = save.planets[star.orbit[orbit]].colony;
    return colony < save.colonies.size() ? std::optional<std::uint16_t>{colony} : std::nullopt;
}

std::optional<std::uint16_t> note_first_colony(SaveFile& save, Star& star, int empire) {
    for (std::size_t orbit = 0; orbit < star.orbit.size(); ++orbit) {
        const auto colony = colony_on(save, star, orbit);
        if (colony && save.colonies[*colony].owner == empire && save.colonies[*colony].raw[kColonyOutpostOffset] == 0) {
            noted_orbit(star, empire) = static_cast<std::uint8_t>(orbit);
            return colony;
        }
    }
    return std::nullopt;
}

}  // namespace

void set_info_graphs(SaveFile& save, int empire, const std::array<bool, 4>& graphs) {
    if (std::uint8_t* const byte = info_byte(save, empire)) {
        unsigned bits = 0;
        for (std::size_t g = 0; g < graphs.size(); ++g) {
            bits |= graphs[g] ? 1U << g : 0U;
        }
        *byte = static_cast<std::uint8_t>((*byte & 0xF0U) | bits);
    }
}

void set_info_page(SaveFile& save, int empire, std::size_t page) {
    if (std::uint8_t* const byte = info_byte(save, empire)) {
        *byte = static_cast<std::uint8_t>((*byte & 0x8FU) | ((page & 7U) << 4U));
    }
}

std::optional<std::uint16_t> colony_to_open(SaveFile& save, std::size_t star, int empire) {
    if (star >= save.stars.size() || !is_empire(empire)) {
        return std::nullopt;
    }
    Star& record = save.stars[star];
    const auto noted = colony_on(save, record, noted_orbit(record, empire));
    if (noted && save.colonies[*noted].owner == empire) {
        return noted;
    }
    return note_first_colony(save, record, empire);
}

void note_colony_opened(SaveFile& save, std::size_t colony, int empire) {
    if (colony >= save.colonies.size() || !is_empire(empire) || save.colonies[colony].raw[kColonyOutpostOffset] != 0 ||
        save.colonies[colony].planet >= save.planets.size()) {
        return;
    }
    const Planet& planet = save.planets[save.colonies[colony].planet];
    if (planet.star < save.stars.size()) {
        noted_orbit(save.stars[planet.star], empire) = planet.orbit;
    }
}

std::int16_t colony_notice(const SaveFile& save, std::size_t colony) noexcept {
    return colony < save.colonies.size() ? save.colonies[colony].queue[kColonyNoticeSlot] : kNoColonyNotice;
}

void clear_colony_notice(SaveFile& save, std::size_t colony) noexcept {
    if (colony < save.colonies.size()) {
        // A save is written from the decoded words over the raw record: both have to change.
        constexpr std::size_t kNoticeOffset = 0x123;
        save::Colony& c = save.colonies[colony];
        c.queue[kColonyNoticeSlot] = kNoColonyNotice;
        c.raw[kNoticeOffset] = 0xFF;
        c.raw[kNoticeOffset + 1] = 0xFF;
    }
}

void note_first_colonies(SaveFile& save, int empire) {
    const std::size_t stars = std::min<std::size_t>(save.star_count, save.stars.size());
    for (std::size_t s = 0; s < stars; ++s) {
        for (int e = 0; e < kEmpires; ++e) {
            noted_orbit(save.stars[s], e) = kNoOrbit;
        }
        if (is_empire(empire)) {
            (void)note_first_colony(save, save.stars[s], empire);
        }
    }
}

}  // namespace openmoo2::save
