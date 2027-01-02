// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Two views of one game (#2951): the rule script of a mod is told each field of an empire that the player has never
// met, and no window of a mod learns any of them, whatever it calls. Each field once, with another value of it in the
// game.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <format>
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../../src/app/src/mod_windows.hpp"
#include "../../src/mods/src/script_moments.hpp"
#include "../mods/script_play.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/mods/window.hpp"
#include "openmoo2/save/research_state.hpp"
#include "openmoo2/scripting/campaign_api.hpp"
#include "openmoo2/sim/rule_options.hpp"
#include "secrets.hpp"

using namespace openmoo2;
using scripting::Function;

namespace {

constexpr int kStranger = static_cast<int>(secrets::kStranger);

// A field of a stranger: how main.lua asks for it, and what changes it in the game.
struct Field {
    Function function = Function::every_star;
    std::string what{};  // the word, where the question has one
    std::string call{};
    std::function<void(sim::TurnState&)> change{};
};

// The home of the stranger: star and planet from 1 as scripts count, and the records.
struct Home {
    int star = 0, place = 0, planet = -1, colony = -1;
};
Home home_of(const sim::TurnState& game, int empire) {
    for (int star = 0; star < game.num_stars; ++star) {
        for (int place = 0; place < 5; ++place) {
            const int planet = mods::planet_at(game, star, place);
            const int colony = planet < 0 ? -1 : game.planets.i16(planet, 0);
            if (colony >= 0 && game.colonies.i8(colony, 0) == empire) {
                return {.star = star + 1, .place = place + 1, .planet = planet, .colony = colony};
            }
        }
    }
    FAIL("the stranger has no home");
}

// The record of his first ship in orbit at home, which is the first one of his list.
int ship_at_home(const sim::TurnState& game, const Home& home) {
    for (int s = 0; s < game.num_ships; ++s) {
        if (game.ships.u8(s, 0x63) == kStranger && game.ships.u8(s, 0x64) == 0 &&
            game.ships.u16(s, 0x65) == home.star - 1) {
            return s;
        }
    }
    FAIL("the stranger has no ship at home");
}

// A leader of his, an item in his list, colonists on their way: so that each question has something to be asked about.
void furnish(sim::TurnState& game, const Home& home) {
    game.leaders.w8(5, 0x23, 1);
    game.leaders.w16(5, 0x24, 0);
    game.leaders.w16(5, 0x35, home.star - 1);
    game.leaders.w8(5, 0x37, 0);
    game.leaders.w8(5, 0x39, 1);
    game.leaders.w8(5, 0x3A, kStranger);
    game.colonies.w16(home.colony, 0x115, 7);
    game.players.w16(kStranger, 0x40, 1);
    game.players.w32(kStranger, 0x42, static_cast<std::uint32_t>(home.planet) << 8U | 4U << 20U);
}

std::vector<Field> fields(const sim::TurnState& game, const Home& home) {
    using Game = sim::TurnState;
    std::vector<Field> out;
    const int who = kStranger + 1, star = home.star - 1, ship = ship_at_home(game, home);
    const std::string at = std::format("{}, {}", home.star, home.place);
    const auto add = [&out](Function f, const std::string& args, const std::string& what,
                            std::function<void(Game&)> change) {
        out.push_back({.function = f,
                       .what = what,
                       .call = std::format("game.{}({}{})", scripting::info(f).name, args,
                                           what.empty() ? std::string{} : std::format(", '{}'", what)),
                       .change = std::move(change)});
    };
    // One byte of a record gets another value.
    const auto byte = [](sim::RecordTable Game::* table, int record, int offset, int mask) {
        return [=](Game& g) { (g.*table).w8(record, offset, (g.*table).u8(record, offset) ^ mask); };
    };
    const auto leaves = [ship, star](Game& g) {  // the ship flies to the next star
        g.ships.w8(ship, 0x64, 1);
        g.ships.w16(ship, 0x65, 500 + (star + 1) % g.num_stars);
        g.ships.w8(ship, 0x6D, 3);
    };
    const auto arms = [ship](Game& g) {
        const bool armed = g.ships.u8(ship, 0x1E) != 0 && g.ships.u16(ship, 0x1C) != 0 && g.ships.u8(ship, 0x11) == 0;
        for (int w = 0; w < 8; ++w) {
            g.ships.w8(ship, 0x1C + 8 * w + 2, 0);
        }
        g.ships.w8(ship, 0x11, 0);
        g.ships.w16(ship, 0x1C, 3);
        g.ships.w8(ship, 0x1E, armed ? 0 : 1);
    };
    const auto to_outpost = byte(&Game::colonies, home.colony, 6, 1);

    const std::string its_star = std::format("{}", home.star);
    add(Function::any_star, its_star, "colonies", to_outpost);
    add(Function::any_star, its_star, "armed", arms);
    add(Function::any_star, its_star, "owner", [home](Game& g) { g.colonies.w8(home.colony, 0, kStranger - 1); });
    add(Function::any_star, its_star, "colour", byte(&Game::stars, star, 0x16, 1));
    add(Function::any_star, its_star, "size", byte(&Game::stars, star, 0x13, game.stars.u8(star, 0x13) == 2 ? 2 : 1));
    add(Function::any_star, its_star, "x", byte(&Game::stars, star, 0x0F, 1));
    add(Function::any_star, its_star, "y", byte(&Game::stars, star, 0x11, 1));
    add(Function::any_star, its_star, "wormhole", [star](Game& g) { g.stars.w8(star, 0x29, star == 1 ? 2 : 1); });
    add(Function::any_star, its_star, "nebula", byte(&Game::stars, star, 0x6F, 1));
    add(Function::any_star, its_star, "guarded",
        [ship](Game& g) { g.ships.w8(ship, 0x63, sim::layout_of(g.players).code(sim::SpecialOwner::monster_1)); });
    add(Function::explored_by, std::format("{}, {}", who, home.star), "",
        [star](Game& g) { g.stars.remove_from_mask(star, 0x33, 1 << kStranger); });
    add(Function::ships_in_orbit, std::format("{}, {}", who, home.star), "", leaves);

    add(Function::planet, at, "kind", byte(&Game::planets, home.planet, 4, 1));
    add(Function::planet, at, "climate", byte(&Game::planets, home.planet, 8, 1));
    add(Function::planet, at, "minerals", byte(&Game::planets, home.planet, 10, 1));
    add(Function::planet, at, "size", byte(&Game::planets, home.planet, 5, 1));
    add(Function::planet, at, "gravity", byte(&Game::planets, home.planet, 6, 1));
    add(Function::planet, at, "owner", [home](Game& g) { g.colonies.w8(home.colony, 0, kStranger - 1); });
    add(Function::planet, at, "outpost", to_outpost);
    add(Function::special, at, "", [home](Game& g) { g.planets.w8(home.planet, 0x0F, 5); });

    add(Function::colony_at, at, "population", byte(&Game::colonies, home.colony, 0x0A, 1));
    add(Function::colony_at, at, "most_population", byte(&Game::planets, home.planet, 5, 1));
    add(Function::colony_at, at, "production", byte(&Game::colonies, home.colony, 0xE9, 3));
    add(Function::colony_at, at, "food", byte(&Game::colonies, home.colony, 0xE7, 3));
    add(Function::colony_at, at, "research", byte(&Game::colonies, home.colony, 0xEB, 3));
    add(Function::colony_at, at, "income", byte(&Game::colonies, home.colony, 0xED, 3));
    add(Function::colony_at, at, "morale", byte(&Game::colonies, home.colony, 7, 1));
    const auto works = [home](Game& g) {  // everybody is a worker now
        for (int k = 0; k < g.colonies.u8(home.colony, 0x0A); ++k) {
            const std::uint32_t person = g.colonies.u32(home.colony, 0x0C + 4 * k);
            g.colonies.w32(home.colony, 0x0C + 4 * k, (person & ~0x180U) | 0x80U);
        }
    };
    add(Function::workers_at, at, "workers", works);
    add(Function::people_of, std::format("{}, {}", at, who), "workers", works);
    add(Function::building_at, at + ", 9", "", byte(&Game::colonies, home.colony, 0x136 + 9, 1));
    add(Function::item_at, at + ", 1", "", [home](Game& g) { g.colonies.w16(home.colony, 0x115, 8); });

    add(Function::empire_fleets, std::format("{}", who), "", leaves);
    add(Function::empire_ships, std::format("{}", who), "", [ship](Game& g) { g.ships.w8(ship, 0x64, 5); });
    const std::string first = std::format("{}, 1", who);
    // Without the other ships the first one is the one that leaves.
    const auto alone = [ship](Game& g) {
        for (int s = 0; s < g.num_ships; ++s) {
            if (s != ship && g.ships.u8(s, 0x63) == kStranger) {
                g.ships.w8(s, 0x64, 5);
            }
        }
    };
    const auto alone_leaves = [alone, leaves](Game& g) {
        alone(g);
        leaves(g);
    };
    const auto kind = [ship](int value) { return [ship, value](Game& g) { g.ships.w8(ship, 0x11, value); }; };
    add(Function::empire_fleet, first, "star", alone_leaves);
    add(Function::empire_fleet, first, "to", alone_leaves);
    add(Function::empire_fleet, first, "turns", alone_leaves);
    add(Function::empire_fleet, first, "ships", alone);
    add(Function::empire_fleet, first, "armed", arms);
    add(Function::empire_fleet, first, "settlers", kind(game.ships.u8(ship, 0x11) == 1 ? 0 : 1));
    add(Function::empire_fleet, first, "transports", kind(2));
    for (const char* what : {"star", "to", "turns"}) {
        add(Function::empire_ship, first, what, alone_leaves);
    }
    add(Function::empire_ship, std::format("{}, game.ships({})", who, who), "fleet", leaves);
    add(Function::empire_ship, first, "kind", kind(2));
    add(Function::empire_ship, first, "design", byte(&Game::ships, ship, 0x16, 64));
    add(Function::empire_ship, first, "size", byte(&Game::ships, ship, 0x10, 1));
    add(Function::empire_ship, first, "armed", arms);
    add(Function::empire_ship, first, "armour", byte(&Game::ships, ship, 0x16, 1));
    add(Function::empire_ship, first, "shield", byte(&Game::ships, ship, 0x12, 1));
    add(Function::empire_ship, first, "computer", byte(&Game::ships, ship, 0x15, 1));
    add(Function::empire_ship, first, "cost", byte(&Game::ships, ship, 0x5E, 1));
    constexpr int kDesign = 0x326;
    for (const auto& [what, offset] : {std::pair{"size", 0x10}, std::pair{"armour", 0x16}, std::pair{"shield", 0x12},
                                       std::pair{"computer", 0x15}, std::pair{"cost", 0x5E}}) {
        add(Function::design, first, what, byte(&Game::players, kStranger, kDesign + offset, 1));
    }
    add(Function::design, first, "armed", [](Game& g) {
        const bool armed = g.players.u8(kStranger, kDesign + 0x11) == 0 &&
                           g.players.u16(kStranger, kDesign + 0x1C) != 0 &&
                           g.players.u8(kStranger, kDesign + 0x1E) != 0;
        g.players.w8(kStranger, kDesign + 0x11, armed ? 2 : 0);
        g.players.w16(kStranger, kDesign + 0x1C, 3);
        g.players.w8(kStranger, kDesign + 0x1E, 1);
    });

    add(Function::empire_leaders, std::format("{}", who), "", [](Game& g) { g.leaders.w8(5, 0x39, 0xFF); });
    add(Function::empire_leader, first, "level", [](Game& g) { g.leaders.w16(5, 0x24, 200); });
    add(Function::empire_leader, first, "governs", [](Game& g) { g.leaders.w8(5, 0x23, 0); });
    add(Function::empire_leader, first, "star", [](Game& g) { g.leaders.w16(5, 0x35, 0xFFFF); });
    add(Function::empire_leader, first, "ship", [ship](Game& g) {
        g.leaders.w8(5, 0x23, 0);
        g.leaders.w16(5, 0x35, ship);
    });
    add(Function::empire_leader, first, "turns", [](Game& g) { g.leaders.w8(5, 0x37, 4); });
    add(Function::leader_serves, std::format("{}, 5", who), "", [](Game& g) { g.leaders.w8(5, 0x39, 0xFF); });

    const std::string two = std::format("{}, {}", who, kStranger);
    add(Function::between, two, "spies", [](Game& g) { g.players.w8_of(kStranger, 0xE57, kStranger - 1, 9); });
    add(Function::between, two, "trade", [](Game& g) {
        g.players.w8_of(kStranger, 0x62F, kStranger - 1, 1);
        g.players.w16_of(kStranger, 0x5A4, kStranger - 1, 12);
    });
    add(Function::between, two, "research", [](Game& g) {
        g.players.w8_of(kStranger, 0x637, kStranger - 1, 1);
        g.players.w16_of(kStranger, 0x5C6, kStranger - 1, 12);
    });

    const auto flies = [](std::uint32_t planet, std::uint32_t turns, int count) {
        return [=](Game& g) {
            g.players.w16(kStranger, 0x40, count);
            g.players.w32(kStranger, 0x42, planet << 8U | turns << 20U);
            g.players.w32(kStranger, 0x46, planet << 8U | turns << 20U);
        };
    };
    const auto here = static_cast<std::uint32_t>(home.planet);
    std::uint32_t star_besides = 0, place_besides = 0;  // planets that differ in the star, in the place
    for (int p = 0; p < game.num_planets; ++p) {
        star_besides = game.planets.u8(p, 2) != star ? static_cast<std::uint32_t>(p) : star_besides;
        place_besides = game.planets.u8(p, 3) != home.place - 1 ? static_cast<std::uint32_t>(p) : place_besides;
    }
    add(Function::travellers, std::format("{}", who), "", flies(here, 4, 0));
    add(Function::traveller, first, "star", flies(star_besides, 4, 1));
    add(Function::traveller, first, "planet", flies(place_besides, 4, 1));
    add(Function::traveller, first, "people", flies(here, 4, 2));
    add(Function::traveller, first, "turns", flies(here, 2, 1));
    return out;
}

// What main.lua is told, as a text: the script compares it with every whole number it can be, so it goes into a
// counter.
std::int64_t told(const sim::TurnState& game, const std::string& call) {
    const std::string script = script_play::on_end(
        "local v = " + call +
        " if v == nil then v = 999 elseif v == true then v = 1 elseif v == false then v = 0 "
        "elseif v == 'none' then v = 500 elseif type(v) == 'string' then v = 501 end act.add('count', v)");
    script_play::Played p(std::vector{
        script_play::mod_of(script, "test.sights",
                            R"("variables": [{"id": "count", "type": "counter", "min": -1000000, "max": 1000000}])")});
    p.game = game;
    (void)p.turn();
    INFO(call);
    REQUIRE_FALSE(p.stopped());
    return p.value("count");
}

// What the page of a mod says that calls everything a window has, and everything that only the rule script has.
std::string window_says(const save::SaveFile& game, const std::vector<Field>& all) {
    std::string calls;
    for (const Field& field : all) {
        calls += "try(function() return " + field.call + " end)\n";
    }
    for (const scripting::FunctionInfo& row : scripting::functions()) {
        if (row.command || !row.is_for(scripting::Owner::window) || row.function == Function::shown) {
            continue;
        }
        std::vector<std::string> begun{""};
        for (const scripting::Param& param : row.params) {
            std::vector<std::string> next;
            for (const std::string& b : begun) {
                const std::string comma = b.empty() ? "" : ", ";
                if (param.kind == scripting::Kind::choice) {
                    for (const std::string_view word : param.choices) {
                        next.push_back(std::format("{}{}'{}'", b, comma, word));
                    }
                } else {
                    for (const int n : {1, 2, 3}) {
                        next.push_back(std::format("{}{}{}", b, comma, n));
                    }
                }
            }
            begun = std::move(next);
        }
        for (const std::string& args : begun) {
            calls += std::format("try(function() return game.{}({}) end)\n", row.name, args);
        }
    }
    const std::string window =
        "on('page', function() page.table() page.column('hello')\n"
        "local function try(f) local ok, v = pcall(f) page.row()\n"
        "if ok and math.type(v) == 'integer' then page.number(v) elseif ok and v ~= nil then page.word(v and 'title' "
        "or "
        "'hello') else page.number(nil) end end\n" +
        calls + "end)";
    test::ModFiles files =
        script_play::scripted("on('turn_end', function() end)", "test.sights", R"("orders": ["press"])");
    files.emplace_back("script/window.lua", window);
    const mods::ReadMod read = test::read_mod(files);
    INFO((read.problems.empty() ? std::string{} : read.problems.front().sentence(Language::english)));
    REQUIRE(read.mod);

    app::Session session;
    session.rules = std::make_shared<const content::GameRules>(test::shipped_rules());
    session.game_mode = session.program_mode.emplace(save::SidecarMode::modern);
    session.sidecar = save::Sidecar{.mode = save::SidecarMode::modern,
                                    .options = sim::preset_options(sim::rule_option_registry(), sim::RuleMode::remake,
                                                                   sim::RulePreset::recommended)};
    session.save = std::make_shared<const save::SaveFile>(game);
    app::WindowKeys keys;
    const auto facts = app::window_facts(session, {}, &keys);
    INFO((facts ? std::string{} : facts.error()));
    REQUIRE(facts.has_value());
    const mods::FilledWindow page = mods::fill_window(*read.mod, {}, *facts, "en");
    INFO(page.detail);
    REQUIRE(page.fault == scripting::Fault::none);
    std::string out;
    for (const mods::WindowPart& part : page.parts) {
        for (const auto& row : part.rows) {
            out += (row.empty() ? std::string{} : row.front().text) + "|";
        }
    }
    return out;
}

}  // namespace

