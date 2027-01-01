// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Internal: who may know which field of a game (docs/design/player-copy.md, issue #1567). One list per kind of record,
// from its first byte to its last without a gap: a byte without a rule does not compile, and neither does a field with
// an entry per empire that is missing here. `why` names the screen or the document in docs/re that decides.
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

#include "openmoo2/save/save.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/empire_fields.hpp"

namespace openmoo2::save::copy_rules {

// Who knows a field. Whose record it is (the empire, the owner of a colony or ship, the employer of a leader) knows
// all of it but what is `never` told; a `special` field has a function of its own.
enum class Who : std::uint8_t {
    everybody,  // open to all
    owner,      // only whose record it is
    never,      // nobody: the thoughts of computer players, luck to come, rests of old records
    // Empires.
    identity,    // whoever has met it, sees a colony or ship of it, or plays with its human
    statistics,  // the race statistics of INFO: met, heard of, gone; everybody for who sees all
    graph,       // the history graph of INFO: met and alive; everybody alive for who sees all
    contact,     // the race report: met and alive
    // Stars, planets and colonies.
    explored,  // whoever has been at the star, or sees all
    outline,   // also who only sees on the map that there is a colony
    // Ships.
    sight,    // whoever sees the ship
    monster,  // whoever sees the ship, when it belongs to no empire: the battle forecast takes those as they are
    // What the value itself decides: player_copy.cpp.
    special,
};

// How the bytes are laid out: one value, `entry` bytes for each empire, or a mask with a bit for each.
inline constexpr std::uint8_t kPlain = 0, kMask = 0xFF;

struct Field {
    std::uint16_t at = 0;
    std::uint16_t size = 0;
    Who who = Who::never;
    std::uint8_t entry = kPlain;  // bytes per empire, or kMask
    std::uint8_t blank = 0;       // what stands there for who may not know it
    const char* name = "";
    const char* why = "";
};

// Every byte from 0 to `size` has exactly one rule.
template <std::size_t N>
consteval bool whole(const std::array<Field, N>& fields, std::size_t size) {
    std::size_t next = 0;
    for (const Field& f : fields) {
        if (f.at != next || f.size == 0) {
            return false;
        }
        next += f.size;
    }
    return next == size;
}
// The fields by empire are exactly the ones that a record for 13 empires extends.
template <std::size_t N, std::size_t Arrays, std::size_t Masks>
consteval bool same_empire_fields(const std::array<Field, N>& fields,
                                  const std::array<sim::wide::Array, Arrays>& arrays,
                                  const std::array<int, Masks>& masks) {
    std::size_t found = 0;
    for (const Field& f : fields) {
        if (f.entry == kPlain) {
            continue;
        }
        ++found;
        bool listed = false;
        for (const int mask : masks) {
            listed = listed || (f.entry == kMask && f.size == 1 && mask == f.at);
        }
        for (const sim::wide::Array& a : arrays) {
            listed = listed || (a.offset == f.at && a.size == f.entry && a.kept * a.size == f.size);
        }
        if (!listed) {
            return false;
        }
    }
    return found == Arrays + Masks;
}

using enum Who;

// ---- the header, 0x25D bytes ----
inline constexpr auto kHeader = std::to_array<Field>({
    {0x00, 4, everybody, kPlain, 0, "format version", "the reader refuses another one"},
    {0x04, 37, never, kPlain, 0, "name of the save", "names the ruler and the colonies of whoever saved"},
    {0x29, 4, everybody, kPlain, 0, "stardate", "map"},
    {0x2D, 1, everybody, kPlain, 0, "kind of game", "hotseat.md"},
    {0x2E, 2, never, kPlain, 0, "settings of a program", "save.md, settings block: each player's own"},
    {0x30, 1, everybody, kPlain, 0, "random events", "a rule of the game"},
    {0x31, 0xD0, never, kPlain, 0, "settings of a program", "save.md, settings block: each player's own"},
    {0x101, 7, everybody, kPlain, 0, "how the game was set up",
     "invaders, difficulty, empires, galaxy, battles, level"},
    {0x108, 4, never, kPlain, 0, "seed of the galaxy", "whoever has it makes the same galaxy at home"},
    {0x10C, 0x14B, never, kPlain, 0, "settings of a program", "save.md, settings block: each player's own"},
    {0x257, 4, special, kPlain, 0, "luck", "the state tells every later roll; a number for show instead"},
    {0x25B, 2, special, kPlain, 0, "colony slots in use", "up to the last one he knows"},
});
static_assert(whole(kHeader, kHeaderSize), "a byte of the header has no rule who may know it");

// ---- a colony, 0x169 bytes ----
inline constexpr auto kColony = std::to_array<Field>({
    {0x00, 1, outline, kPlain, kColonyFreeOwner, "owner", "galaxy-map.md: the star's name in his colour"},
    {0x01, 1, special, kPlain, 0xFF, "slot kept for an empire", "of a free slot, only whether it is his"},
    {0x02, 2, outline, kPlain, 0xFF, "planet", "galaxy-map.md"},
    {0x04, 2, everybody, kPlain, 0xFF, "mark of the slot", "always the same"},
    {0x06, 1, outline, kPlain, 0, "outpost", "galaxy-map.md: small letters"},
    {0x07, 3, owner, kPlain, 0, "morale, pollution", "colony screen"},
    {0x0A, 1, explored, kPlain, 0, "population", "star-system-popup.md"},
    {0x0B, 1, owner, kPlain, 0, "focus", "colony screen"},
    {0x0C, 0xA8, special, kPlain, 0, "colonists", "their kind only: planets-list.md counts the room for them"},
    {0xB4, 0x28, owner, kPlain, 0, "growth by kind of people", "colony screen"},
    {0xDC, 6, owner, kPlain, 0, "age, yields", "colony screen"},
    {0xE2, 1, explored, kPlain, 0, "climate the colony shows", "star-system-popup.md"},
    {0xE3, 0x21, owner, kPlain, 0, "food, industry, research, money", "colony screen"},
    {0x104, 0x11, owner, kPlain, 0, "use of food and industry by empire", "economy.md"},
    {0x115, 0x10, owner, kPlain, 0xFF, "build list, last item", "build screen"},
    {0x125, 0x11, owner, kPlain, 0, "progress, bought, conquered people, troops", "colony screen"},
    {0x136, 49, special, kPlain, 0, "buildings",
     "star-system-popup.md: seven kinds, with a colony or ship of his there"},
    {0x167, 2, owner, kPlain, 0, "date of the last sale", "colony screen"},
});
static_assert(whole(kColony, kColonySize), "a byte of the colony record has no rule who may know it");
// Its fields by kind of people and by empire are all the owner's, with their part for 13 empires.
static_assert(sim::wide::kColonyArrays.size() == 4, "a new field of the colony by empire needs a rule");

// ---- a planet, 17 bytes ----
inline constexpr auto kPlanet = std::to_array<Field>({
    {0, 2, special, kPlain, 0xFF, "colony", "the colony he knows of"},
    {2, 2, outline, kPlain, 0, "star, orbit", "on which planet a colony stands"},
    {4, 8, explored, kPlain, 0, "kind, size, gravity, climate, minerals, food", "star-system-popup.md"},
    {12, 1, owner, kPlain, 0, "times terraformed", "only the price of the next time depends on it"},
    {13, 3, explored, kPlain, 0, "size value, made by hand, special", "planets-list.md"},
    {16, 1, owner, kPlain, 0, "improvements of the ground", "build-screen.md: what can be built only once"},
});
static_assert(whole(kPlanet, kPlanetSize), "a byte of the planet record has no rule who may know it");

// ---- a star, 0x71 bytes ----
inline constexpr auto kStar = std::to_array<Field>({
    {0x00, 15, special, kPlain, 0, "name", "galaxy-map.md: explored, or a colony he knows of"},
    {0x0F, 5, everybody, kPlain, 0, "place, size", "galaxy-map.md: every star is drawn"},
    {0x14, 1, special, kPlain, 0xFF, "owner on the map", "made anew for him, as when he sits down"},
    {0x15, 2, everybody, kPlain, 0, "picture, class", "galaxy-map.md"},
    {0x17, 8, owner, 1, 0xFF, "colony looked at last", "his own click"},
    {0x1F, 9, everybody, kPlain, 0, "lanes closed by black holes", "follows from the places of the stars"},
    {0x28, 1, special, kPlain, 0, "special", "explored; what another empire found there is that one's report"},
    {0x29, 1, special, kPlain, 0xFF, "wormhole", "galaxy-map.md: who has been at one of its ends"},
    {0x2A, 1, owner, kMask, 0, "blockaded", "his own colonies there"},
    {0x2B, 8, never, kPlain, 0, "who blockades", "made anew by every turn"},
    {0x33, 1, special, kMask, 0, "explored by", "himself, and allies whose wormholes carry his range"},
    {0x34, 1, owner, kMask, 0, "arrived first", "his own report"},
    {0x35, 1, owner, kMask, 0, "asks no more about settling", "his own answer"},
    {0x36, 1, owner, kMask, 0, "fleet holds its fire", "his own fleet"},
    {0x37, 1, special, kPlain, 0xFF, "who may settle", "fleet-panel.md: only whether it is he"},
    {0x38, 1, special, kMask, 0, "empires with a colony", "the colonies he knows of"},
    {0x39, 1, owner, kMask, 0, "field that stops ships", "no screen shows a foreign one"},
    {0x3A, 1, never, kPlain, 0, "rest", "nobody reads it"},
    {0x3B, 1, owner, kMask, 0, "base with communication, near", "his own"},
    {0x3C, 1, owner, kMask, 0, "base with communication, far", "his own"},
    {0x3D, 1, owner, kMask, 0, "first technology of travel", "his own"},
    {0x3E, 1, owner, kMask, 0, "second technology of travel", "his own"},
    {0x3F, 1, special, kMask, 0, "first kind of gate", "star-system-popup.md: everybody's at an explored star"},
    {0x40, 1, special, kMask, 0, "second kind of gate", "star-system-popup.md: everybody's at an explored star"},
    {0x41, 1, never, kMask, 0, "goal of computer players", "their plan"},
    {0x42, 8, owner, 1, 0xFF, "colony leader", "leaders-screen.md"},
    {0x4A, 10, special, kPlain, 0xFF, "planets", "explored, or the one with a colony he knows of"},
    {0x54, 16, owner, 2, 0xFF, "goal of new ships", "fleets-screen.md"},
    {0x64, 3, never, kPlain, 0, "rest", "nobody shows it"},
    {0x67, 8, owner, 1, 0xFF, "promised to", "galaxy-map.md: his own promise"},
    {0x6F, 1, everybody, kPlain, 0, "in a nebula", "the nebulae are drawn"},
    {0x70, 1, explored, kPlain, 0, "artifacts", "star-system-popup.md"},
});
static_assert(whole(kStar, kStarSize), "a byte of the star record has no rule who may know it");
static_assert(same_empire_fields(kStar, sim::wide::kStarArrays, sim::wide::kStarMasks),
              "a field of the star by empire has no rule who may know it");

// ---- a leader, 59 bytes: whole for the empire he serves or offers himself to ----
inline constexpr std::size_t kLeaderBytes = 59, kLeaderSlots = 67;
inline constexpr auto kLeader = std::to_array<Field>({
    {0x00, 0x35, owner, kPlain, 0, "name, title, kind, experience, skills, gifts", "leaders-screen.md"},
    {0x35, 2, owner, kPlain, 0xFF, "post", "leaders-screen.md"},
    {0x37, 2, owner, kPlain, 0, "turns to go, new level", "leaders-screen.md"},
    {0x39, 2, owner, kPlain, 0xFF, "status, employer", "leaders.md: who is free or dead is told to nobody"},
});
static_assert(whole(kLeader, kLeaderBytes), "a byte of the leader record has no rule who may know it");
static_assert(kStarGapOffset + kLeaderSlots * kLeaderBytes == kPlayerCountOffset, "bytes behind the leaders");

// ---- an empire, 0xEA9 bytes ----
inline constexpr auto kPlayer = std::to_array<Field>({
    {0x000, 1, never, kPlain, 0, "rest", "nobody reads it"},
    {0x001, 35, identity, kPlain, 0, "ruler, name of the race", "diplomacy-screen.md, star-system-popup.md"},
    {0x024, 1, everybody, kPlain, 0, "gone", "diplomacy-screen.md lists the empires that are gone"},
    {0x025, 2, identity, kPlain, 0, "race, colour", "galaxy-map.md: names and fleets"},
    {0x027, 1, contact, kPlain, 0, "character", "diplomacy-report.md: the title"},
    {0x028, 1, special, kPlain, 0, "human, or aim of a computer player", "open; the title in diplomacy-report.md"},
    {0x029, 2, owner, kPlain, 0xFF, "capital", "his own"},
    {0x02B, 2, never, kPlain, 0xFF, "computer in the original's network", "hotseat.md"},
    {0x02D, 1, everybody, kPlain, 0, "turn is over", "hotseat.md: the list of the players"},
    {0x02E, 2, never, kPlain, 0, "rest", "nobody reads it"},
    {0x030, 0x7E, owner, kPlain, 0, "taxes, treasury, freighters, sums of the empire", "map panel"},
    {0x0AE, 2, special, kPlain, 0, "income", "his own; of who pays him tribute, no more than the tribute tells"},
    {0x0B0, 0x14, owner, kPlain, 0, "food, money, upkeep", "map panel"},
    {0x0C4, 83, owner, kPlain, 0, "research fields", "research-screen.md"},
    {0x117, 212, special, kPlain, 0, "technologies", "diplomacy-report.md: what it knows, not what it could learn"},
    {0x1EB, 7, owner, kPlain, 0, "research points, deeds", "map panel, score"},
    {0x1F2, 16, owner, 2, 0, "empires it ended", "score"},
    {0x202, 0x11F, owner, kPlain, 0, "sums, choices of its own", "score, ship design"},
    {0x321, 5, owner, kPlain, 0, "research target, range", "research-screen.md"},
    {0x326, 0x25E, owner, kPlain, 0, "ship designs, numbers of ship names", "ship-design-screen.md"},
    {0x584, 8, special, 1, 0, "met", "his own; between two he has met: the demands of diplomacy-audience.md"},
    {0x58C, 1, owner, kMask, 0, "met in this turn", "turn-sequence.md"},
    {0x58D, 8, owner, 1, 0, "heard of", "info-screen.md"},
    {0x595, 8, never, 1, 0, "in range", "made anew by every turn"},
    {0x59D, 1, owner, kPlain, 0, "all is researched", "research.md"},
    {0x59E, 1, never, kPlain, 0xFF, "gathering place of a computer player", "its plan"},
    {0x59F, 2, owner, kPlain, 0, "best drive, speed", "fleet panel"},
    {0x5A1, 1, owner, kPlain, 0xFF, "leader who offers himself", "leaders-screen.md"},
    {0x5A2, 2, owner, kPlain, 0, "citizens", "diplomacy.md"},
    {0x5A4, 16, owner, 2, 0, "trade brings", "diplomacy-screen.md"},
    {0x5B4, 16, owner, 2, 0, "trade will bring", "diplomacy.md"},
    {0x5C4, 2, owner, kPlain, 0, "scientists counted for treaties", "diplomacy.md"},
    {0x5C6, 16, owner, 2, 0, "research treaty brings", "diplomacy-screen.md"},
    {0x5D6, 16, owner, 2, 0, "research treaty will bring", "diplomacy.md"},
    {0x5E6, 6, owner, kPlain, 0, "fields researched, size of the fleet", "economy.md"},
    {0x5EC, 32, never, 4, 0, "strength measured against each", "diplomacy.md: computer players weigh with it"},
    {0x60C, 2, owner, kPlain, 0, "large colonies", "economy.md"},
    {0x60E, 1, never, kPlain, 0, "mood of a computer player", "diplomacy.md"},
    {0x60F, 8, owner, 1, 0, "wars it declared", "score"},
    {0x617, 8, owner, 1, 0, "attitude", "diplomacy-screen.md: the slider"},
    {0x61F, 8, never, 1, 0, "attitude to come", "diplomacy.md"},
    {0x627, 8, special, 1, 0, "treaty", "his own; alliances and wars of the others: diplomacy-report.md"},
    {0x62F, 8, special, 1, 0, "trade treaty", "his own, on both sides"},
    {0x637, 8, special, 1, 0, "research treaty", "his own, on both sides"},
    {0x63F, 16, special, 2, 0, "tribute", "his own, on both sides: diplomacy-screen.md"},
    {0x64F, 8, never, 1, 0, "strongest event of the turn", "diplomacy.md: computer players"},
    {0x657, 8, special, 1, 0, "message", "what it says to him: turn-reports.md"},
    {0x65F, 16, never, 2, 0, "weight of the event", "diplomacy.md: computer players"},
    {0x66F, 16, special, 2, 0, "building in the message", "with a message to him"},
    {0x67F, 16, special, 2, 0, "star in the message", "with a message to him"},
    {0x68F, 16, special, 2, 0, "feelings, first part", "only whether the talks have ended"},
    {0x69F, 16, never, 2, 0, "feelings, second part", "diplomacy.md"},
    {0x6AF, 16, never, 2, 0, "feelings, third part", "diplomacy.md"},
    {0x6BF, 16, never, 2, 0, "fear", "diplomacy.md"},
    {0x6CF, 8, never, 1, 0, "last refused proposal", "diplomacy.md"},
    {0x6D7, 8, never, 1, 0, "reputation", "diplomacy.md"},
    {0x6DF, 8, special, 1, 0, "treaty in the message", "with a message to him"},
    {0x6E7, 8, never, 1, 0, "last gift", "diplomacy.md"},
    {0x6EF, 16, never, 2, 0, "value given", "diplomacy.md"},
    {0x6FF, 16, never, 2, 0, "value taken", "diplomacy.md"},
    {0x70F, 8, never, 1, 0, "count of the war", "diplomacy.md"},
    {0x717, 8, never, 1, 0, "length of the war", "diplomacy.md"},
    {0x71F, 8, never, 1, 0, "refusals", "diplomacy.md"},
    {0x727, 8, never, 1, 0, "provoked", "diplomacy.md"},
    {0x72F, 8, never, 1, 0, "bond of a treaty", "diplomacy.md"},
    {0x737, 16, never, 2, 0, "event of the last turn", "diplomacy.md"},
    {0x747, 8, never, 1, 0, "treaty that was lost", "diplomacy.md"},
    {0x74F, 8, never, 1, 0, "treaty of the last turn", "diplomacy.md"},
    {0x757, 8, never, 1, 0, "plan", "diplomacy.md"},
    {0x75F, 8, special, 1, 0, "tribute it offers", "with a message to him"},
    {0x767, 8, special, 1, 0, "technology it offers", "with a message to him"},
    {0x76F, 8, never, 1, 0, "plan", "diplomacy.md"},
    {0x777, 16, special, 2, 0, "money it offers", "with a message to him"},
    {0x787, 8, special, 1, 0, "third empire in the message", "with a message to him"},
    {0x78F, 32, never, 4, 0, "price in its mind", "diplomacy.md"},
    {0x7AF, 8, special, 1, 0, "technology it wants", "with a message to him"},
    {0x7B7, 16, special, 2, 0, "system it offers", "with a message to him"},
    {0x7C7, 5, never, kPlain, 0, "war plan", "diplomacy.md"},
    {0x7CC, 16, never, 2, 0, "plan", "diplomacy.md"},
    {0x7DC, 8, never, 1, 0, "plan", "diplomacy.md"},
    {0x7E4, 8, never, 1, 0, "plan", "diplomacy.md"},
    {0x7EC, 1, owner, kPlain, 0, "turns without food", "economy.md"},
    {0x7ED, 1, never, kPlain, 0, "rest", "nobody reads it"},
    {0x7EE, 8, never, 1, 0, "opinion", "diplomacy.md"},
    {0x7F6, 8, special, 1, 0, "whom the message blames", "with a message to him"},
    {0x7FE, 8, never, 1, 0, "treaty behind the opinion", "diplomacy.md"},
    {0x806, 8, never, 1, 0, "countdown", "diplomacy.md"},
    {0x80E, 8, never, 1, 0, "countdown", "diplomacy.md"},
    {0x816, 1, never, kPlain, 0, "countdown", "diplomacy.md"},
    {0x817, 16, never, 2, 0, "wish to talk", "diplomacy.md"},
    {0x827, 16, never, 2, 0, "wish to talk", "diplomacy.md"},
    {0x837, 16, never, 2, 0, "goal of a war", "ai-fleet-planner.md"},
    {0x847, 16, never, 2, 0, "value of the goal", "ai-fleet-planner.md"},
    {0x857, 32, never, 4, 0, "memory of a war", "diplomacy.md"},
    {0x877, 16, never, kPlain, 0, "rest", "nobody shows it"},
    {0x887, 8, never, 1, 0, "reason of a demand", "diplomacy.md"},
    {0x88F, 8, never, 1, 0, "turns since they talked", "diplomacy.md"},
    {0x897, 8, owner, 1, 0xFF, "declared for the end of the turn", "diplomacy-screen.md: his own order"},
    {0x89F, 31, statistics, kPlain, 0, "government, traits", "info-screen.md: race statistics"},
    {0x8BE, 33, owner, kPlain, 0, "traits chosen again", "his own choice"},
    {0x8DF, 1400, graph, kPlain, 0, "history", "info-screen.md: the graph"},
    {0xE57, 8, special, 1, 0, "spies", "his own; the number of theirs at him: diplomacy-report.md"},
    {0xE5F, 1, owner, kPlain, 0, "page of the information screen", "his own"},
    {0xE60, 1, owner, kMask, 0, "ignored empires", "diplomacy-screen.md"},
    {0xE61, 0x10, owner, kPlain, 0, "date of the last leader", "leaders.md"},
    {0xE71, 1, owner, kPlain, 0xFF, "vote", "council.md: told in the meeting"},
    {0xE72, 1, special, kPlain, 0xFF, "serves", "his own, and who serves him"},
    {0xE73, 2, never, kPlain, 0, "turns since good luck", "events.md: raises the chance"},
    {0xE75, 0x34, owner, kPlain, 0, "sees all by an officer, tribute, rest", "leaders.md"},
});
static_assert(whole(kPlayer, kPlayerSize), "a byte of the empire's record has no rule who may know it");
static_assert(same_empire_fields(kPlayer, sim::wide::kPlayerArrays, sim::wide::kPlayerMasks),
              "a field of the empire by empire has no rule who may know it");

// ---- a ship, 0x81 bytes ----
inline constexpr auto kShip = std::to_array<Field>({
    {0x00, 18, sight, kPlain, 0, "name, hull, kind", "fleet-panel.md"},
    {0x12, 2, monster, kPlain, 0, "fuel, drive", "ship-window.md: own ships only"},
    {0x14, 1, special, kPlain, 0, "shield", "a monster's only: it decides who sees it"},
    {0x15, 1, monster, kPlain, 0, "computer", "ship-window.md: own ships only"},
    {0x16, 1, special, kPlain, 0, "armour", "fleets-screen.md: the damage bar of a damaged ship"},
    {0x17, 5, special, kPlain, 0, "devices", "the one that makes the hull stronger, for the damage bar"},
    {0x1C, 0x40, special, kPlain, 0, "weapons", "fleets-screen.md: only whether it is armed"},
    {0x5C, 2, sight, kPlain, 0, "picture, builder", "fleet-panel.md"},
    {0x5E, 5, monster, kPlain, 0, "price, speed, date", "ship-window.md: own ships only"},
    {0x63, 1, special, kPlain, 0xFF, "owner", "seen; of a free slot, only whether it is kept for him"},
    {0x64, 1, special, kPlain, kShipFreeMode, "state", "hotseat.md: an order of others is hidden"},
    {0x65, 2, special, kPlain, 0xFF, "star or goal", "hotseat.md: an order of others is hidden"},
    {0x67, 4, sight, kPlain, 0, "place", "galaxy-map.md"},
    {0x6B, 2, owner, kPlain, 0, "navigator, turns of the trip", "fleet-panel.md"},
    {0x6D, 1, special, kPlain, 0, "turns left", "galaxy-map.md: the line; not of an open order"},
    {0x6E, 6, monster, kPlain, 0, "damaged systems, crew", "ship-window.md: own ships only"},
    {0x74, 2, owner, kPlain, 0xFF, "officer", "leaders-screen.md"},
    {0x76, 5, monster, kPlain, 0, "damaged devices", "ship-window.md: own ships only"},
    {0x7B, 4, sight, kPlain, 0, "damage", "fleets-screen.md: the damage bar"},
    {0x7F, 1, never, kPlain, 0, "task given by a computer player", "its plan"},
    {0x80, 1, owner, kPlain, 0, "built in this turn", "turn-reports.md"},
});
static_assert(whole(kShip, kShipSize), "a byte of the ship record has no rule who may know it");

// ---- what stands behind the ships, from kTailOffset on ----
inline constexpr auto kTail = std::to_array<Field>({
    {0x0000, 0x96, never, kPlain, 0, "open boxes of the map", "whoever sat there last"},
    {0x0096, 2, special, kPlain, 0, "who sits at the computer", "he"},
    {0x0098, 0x20, everybody, kPlain, 0, "size of the galaxy, nebulae", "galaxy-map.md"},
    {0x00B8, 12, everybody, kPlain, 0, "scale of the history", "info-screen.md: the graph"},
    {0x00C4, 0x3B8, special, kPlain, 0, "reports of spies", "those told to him: turn-reports.md"},
    {0x047C, 1, special, kPlain, 0, "reports are through", "his own"},
    {0x047D, 8, special, kPlain, 0, "something happened", "his own"},
    {0x0485, 9, special, kPlain, 0, "stars that ask nothing more", "where he has ships or colonies"},
    {0x048E, 0x144, special, kPlain, 0, "events", "which run and where: the flux, and at his colonies"},
    {0x05D2, 0x708, special, kPlain, 0, "messages", "his own: turn-reports.md"},
    {0x0CDA, 0x18, special, kPlain, 0, "shares of the messages", "his own"},
    {0x0CF2, 2, special, kPlain, 0, "messages and news were shown", "his own"},
    {0x0CF4, 2, everybody, kPlain, 0, "state of the council", "council.md: told to all"},
    {0x0CF6, 6, never, kPlain, 0, "next council, strength of the invaders", "to come"},
    {0x0CFC, 2, everybody, kPlain, 0, "saving is off", "a rule of the program"},
    {0x0CFE, 6, never, kPlain, 0, "last event, delay", "tells when the next one comes"},
    {0x0D04, 0x42, never, kPlain, 0, "invaders", "events.md: their ships and points"},
    {0x0D46, 6, special, kPlain, 0, "part of the map in sight", "whoever sat there last; the whole galaxy instead"},
    {0x0D4C, 1000, special, kPlain, 0, "reserved", "stars above 72 that ask nothing more"},
});
static_assert(whole(kTail, kStandardSize - kTailOffset), "a byte behind the ships has no rule who may know it");

// Every list with its name, for the tests.
struct List {
    const char* record;
    std::span<const Field> fields;
};
inline constexpr std::array<List, 8> kLists{{{"header", kHeader},
                                             {"colony", kColony},
                                             {"planet", kPlanet},
                                             {"star", kStar},
                                             {"leader", kLeader},
                                             {"empire", kPlayer},
                                             {"ship", kShip},
                                             {"tail", kTail}}};

}  // namespace openmoo2::save::copy_rules
