// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The fields of the star, player and colony records with one entry or one bit per empire (docs/design/more-empires.md,
// section 2). A record of a game with 13 empires is the original's record plus an extension at its end: the first
// entries and bits stay where they are, the entries and bits from 8 on lie in the extension. Only such a "wide"
// record has another size, so the size tells the layout. The lists here are the only place that knows the fields.
// RecordTable reads and writes them (`u8_of`, `mask` ...); the functions at the end do it for a record kept as bytes.
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace openmoo2::sim {

namespace wide {
inline constexpr int kSlots = 13, kOld = 8;  // empires of a wide record, and those with a place in the original record

// An array with one entry per empire: offset, bytes per entry, entries the original record has, entries needed.
struct Array {
    int offset = 0;
    int size = 1;
    int kept = kOld;
    int entries = kSlots;
};
inline constexpr std::array<Array, 4> kStarArrays{{{0x17, 1}, {0x42, 1}, {0x54, 2}, {0x67, 1}}};
inline constexpr std::array<Array, 65> kPlayerArrays{
    {{0x1F2, 2}, {0x584, 1}, {0x58D, 1}, {0x595, 1}, {0x5A4, 2}, {0x5B4, 2}, {0x5C6, 2}, {0x5D6, 2}, {0x5EC, 4},
     {0x60F, 1}, {0x617, 1}, {0x61F, 1}, {0x627, 1}, {0x62F, 1}, {0x637, 1}, {0x63F, 2}, {0x64F, 1}, {0x657, 1},
     {0x65F, 2}, {0x66F, 2}, {0x67F, 2}, {0x68F, 2}, {0x69F, 2}, {0x6AF, 2}, {0x6BF, 2}, {0x6CF, 1}, {0x6D7, 1},
     {0x6DF, 1}, {0x6E7, 1}, {0x6EF, 2}, {0x6FF, 2}, {0x70F, 1}, {0x717, 1}, {0x71F, 1}, {0x727, 1}, {0x72F, 1},
     {0x737, 2}, {0x747, 1}, {0x74F, 1}, {0x757, 1}, {0x75F, 1}, {0x767, 1}, {0x76F, 1}, {0x777, 2}, {0x787, 1},
     {0x78F, 4}, {0x7AF, 1}, {0x7B7, 2}, {0x7CC, 2}, {0x7DC, 1}, {0x7E4, 1}, {0x7EE, 1}, {0x7F6, 1}, {0x7FE, 1},
     {0x806, 1}, {0x80E, 1}, {0x817, 2}, {0x827, 2}, {0x837, 2}, {0x847, 2}, {0x857, 4}, {0x887, 1}, {0x88F, 1},
     {0x897, 1}, {0xE57, 1}}};
// The growth of the colony's people has an entry per kind: ten in the original, 15 with 13 empires. The food and the
// industry its people use up have one per empire.
inline constexpr std::array<Array, 4> kColonyArrays{{{0xB4, 2, 10, 15}, {0xC8, 2, 10, 15}, {0x104, 1}, {0x10C, 1}}};

// Masks with one bit per empire: the bits 0 to 7 in the old byte, the others in a byte of the extension.
inline constexpr std::array<int, 14> kStarMasks{0x2A, 0x33, 0x34, 0x35, 0x36, 0x38, 0x39,
                                                0x3B, 0x3C, 0x3D, 0x3E, 0x3F, 0x40, 0x41};
inline constexpr std::array<int, 2> kPlayerMasks{0x58C, 0xE60};
// The star's array of masks (entry e: the empires whose ships lock those of e in).
inline constexpr int kStarMaskArray = 0x2B;

constexpr int extra_bytes(std::span<const Array> arrays, std::size_t masks) {
    int n = static_cast<int>(masks);
    for (const Array& a : arrays) {
        n += (a.entries - a.kept) * a.size;
    }
    return n;
}
inline constexpr int kOldStar = 0x71, kOldPlayer = 0xEA9, kOldColony = 0x169;
// High bytes of the eight old masks, then the five new masks of two bytes each.
inline constexpr int kMaskArrayBytes = kOld + (kSlots - kOld) * 2;
inline constexpr int kStarMaskArrayAt = kOldStar + extra_bytes(kStarArrays, kStarMasks.size());
inline constexpr int kStar = kStarMaskArrayAt + kMaskArrayBytes;
inline constexpr int kPlayer = kOldPlayer + extra_bytes(kPlayerArrays, kPlayerMasks.size());
inline constexpr int kColony = kOldColony + extra_bytes(kColonyArrays, 0);

constexpr bool is_record(std::size_t size) noexcept {
    return size == static_cast<std::size_t>(kStar) || size == static_cast<std::size_t>(kPlayer) ||
           size == static_cast<std::size_t>(kColony);
}

// Where entry `e` (8 or more) of the array at `offset` lies in a wide record of `record` bytes, and the byte with the
// bits 8 to 12 of a mask. An entry or a field the lists do not know is written to the log; the result then lies
// outside every table.
inline constexpr int kNowhere = 0x20000000;
[[nodiscard]] int entry_offset(int record, int offset, int size, int e) noexcept;
[[nodiscard]] int mask_offset(int record, int offset) noexcept;
}  // namespace wide

// ---- a record kept as bytes (the save's records); bytes outside the record read as 0 ----
template <class Raw>
[[nodiscard]] std::uint8_t empire_u8(const Raw& raw, std::size_t array, std::size_t e) noexcept {
    std::size_t at = array + e;
    if (e >= static_cast<std::size_t>(wide::kOld) && wide::is_record(raw.size())) {
        at = static_cast<std::size_t>(
            wide::entry_offset(static_cast<int>(raw.size()), static_cast<int>(array), 1, static_cast<int>(e)));
    }
    return at < raw.size() ? raw[at] : std::uint8_t{0};
}
template <class Raw>
[[nodiscard]] std::uint16_t empire_u16(const Raw& raw, std::size_t array, std::size_t e) noexcept {
    std::size_t at = array + 2 * e;
    if (e >= static_cast<std::size_t>(wide::kOld) && wide::is_record(raw.size())) {
        at = static_cast<std::size_t>(
            wide::entry_offset(static_cast<int>(raw.size()), static_cast<int>(array), 2, static_cast<int>(e)));
    }
    return at + 1 < raw.size() ? static_cast<std::uint16_t>(raw[at] | (raw[at + 1] << 8)) : std::uint16_t{0};
}
template <class Raw>
void set_empire_u8(Raw& raw, std::size_t array, std::size_t e, std::uint8_t value) noexcept {
    std::size_t at = array + e;
    if (e >= static_cast<std::size_t>(wide::kOld) && wide::is_record(raw.size())) {
        at = static_cast<std::size_t>(
            wide::entry_offset(static_cast<int>(raw.size()), static_cast<int>(array), 1, static_cast<int>(e)));
    }
    if (at < raw.size()) {
        raw[at] = value;
    }
}
template <class Raw>
[[nodiscard]] int empire_mask(const Raw& raw, std::size_t offset) noexcept {
    const int low = offset < raw.size() ? raw[offset] : 0;
    if (!wide::is_record(raw.size())) {
        return low;
    }
    const auto at = static_cast<std::size_t>(wide::mask_offset(static_cast<int>(raw.size()), static_cast<int>(offset)));
    return at < raw.size() ? low | (raw[at] << 8) : low;
}
template <class Raw>
void set_empire_mask(Raw& raw, std::size_t offset, int bits) noexcept {
    if (offset < raw.size()) {
        raw[offset] = static_cast<std::uint8_t>(bits);
    }
    if (wide::is_record(raw.size())) {
        const auto at =
            static_cast<std::size_t>(wide::mask_offset(static_cast<int>(raw.size()), static_cast<int>(offset)));
        if (at < raw.size()) {
            raw[at] = static_cast<std::uint8_t>(bits >> 8);
        }
    }
}
// Whether the bit of `e` is set in the mask at `offset`.
template <class Raw>
[[nodiscard]] bool empire_mask_has(const Raw& raw, std::size_t offset, std::size_t e) noexcept {
    return e < 32 && ((static_cast<unsigned>(empire_mask(raw, offset)) >> e) & 1U) != 0;
}

}  // namespace openmoo2::sim
