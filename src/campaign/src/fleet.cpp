// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Survivors and buildable designs between two maps (#2525).
#include "fleet.hpp"

#include <algorithm>
#include <array>
#include <functional>
#include <iterator>
#include <map>
#include <numeric>
#include <set>
#include <tuple>
#include <utility>

#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/campaign_marks.hpp"
#include "openmoo2/sim/design_editor.hpp"

namespace openmoo2::campaign {
namespace {
using sim::FleetShip;
using sim::ShipPass;

constexpr int kOwner = 0x63, kMode = 0x64, kOfficer = 0x74;
constexpr int kDesigns = 0x326, kCommandCost = 0xBC;

bool serves(const sim::TurnState& game, int who, int id) {
    return id >= 0 && id < game.leaders.count() && game.leaders.i8(id, 0x3A) == who && game.leaders.u8(id, 0x39) <= 3;
}
// More ships than can wait: those go that a player would miss least, the officers' last. Returns how many.
int give_up(std::vector<FleetShip>& ships) {
    if (ships.size() <= kMostWaiting) {
        return 0;
    }
    std::vector<std::size_t> order(ships.size());
    std::iota(order.begin(), order.end(), std::size_t{0});
    std::ranges::stable_sort(order, std::ranges::greater{}, [&](std::size_t i) {
        const auto& s = ships[i];
        return std::tuple{s.officer >= 0, s.kind == 0, s.design.hull, s.experience};
    });
    order.resize(kMostWaiting);
    std::ranges::sort(order);
    std::vector<FleetShip> kept;
    kept.reserve(order.size());
    for (const std::size_t i : order) {
        kept.push_back(std::move(ships[i]));
    }
    const auto gone = static_cast<int>(ships.size() - kept.size());
    ships = std::move(kept);
    OPENMOO2_LOG_WARN("campaign", "{} ships are given up, more than {} cannot wait", gone, kMostWaiting);
    return gone;
}
// The places that the starting orders of a map take, in the order in which mission.cpp carries them out. Ships that a
// later order takes away again make room for the next ones. The few ships of the new game itself are not counted.
struct StartOrders {
    const sim::Mission& mission;
    std::int64_t now = 0, most = 0;
    std::map<int, std::int64_t> groups{}, loose{};  // by group; those without one by empire
    std::set<int> closed{};                         // goals: each is closed once, and its own orders follow

