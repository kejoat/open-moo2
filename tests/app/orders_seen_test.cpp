// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Several people at one computer: what the others see of every kind of order before the turn runs (#1617, docs/re/
// hotseat.md). One table for all of them: a new order does not compile without a line here. The Remake keeps an order
// to itself, except where the world has changed for everybody: a colony was founded, a star or a ship got a name, a
// leader was hired, two empires have agreed on something. No game data.
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "../test_tmp.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/app/replay_player.hpp"
#include "openmoo2/cli/tool.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/save/before_orders.hpp"
#include "openmoo2/save/build_screen.hpp"
#include "openmoo2/save/colonies_list.hpp"
#include "openmoo2/save/colony_panel.hpp"
#include "openmoo2/save/colony_state.hpp"
#include "openmoo2/save/leaders_screen.hpp"
#include "openmoo2/save/planets_list.hpp"
#include "openmoo2/save/player_copy.hpp"
#include "openmoo2/sim/colony_orders.hpp"
#include "openmoo2/sim/picks_again.hpp"
#include "openmoo2/sim/player_view.hpp"
#include "openmoo2/sim/remembered_rules.hpp"
#include "running_game.hpp"
#include "two_people.hpp"

using namespace openmoo2;
using namespace two_people;

namespace {

using Order = decltype(sim::Command::order);
constexpr int kBuildings = 0x136, kMoreRoom = 15;  // the building with this number makes room for two more

enum class Seen : std::uint8_t {
    nothing,  // the test gives the order: no screen of the other person changes
    at_once,  // the test gives the order: he sees it, and may
    read,     // not given here; the line says what the code shows
};
struct Line {
    std::size_t kind = 0;  // the place in the variant
    Seen seen = Seen::nothing;
    std::string why{};
    std::function<Order(Game&)> order{};
};
// A line for the order type T.
template <class T, std::size_t I = 0>
constexpr std::size_t place_of() {
    if constexpr (std::is_same_v<std::variant_alternative_t<I, Order>, T>) {
        return I;
    } else {
        return place_of<T, I + 1>();
    }
}
template <class T>
Line line(Seen seen, std::string why, std::function<Order(Game&)> order = {}) {
    return {place_of<T>(), seen, std::move(why), std::move(order)};
}

// What the first person is told about his own side that the second one's colonies could change: the fleets' boxes with
// their turns, the plan of a trip of each ship to every star, the list of his colonies, the prices of their build
// screens and what a talk offers.
std::string own_side(Game& g) {
    std::string out = "\nown side ";
    const save::SaveFile& game = *g.s.save;
    const sim::ViewOptions options = app::session_view_options(g.s);
    const auto rules = app::play_rules(g.s);
    const auto add = [&out](auto... values) { ((out += std::to_string(static_cast<int>(values)) + " "), ...); };
    const auto fleets = save::to_fleets_view(game, 0, "test", options);
    REQUIRE(fleets.has_value());
    for (std::size_t icon = 0; icon < fleets->icons.size(); ++icon) {
        const auto box = save::to_fleet_panel_view(game, 0, icon, "test", options);
        REQUIRE(box.has_value());
        if (box->owner == 0) {
            out += "\nbox ";
            add(box->first_mode, box->star, box->transit_star, box->transit_eta, box->takes_orders);
        }
    }
    auto trips = save::to_turn_state(game, "test");  // as the planner of the running program takes it
    REQUIRE(trips.has_value());
    trips->movement_shell.nebulae_asked = true;  // these sessions have no pictures, before and after the order
    for (std::size_t ship = 0; ship < game.ships.size(); ++ship) {
        if (game.ships[ship].owner != 0 || game.ships[ship].mode > 2) {
            continue;
        }
        out += "\nplans of ship " + std::to_string(ship) + " ";
        for (const auto& plan : sim::plan_moves(*trips, *rules, 0, {static_cast<std::uint16_t>(ship)})) {
            if (plan) {
                add(plan->ok, plan->eta, plan->blocked, plan->out_of_range, plan->refused);
            }
        }
    }
    const auto list = save::to_colonies_list_view(game, 0, rules->economy, "test", options);
    REQUIRE(list.has_value());
    for (const sim::ColoniesListRow& row : list->rows) {
        out += "\ncolony row ";
        add(row.colony, row.max_population, row.population, row.food, row.industry, row.science, row.bc, row.turns,
            row.morale, row.blockaded, row.buyable);
        const auto build = save::to_build_screen_view(game, *rules, 0, row.colony, "test");
        REQUIRE(build.has_value());
        out += "\nprices ";
        for (const sim::BuildItemFacts& f : build->facts) {
            add(f.code, f.cost, f.upkeep);
        }
    }
    const auto talk = save::to_audience_view(game, 0, 1, *rules, "test", options);
    REQUIRE(talk.has_value());
    out += "\noffers ";
    for (const bool b : talk->offers.demand) {
        add(b);
    }
    for (const bool b : talk->offers.gift) {
        add(b);
    }
    for (const auto* ids : {&talk->offers.demand_techs, &talk->offers.gift_techs}) {
        for (const std::uint16_t id : *ids) {
            add(id);
        }
    }
    for (const auto& [theirs, mine] : talk->offers.exchange) {
        add(theirs, mine);
    }
    return out;
}

// Everything the first person can look at that has anything of the second one: the fleets and the talk (Game::seen),
// the names of the stars, the window of every star, the planets beside his own colonies on the colony screen, the
// planets list and its boxes, the systems of the officers' screen, the races and the report. Also what is worked out
// for him from the game, like the limit of the people of a colony (#1765).
std::string everything(Game& g) {
    std::string out = g.seen();
    out += own_side(g);
    const save::SaveFile& game = *g.s.save;
    const sim::ViewOptions options = app::session_view_options(g.s);
    const auto rules = app::play_rules(g.s);
    const auto add = [&out](auto... values) { ((out += std::to_string(static_cast<int>(values)) + " "), ...); };
    const auto map = app::session_galaxy_view(g.s);
    REQUIRE(map.has_value());
    auto state = save::to_economy_state_for(game, 0, options, "test");
    REQUIRE(state.has_value());
    const auto add_system = [&](const sim::StarSystemView& window) {
        add(window.gate_first, window.gate_second, window.gate_first_empires, window.gate_second_empires);
        for (const sim::SystemSlot& slot : window.slots) {
            out += "| ";
            add(slot.present, slot.planet_type, slot.colony, slot.owner, slot.outpost, slot.population,
                slot.max_population, slot.special, slot.richness, slot.gravity, slot.size);
            for (const std::uint8_t building : slot.special_buildings) {
                add(building);
            }
        }
    };
    for (std::size_t s = 0; s < map->stars.size(); ++s) {
        const sim::StarSight& star = map->stars[s];
        out += "\nstar " + std::to_string(s) + " " + star.name + " ";
        add(star.name_tone, star.owner_colour, star.outposts_only, star.gate_first, star.gate_second,
            star.shares.size(), star.promised_to_colour);
        auto window = save::to_star_system_view(game, static_cast<std::uint16_t>(s), 0, "test", options);
        REQUIRE(window.has_value());
        out += window->name + " ";
        add(window->owner_known);
        save::fill_viewer_populations(*window, game, sim::Economy(*state, rules->economy));  // as the box does
        add_system(*window);
    }
    for (std::size_t c = 0; c < game.colonies.size(); ++c) {
        if (game.colonies[c].owner != 0) {
            continue;
        }
        const auto panel =
            save::to_colony_panel_view(game, rules->economy, static_cast<std::uint16_t>(c), 0, "test", options);
        REQUIRE(panel.has_value());
        out += "\ncolony screen " + std::to_string(c) + " ";
        for (const sim::PanelPlanet& p : panel->planets) {
            out += "| ";
            add(p.present, p.planet_type, p.colony, p.owner, p.outpost, p.population, p.max_population, p.kind, p.size,
                p.gravity, p.richness);
        }
    }
    const auto officers = save::to_leaders_view(game, 0, rules->economy, rules->leaders, "test",
                                                static_cast<std::int16_t>(g.own), {}, options);
    REQUIRE(officers.has_value());
    for (const sim::StarSystemView& window : officers->systems) {
        out += "\nofficers, star " + std::to_string(window.star) + " ";
        add_system(window);
    }
    const auto planets = save::to_planets_list_view(game, 0, rules->economy, "test", options);
    REQUIRE(planets.has_value());
    for (const sim::PlanetsListPlanet& p : planets->planets) {
        out += "\nplanet " + p.name + " " + p.colony_label + " ";
        add(p.planet, p.climate, p.colony_owner, p.guarded, p.enemy_present, p.special, p.max_population, p.food,
            p.minerals, p.gravity_penalty);
        const auto facts = save::to_planet_facts(game, 0, p.planet, rules->economy, "test", options);
        REQUIRE(facts.has_value());
        add(facts->max_population);
    }
    const auto races =
        save::to_races_view(game, 0, rules->economy, rules->research, rules->diplomacy, rules->espionage);
    REQUIRE(races.has_value());
    for (const sim::RaceRow& r : races->rows) {
        out += "\nrace " + r.leader + " ";
        add(r.empire, r.contact, r.eliminated, r.attitude, r.treaty, r.trade, r.research, r.tribute_paid,
            r.tribute_taken, r.spies);
    }
    auto report = save::to_report_view(game, 1);
    REQUIRE(report.has_value());
    out += "\nreport " + report->leader + " ";
    add(report->personality, report->objective, app::spies_before_orders(g.s, 1, report->active_spies));
    for (const auto* names : {&report->allies, &report->wars}) {
        for (const std::string& name : *names) {
            out += name + ", ";
        }
        out += "/ ";
    }
    for (const auto& tab : report->tabs) {
        for (const sim::ReportGroup& group : tab) {
            for (const std::uint8_t tech : group.techs) {
                add(tech);
            }
        }
    }
    return out;
}

// The first difference of two such texts, a line of each.
std::string first_difference(const std::string& a, const std::string& b) {
    std::size_t at = 0;
    while (at < a.size() && at < b.size() && a[at] == b[at]) {
        ++at;
    }
    if (at == a.size() && at == b.size()) {
        return {};
    }
    const auto row = [at](const std::string& s) {
        const std::size_t from = at == 0 ? 0 : s.rfind('\n', at - 1) + 1;
        return s.substr(from, s.find('\n', at) - from);
    };
    return row(a) + "\n  now: " + row(b);
}

// A free planet at the star of the second person, for a second colony of his.
std::uint16_t free_planet(const Game& g) {
    std::size_t p = 0;
    const auto fits = [&g](const save::Planet& planet) {
        return planet.star == g.own && planet.kind == 3 && planet.colony == 0xFFFF;
    };
    while (p < g.s.save->planet_count && !fits(g.s.save->planets[p])) {
        ++p;
    }
    REQUIRE(p < g.s.save->planet_count);
    return static_cast<std::uint16_t>(p);
}

// A colony of the second person at the star of the first one: eight people, the last one of a race that lives below the
// ground, so that more fit in, and the building that makes more room. The first person has been there.
std::uint16_t neighbour(Game& g) {
    constexpr int kPeople = 0x0A, kList = 0x0C, kUnderground = 0x8AC, kController = 0x37, kExplored = 0x33;
    g.put(g.ships[0], g.theirs);
    int planet = -1;
    g.edit([&](sim::TurnState& t) {
        t.ships.w8(g.ships[0], 0x11, 1);
        t.stars.w8(g.theirs, kController, 1);
        t.stars.w8(g.theirs, kExplored, 3);
        t.players.w8(2, kUnderground, 1);
        t.players.w16(1, 0x36, 40);  // freighters
        for (int p = 0; p < t.planets.count() && planet < 0; ++p) {
            planet = t.planets.u8(p, 2) == g.theirs && t.planets.u8(p, 4) == 3 && t.planets.i16(p, 0) == -1 ? p : -1;
        }
        for (int p = 0; p < t.planets.count() && planet < 0; ++p) {  // no free one: a belt becomes one
            if (t.planets.u8(p, 2) == g.theirs && t.planets.i16(p, 0) == -1) {
                t.planets.w8(p, 4, 3);
                planet = p;
            }
        }
        REQUIRE(planet >= 0);
        t.planets.w8(planet, 5, 2);
        t.planets.w8(planet, 8, 8);
    });
    g.order(sim::FoundByShip{.ship = g.ships[0], .planet = static_cast<std::int16_t>(planet)});
    const std::uint16_t colony = g.s.save->planets[static_cast<std::size_t>(planet)].colony;
    REQUIRE(colony < g.s.save->colonies.size());
    g.edit([&](sim::TurnState& t) {
        t.colonies.w8(colony, kPeople, 8);
        const std::uint32_t word = t.colonies.u32(colony, kList);
        for (int k = 0; k < 8; ++k) {
            t.colonies.w32(colony, kList + 4 * k, (word & ~0xFU) | (k == 7 ? 2U : 1U));
        }
        t.colonies.w8(colony, kBuildings + kMoreRoom, 1);
        t.stars.w8(g.theirs, kController, 0);
    });
    g.begin_turn();
    return colony;
}

std::vector<Line> table() {
    constexpr int kKind = 0x11, kBase = 40;
    const auto queue = [](Game& g, std::int16_t item) {
        sim::SetBuildQueue out{.colony = g.colony};
        out.items[0] = item;
        return out;
    };
    return {
        line<sim::SetBuildQueue>(Seen::nothing, "a new ship is no ship yet",
                                 [queue](Game& g) -> Order { return queue(g, kNewShipItem); }),
        line<sim::SetBuildQueue>(Seen::nothing, "a refit: the ship stays as it was",
                                 [](Game& g) -> Order { return g.refit(); }),
        line<sim::BuyProduction>(Seen::nothing, "what is built comes with the turn",
                                 [queue](Game& g) -> Order {
                                     g.order(queue(g, kNewShipItem));
                                     g.edit([](sim::TurnState& t) { t.players.w32(1, 0x32, 30000); });
                                     return sim::BuyProduction{.colony = g.colony};
                                 }),
        line<sim::MoveColonists>(
            Seen::nothing, "jobs are nowhere to be seen",
            [](Game& g) -> Order { return sim::MoveColonists{.colony = g.colony, .pop = 0, .job = 2}; }),
        line<sim::ChooseResearch>(Seen::read, "the report names what is known, not what is looked for"),
        line<sim::MoveShips>(Seen::nothing, "the ships still stand there (#1185)",
                             [](Game& g) -> Order {
                                 return sim::MoveShips{.ships = {g.ships[1]}, .star = static_cast<std::uint8_t>(g.own)};
                             }),
        line<sim::ProposeTreaty>(Seen::read,
                                 "a treaty counts at once and is told to everybody who knows one of the two"),
        line<sim::BreakTreaty>(Seen::read, "the same"),
        line<sim::DeclareWar>(Seen::nothing, "from the screen of the races it begins with the turn",
                              [](Game& g) -> Order {
                                  g.edit([](sim::TurnState& t) {
                                      t.players.w8(1, kMet + 2, 1);
                                      t.players.w8(2, kMet + 1, 1);
                                  });
                                  return sim::DeclareWar{.other = 2};
                              }),
        line<sim::Surrender>(Seen::read, "the game of that empire is over at once"),
        line<sim::ToggleIgnore>(Seen::nothing, "his own mark", [](Game&) -> Order { return sim::ToggleIgnore{0}; }),
        line<sim::SetSpyMode>(Seen::nothing, "nobody is told what spies do",
                              [](Game&) -> Order { return sim::SetSpyMode{.other = 0, .mode = 1}; }),
        line<sim::Demand>(Seen::read, "a word between two empires; what comes of it counts at once"),
        line<sim::OfferGift>(Seen::read, "the same; a technology given stands in the report at once"),
        line<sim::ExchangeTech>(Seen::read, "the same"),
        line<sim::FoundByShip>(Seen::at_once, "a colony is there for everybody, and its ship is used up",
                               [](Game& g) -> Order {
                                   g.edit([&](sim::TurnState& t) {
                                       t.ships.w8(g.ships[0], kKind, 1);
                                       t.stars.w8(g.own, 0x37, 1);
                                   });
                                   return sim::FoundByShip{.ship = g.ships[0],
                                                           .planet = static_cast<std::int16_t>(free_planet(g))};
                               }),
        line<sim::SettleStar>(Seen::read, "the same as founding by a ship"),
        line<sim::ColoniseShip>(Seen::read, "the same as founding by a ship"),
        line<sim::NameStar>(Seen::read, "a star has one name for all; it is asked for with the first colony there"),
        line<sim::SetTaxRate>(Seen::nothing, "his own money", [](Game&) -> Order { return sim::SetTaxRate{30}; }),
        line<sim::ScrapFreighters>(Seen::nothing, "freighters are on no map",
                                   [](Game& g) -> Order {
                                       g.edit([](sim::TurnState& t) { t.players.w16(1, 0x36, 40); });
                                       return sim::ScrapFreighters{.count = 5};
                                   }),
        line<sim::LeaderOrders>(Seen::nothing, "a leader who serves one empire offers himself to no other",
                                [](Game& g) -> Order {
                                    g.edit([](sim::TurnState& t) {
                                        t.leaders.w8(0, 0x39, 0);        // hired and idle
                                        t.leaders.w8(0, 0x3A, 1);        // by the second person
                                        t.leaders.w16(0, 0x35, 0xFFFF);  // at no post
                                    });
                                    sim::LeaderOrders out;
                                    out.steps = {{.action = sim::LeaderAction::dismiss, .leader = 0}};
                                    return out;
                                }),
        line<sim::AnswerLeaderOffer>(Seen::read, "the same"),
        line<sim::SendColonists>(
            Seen::nothing, "the people stay in the window of the star until they have left",
            [](Game& g) -> Order {
                g.edit([&](sim::TurnState& t) {
                    t.ships.w8(g.ships[0], kKind, 1);
                    t.stars.w8(g.own, 0x37, 1);
                });
                const auto planet = static_cast<std::int16_t>(free_planet(g));
                g.order(sim::FoundByShip{.ship = g.ships[0], .planet = planet});
                g.begin_turn();
                return sim::SendColonists{
                    .from = g.colony, .pop = 0, .to = g.s.save->planets[static_cast<std::size_t>(planet)].colony};
            }),
        line<sim::SendColonists>(
            Seen::nothing, "nor does the limit tell that somebody of another race has left",
            [](Game& g) -> Order { return sim::SendColonists{.from = neighbour(g), .pop = 7, .to = g.colony}; }),
        line<sim::SellBuilding>(
            Seen::nothing, "the limit does not tell that the building for more people is sold",
            [](Game& g) -> Order { return sim::SellBuilding{.colony = neighbour(g), .building = kMoreRoom}; }),
        line<sim::SellBuilding>(Seen::nothing, "a sold base stays in the window of the star",
                                [](Game& g) -> Order {
                                    g.edit([&](sim::TurnState& t) { t.colonies.w8(g.colony, kBuildings + kBase, 1); });
                                    return sim::SellBuilding{.colony = g.colony, .building = kBase};
                                }),
        line<sim::StoreDesign>(Seen::read, "a design is his own"),
        line<sim::ReadReport>(Seen::nothing, "reading changes his own marks",
                              [](Game&) -> Order { return sim::ReadReport{}; }),
        line<sim::ScrapShips>(Seen::nothing, "the ships still stand there",
                              [](Game& g) -> Order { return sim::ScrapShips{.ships = {g.ships[1]}}; }),
        line<sim::RelocateShips>(Seen::nothing, "his own mark",
                                 [](Game& g) -> Order {
                                     g.edit([&](sim::TurnState& t) {
                                         t.stars.w8(g.theirs, 0x33, t.stars.u8(g.theirs, 0x33) | 2);
                                     });
                                     return sim::RelocateShips{.from = static_cast<std::int16_t>(g.own),
                                                               .to = static_cast<std::int16_t>(g.theirs)};
                                 }),
        line<sim::EngageStar>(Seen::read, "the mark that he holds his fire is his own"),
        line<sim::UnloadTransports>(Seen::nothing, "the transports still stand there",
                                    [](Game& g) -> Order {
                                        g.put(g.ships[2], g.own);
                                        g.edit([&](sim::TurnState& t) { t.colonies.w16(g.colony, 0x130, 0); });
                                        return sim::UnloadTransports{.colony = g.colony, .ships = {g.ships[2]}};
                                    }),
        line<sim::PortalAttack>(Seen::read, "an order to leave like any other (#1185)"),
        line<sim::TreatConquered>(Seen::nothing, "people are killed or become citizens turn by turn",
                                  [](Game& g) -> Order { return sim::TreatConquered{.colony = g.colony}; }),
        line<sim::ChoosePicksAgain>(Seen::nothing, "the new race comes with the turn",
                                    [](Game& g) -> Order {
                                        g.edit([](sim::TurnState& t) { t.players.w8(1, 0x155, 3); });
                                        const auto state = save::to_turn_state(*g.s.save, "test");
                                        REQUIRE(state.has_value());
                                        const auto owned =
                                            sim::pending_picks_again(*state, app::play_rules(g.s)->picks_again, 1);
                                        REQUIRE(owned.has_value());
                                        return sim::ChoosePicksAgain{.picks = owned->to_picks()};
                                    }),
        line<sim::RenameShip>(Seen::at_once, "a ship has one name for all; it tells no plan",
                              [](Game& g) -> Order { return sim::RenameShip{.ship = g.ships[1], .name = "Other"}; }),
        line<sim::AnswerEmpire>(Seen::read, "as the talks"),
        line<sim::TalkScene>(Seen::read, "only draws numbers"),
        line<sim::SendSpies>(Seen::nothing, "the report leaves them out (#1521)",
                             [](Game& g) -> Order {
                                 g.edit([](sim::TurnState& t) { t.players.w8(1, 0xE57 + 1, 5); });
                                 return sim::SendSpies{.from = 1, .to = 0, .count = 3};
                             }),
        line<sim::OpenBuildScreen>(Seen::nothing, "opens a screen",
                                   [](Game& g) -> Order {
                                       // A game begun now: its screen makes the original's design (#1818).
                                       g.s.sidecar = save::Sidecar{.mode = save::SidecarMode::modern,
                                                                   .options = {std::string{sim::kOriginalWays}}};
                                       return sim::OpenBuildScreen{};
                                   }),
        line<sim::SeeColoniesList>(Seen::nothing, "opens a screen",
                                   [](Game&) -> Order { return sim::SeeColoniesList{}; }),
        line<sim::LeaveGame>(Seen::read, "only the host of a network game gives it, and all see it at once"),
        line<sim::AnswerMod>(Seen::read, "the game stays as it is, only the script of the mod hears it (#2845)"),
    };
}

}  // namespace

