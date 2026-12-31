// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A finished ship design as an order (issue #246): its text form, the checks and the way into the player record.
#include <algorithm>
#include <charconv>
#include <format>
#include <vector>

#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/battle_film.hpp"
#include "openmoo2/sim/campaign_fleet.hpp"
#include "openmoo2/sim/campaign_marks.hpp"
#include "openmoo2/sim/design_editor.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/invaders.hpp"
#include "openmoo2/sim/turn.hpp"
#include "ship_design_internal.hpp"

namespace openmoo2::sim {
using namespace dsg;

namespace {

// Parsing helpers of the text form.
std::vector<std::string_view> split(std::string_view text, char mark) {
    std::vector<std::string_view> out;
    for (;;) {
        const std::size_t at = text.find(mark);
        out.push_back(text.substr(0, at));
        if (at == std::string_view::npos) {
            return out;
        }
        text.remove_prefix(at + 1);
    }
}

bool read_number(std::string_view text, int max, int& out, int base = 10) {
    const auto [end, ec] = std::from_chars(text.data(), text.data() + text.size(), out, base);
    return ec == std::errc{} && end == text.data() + text.size() && out >= 0 && out <= max;
}

bool plain_char(char c) {
    return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}

std::uint8_t byte(int v) {
    return static_cast<std::uint8_t>(v & 0xFF);
}

// Whether BUILD takes a name. Blanks at its ends are no fault: they are dropped when the design is stored, as the
// original does it, and one name of the player's ship name list ends in one.
bool name_ok(const std::string& name) {
    return name.find_first_not_of(' ') != std::string::npos &&
           name.size() <= static_cast<std::size_t>(kDesignNameMax) && std::ranges::all_of(name, [](char c) {
               const auto u = static_cast<unsigned char>(c);
               return u >= 0x20 && u != 0x7F;
           });
}

// The template of `spec` in slot `slot`: the slot's own one with the player's decisions written over it.
RecordTable template_of(ShipDesign& sd, int player, int slot, const DesignSpec& spec) {
    RecordTable t = sd.initial_template(player, slot);
    for (int i = 0; i < kDHull; ++i) {
        const auto k = static_cast<std::size_t>(i);
        t.w8(0, i, k < spec.name.size() && i < kDesignNameMax ? static_cast<unsigned char>(spec.name[k]) : 0);
    }
    p16(t, kTHull, spec.hull);
    p16(t, kTPicture, spec.picture);
    p16(t, kTShield, spec.shield);
    p16(t, kTComputer, spec.computer);
    for (int j = 0; j < kSlots; ++j) {
        const DesignWeaponSpec& w = spec.weapons[static_cast<std::size_t>(j)];
        p16(t, kTWId + 2 * j, w.weapon);
        p16(t, kTWCount + 2 * j, w.count);
        t.w8(0, kTWArc + j, w.arc);
        p16(t, kTWMods + 2 * j, w.mods);
        t.w8(0, kTWAmmo + j, w.ammo);
        p16(t, kTSId + 2 * j, spec.specials[static_cast<std::size_t>(j)]);
    }
    sd.update_calculated(player, t);
    return t;
}

// Arcs and ammunition the weapon box can give a weapon of this kind.
bool arc_and_ammo_ok(const DesignWeaponSpec& w, int kind) {
    constexpr int kArcs = 0x1F;  // the five arcs of the box, exactly one
    const bool arc =
        kind == kKindBeam ? (w.arc & ~kArcs) == 0 && w.arc != 0 && (w.arc & (w.arc - 1)) == 0 : w.arc == kArcAllRound;
    const bool ammo =
        kind == kKindMissile ? std::ranges::find(kDesignRacks, w.ammo) != kDesignRacks.end() : w.ammo == 0;
    return arc && ammo;
}

}  // namespace

// hull:picture:shield:computer/weapon,count,arc,mods,ammo;.../special,.../name
// Empty slots at the end are left out; a name byte that is neither a letter nor a digit is written as %XX.
std::string name_to_text(std::string_view name) {
    std::string out;
    for (const char c : name) {
        out += plain_char(c) ? std::string(1, c) : std::format("%{:02X}", static_cast<unsigned char>(c));
    }
    return out;
}

// The reverse of name_to_text; nothing on a broken %XX.
std::optional<std::string> name_from_text(std::string_view text) {
    std::string out;
    for (std::size_t i = 0; i < text.size(); ++i) {
        int c = static_cast<unsigned char>(text[i]);
        if (c == '%') {
            if (i + 2 >= text.size() || !read_number(text.substr(i + 1, 2), 255, c, 16)) {
                return std::nullopt;
            }
            i += 2;
        }
        out.push_back(static_cast<char>(c));
    }
    return out;
}

// A spec as order text and back (form above name_to_text). The text holds the design name: never log it.
std::string design_to_text(const DesignSpec& spec) {
    std::string out = std::format("{}:{}:{}:{}/", spec.hull, spec.picture, spec.shield, spec.computer);
    std::size_t n = spec.weapons.size();
    while (n > 0 && spec.weapons[n - 1] == DesignWeaponSpec{}) {
        --n;
    }
    for (std::size_t i = 0; i < n; ++i) {
        const DesignWeaponSpec& w = spec.weapons[i];
        out += std::format("{}{},{},{},{},{}", i == 0 ? "" : ";", w.weapon, w.count, w.arc, w.mods, w.ammo);
    }
    out += '/';
    n = spec.specials.size();
    while (n > 0 && spec.specials[n - 1] == 0) {
        --n;
    }
    for (std::size_t i = 0; i < n; ++i) {
        out += std::format("{}{}", i == 0 ? "" : ",", spec.specials[i]);
    }
    out += '/';
    return out + name_to_text(spec.name);
}

Expected<DesignSpec, std::string> design_from_text(std::string_view text) {
    const auto bad = [&](std::string_view what) {
        return Unexpected<std::string>{std::format("design \"{}\": {}", text, what)};
    };
    const auto parts = split(text, '/');
    if (parts.size() != 4) {
        return bad("expected four parts separated by \"/\"");
    }
    DesignSpec s;
    const auto head = split(parts[0], ':');
    std::array<int, 4> h{};
    if (head.size() != h.size()) {
        return bad("expected hull:picture:shield:computer");
    }
    for (std::size_t i = 0; i < h.size(); ++i) {
        if (!read_number(head[i], 255, h[i])) {
            return bad("hull, picture, shield and computer are numbers in 0..255");
        }
    }
    s.hull = byte(h[0]);
    s.picture = byte(h[1]);
    s.shield = byte(h[2]);
    s.computer = byte(h[3]);
    if (!parts[1].empty()) {
        const auto list = split(parts[1], ';');
        if (list.size() > s.weapons.size()) {
            return bad("more than 8 weapons");
        }
        for (std::size_t i = 0; i < list.size(); ++i) {
            const auto f = split(list[i], ',');
            std::array<int, 5> v{};
            if (f.size() != v.size()) {
                return bad("a weapon is weapon,count,arc,mods,ammo");
            }
            for (std::size_t k = 0; k < v.size(); ++k) {
                if (!read_number(f[k], k == 3 ? 0xFFFF : 255, v[k])) {
                    return bad("a weapon value is not a number in its range");
                }
            }
            s.weapons[i] = {.weapon = byte(v[0]),
                            .count = byte(v[1]),
                            .arc = byte(v[2]),
                            .mods = static_cast<std::uint16_t>(v[3]),
                            .ammo = byte(v[4])};
        }
    }
    if (!parts[2].empty()) {
        const auto list = split(parts[2], ',');
        if (list.size() > s.specials.size()) {
            return bad("more than 8 special systems");
        }
        for (std::size_t i = 0; i < list.size(); ++i) {
            int v = 0;
            if (!read_number(list[i], 255, v)) {
                return bad("a special system is a number in 0..255");
            }
            s.specials[i] = byte(v);
        }
    }
    auto name = name_from_text(parts[3]);
    if (!name) {
        return bad("a % in the name needs two hexadecimal digits");
    }
    s.name = std::move(*name);
    return s;
}

namespace {
// The two largest hulls need a technology (design_fill.cpp).
constexpr int kTitan = 0xBA, kDoomStar = 0x37;
// Of one weapon in a place: a rule table can give the computer's designs more than BUILD allows.
constexpr int kMostInStack = 127;
}  // namespace

// Take the parts, never a price, speed, damage byte or destination from the old galaxy.
static FleetShip read_parts(const RecordTable& records, int row, int slot) {
    constexpr int kDesigns = 0x326, kCrew = 0x71, kExperience = 0x72;
    FleetShip ship;
    ship.source = slot;
    const int base = slot < 0 ? 0 : kDesigns + kDesignRecord * slot;
    const auto part = [&](int offset) { return static_cast<std::uint8_t>(records.u8(row, base + offset)); };
    auto& d = ship.design;
    for (int i = 0; i < kDesignNameMax && part(i); ++i) {
        d.name.push_back(static_cast<char>(part(i)));
    }
    ship.kind = part(0x11);
    ship.drive = part(kDDrive);
    ship.armour = part(kDArmour);
    if (slot < 0) {
        ship.level = part(kCrew);
        ship.experience = records.u16(row, kExperience);
        ship.captured = part(kDOwner) != part(kShOwner);
        ship.refitting = part(kShMode) == 4;
    }
    if (!ship.kind) {
        d.hull = part(kDHull);
        d.shield = part(kDShield);
        d.computer = part(kDComputer);
        d.picture = part(kDPicture);
        std::size_t next = 0;
        for (int id = 0; id < 40; ++id) {
            if ((part(kDSpecials + id / 8) >> (id % 8) & 1) != 0) {
                if (id == 0) {
                    ship.kind = -1;
                    break;
                }
                if (slot < 0 && next == d.specials.size()) {
                    ship.extra |= std::uint64_t{1} << id;
                    continue;
                }
                if (next == d.specials.size()) {
                    ship.kind = -1;
                    break;
                }
                d.specials[next++] = static_cast<std::uint8_t>(id);
            }
        }
        int at = kDWeapons;
        for (auto& w : d.weapons) {
            if (part(at + 1)) {
                ship.kind = -1;
            } else if (part(at)) {
                w = {.weapon = part(at),
                     .count = part(at + 2),
                     .arc = part(at + 4),
                     .mods = static_cast<std::uint16_t>(records.u16(row, base + at + 5)),
                     .ammo = part(at + 7)};
            }
            at += 8;
        }
    }
    return ship;
}

// The other way round: every part read_parts() knows of a warship into a record that BUILD has made. BUILD corrects
// what it would not offer (no shield beside a device that replaces it, the usual arc of a missile), but the ship flies
// so.
void write_parts(DesignRecordBytes& bytes, const FleetShip& ship) {
    const auto& d = ship.design;
    bytes[kDHull] = d.hull;
    bytes[kDShield] = d.shield;
    bytes[kDDrive] = byte(ship.drive);
    bytes[kDComputer] = d.computer;
    bytes[kDArmour] = byte(ship.armour);
    bytes[kDPicture] = d.picture;
    auto devices = ship.extra;
    for (const int id : d.specials) {
        devices |= id != 0 ? std::uint64_t{1} << id : std::uint64_t{0};
    }
    for (std::size_t i = 0; i < 5; ++i) {
        bytes[kDSpecials + i] = static_cast<std::uint8_t>(devices >> (8 * i));
    }
    for (std::size_t i = 0; i < d.weapons.size(); ++i) {
        const auto& w = d.weapons[i];
        const auto at = kDWeapons + 8 * i;
        bytes[at] = w.weapon;
        bytes[at + 1] = 0;
        bytes[at + 2] = bytes[at + 3] = w.count;
        bytes[at + 4] = w.arc;
        bytes[at + 5] = static_cast<std::uint8_t>(w.mods);
        bytes[at + 6] = static_cast<std::uint8_t>(w.mods >> 8);
        bytes[at + 7] = w.ammo;
    }
}

// These ships have pictures and weapon arcs that BUILD never offers.
std::optional<DesignRecordBytes> fixed_design(const FleetShip& ship, const DesignRules* rules) {
    const auto& d = ship.design;
    const auto matches = [&](DesignRecordBytes& bytes) {
        RecordTable record(kShipRecord, 1);
        for (int i = 0; i < kDesignRecord; ++i) {
            record.w8(0, i, bytes[static_cast<std::size_t>(i)]);
        }
        const auto expected = read_parts(record, 0, -1);
        if (expected.design == d && expected.drive == ship.drive && expected.armour == ship.armour && !ship.extra) {
            return true;
        }
        // Strategic combat updates automatic parts, adds devices and replaces up to four weapon groups.
        if (d.hull != expected.design.hull || d.computer >= kDesignComputers || d.shield >= kDesignShields ||
            ship.drive < 0 || ship.drive >= kDesignDrives || ship.armour < 0 || ship.armour >= kDesignArmours ||
            d.weapons.front().arc != kArcAllRound || d.weapons.front().ammo != 5) {
            return false;
        }
        auto devices = ship.extra;
        for (const int id : d.specials) {
            if (id >= kDesignSpecials - 1 || (id && (devices >> id & 1))) {
                return false;
            }
            if (id) {
                devices |= std::uint64_t{1} << id;
            }
        }
        for (std::size_t i = 0; i < 5; ++i) {
            const auto part = static_cast<std::uint8_t>(devices >> (8 * i));
            auto& original = bytes[kDSpecials + i];
            if ((original & part) != original) {
                return false;
            }
            original = part;
        }
        bool prefix = true;
        for (std::size_t i = 0; i < d.weapons.size(); ++i) {
            const auto& w = d.weapons[i];
            if (w == expected.design.weapons[i]) {
                prefix = false;
                continue;
            }
            if (!prefix || i >= 4 || !w.weapon || w.weapon > kWeaponOncePerDesign || !w.count ||
                w.count > kMostInStack || w.arc != kArcAllRound || w.mods || (w.ammo != 5 && w.ammo != 10)) {
                return false;
            }
            const auto at = kDWeapons + 8 * i;
            bytes[at] = w.weapon;
            bytes[at + 2] = bytes[at + 3] = w.count;
            bytes[at + 4] = w.arc;
            bytes[at + 5] = 0;
            bytes[at + 7] = w.ammo;
        }
        bytes[kDDrive] = byte(ship.drive);
        bytes[kDArmour] = byte(ship.armour);
        bytes[kDShield] = d.shield;
        bytes[kDComputer] = d.computer;
        if (rules) {
            const auto& drive = rules->drive[static_cast<std::size_t>(ship.drive)];
            bytes[kDFtl] = byte(drive[25]);
            bytes[kDSpeed] = byte(drive[13 + d.hull]);
        }
        return true;
    };
    if (d.picture == 44) {
        auto prize = prize_ship_design(d.name, rules);
        if (matches(prize)) {
            return prize;
        }
    } else if (ship.captured && d.picture == d.hull && d.hull < kInvaderDesigns &&
               std::ranges::find(d.specials, 7) != d.specials.end()) {
        for (int difficulty = 0; difficulty <= 4; ++difficulty) {
            for (const bool round : {false, true}) {
                // The builder's code is written behind this (campaign_orders.cpp), so the layout is no matter here.
                constexpr const EmpireLayout& kAny = kLayout8;  // not an empire
                auto raid = invader_design(kAny, d.hull, difficulty, d.name, rules, round);
                if (matches(raid)) {
                    return raid;
                }
            }
        }
    }
    return std::nullopt;
}

FleetShip fleet_record(const RecordTable& records, int row, int slot) {
    auto ship = read_parts(records, row, slot);
    if (ship.design.name.empty()) {
        ship.design.name = "?";
    }
    if (!fleet_numbers(ship)) {
        // An unknown kind can be named on the report, never installed.
        const std::string name = ship.design.name;
        ship = {.design = {.name = name}, .kind = -1, .source = slot};
        if (!fleet_numbers(ship)) {
            ship.design.name = "?";
        }
    }
    return ship;
}

// Check every field before any number from a run indexes a rule table.
bool fleet_numbers(const FleetShip& ship) {
    const auto& d = ship.design;
    if (!name_ok(d.name) || ship.drive < 0 || ship.drive >= kDesignDrives || ship.armour < 0 ||
        ship.armour >= kDesignArmours || ship.level < 0 || ship.level > kMostCrewLevel || ship.experience < 0 ||
        ship.experience > kMostCrewExperience || ship.officer < -1 || ship.officer >= kLeaderSlotCount) {
        return false;
    }
    if (ship.extra) {
        const auto last = std::ranges::max(d.specials);
        if (ship.kind || last >= kDesignSpecials - 1 || std::ranges::min(d.specials) == 0 ||
            ship.extra >> (kDesignSpecials - 1) || (ship.extra & ((std::uint64_t{2} << last) - 1))) {
            return false;
        }
    }
    if (ship.kind != 0) {
        // Only the name, drive and armour vary on the three support designs.
        return (ship.kind == -1 || ((ship.kind == 1 || ship.kind == 2 || ship.kind == 4) && ship.officer == -1)) &&
               d == DesignSpec{.name = d.name};
    }
    if (fixed_design(ship, nullptr)) {
        return true;
    }
    if (d.hull > kDesignLargestHull || d.computer >= kDesignComputers || d.shield >= kDesignShields ||
        (d.hull == kDesignLargestHull ? d.picture != kDesignLargestPicture : d.picture / 8 != d.hull)) {
        return false;
    }
    // As wide as an author may write a design (reader.cpp) and as the computer's designs come out of a rule table
    // (design_rules.cpp): BUILD would refuse many of them, but they fly, and what is refused here is lost.
    constexpr int kMostAmmo = 20;
    for (const auto& w : d.weapons) {
        if (w.weapon == 0) {
            if (w != DesignWeaponSpec{}) {
                return false;
            }
            continue;
        }
        if (w.weapon > kWeaponOncePerDesign || !w.count || w.count > kMostInStack || !w.arc || w.arc > kArcAllRound ||
            (w.arc & (w.arc - 1)) || w.mods > 0x7FFF || w.ammo > kMostAmmo) {
            return false;
        }
    }
    for (const int id : d.specials) {
        if (id >= kDesignSpecials - 1 || (id && std::ranges::count(d.specials, id) > 1)) {
            return false;
        }
    }
    return true;
}

// A ship that flies on one map flies on the next one. Only a part the author has locked there keeps it back, never a
// mix of parts that BUILD would not offer: the author, a computer empire or the guarded system may have made it so.
ShipPass ship_pass(const TurnState& game, const TurnRules& rules, int who, const FleetShip& ship) {
    if (who < 0 || who >= game.num_players || ship.kind < 0 || !fleet_numbers(ship)) {
        return ShipPass::unsupported;
    }
    const auto blocked = [&](int app) { return app > 0 && technology_locked(game.players, who, app); };
    const auto& r = rules.design;
    const auto& d = ship.design;
    // Technologies for the hull and the three automatic designs (design_fill.cpp, commands.cpp).
    constexpr int kColony = 0x29, kTransport = 0xBD, kOutpost = 0x6D;
    constexpr int kTanks = 11;
    if ((d.hull == 4 && blocked(kTitan)) || (d.hull == 5 && blocked(kDoomStar)) ||
        (ship.kind == 1 && blocked(kColony)) || (ship.kind == 2 && blocked(kTransport)) ||
        (ship.kind == 4 && blocked(kOutpost)) ||
        ((ship.kind == 1 || ship.kind == 4) && blocked(r.special[kTanks][0])) ||
        (ship.drive && blocked(r.drive[static_cast<std::size_t>(ship.drive)][0])) ||
        (ship.armour && blocked(r.armour[static_cast<std::size_t>(ship.armour)][0])) ||
        (d.shield && blocked(r.shield[d.shield][0])) || (d.computer && blocked(r.computer[d.computer][0]))) {
        return ShipPass::locked;
    }
    for (const auto& w : d.weapons) {
        if (!w.weapon) {
            continue;
        }
        const auto& row = r.weapon[w.weapon];
        constexpr int kMissileMod = 13, kMissileTech = 59;
        if (blocked(row[0]) || ((w.mods & (1 << kMissileMod)) && blocked(kMissileTech))) {
            return ShipPass::locked;
        }
    }
    for (int id = 1; id < kDesignSpecials - 1; ++id) {
        if ((ship.extra >> id & 1) && blocked(r.special[static_cast<std::size_t>(id)][0])) {
            return ShipPass::locked;
        }
    }
    const bool device = std::ranges::any_of(
        d.specials, [&](int id) { return id != 0 && blocked(r.special[static_cast<std::size_t>(id)][0]); });
    return device ? ShipPass::locked : ShipPass::ready;
}

// Blueprints must pass BUILD on the new map, without inheriting exceptions from a starting slot.
ShipPass install_design(TurnState& game, const TurnRules& rules, int who, const FleetShip& ship) {
    if (game.options.tactical_combat_off || ship.kind || ship.extra || ship.source < 0 ||
        ship.source >= kDesignScratchSlot || !fleet_numbers(ship)) {
        return ShipPass::unsupported;
    }
    auto plan = ship;
    plan.drive = plan.armour = 0;  // BUILD fits local parts
    if (const auto pass = ship_pass(game, rules, who, plan); pass != ShipPass::ready) {
        return pass;
    }
    if ((ship.design.hull == 4 && game.players.u8(who, kPlTechState + kTitan) != 3) ||
        (ship.design.hull == 5 && game.players.u8(who, kPlTechState + kDoomStar) != 3)) {
        return ShipPass::unknown;
    }
    DesignState ds;
    ds.players = game.players;
    ds.current = who;
    ds.num_players = game.num_players;
    ds.stardate = static_cast<int>(game.stardate);
    ds.tactical_off = game.options.tactical_combat_off;
    const int slot = 0x326 + ship.source * kDesignRecord;
    for (int k = 0; k < kDesignRecord; ++k) {
        ds.players.w8(who, slot + k, 0);
    }
    if (check_design(rules.design, ds, who, ship.source, ship.design)) {
        return ShipPass::unknown;
    }
    store_design(rules.design, ds, who, ship.source, ship.design);
    ds.players.w8(who, slot + kDOwner, who);
    for (int k = 0; k < kDesignRecord; ++k) {
        game.players.w8(who, slot + k, ds.players.u8(who, slot + k));
    }
    return ShipPass::ready;
}

// The player's decisions read out of a template.
DesignSpec dsg::spec_of_template(const RecordTable& t) {
    DesignSpec s;
    for (int i = 0; i < kDHull && t.u8(0, i) != 0; ++i) {
        s.name.push_back(static_cast<char>(t.u8(0, i)));
    }
    s.hull = byte(g16(t, kTHull));
    s.picture = byte(g16(t, kTPicture));
    s.shield = byte(g16(t, kTShield));
    s.computer = byte(g16(t, kTComputer));
    for (int j = 0; j < kSlots; ++j) {
        const auto i = static_cast<std::size_t>(j);
        if (g16(t, kTWId + 2 * j) > 0) {
            s.weapons[i] = {.weapon = byte(g16(t, kTWId + 2 * j)),
                            .count = byte(g16(t, kTWCount + 2 * j)),
                            .arc = byte(t.u8(0, kTWArc + j)),
                            .mods = static_cast<std::uint16_t>(t.u16(0, kTWMods + 2 * j)),
                            .ammo = byte(t.u8(0, kTWAmmo + j))};
        }
        s.specials[i] = byte(std::max(0, g16(t, kTSId + 2 * j)));
    }
    return s;
}

std::optional<std::string> check_design(const DesignRules& rules, DesignState state, int player, int slot,
                                        const DesignSpec& spec, int hull) {
    OPENMOO2_LOG_TRACE("sim", "empire {}: design check for slot {}, hull {}", player, slot, spec.hull);
    state.current = player;
    state.speed_flag = 1;
    ShipDesign sd(rules, state);
    const auto known = [&](int tech) { return state.players.u8(player, kPlTechState + tech) == 3; };
    const DesignSpec old = spec_of_template(sd.initial_template(player, slot));
    if (!name_ok(spec.name) && spec.name != old.name) {
        return std::format("the name must have 1 to {} printable characters, not only blanks", kDesignNameMax);
    }
    if (spec.hull > kDesignLargestHull || (hull >= 0 && spec.hull != hull)) {
        return std::format("hull class {} is not allowed here", spec.hull);
    }
    const bool own_picture = spec.hull == old.hull && spec.picture == old.picture;
    const int first = spec.hull == kDesignLargestHull ? kDesignLargestPicture : spec.hull * 8;
    const int last = spec.hull == kDesignLargestHull ? kDesignLargestPicture : first + 7;
    if (!own_picture && (spec.picture < first || spec.picture > last)) {
        return std::format("picture {} does not belong to hull class {}", spec.picture, spec.hull);
    }
    if (spec.shield != 0 &&
        (spec.shield >= kDesignShields || !known(rules.shield[static_cast<std::size_t>(spec.shield)][0]))) {
        return std::format("shield type {} is not known", spec.shield);
    }
    if (spec.computer != 0 &&
        (spec.computer >= kDesignComputers || !known(rules.computer[static_cast<std::size_t>(spec.computer)][0]))) {
        return std::format("computer type {} is not known", spec.computer);
    }
    // Weapons: a combination the slot already had stays allowed, and so do the modifications of its weapon with another
    // arc or rack, since the weapon box leaves them on without showing them; anything else must be offered by the box.
    int once = 0;
    for (std::size_t j = 0; j < spec.weapons.size(); ++j) {
        const DesignWeaponSpec& w = spec.weapons[j];
        if (w.weapon == 0) {
            if (w != DesignWeaponSpec{}) {
                return std::format("weapon slot {} is empty but has values", j + 1);
            }
            continue;
        }
        if (w.weapon > kWeaponOncePerDesign || w.count < 1 || w.count > kDesignWeaponCountMax) {
            return std::format("weapon slot {}: no weapon {} or {} of them", j + 1, w.weapon, w.count);
        }
        once += w.weapon == kWeaponOncePerDesign ? 1 : 0;
        const bool kept = std::ranges::any_of(old.weapons, [&](const DesignWeaponSpec& o) {
            return o.weapon == w.weapon && o.arc == w.arc && o.mods == w.mods && o.ammo == w.ammo;
        });
        if (kept) {
            continue;
        }
        const auto& row = rules.weapon[w.weapon];
        if (!known(row[0])) {
            return std::format("weapon slot {}: weapon {} is not known", j + 1, w.weapon);
        }
        if (!arc_and_ammo_ok(w, row[1])) {
            return std::format("weapon slot {}: arc {} or ammunition {} does not go with weapon {}", j + 1, w.arc,
                               w.ammo, w.weapon);
        }
        constexpr int kExclusivePair = 6;  // modifications 1 and 2
        int allowed = offered_mods(rules, sd, state.players, player, w.weapon);
        for (const DesignWeaponSpec& o : old.weapons) {
            allowed |= o.weapon == w.weapon ? o.mods : 0;
        }
        if ((w.mods & ~allowed) != 0 || (w.mods & kExclusivePair) == kExclusivePair) {
            return std::format("weapon slot {}: weapon {} cannot have the modifications {:#x}", j + 1, w.weapon,
                               w.mods);
        }
    }
    if (once > 1) {
        return std::format("weapon {} fits a design only once", kWeaponOncePerDesign);
    }
    // Special systems, and at the end whether the whole design fits the hull.
    const RecordTable t = template_of(sd, player, slot, spec);
    const auto kept_special = [&](int id) { return std::ranges::find(old.specials, id) != old.specials.end(); };
    for (int k = 0; k < kSlots; ++k) {
        const int id = spec.specials[static_cast<std::size_t>(k)];
        if (id == 0) {
            continue;
        }
        if (id >= kDesignSpecials - 1 ||
            (!kept_special(id) && !known(rules.special[static_cast<std::size_t>(id)][0]))) {
            return std::format("special system {} is not known", id);
        }
        if (std::ranges::count(spec.specials, static_cast<std::uint8_t>(id)) > 1) {
            return std::format("special system {} is in the design twice", id);
        }
        const int other = excluding_special(rules, t, k, id);
        if (other != 0 && !(kept_special(id) && kept_special(other))) {
            return std::format("special systems {} and {} rule each other out", id, other);
        }
    }
    if (g16(t, kTShield) != spec.shield) {
        return std::format("shield type {} does not go with the special systems of the design", spec.shield);
    }
    if (!ShipDesign::build_button_exists(t)) {
        return std::format("the design needs {} space, the hull has {}", g32(t, kTSpaceUsed), g32(t, kTHullSpace));
    }
    return std::nullopt;
}

std::array<std::uint8_t, kDesignRecord> dsg::campaign_design_record(const DesignRules& rules, DesignState state,
                                                                    int player, const CampaignDesign& design) {
    const auto valid = [](int value, int count) { return value >= 0 && value < count; };
    constexpr int kDesigns = 0x326;
    const int slot = kDesigns + kDesignRecord * kDesignScratchSlot;
    for (int k = 0; k < kDesignRecord; ++k) {
        state.players.w8(player, slot + k, 0);
    }
    const int hull = std::clamp(design.hull, 0, kDesignLargestHull);
    state.players.w8(player, slot + kDHull, hull);  // the template takes the hull's space from the slot
    state.current = player;
    state.speed_flag = 1;
    ShipDesign sd(rules, state);
    RecordTable t = sd.initial_template(player, kDesignScratchSlot);  // with the empire's best parts
    for (int i = 0; i < kDHull; ++i) {
        const auto k = static_cast<std::size_t>(i);
        t.w8(0, i, k < design.name.size() && i < kDesignNameMax ? static_cast<unsigned char>(design.name[k]) : 0);
    }
    p16(t, kTPicture, hull == kDesignLargestHull ? kDesignLargestPicture : hull * 8 + std::clamp(design.picture, 0, 7));
    if (valid(design.drive, kDesignDrives)) {
        p16(t, kTDrive, design.drive);
        p16(t, kTParsecs, rules.drive[static_cast<std::size_t>(design.drive)][25]);
    }
    if (valid(design.armour, kDesignArmours)) {
        p16(t, kTArmour, design.armour);
    }
    if (valid(design.shield, kDesignShields)) {
        p16(t, kTShield, design.shield);
    }
    if (valid(design.computer, kDesignComputers)) {
        p16(t, kTComputer, design.computer);
    }
    for (int j = 0; j < kSlots; ++j) {
        const DesignWeaponSpec& w = design.weapons[static_cast<std::size_t>(j)];
        if (w.weapon == 0 || w.weapon >= rules.weapon.size() || w.count == 0) {
            continue;
        }
        // Arc and ammunition as the weapon box gives them; modifications the weapon cannot have are left out.
        const auto kind = rules.weapon[w.weapon][1];
        int mods = 0;
        for (int bit = 0; bit < 15; ++bit) {
            mods |= (w.mods >> bit & 1) != 0 && sd.mod_bit_allowed(w.weapon, bit) ? 1 << bit : 0;
        }
        constexpr int kUsualRack = 5;
        p16(t, kTWId + 2 * j, w.weapon);
        p16(t, kTWCount + 2 * j, w.count);
        t.w8(0, kTWArc + j, kind == kKindBeam && w.arc != 0 ? w.arc : kind == kKindBeam ? kArcForward : kArcAllRound);
        p16(t, kTWMods + 2 * j, mods);
        t.w8(0, kTWAmmo + j, kind == kKindMissile ? (w.ammo != 0 ? w.ammo : kUsualRack) : 0);
    }
    for (int j = 0; j < kSlots; ++j) {
        const int id = design.specials[static_cast<std::size_t>(j)];
        p16(t, kTSId + 2 * j, id < kDesignSpecials - 1 ? id : 0);
    }
    sd.update_calculated(player, t);
    sd.update_player_design(player, kDesignScratchSlot, t);
    std::array<std::uint8_t, kDesignRecord> out{};
    for (int k = 0; k < kDesignRecord; ++k) {
        out[static_cast<std::size_t>(k)] = byte(state.players.u8(player, slot + k));
    }
    OPENMOO2_LOG_DEBUG("sim", "empire {}: campaign design of hull class {}: space {} of {}", player, hull,
                       g32(t, kTSpaceUsed), g32(t, kTHullSpace));
    return out;
}

void store_design(const DesignRules& rules, DesignState& state, int player, int slot, const DesignSpec& spec) {
    state.current = player;
    state.speed_flag = 1;
    ShipDesign sd(rules, state);
    RecordTable t = template_of(sd, player, slot, spec);
    sd.update_player_design(player, slot, t);
    OPENMOO2_LOG_TRACE("sim", "empire {}: design of hull {} written to slot {}", player, spec.hull, slot);
}

}  // namespace openmoo2::sim
