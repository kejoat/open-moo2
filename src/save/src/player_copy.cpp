// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The copy of a game for one person (player_copy.hpp): first what he knows (which empires, stars, planets, colonies and
// ships), then every record through its list of rules (player_copy_rules.hpp), then the fields whose value decides.
#include "openmoo2/save/player_copy.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <format>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "openmoo2/core/build_lists.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/scouts.hpp"
#include "openmoo2/save/before_orders.hpp"
#include "openmoo2/save/colony_state.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/fleets.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/message_queue.hpp"
#include "openmoo2/save/planets_list.hpp"
#include "openmoo2/save/player_marks.hpp"
#include "openmoo2/save/races_screen.hpp"
#include "openmoo2/save/seats.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/campaign_marks.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/empire_record.hpp"
#include "openmoo2/sim/summary_messages.hpp"
#include "player_copy_rules.hpp"
#include "tail_values.hpp"

namespace openmoo2::save {
namespace {

using copy_rules::Field;
using copy_rules::Who;
using MutBytes = std::span<std::uint8_t>;
using ConstBytes = std::span<const std::uint8_t>;

constexpr std::uint16_t kNone16 = 0xFFFF;
constexpr std::uint8_t kNone8 = 0xFF;
constexpr std::uint8_t kAlliance = 2, kFirstWar = 4, kTechKnown = 3;

// Fields that a function of its own decides, by their place in the records.
constexpr std::size_t kIncome = 0xAE, kTributeGot = 0xE78, kTechs = 0x117, kTechCount = 212, kHeardOf = 0x58D;
constexpr std::size_t kOfferedLeader = 0x5A1;
constexpr std::size_t kMessage = 0x657, kWanted = 0x7AF, kFeelings = 0x68F, kFeelingStep = 0x10;
constexpr std::size_t kStarSpecial = 0x28, kStarWormhole = 0x29, kStarController = 0x37, kStarColonies = 0x38;
constexpr std::size_t kStarOwnerMark = 0x14, kStarOrbits = 0x4A, kStarArrived = 0x34;
constexpr std::size_t kColonyReserved = 1, kColonyPeople = 0x0C, kPeoplePlaces = 42, kLargerHomes = 15;
constexpr std::uint8_t kKindBits = 0x0F;
// What decides how many people a planet holds besides its size and climate (Economy::max_population).
constexpr std::array<std::size_t, 3> kRoomTraits{0x8AB, 0x8AC, 0x8B6};
constexpr std::size_t kRoomTech = 3;
constexpr std::size_t kShipArmour = 0x16, kShipWeapons = 0x1C, kShipDamage = 0x7B;
constexpr std::size_t kShipPrice = 0x5E, kShipOwner = 0x63, kShipMode = 0x64, kShipGoal = 0x65, kShipTurnsLeft = 0x6D;
constexpr std::size_t kShipSettles = 0x24, kShipSettlesAt = 0x1C;  // a colony ship's order lies over its weapons
constexpr std::array<std::size_t, 2> kHullDevices{14, 27};         // bits the damage bar counts with
constexpr std::uint8_t kInOrbit = 0, kInTransit = 1, kLastOnMap = 2;
constexpr std::uint16_t kOrdered = 1000, kHiddenGoal = 1500;  // as sim/src/player_view.cpp hides an open goal
constexpr std::size_t kLeaderPost = 0x35, kLeaderStatus = 0x39, kLeaderEmployer = 0x3A;
constexpr std::uint8_t kLeaderOffers = 4, kLeaderMarooned = 5, kLeaderDead = 0xFE;

std::uint16_t u16_at(ConstBytes b, std::size_t at) {
    return at + 1 < b.size() ? static_cast<std::uint16_t>(b[at] | (b[at + 1] << 8)) : std::uint16_t{0};
}
void put16(MutBytes b, std::size_t at, std::uint16_t v) {
    if (at + 1 < b.size()) {
        b[at] = static_cast<std::uint8_t>(v & 0xFFU);
        b[at + 1] = static_cast<std::uint8_t>(v >> 8U);
    }
}

// The part for 13 empires holds the same masks, shares and lists as the 1.31 save, continued (tail_values.hpp). Whoever
// puts something else there has to say here who may know it, and to copy it; until then it stays blank in a copy.
static_assert(detail::kWideTailSize ==
                  3 + 4 * detail::kMoreEmpires + detail::kMoreMessages * 18 + detail::kMoreSpyReports * 19,
              "a new part of the wide tail has no rule who may know it");

// ---- what he knows ----

// What he knows of a star or of what lies there.
enum class Sight : std::uint8_t { nothing, outline, explored };

struct ShipSight {
    bool own = false;     // his ship, or a free slot kept for him
    bool listed = false;  // stands in a build list of his
    bool named = false;   // the post of an officer of his, or a message names it
    bool class_told = false, price_told = false, owner_told = false;  // a message tells of it
    bool seen = false;                                                // a ship of somebody else on his map
    bool goal_hidden = false;
    std::uint16_t orbits = kNone16;  // seen in orbit at this star, whatever its orders say
};

struct Knows {
    std::size_t me = 0;
    std::span<const std::string> journal{};
    std::size_t empires = 0;                               // slots of the game
    bool sees_all = false;                                 // the trait, or an officer who knows the galaxy
    unsigned met = 0, alive = 0, allies = 0, talkers = 0;  // bits of empires; `talkers` have a message for him
    unsigned contact = 0, graph = 0, statistics = 0, identity = 0;
    std::vector<Sight> stars{}, planets{}, colonies{};
    unsigned settlers = 0, residents = 0;  // owners of colonies he sees, and whose people live there
    std::vector<bool> named{};             // stars
    std::vector<bool> buildings{};         // stars where he sees what stands on the colonies
    std::vector<ShipSight> ships{};
    std::vector<sim::MessageRecord> told{};  // the messages of the turn to him, with what their sentences say
    std::array<bool, copy_rules::kLeaderSlots> leaders{}, leader_names{};  // all of the record, or its name
};

constexpr bool has(unsigned mask, std::size_t bit) noexcept {
    return bit < 32 && ((mask >> bit) & 1U) != 0;
}

void lift(Sight& s, Sight to) noexcept {
    s = std::max(s, to);
}

// The number of a planet's star when it has one.
std::optional<std::size_t> star_of_planet(const SaveFile& g, std::size_t planet) {
    if (planet >= g.planet_count || planet >= g.planets.size() || g.planets[planet].star >= g.star_count) {
        return std::nullopt;
    }
    return g.planets[planet].star;
}

// Which empires he has met, which are his allies, which have something to say to him.
void look_at_empires(Knows& k, const SaveFile& g, const ToldNow& told) {
    const auto& mine = g.players[k.me].raw;
    k.sees_all = mine[kPlayerGalacticLoreOffset] != 0 || mine[kPlayerAllSeeingOffset] != 0;
    const std::size_t count = std::min<std::size_t>(g.player_count, g.players.size());
    unsigned heard = 0, humans = 0, all = 0;
    for (std::size_t e = 0; e < count; ++e) {
        const unsigned bit = 1U << e;
        const auto& raw = g.players[e].raw;
        all |= bit;
        k.alive |= raw[kPlayerEliminatedOffset] == 0 ? bit : 0U;
        humans |= raw[kSeatControlOffset] == kHumanControl ? bit : 0U;
        if (e == k.me) {
            continue;
        }
        k.met |= sim::empire_u8(mine, kPlayerContactOffset, e) != 0 ? bit : 0U;
        k.allies |= sim::empire_u8(mine, kPlayerTreatyOffset, e) == kAlliance ? bit : 0U;
        heard |= sim::empire_u8(mine, kHeardOf, e) != 0 ? bit : 0U;
        k.talkers |= sim::empire_u8(raw, kMessage, k.me) != 0 || told.speaker == e ? bit : 0U;
    }
    const unsigned me = 1U << k.me;
    k.contact = k.met & k.alive;
    k.graph = me | k.contact | (k.sees_all ? k.alive : 0U);
    k.statistics = me | k.met | heard | (all & ~k.alive) | (k.sees_all ? all : 0U);
    k.identity = humans | k.talkers | (told.empires & all);
    for (std::size_t e = 0; e < count; ++e) {  // the report names whom a met empire is allied or at war with
        for (std::size_t o = 0; has(k.contact, e) && o < count; ++o) {
            const std::uint8_t treaty = sim::empire_u8(g.players[e].raw, kPlayerTreatyOffset, o);
            k.identity |= has(k.alive, o) && (treaty == kAlliance || treaty >= kFirstWar) ? 1U << o : 0U;
        }
        if (has(k.talkers, e)) {  // his message may name two others
            for (const std::size_t at : {std::size_t{0x787}, std::size_t{0x7F6}}) {
                const std::uint8_t other = sim::empire_u8(g.players[e].raw, at, k.me);
                k.identity |= other < count ? 1U << other : 0U;
            }
        }
    }
}

// The messages whose text names the star the empire speaks of (codes 0x86 and 0x93, the same in all languages). In the
// others that number can be old or mean a planet, so the name of a star he does not know would be told for nothing.
constexpr std::array<int, 8> kNamesStar{0x17, 0x20, 0x2B, 0x34, 0x3D, 0x50, 0x92, 0x97};  // not an empire

// The stars that are named in what an empire says to him.
void look_at_words(Knows& k, const SaveFile& g, const ToldNow& told) {
    constexpr std::size_t kStarOfIt = 0x67F;
    for (std::size_t e = 0; e < g.player_count && e < g.players.size(); ++e) {
        const auto& raw = g.players[e].raw;
        const auto names = [](int message) { return std::ranges::find(kNamesStar, message) != kNamesStar.end(); };
        const std::size_t star = sim::empire_u16(raw, kStarOfIt, k.me);
        if (e != k.me && (names(sim::empire_u8(raw, kMessage, k.me)) || (told.speaker == e && names(told.message))) &&
            star < g.star_count && star < k.named.size()) {
            k.named[star] = true;
        }
    }
}

// The stars he has explored, and the planets and colonies there; elsewhere the colonies his map shows.
void look_at_stars(Knows& k, const SaveFile& g) {
    k.stars.assign(g.stars.size(), Sight::nothing);
    k.named.assign(g.stars.size(), false);
    // As sim::sees_buildings: with a colony or a ship of his there, or with the trait (an officer is not enough).
    k.buildings.assign(g.stars.size(), g.players[k.me].raw[kPlayerAllSeeingOffset] != 0);
    k.planets.assign(g.planets.size(), Sight::nothing);
    k.colonies.assign(g.colonies.size(), Sight::nothing);
    const sim::EmpireLayout& layout = sim::layout_for_slots(g.players.size());
    std::vector<bool> home(g.stars.size(), false);
    for (const Colony& colony : g.colonies) {
        if (const auto star = colony.owner == k.me ? star_of_planet(g, colony.planet) : std::nullopt) {
            home[*star] = true;  // also a colony that he was given, where he has never been
        }
    }
    for (std::size_t s = 0; s < g.star_count && s < g.stars.size(); ++s) {
        // A find of his is reported with the star's name, also where the mark "explored" is missing.
        const auto special = static_cast<int>(static_cast<std::int8_t>(g.stars[s].raw[kStarSpecial]));
        k.named[s] = sim::EmpireLayout::is_find(special) && layout.finder(special) == static_cast<int>(k.me);
        if (!k.sees_all && !home[s] && !sim::empire_mask_has(g.stars[s].raw, kStarExploredOffset, k.me)) {
            continue;
        }
        k.stars[s] = Sight::explored;
        k.named[s] = true;
        for (const std::size_t gate : {kStarGateFirstOffset, kStarGateSecondOffset}) {
            k.identity |= static_cast<unsigned>(sim::empire_mask(g.stars[s].raw, gate));
        }
    }
    for (std::size_t p = 0; p < g.planets.size(); ++p) {
        if (const auto star = star_of_planet(g, p); star && k.stars[*star] == Sight::explored) {
            k.planets[p] = Sight::explored;
        }
    }
    for (std::size_t c = 0; c < g.colonies.size(); ++c) {
        const Colony& colony = g.colonies[c];
        const auto star = colony.used() ? star_of_planet(g, colony.planet) : std::nullopt;
        if (!star) {
            continue;
        }
        const bool explored = k.stars[*star] == Sight::explored;
        if (!explored && colony.owner != k.me && !has(k.met | k.allies, colony.owner)) {
            continue;
        }
        const Sight sight = explored || colony.owner == k.me ? Sight::explored : Sight::outline;
        k.colonies[c] = sight;
        lift(k.planets[colony.planet], sight);
        lift(k.stars[*star], Sight::outline);
        k.named[*star] = true;
        k.identity |= colony.owner < k.empires ? 1U << colony.owner : 0U;
        unsigned kinds = 0;
        for (std::size_t n = 0; n < colony.population && n < kPeoplePlaces; ++n) {
            const std::size_t kind = colony.raw[kColonyPeople + 4 * n] & kKindBits;
            kinds |= kind < k.empires ? 1U << kind : 0U;
        }
        if (explored) {
            k.settlers |= colony.owner < k.empires ? 1U << colony.owner : 0U;
            k.residents |= kinds;
        }
        if (colony.owner != k.me) {
            continue;
        }
        // Whose people live in his colonies: he knows what they can do, and the colony counts with it.
        k.statistics |= kinds;
        k.buildings[*star] = true;
    }
}

// The ships on his map, as the map finds them, with the orders of others hidden.
std::optional<SaveError> look_at_ships(Knows& k, const SaveFile& g, sim::ViewOptions view, std::string_view name) {
    const auto state = to_game_state(g, name);
    if (!state) {
        return state.error();
    }
    view.orders_of_others_hidden = true;
    const sim::GalaxyView map = sim::galaxy_view(*state, static_cast<sim::PlayerId>(k.me), view);
    std::vector<std::size_t> slots;  // the slot of each ship of the view
    k.ships.assign(g.ships.size(), {});
    for (std::size_t s = 0; s < g.ships.size(); ++s) {
        const Ship& ship = g.ships[s];
        k.ships[s].own = ship.owner == k.me;
        k.identity |= k.ships[s].own && ship.used() && ship.raw[kShipBuilderOffset] < k.empires
                          ? 1U << ship.raw[kShipBuilderOffset]
                          : 0U;
        if (ship.mode <= kLastOnMap) {
            slots.push_back(s);
        }
        if (k.ships[s].own && ship.mode == kInOrbit && ship.star_or_trip < k.buildings.size()) {
            k.buildings[ship.star_or_trip] = true;
        }
    }
    // A ship in a build list can still have another owner in its record, when the colony was conquered or given away.
    for (const Colony& colony : g.colonies) {
        constexpr int kFirstShip = -100;  // the code of ship 0
        for (std::size_t q = 0; colony.used() && colony.owner == k.me && q < kColonyNoticeSlot; ++q) {
            if (const int ship = kFirstShip - colony.queue[q]; ship >= 0 && ship < static_cast<int>(k.ships.size())) {
                k.ships[static_cast<std::size_t>(ship)].listed = true;
            }
        }
    }
    for (const sim::FleetSight& fleet : map.fleets) {
        for (const std::uint16_t member : fleet.members) {
            if (fleet.owner == k.me || member >= slots.size()) {
                continue;
            }
            const std::uint8_t builder = g.ships[slots[member]].raw[kShipBuilderOffset];
            for (const std::uint8_t e : {fleet.owner, builder}) {
                k.identity |= e < k.empires ? 1U << e : 0U;
            }
            ShipSight& sight = k.ships[slots[member]];
            sight.seen = true;
            sight.goal_hidden = fleet.goal_hidden;
            sight.orbits = fleet.star;
        }
    }
    return std::nullopt;
}

// A planet that a text tells him of: its name is that of the star and its place among the planets there, so he learns
// of those before it that they are there.
void look_at_planet(Knows& k, const SaveFile& g, std::size_t planet) {
    const auto star = star_of_planet(g, planet);
    if (!star) {
        return;
    }
    k.named[*star] = true;
    lift(k.stars[*star], Sight::outline);
    lift(k.planets[planet], Sight::outline);
    for (const std::uint16_t p : g.stars[*star].orbit) {
        if (p < g.planet_count && p < k.planets.size()) {
            lift(k.planets[p], Sight::outline);
        }
        if (p == planet) {
            break;
        }
    }
}

// The messages of the turn to him name empires, stars, planets, leaders and ships by their numbers.
std::optional<SaveError> look_at_messages(Knows& k, const SaveFile& g, std::string_view name) {
    const auto messages = queued_messages(g, static_cast<int>(k.me));
    if (messages.empty()) {
        return std::nullopt;
    }
    const auto state = to_turn_state(g, name);
    if (!state) {
        return state.error();
    }
    const auto mark = [](auto& list, int n, auto what) {
        if (n >= 0 && static_cast<std::size_t>(n) < list.size()) {
            what(static_cast<std::size_t>(n));
        }
    };
    for (const sim::MessageRecord& message : messages) {
        const sim::SummaryRecords named = sim::summary_records(*state, static_cast<int>(k.me), message);
        for (const int e : named.empires) {
            mark(g.players, e, [&k](std::size_t n) { k.identity |= 1U << n; });
        }
        for (const int s : named.stars) {
            mark(k.named, s, [&k](std::size_t n) { k.named[n] = true; });
        }
        for (const int p : named.planets) {
            mark(k.planets, p, [&](std::size_t n) { look_at_planet(k, g, n); });
        }
        for (const int l : named.leaders) {
            mark(k.leader_names, l, [&k](std::size_t n) { k.leader_names[n] = true; });
        }
        for (const auto& [ships, what] :
             {std::pair{&named.ships, &ShipSight::named}, std::pair{&named.ship_classes, &ShipSight::class_told},
              std::pair{&named.ship_prices, &ShipSight::price_told},
              std::pair{&named.ship_owners, &ShipSight::owner_told}}) {
            for (const int s : *ships) {
                mark(k.ships, s, [&k, w = what](std::size_t n) { k.ships[n].*w = true; });
            }
        }
        k.told.push_back(named.told);
    }
    return std::nullopt;
}

constexpr std::uint8_t kToldToSpy = 1;  // byte 0 of a report; 2 = told to the victim

// The reports of the spies told to him name an empire and, for a building, its planet.
bool told_to(const SaveFile& g, std::size_t report, std::size_t me) {
    const auto byte = [&](std::size_t b) { return detail::list_byte(g, detail::kSpyReportList, report, b); };
    return static_cast<std::size_t>(byte(1) | (byte(2) << 8)) == me;
}
std::size_t spy_reports(const SaveFile& g) {
    const std::size_t at = kSpyReportCountOffset - kTailOffset;
    const std::size_t slots =
        detail::kSpyReportList.kept + (g.wide_tail.empty() ? std::size_t{0} : detail::kMoreSpyReports);
    return std::min<std::size_t>(u16_at(g.tail, at), slots);
}
void look_at_spy_reports(Knows& k, const SaveFile& g) {
    for (std::size_t r = 0; r < spy_reports(g); ++r) {
        if (!told_to(g, r, k.me)) {
            continue;
        }
        const auto byte = [&](std::size_t b) { return detail::list_byte(g, detail::kSpyReportList, r, b); };
        // Told to the spy's empire: whom it blames, and the victim. To the victim: whom the report names.
        for (std::size_t at = 4; at <= (byte(0) == kToldToSpy ? std::size_t{5} : std::size_t{4}); ++at) {
            k.identity |= byte(at) < k.empires ? 1U << byte(at) : 0U;
        }
        if (byte(3) != 0) {
            const std::size_t high = g.planets.size() > kPlanetSlots ? byte(sim::kSpyPlanetHigh) : std::size_t{0};
            const std::size_t planet = byte(6) | (high << 8U);
            look_at_planet(k, g, planet);
        }
    }
}

// The leader waits at a star whose find is his report.
bool found_by(const Knows& k, const SaveFile& g, ConstBytes leader) {
    constexpr int kFoundLeader = 3;  // the kind of find
    const std::uint16_t star = u16_at(leader, kLeaderPost);
    if (leader[kLeaderStatus] != kLeaderMarooned || star >= g.star_count) {
        return false;
    }
    const auto special = static_cast<int>(static_cast<std::int8_t>(g.stars[star].raw[kStarSpecial]));
    const sim::EmpireLayout& layout = sim::layout_for_slots(g.players.size());
    return sim::EmpireLayout::is_find(special) && layout.find_kind(special) == kFoundLeader &&
           layout.finder(special) == static_cast<int>(k.me);
}

// The leaders in his service, those who offer themselves to him, and whoever his ships and stars name as theirs.
void look_at_leaders(Knows& k, const SaveFile& g) {
    constexpr std::size_t kKind = 0x23, kColonyLeader = 1, kAtWork = 1, kOfficer = 0x74;
    const auto theirs = [&k](std::size_t leader) {
        if (leader < k.leaders.size()) {
            k.leaders[leader] = true;
        }
    };
    for (const Ship& ship : g.ships) {
        if (ship.used() && ship.owner == k.me) {
            theirs(u16_at(ship.raw, kOfficer));
        }
    }
    for (std::size_t s = 0; s < g.star_count && s < g.stars.size(); ++s) {
        theirs(sim::empire_u8(g.stars[s].raw, kStarOfficerOffset, k.me));
    }
    for (std::size_t l = 0; l < k.leaders.size() && (l + 1) * copy_rules::kLeaderBytes <= g.star_gap.size(); ++l) {
        const ConstBytes leader =
            ConstBytes{g.star_gap}.subspan(l * copy_rules::kLeaderBytes, copy_rules::kLeaderBytes);
        // The window of an offer opens by the number in his record, whatever became of the leader.
        const bool offered = g.players[k.me].raw[kOfferedLeader] == l;
        if (found_by(k, g, leader) ||
            (leader[kLeaderEmployer] == k.me && (leader[kLeaderStatus] <= kLeaderOffers || offered))) {
            k.leaders[l] = true;
        }
        if (leader[kLeaderEmployer] == k.me && leader[kLeaderStatus] == kLeaderDead) {
            k.leader_names[l] = true;  // he served him to the end, and a box tells of his death (#2503)
        }
        if (leader[kLeaderEmployer] != k.me || leader[kLeaderStatus] != kAtWork) {
            continue;
        }
        // The screen of the leaders names the post.
        const std::uint16_t post = u16_at(leader, kLeaderPost);
        if (leader[kKind] == kColonyLeader && post < g.star_count) {
            k.named[post] = true;
        } else if (leader[kKind] == 0 && post < k.ships.size()) {
            k.ships[post].named = true;
        }
    }
}

// ---- one record through its list ----

// Where entry `e` of a field by empire lies in a record of this size.
std::size_t entry_at(const Field& f, std::size_t record, std::size_t e) {
    if (f.entry == copy_rules::kMask) {
        return e < kPlayerSlots ? f.at
                                : static_cast<std::size_t>(sim::wide::mask_offset(static_cast<int>(record), f.at));
    }
    return e < kPlayerSlots ? f.at + e * f.entry
                            : static_cast<std::size_t>(sim::wide::entry_offset(static_cast<int>(record), f.at, f.entry,
                                                                               static_cast<int>(e)));
}

// Copies one entry, or sets one bit, of a field by empire.
void copy_entry(const Field& f, ConstBytes in, MutBytes out, std::size_t e) {
    const std::size_t at = entry_at(f, in.size(), e);
    if (f.entry == copy_rules::kMask) {
        const auto bit = static_cast<std::uint8_t>(1U << (e % kPlayerSlots));
        out[at] = static_cast<std::uint8_t>((out[at] & ~bit) | (in[at] & bit));
        return;
    }
    std::copy_n(in.begin() + static_cast<std::ptrdiff_t>(at), f.entry, out.begin() + static_cast<std::ptrdiff_t>(at));
}

// Every field of a record for which `knows(who)` holds is copied, the others get their blank value. `me`: of a field by
// empire only his entry (a star's record belongs to nobody); none = all entries. Fields that are `special` stay blank.
template <class Test>
void copy_record(std::span<const Field> fields, ConstBytes in, MutBytes out, Test knows,
                 std::optional<std::size_t> me = std::nullopt) {
    const std::size_t empires = in.size() == static_cast<std::size_t>(sim::wide::kStar) ||
                                        in.size() == static_cast<std::size_t>(sim::wide::kPlayer)
                                    ? kWidePlayerSlots
                                    : kPlayerSlots;
    for (const Field& f : fields) {
        const bool open = f.who == Who::everybody || (f.who != Who::never && f.who != Who::special && knows(f.who));
        const auto part = out.subspan(f.at, f.size);
        if (f.entry == copy_rules::kPlain) {
            if (open) {
                std::copy_n(in.begin() + f.at, f.size, part.begin());
            } else {
                std::ranges::fill(part, f.blank);
            }
            continue;
        }
        for (std::size_t e = 0; e < empires; ++e) {
            const std::size_t at = entry_at(f, in.size(), e);
            const std::size_t bytes = f.entry == copy_rules::kMask ? 1 : f.entry;
            std::fill_n(out.begin() + static_cast<std::ptrdiff_t>(at), bytes, f.blank);
        }
        for (std::size_t e = 0; open && e < empires; ++e) {
            if (!me || *me == e) {
                copy_entry(f, in, out, e);
            }
        }
    }
}

// The rule of a field by its place, for the fields that are `special`.
const Field& field_at(std::span<const Field> fields, std::size_t at) {
    const auto it = std::ranges::find_if(fields, [at](const Field& f) { return f.at == at; });
    return it != fields.end() ? *it : fields.front();
}

// ---- the records, `special` fields included ----

void copy_colony(const Knows& k, const SaveFile& g, std::size_t c, ConstBytes in, MutBytes out) {
    const Colony& colony = g.colonies[c];
    const bool own = colony.used() && colony.owner == k.me;
    if (own) {
        std::ranges::copy(in, out.begin());  // also its part for 13 empires
        return;
    }
    const Sight sight = k.colonies[c];
    copy_record(copy_rules::kColony, in, out, [&](Who who) {
        return (who == Who::outline && sight != Sight::nothing) || (who == Who::explored && sight == Sight::explored);
    });
    if (!colony.used() && in[kColonyReserved] == k.me) {
        out[kColonyReserved] = in[kColonyReserved];
    }
    // The list of planets counts how many people have room there, by the kinds that live there.
    for (std::size_t n = 0; sight == Sight::explored && n < std::min<std::size_t>(colony.population, kPeoplePlaces);
         ++n) {
        out[kColonyPeople + 4 * n] = in[kColonyPeople + 4 * n] & kKindBits;
    }
    if (sight == Sight::explored) {
        out[kColonyBuildingFlagsOffset + kLargerHomes] = in[kColonyBuildingFlagsOffset + kLargerHomes];
    }
    const auto star = colony.used() ? star_of_planet(g, colony.planet) : std::nullopt;
    for (const std::uint8_t id : sim::kSpecialBuildingOrder) {
        if (sight == Sight::explored && star && k.buildings[*star]) {
            out[kColonyBuildingFlagsOffset + id] = in[kColonyBuildingFlagsOffset + id];
        }
    }
}

void copy_planet(const Knows& k, const SaveFile& g, std::size_t p, ConstBytes in, MutBytes out) {
    const std::uint16_t colony = g.planets[p].colony;
    const bool settled = colony < k.colonies.size() && k.colonies[colony] != Sight::nothing;
    const bool own = settled && g.colonies[colony].owner == k.me;
    const Sight sight = k.planets[p];
    copy_record(copy_rules::kPlanet, in, out, [&](Who who) {
        return (who == Who::owner && own) || (who == Who::outline && sight != Sight::nothing) ||
               (who == Who::explored && sight == Sight::explored);
    });
    if (settled) {
        put16(out, 0, colony);
    }
}

// What a special of a star tells him: a find of another empire is that one's own report. Only the artifacts are told to
// everybody who arrives in the same turn (found_special in sim/src/turn_windows.cpp), and nobody hears who found them.
std::uint8_t special_for(const sim::EmpireLayout& layout, std::uint8_t special, std::size_t me, bool arrives) {
    constexpr int kToldToAll = 4;
    constexpr std::uint8_t kArtifacts = 10;
    const auto value = static_cast<int>(static_cast<std::int8_t>(special));
    if (!sim::EmpireLayout::is_find(value) || layout.finder(value) == static_cast<int>(me)) {
        return special;
    }
    return arrives && layout.find_kind(value) >= kToldToAll ? kArtifacts : std::uint8_t{0};
}

void copy_star(const Knows& k, const SaveFile& g, std::size_t s, ConstBytes in, MutBytes out) {
    const Star& star = g.stars[s];
    const bool explored = k.stars[s] == Sight::explored;
    copy_record(
        copy_rules::kStar, in, out, [&](Who who) { return who == Who::owner || (who == Who::explored && explored); },
        k.me);
    if (s >= g.star_count) {
        return;
    }
    if (k.named[s]) {
        std::copy_n(in.begin(), 15, out.begin());
    }
    const std::uint8_t special = special_for(sim::layout_for_slots(g.players.size()), in[kStarSpecial], k.me,
                                             sim::empire_mask_has(in, kStarArrived, k.me));
    if (explored || sim::EmpireLayout::is_find(special)) {
        out[kStarSpecial] = special;
    }
    // A wormhole is known to who has been at one end. Allies share theirs, because their range counts for his ships.
    const auto been = [&](std::size_t at) {
        const auto mask = static_cast<unsigned>(sim::empire_mask(g.stars[at].raw, kStarExploredOffset));
        return k.stars[at] == Sight::explored || (mask & ((1U << k.me) | k.allies)) != 0;
    };
    if (const std::uint8_t end = in[kStarWormhole]; been(s) || (end < g.star_count && been(end))) {
        out[kStarWormhole] = end;
    }
    const Field& visited = field_at(copy_rules::kStar, kStarExploredOffset);
    const Field& colonies = field_at(copy_rules::kStar, kStarColonies);
    for (std::size_t e = 0; e < k.empires; ++e) {
        if (e == k.me || has(k.allies, e)) {
            copy_entry(visited, in, out, e);
        }
        for (const std::size_t gate : {kStarGateFirstOffset, kStarGateSecondOffset}) {
            if (explored || e == k.me) {
                copy_entry(field_at(copy_rules::kStar, gate), in, out, e);
            }
        }
        const bool lives = std::ranges::any_of(star.orbit, [&](std::uint16_t p) {
            const std::uint16_t c = p < g.planets.size() ? g.planets[p].colony : kNone16;
            return c < k.colonies.size() && k.colonies[c] != Sight::nothing && g.colonies[c].owner == e;
        });
        if (lives || e == k.me || has(k.allies, e)) {  // his range goes out from these stars
            copy_entry(colonies, in, out, e);
        }
    }
    if (in[kStarController] == k.me) {
        out[kStarController] = in[kStarController];
    }
    for (std::size_t o = 0; o < star.orbit.size(); ++o) {
        const std::uint16_t p = star.orbit[o];
        if (p < k.planets.size() && k.planets[p] != Sight::nothing) {
            put16(out, kStarOrbits + 2 * o, p);
        }
    }
}

void copy_leader(const Knows& k, std::size_t leader, ConstBytes in, MutBytes out) {
    copy_record(copy_rules::kLeader, in, out, [&](Who who) { return who == Who::owner && k.leaders[leader]; });
    if (k.leader_names[leader]) {
        std::copy_n(in.begin(), 15, out.begin());
    }
}

// What the tribute of empire `p` tells about its income: the smallest one that gives the same sum.
std::uint16_t income_behind_tribute(ConstBytes payer, std::size_t me) {
    const int share = static_cast<std::int16_t>(sim::empire_u16(payer, kPlayerTributeOffset, me));
    const auto got = static_cast<std::int64_t>(u16_at(payer, kTributeGot) |
                                               (static_cast<std::uint32_t>(u16_at(payer, kTributeGot + 2)) << 16U));
    const std::int64_t left = static_cast<std::int16_t>(u16_at(payer, kIncome)) - got;
    if (share <= 0 || left <= 0) {
        return 0;
    }
    constexpr std::int64_t kShares = 20;  // Economy::tribute
    const std::int64_t paid = left * share / kShares;
    return static_cast<std::uint16_t>((paid * kShares + share - 1) / share);
}

void copy_empire(const Knows& k, const SaveFile& g, std::size_t e, ConstBytes in, MutBytes out) {
    const bool own = e == k.me;
    const std::span<const Field> rules = copy_rules::kPlayer;
    copy_record(rules, in, out, [&](Who who) {
        return (who == Who::owner && own) || (who == Who::identity && has(k.identity | k.statistics, e)) ||
               (who == Who::statistics && has(k.statistics, e)) || (who == Who::graph && has(k.graph, e)) ||
               (who == Who::contact && (own || has(k.contact, e)));
    });
    if (e >= g.player_count) {
        return;
    }
    const bool met = has(k.contact, e);
    // A human is a human to all; what a computer player aims at stands in the report.
    if (own || met || in[kSeatControlOffset] == kHumanControl) {
        out[kSeatControlOffset] = in[kSeatControlOffset];
    }
    put16(out, kIncome, own ? u16_at(in, kIncome) : income_behind_tribute(in, k.me));
    for (std::size_t t = 0; t < kTechCount; ++t) {
        const std::uint8_t state = in[kTechs + t];
        out[kTechs + t] = own || (met && state == kTechKnown) ? state : std::uint8_t{0};
    }
    if (has(k.settlers, e)) {
        out[kTechs + kRoomTech] =
            own || in[kTechs + kRoomTech] == kTechKnown ? in[kTechs + kRoomTech] : std::uint8_t{0};
    }
    for (const std::size_t trait : kRoomTraits) {
        out[trait] = has(k.residents, e) ? in[trait] : out[trait];
    }
    // Between him and another empire both sides stand in his screens.
    for (const std::size_t at :
         {kPlayerTreatyOffset, kPlayerTradeFlagOffset, kPlayerResearchFlagOffset, kPlayerTributeOffset}) {
        for (std::size_t o = 0; o < k.empires; ++o) {
            if (own || o == k.me) {
                copy_entry(field_at(rules, at), in, out, o);
            }
        }
    }
    for (std::size_t o = 0; o < k.empires; ++o) {
        if (own || (met && (o == k.me || has(k.contact, o)))) {
            copy_entry(field_at(rules, kPlayerContactOffset), in, out, o);
        }
        const std::uint8_t treaty = sim::empire_u8(in, kPlayerTreatyOffset, o);
        if (met && has(k.alive, o) && (treaty == kAlliance || treaty >= kFirstWar)) {
            copy_entry(field_at(rules, kPlayerTreatyOffset), in, out, o);
        }
        if (own) {  // whether that empire still talks to him, not how it feels
            int worst = 0;
            for (std::size_t part = 0; part < 4; ++part) {
                const std::uint16_t feeling = sim::empire_u16(in, kFeelings + part * kFeelingStep, o);
                worst = std::min<int>(worst, static_cast<std::int16_t>(feeling));
            }
            constexpr int kNoMoreTalks = -99;
            if (worst < kNoMoreTalks) {
                put16(out, entry_at(field_at(rules, kFeelings), in.size(), o),
                      static_cast<std::uint16_t>(kNoMoreTalks - 1));
            }
        }
    }
    if (own) {
        for (std::size_t o = 0; o < k.empires; ++o) {
            copy_entry(field_at(rules, kPlayerSpiesOffset), in, out, o);
        }
    } else if (met) {  // how many spies of theirs are at him, not what they do, nor who was sent in this turn
        constexpr std::uint8_t kCount = 0x3F;
        const auto spies = static_cast<std::uint8_t>(sim::empire_u8(in, kPlayerSpiesOffset, k.me) & kCount);
        out[entry_at(field_at(rules, kPlayerSpiesOffset), in.size(), k.me)] =
            spies_before_orders(k.journal, full_stardate(g), e, k.me, spies);
    }
    if (own || in[kPlayerCouncilVoteOffset] == k.me) {
        out[kPlayerCouncilVoteOffset] = in[kPlayerCouncilVoteOffset];
    }
    // A message to him with what its text names.
    for (const std::size_t at :
         {kMessage, std::size_t{0x66F}, std::size_t{0x67F}, std::size_t{0x6DF}, std::size_t{0x75F}, std::size_t{0x767},
          std::size_t{0x777}, std::size_t{0x787}, kWanted, std::size_t{0x7B7}, std::size_t{0x7F6}}) {
        // Who only speaks before an attack wants nothing: that technology is no part of the words.
        const bool wants = at != kWanted || sim::empire_u8(in, kMessage, k.me) != 0;
        if (has(k.talkers, e) && wants) {
            copy_entry(field_at(rules, at), in, out, k.me);
        }
    }
}

void copy_ship(const Knows& k, const SaveFile& g, std::size_t s, ConstBytes in, MutBytes out) {
    const Ship& ship = g.ships[s];
    const ShipSight& sight = k.ships[s];
    const bool own = (sight.own && ship.used()) || sight.listed;
    const bool monster = sight.seen && sim::layout_for_slots(g.players.size()).special(ship.owner);
    copy_record(copy_rules::kShip, in, out,
                [&](Who who) { return own || (who == Who::sight && sight.seen) || (who == Who::monster && monster); });
    if (own || sight.own || sight.owner_told) {
        out[kShipOwner] = in[kShipOwner];  // also of a free slot that the turn has kept for him
    }
    if (own || monster) {  // all of the design; the last byte is a computer player's task
        std::copy(in.begin(), in.begin() + static_cast<std::ptrdiff_t>(kShipOwner), out.begin());
    }
    if (own) {
        for (const std::size_t at : {kShipMode, kShipGoal, kShipGoal + 1, kShipTurnsLeft}) {
            out[at] = in[at];
        }
        return;
    }
    if (sight.named) {
        std::copy_n(in.begin(), kShipHullOffset, out.begin());
    }
    if (sight.class_told) {
        out[kShipHullOffset] = in[kShipHullOffset];
    }
    if (sight.price_told) {
        put16(out, kShipPrice, u16_at(in, kShipPrice));
    }
    if (!sight.seen) {
        return;
    }
    out[kShipOwner] = in[kShipOwner];
    const bool damaged = u16_at(in, kShipDamage) != 0 || u16_at(in, kShipDamage + 2) != 0;
    if (!monster && damaged) {
        out[kShipArmour] = in[kShipArmour];
        for (const std::size_t device : kHullDevices) {
            const std::size_t at = kShipSpecialsOffset + device / 8;
            out[at] = static_cast<std::uint8_t>(out[at] | (in[at] & (1U << (device % 8))));
        }
    }
    if (!monster && (in[kShipWeapons + 1] & 0x80U) == 0 && in[kShipWeapons + 2] != 0) {
        out[kShipWeapons + 2] = 1;  // it is armed
    }
    // Where it stands or flies to, as far as the map tells.
    if (sight.goal_hidden) {
        out[kShipMode] = kInTransit;
        put16(out, kShipGoal, kHiddenGoal);
    } else if (ship.mode != kInTransit && ship.star_or_trip >= kOrdered) {
        const bool in_orbit = sight.orbits < g.star_count;
        out[kShipMode] = in_orbit ? kInOrbit : kInTransit;
        put16(out, kShipGoal, in_orbit ? sight.orbits : kHiddenGoal);
    } else {
        out[kShipMode] = in[kShipMode];
        put16(out, kShipGoal, ship.star_or_trip);
        out[kShipTurnsLeft] = ship.mode == kInTransit ? in[kShipTurnsLeft] : std::uint8_t{0};
    }
}

// ---- what stands behind the ships ----

// The events: that the flux runs, and which others run at what is his and at its stars. Nothing else of them: the
// strength and the turns that are left come with the news when they are told, whom the next loss of a ship meets is
// drawn a turn before, and a kind that is over keeps how long it rests.
void copy_events(const Knows& k, const SaveFile& g, SaveFile& out) {
    constexpr std::size_t kEvents = 36, kBytes = 9, kFlux = 9, kState = 1, kTarget = 3;
    // What the target of a kind is: docs/re/events.md, as in person_numbers.cpp.
    constexpr std::array<std::size_t, 4> kAtColony{2, 7, 16, 17}, kAtPlanet{1, 10, 11, 12};
    constexpr std::array<std::size_t, 3> kAtStar{14, 24, 25};
    constexpr std::array<std::size_t, 2> kAtShip{8, 27};
    constexpr std::array<std::uint8_t, kBytes> kEmpty{0xFF, 0, 0, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
    const auto mine = [&](std::size_t c) { return c < g.colonies.size() && g.colonies[c].owner == k.me; };
    for (std::size_t e = 0; e < kEvents; ++e) {
        const std::size_t at = kEventOffset - kTailOffset + e * kBytes;
        if (at + kBytes > g.tail.size()) {
            return;
        }
        const ConstBytes in = ConstBytes{g.tail}.subspan(at, kBytes);
        const MutBytes to = MutBytes{out.tail}.subspan(at, kBytes);
        std::ranges::copy(kEmpty, to.begin());
        if (const auto state = in[kState]; state != 2 && state != 4 && state != 6) {
            continue;  // it does not run
        }
        if (e == kFlux) {
            to[kState] = in[kState];
            continue;
        }
        const std::size_t target = u16_at(in, kTarget);
        const bool at_colony = std::ranges::find(kAtColony, e) != kAtColony.end() && mine(target);
        const bool at_star = std::ranges::find(kAtStar, e) != kAtStar.end() && target < g.star_count &&
                             std::ranges::any_of(
                                 g.stars[target].orbit,
                                 [&](std::uint16_t p) { return p < g.planets.size() && mine(g.planets[p].colony); });
        // Whose it is now counts, not whom the event began with: that one may have lost it, and a copy does not say.
        const bool at_planet = std::ranges::find(kAtPlanet, e) != kAtPlanet.end() && target < g.planets.size() &&
                               mine(g.planets[target].colony);
        const bool at_ship = std::ranges::find(kAtShip, e) != kAtShip.end() && target < g.ships.size() &&
                             g.ships[target].used() && g.ships[target].owner == k.me;
        if (at_colony || at_star || at_planet || at_ship) {
            to[kState] = in[kState];
            std::ranges::copy(in.subspan(kTarget, 2), to.begin() + kTarget);
        }
    }
}

// The reports of the spies keep their numbers, because the order "read" names them; the list ends with his last one.
void copy_spy_reports(const Knows& k, const SaveFile& g, SaveFile& out) {
    std::size_t last = 0;
    const std::size_t count = spy_reports(g);
    for (std::size_t r = 0; r < count; ++r) {
        last = told_to(g, r, k.me) ? r + 1 : last;
    }
    for (std::size_t r = 0; r < last; ++r) {
        const bool his = told_to(g, r, k.me);
        for (std::size_t b = 0; b < sim::kSpyReportBytes; ++b) {
            // A report of somebody else looks like one that was read.
            const std::uint8_t blank = b == 1 || b == 2 ? kNone8 : std::uint8_t{0};
            // Behind the values lie rests of the turn; the high part of a planet's number exists in large galaxies
            // only.
            const bool value =
                b < sim::kSpyPlanetHigh || (b == sim::kSpyPlanetHigh && g.planets.size() > kPlanetSlots &&
                                            detail::list_byte(g, detail::kSpyReportList, r, 3) != 0);
            detail::put_list_byte(out, detail::kSpyReportList, r, b,
                                  !his    ? blank
                                  : value ? detail::list_byte(g, detail::kSpyReportList, r, b)
                                          : std::uint8_t{0});
        }
    }
    put16(out.tail, kSpyReportCountOffset - kTailOffset, static_cast<std::uint16_t>(last));
}

// His share of the messages of the turn, at its place, each with what its sentence says and nothing more.
void copy_messages(const Knows& k, const SaveFile& g, SaveFile& out) {
    const std::size_t first = detail::tail_entry(g, kMessageFirstOffset, k.me);
    for (const std::size_t at : {kMessageFirstOffset, kMessageCapacityOffset, kMessageCountOffset}) {
        detail::put_tail_entry(out, at, k.me, detail::tail_entry(g, at, k.me));
    }
    const std::size_t slots = kMessageSlots + (g.wide_tail.empty() ? std::size_t{0} : detail::kMoreMessages);
    for (std::size_t m = 0; m < k.told.size() && first + m < slots; ++m) {
        for (std::size_t b = 0; b < sim::kMessageRecordBytes; ++b) {
            detail::put_list_byte(out, detail::kMessageList, first + m, b, k.told[m][b]);
        }
    }
}

// The questions about settling that are answered: one bit per star, for all empires together. He gets those of the
// stars where he has a ship or a colony.
void copy_answered_stars(const Knows& k, const SaveFile& g, SaveFile& out) {
    std::vector<bool> his(g.stars.size(), false);
    for (std::size_t s = 0; s < g.ships.size(); ++s) {
        if (k.ships[s].own && g.ships[s].mode == kInOrbit && g.ships[s].star_or_trip < his.size()) {
            his[g.ships[s].star_or_trip] = true;
        }
    }
    for (std::size_t s = 0; s < his.size(); ++s) {
        his[s] = his[s] || sim::empire_mask_has(g.stars[s].raw, kStarColonies, k.me);
    }
    for (std::size_t b = 0; b < detail::colonise_done_bytes(g); ++b) {
        const std::size_t at = detail::colonise_done_place(b) - kTailOffset;
        unsigned bits = 0;
        for (std::size_t n = 0; n < 8; ++n) {
            bits |= 8 * b + n < his.size() && his[8 * b + n] ? 1U << n : 0U;
        }
        detail::put_at(out.tail, at, static_cast<std::uint8_t>(detail::byte_at(g.tail, at) & bits));
    }
}

void copy_tail(const Knows& k, const SaveFile& g, SaveFile& out) {
    for (const Field& f : copy_rules::kTail) {
        if (f.who == Who::everybody && std::size_t{f.at} + f.size <= g.tail.size()) {
            std::copy_n(g.tail.begin() + f.at, f.size, out.tail.begin() + f.at);
        }
    }
    set_current_player(out, static_cast<std::uint16_t>(k.me));
    show_whole_galaxy(out);
    copy_events(k, g, out);
    copy_spy_reports(k, g, out);
    copy_messages(k, g, out);
    copy_answered_stars(k, g, out);
    detail::put_tail_entry(out, kInterestingOffset, k.me, detail::tail_entry(g, kInterestingOffset, k.me));
    for (const std::size_t at : {kReportsDoneOffset, kMessagesShownOffset, kNewsShownOffset}) {
        detail::put_tail_mask(out, at, detail::tail_mask(g, at) & (1U << k.me));
    }
}

// ---- the counts ----

// One more than the last place for which `known` holds.
template <class Known>
std::uint16_t end_of(std::size_t count, Known known) {
    while (count > 0 && !known(count - 1)) {
        --count;
    }
    return static_cast<std::uint16_t>(count);
}

// The planets end behind the last one he knows of or sends somebody to.
std::uint16_t planets_of(const Knows& k, const SaveFile& g) {
    std::size_t end = end_of(std::min<std::size_t>(g.planet_count, k.planets.size()),
                             [&](std::size_t p) { return k.planets[p] != Sight::nothing; });
    for (std::size_t s = 0; s < g.ships.size(); ++s) {
        const auto& raw = g.ships[s].raw;
        if (k.ships[s].own && g.ships[s].used() && u16_at(raw, kShipSettles) == 1) {
            if (const std::uint16_t planet = u16_at(raw, kShipSettlesAt); planet < g.planet_count) {
                end = std::max<std::size_t>(end, planet + std::size_t{1});
            }
        }
    }
    return static_cast<std::uint16_t>(end);
}

SaveError refused(SaveErrorCode code, std::string_view name, std::string detail) {
    OPENMOO2_LOG_DEBUG("save", "{}: no copy for a person: {}", log::untrusted(name), detail);
    return {.code = code, .file = std::string{name}, .message = std::format("{}: {}", name, detail)};
}

}  // namespace

std::uint32_t luck_for_show(std::uint32_t stardate_x10, sim::PlayerId person) noexcept {
    std::uint32_t h = 2166136261U;  // FNV-1a over the two numbers
    for (const std::uint32_t part : {stardate_x10, static_cast<std::uint32_t>(person)}) {
        for (unsigned shift = 0; shift < 32; shift += 8) {
            h = (h ^ ((part >> shift) & 0xFFU)) * 16777619U;
        }
    }
    return h;
}

Expected<SaveFile, SaveError> copy_for(const SaveFile& game, sim::PlayerId person, const sim::ViewOptions& view,
                                       std::span<const std::string> journal, std::string_view name,
                                       const ToldNow& told) {
    // Every part of a game by name: a new one does not compile here before it has a rule. The records and counts are
    // copied below; what a campaign notes is its author's, but for the treaties it keeps as they are.
    [[maybe_unused]] const auto& [header, colonies, planet_count, planets, star_count, stars, star_gap, player_count,
                                  players, ship_count, ships, tail, wide_tail, campaign_marks, before_orders] = game;
    if (person >= player_count || person >= players.size()) {
        return Unexpected{refused(SaveErrorCode::count_out_of_range, name,
                                  std::format("empire {} is not one of the {} of the game", person, player_count))};
    }
    // What another person's orders have changed in this turn he gets as it was before, and no word about it (#1617).
    if (view.orders_of_others_hidden && before_orders != BeforeOrders{}) {
        const SaveFile before = as_seen_by(game, person);
        return copy_for(before, person, view, journal, name, told);
    }
    Knows k;
    k.me = person;
    k.journal = journal;
    k.empires = static_cast<std::size_t>(sim::layout_for_slots(players.size()).slots);
    look_at_empires(k, game, told);
    look_at_stars(k, game);
    look_at_words(k, game, told);
    if (auto error = look_at_ships(k, game, view, name)) {
        return Unexpected{std::move(*error)};
    }
    look_at_spy_reports(k, game);
    look_at_leaders(k, game);
    if (auto error = look_at_messages(k, game, name)) {
        return Unexpected{std::move(*error)};
    }

    const auto image = serialize_save(game, name);
    if (!image) {
        return Unexpected{image.error()};
    }
    // The records, each from its place in the image of the game to the same place in an empty one.
    const SaveLayout l = SaveLayout::of(game);
    Bytes blank(image->size(), 0);
    const auto each = [&](std::size_t offset, std::size_t size, std::size_t count, auto copy) {
        for (std::size_t i = 0; i < count; ++i) {
            copy(i, ConstBytes{*image}.subspan(offset + i * size, size),
                 MutBytes{blank}.subspan(offset + i * size, size));
        }
    };
    each(0, kHeaderSize, 1, [&](std::size_t, ConstBytes in, MutBytes out) {
        copy_record(copy_rules::kHeader, in, out, [](Who) { return false; });
    });
    each(kColonyOffset, l.colony_size(), colonies.size(),
         [&](std::size_t c, ConstBytes in, MutBytes out) { copy_colony(k, game, c, in, out); });
    each(l.at(kPlanetOffset), kPlanetSize, planets.size(),
         [&](std::size_t p, ConstBytes in, MutBytes out) { copy_planet(k, game, p, in, out); });
    each(l.star_offset(), l.star_size(), stars.size(),
         [&](std::size_t s, ConstBytes in, MutBytes out) { copy_star(k, game, s, in, out); });
    each(l.star_gap_offset(), copy_rules::kLeaderBytes, copy_rules::kLeaderSlots,
         [&](std::size_t n, ConstBytes in, MutBytes out) { copy_leader(k, n, in, out); });
    each(l.at(kPlayerOffset), l.player_size(), players.size(),
         [&](std::size_t e, ConstBytes in, MutBytes out) { copy_empire(k, game, e, in, out); });
    each(l.at(kShipOffset), kShipSize, ships.size(),
         [&](std::size_t s, ConstBytes in, MutBytes out) { copy_ship(k, game, s, in, out); });
    put16(blank, l.star_count_offset(), star_count);
    put16(blank, l.at(kPlayerCountOffset), player_count);
    put16(blank, l.at(kPlanetCountOffset), planets_of(k, game));
    put16(blank, l.at(kShipCountOffset), end_of(std::min<std::size_t>(ship_count, ships.size()), [&](std::size_t s) {
              return k.ships[s].own || k.ships[s].listed || k.ships[s].named || k.ships[s].class_told ||
                     k.ships[s].price_told || k.ships[s].owner_told || k.ships[s].seen;
          }));

    auto copy = parse_save(blank, name, l);
    if (!copy) {
        return copy;
    }
    copy->header.colony_slot_high_water =
        end_of(std::min<std::size_t>(header.colony_slot_high_water, colonies.size()), [&](std::size_t c) {
            return k.colonies[c] != Sight::nothing ||
                   (!game.colonies[c].used() && game.colonies[c].raw[kColonyReserved] == k.me);
        });
    copy->header.rng_seed = luck_for_show(full_stardate(game), person);
    copy_tail(k, game, *copy);
    // The owners on the map, as they are made when he sits down.
    for (std::size_t s = 0; s < star_count && s < stars.size(); ++s) {
        const int owner = star_mark(*copy, copy->stars[s], person, k.sees_all);
        copy->stars[s].unk20 = copy->stars[s].raw[kStarOwnerMark] =
            owner < 0 ? kNone8 : static_cast<std::uint8_t>(owner);
    }
    // A treaty that a campaign keeps as it is cannot be changed by him.
    for (std::size_t m = 0; m < campaign_marks.players.size(); ++m) {
        constexpr std::size_t kRow = sim::kLockRow, kResearch = sim::kResearchMarks, kNotes = sim::kResearchMarkRow;
        const bool his = m < kResearch ? m / kRow == k.me || m % kRow == k.me : (m - kResearch) / kNotes == k.me;
        if (campaign_marks.players[m] != 0 && his) {
            copy->campaign_marks.players.resize(m + 1, 0U);
            copy->campaign_marks.players[m] = campaign_marks.players[m];
        }
    }
    OPENMOO2_LOG_DEBUG("save", "{}: copy for empire {}: {} of {} ships, {} of {} colony slots, {} of {} planets",
                       log::untrusted(name), person, copy->ship_count, ship_count, copy->header.colony_slot_high_water,
                       header.colony_slot_high_water, copy->planet_count, planet_count);
    return copy;
}

namespace {

// The lines of one empire: groups that begin with `@<empire>`. Lines before the first one belong to the only human.
std::vector<std::string> lines_of(const std::vector<std::string>& lines, sim::PlayerId person, bool only_human) {
    std::vector<std::string> out;
    bool his = only_human;
    for (const std::string& line : lines) {
        if (line.starts_with('@')) {
            unsigned empire = kNone16;
            const auto [end, error] = std::from_chars(line.data() + 1, line.data() + line.size(), empire);
            his = error == std::errc{} && end == line.data() + line.size() && empire == person;
        }
        if (his) {
            out.push_back(line);
        }
    }
    return out;
}

}  // namespace

Sidecar copy_sidecar_for(const Sidecar& sidecar, const SaveFile& game, sim::PlayerId person) {
    // Every part by name, as above. Not told: the check number of the save (whoever guesses the rest could test his
    // guess with it), the orders of all, what they changed in this turn, a turn that stands in the middle, windows of
    // others, who sits where and has not read his news, the recording, a campaign's files, the scripts of mods (they
    // remember what they like about anybody), the invaders' prices, and what this program does not understand and so
    // cannot judge.
    [[maybe_unused]] const auto& [format_version, remake_version, mode, ruleset, overlays, options, newer_options,
                                  moved_settings, rules_hash, rule_changes, mods, save_sha256, journal, message_log,
                                  map_notes, build_waits, scouts, statistics, person_numbers, net_seats, turn, windows,
                                  before_orders, replay, campaign_run, campaign_map, campaign_briefing, campaign_more,
                                  campaign_came, campaign_pick, campaign_card, campaign_files, mod_files, mod_scripts,
                                  invader_prices, own_rules, turn_calculation, names_language, names_unknown, kept,
                                  unknown, from_newer] = sidecar;
    Sidecar out;
    out.format_version = format_version;
    out.remake_version = remake_version;
    out.mode = mode;
    out.ruleset = ruleset;
    out.overlays = overlays;
    out.options = options;
    out.newer_options = newer_options;
    out.moved_settings = moved_settings;
    out.rules_hash = rules_hash;
    out.rule_changes = rule_changes;  // the numbers of mods are rules of the game: everybody plays by them
    out.mods = mods;
    out.own_rules = own_rules;
    out.turn_calculation = turn_calculation;
    out.names_language = names_language;
    out.names_unknown = names_unknown;
    out.from_newer = from_newer;
    // Lines without a mark are the only person's; an empire that has fallen or is the computer's has none.
    const auto seats = living_seats(game);
    const bool only_human = seats.size() == 1 && seats.front().empire == person;
    out.message_log = lines_of(message_log, person, only_human);
    out.map_notes = lines_of(map_notes, person, only_human);
    // His record alone, always marked; the planets in it have the numbers of the game, which he must not see.
    out.statistics = lines_of(statistics, person, false);
    std::erase_if(out.statistics, sim::is_planets_line);
    for (const std::string& line : build_waits) {
        if (const auto wait = parse_build_wait(line); wait && wait->empire == person) {
            out.build_waits.push_back(line);
        }
    }
    for (const std::string& line : scouts) {
        if (const auto scout = parse_scout(line); scout && scout->empire == person) {
            out.scouts.push_back(line);
        }
    }
    return out;
}

}  // namespace openmoo2::save
