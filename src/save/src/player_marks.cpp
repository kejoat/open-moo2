// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Small marks a save keeps for the screens: info screen choices, which colony a star opens, colony notices.
#include "openmoo2/save/player_marks.hpp"

#include <algorithm>

#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/empire_fields.hpp"
#include "openmoo2/sim/empire_layout.hpp"

namespace openmoo2::save {
namespace {

constexpr std::uint8_t kNoOrbit = 0xFF;

bool is_empire(const SaveFile& save, int empire) noexcept {
    return sim::layout_for_slots(save.players.size()).empire(empire);
}

// The empire's byte for the info screen: graphs in bits 0..3, the page in bits 4..6.
std::uint8_t* info_byte(SaveFile& save, int empire) {
    const auto index = static_cast<std::size_t>(empire);
    return is_empire(save, empire) && index < save.players.size() ? &save.players[index].raw[kPlayerInfoScreenOffset]
                                                                  : nullptr;
}

// Per star and empire: the orbit of the colony last opened.
std::uint8_t noted_orbit(const Star& star, int empire) {
    return sim::empire_u8(star.raw, kStarLastColonyOffset, static_cast<std::size_t>(empire));
}
void note_orbit(Star& star, int empire, std::uint8_t orbit) {
    sim::set_empire_u8(star.raw, kStarLastColonyOffset, static_cast<std::size_t>(empire), orbit);
}

// The colony on an orbit of the star, whoever owns it.
std::optional<std::uint16_t> colony_on(const SaveFile& save, const Star& star, std::size_t orbit) {
    if (orbit >= star.orbit.size() || star.orbit[orbit] >= save.planets.size()) {
        return std::nullopt;
    }
    const std::uint16_t colony = save.planets[star.orbit[orbit]].colony;
    return colony < save.colonies.size() ? std::optional<std::uint16_t>{colony} : std::nullopt;
}

// Notes and returns the empire's first colony (no outpost) of the star.
std::optional<std::uint16_t> note_first_colony(SaveFile& save, Star& star, int empire) {
    for (std::size_t orbit = 0; orbit < star.orbit.size(); ++orbit) {
        const auto colony = colony_on(save, star, orbit);
        if (colony && save.colonies[*colony].owner == empire && save.colonies[*colony].raw[kColonyOutpostOffset] == 0) {
            note_orbit(star, empire, static_cast<std::uint8_t>(orbit));
            return colony;
        }
    }
    return std::nullopt;
}

}  // namespace

void set_info_graphs(SaveFile& save, int empire, const std::array<bool, 4>& graphs) {
    OPENMOO2_LOG_TRACE("save", "info screen of empire {}: graphs {}{}{}{}", empire, graphs[0] ? 1 : 0,
                       graphs[1] ? 1 : 0, graphs[2] ? 1 : 0, graphs[3] ? 1 : 0);
    if (std::uint8_t* const byte = info_byte(save, empire)) {
        unsigned bits = 0;
        for (std::size_t g = 0; g < graphs.size(); ++g) {
            bits |= graphs[g] ? 1U << g : 0U;
        }
        *byte = static_cast<std::uint8_t>((*byte & 0xF0U) | bits);
    }
}

void set_info_page(SaveFile& save, int empire, std::size_t page) {
    OPENMOO2_LOG_TRACE("save", "info screen of empire {}: page {}", empire, page);
    if (std::uint8_t* const byte = info_byte(save, empire)) {
        *byte = static_cast<std::uint8_t>((*byte & 0x8FU) | ((page & 7U) << 4U));
    }
}

std::optional<std::uint16_t> colony_to_open(SaveFile& save, std::size_t star, int empire) {
    if (star >= save.stars.size() || !is_empire(save, empire)) {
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
    if (colony >= save.colonies.size() || !is_empire(save, empire) ||
        save.colonies[colony].raw[kColonyOutpostOffset] != 0 || save.colonies[colony].planet >= save.planets.size()) {
        return;
    }
    const Planet& planet = save.planets[save.colonies[colony].planet];
    if (planet.star < save.stars.size()) {
        note_orbit(save.stars[planet.star], empire, planet.orbit);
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
        OPENMOO2_LOG_TRACE("save", "colony {}: notice cleared", colony);
    }
}

void note_first_colonies(SaveFile& save, int empire) {
    const std::size_t stars = std::min<std::size_t>(save.star_count, save.stars.size());
    const int slots = sim::layout_for_slots(save.players.size()).slots;
    for (std::size_t s = 0; s < stars; ++s) {
        for (int e = 0; e < slots; ++e) {
            note_orbit(save.stars[s], e, kNoOrbit);
        }
        if (is_empire(save, empire)) {
            (void)note_first_colony(save, save.stars[s], empire);
        }
    }
    OPENMOO2_LOG_TRACE("save", "colonies to open noted anew at {} stars for empire {}", stars, empire);
}

}  // namespace openmoo2::save
