// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The two places of a battle that flash the most (#2438, #2498), for the measurement and for the test of the switch
// "Epilepsy friendly": the shield of a planet under fire without a pause, and large ships caught in burning webs. Both
// are made from recorded battles of the player's own game (OPENMOO2_TACTICAL_BATTLES).
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include "openmoo2/sim/combat.hpp"
#include "openmoo2/sim/tactical.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/surface.hpp"
#include "openmoo2/ui/tactical_beams.hpp"
#include "openmoo2/ui/tactical_screen.hpp"

namespace openmoo2::test {

// The state before a recorded battle; the file goes on with what came out.
inline sim::TacticalState battle_before(const std::filesystem::path& file) {
    std::ifstream lines(file);
    std::string text;
    for (std::string line; std::getline(lines, line) && !line.starts_with("=== end");) {
        std::erase(line, '\r');
        text += line.starts_with("expect ") || line.starts_with("option ") ? "" : line + "\n";
    }
    const auto parsed = sim::parse_tactical_state(text);
    REQUIRE(parsed);
    return parsed->state;
}

// The pictures of a volley of `shots` weapons that stay in the shield of a planet.
struct ShieldFire {
    ui::TacticalSetup setup{};
    std::shared_ptr<const ui::TacticalArt> art{};
    std::vector<ui::TacticalBeamFrame> frames{};

    // `state`: a battle at a colony (cap-colT); `size` 0..4 and `type` 0..9 of the planet.
    ShieldFire(ui::Assets& assets, const sim::TacticalState& state, int size, int type, int weapon, int shots) {
        constexpr std::array<int, 5> kMiddle{30, 40, 60, 70, 80};  // of the planet's picture, by its size
        setup = ui::tactical_setup_at(state, 0, {});
        setup.planet_type = type;
        setup.planet_size = size;
        const auto in_slot = [this](int slot) {
            const auto it = std::ranges::find(setup.ships, slot, &ui::TacticalShip::slot);
            REQUIRE(it != setup.ships.end());
            return it;
        };
        const auto planet = in_slot(0);
        const auto ship = in_slot(2);
        // The planet left of the middle, the ship to its right.
        ship->x = planet->x + 14;
        ship->y = planet->y + 3;
        setup.view_x = std::max(0, planet->x - 8);
        setup.view_y = std::max(0, planet->y - 5);
        const auto loaded = ui::load_tactical_art(assets, setup);
        REQUIRE(loaded);
        art = *loaded;
        ui::TacticalVolley v;
        v.event.kind = sim::TacticalEvent::Kind::volley;
        v.event.ship = 2;
        v.event.target = 0;
        v.event.x = ship->x * 20;
        v.event.y = ship->y * 20;
        v.event.x2 = planet->x * 20;
        v.event.y2 = planet->y * 20;
        v.event.centre = 20;
        v.event.centre2 = kMiddle.at(static_cast<std::size_t>(size));
        for (int k = 0; k < shots; ++k) {
            v.event.shots.push_back({.weapon = weapon, .count = 1, .absorbed = 20, .shield_hit = true});
        }
        v.view_x = setup.view_x * 20;
        v.view_y = setup.view_y * 20;
        v.from = {.size = 1, .hull = 1, .picture = ship->picture};
        v.to = {.size = std::min(size + 4, 7), .hull = 3, .owner = 1, .edge = 2};
        frames = ui::plan_beams(v, art->beams.get());
        REQUIRE(frames.size() > 5);
    }

    // The picture at tick `n` of 60 a second, volley after volley, at a speed of the animations.
    [[nodiscard]] std::size_t at(int n, int speed) const {
        return static_cast<std::size_t>(std::int64_t{n} * 182 * speed / 100 / 600) % frames.size();
    }
    void draw(ui::Surface& surface, std::size_t picture) const {
        ui::draw_tactical(surface, *art, setup);
        surface.set_clip(ui::tactical_map_clip(surface));
        ui::draw_beam_frame(surface, *art, nullptr, setup, frames[picture]);
        surface.clear_clip();
    }
};

// Five ships a side of the hull class `hull`, each with four weapons of the kind `weapon`, close to each other: a file
// for --tactical, made from the recorded battle `from` (cap-mix3, one side played by a person).
inline void write_battle_with(const std::filesystem::path& from, const std::filesystem::path& to, int hull,
                              int weapon) {
    namespace sf = sim::sf;
    constexpr int kSide = 5;
    constexpr int kPicture = 0xC4;
    sim::TacticalState state = battle_before(from);
    const sim::RecordTable old = state.combat.ships;
    REQUIRE(old.count() > 3);
    sim::RecordTable& ships = state.combat.ships;
    ships = sim::RecordTable(old.record_size(), 1 + 2 * kSide);
    const auto copy = [&](int out, int in) {
        for (int k = 0; k < old.record_size(); ++k) {
            ships.w8(out, k, old.u8(in, k));
        }
    };
    copy(0, 0);
    for (int side = 0; side < 2; ++side) {
        for (int n = 0; n < kSide; ++n) {
            const int s = 1 + side * kSide + n;
            copy(s, 1 + 2 * side);
            ships.w8(s, sf::owner, side);
            ships.w8(s, sf::original_owner, side);
            ships.w8(s, sf::grid_x, side == 0 ? 0x17 : 0x1E);
            ships.w8(s, sf::grid_y, 0x0C + 5 * n);
            ships.w8(s, 0x23, 8 * side);  // the way it looks
            ships.w8(s, sf::hull_class, hull);
            ships.w8(s, sf::drive, 5);
            ships.w16(s, kPicture, 8 * hull);
            for (const int speed : {sf::base_speed, sf::speed, sf::moves_left}) {
                ships.w8(s, speed, 8);
            }
            for (const int points : {sf::structure_max, sf::armour}) {
                ships.w16(s, points, 3000);
            }
            ships.w16(s, sf::drive_max, 300);
            ships.w16(s, sf::drive_hp, 300);
            for (int slot = 0; slot < 8; ++slot) {
                for (int k = 0; k < 11; ++k) {
                    ships.w8(s, sf::weapon(slot, k), 0);
                }
            }
            ships.w16(s, sf::weapon(0, sf::w_id), weapon);
            ships.w8(s, sf::weapon(0, sf::w_count), 4);
            ships.w8(s, sf::weapon(0, sf::w_arc), 0x0F);
            ships.w16(s, sf::weapon(0, sf::w_ammo), 0xFF);
            ships.w8(s, sf::weapon(0, sf::w_state), 1);
            ships.w8(s, sf::weapon(0, sf::w_shots), 4);
            ships.w16(s, sf::weapon_hp, 800);
            ships.w16(s, sf::weapon_unit_hp, 200);
        }
    }
    state.combat.count = ships.count();
    std::ofstream(to, std::ios::binary) << sim::format_tactical_state(state);
}

}  // namespace openmoo2::test
