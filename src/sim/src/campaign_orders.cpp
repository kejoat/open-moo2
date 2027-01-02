// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// What a campaign can do to a game with its rules (mission.hpp, docs/design/campaign.md section 5, #621): ships that
// come, stay or go, presents, colonies, treaties and their locks. Every order is checked before the first change.
#include <algorithm>
#include <array>
#include <format>
#include <string_view>
#include <utility>
#include <vector>

#include "economy_internal.hpp"
#include "mission_orders.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/battle_film.hpp"
#include "openmoo2/sim/campaign_fleet.hpp"
#include "openmoo2/sim/campaign_marks.hpp"
#include "openmoo2/sim/economy.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/events.hpp"
#include "openmoo2/sim/leaders.hpp"
#include "ship_design_internal.hpp"
#include "turn_campaign.hpp"
#include "turn_leaders.hpp"

namespace openmoo2::sim {
namespace {

// Offsets in the records (docs/re/formats/save.md).
constexpr int kEliminated = 0x24, kControl = 0x28, kHuman = 100, kTechState = 0x117, kKnown = 3, kTechnologies = 212;
constexpr int kDesigns = 0x326, kScratchSlot = 5;
constexpr int kShipOwner = 0x63, kShipMode = 0x64, kShipStar = 0x65, kShipX = 0x67, kShipY = 0x69, kShipOfficer = 0x74;
constexpr int kModeRefit = 4, kModeFree = 5, kModeQueued = 6, kModeScrapped = 7, kModeLost = 8;
constexpr int kPlanetStar = 2, kColonyPlanet = 2, kQueuePlaces = 7;
constexpr int kFirstShipCode = -100;  // the build list's item of ship 0, the next ships below it
constexpr int kNoItem = -1, kTradeGoods = 0xFFFE;
constexpr int kStarX = 0x0F, kStarY = 0x11, kStarExplored = 0x33, kStarOrbits = 0x4A, kOrbits = 5;
constexpr int kPlanetColony = 0, kPlanetKind = 4, kKindPlanet = 3;
constexpr int kPlanetClimate = 8, kPlanetMinerals = 0x0A, kPlanetFood = 0x0B, kPlanetSize = 5, kPlanetFarms = 0x0D,
              kPlanetRoom = 0x0E, kClimates = 10, kMineralKinds = 5, kSizes = 5;
constexpr int kColonyOwner = 0, kColonyReserved = 1, kColonyOutpost = 6, kColonyPeople = 0x0A, kColonyPops = 0x0C,
              kColonyQueue = 0x115, kColonyNotice = 0x123, kColonyBuildings = 0x136, kBuildings = 49;
constexpr int kMood = 100;  // attitudes go from -100 to 100
constexpr int kLeaderKind = 0x23, kLeaderExperience = 0x24, kLeaderAssigned = 0x35, kLeaderTimer = 0x37,
              kLeaderStatus = 0x39, kLeaderEmployer = 0x3A;
constexpr int kLeaderFree = 0xFF, kLeaderOffered = 4, kLeaderWaitsAtStar = 5, kLastServing = 3;  // states
constexpr int kPendingOffer = 0x5A1, kStarSpecial = 0x28;

bool plays(const TurnState& game, int empire) {
    return empire >= 0 && empire < game.num_players && game.players.u8(empire, kEliminated) == 0;
}
bool is_human(const TurnState& game, int empire) {
    return game.players.u8(empire, kControl) == kHuman;
}

// A person's build list that a removal has emptied makes trade goods, as after a founding: the reports of the turn are
// through already, so nobody would ask for an order, and an empty list loses the production (#2264).
void fill_emptied_list(TurnState& game, int colony) {
    const int owner = game.colonies.i8(colony, kColonyOwner);
    if (owner >= 0 && owner < game.num_players && is_human(game, owner) &&
        game.colonies.i16(colony, kColonyQueue) == kNoItem) {
        game.colonies.w16(colony, kColonyQueue, kTradeGoods);
    }
}

// The planet at place `orbit` of the star, -1 none.
int planet_of(const TurnState& game, int star, int orbit) {
    const int planet = orbit >= 0 && orbit < kOrbits ? game.stars.i16(star, kStarOrbits + 2 * orbit) : -1;
    return planet < game.num_planets ? planet : -1;
}

// The colony a building is given to: the largest one of the empire at the star, or the one at the named place.
int colony_for(const TurnState& game, const CampaignOrder& o) {
    int colony = -1;
    for (int k = 0; k < kOrbits; ++k) {
        const int planet = o.orbit < 0 || o.orbit == k ? planet_of(game, o.star, k) : -1;
        const int c = planet >= 0 ? game.planets.i16(planet, kPlanetColony) : -1;
        if (c < 0 || c >= game.colonies.count() || game.colonies.i8(c, kColonyOwner) != o.who ||
            game.colonies.u8(c, kColonyOutpost) != 0) {
            continue;
        }
        if (colony < 0 || game.colonies.u8(c, kColonyPeople) > game.colonies.u8(colony, kColonyPeople)) {
            colony = c;
        }
    }
    return colony;
}

// He waits nowhere any more: not as an offer, not at a star.
void free_leader(TurnState& game, int leader) {
    RecordTable& leaders = game.leaders;
    for (int p = 0; p < game.num_players; ++p) {
        if (game.players.i8(p, kPendingOffer) == leader) {
            game.players.w8(p, kPendingOffer, 0xFF);
        }
    }
    const int star = leaders.i16(leader, kLeaderAssigned);
    if (leaders.u8(leader, kLeaderStatus) == kLeaderWaitsAtStar && star >= 0 && star < game.num_stars) {
        game.stars.w8(star, kStarSpecial, 0);  // he was the find there
    }
    leaders.w8(leader, kLeaderStatus, kLeaderFree);
    leaders.w8(leader, kLeaderEmployer, 0xFF);
    leaders.w16(leader, kLeaderAssigned, 0xFFFF);
    leaders.w8(leader, kLeaderTimer, 0);
}

void change_reservation(TurnState& game, int leader, bool hold) {
    if (hold) {
        free_leader(game, leader);
    }
    reserve_leader(game.players, leader, hold);
}

// Works on one game; every public function gives the reason of a refusal, or nothing. What game_order_fault() has
// looked at is not asked again.
class Orders {
public:
    Orders(TurnState& game, const TurnRules& rules, const Mission& mission, MissionState& state)
        : g_(game), r_(rules), m_(mission), s_(state) {}

