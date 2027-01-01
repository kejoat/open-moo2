// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Offsets and helpers shared by the ship design sources (not part of the public interface). Own names; layouts in
// docs/re/ship-design.md and docs/re/formats/save.md.
#include <array>
#include <cstdint>

#include "economy_internal.hpp"
#include "openmoo2/sim/combat_rules.hpp"
#include "openmoo2/sim/design_rules.hpp"
#include "openmoo2/sim/design_spec.hpp"
#include "openmoo2/sim/record_table.hpp"
#include "openmoo2/sim/ship_design.hpp"
#include "openmoo2/sim/ship_design_screen_view.hpp"

namespace openmoo2::sim::dsg {

using econ::s16;
using econ::s8;

// Player record.
inline constexpr int kPlControl = 0x28, kPlEmpireFlag = 0x24, kPlFieldState = 0xC4, kPlTechState = 0x117,
                     kPlRepeat = 0x21C, kPlHullSpaceTech = 0x170, kPlGovernment = 0x89F, kPlOfficerFtl = 0x8BC,
                     kPlTheme = 0x205, kPlTheme2 = 0x206, kPlAcc1 = 0x8A5, kPlAcc2 = 0x8A6, kPlSpecialBlock = 0x8BB,
                     kPlShieldSpecialTech = 0x168;
// Design record (and the start of a ship record).
inline constexpr int kDHull = 0x10, kDShield = 0x12, kDDrive = 0x13, kDFtl = 0x14, kDComputer = 0x15, kDArmour = 0x16,
                     kDSpecials = 0x17, kDWeapons = 0x1C, kDPicture = 0x5C, kDOwner = 0x5D, kDCost = 0x5E,
                     kDSpeed = 0x60, kDStardate = 0x61;
// Ship record.
inline constexpr int kShOwner = 0x63, kShMode = 0x64;
// Template.
inline constexpr int kTShield = 0x11, kTShieldCost = 0x13, kTShieldSpace = 0x15, kTDrive = 0x1B, kTParsecs = 0x1D,
                     kTDriveCost = 0x1F, kTDriveSpace = 0x21, kTSpeed = 0x25, kTArmourSpace = 0x29, kTComputer = 0x2B,
                     kTComputerCost = 0x2D, kTFuel = 0x2F, kTArmour = 0x31, kTArmourCost = 0x33, kTWId = 0x35,
                     kTWCount = 0x45, kTWArc = 0x55, kTWMods = 0x5D, kTWCost = 0x6D, kTWSpace = 0x8D, kTWAmmo = 0xAD,
                     kTSId = 0xB5, kTSCost = 0xC5, kTSSpace = 0xD5, kTHull = 0xE5, kTPicture = 0xE7, kTHullSpace = 0xE9,
                     kTSpaceUsed = 0xED, kTCost = 0xF1, kTNWeapons = 0xF6, kTNSpecials = 0xF8;
inline constexpr int kSlots = 8;

// 32-bit signed value, and the template's (row 0) signed reads and writes.
[[nodiscard]] constexpr std::int64_t s32(std::int64_t v) noexcept {
    return static_cast<std::int32_t>(static_cast<std::uint32_t>(static_cast<std::uint64_t>(v)));
}
[[nodiscard]] inline int g16(const RecordTable& t, int o) noexcept {
    return t.i16(0, o);
}
[[nodiscard]] inline std::int64_t g32(const RecordTable& t, int o) noexcept {
    return static_cast<std::int32_t>(t.u32(0, o));
}
inline void p16(RecordTable& t, int o, std::int64_t v) noexcept {
    t.w16(0, o, v);
}
inline void p32(RecordTable& t, int o, std::int64_t v) noexcept {
    t.w32(0, o, v);
}

// Special systems that work with a shield only: the design routine and the filling of a ship leave them out without
// one.
inline constexpr std::array<int, 3> kShieldOnly{13, 20, 30};
// Weapon kinds of design.weapon.
inline constexpr int kKindBeam = 0, kKindMissile = 1, kKindTorpedo = 2, kKindBomb = 3;
inline constexpr int kArcForward = 1, kArcAllRound = 0x10;
inline constexpr int kWeaponOncePerDesign = 0x27;  // the weapon box offers it for one slot only

// The screen's numbers of a template (ship_design_screen.cpp).
[[nodiscard]] ShipDesignView view_of_template(const DesignRules& design, const CombatRules& combat, ShipDesign& sd,
                                              const RecordTable& players, int p, int slot, const RecordTable& t);
// The player's decisions in a template.
[[nodiscard]] DesignSpec spec_of_template(const RecordTable& t);
// The 99 bytes of a campaign's warship for the empire; `state` is a copy (its scratch slot is written).
[[nodiscard]] std::array<std::uint8_t, kDesignRecord> campaign_design_record(const DesignRules& rules,
                                                                             DesignState state, int player,
                                                                             const CampaignDesign& design);
// The modifications the weapon box offers for a weapon (design_editor.cpp): a bit mask.
[[nodiscard]] int offered_mods(const DesignRules& rules, const ShipDesign& sd, const RecordTable& players, int p,
                               int weapon);
// A system in another slot of the template that rules `special` out, 0 = none.
[[nodiscard]] int excluding_special(const DesignRules& rules, const RecordTable& t, int slot, int special);

}  // namespace openmoo2::sim::dsg