TEST_CASE("orders seen: what the other person at the computer sees of each order before the turn runs",
          "[app][hotseat][commands]") {
    std::set<std::size_t> named;
    for (const Line& l : table()) {
        named.insert(l.kind);
        INFO("order type " << l.kind << ": " << l.why);
        CHECK((l.seen == Seen::read) == !l.order);
        if (!l.order) {
            continue;
        }
        Game g;
        g.put(g.ships[1], g.theirs);  // one of his ships stands before the eyes of the other
        g.put(g.ships[0], g.own);
        // The order first: it may need something in the game, which the other one sees as well.
        const Order order = l.order(g);
        const std::string before = everything(g);
        g.give(order);
        const std::string difference = first_difference(before, everything(g));
        INFO(sim::to_text({.player = 1, .order = order}) << "\n  was: " << difference);
        CHECK(difference.empty() == (l.seen == Seen::nothing));
        if (l.seen == Seen::nothing) {
            g.save_and_load();
            CHECK(first_difference(before, everything(g)).empty());
        }
    }
    CHECK(named.size() == std::variant_size_v<Order>);  // every kind of order has a line
}

namespace {

// The buildings that tell on more than their colony, and what of it stands in the game beside the flag.
void build(Game& g, int building) {
    constexpr int kPlanetOfColony = 0x02, kClimate = 8;
    g.edit([&](sim::TurnState& t) {
        t.colonies.w8(g.colony, kBuildings + building, 1);
        const int mask = building == 3 ? 0x3F : building == 14 ? 0x40 : building == 45 ? 0x39 : 0;
        if (mask != 0) {
            t.stars.w8(g.own, mask, t.stars.u8(g.own, mask) | 2);
        }
        if (building == 23 || building == 24 || building == 28) {  // a shield over a radiated planet
            t.planets.w8(t.colonies.i16(g.colony, kPlanetOfColony), kClimate, 1);
            t.colonies.w8(g.colony, static_cast<int>(save::kColonyPlanetTypeOffset), 2);
        }
    });
}

// A ship of an empire on its way to the home of the second person, 3 parsecs out; its box says 6 turns.
int under_way(Game& g, int owner = 0) {
    constexpr int kShipTrip = 500;
    int ship = -1;
    g.edit([&](sim::TurnState& t) {
        for (int i = 0; i < t.num_ships && ship < 0; ++i) {
            ship = t.ships.i8(i, kShipOwner) == owner && t.ships.u8(i, kShipMode) == 0 ? i : -1;
        }
        REQUIRE(ship >= 0);
        const int x = t.stars.u16(g.own, kStarX);
        t.ships.w8(ship, kShipMode, 1);
        t.ships.w16(ship, kShipStar, kShipTrip + g.own);
        t.ships.w16(ship, kShipX, x > 100 ? x - 90 : x + 90);
        t.ships.w16(ship, kShipY, t.stars.u16(g.own, kStarY));
        t.ships.w8(ship, kShipTurns, 6);
    });
    return ship;
}

// Lets the first person fly anywhere, so that a trip to every star has a plan.
void far_range(Game& g) {
    g.edit([](sim::TurnState& t) {
        for (int app = 0; app < 0xD4; ++app) {
            t.players.w8(0, 0x117 + app, 3);
        }
        t.players.w16(0, 0x324, 100);  // the supply range, in parsecs
    });
}

// A ship of the first person sets out for the home of the second one by an order of his own.
int sets_out(Game& g) {
    int ship = -1;
    g.edit([&](sim::TurnState& t) {
        for (int i = 0; i < t.num_ships && ship < 0; ++i) {
            ship = t.ships.i8(i, kShipOwner) == 0 && t.ships.u8(i, kShipMode) == 0 ? i : -1;
        }
        REQUIRE(ship >= 0);
    });
    g.s.viewer = 0;
    const sim::MoveShips order{.ships = {static_cast<std::uint16_t>(ship)}, .star = static_cast<std::uint8_t>(g.own)};
    const auto r = app::issue_command(g.s, {.player = 0, .order = order});
    INFO(r.message);
    REQUIRE(r.ok());
    return ship;
}

}  // namespace

