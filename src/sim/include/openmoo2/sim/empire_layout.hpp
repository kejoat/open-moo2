// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The number of empires of a game and every code that depends on it (docs/design/more-empires.md, #434): owner codes
// of ships and battle sides, the kinds of people, the bit of an empire in a mask. Layout 1 is the original's: eight
// empires, 8 = the invaders, 9 = the guardian, 10..14 = the monsters. Layout 2 is that of
// the Remake's games for 9 to 13 empires. scripts/ci/check_empire_codes.py keeps raw numbers out of src/sim, src/save,
// src/app.
#include <array>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <optional>
#include <source_location>

#include "openmoo2/sim/record_table.hpp"

namespace openmoo2::sim {

// Owners that are no empire, in the order of their codes. The monsters are numbered as the original does.
enum class SpecialOwner : std::uint8_t { invaders, guardian, monster_1, monster_2, monster_3, monster_4, monster_5 };
inline constexpr int kMonsterKinds = 5;
inline constexpr int kSpecialOwners = 7;

// Reports an empire number outside 0..slots-1 to the log, with the place in the code (the first 50 of a run).
void empire_range_error(int empire, int slots, const std::source_location& where) noexcept;

// The codes of one game. Get it with `layout_of(players)`; the tests take the constants below.
struct EmpireLayout {
    int slots = 8;              // empires 0..slots-1; also the first code after them in a people word
    int special_base = 8;       // owner code of the invaders; the other special owners follow
    int promise_base = 8;       // star +0x67: from here on "handed over to empire v - promise_base"
    std::uint32_t home = 0x70;  // the bits of a people word with the home empire
    int find_step = 10;         // star +0x28: how far the marks of two kinds of finds lie apart

    // ---- owners of ships, sides of battles ----
    [[nodiscard]] constexpr bool empire(int owner) const noexcept { return owner >= 0 && owner < slots; }
    // Invaders, guardian, monsters and whatever lies above; "not special" includes -1 (nobody).
    [[nodiscard]] constexpr bool special(int owner) const noexcept { return owner >= special_base; }
    [[nodiscard]] constexpr int code(SpecialOwner who) const noexcept { return special_base + static_cast<int>(who); }
    [[nodiscard]] constexpr bool is(SpecialOwner who, int owner) const noexcept { return owner == code(who); }
    // The guardian and the monsters / the monsters, with whatever lies above.
    [[nodiscard]] constexpr bool from_guardian(int owner) const noexcept {
        return owner >= code(SpecialOwner::guardian);
    }
    [[nodiscard]] constexpr bool from_monsters(int owner) const noexcept {
        return owner >= code(SpecialOwner::monster_1);
    }
    [[nodiscard]] constexpr bool monster(int owner) const noexcept {
        return from_monsters(owner) && owner <= code(SpecialOwner::monster_5);
    }
    // Only for a code with `special(owner)`; codes above the last monster give values outside the names.
    [[nodiscard]] constexpr SpecialOwner special_kind(int owner) const noexcept {
        return static_cast<SpecialOwner>(owner - special_base);
    }
    // The same as a number, 0 = the invaders: the bit of a side in a mask of the sides that are no empires. The
    // number of a monster kind (0..4) needs `monster(owner)`.
    [[nodiscard]] constexpr int special_index(int owner) const noexcept { return owner - special_base; }
    [[nodiscard]] constexpr int monster_kind(int owner) const noexcept { return owner - code(SpecialOwner::monster_1); }

    // ---- all sides in one row: the empires, then the others ----
    // The bit of a side in a mask of all sides and its place in a table per side; -1 for a number that is no side. With
    // 8 empires this is the owner code itself.
    [[nodiscard]] constexpr int sides() const noexcept { return slots + kSpecialOwners; }
    [[nodiscard]] constexpr int side_index(int owner) const noexcept {
        const int n = empire(owner) ? owner : special(owner) ? slots + special_index(owner) : -1;
        return n < sides() ? n : -1;
    }
    [[nodiscard]] constexpr int side_at(int index) const noexcept {
        return index < slots ? index : special_base + index - slots;
    }
    [[nodiscard]] constexpr std::uint32_t side_bit(int owner) const noexcept {
        const int n = side_index(owner);
        return n < 0 ? 0U : 1U << n;
    }
    // Whether a mask of all sides has the bit of an empire / of another side.
    [[nodiscard]] constexpr bool any_empire(std::uint32_t mask) const noexcept {
        return (mask & ((1U << slots) - 1U)) != 0;
    }
    [[nodiscard]] constexpr bool any_special(std::uint32_t mask) const noexcept { return (mask >> slots) != 0; }

