// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A random walk through whole campaigns (#2524, #2543, #2525): maps that take ships and leaders under changing limits,
// the player's choices, victories and defeats, saves and loads in between, captured, lost and refitted ships, full
// tables. A model beside it knows every ship by its name and every leader by the number. After each step the game and
// the model must agree: nobody is lost, nobody is there twice. Made-up data only.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <format>
#include <map>
#include <memory>
#include <random>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "../../src/app/src/campaign_start.hpp"
#include "../campaign/campaign_support.hpp"
#include "../new_game_input.hpp"
#include "openmoo2/app/campaign_game.hpp"
#include "openmoo2/app/rules_of_game.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/campaign/bag.hpp"
#include "openmoo2/campaign/run_file.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/sim/campaign_fleet.hpp"
#include "openmoo2/sim/campaign_marks.hpp"
#include "openmoo2/sim/leader_orders.hpp"
#include "running_game.hpp"

using namespace openmoo2;
using campaign::Bag;
using sim::FleetShip;
using sim::ShipPass;

namespace {

constexpr int kTreasury = 0x32, kDesigns = 0x326;
constexpr int kOwner = 0x63, kMode = 0x64, kOfficer = 0x74, kDesignOwner = 0x5D;
constexpr int kInRefit = 4, kNoShip = 5, kInYard = 6;
constexpr int kKind = 0x23, kAssigned = 0x35, kStatus = 0x39, kEmployer = 0x3A;
constexpr int kIdle = 0, kOnPost = 1, kLastServing = 3, kDead = 0xFE, kFree = 0xFF, kNobody = 0xFF;
constexpr int kMaps = 6;
constexpr std::string_view kReserve = "First";  // the text of "first.title"

// What has happened in all walks together: a walk in which nothing happens proves nothing.
struct Tally {
    int maps = 0, came = 0, waited = 0, too_large = 0, no_room = 0, officer_with_ship = 0, officer_waits = 0,
        reserves = 0, cleared = 0, choices = 0, left_by_choice = 0, defeats = 0, loads = 0, lost = 0, taken = 0,
        captured_came = 0, refits_open = 0, refits_done = 0, dismissed = 0, died = 0, hired_anew = 0, reserved = 0,
        full_tables = 0, designs_came = 0, designs_wait = 0, turns = 0, twice = 0, most_waiting = 0, robbed = 0,
        freed = 0;
};

class Walk {
public:
    Walk(unsigned seed, Tally& tally)
        : luck_(seed), tally_(tally), g_(test::saves::running_game("campaign-walk", save::SidecarMode::modern)) {
        build_campaign();
        auto built = save::build_new_game_save(settings(true), "new");
        REQUIRE(built.has_value());
        tactical_ = std::move(*built);
        built = save::build_new_game_save(settings(false), "new");
        REQUIRE(built.has_value());
        strategic_ = std::move(*built);
        file_.ruler = "R";
        file_.files = campaign::pack_files(package_->files);
    }

    void go() {
        campaign::Run run = campaign::start_run(*package_, campaign::Level::normal, 5);
        for (int steps = 0; run.station.starts_with("m") || run.station == "first"; ++steps) {
            REQUIRE(steps < 60);
            enter(run);
            const int events = pick(0, 9);
            for (int n = 0; n < events; ++n) {
                happens();
                agrees();
            }
            run = ends(run);
        }
    }

private:
    // Not std::uniform_int_distribution: each compiler has its own, and a walk must be the same everywhere.
    int pick(int low, int high) { return low + static_cast<int>(luck_() % static_cast<unsigned>(high - low + 1)); }
    bool chance(int percent) { return pick(1, 100) <= percent; }
    static save::NewGameStateInput settings(bool tactical) {
        sim::NewGameSettings s;
        s.players = 3;
        s.galaxy_size = 0;
        s.tech_level = 1;
        s.tactical_combat = tactical;
        return test::make_input(s, 1207, test::plain_picks());
    }