    // One ship out of the bag, or one of the reserve design, at the home star of the human. The slot, -1 = it stays.
    int land(const FleetShip* ship) {
        const int who = m_.human;
        if (!plays(g_, who)) {
            return -1;
        }
        const int home = g_.players.u16(who, 0x29);
        if (home >= g_.planets.count()) {
            return -1;
        }
        CampaignOrder o;
        o.kind = CampaignOrderKind::create_ships;
        o.who = who;
        o.star = g_.planets.u8(home, kPlanetStar);
        o.index = m_.arrival_group;
        o.number = m_.reserve_design;
        o.amount = 1;
        int slot = -1;
        if (ship) {
            if (ship_pass(g_, r_, who, *ship) != ShipPass::ready) {
                return -1;
            }
            const int id = ship->officer;
            if (id >= 0 && (g_.leaders.i8(id, kLeaderEmployer) != who || g_.leaders.u8(id, kLeaderStatus) != 0 ||
                            g_.leaders.u8(id, kLeaderKind) != 0 || leader_reserved(g_.players, id))) {
                return -1;
            }
        }
        if (const std::string why = create_ships(o, ship, &slot); !why.empty()) {
            OPENMOO2_LOG_WARN("campaign", "a ship does not come along: {}", why);
            return -1;
        }
        if (ship) {  // the author's reserve is a ship of this map
            g_.ships.set_mark(slot, g_.ships.mark(slot) | kShipBroughtBit);
        }
        s_.arrivals.push_back(slot);
        return slot;
    }

    std::string apply(const CampaignOrder& o) {
        switch (o.kind) {
            case CampaignOrderKind::create_ships:
                return create_ships(o);
            case CampaignOrderKind::remove_group:
                return remove_group(o);
            case CampaignOrderKind::remove_ships:
                return remove_ships(o);
            case CampaignOrderKind::hold_group:
                return hold_group(o);
            case CampaignOrderKind::give_technology:
                return give_technology(o);
            case CampaignOrderKind::give_building:
                return give_building(o);
            case CampaignOrderKind::create_colony:
                return create_colony(o);
            case CampaignOrderKind::give_leader:
                return give_leader(o);
            case CampaignOrderKind::lock_leader:
                change_reservation(g_, o.number, o.hold);
                return {};
            case CampaignOrderKind::bring_leader:
                return bring_leader(o);
            case CampaignOrderKind::lock_technology:
                return lock(o.who, [&o](int technology) { return technology == o.number; }, o.hold);
            case CampaignOrderKind::limit_research:
                return limit_research(o);
            case CampaignOrderKind::take_technology:
                return run_technology_loss(g_, r_, o.who, o.number);
            case CampaignOrderKind::bring_field:
                return run_field_brought(g_, r_, o.who, o.number, static_cast<int>(o.amount), o.hold);
            case CampaignOrderKind::change_planet:
                return change_planet(o);
            case CampaignOrderKind::close_roads:
                return close_roads(o);
            case CampaignOrderKind::set_treaty:
            case CampaignOrderKind::declare_war:
            case CampaignOrderKind::lock_treaty:
            case CampaignOrderKind::change_relation:
                return relations(o);
            case CampaignOrderKind::give_research:
            case CampaignOrderKind::add_people:
            case CampaignOrderKind::set_special:
                return apply_script_order(g_, r_, o);
            default:
                return std::format("order {} is not known", static_cast<int>(o.kind));
        }
    }

private:
    // ---- what several orders ask ----
    std::string empire_and_star(const CampaignOrder& o) const {
        if (!plays(g_, o.who)) {
            return std::format("empire {} is not in the game", o.who);
        }
        if (o.star < 0 || o.star >= g_.num_stars) {
            return std::format("there is no star {}", o.star);
        }
        return {};
    }
    // The ships of a group that are left, highest slot first.
    std::vector<int> group(int index) const {
        std::vector<int> out;
        const int marked = std::min(static_cast<int>(g_.ships.marks().size()), g_.ships.count());
        for (int s = marked - 1; index >= 0 && s >= 0; --s) {
            if (ship_group(g_.ships, s) == index) {
                out.push_back(s);
            }
        }
        return out;
    }
    void explore(int empire, int star) { g_.stars.add_to_mask(star, kStarExplored, layout_of(g_.players).bit(empire)); }

    // ---- ships ----
    // Free ship slots for the empire: its own first, then the invaders' and the others'.
    std::vector<int> free_slots(int empire, std::size_t wanted) const {
        const int pool = layout_of(g_.players).code(SpecialOwner::invaders);
        std::vector<int> out;
        const auto take = [&](auto fits) {
            for (int s = 0; s < g_.ships.count() && out.size() < wanted; ++s) {
                const bool free = s >= g_.num_ships || g_.ships.u8(s, kShipMode) == kModeFree;
                if (free && fits(g_.ships.i8(s, kShipOwner)) && std::ranges::find(out, s) == out.end()) {
                    out.push_back(s);
                }
            }
        };
        take([=](int owner) { return owner == empire; });
        take([=](int owner) { return owner == pool; });
        take([](int) { return true; });
        return out;
    }

    // The 99 bytes of the design for the empire.
    std::array<std::uint8_t, kDesignRecord> design_bytes(int empire, const CampaignDesign& design, std::string& error) {
        std::array<std::uint8_t, kDesignRecord> out{};
        if (design.kind == CampaignDesign::Kind::warship) {
            CampaignDesign named = design;
            const auto hull = static_cast<std::size_t>(std::max(design.hull, 0));
            if (named.name.empty() && hull < g_.hull_names.size()) {
                named.name = g_.hull_names[hull];
            }
            DesignState ds;
            ds.players = g_.players;
            ds.num_players = g_.num_players;
            ds.stardate = static_cast<int>(g_.stardate);
            ds.tactical_off = g_.options.tactical_combat_off;
            return dsg::campaign_design_record(r_.design, std::move(ds), empire, named);
        }
        // The game's own routine writes the design into the scratch slot, which gets its old content back.
        const int at = kDesigns + kDesignRecord * kScratchSlot;
        error = run_ai_routine(g_, r_, [&](Ai& ai) {
            RecordTable& players = ai.state().players;
            std::array<std::uint8_t, kDesignRecord> old{};
            for (std::size_t k = 0; k < old.size(); ++k) {
                old[k] = static_cast<std::uint8_t>(players.u8(empire, at + static_cast<int>(k)));
            }
            ai.load_support_design(empire, static_cast<int>(design.kind));
            for (std::size_t k = 0; k < old.size(); ++k) {
                out[k] = static_cast<std::uint8_t>(players.u8(empire, at + static_cast<int>(k)));
                players.w8(empire, at + static_cast<int>(k), old[k]);
            }
        });
        put_name(out, design.name);
        return out;
    }