// Every building there is to sell (#2099): neither the windows nor his own plans, turns and prices tell the first
// person that it is gone.
TEST_CASE("orders seen: the sale of any building shows the other person nothing before the turn runs",
          "[app][hotseat][commands]") {
    constexpr int kCapital = 9, kLast = 48;
    for (int building = 1; building <= kLast; ++building) {
        if (building == kCapital) {
            continue;
        }
        Game g;
        far_range(g);
        build(g, building);
        under_way(g);
        const std::string before = everything(g);
        g.give(sim::SellBuilding{.colony = g.colony, .building = static_cast<std::uint8_t>(building)});
        INFO("building " << building);
        const std::string difference = first_difference(before, everything(g));
        CHECK(difference == "");
        g.save_and_load();
        CHECK(first_difference(before, everything(g)) == "");
    }
}

namespace {

// Two games alike in which the first person's ship flies to the home of the second one, who has building 45 there. The
// sale in `held` is kept from the others, the one in `at_once` counts at once, as in the original.
struct Sold {
    Game held;
    Game at_once;
    int ship = -1;
    int slowed = 0;

    // Before the sale.
    Sold() {
        for (Game* g : {&held, &at_once}) {
            far_range(*g);
            build(*g, 45);
            ship = sets_out(*g);
        }
        slowed = turns(held);
    }
    [[nodiscard]] int turns(const Game& g) const {
        return int{g.s.save->ships[static_cast<std::size_t>(ship)].trip_turns_left};
    }
    void sell() {
        const sim::SellBuilding sale{.colony = held.colony, .building = 45};
        held.give(sale);
        at_once.s.game_mode = save::SidecarMode::classic;
        at_once.give(sale);
        at_once.s.game_mode = save::SidecarMode::modern;
    }
    // Both turns run; the two games are then the same to the byte.
    void same_after_the_turn() {
        for (Game* g : {&held, &at_once}) {
            REQUIRE(app::end_turn(g->s) == "");
        }
        CHECK(turns(held) == turns(at_once));
        const auto a = save::serialize_save(*held.s.save, "test");
        const auto b = save::serialize_save(*at_once.s.save, "test");
        REQUIRE(a.has_value());
        REQUIRE(b.has_value());
        CHECK((*a == *b));
    }
};

// The turns of a ship in flight in the map that `viewer` gets.
int on_the_map_of(Game& g, int viewer, int ship) {
    g.edit([](sim::TurnState& t) { t.players.w8(1, kSeesAll, 1); });
    g.s.viewer = static_cast<std::uint16_t>(viewer);
    const auto map = app::session_galaxy_view(g.s);
    REQUIRE(map.has_value());
    for (const sim::FleetSight& f : map->fleets) {
        const auto slot = save::slot_of_fleet(*g.s.save, f);
        if (slot && static_cast<int>(*slot) == ship) {
            return int{f.route_eta};
        }
    }
    return -1;
}

}  // namespace