    // The place of a side in a table per side, also for a code that is no side: with 8 empires this is the owner code
    // itself, so what the original reads behind such a table stays the same.
    [[nodiscard]] constexpr int side_place(int owner) const noexcept {
        return special(owner) ? slots + special_index(owner) : owner;
    }
    // Some tables take only the low bits of the place: four in the original, five with 13 empires.
    [[nodiscard]] constexpr int side_slots() const noexcept { return sides() <= 16 ? 16 : 32; }
    [[nodiscard]] constexpr int side_slot(int owner) const noexcept { return side_place(owner) & (side_slots() - 1); }

    // ---- people words: bits 0..3 the kind, then the home empire ----
    [[nodiscard]] constexpr int android() const noexcept { return slots; }
    [[nodiscard]] constexpr int native() const noexcept { return slots + 1; }
    [[nodiscard]] constexpr int people_kinds() const noexcept { return slots + 2; }
    // A person of an empire's race; `kind` is a kind of a people word or an empire's number (-1 passes as well).
    [[nodiscard]] constexpr bool people_of_empire(int kind) const noexcept { return kind < slots; }
    [[nodiscard]] static constexpr int kind_of(std::uint32_t word) noexcept { return static_cast<int>(word & 0xFU); }
    [[nodiscard]] constexpr int home_of(std::uint32_t word) const noexcept {
        const std::uint32_t low = (word >> 4) & 7U;
        return static_cast<int>(home == 0x70 ? low : low | ((word >> 8) & 8U));
    }
    // The home bits of an empire. A number outside the empires is reported and keeps its low bits, as in the original.
    [[nodiscard]] std::uint32_t home_bits(
        int owner, const std::source_location& where = std::source_location::current()) const noexcept {
        if (!empire(owner)) [[unlikely]] {
            empire_range_error(owner, slots, where);
        }
        const auto n = static_cast<std::uint32_t>(owner);
        return ((n << 4) & 0x70U) | (home == 0x70 ? 0U : (n & 8U) << 8);
    }

    // ---- masks with one bit per empire ----
    // The bit of an empire; a number outside the empires is reported and has no bit.
    [[nodiscard]] int bit(int owner,
                          const std::source_location& where = std::source_location::current()) const noexcept {
        if (!empire(owner)) [[unlikely]] {
            empire_range_error(owner, slots, where);
            return 0;
        }
        return 1 << owner;
    }
    // The mask with the bits of all empires.
    [[nodiscard]] constexpr unsigned all_empires() const noexcept { return (1U << slots) - 1U; }

    // ---- star +0x67: the empire a star is promised to, or was handed over to ----
    [[nodiscard]] constexpr int handed_over(int owner) const noexcept { return owner + promise_base; }
    [[nodiscard]] constexpr bool is_handed_over(int mark) const noexcept { return mark >= promise_base; }