    std::string create_ships(const CampaignOrder& o, const FleetShip* ship = nullptr, int* arrival = nullptr) {
        const bool raid = !ship && o.number >= 0 && static_cast<std::size_t>(o.number) < m_.designs.size() &&
                          m_.designs[static_cast<std::size_t>(o.number)].raids();
        if (raid && o.who < 0) {
            return create_raid(o, m_.designs[static_cast<std::size_t>(o.number)]);
        }
        if (std::string why = empire_and_star(o); !why.empty()) {
            return why;
        }
        if (raid) {
            return std::format("design {} is a ship of a raid, no empire can have it", o.number);
        }
        if (!ship && (o.number < 0 || static_cast<std::size_t>(o.number) >= m_.designs.size())) {
            return std::format("there is no design {}", o.number);
        }
        if (o.amount < 1 || o.amount > kMissionShipsPerOrder) {
            return std::format("{} ships at once, 1 to {} are allowed", o.amount, kMissionShipsPerOrder);
        }
        if (o.index >= 0 && static_cast<std::size_t>(o.index) >= s_.groups.size()) {
            return std::format("there is no ship group {}", o.index);
        }
        if (o.hold && (o.index < 0 || is_human(g_, o.who))) {
            return "only a group of ships of a computer player can be held";
        }
        const std::vector<int> slots = free_slots(o.who, static_cast<std::size_t>(o.amount));
        if (slots.size() < static_cast<std::size_t>(o.amount)) {
            return std::format("the game has room for {} more ships, not for {}", slots.size(), o.amount);
        }
        std::string error;
        CampaignDesign carried;
        if (ship) {
            const auto& d = ship->design;
            carried = {.kind = static_cast<CampaignDesign::Kind>(ship->kind),
                       .name = d.name,
                       .hull = d.hull,
                       .picture = d.picture % 8,
                       .drive = ship->drive,
                       .armour = ship->armour,
                       .shield = d.shield,
                       .computer = d.computer,
                       .weapons = d.weapons,
                       .specials = d.specials};
        }
        const auto& parts = ship ? carried : m_.designs[static_cast<std::size_t>(o.number)];
        const auto fixed = ship ? fixed_design(*ship, r_.design) : std::nullopt;
        auto design = fixed ? *fixed : design_bytes(o.who, parts, error);
        if (ship && !fixed && !ship->kind) {
            write_parts(design, *ship);
        }
        if (ship && ship->kind != 0) {
            const auto& drive = r_.design.drive[static_cast<std::size_t>(ship->drive)];
            design[dsg::kDDrive] = static_cast<std::uint8_t>(ship->drive);
            design[dsg::kDArmour] = static_cast<std::uint8_t>(ship->armour);
            design[dsg::kDFtl] = static_cast<std::uint8_t>(drive[25]);
            design[dsg::kDSpeed] = static_cast<std::uint8_t>(drive[13]);
        }
        if (!error.empty()) {
            return error;
        }
        if (arrival && !ship) {
            RecordTable reserve(kShipRecord, 1);
            for (int k = 0; k < kDesignRecord; ++k) {
                reserve.w8(0, k, design[static_cast<std::size_t>(k)]);
            }
            if (ship_pass(g_, r_, o.who, fleet_record(reserve, 0)) != ShipPass::ready) {
                return "the reserve design is unavailable on this map";
            }
        }
        RecordTable& ships = g_.ships;
        for (const int slot : slots) {
            blank_slots(slot);
            for (int k = 0; k < kShipRecord; ++k) {
                ships.w8(slot, k, k < kDesignRecord ? design[static_cast<std::size_t>(k)] : 0);
            }
            // A foreign builder has to be a valid picture set in the new galaxy.
            const int foreign = fixed && design[dsg::kDPicture] != 44
                                    ? layout_of(g_.players).code(SpecialOwner::invaders)
                                    : (o.who == 0 ? 1 : 0);
            ships.w8(slot, dsg::kDOwner, ship && ship->captured ? foreign : o.who);
            ships.w8(slot, kShipOwner, o.who);
            ships.w8(slot, kShipMode, 0);
            ships.w16(slot, kShipStar, o.star);
            ships.w16(slot, kShipX, g_.stars.u16(o.star, kStarX));
            ships.w16(slot, kShipY, g_.stars.u16(o.star, kStarY));
            ships.w16(slot, kShipOfficer, 0xFFFF);
            if (arrival) {
                *arrival = slot;
            }
            if (ship) {
                ships.w8(slot, 0x71, ship->level);
                ships.w16(slot, 0x72, ship->experience);
                if (ship->officer >= 0) {
                    ships.w16(slot, kShipOfficer, ship->officer);
                    g_.leaders.w16(ship->officer, kLeaderAssigned, slot);
                    g_.leaders.w8(ship->officer, kLeaderStatus, 1);
                    g_.leaders.w8(ship->officer, kLeaderTimer, 0);
                }
            }
            ships.set_mark(slot, o.index >= 0 ? ship_mark(o.index, o.hold) : 0U);
        }
        // They arrive as every ship does: the star is known to the empire from now on.
        error = run_movement_routine(g_, r_, [&](Movement& movement) {
            for (const int slot : slots) {
                movement.arrive(slot, o.star);
            }
        });
        if (o.index >= 0) {
            s_.groups[static_cast<std::size_t>(o.index)] += o.amount;
        }
        settle(o.who);
        OPENMOO2_LOG_DEBUG("sim", "campaign: {} ships of design {} for empire {} at star {}, group {}, held {}",
                           o.amount, o.number, o.who, o.star, o.index, o.hold);
        return error;
    }

    // A raid (#2928): ships of the invaders or the monsters in orbit, as strong as the game makes them. Their mark
    // keeps the game's own rules for the two away from them.
    std::string create_raid(const CampaignOrder& o, const CampaignDesign& design) {
        constexpr int kKinds = 5, kCrewLevel = 0x71, kCrewExperience = 0x72;
        const bool invaders = design.kind == CampaignDesign::Kind::invader;
        const int which = invaders ? design.hull : design.monster;
        if (o.star < 0 || o.star >= g_.num_stars) {
            return std::format("there is no star {}", o.star);
        }
        if (which < 0 || which >= kKinds) {
            return std::format("there is no ship {} for a raid", which);
        }
        if (o.amount < 1 || o.amount > kMissionShipsPerOrder) {
            return std::format("{} ships at once, 1 to {} are allowed", o.amount, kMissionShipsPerOrder);
        }
        if (o.index >= 0 && static_cast<std::size_t>(o.index) >= s_.groups.size()) {
            return std::format("there is no ship group {}", o.index);
        }
        if (o.hold && o.index < 0) {
            return "only a group of ships can be held";
        }
        const EmpireLayout& lay = layout_of(g_.players);
        const int owner = invaders ? lay.code(SpecialOwner::invaders) : lay.code(SpecialOwner::monster_1) + which;
        const std::vector<int> slots = free_slots(owner, static_cast<std::size_t>(o.amount));
        if (slots.size() < static_cast<std::size_t>(o.amount)) {
            return std::format("the game has room for {} more ships, not for {}", slots.size(), o.amount);
        }
        std::array<int, 2> crew{};
        auto bytes = raid_design(g_, r_, invaders, invaders ? which : owner, crew);
        put_name(bytes, design.name);
        RecordTable& ships = g_.ships;
        for (const int slot : slots) {
            blank_slots(slot);
            for (int k = 0; k < kShipRecord; ++k) {
                ships.w8(slot, k, k < kDesignRecord ? bytes[static_cast<std::size_t>(k)] : 0);
            }
            ships.w8(slot, kShipOwner, owner);
            ships.w16(slot, kShipOfficer, 0xFFFF);
            ships.w8(slot, kCrewLevel, crew[0]);
            ships.w16(slot, kCrewExperience, crew[1]);
            ships.set_mark(slot, kShipRaidBit | (o.index >= 0 ? ship_mark(o.index, o.hold) : 0U));
        }
        const std::string error = run_movement_routine(g_, r_, [&](Movement& movement) {
            for (const int slot : slots) {
                movement.arrive(slot, o.star);
            }
        });
        if (o.index >= 0) {
            s_.groups[static_cast<std::size_t>(o.index)] += o.amount;
        }
        refresh_owner_marks(g_, r_);
        OPENMOO2_LOG_DEBUG("sim", "campaign: a raid of {} ships of owner {} (number {}) at star {}, group {}, held {}",
                           o.amount, owner, which, o.star, o.index, o.hold);
        return error;
    }
    // The records in front of a slot behind the last ship are empty ones.
    void blank_slots(int slot) {
        for (; g_.num_ships <= slot; ++g_.num_ships) {
            g_.ships.w8(g_.num_ships, kShipMode, kModeFree);
        }
    }
    // The author's name for a ship the game has designed; without one it keeps the game's.
    static void put_name(std::array<std::uint8_t, kDesignRecord>& design, const std::string& name) {
        for (std::size_t k = 0; !name.empty() && k <= static_cast<std::size_t>(kDesignNameMax); ++k) {
            design[k] = k < name.size() && k < static_cast<std::size_t>(kDesignNameMax)
                            ? static_cast<std::uint8_t>(name[k])
                            : std::uint8_t{0};
        }
    }

