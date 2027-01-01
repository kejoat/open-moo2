// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The ship design screen's working copy (docs/re/ship-design-screen.md "Editing", issue #246): one design slot (or the
// ship that is being refitted) as the original's template, the operations of the screen on it (size, picture, counts,
// CLEAR, the replacement boxes) and the lists the boxes offer, each with the original's costs, spaces and limits.
// Nothing here changes the game: the finished design leaves as a `DesignSpec`, which the command `StoreDesign` (or a
// refit order) validates and stores.
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "openmoo2/sim/combat_rules.hpp"
#include "openmoo2/sim/design_rules.hpp"
#include "openmoo2/sim/design_spec.hpp"
#include "openmoo2/sim/ship_design.hpp"
#include "openmoo2/sim/ship_design_screen_view.hpp"

namespace openmoo2::sim {

inline constexpr int kDesignScratchSlot = 5;  // the sixth record: the working slot of a refit
inline constexpr int kDesignWeaponCountMax = 99;
inline constexpr int kDesignLargestHull = 5;  // has one picture (43) instead of eight
inline constexpr int kDesignLargestPicture = 43;
inline constexpr std::array<int, 5> kDesignRacks{2, 5, 10, 15, 20};  // the ammunition the rack list offers

// One row of the shield or computer box: type 0 = none, then the known types.
struct DesignPartOption {
    int type = 0;
    int cost = 0;
    int space = 0;   // shields only
    int attack = 0;  // computers only: beam attack in percent
};

// One row of the special systems box: special 0 = none, then the known systems in id order.
struct DesignSpecialOption {
    int special = 0;
    int cost = 0;
    int space = 0;
    bool fits = true;     // the hull holds it in place of the slot's system
    int excluded_by = 0;  // a system of the design that rules it out, 0 = none
    bool taken = false;   // already in another slot of the design
};

// One row of the weapon box: weapon 0 = none, then the known weapons, the dearest technology first.
struct DesignWeaponOption {
    int weapon = 0;
    bool fits = true;  // one of them (forward arc, no modification) fits in place of the slot's weapons
};

// The four switches of the weapon box.
struct DesignWeaponFilter {
    bool beams = true;
    bool missiles = true;
    bool bombs = true;
    bool specials = true;
    friend bool operator==(const DesignWeaponFilter&, const DesignWeaponFilter&) = default;
};

// The weapon the box would store: one weapon with its arc, rack and modifications.
struct DesignWeaponChoice {
    int weapon = 0;
    int arc = 0;
    int rack = 1;  // index into kDesignRacks
    int mods = 0;
};

// Answer of a click in the special systems box.
enum class DesignPick : std::uint8_t { done, refused, taken, excluded };

// The working copy and every operation of the screen on it.
class DesignEditor {
public:
    // The rules must outlive the editor. `state` holds the player and ship records; its current player is set here.
    DesignEditor(const DesignRules& design, const CombatRules& combat, DesignState state, int player, int slot);
    // The refit of ship record `ship`: its design with the best drive, armour, shield and computer, as the original
    // loads it through the scratch slot. The hull cannot be changed and the cost read-out shows a refit price.
    [[nodiscard]] static DesignEditor refit(const DesignRules& design, const CombatRules& combat, DesignState state,
                                            int player, int ship);

    // What the screen shows, and the design as the order's spec.
    [[nodiscard]] ShipDesignView view() const;
    [[nodiscard]] DesignSpec spec() const;
    // The whole template in the original's layout (for comparisons with it).
    [[nodiscard]] const RecordTable& raw() const noexcept { return template_; }
    // A refit: the 99 bytes the ship gets and what the build queue charges for it.
    [[nodiscard]] std::array<std::uint8_t, 99> record() const;
    [[nodiscard]] std::int32_t refit_price() const;
    [[nodiscard]] bool is_refit() const noexcept { return refit_; }
    [[nodiscard]] int slot() const noexcept { return slot_; }
    [[nodiscard]] const std::string& stored_name() const noexcept { return stored_name_; }
    // What the editor works with, for the filling of a ship (design_fill.hpp).
    [[nodiscard]] const DesignRules& design_rules() const noexcept { return *rules_; }
    [[nodiscard]] const CombatRules& combat_rules() const noexcept { return *combat_; }
    [[nodiscard]] const DesignState& state() const noexcept { return state_; }
    [[nodiscard]] int player() const noexcept { return player_; }
    // What the whole ship costs, also in a refit, whose read-out is another price.
    [[nodiscard]] std::int32_t price() const;