    // The first map and six behind it in a row. What each one takes, reserves and clears is drawn.
    void build_campaign() {
        std::string json = test::with(test::small_campaign(), "\"to\": \"good\"", "\"to\": \"m1\"");
        std::string maps;
        for (int n = 1; n <= kMaps; ++n) {
            std::string bring;
            bool grouped = false;
            const auto part = [&bring](const std::string& text) { bring += (bring.empty() ? "" : ", ") + text; };
            if (n == kMaps || chance(75)) {
                std::string ships = std::format(R"("max_hull": {})", pick(1, 5));
                const int choose = pick(0, 9);
                if (chance(60)) {
                    ships += std::format(R"(, "choose": {})", choose);
                    if (choose > 0 && chance(60)) {
                        ships += std::format(R"(, "at_least": {}, "reserve": "escort")", pick(1, choose));
                    }
                }
                grouped = chance(40);
                if (grouped) {
                    ships += R"(, "group": "veterans")";
                }
                part(R"("ships": { )" + ships + " }");
            }
            if (chance(75)) {
                part(chance(50) ? R"("leaders": {})" : std::format(R"("leaders": {{ "choose": {} }})", pick(0, 5)));
            }
            if (chance(60)) {
                part(R"("designs": true)");
            }
            std::string more = bring.empty() ? "" : R"("bring": { )" + bring + " },\n";
            if (chance(60)) {
                more += std::format(R"("reserved_leaders": [{}, {}, {}],)", pick(1, 20), pick(21, 40), pick(41, 60));
            }
            if (grouped && chance(50)) {  // the story takes them all at once
                more += R"("at_start": [{ "do": "remove_group", "group": "veterans" }],)";
            } else if (chance(50)) {
                more += R"("at_start": [{ "do": "remove_ships", "who": "player" }],)";
            }
            maps += std::format(R"({{ "id": "m{}", "kind": "map", "title": "first.title",
"galaxy": {{ "source": "generated", "seed": 7, "size": 0 }},
"empires": [{{ "id": "player", "control": "human" }}, {{ "id": "rival", "control": "computer" }}],
"designs": [{{ "id": "escort", "name": "first.title", "hull": 1 }}],
{}
"goals": [{{ "id": "go", "need": "required", "when": {{ "is": "turn_reached", "turn": 90 }} }}],
"links": [{{ "on": "won", "to": "{}" }}] }},
)",
                                n, more, n == kMaps ? "good" : std::format("m{}", n + 1));
        }
        json = test::with(json, R"({ "id": "good")", maps + R"({ "id": "good")");
        const auto opened = campaign::open_package(test::small_files(json));
        if (!opened) {
            FAIL(campaign::sentences_of(opened.error()));
        }
        package_ = *opened;
    }

    // ---- looking ----
    static sim::TurnState state_in(const save::SaveFile& save) {
        auto state = save::to_turn_state(save, "walk");
        REQUIRE(state.has_value());
        return std::move(*state);
    }
    sim::TurnState state() const { return state_in(*g_.session.save); }
    int human() const { return g_.session.campaign->mission.human; }
    template <class Change>
    void change(Change what) {
        auto game = std::make_shared<save::SaveFile>(*g_.session.save);
        auto state = state_in(*game);
        what(state);
        const auto error = save::apply_turn_state(*game, state, "walk");
        INFO((error ? error->message : std::string{}));
        REQUIRE_FALSE(error.has_value());
        g_.session.save = game;
    }
    static bool serves(const sim::TurnState& state, int leader, int empire) {
        return state.leaders.i8(leader, kEmployer) == empire && state.leaders.u8(leader, kStatus) <= kLastServing;
    }
    static bool is_ship_of(const sim::TurnState& state, int slot, int empire) {
        const int mode = state.ships.u8(slot, kMode);
        return state.ships.i8(slot, kOwner) == empire && (mode <= 2 || mode == kInRefit);
    }
    static int officer_on(const sim::TurnState& state, int slot, int empire) {
        const int officer = state.ships.i16(slot, kOfficer);
        return officer >= 0 && serves(state, officer, empire) && state.leaders.i16(officer, kAssigned) == slot ? officer
                                                                                                               : -1;
    }
    std::string new_name() { return std::format("N{}", ++names_); }

    // The ships of the human by their names; each one is there once.
    std::map<std::string, int> on_map(const sim::TurnState& state, int empire) const {
        std::map<std::string, int> out;
        for (int i = 0; i < state.num_ships; ++i) {
            if (is_ship_of(state, i, empire)) {
                const auto name = sim::fleet_record(state.ships, i).design.name;
                INFO("ship " << name << " in slot " << i);
                REQUIRE(out.emplace(name, i).second);
            }
        }
        return out;
    }
    // The game has exactly the ships and leaders of the model.
    void agrees() const {
        const auto state = this->state();
        const auto there = on_map(state, human());
        for (const auto& [name, ship] : fleet_) {
            INFO("the model has " << name);
            const auto found = there.find(name);
            REQUIRE(found != there.end());
            REQUIRE(officer_on(state, found->second, human()) == ship.officer);
        }
        REQUIRE(there.size() == fleet_.size());
        for (int l = 0; l < state.leaders.count(); ++l) {
            INFO("leader " << l);
            REQUIRE(serves(state, l, human()) == serving_.contains(l));
        }
    }

    // ---- the start of a map ----
    void enter(const campaign::Run& run) {
        app::Session& s = g_.session;
        const campaign::Map& map = package_->campaign.station(run.station)->map;
        INFO("walk enters " << run.station << ", attempt " << run.attempts << ", " << run.bag.ships.size()
                            << " ships and " << run.bag.leaders.size() << " leaders in the bag");
        const bool strategic = chance(20);
        save::SaveFile fresh = strategic ? strategic_ : tactical_;
        auto state = state_in(fresh);
        const int human = campaign::make_mission(package_->campaign, map, run.level).human;
        const std::set<int> own = prepare_new_game(state, human);
        REQUIRE_FALSE(save::apply_turn_state(fresh, state, "new").has_value());
        const int room = sim::fleet_room(state);

        // The question, as the program asks it: on the new game with what the author reserves.
        sim::reserve_map_leaders(state, map.reserved_leaders);
        auto choice = campaign::leader_choice(state, *app::new_game_rules(s),
                                              campaign::make_mission(package_->campaign, map, run.level), run.bag,
                                              map.bring, run.level);
        std::vector<int> ids;
        if (choice) {
            ++tally_.choices;
            for (int n = pick(0, 12); n > 0; --n) {
                (void)choice->toggle(static_cast<std::size_t>(pick(0, static_cast<int>(choice->rows.size()) - 1)));
            }
            ids = choice->marked();
        }
        const auto start = [&](save::SaveFile& game) {
            sim::MissionStep first;
            auto prepared = app::prepare_campaign_map(s, package_, run, game, first, choice ? &ids : nullptr);
            INFO((prepared ? std::string{} : prepared.error()));
            REQUIRE(prepared.has_value());
            return *prepared;
        };
        auto game = std::make_shared<save::SaveFile>(fresh);
        auto begun = start(*game);
        if (chance(20)) {  // the same map with the same choice is the same
            ++tally_.twice;
            auto again = fresh;
            const auto same = start(again);
            REQUIRE(same->along == begun->along);
            REQUIRE(same->state == begun->state);
            REQUIRE(again.campaign_marks.players == game->campaign_marks.players);
            REQUIRE(*save::serialize_save(again) == *save::serialize_save(*game));
        }
        REQUIRE(begun->state.arrivals.empty());
        s.save = game;
        s.campaign = begun;
        s.in_game = true;
        ++tally_.maps;
        arrived(run, map, own, room, choice, ids, strategic);
        if (chance(30)) {
            save_and_load();
        }
    }

    // Sometimes nearly no room for ships, sometimes officers who serve from the start. Returns the leaders of the new
    // game who serve the human.
    std::set<int> prepare_new_game(sim::TurnState& state, int human) {
        if (chance(35)) {
            for (int n = pick(1, 5); n > 0; --n) {
                const int l = pick(0, 60);
                const auto same = [&](int other) {
                    return serves(state, other, human) && state.leaders.u8(other, kKind) == state.leaders.u8(l, kKind);
                };
                int served = 0;
                for (int other = 0; other < state.leaders.count(); ++other) {
                    served += same(other) ? 1 : 0;
                }
                if (state.leaders.u8(l, kStatus) == kFree && state.leaders.i8(l, kEmployer) == -1 && served < 4) {
                    state.leaders.w8(l, kStatus, kIdle);
                    state.leaders.w8(l, kEmployer, human);
                }
            }
        }
        if (chance(12)) {
            ++tally_.full_tables;
            int pattern = -1;
            for (int i = 0; i < state.num_ships; ++i) {
                pattern = state.ships.i8(i, kOwner) != human && state.ships.u8(i, kMode) == 0 ? i : pattern;
            }
            REQUIRE(pattern >= 0);
            for (const int left = pick(0, 3); sim::fleet_room(state) > left;) {
                int slot = 0;
                while (slot < state.num_ships && state.ships.u8(slot, kMode) != kNoShip) {
                    ++slot;
                }
                state.num_ships = std::max(state.num_ships, slot + 1);
                for (int b = 0; b < sim::kShipRecord; ++b) {
                    state.ships.w8(slot, b, state.ships.u8(pattern, b));
                }
            }
        }
        std::set<int> out;
        for (int l = 0; l < state.leaders.count(); ++l) {
            if (serves(state, l, human)) {
                out.insert(l);
            }
        }
        return out;
    }

    // Everybody out of the bag is on the map or waits, never both and never neither.
    void arrived(const campaign::Run& run, const campaign::Map& map, const std::set<int>& own, int room,
                 const std::optional<campaign::LeaderChoice>& choice, const std::vector<int>& ids, bool strategic) {
        const Bag& bag = run.bag;
        const Bag& along = g_.session.campaign->along;
        const auto state = this->state();
        REQUIRE(along.ship_results.size() == bag.ships.size());

        std::map<std::string, FleetShip> came;
        int reserves = 0;
        for (const FleetShip& ship : along.ships) {
            if (ship.source < 0) {
                ++reserves;
                continue;
            }
            const FleetShip& packed = bag.ships.at(static_cast<std::size_t>(ship.source));
            INFO("came: " << ship.design.name);
            REQUIRE(ship.design == packed.design);
            REQUIRE(came.emplace(ship.design.name, packed).second);
            REQUIRE(along.ship_results[static_cast<std::size_t>(ship.source)] == ShipPass::ready);
        }
        std::set<int> leaders;
        for (const auto& l : along.leaders) {
            REQUIRE(leaders.insert(l.number).second);
        }
        // The choice was carried out to the letter.
        if (choice) {
            std::vector<int> done;
            for (const FleetShip& ship : along.ships) {
                if (ship.source >= 0) {
                    done.push_back(-1 - ship.source);
                }
            }
            done.insert(done.end(), leaders.begin(), leaders.end());
            auto wanted = ids;
            std::ranges::sort(done);
            std::ranges::sort(wanted);
            REQUIRE(done == wanted);
        }
        // The limits of the author.
        const auto& ships = map.bring.ships;
        const std::int64_t most = ships ? ships->choose.at(run.level) : 0;
        REQUIRE(static_cast<std::int64_t>(came.size()) <= most);
        const std::int64_t least = ships ? ships->at_least.at(run.level) : 0;
        REQUIRE(reserves + along.missing == std::max<std::int64_t>(least - static_cast<std::int64_t>(came.size()), 0));
        REQUIRE(static_cast<int>(along.ships.size()) <= room);
        REQUIRE((along.missing == 0 || static_cast<int>(along.ships.size()) == room));
        if (const auto& take = map.bring.leaders; !take) {
            REQUIRE(leaders.empty());
        } else if (take->choose) {
            REQUIRE(static_cast<std::int64_t>(leaders.size()) <= take->choose->at(run.level));
        }

        // The map: every ship that came, whole and once, and none that waits.
        std::vector<std::pair<std::string, int>> others;
        std::set<std::string> seen;
        int filled = 0;
        for (int i = 0; i < state.num_ships; ++i) {
            if (!is_ship_of(state, i, human())) {
                continue;
            }
            const FleetShip now = sim::fleet_record(state.ships, i);
            const std::string& name = now.design.name;
            if (!name.starts_with("N") || name.size() < 2 || name[1] < '0' || name[1] > '9') {
                filled += name == kReserve ? 1 : 0;
                others.emplace_back(name, i);
                continue;
            }
            INFO("on the map: " << name);
            REQUIRE(seen.insert(name).second);
            const auto found = came.find(name);
            REQUIRE(found != came.end());
            FleetShip packed = found->second;
            REQUIRE(officer_on(state, i, human()) == packed.officer);
            packed.officer = -1;
            packed.refitting = false;
            REQUIRE(now == packed);
            REQUIRE((sim::ship_group(state.ships, i) >= 0) == (ships && !ships->group.empty()));
        }
        // Where the story takes the group away at once, all of them are gone, and the page knows it.
        const bool robs = !map.at_start.empty() && map.at_start.front().kind == sim::CampaignOrderKind::remove_group;
        REQUIRE(along.gone.size() == (robs ? along.ships.size() : 0));
        REQUIRE(seen.size() == (robs ? 0 : came.size()));
        REQUIRE(filled == (robs ? 0 : reserves));
        tally_.robbed += robs ? static_cast<int>(came.size()) : 0;
        // The start fleet of the new game is gone where the author clears it, and only there.
        const bool clears = !map.at_start.empty() && !robs;
        REQUIRE((static_cast<int>(others.size()) == filled) == clears);
        tally_.cleared += clears && !came.empty() ? 1 : 0;

        // Leaders: whoever came serves, and whoever waits does not, except one whom the new game gave.
        serving_.clear();
        for (int l = 0; l < state.leaders.count(); ++l) {
            INFO("leader " << l);
            const bool should = leaders.contains(l) || own.contains(l);
            const bool reserved = std::ranges::find(map.reserved_leaders, l) != map.reserved_leaders.end();
            REQUIRE(serves(state, l, human()) == should);
            REQUIRE_FALSE((reserved && leaders.contains(l)));
            tally_.reserved +=
                reserved && std::ranges::find(bag.leaders, l, &campaign::BagLeader::number) != bag.leaders.end() ? 1
                                                                                                                 : 0;
            if (should) {
                serving_.insert(l);
            }
        }
        for (const FleetShip& ship : bag.ships) {
            if (ship.officer >= 0) {
                const bool here = came.contains(ship.design.name);
                INFO("officer " << ship.officer << " of " << ship.design.name);
                REQUIRE(leaders.contains(ship.officer) == here);  // both or neither
                (here ? tally_.officer_with_ship : tally_.officer_waits) += 1;
            }
            tally_.captured_came += ship.captured && came.contains(ship.design.name) ? 1 : 0;
        }
        REQUIRE((!strategic || along.designs.empty()));

        tally_.came += static_cast<int>(came.size());
        tally_.waited += static_cast<int>(bag.ships.size() - came.size());
        tally_.most_waiting = std::max(tally_.most_waiting, static_cast<int>(bag.ships.size() - came.size()));
        tally_.reserves += reserves;
        tally_.too_large += static_cast<int>(std::ranges::count(along.ship_results, ShipPass::size));
        tally_.no_room += static_cast<int>(std::ranges::count(along.ship_results, ShipPass::space));
        tally_.left_by_choice += static_cast<int>(std::ranges::count(along.ship_results, ShipPass::left));
        tally_.designs_came += static_cast<int>(along.designs.size());
        tally_.designs_wait += static_cast<int>(bag.designs.size() - along.designs.size());

        // From here on the model has them. The others get names of their own, so that nobody is taken for another.
        gone_.clear();
        fleet_.clear();
        for (const auto& [name, ship] : came) {
            FleetShip now = ship;
            now.refitting = false;
            if (!robs) {
                fleet_.emplace(name, now);
            }
        }
        change([&](sim::TurnState& game) {
            for (const auto& [old, slot] : others) {
                rename(game, slot, new_name());
                FleetShip now = sim::fleet_record(game.ships, slot);
                now.officer = officer_on(game, slot, human());
                fleet_.emplace(now.design.name, now);
            }
            game.players.w32(human(), kTreasury, 100'000);
        });
        agrees();
    }

    static void rename(sim::TurnState& state, int slot, const std::string& name) {
        for (int k = 0; k < sim::kDesignNameMax; ++k) {
            state.ships.w8(slot, k, k < static_cast<int>(name.size()) ? name[static_cast<std::size_t>(k)] : 0);
        }
    }

    // ---- on the map ----
    void happens() {
        switch (pick(0, 14)) {
            case 0:
            case 1:
            case 2:
                return built();
            case 3:
                return leaves(false);
            case 4:
                return leaves(true);
            case 5:
                return refit();
            case 6:
            case 13:
                return refit_ends();
            case 7:
            case 8:
                hires();
                return takes_post();
            case 9:
                return takes_post();
            case 10:
                return goes_away(false);
            case 11:
                return goes_away(true);
            case 12:
                return chance(50) ? save_and_load() : in_the_yard();
            default:
                return chance(40) ? turn() : save_and_load();
        }
    }
    // A new ship, sometimes a captured one.
    void built() {
        const int hull = pick(0, 5);
        FleetShip ship{.design = {.name = new_name(),
                                  .hull = static_cast<std::uint8_t>(hull),
                                  .picture = static_cast<std::uint8_t>(hull * 8)},
                       .kind = 0,
                       .drive = pick(1, 3),
                       .armour = pick(1, 3),
                       .level = pick(0, 4),
                       .experience = pick(0, 900),
                       .captured = chance(25)};
        if (hull == 5) {
            ship.design.picture = 43;
        }
        if (chance(30)) {
            const std::array<int, 3> kinds{1, 2, 4};
            ship.kind = kinds[static_cast<std::size_t>(pick(0, 2))];
            ship.design = {.name = ship.design.name};
        } else {
            ship.design.weapons[0] = {
                .weapon = 1, .count = static_cast<std::uint8_t>(pick(1, 9)), .arc = 1, .mods = 0, .ammo = 0};
        }
        change([&](sim::TurnState& state) {
            sim::Mission mission = g_.session.campaign->mission;
            mission.arrival_group = -1;
            auto progress = g_.session.campaign->state;
            if (sim::land_ship(state, *app::play_rules(g_.session), mission, progress, &ship) >= 0) {
                tally_.taken += ship.captured ? 1 : 0;
                fleet_.emplace(ship.design.name, ship);
            }
        });
    }
    // One out of the model's fleet; empty = there is none.
    std::string any_ship() {
        if (fleet_.empty()) {
            return {};
        }
        return std::next(fleet_.begin(), pick(0, static_cast<int>(fleet_.size()) - 1))->first;
    }
    // A ship is destroyed, or a rival takes it. Its officer dies or finds a way home.
    void leaves(bool to_rival) {
        const std::string name = any_ship();
        if (name.empty()) {
            return;
        }
        change([&](sim::TurnState& state) {
            const int slot = on_map(state, human()).at(name);
            if (const int officer = fleet_.at(name).officer; officer >= 0) {
                const bool dies = chance(50);
                state.leaders.w8(officer, kStatus, dies ? kDead : kIdle);
                state.leaders.w8(officer, kEmployer, dies ? kNobody : human());
                state.leaders.w16(officer, kAssigned, -1);
                state.ships.w16(slot, kOfficer, -1);
                if (dies) {
                    ++tally_.died;
                    serving_.erase(officer);
                    gone_.insert(officer);
                }
            }
            if (to_rival) {
                state.ships.w8(slot, kOwner, 1);
                state.ships.w8(slot, kMode, 0);
            } else {
                state.ships.w8(slot, kMode, kNoShip);
            }
            sim::tidy_ship_marks(state);
        });
        fleet_.erase(name);
        ++tally_.lost;
    }
    // The ship goes into the yard: its record is the new design at once, but nothing of it is paid.
    void refit() {
        const std::string name = any_ship();
        if (name.empty() || yard_of(name) || fleet_.at(name).kind != 0) {
            return;
        }
        change([&](sim::TurnState& state) {
            const int slot = on_map(state, human()).at(name);
            const FleetShip before = sim::fleet_record(state.ships, slot);
            sim::remember_refit(state.players, state.ships, slot);
            const std::string plan = new_name();
            rename(state, slot, plan);
            state.ships.w8(slot, 0x13, 4);
            state.ships.w8(slot, kDesignOwner, human());
            state.ships.w8(slot, kMode, kInRefit);
            sim::tidy_ship_marks(state);
            FleetShip old = before;
            old.officer = fleet_.at(name).officer;
            old.refitting = true;
            fleet_.erase(name);
            fleet_.emplace(plan, old);
        });
    }
    bool yard_of(const std::string& name) const { return fleet_.at(name).refitting; }
    void refit_ends() {
        const auto found = std::ranges::find_if(fleet_, [](const auto& ship) { return ship.second.refitting; });
        if (found == fleet_.end()) {
            return;
        }
        const std::string name = found->first;
        change([&](sim::TurnState& state) {
            const int slot = on_map(state, human()).at(name);
            state.ships.w8(slot, kMode, 0);
            sim::tidy_ship_marks(state);
            FleetShip now = sim::fleet_record(state.ships, slot);
            now.officer = found->second.officer;
            found->second = now;
        });
        ++tally_.refits_done;
    }
    // A leader enters the service, also one who waits in the bag.
    void hires() {
        const auto& bag = g_.session.campaign->run.bag.leaders;
        const int leader = !bag.empty() && chance(50)
                               ? bag[static_cast<std::size_t>(pick(0, static_cast<int>(bag.size()) - 1))].number
                               : pick(1, 60);
        change([&](sim::TurnState& state) {
            auto progress = g_.session.campaign->state;
            sim::MissionStep step;
            const auto why =
                sim::carry_out_order(state, g_.session.campaign->mission, progress,
                                     {.kind = sim::CampaignOrderKind::give_leader, .who = human(), .number = leader},
                                     step, app::play_rules(g_.session).get());
            if (why.empty()) {
                tally_.hired_anew += std::ranges::find(bag, leader, &campaign::BagLeader::number) != bag.end() ? 1 : 0;
                serving_.insert(leader);
                state.leaders.w16(leader, 0x24, pick(0, 900));
            }
        });
    }
    int idle_leader(const sim::TurnState& state, bool officer) {
        std::vector<int> idle;
        for (const int l : serving_) {
            if (state.leaders.u8(l, kStatus) == kIdle && (!officer || state.leaders.u8(l, kKind) == 0)) {
                idle.push_back(l);
            }
        }
        return idle.empty() ? -1 : idle[static_cast<std::size_t>(pick(0, static_cast<int>(idle.size()) - 1))];
    }
    void takes_post() {
        const std::string name = any_ship();
        if (name.empty() || fleet_.at(name).officer >= 0 || fleet_.at(name).kind != 0 || yard_of(name)) {
            return;
        }
        change([&](sim::TurnState& state) {
            const int officer = idle_leader(state, true);
            if (officer < 0) {
                return;
            }
            const int slot = on_map(state, human()).at(name);
            state.ships.w16(slot, kOfficer, officer);
            state.leaders.w16(officer, kAssigned, slot);
            state.leaders.w8(officer, kStatus, kOnPost);
            fleet_.at(name).officer = officer;
        });
    }
    // An idle leader dies or is dismissed: that one is gone for good, also out of the bag.
    void goes_away(bool dismissed) {
        change([&](sim::TurnState& state) {
            const int leader = idle_leader(state, false);
            if (leader < 0) {
                return;
            }
            if (dismissed) {
                const auto done = sim::run_leader_steps(
                    state, *app::play_rules(g_.session), sim::PlayerId{static_cast<std::uint8_t>(human())},
                    {{.action = sim::LeaderAction::dismiss, .leader = static_cast<std::uint8_t>(leader)}}, true);
                REQUIRE(done.ok());
            } else {
                state.leaders.w8(leader, kStatus, kDead);
                state.leaders.w8(leader, kEmployer, kNobody);
            }
            ++(dismissed ? tally_.dismissed : tally_.died);
            serving_.erase(leader);
            gone_.insert(leader);
        });
    }
    // An unfinished ship in the yard is no ship yet.
    void in_the_yard() {
        change([&](sim::TurnState& state) {
            sim::Mission mission = g_.session.campaign->mission;
            mission.arrival_group = -1;
            auto progress = g_.session.campaign->state;
            const FleetShip ship{.design = {.name = new_name()}, .drive = 1, .armour = 1};
            const int slot = sim::land_ship(state, *app::play_rules(g_.session), mission, progress, &ship);
            if (slot >= 0) {
                state.ships.w8(slot, kMode, kInYard);
            }
        });
    }
    // A whole turn of the game. Ships in the yard without an order in a build list are no state of a real game, so the
    // refits come to their end first.
    void turn() {
        for (int n = 0; n < 200 && std::ranges::any_of(fleet_, [](const auto& s) { return s.second.refitting; }); ++n) {
            refit_ends();
        }
        const std::string error = app::end_turn(g_.session);
        INFO(error);
        REQUIRE(error.empty());
        REQUIRE(g_.session.campaign->state.result.empty());
        const auto state = this->state();
        const auto there = on_map(state, human());
        for (auto& [name, ship] : fleet_) {  // the crews have learned something
            INFO("after a turn: " << name);
            const auto found = there.find(name);
            REQUIRE(found != there.end());
            const int officer = ship.officer;
            ship = sim::fleet_record(state.ships, found->second);
            ship.officer = officer;
        }
        ++tally_.turns;
    }
    void save_and_load() {
        app::Session& s = g_.session;
        const app::CampaignGame before = *s.campaign;
        REQUIRE(app::save_to_slot(s, 3, "walk").empty());
        const auto loaded = app::load_into_session(g_.options, s, app::game_save_path(s, s.save_dir, "SAVE3"));
        INFO((loaded ? std::string{} : loaded.error()));
        REQUIRE(loaded.has_value());
        REQUIRE(s.campaign);
        REQUIRE(s.campaign->run == before.run);
        REQUIRE(s.campaign->along == before.along);
        REQUIRE(s.campaign->state == before.state);
        ++tally_.loads;
        agrees();
    }

    // ---- the end of a map ----
    campaign::Run ends(const campaign::Run& run) {
        const bool won = run.attempts > 2 || run.station == "first" || chance(70);
        const auto state = this->state();
        const auto there = on_map(state, human());
        auto map = std::make_shared<app::CampaignGame>(*g_.session.campaign);
        map->state.result = won ? sim::kMissionWon : sim::kMissionLost;
        const Bag along = map->along;
        g_.session.campaign = map;
        campaign::Run next = app::after_running_map(g_.session).next;
        INFO(run.station << (won ? " is won" : " is lost"));
        if (!won) {
            ++tally_.defeats;
            REQUIRE(next.station == run.station);
            REQUIRE(next.attempts == run.attempts + 1);
            REQUIRE(next.bag == run.bag);
            return next;
        }
        if (!next.station.starts_with("m")) {
            return next;
        }
        // Leaders: those who waited and those who serve, without those who are gone for good.
        std::set<int> leaders = serving_;
        for (const auto& l : run.bag.leaders) {
            if (!gone_.contains(l.number)) {
                leaders.insert(l.number);
            }
        }
        std::set<int> packed;
        for (const auto& l : next.bag.leaders) {
            REQUIRE(packed.insert(l.number).second);
        }
        REQUIRE(packed == leaders);
        // Ships: those that waited, as they were, and those of the map, as they are now. When no map from here on
        // takes ships any more, those of the map need no place, and every officer goes free.
        const auto takes_ships = [&](std::string_view station) {
            return campaign::fleet_ahead(package_->campaign, station, run.level);
        };
        const bool packs = takes_ships(run.station), ahead = takes_ships(next.station);
        tally_.freed += ahead ? 0 : 1;
        std::map<std::string, FleetShip> wanted;
        for (std::size_t i = 0; i < run.bag.ships.size(); ++i) {
            if (along.ship_results[i] != ShipPass::ready) {
                FleetShip ship = run.bag.ships[i];
                if (!ahead || (packs && ship.officer >= 0 &&
                               (serving_.contains(ship.officer) || !leaders.contains(ship.officer)))) {
                    ship.officer = -1;  // he serves elsewhere, or is no more
                }
                REQUIRE(wanted.emplace(ship.design.name, ship).second);
            }
        }
        for (const auto& [name, ship] : fleet_) {
            if (!packs) {
                break;
            }
            FleetShip now = ship;
            if (!now.refitting) {
                now = sim::fleet_record(state.ships, there.at(name));
                now.officer = ship.officer;
            }
            now.officer = ahead ? now.officer : -1;
            tally_.refits_open += now.refitting ? 1 : 0;
            REQUIRE(wanted.emplace(now.design.name, now).second);
        }
        for (const FleetShip& ship : next.bag.ships) {
            INFO("in the bag: " << ship.design.name);
            const auto found = wanted.find(ship.design.name);
            REQUIRE(found != wanted.end());
            REQUIRE(ship == found->second);
            wanted.erase(found);
        }
        REQUIRE(wanted.empty());
        plans(run.bag, along, next.bag, state);
        file_goes_round(next);
        return next;
    }
    // The plans that wait and those in the slots of the empire, each once.
    void plans(const Bag& before, const Bag& along, const Bag& after, const sim::TurnState& state) const {
        if (!campaign::fleet_ahead(package_->campaign, g_.session.campaign->run.station, campaign::Level::normal,
                                   true) ||
            state.options.tactical_combat_off) {
            return;
        }
        for (std::size_t i = 0; i < after.designs.size(); ++i) {
            REQUIRE(std::ranges::count(after.designs, after.designs[i]) == 1);
        }
        for (const FleetShip& plan : before.designs) {
            const bool came = std::ranges::find(along.designs, plan) != along.designs.end();
            REQUIRE((came || std::ranges::find(after.designs, plan) != after.designs.end()));
        }
        for (int slot = 0; slot < 5; ++slot) {
            if (state.players.u8(human(), kDesigns + slot * sim::kDesignRecord) != 0) {
                const auto now = sim::fleet_record(state.players, human(), slot);
                REQUIRE(std::ranges::find(after.designs, now) != after.designs.end());
            }
        }
    }
    // The file of the run with all stations so far.
    void file_goes_round(const campaign::Run& run) {
        file_.current = campaign::take_entrance(file_, {.run = run});
        const auto bytes = campaign::write_run_file(file_);
        const auto read = campaign::read_run_file(bytes);
        INFO((read ? std::string{} : read.error().text));
        REQUIRE(read.has_value());
        REQUIRE(read->entrances == file_.entrances);
        REQUIRE(campaign::write_run_file(*read) == bytes);
    }

    std::mt19937 luck_;
    Tally& tally_;
    test::saves::Game g_;
    std::shared_ptr<const campaign::Package> package_{};
    save::SaveFile tactical_{}, strategic_{};
    campaign::RunFile file_{};
    int names_ = 0;
    // The model: the fleet by name, the leaders in service, and who is gone since the map began.
    std::map<std::string, FleetShip> fleet_{};
    std::set<int> serving_{}, gone_{};
};