    // The game's own event that keeps every ship at its star (#2928). It runs already in the player's next turn, so no
    // news begins it; the news tell its end.
    std::string close_roads(const CampaignOrder& o) {
        constexpr int kSlot = 9, kSubject = 0, kState = 1, kTimer = 2;
        if (o.amount < 1 || o.amount > kMissionClosedTurns) {
            return std::format("roads closed for {} turns, 1 to {} are allowed", o.amount, kMissionClosedTurns);
        }
        g_.events.w8(kSlot, kSubject, 0xFF);
        g_.events.w8(kSlot, kState, ev_running);
        g_.events.w8(kSlot, kTimer, 0);
        g_.players.set_mark(kRoadTurns, static_cast<std::uint32_t>(o.amount));
        update_flux_state(g_);
        return stop_departures();
    }
    // Ships that were told to leave and are still at their star stay there, as if the event had refused the order:
    // those of races that do not mind it fly, and so does a fleet to the home of the invaders.
    std::string stop_departures() {
        constexpr int kModeOrdered = 2, kOrderedBase = 1000, kFliesAnyway = 0x8BC;
        constexpr int kShipKind = 0x11, kColonyShip = 1, kOutpostShip = 4, kColonisePlanet = 0x1C,
                      kColoniseOrder = 0x24;
        return run_movement_routine(g_, r_, [&](Movement& movement) {
            MovementState& m = g_.movement_shell;
            for (int s = 0; s < m.num_ships; ++s) {
                const int owner = m.ships.i8(s, kShipOwner);
                if (m.ships.u8(s, kShipMode) != kModeOrdered || owner < 0 || owner >= m.num_players ||
                    m.players.u8(owner, kFliesAnyway) != 0 || m.ships.i16(s, kShipStar) == kOrderedBase + m.num_stars) {
                    continue;
                }
                const int star = movement.star_at(m.ships.u16(s, kShipX), m.ships.u16(s, kShipY));
                if (star < 0 || star >= m.num_stars) {
                    continue;  // between two stars it flies on
                }
                movement.set_destination({s}, star, {});  // no turns to fly: in orbit again
                // It forgets the planet it was to settle; in a warship the same bytes are weapons.
                if (const int kind = m.ships.u8(s, kShipKind); kind == kColonyShip || kind == kOutpostShip) {
                    m.ships.w16(s, kColonisePlanet, 0xFFFF);
                    m.ships.w16(s, kColoniseOrder, 0);
                }
                OPENMOO2_LOG_DEBUG("sim", "campaign: ship {} of empire {} stays at star {}, the roads are closed", s,
                                   owner, star);
            }
        });
    }

    std::string remove_group(const CampaignOrder& o) {
        const std::vector<int> ships = group(o.index);
        if (ships.empty()) {
            return std::format("no ship of group {} is left", o.index);
        }
        return remove(ships);
    }

    // The ships a new game gives, before the author's own ones: every ship of the empire without a group.
    std::string remove_ships(const CampaignOrder& o) {
        if (!plays(g_, o.who)) {
            return std::format("empire {} is not in the game", o.who);
        }
        std::vector<int> ships;
        for (int s = g_.num_ships - 1; s >= 0; --s) {
            if (g_.ships.i8(s, kShipOwner) == o.who && g_.ships.u8(s, kShipMode) < kModeFree &&
                ship_group(g_.ships, s) < 0 && std::ranges::find(s_.arrivals, s) == s_.arrivals.end()) {
                ships.push_back(s);
            }
        }
        return ships.empty() ? std::string{} : remove(ships);
    }

    // Takes ships out of the game, one in refit out of the build list of its yard as well.
    std::string remove(const std::vector<int>& ships) {
        std::vector<int> owners;
        for (const int slot : ships) {
            std::ranges::replace(s_.arrivals, slot, -1);
            owners.push_back(g_.ships.i8(slot, kShipOwner));
            for (int c = 0; c < g_.num_colonies; ++c) {
                const int first = g_.colonies.i16(c, kColonyQueue);
                queue_delete_item(g_.colonies, c, kFirstShipCode - slot);
                if (first != g_.colonies.i16(c, kColonyQueue)) {
                    fill_emptied_list(g_, c);
                }
            }
        }
        const std::string error = run_movement_routine(g_, r_, [&](Movement& movement) {
            for (const int slot : ships) {
                // An officer on board is without a post again; he does not go with the ship.
                if (const int officer = movement_officer(slot); officer >= 0) {
                    movement.leader_release(officer);
                }
                movement.remove_ship(slot);
            }
        });
        for (const int owner : owners) {
            if (plays(g_, owner)) {
                settle(owner);
            }
        }
        return error;
    }

    std::string hold_group(const CampaignOrder& o) {
        const std::vector<int> ships = group(o.index);
        if (ships.empty()) {
            return std::format("no ship of group {} is left", o.index);
        }
        for (const int slot : ships) {
            if (const int owner = g_.ships.i8(slot, kShipOwner);
                o.hold && owner < g_.num_players && is_human(g_, owner)) {
                return "only ships of a computer player can be held";
            }
            if (o.hold && g_.ships.u8(slot, kShipMode) != 0) {
                return std::format("ship {} of group {} is not at a star", slot, o.index);
            }
        }
        for (const int slot : ships) {
            g_.ships.set_mark(slot,
                              ship_mark(o.index, o.hold) | (g_.ships.mark(slot) & (kShipBroughtBit | kShipRaidBit)));
        }
        return {};
    }