TEST_CASE("mod sights: the rule is told each field of a stranger, a window none",
          "[app][mods][script][sights][window][security]") {
    sim::NewGameSettings settings;
    settings.players = 5;
    settings.galaxy_size = 1;
    settings.tech_level = 1;
    auto made = save::build_new_game_save(test::make_input(settings, 0x0515'6700, test::plain_picks()), "new");
    REQUIRE(made.has_value());
    save::SaveFile save = std::move(*made);
    secrets::prepare(save);
    save.header.raw[save::kTacticalOffOffset] = 0;  // so a ship has what stands in its record
    auto read = save::to_turn_state(save, "test");
    REQUIRE(read.has_value());
    sim::TurnState game = std::move(*read);
    const Home home = home_of(game, kStranger);
    furnish(game, home);
    REQUIRE_FALSE(save::apply_turn_state(save, game, "test").has_value());

    const std::vector<Field> all = fields(game, home);
    // No field is missing: each word of each question, and each question without one.
    std::set<std::pair<Function, std::string>> there;
    for (const Field& field : all) {
        there.emplace(field.function, field.what);
    }
    for (const scripting::FunctionInfo& row : scripting::functions()) {
        if (!scripting::is_sight(row.function) || row.function == Function::every_star) {
            continue;  // how many stars there are is the secret of nobody
        }
        INFO("game." << row.name);
        const bool words = !row.params.empty() && row.params.back().name == "what";
        if (!words) {
            CHECK(std::ranges::any_of(there, [&row](const auto& f) { return f.first == row.function; }));
        }
        for (const std::string_view word : words ? row.params.back().choices : std::span<const std::string_view>{}) {
            INFO(word);
            CHECK(there.contains({row.function, std::string{word}}));
        }
    }

    const std::string plain = window_says(save, all);
    REQUIRE(std::ranges::count(plain, '|') > 150);
    for (const Field& field : all) {
        INFO(field.call);
        sim::TurnState other = game;
        field.change(other);
        CHECK(told(other, field.call) != told(game, field.call));
        save::SaveFile changed = save;
        REQUIRE_FALSE(save::apply_turn_state(changed, other, "test").has_value());
        CHECK(window_says(changed, all) == plain);
    }
    // And what he does know changes the page.
    save::SaveFile own = save;
    own.players[0].treasury_bc += 777;
    CHECK(window_says(own, all) != plain);
}