// Eight walks one after the other.
void walks(unsigned first) {
    Tally t;
    for (unsigned seed = first; seed < first + 8; ++seed) {
        INFO("seed " << seed);
        Walk(seed, t).go();
    }
    INFO(
        std::format("maps {}, came {}, waited {} (most at once {}), too large {}, no room {}, with officer {}, "
                    "officer waits {}, reserves {}, start fleets cleared {}, choices {}, left {}, defeats {}, loads {}",
                    t.maps, t.came, t.waited, t.most_waiting, t.too_large, t.no_room, t.officer_with_ship,
                    t.officer_waits, t.reserves, t.cleared, t.choices, t.left_by_choice, t.defeats, t.loads));
    INFO(
        std::format("lost {}, taken {}, taken ones came {}, refits open {}, done {}, dismissed {}, died {}, hired "
                    "anew {}, reserved {}, full tables {}, plans came {}, wait {}, turns {}, twice {}",
                    t.lost, t.taken, t.captured_came, t.refits_open, t.refits_done, t.dismissed, t.died, t.hired_anew,
                    t.reserved, t.full_tables, t.designs_came, t.designs_wait, t.turns, t.twice));
    // Far below what these seeds do: a walk in which too little happens proves nothing.
    CHECK(t.maps >= 56);
    CHECK(t.came >= 50);
    CHECK(t.waited >= 50);
    for (const int happened :
         {t.too_large,     t.no_room,        t.officer_with_ship, t.officer_waits, t.reserves, t.cleared,
          t.choices,       t.left_by_choice, t.defeats,           t.loads,         t.lost,     t.taken,
          t.captured_came, t.refits_open,    t.refits_done,       t.dismissed,     t.died,     t.hired_anew,
          t.reserved,      t.full_tables,    t.designs_came,      t.designs_wait,  t.turns,    t.twice,
          t.robbed}) {
        CHECK(happened >= 1);
    }
}

}  // namespace

// Four parts, so that they run side by side.
TEST_CASE("campaign walk: no ship and no leader is lost or doubled between maps, part 1 (#2524, #2543, #2525)",
          "[app][campaign][saves][walk]") {
    walks(1);
}
TEST_CASE("campaign walk: no ship and no leader is lost or doubled between maps, part 2 (#2524, #2543, #2525)",
          "[app][campaign][saves][walk]") {
    walks(9);
}
TEST_CASE("campaign walk: no ship and no leader is lost or doubled between maps, part 3 (#2524, #2543, #2525)",
          "[app][campaign][saves][walk]") {
    walks(17);
}
TEST_CASE("campaign walk: no ship and no leader is lost or doubled between maps, part 4 (#2524, #2543, #2525)",
          "[app][campaign][saves][walk]") {
    walks(25);
}