    // ---- research ----
    // Locks or frees every technology that `which` names, for one empire or (-1) for all.
    template <class Which>
    std::string lock(int who, const Which& which, bool locked) {
        for (int p = 0; p < g_.num_players; ++p) {
            for (int t = 1; t < kTechnologies && plays(g_, p) && (who < 0 || who == p); ++t) {
                if (!which(t) || start_technology(t) || technology_locked(g_.players, p, t) == locked) {
                    continue;
                }
                if (std::string error = run_technology_lock(g_, r_, p, t, locked); !error.empty()) {
                    return error;
                }
            }
        }
        return {};
    }
    // What costs too much, and the endless levels. What only comes from others has no cost.
    std::string limit_research(const CampaignOrder& o) {
        const auto beyond = [&](int technology) {
            const int field = r_.research.app_field[static_cast<std::size_t>(technology)];
            const bool costs = field > 0 && field < kResearchFields && field != kUnreachableField;
            return costs &&
                   ((o.amount >= 0 && r_.research.cost_of(field) > o.amount) || (o.hold && field >= kFirstRepeatField));
        };
        return lock(o.who, beyond, true);
    }

    // ---- presents ----
    std::string give_technology(const CampaignOrder& o) {
        if (g_.players.u8(o.who, kTechState + o.number) == kKnown) {
            return {};
        }
        return run_technology_gain(g_, r_, o.who, o.number);
    }

    // The leader comes as after a hire, without a price; what he brings along comes with him.
    std::string give_leader(const CampaignOrder& o) {
        const std::size_t effects = g_.effects.size(), notes = g_.notes.size();
        const Rng before = g_.rng;
        const bool gift = o.kind == CampaignOrderKind::give_leader;
        std::string error = run_leader_routine(g_, r_, [&](Leaders& leaders) {
            if (leaders.commit(o.number, o.who, true) && gift) {
                leaders.withdraw_if_full(o.who);
            }
        });
        // As every order of a campaign: no trace in the reports and the random stream of the game.
        g_.effects.resize(effects);
        g_.notes.resize(notes);
        g_.rng = before;
        if (error.empty() && g_.leaders.i8(o.number, kLeaderEmployer) != o.who) {
            return std::format("empire {} has no place for leader {}", o.who, o.number);
        }
        if (error.empty()) {
            reserve_leader(g_.players, o.number, false);
            if (gift && o.number == kGuardianOfficer) {
                g_.players.set_mark(kGuardianAlong, kGuardianGift);
            }
        }
        settle(o.who);
        return error;
    }

    // A leader from the map before is there only once, wherever this map would have offered him (#2488). An offer to
    // the same empire makes room for him; somebody who serves it already does not.
    std::string bring_leader(const CampaignOrder& o) {
        const RecordTable& leaders = g_.leaders;
        const int kind = leaders.u8(o.number, kLeaderKind);
        std::vector<int> offers;
        int serving = 0;
        for (int l = 0; l < leaders.count(); ++l) {
            if (l == o.number || leaders.i8(l, kLeaderEmployer) != o.who || leaders.u8(l, kLeaderKind) != kind) {
                continue;
            }
            const int status = leaders.u8(l, kLeaderStatus);
            if (status == kLeaderOffered) {
                offers.push_back(l);
            } else if (status <= kLastServing) {
                ++serving;
            }
        }
        const int places = r_.leaders.max_per_kind;
        if (serving >= places) {
            return std::format("empire {} has {} of {} leaders of this kind: no place for leader {}", o.who, serving,
                               places, o.number);
        }
        while (!offers.empty() && serving + static_cast<int>(offers.size()) >= places) {
            free_leader(g_, offers.back());
            offers.pop_back();
        }
        free_leader(g_, o.number);
        restore_bag_leader(g_.leaders, o, r_);
        return give_leader(o);
    }

    // The planet at place `orbit` of the star, -1 none.
    int planet_at(int star, int orbit) const { return planet_of(g_, star, orbit); }

    std::string give_building(const CampaignOrder& o) {
        const int colony = colony_for(g_, o);
        if (g_.colonies.u8(colony, kColonyBuildings + o.number) != 0) {
            return {};
        }
        std::string error = run_ai_routine(g_, r_, [&](Ai& ai) {
            ai.economy().add_building(colony, o.number);
            ai.colony_calculation(colony);
        });
        // The turns of the others' fleets are counted again, as when a colony finishes it (#2262).
        constexpr int kSlowsForeigners = 45;
        if (error.empty() && o.number == kSlowsForeigners) {
            bool counted = true;
            error = run_movement_routine(g_, r_,
                                         [&](Movement& movement) { counted = movement.recompute_etas(o.who, false); });
            if (!counted) {
                error = std::format("the travel turns to star {} cannot be counted", o.star);
            }
        }
        return error;
    }

    // Another climate and other minerals for a planet nobody lives on, and another size if wanted. Its gravity and
    // special stay.
    std::string change_planet(const CampaignOrder& o) {
        const int planet = o.star >= 0 && o.star < g_.num_stars ? planet_at(o.star, o.orbit) : -1;
        if (planet < 0 || g_.planets.u8(planet, kPlanetKind) != kKindPlanet) {
            return std::format("star {} has no planet at place {}", o.star, o.orbit);
        }
        if (o.number < 0 || o.number >= kClimates || o.amount < 0 || o.amount >= kMineralKinds) {
            return std::format("there is no climate {} with minerals {}", o.number, o.amount);
        }
        if (o.index < -1 || o.index >= kSizes) {
            return std::format("there is no size {}", o.index);
        }
        if (g_.planets.i16(planet, kPlanetColony) >= 0) {
            return std::format("the planet at star {}, place {}, has a colony", o.star, o.orbit);
        }
        // The food of a planet is that of its climate and what its special adds.
        const auto& foods = r_.economy.climate_food;
        const int food = g_.planets.u8(planet, kPlanetFood) + econ::pick(foods, o.number) -
                         econ::pick(foods, g_.planets.u8(planet, kPlanetClimate));
        g_.planets.w8(planet, kPlanetFood, std::clamp(food, 0, 0xFF));
        g_.planets.w8(planet, kPlanetClimate, o.number);
        g_.planets.w8(planet, kPlanetMinerals, static_cast<int>(o.amount));
        if (o.index >= 0) {
            g_.planets.w8(planet, kPlanetSize, o.index);
            // What hangs on the size; nothing where the planet had none (at a black hole).
            for (const auto& [at, by_size] :
                 {std::pair{kPlanetFarms, &r_.economy.size_farms}, std::pair{kPlanetRoom, &r_.economy.size_pop_base}}) {
                if (g_.planets.u8(planet, at) != 0) {
                    g_.planets.w8(planet, at, econ::pick(*by_size, o.index));
                }
            }
        }
        return {};
    }

