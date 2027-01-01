// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What a player decides in a ship design (issue #246): the payload of the orders that store a design. Drive, armour,
// fuel and speed are not in it, they follow from the empire's technologies. Numbers are rows of the design tables.
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "openmoo2/core/expected.hpp"

namespace openmoo2::sim {

inline constexpr int kDesignPartSlots = 8;  // weapon slots and special system slots of a design
inline constexpr int kDesignNameMax = 15;   // characters of a design name

// One weapon slot of a design; all zero = empty.
struct DesignWeaponSpec {
    std::uint8_t weapon = 0;  // weapon id, 0 = the slot is empty
    std::uint8_t count = 0;
    std::uint8_t arc = 0;
    std::uint16_t mods = 0;
    std::uint8_t ammo = 0;
    friend bool operator==(const DesignWeaponSpec&, const DesignWeaponSpec&) = default;
};

// A design as a record holds it: the 99 bytes of a design slot, and the first ones of a ship.
using DesignRecordBytes = std::array<std::uint8_t, 99>;

// The player's decisions of a design.
struct DesignSpec {
    std::string name{};
    std::uint8_t hull = 0;
    std::uint8_t picture = 0;
    std::uint8_t shield = 0;
    std::uint8_t computer = 0;
    std::array<DesignWeaponSpec, kDesignPartSlots> weapons{};
    std::array<std::uint8_t, kDesignPartSlots> specials{};  // special system ids, 0 = empty
    friend bool operator==(const DesignSpec&, const DesignSpec&) = default;
};

// A ship an author of a campaign made (docs/design/campaign.md section 5, #621): a design with drive and armour. -1 =
// the best the empire knows. It is a present: nothing asks whether the empire knows the parts or whether the hull has
// room for them. The first kinds are the ship records' (kind byte): a warship, or one of the three ships the game
// designs itself, for which only the name counts. The last two are ships of a raid (#2928), designed by the game as
// well: of the invaders with the size `hull` 0..4, or the monster `monster` 0..4.
struct CampaignDesign {
    enum class Kind : std::uint8_t {
        warship = 0,
        colony_ship = 1,
        transport = 2,
        outpost_ship = 4,
        invader = 16,
        beast = 17
    };
    [[nodiscard]] bool raids() const noexcept { return kind == Kind::invader || kind == Kind::beast; }
    Kind kind = Kind::warship;
    std::string name{};  // in the game's characters; empty = the game's own name of the class
    int hull = 0;        // 0..5
    int picture = 0;     // 0..7 of the hull class
    int monster = 0;     // 0..4, Kind::beast
    int drive = -1;
    int armour = -1;
    int shield = -1;
    int computer = -1;
    std::array<DesignWeaponSpec, kDesignPartSlots> weapons{};
    std::array<std::uint8_t, kDesignPartSlots> specials{};
};

// The spec as one word of a command line (docs/design/commands.md "design") and back; the error names the bad part.
// A name as one word: every byte that is neither a letter nor a digit becomes %XX.
[[nodiscard]] std::string name_to_text(std::string_view name);
[[nodiscard]] std::optional<std::string> name_from_text(std::string_view text);
[[nodiscard]] std::string design_to_text(const DesignSpec& spec);
[[nodiscard]] Expected<DesignSpec, std::string> design_from_text(std::string_view text);

}  // namespace openmoo2::sim