// The building that slows other empires' ships near its star (#2099): the sale takes effect when the turn runs, and
// then the game is the same as if it had taken effect at once. In Classic it does at once, as in the original.
TEST_CASE("orders seen: a sold building stops slowing the others' ships when the turn runs", "[app][hotseat]") {
    Sold games;
    games.sell();
    CHECK(games.turns(games.held) == games.slowed);
    CHECK(games.turns(games.at_once) < games.slowed);  // Classic: the box says so at once
    // A game of the Remake that Classic has loaded is stored and recorded in the same way.
    Sold loaded;
    loaded.held.s.program_mode = save::SidecarMode::classic;
    loaded.sell();
    CHECK(loaded.turns(loaded.held) == loaded.slowed);

    // The seller reads the new turns at once, also in the copy for another computer.
    const int free = games.turns(games.at_once);
    const auto ship = static_cast<std::size_t>(games.ship);
    CHECK(int{save::shown_turns(*games.held.s.save, ship, 1)} == free);
    CHECK(int{save::shown_turns(*games.held.s.save, ship, 0)} == games.slowed);
    CHECK(int{save::as_seen_by(*games.held.s.save, 1).ships[ship].trip_turns_left} == free);
    CHECK(int{save::as_seen_by(*games.held.s.save, 0).ships[ship].trip_turns_left} == games.slowed);
    games.held.save_and_load();  // a save between the seats keeps it held
    CHECK(games.turns(games.held) == games.slowed);
    CHECK(int{save::shown_turns(*games.held.s.save, ship, 1)} == free);
    games.same_after_the_turn();
}