    // Keeps one more free place in the table of the colonies for the empire. A turn keeps them only for the colony
    // ships that are where they can settle: none without ships, and a present must not take the place of a settler. The
    // next turn hands all of them out anew. False = the empire has none, and every place is taken or kept for others.
    bool keep_place(int who) {
        constexpr int kNobody = -1;
        bool kept = false;
        int spare = -1;
        for (int c = 0; c < g_.colonies.count(); ++c) {
            const int reserved = g_.colonies.i8(c, kColonyReserved);
            const bool empty = c >= g_.num_colonies || g_.colonies.i16(c, kColonyPlanet) < 0;
            kept = kept || reserved == who;
            spare = spare < 0 && empty && reserved == kNobody ? c : spare;
        }
        if (spare >= 0) {
            g_.colonies.w8(spare, kColonyReserved, who);
        }
        return kept || spare >= 0;
    }

    std::string create_colony(const CampaignOrder& o) {
        if (std::string why = empire_and_star(o); !why.empty()) {
            return why;
        }
        if (o.amount < 1 || o.amount > kMissionPeople) {
            return std::format("a colony of {} people, 1 to {} are allowed", o.amount, kMissionPeople);
        }
        const auto free = [&](int planet) {
            if (planet < 0 || g_.planets.u8(planet, kPlanetKind) != kKindPlanet) {
                return false;
            }
            const int c = g_.planets.i16(planet, kPlanetColony);
            return c < 0 || (g_.colonies.i8(c, kColonyOwner) == o.who && g_.colonies.u8(c, kColonyOutpost) != 0);
        };
        int planet = o.orbit >= 0 ? planet_at(o.star, o.orbit) : -1;
        int room = -1;
        std::string error = run_ai_routine(g_, r_, [&](Ai& ai) {
            for (int k = 0; o.orbit < 0 && k < kOrbits; ++k) {
                const int p = planet_at_of(ai.state(), o.star, k);
                if (p >= 0 && p < g_.num_planets && free_in(ai.state(), p, o.who)) {
                    if (const int n = ai.economy().max_population(p, o.who); n > room) {
                        room = n;
                        planet = p;
                    }
                }
            }
            if (planet >= 0) {
                room = ai.economy().max_population(planet, o.who);
            }
        });
        if (!error.empty()) {
            return error;
        }
        if (!free(planet)) {
            return std::format("star {} has no free planet for a colony (orbit {})", o.star, o.orbit);
        }
        if (g_.planets.i16(planet, kPlanetColony) < 0 && !keep_place(o.who)) {
            return std::format("the game has no room for one more colony of empire {}", o.who);
        }
        const int people = static_cast<int>(std::min<std::int64_t>(o.amount, std::clamp(room, 1, econ::kPopPlaces)));
        const bool human = is_human(g_, o.who);
        error = run_ai_routine(g_, r_, [&](Ai& ai) {
            ai.found_colony(planet, o.who);
            RecordTable& colonies = ai.state().colonies;
            const int colony = ai.state().planets.i16(planet, kPlanetColony);
            if (colony < 0) {
                return;
            }
            // More people of the first one's kind; natives of the planet, when it had some, stay.
            for (int k = colonies.u8(colony, kColonyPeople); k < people; ++k) {
                colonies.w32(colony, kColonyPops + 4 * k, colonies.u32(colony, kColonyPops));
                colonies.w8(colony, kColonyPeople, k + 1);
            }
            if (human) {  // as after a founding by the player: trade goods, the notice is read
                colonies.w16(colony, kColonyQueue, 0xFFFE);
                colonies.w16(colony, kColonyNotice, 0xFFFF);
            }
            ai.colony_calculation(colony);
        });
        explore(o.who, o.star);
        refresh_owner_marks(g_, r_);
        return error;
    }
    // The same questions while the tables are lent to the economy.
    static int planet_at_of(const EconomyState& st, int star, int orbit) {
        return st.stars.i16(star, kStarOrbits + 2 * orbit);
    }
    static bool free_in(const EconomyState& st, int planet, int empire) {
        const int c = st.planets.i16(planet, kPlanetColony);
        return st.planets.u8(planet, kPlanetKind) == kKindPlanet &&
               (c < 0 || (st.colonies.i8(c, kColonyOwner) == empire && st.colonies.u8(c, kColonyOutpost) != 0));
    }

    // ---- treaties ----
    std::string relations(const CampaignOrder& o) {
        if (o.kind == CampaignOrderKind::lock_treaty) {
            constexpr std::int64_t kLast = 0xFFFF'FFFFLL;
            lock_treaty(g_.players, o.who, o.whom, static_cast<std::uint32_t>(std::min(g_.stardate + o.amount, kLast)));
            // The end of the treaties or a war that one of them is about to tell the other does not come any more.
            constexpr int kMessage = 0x657;
            for (const auto& [a, b] : {std::pair{o.who, o.whom}, std::pair{o.whom, o.who}}) {
                const int message = g_.players.u8_of(a, kMessage, b);
                if ((message >= 0x30 && message <= 0x33) || message == 0x39 || message == 0x3A) {
                    g_.players.w8_of(a, kMessage, b, 0);
                }
            }
            return {};
        }
        if (o.kind == CampaignOrderKind::change_relation) {
            for (const auto& [a, b] : {std::pair{o.who, o.whom}, std::pair{o.whom, o.who}}) {
                for (const int field : {dip::kAtt, dip::kAttTarget}) {
                    const std::int64_t now = g_.players.i8_of(a, field, b);
                    g_.players.w8_of(a, field, b, std::clamp<std::int64_t>(now + o.amount, -kMood, kMood));
                }
            }
            return {};
        }
        // The author's word stands above his own lock, which ends with it. The two know each other from now on, else
        // their first meeting would wipe the treaty out again.
        lock_treaty(g_.players, o.who, o.whom, 0);
        for (const auto& [a, b] : {std::pair{o.who, o.whom}, std::pair{o.whom, o.who}}) {
            // An explicit treaty or war replaces the agreement the campaign was keeping (#2326).
            if (g_.players.mark(kCouncilWars + a) == static_cast<std::uint32_t>(b + 1)) {
                g_.players.set_mark(kCouncilWars + a, 0);
            }
            g_.players.w8_of(a, dip::kContact, b, 1);
            g_.players.w8_of(a, dip::kWarFlag, b, 1);
            g_.players.w8_of(a, dip::kPending, b, 0xFF);
        }
        constexpr int kFirstWar = 4;
        if (o.kind == CampaignOrderKind::set_treaty &&
            (o.treaty == TreatyKind::trade || o.treaty == TreatyKind::research)) {
            // It stands beside a pact, but not beside a war, which ends as with every treaty.
            if (g_.players.u8_of(o.who, dip::kTreaty, o.whom) >= kFirstWar) {
                const std::string error = run_diplomacy_routine(g_, r_, [&](Diplomacy& diplomacy) {
                    diplomacy.make_peace(o.who, o.whom);
                    diplomacy.set_treaty(o.who, o.whom, 0);
                });
                if (!error.empty()) {
                    return error;
                }
            }
            const bool research = o.treaty == TreatyKind::research;
            if (g_.players.u8_of(o.who, research ? dip::kResearch : dip::kTrade, o.whom) == 0) {
                sign_agreement(g_, r_, o.who, o.whom, research);
            }
            return {};
        }
        std::string error = run_diplomacy_routine(g_, r_, [&](Diplomacy& diplomacy) {
            if (o.kind == CampaignOrderKind::declare_war) {
                diplomacy.declare_war(o.who, o.whom);
                return;
            }
            RecordTable& players = g_.diplomacy.core.players;  // lent to the routine
            if (players.u8_of(o.who, dip::kTreaty, o.whom) >= kFirstWar) {
                diplomacy.make_peace(o.who, o.whom);
            }
            const int kind = o.treaty == TreatyKind::alliance ? 2 : o.treaty == TreatyKind::non_aggression ? 1 : 0;
            diplomacy.set_treaty(o.who, o.whom, kind);
        });
        if (error.empty() && o.kind == CampaignOrderKind::set_treaty && o.treaty == TreatyKind::none) {
            end_agreements(o.who, o.whom);
        }
        return error;
    }
    // Trade and research of the two end by the author's word: nobody broke them, so nobody minds.
    void end_agreements(int a, int b) {
        bool stood = false;
        for (const auto& [x, y] : {std::pair{a, b}, std::pair{b, a}}) {
            for (const int field : {dip::kTrade, dip::kResearch}) {
                stood = stood || g_.players.u8_of(x, field, y) != 0;
                g_.players.w8_of(x, field, y, 0);
            }
        }
        if (stood) {
            recalculate_empire(g_, r_, a);
            recalculate_empire(g_, r_, b);
        }
    }

