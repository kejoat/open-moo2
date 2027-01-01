// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Finds a number in a save that leads out of the table it stands for or counts more than its list holds (links.hpp).
// Measured on 30,155 saves (links between records) and 6,953 (all others) of the original and of this program: records
// in use never have one; the free ones and the exceptions named below do.
#include "openmoo2/save/links.hpp"

#include <algorithm>
#include <span>

#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/empire_fields.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/invaders.hpp"
#include "tail_values.hpp"

namespace openmoo2::save {
namespace {

constexpr std::uint16_t kNone = 0xFFFF;
constexpr int kLastModeWithStar = 2;  // ships: 0 at the star, 1 on the way (500 + star), 2 ordered (1000 + star)
constexpr int kModeStep = 500;
constexpr int kColonists = 42, kTravellers = 25;  // places for colonists: in a colony, on their way for an empire
constexpr int kBuildings = 49, kLeaders = 67, kGovernments = 8;
constexpr int kFirstShipCode = -100;  // a build list names ship slot n as -100 - n
constexpr std::size_t kOriginalPlanets = 360;
// Offsets in the records (docs/re/formats/save.md).
constexpr std::size_t kColonyPeople = 0x0C, kColonyBuildList = 0x115, kBuildListEntries = 7;
constexpr std::size_t kColonyGrowth = 0xB4, kColonyGrowthRate = 0xC8, kGrowthKinds = 10, kColonyAge = 0xDC;
constexpr std::size_t kColonyOldKinds = 8;
constexpr std::size_t kColonyCalculatedEnd = 0xFC;  // the figures between the growth and here are worked out anew
constexpr int kMostGrowth = 999;                    // thousandths of a colonist; one more is a colonist
constexpr std::size_t kStarWormhole = 0x29, kStarLeaders = 0x42, kStarRallies = 0x54;
constexpr std::size_t kLeaderSize = 0x3B, kLeaderIsColonial = 0x23, kLeaderPost = 0x35, kLeaderTravel = 0x37,
                      kLeaderStatus = 0x39, kLeaderEmpire = 0x3A;
constexpr std::size_t kPlayerHome = 0x29, kPlayerTravellers = 0x40, kPlayerAiStar = 0x59E, kPlayerOffer = 0x5A1,
                      kPlayerGovernment = 0x89F;
constexpr std::size_t kShipLeader = 0x74;
constexpr std::uint8_t kByteNone = 0xFF;
constexpr int kIdle = 0, kOnTheWay = 1, kOffered = 4, kFree = 0xFF;  // status of a leader

// Little-endian numbers of a record; bytes outside it read as 0.
template <class Raw>
int s16_at(const Raw& raw, std::size_t at) {
    return at + 1 < raw.size() ? static_cast<std::int16_t>(raw[at] | (raw[at + 1] << 8)) : 0;
}
template <class Raw>
std::uint32_t u32_at(const Raw& raw, std::size_t at) {
    return static_cast<std::uint16_t>(s16_at(raw, at)) |
           (static_cast<std::uint32_t>(static_cast<std::uint16_t>(s16_at(raw, at + 2))) << 16U);
}

std::optional<BrokenLink> found(const BrokenLink& link) {
    OPENMOO2_LOG_DEBUG("save", "impossible number: record {} of kind {} {} {} of kind {}, there are {}", link.record,
                       static_cast<int>(link.kind), link.holds ? "holds" : "names", link.number,
                       static_cast<int>(link.names), link.count);
    return link;
}

// Whether `number` names one of `count` records or, as -1 or 255 (a byte), none.
bool names_one(int number, std::size_t count) {
    return number == -1 || (number >= 0 && static_cast<std::size_t>(number) < count);
}
int byte_link(std::uint8_t value) {
    return value == 0xFF ? -1 : value;
}

// The people of a colony: how many, and of which kind each is.
std::optional<BrokenLink> broken_people(const Colony& record, std::size_t c, const sim::EmpireLayout& layout) {
    using enum RecordKind;
    if (record.population > kColonists) {
        return found({.kind = colony,
                      .record = c,
                      .names = colonist,
                      .number = record.population,
                      .count = kColonists,
                      .holds = true});
    }
    for (std::size_t k = 0; k < record.population; ++k) {
        const int kind = sim::EmpireLayout::kind_of(u32_at(record.raw, kColonyPeople + 4 * k));
        if (kind >= layout.people_kinds()) {
            return found({.kind = colony,
                          .record = c,
                          .names = people_kind,
                          .number = kind,
                          .count = static_cast<std::size_t>(layout.people_kinds())});
        }
    }
    return std::nullopt;
}

// The build list of a colony: buildings from 0 on, ship slots from -100 down, between them the original's own codes.
std::optional<BrokenLink> broken_build_list(const Colony& record, std::size_t c, std::size_t ships) {
    using enum RecordKind;
    for (std::size_t k = 0; k < kBuildListEntries; ++k) {
        const int code = s16_at(record.raw, kColonyBuildList + 2 * k);
        if (code >= kBuildings) {
            return found({.kind = colony, .record = c, .names = building, .number = code, .count = kBuildings});
        }
        if (code <= kFirstShipCode && !names_one(kFirstShipCode - code, ships)) {
            return found({.kind = colony, .record = c, .names = ship, .number = kFirstShipCode - code, .count = ships});
        }
    }
    return std::nullopt;
}

// What a star names beside its planets: the other end of its wormhole, and for each empire the leader who governs here
// and the star its new ships fly to.
std::optional<BrokenLink> broken_star(const SaveFile& save, std::size_t s, std::size_t stars) {
    using enum RecordKind;
    const Star& record = save.stars[s];
    const int partner = byte_link(record.raw[kStarWormhole]);
    if (!names_one(partner, stars)) {
        return found({.kind = star, .record = s, .names = star, .number = partner, .count = stars});
    }
    for (std::size_t e = 0; e < save.player_count; ++e) {
        const int governor = byte_link(sim::empire_u8(record.raw, kStarLeaders, e));
        if (!names_one(governor, kLeaders)) {
            return found({.kind = star, .record = s, .names = leader, .number = governor, .count = kLeaders});
        }
        const int rally = static_cast<std::int16_t>(sim::empire_u16(record.raw, kStarRallies, e));
        if (!names_one(rally, stars)) {
            return found({.kind = star, .record = s, .names = star, .number = rally, .count = stars});
        }
    }
    return std::nullopt;
}

// The leaders in an empire's service or offered to one: the empire, and the ship or the star of their post.
std::optional<BrokenLink> broken_leader(const SaveFile& save, std::size_t stars) {
    using enum RecordKind;
    for (std::size_t l = 0; (l + 1) * kLeaderSize <= save.star_gap.size() && l < kLeaders; ++l) {
        const std::span record = std::span{save.star_gap}.subspan(l * kLeaderSize, kLeaderSize);
        // 0 at the post, 1 on the way there, 4 offered; the others are free, gone or dead, their numbers are rests.
        if (const int status = record[kLeaderStatus]; status != 0 && status != 1 && status != 4) {
            continue;
        }
        // Idle and in nobody's service: the original's own rules make such a leader, and it plays on with him (#1386).
        const bool unemployed = record[kLeaderStatus] == kIdle && record[kLeaderEmpire] == kByteNone;
        if (record[kLeaderEmpire] >= save.player_count && !unemployed) {
            return found({.kind = leader,
                          .record = l,
                          .names = empire,
                          .number = record[kLeaderEmpire],
                          .count = save.player_count});
        }
        const bool colonial = record[kLeaderIsColonial] != 0;
        const std::size_t posts = colonial ? stars : save.ships.size();
        if (const int post = s16_at(record, kLeaderPost); !names_one(post, posts)) {
            return found(
                {.kind = leader, .record = l, .names = colonial ? star : ship, .number = post, .count = posts});
        }
    }
    return std::nullopt;
}

// What an empire names: its home planet, the star its computer player gathers at, the leader offered to it, its form of
// government (the one value of its race that the turn cannot do without, #2880); and its list of colonists under way
// with their planets.
std::optional<BrokenLink> broken_empire(const SaveFile& save, std::size_t e, std::size_t stars, std::size_t planets) {
    using enum RecordKind;
    const auto& raw = save.players[e].raw;
    if (const int home = s16_at(raw, kPlayerHome); !names_one(home, planets)) {
        return found({.kind = empire, .record = e, .names = planet, .number = home, .count = planets});
    }
    if (const int target = byte_link(raw[kPlayerAiStar]); !names_one(target, stars)) {
        return found({.kind = empire, .record = e, .names = star, .number = target, .count = stars});
    }
    if (const int offer = byte_link(raw[kPlayerOffer]); !names_one(offer, kLeaders)) {
        return found({.kind = empire, .record = e, .names = leader, .number = offer, .count = kLeaders});
    }
    if (const int form = raw[kPlayerGovernment]; form >= kGovernments) {
        return found({.kind = empire, .record = e, .names = government, .number = form, .count = kGovernments});
    }
    const int under_way = s16_at(raw, kPlayerTravellers);
    if (under_way < 0 || under_way > kTravellers) {
        return found({.kind = empire,
                      .record = e,
                      .names = traveller,
                      .number = under_way,
                      .count = kTravellers,
                      .holds = true});
    }
    for (int k = 0; k < under_way; ++k) {
        // The planet's number: a byte, in a larger galaxy with three more bits (sim/src/pop_words.hpp).
        const std::uint32_t word = u32_at(raw, kPlayerTravellers + 2 + 4 * static_cast<std::size_t>(k));
        const std::uint32_t high = save.planets.size() > kOriginalPlanets ? (word >> 26U) & 7U : 0U;
        const auto to = static_cast<int>(((word >> 8U) & 0xFFU) | (high << 8U));
        if (!names_one(to, planets)) {
            return found({.kind = empire, .record = e, .names = planet, .number = to, .count = planets});
        }
    }
    return std::nullopt;
}

// The bytes behind the list up to `end` get values a colony can have; the named fields follow the record.
void clear_covered(Colony& record, std::size_t end) {
    for (std::size_t at = kColonyGrowth; at < std::min(end, kColonyCalculatedEnd); ++at) {
        record.raw[at] = at == kColonyAge ? std::uint8_t{0xFF} : std::uint8_t{0};  // an old colony counts no further
    }
    const bool wide = sim::wide::is_record(record.raw.size());
    const std::size_t kinds = wide ? kColonyOldKinds : kGrowthKinds;  // the rest stands at the end of a wide record
    for (std::size_t k = 0; k < kinds; ++k) {
        const std::size_t at = kColonyGrowth + 2 * k;
        if (const int growth = s16_at(record.raw, at); growth < 0 || growth > kMostGrowth) {
            record.raw[at] = record.raw[at + 1] = 0;
        }
    }
    const auto word = [&record](std::size_t at) { return static_cast<std::uint16_t>(s16_at(record.raw, at)); };
    for (std::size_t k = 0; k < record.growth_acc_race.size(); ++k) {
        record.growth_acc_race[k] = word(kColonyGrowth + 2 * k);
        record.growth_race[k] = static_cast<std::int16_t>(word(kColonyGrowthRate + 2 * k));
    }
    record.age_turns = record.raw[kColonyAge];
    record.food = word(0xE7);
    record.industry = word(0xE9);
    record.research = word(0xEB);
    record.bc_gross = word(0xED);
    record.bc_net_negated = static_cast<std::int16_t>(word(0xF9));
}

}  // namespace

std::vector<CrowdedColony> take_surplus_away(SaveFile& save) {
    constexpr std::size_t kPeopleByte = 0x0A;
    const std::size_t colonies = std::min<std::size_t>(save.header.colony_slot_high_water, save.colonies.size());
    std::vector<CrowdedColony> out;
    for (std::size_t c = 0; c < colonies; ++c) {
        Colony& record = save.colonies[c];
        if (!record.used() || record.population <= kColonists) {
            continue;
        }
        OPENMOO2_LOG_DEBUG("save", "colony {} has {} colonists, {} stay", c, record.population, kColonists);
        out.push_back({.colony = c, .owner = record.owner, .people = record.population});
        clear_covered(record, kColonyGrowth + 4 * static_cast<std::size_t>(record.population - kColonists));
        record.population = kColonists;
        record.raw[kPeopleByte] = kColonists;
    }
    return out;
}

namespace {

// Word `k` of the people of a colony, in the record and in its named field.
std::uint32_t person(const Colony& record, std::size_t k) {
    return u32_at(record.raw, kColonyPeople + 4 * k);
}
void set_person(Colony& record, std::size_t k, std::uint32_t word) {
    for (std::size_t b = 0; b < 4; ++b) {
        record.raw[kColonyPeople + 4 * k + b] = static_cast<std::uint8_t>(word >> (8 * b));
    }
    if (k < record.pop_job.size()) {
        record.pop_job[k] = word;
    }
}

// Whether empire `e` is in the game and not eliminated.
bool lives(const SaveFile& save, std::size_t e) {
    constexpr std::size_t kEliminated = 0x24;
    return e < save.player_count && e < save.players.size() && save.players[e].raw[kEliminated] == 0;
}

// The living computer empire with the most colonies, the first of several; -1 = none.
int largest_computer(const SaveFile& save, std::size_t colonies) {
    constexpr std::size_t kControl = 0x28;
    constexpr std::uint8_t kHuman = 100;
    int best = -1;
    std::ptrdiff_t most = 0;
    for (std::size_t e = 0; e < save.players.size(); ++e) {
        if (!lives(save, e) || save.players[e].raw[kControl] == kHuman) {
            continue;
        }
        const auto end = save.colonies.begin() + static_cast<std::ptrdiff_t>(colonies);
        const auto has = std::count_if(save.colonies.begin(), end, [e](const Colony& c) { return c.owner == e; });
        if (has > most) {
            best = static_cast<int>(e);
            most = has;
        }
    }
    return best;
}

void add_once(std::vector<std::uint8_t>& list, std::uint8_t owner) {
    if (std::ranges::find(list, owner) == list.end()) {
        list.push_back(owner);
    }
}

}  // namespace

std::vector<std::uint8_t> take_up_offers(SaveFile& save) {
    constexpr std::size_t kOwnerByte = 0, kStarPresent = 0x33, kStarColonised = 0x38;
    const sim::EmpireLayout& layout = sim::layout_for_slots(save.players.size());
    const std::size_t colonies = std::min<std::size_t>(save.header.colony_slot_high_water, save.colonies.size());
    std::vector<std::uint8_t> out;
    for (std::size_t c = 0; c < colonies; ++c) {
        Colony& record = save.colonies[c];
        const int offered = record.owner - layout.promise_base;
        if (!record.used() || offered < 0 || offered >= save.player_count) {
            continue;
        }
        const int taker = lives(save, static_cast<std::size_t>(offered)) ? offered : largest_computer(save, colonies);
        if (taker < 0) {
            OPENMOO2_LOG_DEBUG("save", "colony {} was offered to empire {}, and nobody is left to take it", c, offered);
            continue;
        }
        OPENMOO2_LOG_WARN("save", "colony {} was offered to empire {} and has no owner: empire {} gets it", c, offered,
                          taker);
        // The hand-over has made the people those of `offered` already.
        for (std::size_t k = 0; taker != offered && k < std::min<std::size_t>(record.population, kColonists); ++k) {
            if (const std::uint32_t word = person(record, k); layout.home_of(word) == offered) {
                set_person(record, k, (word & ~static_cast<std::uint32_t>(layout.home)) | layout.home_bits(taker));
            }
        }
        record.owner = static_cast<std::uint8_t>(taker);
        record.raw[kOwnerByte] = record.owner;
        // Nor could it mark the star for a number that is no empire.
        if (record.planet < save.planets.size() && save.planets[record.planet].star < save.stars.size()) {
            auto& star = save.stars[save.planets[record.planet].star].raw;
            for (const std::size_t mask : {kStarPresent, kStarColonised}) {
                sim::set_empire_mask(star, mask, sim::empire_mask(star, mask) | layout.bit(taker));
            }
        }
        add_once(out, record.owner);
    }
    return out;
}

std::vector<std::uint8_t> mend_kinds(SaveFile& save) {
    constexpr std::uint32_t kJobs = 3U << 7U, kWorker = 1U << 7U, kEmployed = 0x200;
    const sim::EmpireLayout& layout = sim::layout_for_slots(save.players.size());
    const std::size_t colonies = std::min<std::size_t>(save.header.colony_slot_high_water, save.colonies.size());
    std::vector<std::uint8_t> out;
    for (std::size_t c = 0; c < colonies; ++c) {
        Colony& record = save.colonies[c];
        if (!record.used() || record.owner >= save.player_count) {
            continue;
        }
        for (std::size_t k = 0; k < std::min<std::size_t>(record.population, kColonists); ++k) {
            const std::uint32_t word = person(record, k);
            const int kind = sim::EmpireLayout::kind_of(word);
            if (kind < layout.people_kinds()) {
                continue;
            }
            OPENMOO2_LOG_WARN("save",
                              "colony {}: colonist {} is of kind {}, which does not exist; he becomes one of empire {}",
                              c, k, kind, record.owner);
            const std::uint32_t job = (word & kJobs) == kJobs ? kWorker : word & kJobs;
            set_person(record, k, record.owner | layout.home_bits(record.owner) | job | kEmployed);
            add_once(out, record.owner);
        }
    }
    return out;
}

namespace {

template <class Raw>
void put16_at(Raw& raw, std::size_t at, std::uint16_t value) {
    if (at + 1 < raw.size()) {
        raw[at] = static_cast<std::uint8_t>(value & 0xFFU);
        raw[at + 1] = static_cast<std::uint8_t>(value >> 8U);
    }
}

// Leader `l` goes back among the free ones; no ship and no star names him any more.
void set_free(SaveFile& save, std::size_t l) {
    const std::span record = std::span{save.star_gap}.subspan(l * kLeaderSize, kLeaderSize);
    record[kLeaderStatus] = kFree;
    record[kLeaderEmpire] = kByteNone;
    record[kLeaderTravel] = 0;
    put16_at(record, kLeaderPost, kNone);
    for (Ship& s : save.ships) {
        if (s16_at(s.raw, kShipLeader) == static_cast<int>(l)) {
            put16_at(s.raw, kShipLeader, kNone);
        }
    }
    for (Star& s : save.stars) {
        for (std::size_t e = 0; e < save.player_count; ++e) {
            if (sim::empire_u8(s.raw, kStarLeaders, e) == l) {
                sim::set_empire_u8(s.raw, kStarLeaders, e, kByteNone);
            }
        }
    }
}

// The leaders in service or offered: their employer and their post. Returns how many were put right.
std::size_t mend_leaders(SaveFile& save, std::size_t stars, bool as_original) {
    std::size_t out = 0;
    for (std::size_t l = 0; (l + 1) * kLeaderSize <= save.star_gap.size() && l < kLeaders; ++l) {
        const std::span record = std::span{save.star_gap}.subspan(l * kLeaderSize, kLeaderSize);
        const int status = record[kLeaderStatus];
        const int employer = record[kLeaderEmpire];
        if (status > kOffered) {
            continue;
        }
        if (employer >= save.player_count) {
            if (as_original && status == kIdle && employer == kByteNone) {
                OPENMOO2_LOG_INFO("save",
                                  "leader {} is in service without an employer; he stays so, as in the original", l);
                continue;
            }
            OPENMOO2_LOG_WARN("save", "leader {} (status {}) serves empire {}, there are {}: he is free again", l,
                              status, employer, save.player_count);
            set_free(save, l);
            ++out;
            continue;
        }
        const std::size_t posts = record[kLeaderIsColonial] != 0 ? stars : save.ships.size();
        if (const int post = s16_at(record, kLeaderPost); !names_one(post, posts)) {
            OPENMOO2_LOG_WARN("save", "leader {} of empire {} has the post {}, there are {}: he waits for a new one", l,
                              employer, post, posts);
            put16_at(record, kLeaderPost, kNone);
            if (status == kOnTheWay) {
                record[kLeaderStatus] = kIdle;
                record[kLeaderTravel] = 0;
            }
            ++out;
        }
    }
    return out;
}

// The counters of the invaders' ships have nine size classes, and only the first five have a design. The game never
// counts a ship in the others; sending one would end the program (#2045), so such a number becomes 0. The others grow
// to what the rule tables allow, which hold at most 255; a number far beyond that would fill a battle at their home
// with tens of thousands of ships, so it is cut. Fewer than none become none: with less than none sent out, every wave
// would have ships that nobody has built.
std::size_t mend_invaders(SaveFile& save) {
    constexpr int kMostShips = 999;  // of one size: no game comes near it
    std::size_t out = 0;
    for (std::size_t size = 0; size < sim::kInvaderSizes; ++size) {
        const int most = size < sim::kInvaderDesigns ? kMostShips : 0;
        for (const std::size_t table : {kInvaderDefenseOffset, kInvaderBuiltOffset, kInvaderDeployedOffset}) {
            const std::size_t at = table + 2 * size - kTailOffset;
            if (at + 1 >= save.tail.size()) {
                continue;
            }
            const int number = s16_at(save.tail, at);
            if (const int mended = std::clamp(number, 0, most); mended != number) {
                OPENMOO2_LOG_WARN("save", "invaders: {} ships of size class {}, the most is {}: now {}", number, size,
                                  most, mended);
                put16_at(save.tail, at, static_cast<std::uint16_t>(mended));
                ++out;
            }
        }
    }
    return out;
}

}  // namespace

std::size_t mend_links(SaveFile& save, bool as_original) {
    const std::size_t stars = std::min<std::size_t>(save.star_count, save.stars.size());
    std::size_t out = mend_leaders(save, stars, as_original) + mend_invaders(save);
    for (std::size_t s = 0; s < stars; ++s) {
        auto& raw = save.stars[s].raw;
        for (std::size_t e = 0; e < save.player_count; ++e) {
            if (const int governor = byte_link(sim::empire_u8(raw, kStarLeaders, e)); !names_one(governor, kLeaders)) {
                OPENMOO2_LOG_WARN("save", "star {}: empire {} has the governor {}, there are {}: now none", s, e,
                                  governor, kLeaders);
                sim::set_empire_u8(raw, kStarLeaders, e, kByteNone);
                ++out;
            }
        }
    }
    for (std::size_t e = 0; e < save.player_count && e < save.players.size(); ++e) {
        auto& raw = save.players[e].raw;
        if (const int offer = byte_link(raw[kPlayerOffer]); !names_one(offer, kLeaders)) {
            OPENMOO2_LOG_WARN("save", "empire {}: leader {} is offered, there are {}: now none", e, offer, kLeaders);
            raw[kPlayerOffer] = kByteNone;
            ++out;
        }
        if (const int target = byte_link(raw[kPlayerAiStar]); !names_one(target, stars)) {
            OPENMOO2_LOG_WARN("save", "empire {} gathers its ships at star {}, there are {}: now at none", e, target,
                              stars);
            raw[kPlayerAiStar] = kByteNone;
            ++out;
        }
    }
    for (std::size_t k = 0; k < save.ships.size() && k < save.ship_count; ++k) {
        Ship& record = save.ships[k];
        if (const int officer = s16_at(record.raw, kShipLeader); record.used() && !names_one(officer, kLeaders)) {
            OPENMOO2_LOG_WARN("save", "ship {} has the officer {}, there are {}: now none", k, officer, kLeaders);
            put16_at(record.raw, kShipLeader, kNone);
            ++out;
        }
    }
    return out;
}

std::optional<BrokenLink> broken_link(const SaveFile& save) {
    using enum RecordKind;
    const std::size_t stars = std::min<std::size_t>(save.star_count, save.stars.size());
    const std::size_t planets = std::min<std::size_t>(save.planet_count, save.planets.size());
    const std::size_t colonies = std::min<std::size_t>(save.header.colony_slot_high_water, save.colonies.size());
    const sim::EmpireLayout& layout = sim::layout_for_slots(save.players.size());
    for (std::size_t s = 0; s < stars; ++s) {
        for (const std::uint16_t p : save.stars[s].orbit) {
            if (p != kNone && p >= planets) {
                return found({.kind = star, .record = s, .names = planet, .number = p, .count = planets});
            }
        }
        if (auto broken = broken_star(save, s, stars)) {
            return broken;
        }
    }
    for (std::size_t p = 0; p < planets; ++p) {
        const Planet& record = save.planets[p];
        if (record.star >= stars) {
            return found({.kind = planet, .record = p, .names = star, .number = record.star, .count = stars});
        }
        // A colony that was lost may still be named: only a number outside the table is wrong.
        if (record.colony != kNone && record.colony >= save.colonies.size()) {
            return found(
                {.kind = planet, .record = p, .names = colony, .number = record.colony, .count = save.colonies.size()});
        }
    }
    for (std::size_t c = 0; c < colonies; ++c) {
        const Colony& record = save.colonies[c];
        if (!record.used()) {
            continue;
        }
        if (record.owner >= save.player_count) {
            return found(
                {.kind = colony, .record = c, .names = empire, .number = record.owner, .count = save.player_count});
        }
        if (record.planet >= planets) {
            return found({.kind = colony, .record = c, .names = planet, .number = record.planet, .count = planets});
        }
        if (auto broken = broken_people(record, c, layout)) {
            return broken;
        }
        if (auto broken = broken_build_list(record, c, save.ships.size())) {
            return broken;
        }
    }
    if (auto broken = broken_leader(save, stars)) {
        return broken;
    }
    for (std::size_t e = 0; e < save.player_count && e < save.players.size(); ++e) {
        if (auto broken = broken_empire(save, e, stars, planets)) {
            return broken;
        }
    }
    for (std::size_t k = 0; k < save.ships.size() && k < save.ship_count; ++k) {
        const Ship& record = save.ships[k];
        if (record.used()) {
            // An empire that is not in the game may still stand there; a code that is no side at all may not.
            if (layout.side_index(record.owner) < 0) {
                return found(
                    {.kind = ship, .record = k, .names = empire, .number = record.owner, .count = save.player_count});
            }
            if (const int officer = s16_at(record.raw, kShipLeader); !names_one(officer, kLeaders)) {
                return found({.kind = ship, .record = k, .names = leader, .number = officer, .count = kLeaders});
            }
        }
        if (record.mode > kLastModeWithStar) {
            continue;  // free, in a build list or lost: the number is a rest
        }
        // The number behind the last star is the invaders' home.
        const int to = static_cast<std::int16_t>(record.star_or_trip) - record.mode * kModeStep;
        if (to < 0 || static_cast<std::size_t>(to) > stars) {
            return found({.kind = ship, .record = k, .names = star, .number = to, .count = stars});
        }
    }
    return std::nullopt;
}

}  // namespace openmoo2::save