// What the seller plans his defence with (#2110): the map and the fleet's box of a computer empire that flies to him.
TEST_CASE("orders seen: the seller reads the new turns of a fleet that comes, the other person the old ones",
          "[app][hotseat]") {
    Game g;
    build(g, 45);
    const int ship = under_way(g, 2);
    CHECK(on_the_map_of(g, 1, ship) == 6);
    g.give(sim::SellBuilding{.colony = g.colony, .building = 45});
    const int now = int{save::shown_turns(*g.s.save, static_cast<std::size_t>(ship), 1)};
    CHECK(now != 6);
    CHECK(on_the_map_of(g, 1, ship) == now);
    CHECK(on_the_map_of(g, 0, ship) == 6);
    for (const int viewer : {0, 1}) {
        const auto who = static_cast<std::uint16_t>(viewer);
        const auto options = app::session_view_options(g.s);
        const auto fleets = save::to_fleets_view(*g.s.save, who, "test", options);
        REQUIRE(fleets.has_value());
        bool found = false;
        for (std::size_t icon = 0; icon < fleets->icons.size(); ++icon) {
            const auto box = save::to_fleet_panel_view(*g.s.save, who, icon, "test", options);
            REQUIRE(box.has_value());
            if (!box->ships.empty() && int{box->ships.front().slot} == ship) {
                found = true;
                CHECK(int{box->transit_eta} == (viewer == 1 ? now : 6));
            }
        }
        CHECK(found);
    }
}