    // The empire's sums and the marks of the map after its ships changed.
    void settle(int empire) {
        recalculate_empire(g_, r_, empire);
        refresh_owner_marks(g_, r_);
    }
    // The officer of a ship while the movement holds the tables.
    int movement_officer(int slot) const {
        const int officer = g_.movement_shell.ships.i16(slot, kShipOfficer);
        return officer < g_.movement_shell.leaders.count() ? officer : -1;
    }

    TurnState& g_;
    const TurnRules& r_;
    const Mission& m_;
    MissionState& s_;
};

}  // namespace

int fleet_room(const TurnState& game) {
    int room = game.ships.count() - game.num_ships;
    for (int i = 0; i < game.num_ships; ++i) {
        room += game.ships.u8(i, kShipMode) == kModeFree ? 1 : 0;
    }
    return room;
}

int land_ship(TurnState& game, const TurnRules& rules, const Mission& mission, MissionState& state,
              const FleetShip* ship) {
    return Orders(game, rules, mission, state).land(ship);
}

void reserve_map_leaders(TurnState& game, const std::vector<int>& leaders) {
    for (const int leader : leaders) {
        const CampaignOrder lock{.kind = CampaignOrderKind::lock_leader, .number = leader, .hold = true};
        if (game_order_fault(game, lock).empty()) {
            change_reservation(game, leader, true);
        }
    }
}

void restore_bag_leader(RecordTable& leaders, const CampaignOrder& o, const TurnRules& rules) {
    const std::int64_t most = std::max(rules.leaders.max_experience, 0);
    leaders.w16(o.number, kLeaderExperience, std::clamp<std::int64_t>(o.amount, 0, most));
    if (o.skills != std::array<std::uint32_t, 2>{}) {  // else keep what the new game drew
        constexpr int kGeneral = 0x26, kSpecial = 0x2A, kValue = 0x32;
        const auto known = leader_skill_bits(rules.leaders);
        leaders.w32(o.number, kGeneral, o.skills[0] & known[0]);
        leaders.w32(o.number, kSpecial, o.skills[1] & known[1]);
        leaders.w16(o.number, kValue, leader_hire_value(leaders, o.number, rules.leaders, rules.research));
    }
}

void tidy_ship_marks(TurnState& state) {
    RecordTable& ships = state.ships;
    for (int i = 0; static_cast<std::size_t>(refit_mark(i)) < state.players.marks().size(); ++i) {
        if (i >= state.num_ships || ships.u8(i, kShipMode) != kModeRefit) {
            for (int j = 0; j < kRefitWords; ++j) {
                state.players.set_mark(refit_mark(i) + j, 0);
            }
        }
    }
    if (ships.marks().empty()) {
        return;
    }
    std::vector<std::uint32_t> marks = ships.marks();
    for (std::size_t k = 0; k < marks.size(); ++k) {
        if (marks[k] == 0) {
            continue;
        }
        const int slot = static_cast<int>(k);
        const int mode = ships.u8(slot, kShipMode);
        const int owner = ships.i8(slot, kShipOwner);
        if (slot >= state.num_ships || (mode >= kModeFree && mode <= kModeLost)) {
            static_assert(kModeFree < kModeQueued && kModeQueued < kModeScrapped && kModeScrapped < kModeLost);
            marks[k] = 0;
        } else if (owner >= 0 && owner < state.num_players && (marks[k] & kShipRaidBit) != 0) {
            marks[k] = 0;  // captured: the raid has lost it
        } else if (owner >= 0 && owner < state.num_players && is_human(state, owner)) {
            marks[k] &= ~kShipHeldBit;
        }
    }
    while (!marks.empty() && marks.back() == 0) {
        marks.pop_back();
    }
    if (marks != ships.marks()) {
        ships.set_marks(std::move(marks));
    }
}

// See the header.
bool ship_in_yard(const RecordTable& ships, int num_ships, const RecordTable& colonies, const RecordTable& planets,
                  int colony, int ship) noexcept {
    if (ship < 0 || ship >= num_ships || ship >= ships.count()) {
        return false;
    }
    const int mode = ships.u8(ship, kShipMode), planet = colonies.i16(colony, kColonyPlanet);
    return (mode == kModeRefit || mode == kModeQueued) && planet >= 0 && planet < planets.count() &&
           ships.i8(ship, kShipOwner) == colonies.i8(colony, kColonyOwner) &&
           ships.i16(ship, kShipStar) == planets.u8(planet, kPlanetStar);
}

// See the header.
int tidy_ship_orders(TurnState& state) {
    int dropped = 0;
    for (int c = 0; c < state.num_colonies; ++c) {
        if (state.colonies.i8(c, kColonyOwner) < 0) {
            continue;
        }
        const int before = dropped;
        for (int k = 0; k < kQueuePlaces;) {
            const int item = state.colonies.i16(c, kColonyQueue + 2 * k);
            if (item > kFirstShipCode ||
                ship_in_yard(state.ships, state.num_ships, state.colonies, state.planets, c, kFirstShipCode - item)) {
                ++k;
                continue;
            }
            OPENMOO2_LOG_INFO("sim", "colony {}: the order of ship {}, which is not in its yard, leaves the build list",
                              c, kFirstShipCode - item);
            queue_delete_item(state.colonies, c, item);  // the next item stands in this place now
            ++dropped;
        }
        if (dropped != before) {
            fill_emptied_list(state, c);
        }
    }
    return dropped;
}

bool building_stays(int number) noexcept {
    constexpr std::array<int, 5> kUsedUp{11, 17, 37, 44, 48};
    return number >= 1 && number < kBuildings && std::ranges::find(kUsedUp, number) == kUsedUp.end();
}

std::string game_order_fault(const TurnState& game, const CampaignOrder& o) {
    switch (o.kind) {
        case CampaignOrderKind::give_technology:
            if (!plays(game, o.who)) {
                return std::format("empire {} is not in the game", o.who);
            }
            return o.number > 0 && o.number < kTechnologies ? std::string{}
                                                            : std::format("there is no technology {}", o.number);
        case CampaignOrderKind::lock_technology:
        case CampaignOrderKind::limit_research:
        case CampaignOrderKind::take_technology: {
            const bool all = o.who == -1 && o.kind != CampaignOrderKind::take_technology;
            if (!all && !plays(game, o.who)) {
                return std::format("empire {} is not in the game", o.who);
            }
            if (o.kind == CampaignOrderKind::limit_research) {
                return o.amount >= -1 ? std::string{} : std::format("a limit of {} points", o.amount);
            }
            if (o.number <= 0 || o.number >= kTechnologies || start_technology(o.number)) {
                return std::format("technology {} cannot be locked or taken", o.number);
            }
            return o.kind == CampaignOrderKind::take_technology && government_technology(o.number)
                       ? std::format("technology {} has changed the government", o.number)
                       : std::string{};
        }
        case CampaignOrderKind::bring_field: {
            constexpr int kFieldState = 0xC4, kOpen = 2, kMostLevels = 255;
            if (!plays(game, o.who)) {
                return std::format("empire {} is not in the game", o.who);
            }
            const bool repeats = o.number >= kFirstRepeatField;
            const bool there = o.number > 0 && o.number < kResearchFields && o.number != kUnreachableField;
            if (!there || (repeats && (o.amount < 1 || o.amount > kMostLevels))) {
                return std::format("there is no field {} with {} levels", o.number, o.amount);
            }
            // `hold`: an earlier field of the branch stays open, so this one is still closed (#2502).
            const int state = game.players.u8(o.who, kFieldState + o.number);
            return state == kOpen || (o.hold && state < kOpen)
                       ? std::string{}
                       : std::format("field {} is not open (state {})", o.number, state);
        }
        case CampaignOrderKind::lock_leader:
        case CampaignOrderKind::give_leader:
        case CampaignOrderKind::bring_leader: {
            const bool lock = o.kind == CampaignOrderKind::lock_leader;
            if (!lock && !plays(game, o.who)) {
                return std::format("empire {} is not in the game", o.who);
            }
            if (o.number < 0 || o.number >= game.leaders.count()) {
                return std::format("there is no leader {}", o.number);
            }
            if (lock && !o.hold) {
                return {};
            }
            if (o.kind == CampaignOrderKind::bring_leader && leader_reserved(game.players, o.number)) {
                return std::format("leader {} is reserved for the story", o.number);
            }
            const int status = game.leaders.u8(o.number, kLeaderStatus);
            const int employer = game.leaders.i8(o.number, kLeaderEmployer);
            // A reservation or arrival can take the place of an offer or a find.
            const bool waits = (lock || o.kind == CampaignOrderKind::bring_leader) &&
                               (status == kLeaderFree || status == kLeaderOffered || status == kLeaderWaitsAtStar);
            return waits || (status == kLeaderFree && employer == -1)
                       ? std::string{}
                       : std::format("leader {} is not free (state {}, empire {})", o.number, status, employer);
        }
        case CampaignOrderKind::give_building:
            if (!plays(game, o.who)) {
                return std::format("empire {} is not in the game", o.who);
            }
            if (o.star < 0 || o.star >= game.num_stars) {
                return std::format("there is no star {}", o.star);
            }
            if (!building_stays(o.number)) {
                return std::format("building {} does not stay in a colony", o.number);
            }
            return colony_for(game, o) >= 0
                       ? std::string{}
                       : std::format("empire {} has no colony at star {} (orbit {})", o.who, o.star, o.orbit);
        case CampaignOrderKind::set_treaty:
        case CampaignOrderKind::declare_war:
        case CampaignOrderKind::lock_treaty:
        case CampaignOrderKind::change_relation:
            if (!plays(game, o.who) || !plays(game, o.whom) || o.who == o.whom) {
                return std::format("the empires {} and {} are no two empires of the game", o.who, o.whom);
            }
            return o.kind == CampaignOrderKind::lock_treaty && o.amount < 1
                       ? std::format("a treaty cannot be locked for {} turns", o.amount)
                       : std::string{};
        case CampaignOrderKind::give_research:
        case CampaignOrderKind::add_people:
        case CampaignOrderKind::set_special:
            return script_order_fault(game, o);
        default:
            return {};  // Orders looks itself: no script gives these
    }
}

std::string apply_game_order(TurnState& game, const TurnRules& rules, const Mission& mission, MissionState& state,
                             const CampaignOrder& order) {
    return Orders{game, rules, mission, state}.apply(order);
}

std::string campaign_order_text(const CampaignOrder& order) {
    static constexpr std::array<std::string_view, 32> kNames{
        "message",         "show_scene",    "show_goal",     "end_goal",     "set_flag",        "add",
        "end_map",         "give_money",    "reveal_star",   "create_ships", "remove_group",    "hold_group",
        "give_technology", "give_building", "create_colony", "set_treaty",   "declare_war",     "lock_treaty",
        "change_relation", "remove_ships",  "give_leader",   "bring_leader", "lock_technology", "limit_research",
        "take_technology", "bring_field",   "change_planet", "lock_leader",  "give_research",   "add_people",
        "set_special",     "close_roads"};
    static constexpr std::array<std::string_view, 5> kTreaties{"non_aggression", "alliance", "trade", "research",
                                                               "none"};
    std::string out = std::format("campaign {}", kNames[static_cast<std::size_t>(order.kind) % kNames.size()]);
    const auto put = [&out](std::string_view name, std::int64_t value) {
        if (value != -1) {
            out += std::format(" {}={}", name, value);
        }
    };
    put("who", order.who);
    put("whom", order.whom);
    put("star", order.star);
    put("orbit", order.orbit);
    put("index", order.index);
    put("number", order.number);
    out += std::format(" amount={}", order.amount);
    if (order.skills != std::array<std::uint32_t, 2>{}) {
        out += std::format(" skills={}/{}", order.skills[0], order.skills[1]);
    }
    if (order.kind == CampaignOrderKind::set_treaty) {
        out += std::format(" treaty={}", kTreaties[static_cast<std::size_t>(order.treaty) % kTreaties.size()]);
    }
    if (order.kind == CampaignOrderKind::bring_field && order.hold) {
        out += " behind";
    }
    if (order.kind == CampaignOrderKind::create_ships || order.kind == CampaignOrderKind::hold_group ||
        order.kind == CampaignOrderKind::lock_leader) {
        out += order.hold ? " hold" : " free";
    }
    return out;
}

}  // namespace openmoo2::sim