    // ---- the main screen ----
    void set_name(const std::string& name);
    // The player's name differs from the stored one: the picture arrows leave it alone.
    [[nodiscard]] bool name_changed() const noexcept { return name_changed_; }
    void set_name_changed(bool changed) noexcept { name_changed_ = changed; }
    [[nodiscard]] std::string name() const;
    // false: refused (a refit keeps its hull). rename: a click on the size also gives the default name.
    bool set_hull(int hull, bool rename = true);
    void step_picture(int by);  // -1 or +1 through the hull's eight pictures
    bool add_weapon(int slot);  // one more weapon of the stack; false: none, no room or 99 already
    bool remove_weapon(int slot);
    void clear();
    [[nodiscard]] bool cleared() const;  // CLEAR would change nothing one sees
    [[nodiscard]] int weapon_at(int slot) const;
    [[nodiscard]] int special_at(int slot) const;
    [[nodiscard]] int slot_for_weapon_row(int row) const;  // the slot a click on a row of the table edits
    [[nodiscard]] int slot_for_special_row(int row) const;
    [[nodiscard]] bool weapon_known() const;     // any weapon technology: empty rows open the box
    [[nodiscard]] bool special_known() const;    // the same for special systems
    [[nodiscard]] bool any_weapon_fits() const;  // the "add" line of the weapon table is bright
    [[nodiscard]] bool any_special_fits() const;
    // Cost and space the part or slot takes now (the read-outs leave them out while its box is open).
    [[nodiscard]] std::pair<int, int> shield_load() const;
    [[nodiscard]] int computer_cost() const;
    [[nodiscard]] std::pair<int, int> weapon_load(int slot) const;
    [[nodiscard]] std::pair<int, int> special_load(int slot) const;

    // ---- the boxes ----
    [[nodiscard]] bool shield_box_opens() const;  // false: no shield known, or a special system rules shields out
    [[nodiscard]] bool computer_box_opens() const;
    [[nodiscard]] std::vector<DesignPartOption> shield_options() const;
    [[nodiscard]] std::vector<DesignPartOption> computer_options() const;
    void pick_shield(int type);
    void pick_computer(int type);
    [[nodiscard]] std::vector<DesignSpecialOption> special_options(int slot) const;
    DesignPick pick_special(int slot, int special);  // 0 empties the slot
    [[nodiscard]] std::vector<DesignWeaponOption> weapon_options(int slot, const DesignWeaponFilter& filter) const;
    [[nodiscard]] DesignWeaponChoice weapon_choice(int slot, int weapon) const;  // what a click on a list row starts
    [[nodiscard]] int weapon_kind(int weapon) const;
    [[nodiscard]] int allowed_mods(int weapon) const;  // mask of the modifications the box offers
    [[nodiscard]] static int toggle_mod(int mods, int bit) noexcept;
    [[nodiscard]] std::pair<int, int> choice_load(
        const DesignWeaponChoice& choice) const;  // cost and space of one weapon
    [[nodiscard]] DesignDamage choice_damage(const DesignWeaponChoice& choice) const;
    void store_weapon(int slot, const DesignWeaponChoice& choice);  // weapon 0 empties the slot

private:
    // Helpers: the routines, the plain space and rack of a weapon, recalculation, the name and known technology.
    [[nodiscard]] ShipDesign routines() const;
    [[nodiscard]] std::int64_t plain_space(const ShipDesign& sd, int weapon) const;
    [[nodiscard]] int ammo_of(const DesignWeaponChoice& choice) const;
    void recalculate();
    void note_name_change();
    void default_name();
    void put_name(const std::string& name);
    [[nodiscard]] bool known(int tech) const;

    const DesignRules* rules_;
    const CombatRules* combat_;
    mutable DesignState state_;  // the design routines take it by reference; only the template changes
    int player_;
    int slot_;
    bool refit_ = false;
    bool name_changed_ = false;
    std::string stored_name_{};
    RecordTable template_{};
};

// Why a design cannot be stored in slot `slot` of the player, or nothing. Every part the slot already holds stays
// allowed (old designs keep parts the boxes would not offer any more); everything else must be something the boxes
// offer, and the hull must hold it all. `hull` >= 0: the hull class a refit has to keep.
[[nodiscard]] std::optional<std::string> check_design(const DesignRules& rules, DesignState state, int player, int slot,
                                                      const DesignSpec& spec, int hull = -1);

// Builds the template of `spec` (with the best drive, armour and fuel) and stores it in the slot as BUILD does.
void store_design(const DesignRules& rules, DesignState& state, int player, int slot, const DesignSpec& spec);

}  // namespace openmoo2::sim