TEST_CASE("orders seen: a held sale is taken back with the order, and runs without its notes", "[app][hotseat]") {
    Sold games;
    games.sell();
    games.held.s.viewer = 1;
    REQUIRE(games.held.s.undo.take_back(games.held.s).has_value());
    CHECK(games.held.s.save->before_orders == save::BeforeOrders{});
    CHECK(int{save::shown_turns(*games.held.s.save, static_cast<std::size_t>(games.ship), 1)} == games.slowed);

    // A turn of a recording has no notes any more: the star's mask alone says what is held.
    Sold bare;
    bare.sell();
    auto next = std::make_shared<save::SaveFile>(*bare.held.s.save);
    next->before_orders = {};
    bare.held.s.save = std::move(next);
    bare.same_after_the_turn();
}

TEST_CASE("orders seen: two buildings that slow ships at one star, both sold", "[app][hotseat]") {
    Sold games;
    std::uint16_t second = 0;
    for (Game* g : {&games.held, &games.at_once}) {
        g->edit([&](sim::TurnState& t) {
            t.ships.w8(g->ships[0], kShipKind, 1);
            t.stars.w8(g->own, 0x37, 1);
        });
        const auto planet = static_cast<std::int16_t>(free_planet(*g));
        g->order(sim::FoundByShip{.ship = g->ships[0], .planet = planet});
        g->begin_turn();
        second = g->s.save->planets[static_cast<std::size_t>(planet)].colony;
        g->edit([&](sim::TurnState& t) { t.colonies.w8(second, kBuildings + 45, 1); });
    }
    games.sell();
    CHECK(games.turns(games.held) == games.slowed);
    CHECK(games.turns(games.at_once) == games.slowed);  // the other one still slows them
    const sim::SellBuilding sale{.colony = second, .building = 45};
    games.held.give(sale);
    games.at_once.s.game_mode = save::SidecarMode::classic;
    games.at_once.give(sale);
    games.at_once.s.game_mode = save::SidecarMode::modern;
    CHECK(games.turns(games.held) == games.slowed);
    CHECK(games.turns(games.at_once) < games.slowed);
    games.same_after_the_turn();
}

TEST_CASE("orders seen: the export to the original's file lets a held sale take effect", "[app][hotseat][cli]") {
    Sold games;
    games.sell();
    const auto dir = test::unique_root("orders-seen-export");
    std::filesystem::create_directories(dir);
    const auto in = dir / "GAME.omsave";
    const auto out = dir / "SAVE1.GAM";
    REQUIRE(app::write_game_save(games.held.s, *games.held.s.save, in) == "");
    const std::string from = in.string();
    const std::string to = out.string();
    const std::vector<std::string_view> args{"save", "convert", from, to};
    std::ostringstream said;
    std::ostringstream err;
    const int code = cli::Tool{}.run(args, said, err);
    INFO(said.str() << err.str());
    REQUIRE(code == 0);
    const auto exported = save::read_save_file(out);
    REQUIRE(exported.has_value());
    CHECK(int{exported->ships[static_cast<std::size_t>(games.ship)].trip_turns_left} == games.turns(games.at_once));
    CHECK((exported->stars[static_cast<std::size_t>(games.held.own)].raw[0x39] & 2) == 0);
}

// A recording brings the notes of a change and those of the running game together (#1993, #2099).
TEST_CASE("orders seen: of two lines about the turns of one ship the first counts", "[app][hotseat]") {
    Game g;
    const auto ship = static_cast<std::size_t>(g.ships[1]);
    const save::HeldTurns held{.slot = static_cast<std::uint16_t>(ship), .empire = 1, .turns = 3, .others = true};
    save::SaveFile game = *g.s.save;
    game.before_orders.turns = {held};
    std::vector<std::string> lines = save::before_orders_lines(game);
    REQUIRE(lines.size() == 1);
    game.before_orders.turns.front().turns = 4;
    lines.push_back(save::before_orders_lines(game).front());
    save::read_before_orders(game, lines);
    REQUIRE(game.before_orders.turns.size() == 1);
    CHECK(int{save::shown_turns(game, ship, 0)} == 3);
}

TEST_CASE("orders seen: a recording plays a turn in which a held sale took effect", "[app][hotseat][replay]") {
    Game g;
    g.s.comforts.replays = true;
    g.s.files = std::make_unique<content::DataFiles>(test::make_galaxy_data("orders-seen-replay"));
    far_range(g);
    build(g, 45);
    sets_out(g);
    g.give(sim::SellBuilding{.colony = g.colony, .building = 45});
    (void)app::finish_seat(g.s);  // a change between two seats, which takes no notes with it
    REQUIRE(app::end_turn(g.s) == "");
    REQUIRE(app::end_turn(g.s) == "");
    auto player = app::ReplayPlayer::open(g.s);
    INFO((player ? std::string{} : player.error()));
    REQUIRE(player.has_value());
    while ((*player)->step()) {
    }
    CHECK((*player)->problem() == "");
}

// An officer dismissed or moved while his ship flies changes its turns at once; only his empire reads that (#2114).
TEST_CASE("orders seen: the others read the old turns of a ship whose officer was dismissed", "[app][hotseat]") {
    Game g;
    const auto ship = static_cast<std::size_t>(g.ships[1]);
    g.edit([&](sim::TurnState& t) {
        t.ships.w8(g.ships[1], kShipMode, 1);
        t.ships.w8(g.ships[1], kShipTurns, 3);
    });
    const save::SaveFile before = *g.s.save;
    g.edit([&](sim::TurnState& t) { t.ships.w8(g.ships[1], kShipTurns, 5); });
    save::SaveFile next = *g.s.save;
    const auto now = save::to_turn_state(next, "test");
    REQUIRE(now.has_value());
    save::hold_back_orders(next, before, {.player = 1, .order = sim::LeaderOrders{}}, *now, *app::play_rules(g.s));
    CHECK(int{save::shown_turns(next, ship, 0)} == 3);
    CHECK(int{save::shown_turns(next, ship, 1)} == 5);
    CHECK(int{save::as_seen_by(next, 0).ships[ship].trip_turns_left} == 3);
    g.s.save = std::make_shared<const save::SaveFile>(std::move(next));
    g.save_and_load();
    CHECK(int{save::shown_turns(*g.s.save, ship, 0)} == 3);
    // The first person has read new turns of this ship already, after a sale of his own: they stay his, whichever of
    // the two notes stands first.
    const save::HeldTurns own{.slot = static_cast<std::uint16_t>(ship), .empire = 0, .turns = 2, .others = false};
    for (const bool first : {true, false}) {
        INFO("his own note first: " << first);
        save::SaveFile both = *g.s.save;
        both.before_orders.turns.insert(first ? both.before_orders.turns.begin() : both.before_orders.turns.end(), own);
        CHECK(int{save::shown_turns(both, ship, 0)} == 2);
        CHECK(int{save::shown_turns(both, ship, 1)} == 5);
        CHECK(int{save::shown_turns(both, ship, 2)} == 3);
        for (const int viewer : {0, 1, 2}) {  // the whole table says the same as the single ship
            std::optional<save::SaveFile> copy;
            CHECK(save::with_held_turns(both, viewer, copy).ships[ship].trip_turns_left ==
                  save::shown_turns(both, ship, viewer));
        }
    }
}

