// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/tactical_panel.hpp"

#include <algorithm>
#include <cstdint>
#include <format>

#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/ship_window.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/battle_access.hpp"
#include "openmoo2/ui/battle_portrait.hpp"
#include "openmoo2/ui/empire_look.hpp"
#include "openmoo2/ui/ship_design_screen.hpp"
#include "openmoo2/ui/tactical_options.hpp"
#include "openmoo2/ui/tactical_screen.hpp"
#include "openmoo2/ui/wrapped_text.hpp"
#include "tactical_formations.hpp"
#include "tactical_sprites.hpp"
#include "tactical_text.hpp"

namespace openmoo2::ui {
namespace {

namespace sf = sim::sf;
namespace mf = sim::mf;
using Look = TacticalPanelLine::Look;
using Sprite = std::shared_ptr<const render::Sprite>;

constexpr std::string_view kArchive = "COMBAT.LBX";
constexpr std::size_t kRadarPlanetSizes = 4;
constexpr std::string_view kMissileArchive = "CMBTMISL.LBX";
constexpr std::string_view kFighterArchive = "CMBTFGTR.LBX";
constexpr std::array<std::size_t, kTacticalButtonCount> kEntryButtons{50, 1, 51, 53, 52, 54, 10};
constexpr std::size_t kEntryWeaponsTab = 7, kEntrySpecialsTab = 8;
constexpr std::size_t kEntryWarning = 4, kEntryWarningWord = 37;
constexpr std::size_t kEntryPortrait = 45, kEntryStar = 42, kEntryBarLine = 43, kEntryBars = 44, kEntryBarLost = 87,
                      kEntryBarFull = 88, kEntryBarMonster = 89;
constexpr std::size_t kEntryBoardBox = 36, kEntryLess = 6, kEntryRaid = 39, kEntryMore = 40, kEntryCapture = 41;
constexpr std::size_t kMissileTypes = 7, kFighterTypes = 4, kFacings = 16;

constexpr std::int32_t kNameX = 59, kTitleX = 0x1BD, kTitleY = 0x16A;
constexpr std::int32_t kListY = 0x17C, kCountRight = 0x7F, kWeaponX = 0x83, kSpecialX = 0x7B;
constexpr std::int32_t kSystemsX = 0x191, kSystemsY = 0x17B, kValueRight = kSystemsX + 0x55;
constexpr std::int32_t kLeftX = 0x0E, kRightX = 0x190, kPortraitY = 0x178;
constexpr int kBarHalf = 44, kBarFull = 88;
constexpr int kSpecialCount = 0x27;
constexpr int kSpecialOn = 0xB8;                      // per special slot: 1 = switched on
constexpr int kWeaponMax = 0xCE, kSpecialMax = 0xEE;  // hit points of the slots when they are whole

// Small drawing helpers: a sprite, one pixel, a straight line of pixels.
void put(Surface& surface, const Sprite& sprite, render::Point at) {
    if (sprite) {
        surface.draw(*sprite, at);
    }
}

void dot(Surface& surface, std::int32_t x, std::int32_t y, std::int32_t colour) {
    if (x >= 0 && y >= 0 && x < kScreenSize.w && y < kScreenSize.h) {
        surface.pixels().put({x, y}, static_cast<std::uint8_t>(colour));
    }
}
void line(Surface& surface, render::Point a, render::Point b, std::uint8_t colour) {  // horizontal or vertical
    for (std::int32_t y = a.y; y <= b.y; ++y) {
        for (std::int32_t x = a.x; x <= b.x; ++x) {
            dot(surface, x, y, colour);
        }
    }
}

// A ship on the radar: a blob of 2 to 5 pixels, brightest near its upper left (colour offsets of its side's ramp).
void blip(Surface& surface, std::int32_t x, std::int32_t y, int size, int ramp) {
    static constexpr std::array<std::array<std::int8_t, 25>, 4> kShapes{{
        {9, 6, 6, 4},
        {9, 6, 4, 6, 6, 4, 4, 4, 1},
        {1, 4, 4, 1, 4, 9, 6, 4, 4, 6, 6, 4, 1, 4, 4, 1},
        {2, 4, 4, 4, 1, 4, 9, 9, 6, 4, 4, 9, 6, 6, 4, 4, 6, 6, 6, 4, 1, 4, 4, 4, 1},
    }};
    const auto& shape = kShapes[static_cast<std::size_t>(std::clamp(size, 2, 5) - 2)];
    for (int k = 0; k < size * size; ++k) {
        dot(surface, x + k % size, y + k / size, ramp + shape[static_cast<std::size_t>(k)]);
    }
}

// Where a map cell lies on the radar.
render::Point radar_at(int cell_x, int cell_y) {
    return {kTacticalRadarAt.x + cell_x * 3 / 2, kTacticalRadarAt.y + cell_y * 3 / 2};
}

// With `signs`: the shape of its empire at a stack of fighters, whose pictures differ in colour only.
void fighter_sign(Surface& surface, const sim::TacticalState& state, const sim::RecordTable& K, int stack,
                  render::Point at) {
    if (const auto colour = battle_side_colour(state, K.i16(stack, mf::owner))) {
        draw_battle_sign(surface, at, 20, *colour);
    }
}

// A weapon's kind from the rules, 0 for an unknown id.
int weapon_kind(const sim::CombatRules& rules, int weapon) {
    return weapon >= 0 && weapon < static_cast<int>(rules.weapons.size())
               ? rules.weapons[static_cast<std::size_t>(weapon)][0]
               : 0;
}

// The picture block of a missile, torpedo or fighter stack (0x3bb50).
int stack_type(int weapon) {
    switch (weapon) {
        case 0x0F:
        case 0x1D:
            return 1;
        case 0x10:
        case 0x1E:
            return 2;
        case 0x11:
        case 0x1C:
            return 3;
        case 0x12:
            return 4;
        case 0x13:
            return 5;
        case 0x14:
        case 0x28:
            return 6;
        default:
            return 0;
    }
}

// The word or number a weapon's firing arc is shown as.
std::string arc_text(const TacticalTexts& texts, int arc) {
    switch (arc) {
        case 1:
            return texts.message(tm::arc_first);
        case 2:
            return texts.message(tm::arc_first + 1);
        case 4:
            return texts.message(tm::arc_first + 3);
        case 8:
            return texts.message(tm::arc_first + 2);
        case 0xF:
            return "360";
        default:
            return {};
    }
}

// Nothing is left to fire in the slot this turn.
bool slot_spent(const sim::TacticalState& state, int cur, int slot, int kind) {
    const sim::RecordTable& S = state.combat.ships;
    const int ammo = S.i16(cur, sf::weapon(slot, sf::w_ammo));
    const int shots = S.u8(cur, sf::weapon(slot, sf::w_shots));
    const bool rack = kind == 1 || kind == 3 || kind == 4;
    return (rack && ammo == 0) || (kind == 2 && ammo > 0) ||
           (shots == 0 && S.u8(cur, sf::weapon(slot, sf::w_fired)) != 1);
}

// How a weapon line is coloured: off or used switch, lit when it bears on what the pointer is on.
Look weapon_look(const sim::TacticalState& state, const sim::TacticalBattle* battle, int cur, int slot,
                 TacticalTarget target) {
    const sim::RecordTable& S = state.combat.ships;
    if (tactical_computer_plays(state, cur)) {
        return Look::normal;  // it switches the slots one by one, which the list does not show
    }
    const int on = S.i8(cur, sf::weapon(slot, sf::w_state));
    if (on != 1) {
        return on == 0 ? Look::used : Look::off;
    }
    const bool stack = target.stack >= 0;
    const int at = stack ? target.stack : target.ship;
    return battle != nullptr && cur == state.current && at >= 0 && battle->slot_bears(slot, at, stack) ? Look::lit
                                                                                                       : Look::normal;
}

// One line of the weapon list: shots, name with modification, and ammunition, reload or arc.
TacticalPanelLine weapon_line(const sim::TacticalState& state, const sim::TacticalBattle* battle,
                              const sim::CombatRules& rules, const TacticalTexts& texts, int cur, int slot,
                              TacticalTarget target, bool mounts) {
    const sim::RecordTable& S = state.combat.ships;
    const int weapon = S.i16(cur, sf::weapon(slot, sf::w_id));
    const int mods = S.u16(cur, sf::weapon(slot, sf::w_mods));
    const int ammo = S.i16(cur, sf::weapon(slot, sf::w_ammo));
    const int shots = S.u8(cur, sf::weapon(slot, mounts ? sf::w_count : sf::w_shots));
    const int kind = weapon_kind(rules, weapon);
    TacticalPanelLine l;
    l.slot = slot;
    l.row = slot;  // 0x2e96f
    const Look look = weapon_look(state, battle, cur, slot, target);
    l.count_look = slot_spent(state, cur, slot, kind) ? Look::used : look;
    l.look = look == Look::off ? l.count_look : look;  // the original picks no colour for the name then
    if (state.true_signs && look == Look::off) {       // switched off shows, empty or not
        l.count_look = l.look = Look::off;
    }
    if (S.i8(cur, sf::weapon(slot, sf::w_state)) == sim::kWeaponShut && !tactical_computer_plays(state, cur)) {
        l.count_look = l.look = Look::off;
        l.shut = true;
    }
    l.count = std::to_string(
        shots == 0 && S.u8(cur, sf::weapon(slot, sf::w_fired)) == 1 ? S.u8(cur, sf::weapon(slot, sf::w_count)) : shots);
    if ((mods & 2) != 0) {
        l.text = texts.name(kDesignNameMod + 1) + " ";
    } else if ((mods & 4) != 0) {
        l.text = texts.name(kDesignNameMod + 2) + " ";
    }
    l.text += texts.name((shots == 1 ? kDesignNameWeapon : kDesignNameWeaponPlural) + static_cast<std::size_t>(weapon));
    l.name_end = l.text.size();
    if (const sim::HangarLoad bays = sim::hangar_load(state.combat, cur, slot);
        kind == 4 && ammo > 0 && !bays.full()) {  // fix.combat.fighters_reload: the fighters that came home
        l.text += std::format(" {}/{}", bays.aboard, bays.room);
    } else if (kind == 1 || kind == 3 || kind == 4 || weapon == sim::kWeaponMissileKiller) {
        l.text += std::format(" x{}", ammo);
    } else if (kind == 2 && ammo > 0) {
        l.text += std::format(" {}{}", ammo, texts.message(tm::turns));
    } else if (kind == 0) {
        l.text += std::format(" ({})", arc_text(texts, S.u8(cur, sf::weapon(slot, sf::w_arc))));
    }
    return l;
}

// Sum of the internal points of a ship, now or when whole.
int internal_space(const sim::RecordTable& S, int i, bool full) {
    int v = S.i16(i, full ? sf::drive_max : sf::drive_hp) / 2 + S.i16(i, full ? sf::computer_max : sf::computer_hp) +
            S.i16(i, full ? sf::shield_hp_max : sf::shield_hp);
    for (int k = 0; k < 8; ++k) {
        v += S.i16(i, (full ? kWeaponMax : sf::weapon_hp) + 2 * k);
        v += S.i16(i, (full ? kSpecialMax : sf::special_hp) + 2 * k);
    }
    return v;
}

// Bit n of a bit field in a record.
bool bit(const sim::RecordTable& t, int i, int offset, int n) {
    return ((t.u8(i, offset + (n >> 3)) >> (n & 7)) & 1) != 0;
}

// The armour bar (0x2cbcc): columns covered from each end, 44 = all of it, 0 = its frame's edge only, -1 = none. The
// armour points of a whole ship come from the row of its hull class; those of a base from the row of the colony's base,
// or the largest one for the invaders.
int armour_covered(const sim::CombatState& combat, int ship, const sim::DesignRules& design) {
    const sim::RecordTable& S = combat.ships;
    const bool base = sim::counts_as_base(combat, ship);
    int row = S.u8(ship, sf::hull_class);
    if (base) {
        constexpr int kLargestBase = 8;
        const bool invaders = sim::layout_of(combat.players).is(sim::SpecialOwner::invaders, combat.defender_player);
        row = invaders ? kLargestBase : sim::base_row(combat);
    }
    if (row < 0) {
        return 0;  // a ship without a drive where no base is: 1.31 reads before the table and covers nothing
    }
    const int points = design.hull[std::min(static_cast<std::size_t>(row), design.hull.size() - 1)][2];
    const std::size_t type = std::min(static_cast<std::size_t>(S.u8(ship, sf::armour_type)), design.armour.size() - 1);
    // As the battle set-up holds them (#1984): before and after the tripling.
    const auto held = [&design](int v) { return static_cast<int>(sim::within16(design.stop_sums, v)); };
    const int full = held(held(points + design.armour[type][1] * points / 100) *
                          (bit(S, ship, sf::specials, sim::sp::pierce_immune) ? 3 : 1));
    const int lost = full - S.i16(ship, sf::armour);
    if (full <= 0 || lost == 0) {
        return -1;
    }
    if (lost > 0) {
        return std::min(lost * kBarFull / full, kBarFull) / 2;
    }
    if (!base) {
        return -1;
    }
    // A ship without a drive with more armour than the base: 1.31 divides without a sign.
    const auto wrapped = static_cast<std::uint32_t>(lost * kBarFull) / static_cast<std::uint32_t>(full);
    const int columns = static_cast<std::int16_t>(wrapped & 0xFFFFU) / 2;
    return columns < 0 ? -1 : std::min(columns, kBarHalf);
}

// A missile, torpedo or fighter stack under the pointer: what it flies at and how many there are (0x3c539).
TacticalPanelStack panel_stack(const sim::TacticalState& state, const sim::CombatRules& rules,
                               const TacticalTexts& texts, int stack) {
    const sim::RecordTable& K = state.combat.stacks;
    TacticalPanelStack p;
    p.stack = stack;
    const int weapon = K.i16(stack, mf::weapon);
    const int target = K.i16(stack, mf::target);
    const auto weapon_name = [&texts](int id, bool one) {
        return texts.name((one ? kDesignNameWeapon : kDesignNameWeaponPlural) + static_cast<std::size_t>(id));
    };
    p.title = texts.message(tm::stack_target);
    if (K.u8(stack, mf::target_is_stack) == 0) {
        for (int k = 0; k < sf::owner && state.combat.ships.u8(target, k) != 0; ++k) {
            p.title += static_cast<char>(state.combat.ships.u8(target, k));
        }
    } else {
        p.title += weapon_name(std::max(K.i16(target, mf::weapon), 0), true);
    }
    const int count = K.i16(stack, mf::count);
    const int kind = weapon_kind(rules, weapon);
    p.count = std::to_string(count);
    if (kind == 4) {
        p.count += " " + weapon_name(weapon, count == 1);
    } else if (kind == 1) {
        p.count += texts.message(count == 1 ? tm::missile : tm::missiles);
    } else {
        p.count += texts.message(count == 1 ? tm::torpedo : tm::torpedoes);
    }
    return p;
}

// The picture of a stack.
// A unit of the stack. The engines of the stacks that fly to the current ship burn, the others' stand still.
std::shared_ptr<const render::Sprite> stack_sprite(const TacticalPanelArt& art, const sim::TacticalState& state,
                                                   const sim::RecordTable& K, int kind, int stack, std::int32_t tick,
                                                   std::size_t unit) {
    constexpr int kAlwaysBurns = 0x13;
    const int weapon = K.i16(stack, mf::weapon);
    const bool burns = K.i16(stack, mf::target) == state.current || (kind != 4 && weapon == kAlwaysBurns);
    const std::size_t ahead = kind == 4 ? 0 : unit;  // every missile drawn moves the picture on
    const std::size_t first = burns ? static_cast<std::size_t>(tick + stack) % 3 : 0;
    const std::size_t side = K.i16(stack, mf::owner) == state.combat.attacker_player ? 0 : 1;
    const std::size_t at = static_cast<std::size_t>(stack_type(weapon)) * kFacings +
                           static_cast<std::size_t>(sim::stack_facing_shown(state, K, stack)) % kFacings;
    // The raiders' fighters are the block after those of the empires (0x4a269).
    const bool raiders_own =
        sim::layout_of(state.combat.players).is(sim::SpecialOwner::invaders, K.i16(stack, mf::owner));
    const bool raiders = kind == 4 && raiders_own && at < art.raiders[side].size();
    const auto& set = raiders ? art.raiders[side] : kind == 4 ? art.fighters[side] : art.missiles[side];
    return at < set.size() && !set[at].empty() ? set[at].at((first + ahead) % set[at].size()) : nullptr;
}
// Half the size of the picture round the stack's point (torpedo pictures are larger).
std::int32_t stack_half(int kind, int weapon) {
    constexpr int kMissileLike = 0x12;
    return kind == 4 || kind == 1 || weapon == kMissileLike ? 12 : 23;
}
// The clipped draw of the original leaves out a run of pixels that starts in the last column (0x1489f4).
// Draws a stack's picture at its place.
void put_unit(Surface& surface, const Sprite& sprite, render::Point at) {
    constexpr std::int32_t kLastColumn = kScreenSize.w - 1;
    const std::int32_t column = kLastColumn - at.x;
    if (!sprite || surface.width() != kScreenSize.w || column < 0 || column >= sprite->size.w - 1 ||
        sprite->coding != render::Sprite::Coding::raw) {
        put(surface, sprite, at);
        return;
    }
    render::Sprite cut = *sprite;
    for (std::int32_t y = 0; y < cut.size.h; ++y) {
        const auto k = static_cast<std::size_t>(y * cut.size.w + column);
        if (column == 0 || cut.bytes[k - 1] == 0) {
            cut.bytes[k] = 0;
        }
    }
    surface.draw(cut, at);
}
// All units of the stack round `at`.
void put_units(Surface& surface, const TacticalPanelArt& art, const sim::TacticalState& state,
               const sim::RecordTable& K, int kind, int stack, std::int32_t tick, render::Point at,
               std::int32_t clock = -1) {
    const int weapon = K.i16(stack, mf::weapon);
    const std::int32_t half = stack_half(kind, weapon);
    std::size_t unit = 0;
    for (const render::Point d : tactical_formation({.kind = kind,
                                                     .weapon = weapon,
                                                     .count = K.i16(stack, mf::count),
                                                     .facing = sim::stack_facing_shown(state, K, stack),
                                                     .stardate = state.stardate})) {
        render::Point shake{};
        if (clock >= 0 && kind == 4 && tick % 3 == 0) {  // every third picture each fighter trembles by a pixel
            sim::Rng rng(static_cast<std::uint32_t>(clock + static_cast<std::int32_t>(unit) + stack));
            shake.x = static_cast<std::int32_t>(rng.rnd(3)) - 2;
            shake.y = static_cast<std::int32_t>(rng.rnd(3)) - 2;
        }
        put_unit(surface, stack_sprite(art, state, K, kind, stack, tick, unit++),
                 {at.x + d.x - half + shake.x, at.y + d.y - half + shake.y});
    }
}

}  // namespace

// A text of the player's archives, empty when not loaded.
std::string TacticalTexts::message(int number) const {
    const auto it = messages.find(number);
    return it == messages.end() ? std::string{} : it->second;
}
std::string TacticalTexts::name(std::size_t index) const {
    return names && index < names->size() ? (*names)[index] : std::string{};
}

// The remake's own words for a reason only its bug fixes know, empty for all others.
std::string_view own_refusal_text(sim::TacticalRefusal refusal, Language language) noexcept {
    const bool german = language == Language::german;
    if (refusal == sim::TacticalRefusal::board_hidden) {
        return german ? "Dieses Schiff ist unsichtbar. Es kann nicht geentert werden."
                      : "This ship is out of sight. It cannot be boarded.";
    }
    if (refusal == sim::TacticalRefusal::board_frozen) {
        return german ? "Dieses Schiff ist eingefroren. Es kann nicht geentert werden."
                      : "This ship is frozen. It cannot be boarded.";
    }
    return {};
}

std::string_view fixed_order_text(Language language) noexcept {
    return language == Language::german ? "Mit Schiffsinitiative steht die Reihenfolge der Schiffe fest."
                                        : "With ship initiative the order of the ships is fixed.";
}

// The message shown for a refused order, -1 for none.
int tactical_refusal_message(sim::TacticalRefusal refusal) noexcept {
    using R = sim::TacticalRefusal;
    switch (refusal) {
        case R::target_cloaked:
            return tm::target_cloaked;
        case R::retreat_blocked:
            return tm::retreat_blocked;
        case R::no_drive:
            return tm::retreat_no_drive;
        case R::no_speed:
            return tm::retreat_no_speed;
        case R::board_monster:
            return tm::board_monster;
        case R::board_planet:
            return tm::board_planet;
        case R::board_own_ship:
            return tm::board_own_ship;
        case R::board_captured:
            return tm::board_captured;
        case R::board_range:
            return tm::board_range;
        case R::board_moving:
            return tm::board_moving;
        case R::board_no_marines:
            return tm::board_no_marines;
        case R::board_shield:
            return tm::board_shield;
        case R::board_hard_shield:
            return tm::board_hard_shield;
        case R::board_already:
            return tm::board_already;
        case R::planet_self_destruct:
            return tm::planet_self_destruct;
        default:
            return -1;
    }
}

// Loads every picture and text of the bottom panel.
Expected<std::shared_ptr<const TacticalPanelArt>, std::string> load_tactical_panel_art(Assets& assets) {
    auto art = std::make_shared<TacticalPanelArt>();
    std::string error;
    const auto keep = [&error](auto& to, auto&& from) {
        if (from) {
            to = *from;
        } else if (error.empty()) {
            error = std::format("tactical panel: {}", from.error());
        }
    };
    const auto pair = [&](TacticalPanelArt::Pair& to, std::size_t entry) {
        for (std::size_t f = 0; f < 2; ++f) {
            keep(to[f], tactical_sprite(assets, kArchive, entry, f, {}));
        }
    };
    keep(art->fonts, assets.fonts());
    keep(art->texts.names, assets.shown_tech_names());
    constexpr std::array kMessages{tm::arc_first,
                                   tm::arc_first + 1,
                                   tm::arc_first + 2,
                                   tm::arc_first + 3,
                                   tm::no_specials,
                                   tm::drive,
                                   tm::structure,
                                   tm::armour,
                                   tm::computer,
                                   tm::systems,
                                   tm::no_drive,
                                   tm::no_shields,
                                   tm::shields,
                                   tm::max_speed,
                                   tm::board_question,
                                   tm::planet_self_destruct,
                                   tm::self_destruct,
                                   tm::retreat_blocked,
                                   tm::retreat_no_drive,
                                   tm::board_already,
                                   tm::release_stasis,
                                   tm::board_monster,
                                   tm::board_planet,
                                   tm::board_own_ship,
                                   tm::board_captured,
                                   tm::board_range,
                                   tm::board_moving,
                                   tm::board_no_marines,
                                   tm::board_shield,
                                   tm::board_hard_shield,
                                   tm::retreat_no_speed,
                                   tm::target_cloaked,
                                   tm::turns,
                                   tm::officer,
                                   tm::remaining_speed,
                                   tm::stack_target,
                                   tm::missile,
                                   tm::missiles,
                                   tm::torpedo,
                                   tm::torpedoes,
                                   0x30,
                                   0x31,
                                   0x32,
                                   0x33,
                                   0x5C,
                                   0x5D,
                                   0x64,
                                   0x2A,
                                   0x2B,
                                   0x2C,
                                   0x2D,
                                   0x2E,
                                   0x2F,
                                   0x4C,
                                   0x5E,
                                   0x5F,
                                   0x60,
                                   0x61};  // the boarding boxes (tactical_boarding.cpp)
    for (const int n : kMessages) {
        constexpr int kPerArchive = 0x50;  // the first archive holds 80 messages, the second the rest
        keep(art->texts.messages[n],
             assets.language_message(n < kPerArchive ? "KENTEXT.LBX" : "KENTEXT1.LBX",
                                     static_cast<std::size_t>(n < kPerArchive ? n : n - kPerArchive)));
    }
    for (std::size_t k = 0; k < kTacticalButtonCount; ++k) {
        pair(art->buttons[k], kEntryButtons[k]);
    }
    pair(art->tabs[0], kEntryWeaponsTab);
    pair(art->tabs[1], kEntrySpecialsTab);
    pair(art->board_buttons[0], kEntryRaid);
    pair(art->board_buttons[1], kEntryCapture);
    pair(art->board_buttons[2], kEntryLess);
    pair(art->board_buttons[3], kEntryMore);
    for (std::size_t f = 0; f < art->warning.size(); ++f) {
        keep(art->warning[f], tactical_sprite(assets, kArchive, kEntryWarning, f, {}));
    }
    keep(art->warning_word, assets.sprite(kArchive, kEntryWarningWord));
    for (std::size_t k = 0; k < kDataColours * kRadarPlanetSizes; ++k) {  // in the defender's colours
        constexpr std::size_t kEntry = 0x37;
        constexpr std::int32_t kOwnColours = 0x50;
        TacticalSpriteChange change;
        change.from = kOwnColours;
        change.count = 16;
        change.shift = 0x60 - kOwnColours;
        art->radar_planets.emplace_back();
        keep(art->radar_planets.back(), tactical_sprite(assets, kArchive, kEntry + k, 0, change));
    }
    keep(art->options, load_tactical_options_art(assets));
    keep(art->portraits, load_battle_portrait_art(assets));
    keep(art->portrait, assets.sprite(kArchive, kEntryPortrait));
    keep(art->star, assets.sprite(kArchive, kEntryStar));
    keep(art->bar_line, assets.sprite(kArchive, kEntryBarLine));
    keep(art->bars, assets.sprite(kArchive, kEntryBars));
    keep(art->bar_lost, assets.sprite(kArchive, kEntryBarLost));
    keep(art->bar_full, assets.sprite(kArchive, kEntryBarFull));
    keep(art->bar_monster, assets.sprite(kArchive, kEntryBarMonster));
    keep(art->board_box, assets.sprite(kArchive, kEntryBoardBox));
    for (std::size_t side = 0; side < 2; ++side) {
        // Sixteen colours of a fighter picture become the ones of its side.
        constexpr std::int32_t kFighterColours = 0x50;
        TacticalSpriteChange change;
        change.from = kFighterColours;
        change.count = 16;
        change.shift = (side == 1 ? 32 + kTacticalDefenderShift : 32) - kFighterColours;
        for (std::size_t k = 0; k < kMissileTypes * kFacings; ++k) {
            auto& burning = art->missiles[side].emplace_back();
            const auto picture = assets.picture(kMissileArchive, k);
            burning.resize(picture ? (*picture)->frame_count : 1);
            for (std::size_t f = 0; f < burning.size(); ++f) {
                keep(burning.at(f), tactical_sprite(assets, kMissileArchive, k, f, {}));
            }
        }
        for (std::size_t k = 0; k < (kFighterTypes + 1) * kFacings; ++k) {
            auto& burning = (k < kFighterTypes * kFacings ? art->fighters : art->raiders)[side].emplace_back();
            burning.resize(3);
            for (std::size_t f = 0; f < burning.size(); ++f) {
                keep(burning.at(f), tactical_sprite(assets, kFighterArchive, k, f, change));
            }
        }
    }
    keep(art->notice, load_notice_box_art(assets));
    keep(art->confirm, load_confirm_box_art(assets));
    if (!error.empty()) {
        OPENMOO2_LOG_WARN("ui", "battle panel pictures not loaded: {}", error);
        return Unexpected<std::string>{error};
    }
    return std::shared_ptr<const TacticalPanelArt>{std::move(art)};
}

// What the ship window of the panel shows: name, crew stars, officer and the damage bars.
TacticalPanelShip tactical_panel_ship(const sim::TacticalState& state, int ship, const sim::DesignRules* design,
                                      const sim::CombatRules* combat) {
    const sim::RecordTable& S = state.combat.ships;
    TacticalPanelShip p;
    if (ship < 0 || ship >= state.combat.count || ship >= S.count()) {
        return p;
    }
    p.ship = ship;
    for (int k = 0; k < sf::owner && S.u8(ship, k) != 0; ++k) {
        p.name += static_cast<char>(S.u8(ship, k));
    }
    if (ship == 0) {
        p.bars = TacticalPanelShip::Bars::planet;
        p.upper_lost = kBarHalf;
        const int full = design != nullptr && combat != nullptr ? sim::planet_structure(state, *combat, *design) : 0;
        const bool defended = !sim::planet_garrison(state).defences.empty();
        p.lower_lost = !defended  ? kBarHalf
                       : full > 0 ? std::min(S.i16(0, sf::structure_damage) * kBarFull / full / 2, kBarHalf)
                                  : 0;
        return p;
    }
    p.stars = S.u8(ship, sf::crew_level);
    p.officer = S.i16(ship, sf::leader) >= 0;
    const int structure = S.i16(ship, sf::structure_max);
    const int damage = S.i16(ship, sf::structure_damage);
    if (sim::layout_of(state.combat.players).from_monsters(S.u8(ship, sf::original_owner))) {
        p.bars = TacticalPanelShip::Bars::monster;
        const int space = internal_space(S, ship, true);
        const int lost = space - internal_space(S, ship, false);
        p.upper_lost = lost > 0 && space > 0 ? std::min(lost * kBarFull / space / 2, kBarHalf) : -1;
        p.lower_lost = damage > 0 && structure > 0 ? std::min(damage * kBarFull / structure / 2, kBarHalf) : -1;
        return p;
    }
    if (damage > 0 && structure > 0) {
        p.structure_lost = std::clamp(damage * kBarHalf / structure, 2, kBarHalf);
    }
    const int space = internal_space(S, ship, true);
    const int space_lost = space - internal_space(S, ship, false);
    if (space_lost > 0 && space > 0) {
        p.systems_lost = std::clamp(space_lost * kBarHalf / space, 2, kBarHalf);
    }
    if (design != nullptr) {
        p.upper_lost = armour_covered(state.combat, ship, *design);
    }
    return p;
}

// The weapon list of a ship.
std::vector<TacticalPanelLine> tactical_weapon_lines(const sim::TacticalState& state, const sim::TacticalBattle* battle,
                                                     const sim::CombatRules& rules, const TacticalTexts& texts,
                                                     int ship, TacticalTarget target, bool mounts) {
    std::vector<TacticalPanelLine> out;
    for (int k = 0; k < 8; ++k) {
        if (state.combat.ships.i16(ship, sf::weapon(k, sf::w_id)) != 0) {
            out.push_back(weapon_line(state, battle, rules, texts, ship, k, target, mounts));
        }
    }
    return out;
}

// The list of its special systems.
std::vector<TacticalPanelLine> tactical_special_lines(const sim::TacticalState& state, const TacticalTexts& texts,
                                                      int ship) {
    const sim::RecordTable& S = state.combat.ships;
    std::vector<TacticalPanelLine> out;
    for (int id = 0; id < kSpecialCount; ++id) {
        if (!bit(S, ship, sf::specials, id)) {
            continue;
        }
        const int slot = static_cast<int>(out.size());
        TacticalPanelLine l;
        l.slot = id;
        l.row = slot;
        l.text = texts.name(kDesignNameSpecial + static_cast<std::size_t>(id));
        if (bit(S, ship, sf::damaged_specials, id)) {
            l.look = Look::off;
        } else if (slot >= 8 || S.u8(ship, kSpecialOn + slot) != 1) {
            l.look = Look::used;
        }
        out.push_back(std::move(l));
    }
    return out;
}

// Mounts of a slot that would fire now; 0 when nothing is left to fire.
int tactical_slot_shots(const sim::TacticalState& state, const sim::CombatRules& rules, int ship, int slot) {
    const sim::RecordTable& S = state.combat.ships;
    if (slot_spent(state, ship, slot, weapon_kind(rules, S.i16(ship, sf::weapon(slot, sf::w_id))))) {
        return 0;
    }
    const int shots = S.u8(ship, sf::weapon(slot, sf::w_shots));
    return shots == 0 ? S.u8(ship, sf::weapon(slot, sf::w_count)) : shots;
}

// Everything the panel shows for the current ship and what the pointer is on.
TacticalPanel tactical_panel(const sim::TacticalState& state, const sim::TacticalBattle* battle,
                             const sim::CombatRules& rules, const sim::DesignRules* design, const TacticalTexts& texts,
                             int cur, bool specials, TacticalTarget target) {
    TacticalPanel p;
    p.specials = specials;
    p.tab_specials = specials;
    const auto press = [&p](TacticalButton b, bool on) { p.pressed[static_cast<std::size_t>(b)] = on; };
    press(TacticalButton::auto_play, state.side_auto == 1);
    press(TacticalButton::scan, state.scan != 0);
    press(TacticalButton::board, state.boarding != 0);
    const sim::RecordTable& S = state.combat.ships;
    p.left = tactical_panel_ship(state, cur, design, &rules);
    if (p.left.ship < 0) {
        return p;
    }
    if (target.ship >= 0 && target.ship != cur && !target.list_only) {
        p.right = tactical_panel_ship(state, target.ship, design, &rules);
    }
    if (target.stack >= 0) {
        p.stack = panel_stack(state, rules, texts, target.stack);
    }
    p.lines = specials ? tactical_special_lines(state, texts, cur)
                       : tactical_weapon_lines(state, battle, rules, texts, cur, target);
    if (cur > 0) {
        const auto add = [&](int message, int value, int y) {
            p.systems.push_back({texts.message(message), std::to_string(value), y});
        };
        if (S.u8(cur, sf::drive) == 0) {
            p.systems.push_back({texts.message(tm::no_drive), {}, 4});
        } else {
            add(tm::drive, S.i16(cur, sf::drive_hp), 4);
        }
        if (S.u8(cur, sf::shield_type) == 0) {
            p.systems.push_back({texts.message(tm::no_shields), {}, 14});
        } else {
            add(tm::shields, S.i16(cur, sf::shield_hp), 14);
        }
        add(tm::computer, S.i16(cur, sf::computer_hp), 24);
        add(tm::structure, S.i16(cur, sf::structure_max) - S.i16(cur, sf::structure_damage), 34);
        add(tm::armour, S.i16(cur, sf::armour), 44);
        add(tm::max_speed, S.i16(cur, sf::speed), 0x40);
        add(tm::remaining_speed, S.i16(cur, sf::moves_left), 0x4B);
    }
    return p;
}

namespace {
// The cell in the corner of the battle's own view.
render::Point battle_corner(const sim::TacticalState& state) {
    return {state.view_x, state.view_y};
}

// Draws one stack on the map.
void draw_stack(Surface& surface, const TacticalPanelArt& art, const sim::TacticalState& state,
                const sim::RecordTable& K, const sim::CombatRules& rules, std::int32_t tick, int m, std::int32_t clock,
                render::Point corner) {
    const int weapon = K.i16(m, mf::weapon);
    const int kind = weapon_kind(rules, weapon);
    // Drawn as a whole or not at all, by the cell of its middle (0x3ce4f).
    const std::int32_t cell_x = K.i16(m, mf::x) / kTacticalCell - corner.x;
    const std::int32_t cell_y = K.i16(m, mf::y) / kTacticalCell - corner.y;
    const std::int32_t rows = (tactical_map_height(surface.height()) + kTacticalCell - 1) / kTacticalCell;
    // A cell cut at the right edge is shown and takes clicks, too (#2568); 640 columns have none.
    const std::int32_t columns = (surface.width() + kTacticalCell - 1) / kTacticalCell;
    if (cell_x < 0 || cell_x >= columns || cell_y < 0 || cell_y >= rows) {
        return;
    }
    const render::Point at{K.i16(m, mf::x) - corner.x * 20, K.i16(m, mf::y) - corner.y * 20};
    put_units(surface, art, state, K, kind, m, tick, at, clock);
    if (kind == 4) {
        fighter_sign(surface, state, K, m, at);
    }
}
}  // namespace

// All stacks on the map (without = the target whose attackers are drawn apart).
void draw_tactical_stacks(Surface& surface, const TacticalPanelArt& art, const sim::TacticalState& state,
                          const sim::CombatRules& rules, std::int32_t tick, int without, std::int32_t clock,
                          std::optional<render::Point> corner) {
    const sim::RecordTable& K = state.combat.stacks;
    for (int m = std::min(sim::kTacticalStacks, K.count()) - 1; m >= 0; --m) {
        if (K.i16(m, mf::weapon) > 0 && (without < 0 || K.i16(m, mf::target) != without)) {
            draw_stack(surface, art, state, K, rules, tick, m, clock, corner.value_or(battle_corner(state)));
        }
    }
}

// The fighters of one stack where it stands.
void draw_tactical_fighters(Surface& surface, const TacticalPanelArt& art, const sim::TacticalState& state,
                            const sim::RecordTable& stacks, std::int32_t tick, int stack,
                            std::optional<render::Point> corner) {
    const render::Point view = corner.value_or(battle_corner(state));
    const render::Point at{stacks.i16(stack, mf::x) - view.x * 20, stacks.i16(stack, mf::y) - view.y * 20};
    put_units(surface, art, state, stacks, 4, stack, tick, at);
    fighter_sign(surface, state, stacks, stack, at);
}

// The stacks that fly at one target.
void draw_tactical_attackers(Surface& surface, const TacticalPanelArt& art, const sim::TacticalState& state,
                             const sim::RecordTable& stacks, const sim::CombatRules& rules, std::int32_t tick,
                             int target, std::int32_t clock, std::optional<render::Point> corner) {
    for (int m = 0; m < std::min(sim::kTacticalStacks, stacks.count()); ++m) {
        if (stacks.i16(m, mf::weapon) > 0 && stacks.i16(m, mf::target) == target) {
            draw_stack(surface, art, state, stacks, rules, tick, m, clock, corner.value_or(battle_corner(state)));
        }
    }
}

namespace {

// A ship window: name, portrait, sign, damage bars, stars and officer. `fit_name`: the Remake.
void draw_panel_ship(Surface& surface, const TacticalPanelArt& art, const TacticalPanelShip& ship, std::int32_t x,
                     std::int32_t name_x, const sim::TacticalState& state, const sim::CombatRules& rules,
                     const TacticalPortrait& portrait, bool fit_name) {
    const auto& fonts = *art.fonts;
    render::TextStyle name = title_style(kTitleFont);
    std::int32_t name_down = 0;
    constexpr std::int32_t kNameWidth = 86;
    for (int space = 1; render::text_width(fonts, name, ship.name) > kNameWidth && space >= 0; --space) {
        name.hspace = space;  // a long name is squeezed into its window
    }
    if (fit_name && render::text_width(fonts, name, ship.name) > kNameWidth) {
        // Fourteen wide letters: Classic lets them run over the edge, the Remake takes the smaller font (#1871).
        name.font = kTitleFont - 1;
        name.hspace.reset();
        name = render::squeezed_style(fonts, name, ship.name, kNameWidth);
        name_down = (fonts.faces[kTitleFont].height - fonts.faces[name.font].height) / 2;
    }
    print_centred(surface, fonts, name, name_x, kTitleY + name_down, ship.name);
    const render::ClipRect window{x + 1, kPortraitY + 3, x + 88, kPortraitY + 0x4D};
    for (std::int32_t y = window.y1; y <= window.y2; ++y) {
        line(surface, {window.x1, y}, {window.x2, y}, 0);
    }
    put(surface, art.portrait, {window.x1, window.y1});
    if (const auto picture = portrait ? portrait(ship.ship) : nullptr; picture && art.portraits) {
        const sim::PlanetGarrison garrison = ship.ship == 0 ? sim::planet_garrison(state) : sim::PlanetGarrison{};
        draw_battle_portrait(surface, *art.portraits, *picture, state.combat.ships, ship.ship,
                             ship.ship == 0 ? &garrison : nullptr, {x, kPortraitY},
                             state.true_signs && ship.ship > 0
                                 ? std::optional{sim::combat_speed(state.combat, rules, ship.ship)}
                                 : std::nullopt);
    }
    // With `signs`: whose it is, in the lower right corner of its window.
    const int side = ship.ship == 0 ? state.combat.defender_player : state.combat.ships.u8(ship.ship, sf::owner);
    if (const auto colour = battle_side_colour(state, side)) {
        draw_battle_sign(surface, {window.x2 - kSignBox, window.y2 - kSignBox}, kSignBox, *colour);
    }
    using Bars = TacticalPanelShip::Bars;
    put(surface, art.bar_line, {x - 1, kPortraitY - 1});
    put(surface, art.bars, {x, kPortraitY + 0x4E});
    const auto lost = [&](std::int32_t x1, std::int32_t x2, std::int32_t y) {
        surface.set_clip({x1, 0, x2, kScreenSize.h - 1});
        put(surface, art.bar_lost, {x + 1, y});
        if (art.bar_lost) {
            draw_lost_bar(surface, {std::max(x1, x + 1), y, std::min(x2, x + art.bar_lost->size.w),
                                    y + art.bar_lost->size.h - 1});
        }
        surface.clear_clip();
    };
    constexpr std::int32_t kUpper = kPortraitY + 0x4F, kLower = kPortraitY + 0x55;
    const auto lost_ends = [&](int pixels, std::int32_t y) {
        if (pixels >= 0) {
            lost(0, x + 1 + pixels, y);
            lost(x + 0x58 - pixels, kScreenSize.w - 1, y);
        }
    };
    if (ship.bars == Bars::monster) {
        put(surface, art.bar_monster, {x + 1, kUpper});
        put(surface, art.bar_full, {x + 1, kLower});
        lost_ends(ship.lower_lost, kLower);  // before the upper one: they share a line
    }
    lost_ends(ship.upper_lost, kUpper);
    if (ship.bars == Bars::planet) {
        put(surface, art.bar_full, {x + 1, kLower});
        lost_ends(ship.lower_lost, kLower);  // the planet's loses its ends at once
    }
    if (ship.structure_lost > 0) {
        lost(x + 1, x + 1 + ship.structure_lost, kPortraitY + 0x55);
    }
    if (ship.systems_lost > 0) {
        lost(x + 0x58 - ship.systems_lost, x + 0x58, kPortraitY + 0x55);
    }
    for (int k = 0; k < ship.stars; ++k) {
        put(surface, art.star, {x + 1 + 11 * k, kPortraitY + 3});
    }
    if (ship.officer) {
        render::TextStyle s = title_style(kTitleFont);
        s.outline_style = 0;
        print_right(surface, fonts, s, x + 0x58, kPortraitY + 5, art.texts.message(tm::officer));
    }
}

// The window of a stack under the pointer.
void draw_panel_stack(Surface& surface, const TacticalPanelArt& art, const TacticalPanelStack& stack,
                      const sim::TacticalState& state, const sim::CombatRules& rules, std::int32_t tick) {
    const auto& fonts = *art.fonts;
    constexpr std::int32_t kX = 0x191, kY = 0x17B;
    const int weapon = state.combat.stacks.i16(stack.stack, mf::weapon);
    const int kind = weapon_kind(rules, weapon);
    for (std::int32_t y = kY; y <= 0x1D3; ++y) {
        line(surface, {kX, y}, {0x1E8, y}, 0);
    }
    put(surface, art.portrait, {kX, kY});
    put_units(surface, art, state, state.combat.stacks, kind, stack.stack, tick, {kX + 0x2C, kY + 0x2C});
    const render::TextStyle s = title_style(0);
    print_centred(surface, fonts, s, kX + 0x2B, kY + 2, stack.title);
    print_centred(surface, fonts, s, kX + 0x2B, kY + 0x51, stack.count);
}

// The colony on the radar: a small planet picture in the owner's colours by size, the smallest size as a blob. It
// pulses in its own turn.
void radar_planet(Surface& surface, const TacticalPanelArt& art, const sim::TacticalState& state, int pulse) {
    constexpr std::uint8_t kRamp = 0x60, kRampEnd = 0x6F;
    constexpr int kPlanetSize = 5, kColonyPlanet = 2;
    const sim::CombatState& c = state.combat;
    if (c.colony_slot < 0 || c.colony_slot >= c.colony_tab.count()) {
        return;
    }
    const int planet = c.colony_tab.u16(c.colony_slot, kColonyPlanet);
    const int side = c.defender_player;
    const auto side_colour = battle_side_colour(state, side);
    const bool empire = side_colour.has_value();
    // The pictures differ in shades of the side's own ramp only: a new colour can take any of them.
    const std::size_t colour = side_colour && !is_new_colour(*side_colour) ? *side_colour : 2U;
    const int size = !empire ? 2 : (planet < state.planets.count() ? state.planets.u8(planet, kPlanetSize) : 0);
    const render::Point at = radar_at(c.ships.u8(0, sf::grid_x), c.ships.u8(0, sf::grid_y));
    if (size == 0) {
        blip(surface, at.x, at.y, 4, kRamp + pulse);
    } else if (size <= static_cast<int>(kRadarPlanetSizes)) {
        const std::size_t k = colour * kRadarPlanetSizes + static_cast<std::size_t>(size) - 1;
        if (k < art.radar_planets.size() && art.radar_planets[k]) {
            render::Sprite picture = *art.radar_planets[k];
            for (std::uint8_t& v : picture.bytes) {
                v = v >= kRamp && v <= kRampEnd ? static_cast<std::uint8_t>(std::max(v - pulse, int{kRamp})) : v;
            }
            surface.draw(picture, {at.x - 7 + size, at.y - 7 + size});
        }
    }
}

// A ship on the radar, as a blob or with `signs` as a cross for foreign ships.
void radar_ship(Surface& surface, const sim::TacticalState& state, int i, int darker, int viewer) {
    const sim::RecordTable& S = state.combat.ships;
    const int hull = S.u8(i, sf::hull_class);
    const int ramp = S.u8(i, sf::owner) == (state.combat.attacker_player & 0xFF) ? 0x20 : 0x60;
    const int size = hull > 3 ? 5 : (hull == 0 ? 2 : (hull < 3 ? 3 : 4));
    const render::Point at = radar_at(S.u8(i, sf::grid_x), S.u8(i, sf::grid_y));
    if (!radar_crossed(viewer < 0 || S.u8(i, sf::owner) == viewer)) {
        blip(surface, at.x, at.y, size, ramp + darker);
        return;
    }
    constexpr int kBright = 9;  // the brightest of the ramp in a blob
    const std::int32_t cross = radar_cross_size(size);
    for (std::int32_t dy = 0; dy < cross; ++dy) {
        for (std::int32_t dx = 0; dx < cross; ++dx) {
            if (radar_cross_pixel(cross, dx, dy)) {
                dot(surface, at.x + dx, at.y + dy, ramp + darker + kBright);
            }
        }
    }
}

// The one whose turn it is, over everything else. `mark`: with the frame of a held pulse (#297).
void radar_current(Surface& surface, const TacticalPanelArt& art, const sim::TacticalState& state, int pulse,
                   int viewer, bool mark) {
    const sim::RecordTable& S = state.combat.ships;
    if (state.current < 0 || state.current >= S.count()) {
        return;
    }
    if (state.current == 0) {
        radar_planet(surface, art, state, pulse);
    } else {
        radar_ship(surface, state, state.current, pulse, viewer);
    }
    if (mark) {
        const int size = state.current == 0 ? 5 : std::clamp<int>(S.u8(state.current, sf::hull_class) + 2, 2, 5);
        draw_radar_current(surface, radar_at(S.u8(state.current, sf::grid_x), S.u8(state.current, sf::grid_y)), size);
    }
}

// The colony, the ships and the stacks. `pulse`: the current ship is that many colours darker and over everything else.
void radar_things(Surface& surface, const TacticalPanelArt& art, const sim::TacticalState& state,
                  std::optional<int> pulse, int viewer, bool mark_current) {
    const sim::RecordTable& S = state.combat.ships;
    radar_planet(surface, art, state, state.current == 0 ? pulse.value_or(0) : 0);
    for (int i = 1; i < state.combat.count && i < S.count(); ++i) {
        if (S.u8(i, sf::removed) == 0) {
            radar_ship(surface, state, i, 0, viewer);
        }
    }
    const sim::RecordTable& K = state.combat.stacks;
    for (int m = 0; m < sim::kTacticalStacks && m < K.count(); ++m) {
        if (K.i16(m, mf::weapon) > 0) {
            const render::Point at = radar_at(K.i16(m, mf::x) / 20, K.i16(m, mf::y) / 20);
            dot(surface, at.x, at.y, 0x1C);
        }
    }
    if (pulse) {
        radar_current(surface, art, state, *pulse, viewer, mark_current);
    }
}

// The radar with the pulse of the current ship and the frame of the view.
void draw_radar(Surface& surface, const TacticalPanelArt& art, const TacticalPanel& panel,
                const sim::TacticalState& state, std::int32_t tick, const TacticalRadarNow& now) {
    constexpr std::array<int, 4> kPulse{0, 2, 5, 2};  // the current ship's blob pulses
    const auto pulse_of = [&](std::int32_t t) {       // held, the frame round it says which ship it is
        return access_look().calm ? 0 : kPulse[static_cast<std::size_t>(t / 2 % 4)];
    };
    if (now.state == nullptr) {
        radar_things(surface, art, state, pulse_of(tick), panel.viewer, true);
    } else {  // things keep their places from when the panel was made, but what is drawn now
        radar_things(surface, art, state, now.pulse_kept ? pulse_of(*now.pulse_kept) : 0, panel.viewer, false);
        if (now.still != nullptr) {
            const bool everything = now.still->step_word == 2 && tactical_human_ship(*now.still);
            const auto kept = now.pulse_kept && !everything ? std::optional{pulse_of(*now.pulse_kept)} : std::nullopt;
            radar_things(surface, art, *now.still, kept, panel.viewer, false);
        }
        if (now.all) {
            radar_things(surface, art, *now.state, std::nullopt, panel.viewer, false);
        }
        if (!now.all || access_look().calm) {  // held, the frame would else go out for these pictures
            radar_current(surface, art, *now.state, pulse_of(tick), panel.viewer, true);
        }
    }
    // The view: four corners.
    constexpr std::uint8_t kFrame = 0x8A;
    constexpr std::int32_t kArm = 7;
    const std::int32_t frame_w = panel.view_cells.w * 3 / 2 + 2, frame_h = panel.view_cells.h * 3 / 2 + 2;  // 50, 29
    const render::Point view = panel.view.value_or(battle_corner(state));
    const render::Point a{0x1F3 + view.x * 3 / 2, 0x16B + view.y * 3 / 2};
    for (const std::int32_t y : {a.y, a.y + frame_h}) {
        line(surface, {a.x, y}, {a.x + kArm, y}, kFrame);
        line(surface, {a.x + frame_w - kArm, y}, {a.x + frame_w, y}, kFrame);
    }
    for (const std::int32_t x : {a.x, a.x + frame_w}) {
        line(surface, {x, a.y}, {x, a.y + kArm}, kFrame);
        line(surface, {x, a.y + frame_h - kArm}, {x, a.y + frame_h}, kFrame);
    }
}

}  // namespace

// The current ship belongs to a human player.
bool tactical_human_ship(const sim::TacticalState& state) {
    constexpr int kHuman = 0x64;
    const int ship = state.current;
    if (ship < 0 || ship >= state.combat.count) {
        return false;
    }
    const int owner = state.combat.ships.u8(ship, sf::owner);
    return sim::layout_of(state.combat.players).empire(owner) &&
           state.combat.players.u8(owner, sim::pf::control) == kHuman;
}

// The computer moves this ship: not a human's, or the side is on AUTO.
bool tactical_computer_plays(const sim::TacticalState& state, int ship) {
    constexpr int kHuman = 0x64;
    const int owner = state.combat.ships.u8(ship, sf::owner);
    const bool human = sim::layout_of(state.combat.players).empire(owner) &&
                       state.combat.players.u8(owner, sim::pf::control) == kHuman;
    return !human || state.side_auto == 1;
}

// The window of the ship under the pointer, in the place of the systems.
void draw_tactical_target(Surface& surface, const TacticalPanelArt& art, const TacticalPanelShip& ship,
                          const sim::TacticalState& state, const sim::CombatRules& rules,
                          const TacticalPortrait& portrait, bool fit_name) {
    draw_panel_ship(surface, art, ship, kRightX, kTitleX, state, rules, portrait, fit_name);
}

// The window of a stack in the same place.
void draw_tactical_stack(Surface& surface, const TacticalPanelArt& art, const TacticalPanelStack& stack,
                         const sim::TacticalState& state, const sim::CombatRules& rules, std::int32_t tick) {
    draw_panel_stack(surface, art, stack, state, rules, tick);
}

BattleMark tactical_line_mark(const TacticalPanelLine& l) noexcept {
    if (l.look == Look::off || l.count_look == Look::off) {
        return BattleMark::out;
    }
    if (l.look == Look::used || l.count_look == Look::used) {
        return BattleMark::used;
    }
    return l.look == Look::lit ? BattleMark::reaches : BattleMark::none;
}

// Draws the bottom panel: tabs, pressed buttons, radar or warning, ship windows, list and systems.
void draw_tactical_panel(Surface& surface, const TacticalPanelArt& art, const TacticalPanel& panel,
                         const sim::TacticalState& state, const sim::CombatRules& rules, std::int32_t tick,
                         const TacticalPortrait& portrait, const TacticalRadarNow& radar_now) {
    const auto& fonts = *art.fonts;
    for (std::size_t k = 0; panel.tabs && k < art.tabs.size(); ++k) {
        put(surface, art.tabs[k][(k == 1) == panel.tab_specials ? 1 : 0], kTacticalTabs[k]);
    }
    for (std::size_t k = 0; k < kTacticalButtonCount; ++k) {
        if (panel.pressed[k]) {
            put(surface, art.buttons[k][1], kTacticalButtons[k].at);
        }
    }
    // Only a ship of a human player has the warning, a monster's turn keeps the radar (0x2fd2e).
    if (state.step_word == 1 && tactical_human_ship(state)) {
        const std::size_t frame = access_look().calm ? 0 : static_cast<std::size_t>(tick / 4) % art.warning.size();
        put(surface, art.warning[frame], {500, 0x16B});
        put(surface, art.warning_word, {0x211, 0x197});
    } else {
        draw_radar(surface, art, panel, state, tick, radar_now);
    }
    if (panel.left.ship < 0) {
        if (!panel.instead.empty()) {
            print_centred(surface, fonts, title_style(kTitleFont), kNameX, kTitleY, panel.instead);
        }
        return;
    }
    draw_panel_ship(surface, art, panel.left, kLeftX, kNameX, state, rules, portrait, panel.shorten_names);
    for (const TacticalPanelLine& l : panel.lines) {
        const std::int32_t y = kListY + l.row * kTacticalRowH;
        const render::TextStyle s = shown_style(surface, l.look);
        if (!l.count.empty()) {
            print_right(surface, fonts, shown_style(surface, l.count_look), kCountRight, y, l.count);
        }
        const int left = panel.specials ? kSpecialX : kWeaponX;
        std::string text = l.text;
        if (panel.shorten_names && render::text_width(fonts, s, text) > kTacticalList.x2 - left) {
            // The name gives way, so that the arc or the ammunition behind it stays.
            const std::size_t end = l.name_end == 0 ? l.text.size() : std::min(l.name_end, l.text.size());
            std::string name = l.text.substr(0, end);
            const std::string rest = l.text.substr(end);
            while (!name.empty() && render::text_width(fonts, s, name + "..." + rest) > kTacticalList.x2 - left) {
                name.pop_back();
            }
            text = name + "..." + rest;
        }
        print(surface, fonts, s, left, y, text);
        if (l.shut) {
            strike(surface, s, kCountRight + 1 - render::text_width(fonts, s, l.count),
                   std::min(kWeaponX + render::text_width(fonts, s, text), kTacticalList.x2), y);
        }
        const Look told = l.count_look == Look::off ? Look::off : l.look;
        draw_battle_mark(surface, {kTacticalList.x1 + 1, y + 1}, tactical_line_mark(l),
                         shown_style(surface, told).colours[1]);
    }
    if (panel.specials && panel.lines.empty()) {
        print_centred(surface, fonts, title_style(kTitleFont), 0xBB, 0x1A2, art.texts.message(tm::no_specials));
    }
    if (panel.right.ship >= 0) {
        draw_tactical_target(surface, art, panel.right, state, rules, portrait, panel.shorten_names);
        return;
    }
    if (panel.stack.stack >= 0) {
        draw_panel_stack(surface, art, panel.stack, state, rules, tick);
        return;
    }
    if (panel.systems.empty()) {
        return;
    }
    print_centred(surface, fonts, title_style(kTitleFont), kTitleX, kTitleY, art.texts.message(tm::systems));
    const render::TextStyle s = title_style(kListFont);
    for (const TacticalPanel::System& system : panel.systems) {
        print(surface, fonts, s, kSystemsX + 4, kSystemsY + system.y, system.label);
        print_right(surface, fonts, s, kValueRight, kSystemsY + system.y, system.value);
    }
}

// ---- the boarding popup --------------------------------------------------------------------------------------------
namespace {
constexpr render::Point kBoardAt{0x96, 100};
constexpr render::Rect kSlider{0xBB, 0xF9, 0xCF, 0x0D}, kSliderField{0xBB, 0xF9, 0xD0, 0x0E};
constexpr std::int32_t kSliderTop = 0xFD, kSliderBottom = 0x107;
constexpr std::uint8_t kSliderColour = 0xC1;
enum BoardField : std::uint8_t { raid, capture, less, more };
constexpr std::array<render::Rect, 4> kBoardFields{{
    {0xA3, 0x111, 63, 20},
    {0x159, 0x111, 79, 16},
    {0xA4, 0xFD, 19, 11},
    {0x196, 0xFD, 20, 11},
}};
}  // namespace

TacticalBoardScreen::TacticalBoardScreen(std::shared_ptr<const TacticalPanelArt> art, int max, Answer answer)
    : art_(std::move(art)), max_(std::max(max, 0)), value_(max_), answer_(std::move(answer)) {}

// Arrows and the slider pick the number of marines; RAID or CAPTURE answers, Escape leaves.
Transition TacticalBoardScreen::handle(const InputEvent& event) {
    if (event.type == InputEvent::Type::key_down) {
        if (event.key == Key::left) {
            value_ = std::max(value_ - 1, 0);
        } else if (event.key == Key::right) {
            value_ = std::min(value_ + 1, max_);
        }
        OPENMOO2_LOG_DEBUG("ui", "boarding popup: key {}, {} marines picked", static_cast<int>(event.key), value_);
        return event.key == Key::escape ? Transition::pop() : Transition::stay();
    }
    if (event.type == InputEvent::Type::mouse_up && event.button == MouseButton::left) {
        sliding_ = false;
    }
    const bool pressed = event.type == InputEvent::Type::mouse_down && event.button == MouseButton::left;
    if (!pressed && !(event.type == InputEvent::Type::mouse_move && sliding_)) {
        return Transition::stay();
    }
    if (kSliderField.contains(event.pos)) {  // the slider follows the pointer while the mouse button is held
        sliding_ = true;
        value_ = std::clamp((event.pos.x - kSlider.x) * (max_ + 1) / kSlider.w, 0, max_);
        return Transition::stay();
    }
    if (!pressed) {
        return Transition::stay();
    }
    if (kBoardFields[less].contains(event.pos)) {
        value_ = std::max(value_ - 1, 0);
    } else if (kBoardFields[more].contains(event.pos)) {
        value_ = std::min(value_ + 1, max_);
    } else if (kBoardFields[raid].contains(event.pos) || kBoardFields[capture].contains(event.pos)) {
        OPENMOO2_LOG_DEBUG("ui", "boarding popup: {} with {} marines",
                           kBoardFields[capture].contains(event.pos) ? "capture" : "raid", value_);
        if (answer_) {
            answer_(kBoardFields[capture].contains(event.pos), value_);
        }
        return Transition::pop();
    }
    return Transition::stay();
}

MarkFields TacticalBoardScreen::mark_fields() const {
    MarkFields out;
    out.at_once = true;
    out.begin_area();
    out.add_step(kBoardFields[less]);
    out.add_step(kBoardFields[more]);
    out.areas.back().first = out.first = 1;  // all of them are chosen: one more is none
    out.begin_area();
    out.add_button(kBoardFields[raid]);
    out.add_button(kBoardFields[capture]);
    return out;
}

bool TacticalBoardScreen::walk_mark(MarkStep step) {
    const auto on = [this](BoardField f) { return marked_name() == MarkFields::button_name(kBoardFields[f]); };
    const auto go = [this](BoardField f) {  // in the order of mark_fields()
        constexpr std::array<std::size_t, 4> kPlace{2, 3, 0, 1};
        set_marked(kPlace[f], MarkFields::button_name(kBoardFields[f]), kBoardFields[f]);
    };
    const bool number = on(less) || on(more);
    if (step == MarkStep::up || step == MarkStep::down) {
        go(number ? (on(less) ? raid : capture) : on(raid) ? less : more);
        return true;
    }
    if (!number) {
        return false;
    }
    value_ = std::clamp(value_ + (step == MarkStep::left ? -1 : 1), 0, max_);
    go(step == MarkStep::left ? less : more);
    return true;
}

bool TacticalBoardScreen::drag_from(render::Point press) const {
    return kSliderField.contains(press);
}

PressUse TacticalBoardScreen::press_use(render::Point at, MouseButton button) const {
    const bool on_bar = button == MouseButton::left && kSliderField.contains(at);
    return on_bar ? PressUse::follows : PressUse::waits;
}

std::vector<HeldButton> TacticalBoardScreen::held_buttons() const {
    std::vector<HeldButton> out;
    for (std::size_t k = 0; k < kBoardFields.size(); ++k) {
        const render::Rect& f = kBoardFields[k];
        out.push_back({.field = f, .picture = art_->board_buttons[k][1].get(), .at = {f.x, f.y}});
    }
    return out;
}

void TacticalBoardScreen::draw(Surface& surface) {
    surface.clear_clip();
    put(surface, art_->board_box, kBoardAt);
    const auto& fonts = *art_->fonts;
    render::TextStyle s = title_style(kTitleFont);
    s.outline_style = 0;
    constexpr std::int32_t kPitch = 13, kTextWidth = 0x106, kNumberY = 0xE7;
    render::TextStyle question =
        s;  // its blanks are two pixels wider than those of other wrapped texts, the middle half a pixel on
    question.space_width = fonts.faces[kTitleFont].advance[static_cast<std::uint8_t>(' ')] + 2;
    draw_wrapped_text(surface, fonts, question, {0xA5, 0x99}, kTextWidth, kPitch,
                      art_->texts.message(tm::board_question), TextAlign::centred);
    print_centred(surface, fonts, s, 0xB6, kNumberY, "0");
    print_centred(surface, fonts, s, 0x128, kNumberY, std::to_string(value_));
    print_centred(surface, fonts, s, 0x198, kNumberY, std::to_string(max_));
    // The bar begins a pixel before its field and ends with a black column (0x34f5f).
    constexpr std::int32_t kBarX = 0xBA, kBarW = 0xD8;
    const std::int32_t end = kBarX + (max_ > 0 ? value_ * kBarW / max_ : 0);
    for (std::int32_t y = kSliderTop; y <= kSliderBottom; ++y) {
        if (end > kBarX) {
            line(surface, {kBarX, y}, {end - 1, y}, kSliderColour);
        }
        line(surface, {end, y}, {end, y}, 0);
    }
    for (std::size_t k = 0; k < kBoardFields.size(); ++k) {
        put(surface, art_->board_buttons[k][0], {kBoardFields[k].x, kBoardFields[k].y});
    }
}

}  // namespace openmoo2::ui