    // ---- star +0x28 from kFirstFind on: what an empire found there and has not read yet ----
    static constexpr int kFirstFind = 50;
    // `mark` is the rule table's mark of the kind of find for empire 0 (50, 60 ... with 8 empires).
    [[nodiscard]] constexpr int find_mark(int mark, int owner) const noexcept {
        return mark + (mark - kFirstFind) / 10 * (find_step - 10) + owner;
    }
    [[nodiscard]] static constexpr bool is_find(int special) noexcept { return special >= kFirstFind; }
    // Only for a special with `is_find`: the empire, and the kind (0 = the first of the rule table).
    [[nodiscard]] constexpr int finder(int special) const noexcept { return (special - kFirstFind) % find_step; }
    [[nodiscard]] constexpr int find_kind(int special) const noexcept { return (special - kFirstFind) / find_step; }
};

inline constexpr EmpireLayout kLayout8{};
inline constexpr EmpireLayout kLayout13{
    .slots = 13, .special_base = 24, .promise_base = 16, .home = 0x870, .find_step = 15};
inline constexpr int kMostSides = kLayout13.sides();  // places in an array per side
inline constexpr int kMostSideSlots = kLayout13.side_slots();
inline constexpr int kMostEmpires = kLayout13.slots;  // places in an array per empire

// What the program keeps per empire while it runs has room for the most empires; the loops over it go to the game's
// own number (`slots`, or the number of players).
using EmpireMask = std::uint16_t;  // one bit per empire
static_assert(kMostEmpires <= 16);
template <class T>
using PerEmpire = std::array<T, static_cast<std::size_t>(kMostEmpires)>;
template <class T>
[[nodiscard]] constexpr PerEmpire<T> for_each_empire(T value) {
    PerEmpire<T> out{};
    out.fill(value);
    return out;
}
// The weapon of each empire's fighters, then the invaders' (EmpireLayout::side_place).
using FighterWeapons = std::array<std::int32_t, static_cast<std::size_t>(kMostEmpires) + 1>;

// The colour number of an empire (player +0x26): 0..7 the colours of the player's data, 8..12 the five of the Remake
// for games with 9 to 13 empires (#616). A larger one is reported and wraps.
inline constexpr int kDataColours = 8;
inline constexpr int kEmpireColours = kMostEmpires;
[[nodiscard]] inline std::uint8_t empire_colour(
    int value, const std::source_location& where = std::source_location::current()) noexcept {
    if (value < 0 || value >= kEmpireColours) [[unlikely]] {
        empire_range_error(value, kEmpireColours, where);
    }
    return static_cast<std::uint8_t>(value >= 0 && value < kEmpireColours ? value : value & (kDataColours - 1));
}

// A picture number means an empire's colour or something else: 8 to 14 are the invaders, the guardian and the monsters,
// or a star of nobody and a black hole. The colours 8 to 12 therefore have the picture numbers 16 to 20.
inline constexpr int kFirstNewPicture = 16;
inline constexpr int kPictureNumbers = kFirstNewPicture + kEmpireColours - kDataColours;
[[nodiscard]] constexpr std::uint8_t colour_picture(int colour) noexcept {
    return static_cast<std::uint8_t>(colour < kDataColours ? colour : colour - kDataColours + kFirstNewPicture);
}
// The empire colour a picture number stands for; none for everything else.
[[nodiscard]] constexpr std::optional<std::uint8_t> picture_colour(int picture) noexcept {
    if (picture >= 0 && picture < kDataColours) {
        return static_cast<std::uint8_t>(picture);
    }
    if (picture >= kFirstNewPicture && picture < kPictureNumbers) {
        return static_cast<std::uint8_t>(picture - kFirstNewPicture + kDataColours);
    }
    return std::nullopt;
}

// The layout of a game: its player table has a record per slot, so nothing has to be stored or passed on.
[[nodiscard]] constexpr const EmpireLayout& layout_for_slots(std::size_t slots) noexcept {
    return slots > static_cast<std::size_t>(kLayout8.slots) ? kLayout13 : kLayout8;
}
[[nodiscard]] inline const EmpireLayout& layout_of(const RecordTable& players) noexcept {
    return players.count() > kLayout8.slots ? kLayout13 : kLayout8;
}

// Entry `empire` of an array with one entry per empire. A number outside the array is reported and gets an empty
// entry of its own, so nothing outside the array is ever read or written.
template <class Array>
[[nodiscard]] auto& empire_entry(Array& array, int empire,
                                 const std::source_location& where = std::source_location::current()) noexcept {
    using Entry = typename Array::value_type;
    if (empire < 0 || static_cast<std::size_t>(empire) >= std::size(array)) [[unlikely]] {
        empire_range_error(empire, static_cast<int>(std::size(array)), where);
        static thread_local Entry none{};
        none = Entry{};
        return static_cast<decltype(array[0])>(none);
    }
    return array[static_cast<std::size_t>(empire)];
}

}  // namespace openmoo2::sim