namespace {

constexpr int kPilot = 5, kSpeed = 0x6C, kNavigator = 0x6B, kOfficer = 0x74;

// Two ships of the second person fly to a star with a pilot on the second one, `away` units out, one step faster than
// `speed` because of him; their turns are those the game counts.
void piloted(Game& g, int star, int away, int speed) {
    g.s.sidecar = save::Sidecar{.mode = save::SidecarMode::modern, .options = {"fix.leaders.navigator_at_once"}};
    g.edit([&](sim::TurnState& t) {
        t.leaders.w8(kPilot, 0x23, 0);  // an officer for ships
        t.leaders.w8(kPilot, 0x2B, 2);  // a pilot
        t.leaders.w16(kPilot, 0x35, g.ships[1]);
        t.leaders.w8(kPilot, 0x37, 0);
        t.leaders.w8(kPilot, 0x39, 1);
        t.leaders.w8(kPilot, 0x3A, 1);
        t.ships.w8(g.ships[2], kShipKind, 0);  // a warship at home, for the pilot who is moved
        const int x = t.stars.u16(star, kStarX);
        for (const std::uint16_t ship : {g.ships[0], g.ships[1]}) {
            t.ships.w8(ship, kShipMode, 1);
            t.ships.w16(ship, kShipStar, 500 + star);
            t.ships.w16(ship, kShipX, x > away ? x - away : x + away);
            t.ships.w16(ship, kShipY, t.stars.u16(star, kStarY));
            t.ships.w8(ship, kSpeed, speed);
            t.ships.w8(ship, kNavigator, 0);
            t.ships.w8(ship, kShipTurns, 99);
            t.ships.w16(ship, kOfficer, ship == g.ships[1] ? kPilot : 0xFFFF);
        }
    });
    g.give(sim::SetTaxRate{10});  // any order lets the fleet follow its pilot
    g.begin_turn();
}

// The ships in the copy that the first person gets at another computer.
std::vector<save::Ship> copied_ships(const Game& g) {
    const auto copy = save::copy_for(*g.s.save, 0, app::session_view_options(g.s), g.s.journal, "test");
    REQUIRE(copy.has_value());
    return copy->ships;
}

int real_turns(const Game& g, std::uint16_t ship) {
    return int{g.s.save->ships[ship].trip_turns_left};
}

// The first person has building 45 at home; the colony.
std::uint16_t slows_at_home(Game& g) {
    std::uint16_t out = 0;
    g.edit([&](sim::TurnState& t) {
        out = home_of(t, 0).second;
        t.colonies.w8(out, kBuildings + 45, 1);
        t.stars.w8(g.theirs, 0x39, t.stars.u8(g.theirs, 0x39) | 1);
    });
    return out;
}
// He sells it.
void first_sells(Game& g, std::uint16_t home) {
    g.s.viewer = 0;
    const auto sold =
        app::issue_command(g.s, {.player = 0, .order = sim::SellBuilding{.colony = home, .building = 45}});
    INFO(sold.message);
    REQUIRE(sold.ok());
}

}  // namespace

// The same with the officer himself: he leaves the fleet in every way there is, and then its ships leave the map. At
// this computer and in the copy for another one the first person reads the turns from before (#2114).
TEST_CASE("orders seen: a pilot who leaves his fleet in flight tells the others nothing", "[app][hotseat][commands]") {
    for (const auto action : {sim::LeaderAction::dismiss, sim::LeaderAction::pool, sim::LeaderAction::assign}) {
        INFO("action " << static_cast<int>(action));
        Game g;
        piloted(g, g.theirs, 300, 1);
        const int with_him = real_turns(g, g.ships[0]);
        REQUIRE(with_him < 99);
        REQUIRE(on_the_map_of(g, 0, g.ships[0]) == with_him);
        const std::string before = everything(g);
        const auto copy = copied_ships(g);
        const std::uint16_t post = action == sim::LeaderAction::assign ? g.ships[2] : std::uint16_t{0};
        g.give(sim::LeaderOrders{.steps = {{.action = action, .leader = kPilot, .target = post}}});
        const int without = real_turns(g, g.ships[0]);
        REQUIRE(without > with_him);
        CHECK(on_the_map_of(g, 1, g.ships[0]) == without);
        const auto unchanged = [&](std::string_view when) {
            INFO(when);
            CHECK(first_difference(before, everything(g)) == "");
            CHECK((copied_ships(g) == copy));
        };
        unchanged("he has left");
        g.save_and_load();
        unchanged("he has left, loaded");
        g.give(sim::ScrapShips{.ships = {g.ships[0], g.ships[1]}});
        unchanged("the fleet is scrapped");
        g.save_and_load();
        unchanged("the fleet is scrapped, loaded");
    }
}

// The first person sells the building that slows the fleet after its pilot has left it: the new count would be higher
// than the one before, which only the other order explains (#2114).
TEST_CASE("orders seen: a sale of his own does not tell the seller that a fleet has lost its pilot",
          "[app][hotseat][commands]") {
    Game g;
    const std::uint16_t home = slows_at_home(g);
    piloted(g, g.theirs, 450, 2);
    const int slowed = real_turns(g, g.ships[0]);
    g.give(sim::LeaderOrders{.steps = {{.action = sim::LeaderAction::dismiss, .leader = kPilot}}});
    REQUIRE(real_turns(g, g.ships[0]) > slowed);
    first_sells(g, home);
    CHECK(on_the_map_of(g, 0, g.ships[0]) == slowed);  // the map names a fleet by its first ship
    for (const std::uint16_t ship : {g.ships[0], g.ships[1]}) {
        CHECK(int{save::shown_turns(*g.s.save, ship, 0)} == slowed);
        CHECK(int{copied_ships(g)[ship].trip_turns_left} == slowed);
    }
}

