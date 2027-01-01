// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The ship design screen's working copy (design_editor.hpp): the template of one design slot or of a refit, the
// screen's operations on it and the lists of its boxes. Costs and spaces come from the design routines (ShipDesign).
#include "openmoo2/sim/design_editor.hpp"

#include <algorithm>

#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/kept16.hpp"
#include "ship_design_internal.hpp"
#include "watcom_sort.hpp"

namespace openmoo2::sim {
using namespace dsg;

namespace {

constexpr int kPlRace = 0x25;
constexpr int kTechMissileMod = 59;  // the technology behind modification bit 13
constexpr int kModMissileTech = 13;
constexpr int kNoWeaponCost = 99999;  // the "none" row sorts first

// Template fields of one weapon slot or special system slot.
void copy_weapon(RecordTable& t, int from, int to) {
    p16(t, kTWId + 2 * to, g16(t, kTWId + 2 * from));
    p16(t, kTWCount + 2 * to, g16(t, kTWCount + 2 * from));
    t.w8(0, kTWArc + to, t.u8(0, kTWArc + from));
    p16(t, kTWMods + 2 * to, g16(t, kTWMods + 2 * from));
    p32(t, kTWCost + 4 * to, g32(t, kTWCost + 4 * from));
    p32(t, kTWSpace + 4 * to, g32(t, kTWSpace + 4 * from));
    t.w8(0, kTWAmmo + to, t.u8(0, kTWAmmo + from));
}
void clear_weapon(RecordTable& t, int slot) {
    p16(t, kTWId + 2 * slot, 0);
    p16(t, kTWCount + 2 * slot, 0);
    t.w8(0, kTWArc + slot, 0);
    p16(t, kTWMods + 2 * slot, 0);
    p32(t, kTWCost + 4 * slot, 0);
    p32(t, kTWSpace + 4 * slot, 0);
    t.w8(0, kTWAmmo + slot, 0);
}
void put_special(RecordTable& t, int slot, int id, int cost, int space) {
    p16(t, kTSId + 2 * slot, id);
    p16(t, kTSCost + 2 * slot, cost);
    p16(t, kTSSpace + 2 * slot, space);
}

// The slot a click on a table row edits: the row itself when filled, else the first empty slot.
int first_free(const RecordTable& t, int base, int row) {
    if (g16(t, base + 2 * row) > 0) {
        return row;
    }
    for (int j = 0; j < kSlots; ++j) {
        if (g16(t, base + 2 * j) == 0) {
            return j;
        }
    }
    return row;
}

}  // namespace

// The modifications the weapon box offers: allowed for the weapon and reached by the empire's miniaturization.
int dsg::offered_mods(const DesignRules& rules, const ShipDesign& sd, const RecordTable& players, int p, int weapon) {
    if (weapon < 0 || weapon >= kDesignWeapons) {
        return 0;
    }
    const auto& w = rules.weapon[static_cast<std::size_t>(weapon)];
    const int mask = rules.weapon_flags[static_cast<std::size_t>(weapon)][2];
    int out = 0;
    for (int bit = 1; bit < kDesignWeaponMods; ++bit) {
        if (!sd.mod_bit_allowed(weapon, bit)) {
            continue;
        }
        bool usable = false;
        if (bit == kModMissileTech) {
            usable = w[1] == kKindMissile && players.u8(p, kPlTechState + kTechMissileMod) == 3;
        } else if (((mask >> bit) & 1) != 0) {
            usable = sd.mini_level(p, w[0]) >= rules.weapon_mod[static_cast<std::size_t>(bit)][0];
        }
        out |= usable ? 1 << bit : 0;
    }
    return out;
}

// The special system of the design that rules out `special` (columns 13..18 of its rule row), 0 = none.
int dsg::excluding_special(const DesignRules& rules, const RecordTable& t, int slot, int special) {
    if (special <= 0 || special >= kDesignSpecials) {
        return 0;
    }
    const auto& row = rules.special[static_cast<std::size_t>(special)];
    const int own = g16(t, kTSId + 2 * slot);
    for (std::size_t c = 13; c < 19; ++c) {
        for (int k = 0; row[c] > 0 && k < kSlots; ++k) {
            const int id = g16(t, kTSId + 2 * k);
            if (id == row[c] && id != own) {
                return id;
            }
        }
    }
    // The list of the other system counts as well: a mod may name the pair on one side only, and BUILD refuses both.
    for (int k = 0; k < kSlots; ++k) {
        const int id = g16(t, kTSId + 2 * k);
        if (id <= 0 || id >= kDesignSpecials || id == own || id == special) {
            continue;
        }
        const auto& other = rules.special[static_cast<std::size_t>(id)];
        if (std::find(other.begin() + 13, other.begin() + 19, special) != other.begin() + 19) {
            return id;
        }
    }
    return 0;
}

DesignEditor::DesignEditor(const DesignRules& design, const CombatRules& combat, DesignState state, int player,
                           int slot)
    : rules_(&design), combat_(&combat), state_(std::move(state)), player_(player), slot_(slot) {
    state_.current = player;
    state_.speed_flag = 1;  // the screen starts with the augmented-engine switch on
    ShipDesign sd = routines();
    template_ = sd.initial_template(player, slot);
    stored_name_ = name();
    OPENMOO2_LOG_DEBUG("sim", "empire {}: design editor opened on slot {}", player, slot);
}

DesignEditor DesignEditor::refit(const DesignRules& design, const CombatRules& combat, DesignState state, int player,
                                 int ship) {
    ShipDesign sd(design, state);
    RecordTable record(kDesignRecord, 1);
    for (int k = 0; k < kDesignRecord; ++k) {
        record.w8(0, k, state.ships.u8(ship, k));
    }
    sd.slot_store(player, kDesignScratchSlot, record);
    OPENMOO2_LOG_DEBUG("sim", "empire {}: refit of ship {}", player, ship);
    DesignEditor e(design, combat, std::move(state), player, kDesignScratchSlot);
    e.refit_ = true;
    p32(e.template_, kTCost, 0);  // the original shows the smallest refit price until the first change
    return e;
}

// The design routines on the editor's records.
ShipDesign DesignEditor::routines() const {
    return ShipDesign(*rules_, state_);
}

void DesignEditor::recalculate() {
    ShipDesign sd = routines();
    sd.update_calculated(player_, template_);
}

bool DesignEditor::known(int tech) const {
    return tech >= 0 && tech < kResearchApps && state_.players.u8(player_, kPlTechState + tech) == 3;
}

ShipDesignView DesignEditor::view() const {
    OPENMOO2_LOG_TRACE("sim", "design view of empire {}, slot {}", player_, slot_);
    ShipDesign sd = routines();
    ShipDesignView v = view_of_template(*rules_, *combat_, sd, state_.players, player_, slot_, template_);
    if (refit_) {
        // The screen's own refit price: half the hull (with the government's reduction) or twice the difference to the
        // ship's cost. The order charges ShipDesign::refit_price, which differs (an inconsistency of the original).
        const int hull_cost = rules_->hull[static_cast<std::size_t>(std::clamp(v.hull, 0, kDesignHulls - 1))][0];
        const auto least = static_cast<int>(sd.govt_discount(player_, hull_cost / 2));
        const int old_cost = sd.slot_copy(player_, slot_).i16(0, kDCost);
        v.cost = std::max(least, static_cast<int>(within16(rules_->stop_sums, (s16(v.cost) - old_cost) * 2)));
        if (rules_->refit_price_shown) {  // what the queue will charge, from the first look on
            v.cost = refit_price();
        }
        v.refit = true;
    }
    return v;
}

// The template as the spec of a `StoreDesign` order.
DesignSpec DesignEditor::spec() const {
    return spec_of_template(template_);
}

// The record BUILD would store, built on a copy of the state.
std::array<std::uint8_t, 99> DesignEditor::record() const {
    DesignState state = state_;
    store_design(*rules_, state, player_, slot_, spec());
    const RecordTable stored = ShipDesign(*rules_, state).slot_copy(player_, slot_);
    std::array<std::uint8_t, 99> out{};
    for (int k = 0; k < kDesignRecord; ++k) {
        out[static_cast<std::size_t>(k)] = static_cast<std::uint8_t>(stored.u8(0, k));
    }
    return out;
}

// What the build queue charges for the refit (not the screen's read-out, see view()).
std::int32_t DesignEditor::refit_price() const {
    DesignState state = state_;
    ShipDesign sd(*rules_, state);
    const RecordTable ship = sd.slot_copy(player_, slot_);
    store_design(*rules_, state, player_, slot_, spec());
    const auto cost = static_cast<int>(sd.cost_of_design(player_, sd.slot_copy(player_, slot_)));
    return static_cast<std::int32_t>(sd.refit_price(ship.u8(0, kDHull), cost, ship.i16(0, kDCost)));
}

std::int32_t DesignEditor::price() const {
    RecordTable t = template_;
    routines().update_calculated(player_, t);
    return static_cast<std::int32_t>(g32(t, kTCost));
}

std::string DesignEditor::name() const {
    return spec().name;
}

// Writes the name into the template, cut to the record's length.
void DesignEditor::put_name(const std::string& name) {
    for (int i = 0; i < kDHull; ++i) {
        const auto k = static_cast<std::size_t>(i);
        template_.w8(0, i, k < name.size() && i < kDesignNameMax ? static_cast<unsigned char>(name[k]) : 0);
    }
}

// The screen trims the name after every input; an empty one is replaced by the slot's stored name.
void DesignEditor::set_name(const std::string& name) {
    const std::size_t first = name.find_first_not_of(' ');
    const std::size_t last = name.find_last_not_of(' ');
    put_name(first == std::string::npos ? stored_name_ : name.substr(first, last - first + 1));
    note_name_change();
}

// From the first difference to the stored name on the picture arrows leave the name alone (until the next size click).
void DesignEditor::note_name_change() {
    name_changed_ = name_changed_ || name() != stored_name_;
}

// The ship name list of the player's race: 8 names per hull class, picked by the picture number.
void DesignEditor::default_name() {
    const std::size_t index = static_cast<std::size_t>(state_.players.u8(player_, kPlRace)) * 48 +
                              static_cast<std::size_t>(g16(template_, kTHull)) * 8 +
                              static_cast<std::size_t>(g16(template_, kTPicture) & 7);
    if (state_.ship_names != nullptr && index < state_.ship_names->size()) {
        put_name((*state_.ship_names)[index]);
    }
}

bool DesignEditor::set_hull(int hull, bool rename) {
    if (refit_ || hull < 0 || hull > kDesignLargestHull) {
        OPENMOO2_LOG_DEBUG("sim", "design editor: hull {} refused (refit {})", hull, refit_);
        return false;
    }
    OPENMOO2_LOG_DEBUG("sim", "design editor: hull {}", hull);
    if (hull != g16(template_, kTHull)) {
        p16(template_, kTHull, hull);
        p16(template_, kTPicture, hull == kDesignLargestHull ? kDesignLargestPicture : hull * 8);
        recalculate();
    }
    if (rename) {
        name_changed_ = false;
        default_name();
    }
    return true;
}

// The next or previous of the hull's eight pictures; the default name follows while the player has not typed one.
void DesignEditor::step_picture(int by) {
    OPENMOO2_LOG_TRACE("sim", "design editor: picture step {}", by);
    note_name_change();
    const int hull = g16(template_, kTHull);
    if (hull != kDesignLargestHull) {
        const int first = hull * 8;
        int picture = g16(template_, kTPicture) + (by < 0 ? -1 : 1);
        if (by < 0 && picture < first) {
            picture = first + 7;
        } else if (by >= 0 && picture > first + 7) {
            picture = first;
        }
        p16(template_, kTPicture, picture);
    }
    if (!name_changed_) {
        default_name();
    }
}

// What the slots hold, and the slot a row click edits.
int DesignEditor::weapon_at(int slot) const {
    return slot < 0 || slot >= kSlots ? 0 : std::max(0, g16(template_, kTWId + 2 * slot));
}
int DesignEditor::special_at(int slot) const {
    return slot < 0 || slot >= kSlots ? 0 : std::max(0, g16(template_, kTSId + 2 * slot));
}
int DesignEditor::slot_for_weapon_row(int row) const {
    return first_free(template_, kTWId, std::clamp(row, 0, kSlots - 1));
}
int DesignEditor::slot_for_special_row(int row) const {
    return first_free(template_, kTSId, std::clamp(row, 0, kSlots - 1));
}

// A full stack says no even when the hull has room: whoever adds "as long as it says yes" has to come to an end.
bool DesignEditor::add_weapon(int slot) {
    if (weapon_at(slot) == 0 || g16(template_, kTWCount + 2 * slot) >= kDesignWeaponCountMax ||
        !routines().count_increment_fits(template_, slot)) {
        OPENMOO2_LOG_DEBUG("sim", "design editor: no further weapon in slot {}", slot);
        return false;
    }
    OPENMOO2_LOG_DEBUG("sim", "design editor: one more weapon in slot {}", slot);
    p16(template_, kTWCount + 2 * slot, g16(template_, kTWCount + 2 * slot) + 1);
    recalculate();
    return true;
}

bool DesignEditor::remove_weapon(int slot) {
    if (weapon_at(slot) == 0 || g16(template_, kTWCount + 2 * slot) < 2) {
        return false;
    }
    OPENMOO2_LOG_DEBUG("sim", "design editor: one weapon less in slot {}", slot);
    p16(template_, kTWCount + 2 * slot, g16(template_, kTWCount + 2 * slot) - 1);
    recalculate();
    return true;
}

// CLEAR: the best drive, computer, armour and fuel again, no weapon, no special system; the shield stays.
void DesignEditor::clear() {
    OPENMOO2_LOG_DEBUG("sim", "design editor: CLEAR");
    ShipDesign sd = routines();
    const int drive = sd.look_drive(player_);
    p16(template_, kTDrive, drive);
    p16(template_, kTParsecs, rules_->drive[static_cast<std::size_t>(std::clamp(drive, 0, kDesignDrives - 1))][25]);
    p16(template_, kTComputer, sd.look_computer(player_));
    p16(template_, kTArmour, sd.look_armour(player_));
    p16(template_, kTFuel, sd.best_fuel(player_));
    for (int j = 0; j < kSlots; ++j) {
        clear_weapon(template_, j);
        put_special(template_, j, 0, 0, 0);
    }
    recalculate();
}

// No weapon, no special system, and the drive, computer and armour that CLEAR gives the ship.
bool DesignEditor::cleared() const {
    for (int j = 0; j < kSlots; ++j) {
        if (weapon_at(j) != 0 || special_at(j) != 0) {
            return false;
        }
    }
    const ShipDesign sd = routines();
    return g16(template_, kTDrive) == sd.look_drive(player_) &&
           g16(template_, kTComputer) == sd.look_computer(player_) &&
           g16(template_, kTArmour) == sd.look_armour(player_);
}

// Weapons 1..39 and special systems 1..38: is any technology known, does anything still fit.
bool DesignEditor::weapon_known() const {
    for (int w = 1; w < 0x28; ++w) {
        if (known(rules_->weapon[static_cast<std::size_t>(w)][0])) {
            return true;
        }
    }
    return false;
}

bool DesignEditor::special_known() const {
    for (int s = 1; s < 0x27; ++s) {
        if (known(rules_->special[static_cast<std::size_t>(s)][0])) {
            return true;
        }
    }
    return false;
}

bool DesignEditor::any_weapon_fits() const {
    const std::int64_t room = g32(template_, kTHullSpace) - g32(template_, kTSpaceUsed);
    const ShipDesign sd = routines();
    for (int w = 1; w < 0x28; ++w) {
        if (known(rules_->weapon[static_cast<std::size_t>(w)][0]) && plain_space(sd, w) <= room) {
            return true;
        }
    }
    return false;
}

bool DesignEditor::any_special_fits() const {
    for (const DesignSpecialOption& o : special_options(slot_for_special_row(kSlots - 1))) {
        if (o.special > 0 && !o.taken && o.fits) {
            return true;
        }
    }
    return false;
}

// Cost and space of what the template holds now.
std::pair<int, int> DesignEditor::shield_load() const {
    return {g16(template_, kTShieldCost), g16(template_, kTShieldSpace)};
}
int DesignEditor::computer_cost() const {
    return g16(template_, kTComputerCost);
}
std::pair<int, int> DesignEditor::weapon_load(int slot) const {
    return {static_cast<int>(g32(template_, kTWCost + 4 * slot)),
            static_cast<int>(g32(template_, kTWSpace + 4 * slot))};
}
std::pair<int, int> DesignEditor::special_load(int slot) const {
    return {g16(template_, kTSCost + 2 * slot), g16(template_, kTSSpace + 2 * slot)};
}

// A box opens only when it has something besides "none"; special system 7 rules shields out.
bool DesignEditor::shield_box_opens() const {
    constexpr int kSpecialWithoutShield = 7;
    return !ShipDesign::has_special(template_, kSpecialWithoutShield) && routines().look_shield(player_) > 0;
}
bool DesignEditor::computer_box_opens() const {
    return routines().look_computer(player_) > 0;
}

// The shield and computer boxes: each known type priced on a copy of the template.
std::vector<DesignPartOption> DesignEditor::shield_options() const {
    std::vector<DesignPartOption> out{{}};
    const ShipDesign sd = routines();
    for (int k = 1; k < kDesignShields; ++k) {
        if (known(rules_->shield[static_cast<std::size_t>(k)][0])) {
            RecordTable t = template_;
            p16(t, kTShield, k);
            sd.template_costs(player_, t);
            sd.template_space(player_, t);
            out.push_back({.type = k, .cost = g16(t, kTShieldCost), .space = g16(t, kTShieldSpace)});
        }
    }
    return out;
}

std::vector<DesignPartOption> DesignEditor::computer_options() const {
    std::vector<DesignPartOption> out{{}};
    const ShipDesign sd = routines();
    for (int k = 1; k < kDesignComputers; ++k) {
        const auto& row = rules_->computer[static_cast<std::size_t>(k)];
        if (known(row[0])) {
            RecordTable t = template_;
            p16(t, kTComputer, k);
            sd.template_costs(player_, t);
            out.push_back({.type = k, .cost = g16(t, kTComputerCost), .attack = row[7]});
        }
    }
    return out;
}

void DesignEditor::pick_shield(int type) {
    if (type >= 0 && type < kDesignShields && (type == 0 || known(rules_->shield[static_cast<std::size_t>(type)][0]))) {
        OPENMOO2_LOG_DEBUG("sim", "design editor: shield {}", type);
        p16(template_, kTShield, type);
        recalculate();
    }
}
void DesignEditor::pick_computer(int type) {
    if (type >= 0 && type < kDesignComputers &&
        (type == 0 || known(rules_->computer[static_cast<std::size_t>(type)][0]))) {
        OPENMOO2_LOG_DEBUG("sim", "design editor: computer {}", type);
        p16(template_, kTComputer, type);
        recalculate();
    }
}

// The special systems box of one slot: price, space, whether it fits, is taken or ruled out.
std::vector<DesignSpecialOption> DesignEditor::special_options(int slot) const {
    std::vector<DesignSpecialOption> out{{}};
    const ShipDesign sd = routines();
    const std::int64_t room = g32(template_, kTHullSpace) - g32(template_, kTSpaceUsed) + special_load(slot).second;
    for (int id = 1; id < kDesignSpecials - 1; ++id) {
        if (!known(rules_->special[static_cast<std::size_t>(id)][0])) {
            continue;
        }
        RecordTable t = template_;
        put_special(t, slot, id, 0, 0);
        sd.template_costs(player_, t);
        sd.template_space(player_, t);
        DesignSpecialOption o;
        o.special = id;
        o.cost = g16(t, kTSCost + 2 * slot);
        o.space = g16(t, kTSSpace + 2 * slot);
        o.fits = o.space <= room;
        o.excluded_by = excluding_special(*rules_, template_, slot, id);
        for (int k = 0; k < kSlots; ++k) {
            o.taken = o.taken || (k != slot && special_at(k) == id);
        }
        out.push_back(o);
    }
    return out;
}

DesignPick DesignEditor::pick_special(int slot, int special) {
    OPENMOO2_LOG_DEBUG("sim", "design editor: special system {} for slot {}", special, slot);
    if (slot < 0 || slot >= kSlots || special < 0 || special >= kDesignSpecials) {
        return DesignPick::refused;
    }
    if (special == 0) {
        if (special_at(slot) > 0) {  // the later systems move up
            for (int k = slot; k + 1 < kSlots; ++k) {
                put_special(template_, k, g16(template_, kTSId + 2 * (k + 1)), g16(template_, kTSCost + 2 * (k + 1)),
                            g16(template_, kTSSpace + 2 * (k + 1)));
            }
            put_special(template_, kSlots - 1, 0, 0, 0);
            recalculate();
        }
        return DesignPick::done;
    }
    if (!known(rules_->special[static_cast<std::size_t>(special)][0])) {
        return DesignPick::refused;
    }
    for (int k = 0; k < kSlots; ++k) {
        if (k != slot && special_at(k) == special) {
            return DesignPick::taken;
        }
    }
    if (excluding_special(*rules_, template_, slot, special) != 0) {
        return DesignPick::excluded;
    }
    // Not checked by the original either: a system that does not fit is stored (and takes the BUILD button away).
    p16(template_, kTSId + 2 * slot, special);
    recalculate();
    return DesignPick::done;
}

int DesignEditor::weapon_kind(int weapon) const {
    return weapon < 0 || weapon >= kDesignWeapons ? 0 : rules_->weapon[static_cast<std::size_t>(weapon)][1];
}

// The weapon box: the known weapons the filter passes, the dearest research field first, with the original's sort.
std::vector<DesignWeaponOption> DesignEditor::weapon_options(int slot, const DesignWeaponFilter& filter) const {
    using Entry = std::pair<int, int>;  // weapon, research cost of its field
    std::vector<Entry> list{{0, kNoWeaponCost}};
    for (int w = 1; w <= kWeaponOncePerDesign; ++w) {
        const int tech = rules_->weapon[static_cast<std::size_t>(w)][0];
        if (!known(tech)) {
            continue;
        }
        const int kind = weapon_kind(w);
        if (kind == kKindBeam                              ? !filter.beams
            : kind == kKindMissile || kind == kKindTorpedo ? !filter.missiles
            : kind == kKindBomb                            ? !filter.bombs
                                                           : !filter.specials) {
            continue;
        }
        bool elsewhere = false;
        for (int k = 0; k < kSlots; ++k) {
            elsewhere = elsewhere || (k != slot && weapon_at(k) == w);
        }
        if (w == kWeaponOncePerDesign && elsewhere) {
            continue;
        }
        const int field = tech >= 0 && tech < kResearchApps ? rules_->app_field[static_cast<std::size_t>(tech)] : -1;
        list.emplace_back(
            w, field >= 0 && field < kResearchFields ? rules_->field_cost[static_cast<std::size_t>(field)] : 0);
    }
    watcom_sort<Entry>(
        list, [](const Entry& a, const Entry& b) { return a.second > b.second   ? -1
                                                          : a.second < b.second ? 1
                                                                                : 0; },
        true);
    const ShipDesign sd = routines();
    const std::int64_t room = g32(template_, kTHullSpace) - g32(template_, kTSpaceUsed) +
                              (weapon_at(slot) > 0 ? weapon_load(slot).second : 0);
    std::vector<DesignWeaponOption> out;
    out.reserve(list.size());
    for (const auto& [w, cost] : list) {
        out.push_back({.weapon = w, .fits = w == 0 || plain_space(sd, w) <= room});
    }
    return out;
}

// The space of one weapon without modifications as the list's check counts it: a missile with the smallest rack, the
// rack miniaturized on its own.
std::int64_t DesignEditor::plain_space(const ShipDesign& sd, int weapon) const {
    const auto& row = rules_->weapon[static_cast<std::size_t>(weapon)];
    const auto small = [&](int v) {
        return ShipDesign::space_given_m(v, sd.tech_level(player_, row[0]), sd.mini_category(row[0]));
    };
    return small(row[2]) + (row[1] == kKindMissile ? small(ShipDesign::ammo_add(kDesignRacks[0])) : 0);
}

// A click on the slot's own weapon starts from its arc, modifications and rack; another one from the defaults.
DesignWeaponChoice DesignEditor::weapon_choice(int slot, int weapon) const {
    DesignWeaponChoice c;
    c.weapon = weapon;
    c.arc = weapon_kind(weapon) == kKindBeam ? kArcForward : kArcAllRound;
    if (weapon > 0 && weapon == weapon_at(slot)) {
        c.arc = template_.u8(0, kTWArc + slot);
        c.mods = template_.u16(0, kTWMods + 2 * slot);
        const int ammo = template_.u8(0, kTWAmmo + slot);
        for (std::size_t i = 0; i < kDesignRacks.size(); ++i) {
            c.rack = kDesignRacks[i] == ammo ? static_cast<int>(i) : c.rack;
        }
    }
    return c;
}

int DesignEditor::allowed_mods(int weapon) const {
    return offered_mods(*rules_, routines(), state_.players, player_, weapon);
}

// The first two modifications rule each other out.
int DesignEditor::toggle_mod(int mods, int bit) noexcept {
    mods ^= 1 << bit;
    if ((mods & (1 << bit)) != 0 && (bit == 1 || bit == 2)) {
        mods &= ~(1 << (3 - bit));
    }
    return mods;
}

// Ammunition of a missile's rack (0 for other weapons), and cost and space of one weapon of a choice.
int DesignEditor::ammo_of(const DesignWeaponChoice& c) const {
    return weapon_kind(c.weapon) == kKindMissile ? kDesignRacks[static_cast<std::size_t>(std::clamp(
                                                       c.rack, 0, static_cast<int>(kDesignRacks.size()) - 1))]
                                                 : 0;
}

std::pair<int, int> DesignEditor::choice_load(const DesignWeaponChoice& c) const {
    if (c.weapon <= 0) {
        return {0, 0};
    }
    const ShipDesign sd = routines();
    return {static_cast<int>(sd.weapon_cost(c.weapon, 1, c.arc, ammo_of(c), c.mods)),
            static_cast<int>(sd.weapon_space(player_, c.weapon, 1, c.arc, ammo_of(c), c.mods))};
}

DesignDamage DesignEditor::choice_damage(const DesignWeaponChoice& c) const {
    return design_weapon_damage(*combat_, c.weapon, c.mods);
}

void DesignEditor::store_weapon(int slot, const DesignWeaponChoice& c) {
    if (slot < 0 || slot >= kSlots) {
        return;
    }
    OPENMOO2_LOG_DEBUG("sim", "design editor: weapon {} for slot {} (arc {}, mods {}, rack {})", c.weapon, slot, c.arc,
                       c.mods, c.rack);
    const int old = weapon_at(slot);
    if (c.weapon <= 0) {
        if (old > 0) {  // the later weapons move up
            for (int j = slot; j + 1 < kSlots; ++j) {
                copy_weapon(template_, j + 1, j);
            }
            clear_weapon(template_, kSlots - 1);
            recalculate();
        }
        return;
    }
    if (!known(rules_->weapon[static_cast<std::size_t>(std::min(c.weapon, kDesignWeapons - 1))][0])) {
        return;
    }
    const int old_space = weapon_load(slot).second;
    p16(template_, kTWId + 2 * slot, c.weapon);
    p16(template_, kTWMods + 2 * slot, c.mods);
    template_.w8(0, kTWArc + slot, c.arc);
    template_.w8(0, kTWAmmo + slot, ammo_of(c));
    const auto [cost, space] = choice_load(c);
    // As many of the new weapon as take the room of the old ones.
    const int count = old > 0 && space > 0 ? std::clamp(old_space / space, 1, kDesignWeaponCountMax) : 1;
    p16(template_, kTWCount + 2 * slot, count);
    recalculate();
}

}  // namespace openmoo2::sim
