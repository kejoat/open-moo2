// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/battle_light.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <format>
#include <tuple>

#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/colour_finder.hpp"
#include "openmoo2/ui/tactical_screen.hpp"

namespace openmoo2::ui {
namespace {

namespace sf = sim::sf;
namespace mf = sim::mf;
using What = BattleAim::What;

constexpr render::Rect kField{0, 0, sim::kTacticalGridW, sim::kTacticalGridH};

bool known(const sim::TacticalState& s, int ship) noexcept {
    return ship >= 0 && ship < s.combat.count && ship < s.combat.ships.count();
}

// What the battle's grid of moves has in a cell.
int grid_at(const sim::TacticalState& s, render::Point cell) {
    return kField.contains(cell)
               ? s.grid[static_cast<std::size_t>(cell.x) * sim::kTacticalGridH + static_cast<std::size_t>(cell.y)]
               : sim::kGridEmpty;
}

render::Point ship_cell(const sim::TacticalState& s, int ship) {
    return {s.combat.ships.u8(ship, sf::grid_x), s.combat.ships.u8(ship, sf::grid_y)};
}

bool stack_flies(const sim::TacticalState& s, int stack) {
    const sim::RecordTable& K = s.combat.stacks;
    return stack >= 0 && stack < std::min(sim::kTacticalStacks, K.count()) && K.i16(stack, mf::weapon) > 0;
}

render::Point stack_cell(const sim::TacticalState& s, int stack) {
    const sim::RecordTable& K = s.combat.stacks;
    return {std::clamp(K.i16(stack, mf::x) / kTacticalCell, 0, sim::kTacticalGridW - 1),
            std::clamp(K.i16(stack, mf::y) / kTacticalCell, 0, sim::kTacticalGridH - 1)};
}

// The ship seen in a cell, -1 = none.
int ship_in(const sim::TacticalState& s, render::Point cell, const BattleHidden& hidden) {
    const int v = grid_at(s, cell);
    return known(s, v) && s.combat.ships.u8(v, sf::removed) == 0 && !(hidden && hidden(v)) ? v : -1;
}

// Not a side of the ship whose turn it is.
bool enemy(const sim::TacticalState& s, int owner) {
    return known(s, s.current) && owner != s.combat.ships.u8(s.current, sf::owner);
}

int squared(render::Point a, render::Point b) noexcept {
    return (a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y);
}

}  // namespace

render::Rect battle_ship_cells(const sim::TacticalState& state, int ship) {
    const sim::CombatState& c = state.combat;
    if (ship < 0 || ship >= c.ships.count()) {
        return {};
    }
    const render::Point at = ship_cell(state, ship);
    if (ship > 0) {
        const int hull = c.ships.u8(ship, sf::hull_class);
        const std::int32_t size = hull == 0 ? 1 : hull < 3 ? 2 : 3;
        return {at.x, at.y, size, size};
    }
    constexpr std::array<std::int32_t, 5> kPlanet{3, 4, 6, 7, 8};
    constexpr int kOfColony = 2, kSize = 5;  // bytes of the two records
    std::size_t size = 2;
    if (c.colony_slot >= 0 && c.colony_slot < c.colony_tab.count()) {
        const int planet = c.colony_tab.u16(c.colony_slot, kOfColony);
        size = planet < state.planets.count() ? static_cast<std::size_t>(state.planets.u8(planet, kSize)) : size;
    }
    const std::int32_t cells = kPlanet.at(std::min(size, kPlanet.size() - 1));
    return {at.x, at.y, cells, cells};
}

bool battle_picks_ships(const sim::TacticalState& state) noexcept {
    return state.scan + state.boarding != 0;
}

BattleLight battle_light_on(const sim::TacticalState& state, int ship) {
    const render::Rect cells = battle_ship_cells(state, ship);
    const render::Point middle{std::clamp(cells.x + cells.w / 2, 0, sim::kTacticalGridW - 1),
                               std::clamp(cells.y + cells.h / 2, 0, sim::kTacticalGridH - 1)};
    return {middle, ship == state.current && !battle_picks_ships(state) ? -1 : ship, -1};
}

BattleLight battle_light_at(const sim::TacticalState& state, render::Point cell, const BattleHidden& hidden) {
    BattleLight light{cell, -1, -1};
    if (const BattleAim aim = battle_aim(state, light, hidden); aim.what == What::ship) {
        light.ship = aim.index;
    }
    return light;
}

BattleAim battle_aim(const sim::TacticalState& state, const BattleLight& light, const BattleHidden& hidden) {
    if (stack_flies(state, light.stack)) {
        const render::Point at = stack_cell(state, light.stack);
        return {What::stack, light.stack, at, {at.x, at.y, 1, 1}};
    }
    // The cell a ship flies to is its top left one; the light holds a larger ship at its middle, as the pointer does.
    const bool flies = known(state, state.current) && !battle_picks_ships(state);
    const std::int32_t size = flies && state.current > 0 ? battle_ship_cells(state, state.current).w : 1;
    const render::Point to{light.cell.x - size / 2, light.cell.y - size / 2};
    if (flies) {
        if (battle_light_on(state, state.current).cell == light.cell) {
            return {What::own, state.current, to, battle_ship_cells(state, state.current)};
        }
        if (grid_at(state, to) == sim::kGridLegal) {
            return {What::move, -1, to, {to.x, to.y, size, size}};
        }
    }
    if (const int ship = ship_in(state, light.cell, hidden); ship >= 0) {
        const What what = flies && ship == state.current ? What::own : What::ship;
        return {what, ship, ship_cell(state, ship), battle_ship_cells(state, ship)};
    }
    return {What::nothing, -1, to, render::intersect({to.x, to.y, size, size}, kField)};
}

namespace {

// A stack of the enemy that a press would shoot at.
bool stack_is_target(const sim::TacticalBattle& battle, const sim::TacticalState& state, int stack) {
    return !battle_picks_ships(state) && stack_flies(state, stack) &&
           enemy(state, state.combat.stacks.i16(stack, mf::owner)) && battle_weapons_reach(battle, stack, true) > 0;
}

}  // namespace

std::optional<BattleLight> battle_light_now(const sim::TacticalBattle& battle, const sim::TacticalState& state,
                                            const BattleLight& light, const BattleHidden& hidden) {
    BattleLight now = light;
    if (light.stack >= 0) {
        if (battle_picks_ships(state) || !stack_flies(state, light.stack)) {
            return std::nullopt;
        }
        if (stack_is_target(battle, state, light.stack)) {
            return BattleLight{stack_cell(state, light.stack), -1, light.stack};
        }
        now.stack = -1;  // the cell stays, wherever the stack flies on
    }
    const BattleAim aim = battle_aim(state, now, hidden);
    const int on = aim.what == What::ship ? aim.index : -1;
    return on == now.ship ? std::optional{now} : std::nullopt;
}

std::optional<BattleLight> battle_light_step(const sim::TacticalBattle& battle, const sim::TacticalState& state,
                                             const BattleLight& light, render::Point by, const BattleHidden& hidden) {
    if (by == render::Point{}) {
        return std::nullopt;
    }
    const BattleAim from = battle_aim(state, light, hidden);
    for (render::Point cell{light.cell.x + by.x, light.cell.y + by.y}; kField.contains(cell);
         cell = {cell.x + by.x, cell.y + by.y}) {
        BattleLight next = battle_light_at(state, cell, hidden);
        const BattleAim aim = battle_aim(state, next, hidden);
        if (aim.what == from.what && aim.index == from.index && aim.cells == from.cells) {
            continue;  // still the same ship
        }
        for (int k = 0; aim.what != What::ship && k < sim::kTacticalStacks; ++k) {
            if (stack_flies(state, k) && stack_cell(state, k) == cell && stack_is_target(battle, state, k)) {
                next.stack = k;
                break;
            }
        }
        return next;
    }
    return std::nullopt;
}

std::vector<BattleLight> battle_light_enemies(const sim::TacticalBattle& battle, const sim::TacticalState& state,
                                              const BattleHidden& hidden) {
    if (!known(state, state.current)) {
        return {};
    }
    const render::Point own = battle_light_on(state, state.current).cell;
    struct Entry {
        bool stack = false;  // these stand behind the ships
        int away = 0;
        int number = 0;
        BattleLight light{};
    };
    std::vector<Entry> found;
    for (int i = 0; i < state.combat.count && i < state.combat.ships.count(); ++i) {
        if (state.combat.ships.u8(i, sf::removed) != 0 || !enemy(state, state.combat.ships.u8(i, sf::owner)) ||
            (hidden && hidden(i))) {
            continue;
        }
        if (const BattleLight light = battle_light_on(state, i); battle_light_now(battle, state, light, hidden)) {
            found.push_back({false, squared(light.cell, own), i, light});
        }
    }
    for (int k = 0; k < sim::kTacticalStacks; ++k) {
        if (stack_is_target(battle, state, k)) {
            const render::Point at = stack_cell(state, k);
            found.push_back({true, squared(at, own), k, BattleLight{at, -1, k}});
        }
    }
    std::ranges::sort(found, [](const Entry& a, const Entry& b) {
        return std::tie(a.stack, a.away, a.number) < std::tie(b.stack, b.away, b.number);
    });
    std::vector<BattleLight> out;
    out.reserve(found.size());
    for (const Entry& e : found) {
        out.push_back(e.light);
    }
    return out;
}

std::optional<BattleLight> battle_light_next(const std::vector<BattleLight>& enemies, const BattleLight& light,
                                             bool back) {
    if (enemies.empty()) {
        return std::nullopt;
    }
    const auto at = std::ranges::find_if(enemies, [&light](const BattleLight& e) {
        return light.stack >= 0 ? e.stack == light.stack : light.ship >= 0 && e.ship == light.ship;
    });
    if (at == enemies.end()) {
        return back ? enemies.back() : enemies.front();
    }
    const auto number = static_cast<std::size_t>(at - enemies.begin());
    return enemies[(number + (back ? enemies.size() - 1 : std::size_t{1})) % enemies.size()];
}

int battle_weapons_reach(const sim::TacticalBattle& battle, int target, bool stack) {
    int out = 0;
    for (int k = 0; k < 8; ++k) {
        out += battle.slot_would_fire(k, target, stack) ? 1 : 0;
    }
    return out;
}

// ---- words ---------------------------------------------------------------------------------------------------------
namespace {

// What a volley at a record or a stack would do.
std::string fire_words(const sim::TacticalBattle& battle, const sim::TacticalState& state, int target, bool stack,
                       bool german) {
    const int weapons = battle_weapons_reach(battle, target, stack);
    // It goes off before the guns, whatever is switched on.
    const bool energy = !stack && battle.energy_would_go(state.current, target);
    if (energy && weapons == 0) {
        return german ? "gespeicherte Ladung abgeben" : "release the stored energy";
    }
    if (energy) {
        return german ? std::format("feuern: Ladung und {} {}", weapons, weapons == 1 ? "Waffe" : "Waffen")
                      : std::format("fire: energy and {} {}", weapons, weapons == 1 ? "weapon" : "weapons");
    }
    if (weapons == 0) {
        for (int k = 0; k < 8; ++k) {  // one would, but it has fired already
            if (state.combat.ships.i16(state.current, sf::weapon(k, sf::w_id)) != 0 &&
                battle.slot_bears(k, target, stack)) {
                return german ? "kein Schuss mehr übrig" : "no shot left";
            }
        }
        int off = 0;   // those that would reach, but are switched off
        int held = 0;  // or held for one volley
        bool empty = false;
        for (int k = 0; k < 8; ++k) {
            if (!battle.slot_reaches(state.current, k, target, stack)) {
                continue;
            }
            if (!battle.slot_has_shot(k)) {
                empty = true;  // switched on it would not fire either
            } else {
                ++(state.combat.ships.i8(state.current, sf::weapon(k, sf::w_state)) == 0 ? held : off);
            }
        }
        if (held > 0) {
            return german ? "setzt eine Salve aus" : "held for one volley";
        }
        if (off == 1) {
            return german ? "Waffe ausgeschaltet" : "weapon switched off";
        }
        if (off > 1) {
            return german ? "Waffen ausgeschaltet" : "weapons switched off";
        }
        if (empty) {
            return german ? "kein Schuss mehr übrig" : "no shot left";
        }
        return german ? "keine Waffe reicht hin" : "no weapon reaches";
    }
    if (weapons == 1) {
        return german ? "feuern: 1 Waffe reicht hin" : "fire: 1 weapon reaches";
    }
    return german ? std::format("feuern: {} Waffen reichen hin", weapons)
                  : std::format("fire: {} weapons reach", weapons);
}

std::string ship_words(const sim::TacticalBattle& battle, const sim::TacticalState& state, int ship, bool german) {
    using Kind = sim::TacticalOrder::Kind;
    using Refusal = sim::TacticalRefusal;
    if (state.scan != 0) {
        return german ? "dieses Schiff scannen" : "scan this ship";
    }
    if (state.boarding != 0) {
        if (battle.order_check({Kind::capture, ship, 0}) != Refusal::none) {
            return german ? "kann nicht geentert werden" : "cannot be boarded";
        }
        if (battle.boarders_max() == 1) {
            return german ? "entern: 1 Soldat" : "board: 1 marine";
        }
        return german ? std::format("entern: bis zu {} Soldaten", battle.boarders_max())
                      : std::format("board: up to {} marines", battle.boarders_max());
    }
    if (!enemy(state, state.combat.ships.u8(ship, sf::owner))) {
        const bool takes = battle.order_check({Kind::select, ship}) == Refusal::none;
        return takes ? (german ? "dieses Schiff nehmen" : "take this ship")
                     : (german ? "dein Schiff, nicht am Zug" : "your ship, not its turn");
    }
    const Refusal refusal = battle.order_check({Kind::fire_ship, ship});
    if (refusal == Refusal::target_in_stasis) {
        return german ? "eingefroren: befreien?" : "frozen: release it?";
    }
    if (refusal == Refusal::target_cloaked) {
        return german ? "getarnt: kein Schuss" : "cloaked: no shot";
    }
    return fire_words(battle, state, ship, false, german);
}

}  // namespace

std::string battle_light_words(const sim::TacticalBattle& battle, const sim::TacticalState& state, const BattleAim& aim,
                               Language language) {
    const bool german = language == Language::german;
    switch (aim.what) {
        case What::own:
            if (aim.index == 0) {
                return german ? "dein Planet. Bild ab: nächster Gegner" : "your planet. Page Down: next enemy";
            }
            return german ? "dein Schiff. Bild ab: nächster Gegner" : "your ship. Page Down: next enemy";
        case What::move: {
            const int cost = battle.move_cost(state.current, aim.to.x, aim.to.y);
            const int left = state.combat.ships.i16(state.current, sf::moves_left);
            if (cost > left) {  // it can jump
                return german ? "hierher springen" : "jump here";
            }
            return german ? std::format("hierher fliegen: {} von {}", cost, left)
                          : std::format("fly here: {} of {}", cost, left);
        }
        case What::ship:
            return ship_words(battle, state, aim.index, german);
        case What::stack:
            return fire_words(battle, state, aim.index, true, german);
        case What::nothing:
            break;
    }
    if (battle_picks_ships(state)) {
        return german ? "ein Schiff wählen" : "choose a ship";
    }
    return german ? "nicht erreichbar" : "out of reach";
}

void draw_battle_light_words(Surface& surface, const render::FontSet& fonts, const std::string& utf8,
                             const render::Rect& lit, std::int32_t bottom, std::optional<render::Point> from) {
    constexpr std::size_t kSmall = 1, kLarge = 3;
    constexpr std::int32_t kGap = 8, kEdge = 2;
    constexpr formats::Vga6 kWords{52, 57, 63}, kHalf{26, 28, 32}, kWay{40, 52, 63};
    const ColourFinder finder(surface.palette());
    surface.clear_clip();
    const render::Point middle{lit.x + lit.w / 2, lit.y + lit.h / 2};
    if (from) {  // the dots have the same distance on every way, and none lies under the light
        constexpr std::int32_t kApart = 6;
        const std::int32_t dx = middle.x - from->x, dy = middle.y - from->y;
        const std::int32_t dots = std::max(std::abs(dx), std::abs(dy)) / kApart;
        const std::uint8_t colour = finder.closest(kWay);
        for (std::int32_t k = 1; k < dots; ++k) {
            const render::Point at{from->x + dx * k / dots, from->y + dy * k / dots};
            for (const render::Point p : {at, render::Point{at.x + 1, at.y}}) {
                if (p.x >= 0 && p.x < surface.width() && p.y >= 0 && p.y < bottom && !lit.contains(p)) {
                    surface.pixels().put(p, colour);
                }
            }
        }
    }
    const std::string text = render::utf8_to_font_text(utf8);
    render::TextStyle style;
    style.font = access_look().large_boxes ? kLarge : kSmall;
    style.colours.fill(finder.closest(kWords));
    style.colours[0] = finder.closest(kHalf);
    style.outline_style = 4;  // a black line around the letters: a ship may be behind them
    style.outline_colour = 0;
    const render::Size size{render::text_width(fonts, style, text), fonts.faces[style.font].height};
    render::Point at{lit.x + lit.w + kGap, middle.y - size.h / 2};
    if (at.x + size.w + kEdge > surface.width()) {
        at.x = lit.x - kGap - size.w;
    }
    if (at.x < kEdge) {  // no room at either side: above or below it
        at.x = std::clamp(middle.x - size.w / 2, kEdge, std::max(surface.width() - size.w - kEdge, kEdge));
        at.y = lit.y - kGap - size.h >= kEdge ? lit.y - kGap - size.h : lit.y + lit.h + kGap;
    }
    at.y = std::clamp(at.y, kEdge, std::max(bottom - size.h - kEdge, kEdge));
    render::draw_text(surface.pixels(), fonts, style, at, text, nullptr);
}

}  // namespace openmoo2::ui
