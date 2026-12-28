// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Several people at one computer: what the others see of every kind of order before the turn runs (#1617, docs/re/
// hotseat.md). One table for all of them: a new order does not compile without a line here. The Remake keeps an order
// to itself, except where the world has changed for everybody: a colony was founded, a star or a ship got a name, a
// leader was hired, two empires have agreed on something. No game data.
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <functional>
#include <optional>
#include <set>
#include <string>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/save/before_orders.hpp"
#include "openmoo2/save/build_screen.hpp"
#include "openmoo2/save/colonies_list.hpp"
#include "openmoo2/save/colony_panel.hpp"
#include "openmoo2/save/colony_state.hpp"
#include "openmoo2/save/leaders_screen.hpp"
#include "openmoo2/save/planets_list.hpp"
#include "openmoo2/sim/colony_orders.hpp"
#include "openmoo2/sim/picks_again.hpp"
#include "openmoo2/sim/player_view.hpp"
#include "openmoo2/sim/remembered_rules.hpp"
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

// A ship of the first person on its way to the home of the second one, 3 parsecs out; its box says 6 turns.
int under_way(Game& g) {
    constexpr int kShipTrip = 500;
    int ship = -1;
    g.edit([&](sim::TurnState& t) {
        for (int i = 0; i < t.num_ships && ship < 0; ++i) {
            ship = t.ships.i8(i, kShipOwner) == 0 && t.ships.u8(i, kShipMode) == 0 ? i : -1;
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

// The building that slows other empires' ships near its star (#2099): the sale takes effect when the turn runs, and
// then the game is the same as if it had taken effect at once. In Classic it does at once, as in the original.
TEST_CASE("orders seen: a sold building stops slowing the others' ships when the turn runs", "[app][hotseat]") {
    Game held;
    Game at_once;
    int ship = -1;
    for (Game* g : {&held, &at_once}) {
        far_range(*g);
        build(*g, 45);
        ship = sets_out(*g);
    }
    const auto turns = [&ship](const Game& g) {
        return int{g.s.save->ships[static_cast<std::size_t>(ship)].trip_turns_left};
    };
    const int slowed = turns(held);
    const sim::SellBuilding sale{.colony = held.colony, .building = 45};
    held.give(sale);
    at_once.s.program_mode = save::SidecarMode::classic;
    at_once.give(sale);
    at_once.s.program_mode = save::SidecarMode::modern;
    CHECK(turns(held) == slowed);
    CHECK(turns(at_once) < slowed);  // Classic: the box says so at once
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