    void follow(const std::vector<sim::CampaignOrder>& orders) {
        using Kind = sim::CampaignOrderKind;
        for (const auto& o : orders) {
            if (o.kind == Kind::create_ships) {
                (o.index >= 0 ? groups[o.index] : loose[o.who]) += o.amount;
                now += o.amount;
                most = std::max(most, now);
            } else if (o.kind == Kind::remove_group) {
                now -= std::exchange(groups[o.index], std::int64_t{0});
            } else if (o.kind == Kind::remove_ships) {
                now -= std::exchange(loose[o.who], std::int64_t{0});
            } else if (o.kind == Kind::end_goal && o.index >= 0 &&
                       static_cast<std::size_t>(o.index) < mission.goals.size() && closed.insert(o.index).second &&
                       o.state == sim::GoalState::reached) {
                follow(mission.goals[static_cast<std::size_t>(o.index)].then);
            }
        }
    }
};
}  // namespace

int arrival_room(const sim::TurnState& game, const sim::Mission& mission) {
    StartOrders start{.mission = mission};
    start.follow(mission.at_start);
    return static_cast<int>(std::max<std::int64_t>(sim::fleet_room(game) - start.most, 0));
}

// Whether the design in this slot is still the one a new game begins with. The game stores the speed of a full hull
// with its own designs, BUILD the one of the space that is used. So a design of the first turn that fills its hull to
// the last is taken for one of them; that matters only when an older one waits for the same slot.
static bool made_by_game(const sim::TurnState& game, const sim::DesignRules& rules, int who, int slot) {
    constexpr int kFirstStardate = 35000, kHull = 0x10, kDrive = 0x13, kSpeed = 0x60, kDate = 0x61, kFullHullSpeed = 13;
    const int at = kDesigns + slot * sim::kDesignRecord;
    const int hull = game.players.u8(who, at + kHull), drive = game.players.u8(who, at + kDrive);
    return game.players.u16(who, at + kDate) == kFirstStardate && hull <= sim::kDesignLargestHull &&
           drive < sim::kDesignDrives &&
           game.players.u8(who, at + kSpeed) ==
               rules.drive[static_cast<std::size_t>(drive)][static_cast<std::size_t>(kFullHullSpeed + hull)];
}

void pack_fleet(Bag& out, const Bag& along, const sim::TurnState& game, int who, bool ships, bool designs,
                const sim::DesignRules* rules) {
    if (ships) {
        // Equal designs and names are common. Only the position in the old bag identifies an arrival.
        std::vector<bool> came(out.ships.size());
        for (const auto& s : along.ships) {
            if (s.source >= 0 && static_cast<std::size_t>(s.source) < came.size()) {
                came[static_cast<std::size_t>(s.source)] = true;
            }
        }
        std::vector<FleetShip> next;
        for (std::size_t i = 0; i < came.size(); ++i) {
            // Of a ship of an unknown kind there is only the name: the map that has just ended told that it is lost
            // (plan_for gives that reason before all others).
            if (auto& s = out.ships[i]; !came[i] && s.kind >= 0) {
                if (s.officer >= 0 &&
                    (serves(game, who, s.officer) ||
                     std::ranges::find(out.leaders, s.officer, &BagLeader::number) == out.leaders.end())) {
                    s.officer = -1;
                }
                next.push_back(std::move(s));
            }
        }
        for (int i = 0; i < game.num_ships; ++i) {
            const int mode = game.ships.u8(i, kMode);
            if (game.ships.i8(i, kOwner) != who || (mode > 2 && mode != 4)) {
                continue;
            }
            auto s = sim::fleet_record(game.ships, i);
            const int start = sim::refit_mark(i);
            if (mode == 4 && game.players.mark(start + sim::kRefitWords - 1)) {
                sim::RecordTable original(sim::kShipRecord, 1);
                for (int k = 0; k < sim::kRefitWords; ++k) {
                    original.w32(0, 4 * k, game.players.mark(start + k));
                }
                for (int k = sim::kDesignRecord; k < sim::kShipRecord; ++k) {
                    original.w8(0, k, game.ships.u8(i, k));
                }
                s = sim::fleet_record(original, 0);
            } else if (mode == 4) {
                s.refitting = false;  // an older save has only the live design
            }
            const int officer = game.ships.i16(i, kOfficer);
            if (s.kind == 0 && serves(game, who, officer) && game.leaders.i16(officer, 0x35) == i &&
                game.leaders.u8(officer, 0x23) == 0) {
                s.officer = officer;
            }
            next.push_back(std::move(s));
        }
        out.ships = std::move(next);
        out.given_up = give_up(out.ships);
    }
    if (designs && !game.options.tactical_combat_off) {
        for (const auto& d : along.designs) {
            std::erase(out.designs, d);
        }
        // The newest stand last, and the newest of a slot goes first (bring_plans). What the game itself has made for
        // this map is no wish of the player: it stands before all that he has designed.
        std::vector<FleetShip> untouched;
        for (int i = 0; i < sim::kDesignScratchSlot; ++i) {
            if (game.players.u8(who, kDesigns + i * sim::kDesignRecord) == 0) {
                continue;
            }
            auto d = sim::fleet_record(game.players, who, i);
            const bool came = std::ranges::any_of(
                along.designs, [&](const FleetShip& a) { return a.source == d.source && a.design == d.design; });
            if (!came && rules != nullptr && made_by_game(game, *rules, who, i)) {
                if (std::ranges::find(out.designs, d) == out.designs.end()) {
                    untouched.push_back(std::move(d));
                }
                continue;
            }
            std::erase(out.designs, d);
            out.designs.push_back(std::move(d));
        }
        out.designs.insert(out.designs.begin(), std::make_move_iterator(untouched.begin()),
                           std::make_move_iterator(untouched.end()));
    }
}

void land_fleet(Bag& along, const Bag& bag, const Bring& bring, Level level, const LeaderChoice& choice,
                sim::TurnState& game, const sim::TurnRules& rules, const sim::Mission& mission,
                sim::MissionState& state) {
    const int who = mission.human;
    const int room = arrival_room(game, mission);
    const bool full = bring.ships && room < bring.ships->choose.at(level) && choice.ship_count() == room;
    for (const auto& row : choice.rows) {
        if (row.ship < 0) {
            continue;
        }
        const auto i = static_cast<std::size_t>(row.ship);
        auto& why = along.ship_results[i];
        if (why != ShipPass::ready) {
            continue;
        }
        auto ship = bag.ships[i];
        ship.source = row.ship;
        if (!row.marked) {
            why = full ? ShipPass::space : ShipPass::left;
        } else if (ship.officer >= 0 &&
                   std::ranges::find(along.leaders, ship.officer, &BagLeader::number) == along.leaders.end()) {
            why = ShipPass::officer;
        } else if (sim::land_ship(game, rules, mission, state, &ship) < 0) {
            why = ShipPass::space;
        } else {
            along.ships.push_back(std::move(ship));
        }
    }
    if (bring.ships) {
        const auto least = bring.ships->at_least.at(level);
        while (static_cast<std::int64_t>(along.ships.size()) < least) {
            const int slot =
                arrival_room(game, mission) > 0 ? sim::land_ship(game, rules, mission, state, nullptr) : -1;
            if (slot < 0) {
                along.missing = static_cast<int>(least) - static_cast<int>(along.ships.size());
                break;
            }
            along.ships.push_back(sim::fleet_record(game.ships, slot));
        }
        if (!along.ships.empty()) {
            along.command_cost = game.players.u16(who, kCommandCost);
        }
    }
}

void bring_plans(Bag& along, const Bag& bag, const Bring& bring, sim::TurnState& game, const sim::TurnRules& rules,
                 int who, sim::MissionStep& step) {
    if (bring.designs) {
        std::array<bool, sim::kDesignScratchSlot> taken{};
        along.design_results.assign(bag.designs.size(), ShipPass::space);
        for (std::size_t i = bag.designs.size(); i-- > 0;) {  // the newest design of a slot goes first
            const auto& d = bag.designs[i];
            const auto slot = static_cast<std::size_t>(d.source);
            if (slot >= taken.size() || taken[slot]) {
                continue;
            }
            const auto pass = sim::install_design(game, rules, who, d);
            along.design_results[i] = pass;
            if (pass == ShipPass::ready) {
                taken[slot] = true;
                step.game_changed = true;
                step.journal.push_back("bring_design slot=" + std::to_string(d.source));
            }
        }
        for (std::size_t i = 0; i < bag.designs.size(); ++i) {  // in the order of the bag, as a save names them
            if (along.design_results[i] == ShipPass::ready) {
                along.designs.push_back(bag.designs[i]);
            }
        }
    }
}

}  // namespace openmoo2::campaign