// Ships of a fleet that comes are scrapped before the first person sells that building. He still sees them fly, so they
// get faster for him like the rest: he sees the same as after a sale without any other order (#2114).
TEST_CASE("orders seen: the seller's sale counts for ships that are scrapped already", "[app][hotseat][commands]") {
    const auto start = [](Game& g) {
        const std::uint16_t home = slows_at_home(g);
        piloted(g, g.theirs, 450, 2);
        return home;
    };
    Game alone;
    const std::uint16_t home = start(alone);
    const int slowed = real_turns(alone, alone.ships[0]);
    first_sells(alone, home);
    const int free = int{save::shown_turns(*alone.s.save, alone.ships[0], 0)};
    REQUIRE(free < slowed);
    const std::string sale_alone = everything(alone);
    const auto copy_alone = copied_ships(alone);
    for (const bool whole : {false, true}) {
        INFO("the whole fleet: " << whole);
        Game g;
        (void)start(g);
        g.give(sim::ScrapShips{.ships = whole ? std::vector<std::uint16_t>{g.ships[0], g.ships[1]}
                                              : std::vector<std::uint16_t>{g.ships[0]}});
        first_sells(g, home);
        CHECK(first_difference(sale_alone, everything(g)) == "");
        CHECK((copied_ships(g) == copy_alone));
        g.save_and_load();
        CHECK(first_difference(sale_alone, everything(g)) == "");
    }
    // The ship with the pilot is scrapped: the other one gets slower, so the whole fleet keeps its old turns.
    Game g;
    (void)start(g);
    g.give(sim::ScrapShips{.ships = {g.ships[1]}});
    REQUIRE(real_turns(g, g.ships[0]) > slowed);
    first_sells(g, home);
    for (const std::uint16_t ship : {g.ships[0], g.ships[1]}) {
        CHECK(int{save::shown_turns(*g.s.save, ship, 0)} == slowed);
        CHECK(int{copied_ships(g)[ship].trip_turns_left} == slowed);
    }
}

// Ships under way near a base with communication take orders, and then the others do not see their goal (#1265). The
// base is sold: they would see it at once.
TEST_CASE("orders seen: a sold base does not show the others the goal of the ships it reached",
          "[app][hotseat][commands]") {
    for (const int technology : {0xB0, 0xB4}) {
        for (const int building : {8, 40, 41}) {
            INFO("technology " << technology << ", building " << building);
            Game g;
            g.edit([&](sim::TurnState& t) {  // no other base, which would go on reaching the ship
                for (const int base : {8, 40, 41}) {
                    t.colonies.w8(g.colony, kBuildings + base, 0);
                }
            });
            build(g, building);
            const int ship = under_way(g, 1);
            g.edit([&](sim::TurnState& t) {
                const int x = t.stars.u16(g.own, kStarX);
                t.players.w8(1, 0x117 + technology, 3);
                t.stars.w8(g.own, technology == 0xB0 ? 0x3C : 0x3B, 2);
                t.ships.w16(ship, kShipX, x > 100 ? x - 50 : x + 50);
            });
            const auto takes_orders = [&g, ship] {
                const auto state = save::to_turn_state(*g.s.save, "test");
                REQUIRE(state.has_value());
                return sim::ship_takes_orders(*state, ship);
            };
            REQUIRE(takes_orders());
            const std::string before = everything(g);
            const auto copy = copied_ships(g);
            g.give(sim::SellBuilding{.colony = g.colony, .building = static_cast<std::uint8_t>(building)});
            REQUIRE_FALSE(takes_orders());  // for the seller it counts at once
            CHECK(first_difference(before, everything(g)) == "");
            CHECK((copied_ships(g) == copy));
            g.save_and_load();
            CHECK(first_difference(before, everything(g)) == "");
        }
    }
}

// A save of somebody else can hold tens of thousands of these notes, and every look at the map goes through them
// (#2355).
TEST_CASE("orders seen: a second note about the turns of a ship is left out, as the game writes one",
          "[app][hotseat][saves]") {
    Game g;
    save::SaveFile game = *g.s.save;
    const auto line = [&](int empire, int turns, int others) {
        return std::format("{} turns {} {} {} {}", save::full_stardate(game), g.ships[1], empire, turns, others);
    };
    std::vector<std::string> lines{line(1, 9, 1), line(0, 7, 0), line(1, 5, 0)};
    const std::vector<std::string> right = lines;
    for (int n = 0; n < 1000; ++n) {
        lines.push_back(line(n % 2, n % 100, n % 3 == 0 ? 1 : 0));
    }
    save::read_before_orders(game, lines);
    CHECK(game.before_orders.turns.size() == right.size());
    CHECK(save::before_orders_lines(game) == right);
    CHECK(int{save::shown_turns(game, g.ships[1], 0)} == 7);
    CHECK(int{save::shown_turns(game, g.ships[1], 1)} == 5);
}

// A free planet of the first person's home, settled by the second one, radiated and shielded: what stands beside the
// first person's own colony on the colony screen (#2112).
TEST_CASE("orders seen: a sold shield beside the other person's colony shows him nothing", "[app][hotseat]") {
    Game g;
    const std::uint16_t colony = neighbour(g);
    g.edit([&](sim::TurnState& t) {
        t.colonies.w8(colony, kBuildings + 23, 1);
        t.planets.w8(t.colonies.i16(colony, 0x02), 8, 1);
        t.colonies.w8(colony, static_cast<int>(save::kColonyPlanetTypeOffset), 2);
    });
    const std::string before = everything(g);
    g.order(sim::SellBuilding{.colony = colony, .building = 23});
    CHECK(first_difference(before, everything(g)) == "");
}

// The exception (docs/re/hotseat.md): who is offered a star system is told how many people live there now.
TEST_CASE("orders seen: the offer of a star system names the colonists who are there now", "[app][hotseat]") {
    Game g;
    const std::uint16_t colony = neighbour(g);
    const auto offered = [&g] { return app::offered_colonists(*g.s.save, 1, static_cast<std::size_t>(g.theirs)); };
    const auto shown = [&g, colony] {
        return int{save::shown_population(*g.s.save, colony, 0, app::session_view_options(g.s))};
    };
    CHECK(offered() == 8);
    g.order(sim::SendColonists{.from = colony, .pop = 7, .to = g.colony});
    CHECK(offered() == 7);
    CHECK(shown() == 8);  // everywhere else he learns it with the turn
    CHECK(app::offered_colonists(*g.s.save, 2, static_cast<std::size_t>(g.theirs)) == 0);
    CHECK(app::offered_colonists(*g.s.save, 1, 9999) == 0);
}
