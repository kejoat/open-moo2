// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The places of the entries and bits of the empires 8 to 12 in the extension of a wide record (#434).
#include "openmoo2/sim/empire_fields.hpp"

#include <atomic>

#include "openmoo2/core/log.hpp"

namespace openmoo2::sim::wide {
namespace {

// Where the extension part of the field that begins at an offset of the original record lies; 0 = no such field.
struct Place {
    std::uint16_t at = 0;
    std::uint8_t size = 0;  // bytes per entry, 0 = a mask
    std::uint8_t kept = 0;
    std::uint8_t entries = 0;
};

// The places of one kind of record: the arrays in the order of their list, then the masks.
template <std::size_t Record, std::size_t Arrays, std::size_t Masks>
constexpr std::array<Place, Record> places(const std::array<Array, Arrays>& arrays,
                                           const std::array<int, Masks>& masks) {
    std::array<Place, Record> out{};
    int next = static_cast<int>(Record);
    for (const Array& a : arrays) {
        out[static_cast<std::size_t>(a.offset)] = {static_cast<std::uint16_t>(next), static_cast<std::uint8_t>(a.size),
                                                   static_cast<std::uint8_t>(a.kept),
                                                   static_cast<std::uint8_t>(a.entries)};
        next += (a.entries - a.kept) * a.size;
    }
    for (const int m : masks) {
        out[static_cast<std::size_t>(m)] = {static_cast<std::uint16_t>(next++), 0, 0, 0};
    }
    return out;
}
constexpr auto kStarPlaces = places<kOldStar>(kStarArrays, kStarMasks);
constexpr auto kPlayerPlaces = places<kOldPlayer>(kPlayerArrays, kPlayerMasks);
constexpr auto kColonyPlaces = places<kOldColony>(kColonyArrays, std::array<int, 0>{});

// The place of the field at `offset`, an empty one when the record has no such field.
Place place_of(int record, int offset) noexcept {
    const auto pick = [offset](const auto& table) {
        return offset >= 0 && static_cast<std::size_t>(offset) < table.size() ? table[static_cast<std::size_t>(offset)]
                                                                              : Place{};
    };
    return record == kStar ? pick(kStarPlaces) : record == kPlayer ? pick(kPlayerPlaces) : pick(kColonyPlaces);
}

// Tells the log about an access that has no place (the first 50 of a run).
int nowhere(int record, int offset, int size, int e) noexcept {
    constexpr int kMostReports = 50;
    static std::atomic<int> reports{0};
    if (reports.fetch_add(1, std::memory_order_relaxed) < kMostReports) {
        try {
            OPENMOO2_LOG_ERROR("sim", "record of {} bytes: no entry {} of {} bytes in a field at 0x{:X}, ignored",
                               record, e, size, offset);
        } catch (...) {  // a log that fails must not end the turn
            return kNowhere;
        }
    }
    return kNowhere;
}

}  // namespace

int entry_offset(int record, int offset, int size, int e) noexcept {
    const Place p = place_of(record, offset);
    if (p.at == 0 || p.size != size || e >= p.entries) {
        return nowhere(record, offset, size, e);
    }
    return e < p.kept ? offset + e * size : p.at + (e - p.kept) * size;
}

int mask_offset(int record, int offset) noexcept {
    const Place p = place_of(record, offset);
    return p.at == 0 || p.size != 0 ? nowhere(record, offset, 0, kOld) : p.at;
}

}  // namespace openmoo2::sim::wide
