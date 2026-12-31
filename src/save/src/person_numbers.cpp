// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Numbers of his own for each person (person_numbers.hpp): how a record gets its number, and every place of a copy that
// holds one.
#include "openmoo2/save/person_numbers.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <format>
#include <string_view>
#include <tuple>
#include <utility>

#include "codec.hpp"
#include "openmoo2/core/build_lists.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/message_log.hpp"
#include "openmoo2/core/scouts.hpp"
#include "openmoo2/save/before_orders.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/fleets.hpp"
#include "openmoo2/save/message_queue.hpp"
#include "openmoo2/save/player_copy.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/empire_fields.hpp"
#include "openmoo2/sim/summary_messages.hpp"
#include "openmoo2/sim/turn_message.hpp"
#include "player_copy_rules.hpp"
#include "tail_values.hpp"

namespace openmoo2::save {
namespace {

using ConstBytes = std::span<const std::uint8_t>;
using MutBytes = std::span<std::uint8_t>;

// Offsets in the records (docs/re/formats/save.md).
constexpr std::size_t kColonyPlanet = 2, kColonyKeptFor = 1, kColonyList = 0x115, kColonyListWords = 8;
constexpr std::size_t kStarOrbits = 0x4A, kOrbits = 5;
constexpr std::size_t kCapital = 0x29, kTravellers = 0x40, kMostTravellers = 25;
constexpr std::size_t kShipKind = 0x11, kShipSettlesAt = 0x1C, kShipSettles = 0x24, kShipPicture = 0x5C;
constexpr std::size_t kShipBuilt = 0x61, kShipOwner = 0x63;
constexpr std::size_t kLeaderKind = 0x23, kLeaderPost = 0x35, kLeaderStatus = 0x39;
constexpr std::uint8_t kColonyShip = 1, kOutpostShip = 4, kQueued = 6, kLeaderWaits = 5;
constexpr int kFirstShipCode = -100;  // a build list names ship n as -100 - n
// Free places of the tables in a copy: as many as one order can use. After it comes a new copy.
constexpr int kFreeShipsTold = 7, kFreeColoniesTold = 1;

std::uint16_t u16_at(ConstBytes b, std::size_t at) {
    return at + 1 < b.size() ? static_cast<std::uint16_t>(b[at] | (b[at + 1] << 8)) : std::uint16_t{0};
}
void put16(MutBytes b, std::size_t at, unsigned v) {
    if (at + 1 < b.size()) {
        b[at] = static_cast<std::uint8_t>(v & 0xFFU);
        b[at + 1] = static_cast<std::uint8_t>((v >> 8U) & 0xFFU);
    }
}

// A record of which he knows nothing, as copy_for writes it.
template <std::size_t N>
Bytes blank_record(const std::array<copy_rules::Field, N>& fields, std::size_t size) {
    Bytes out(size, 0);
    for (const copy_rules::Field& f : fields) {
        std::fill_n(out.begin() + f.at, f.size, f.blank);
    }
    return out;
}

// What a place of the copy's ship table holds.
enum class ShipPlace : std::uint8_t { nothing, kept, known };
ShipPlace ship_place(const Ship& ship, const Bytes& blank, std::size_t me) {
    if (ship.used()) {
        return ShipPlace::known;
    }
    for (std::size_t b = 0; b < kShipSize; ++b) {
        if (b != kShipOwner && ship.raw[b] != blank[b]) {
            return ShipPlace::known;  // gone, but a message still tells of it
        }
    }
    return ship.raw[kShipOwner] == blank[kShipOwner] ? ShipPlace::nothing
           : ship.raw[kShipOwner] == me              ? ShipPlace::kept
                                                     : ShipPlace::known;
}

// The planet that a colony or outpost ship is ordered to settle.
std::optional<std::uint16_t> ordered_planet(ConstBytes ship) {
    const bool settler = ship[kShipKind] == kColonyShip || ship[kShipKind] == kOutpostShip;
    return settler && u16_at(ship, kShipSettles) == 1 ? std::optional{u16_at(ship, kShipSettlesAt)} : std::nullopt;
}

// What he sees of a ship that stays the same as long as it is this ship (FNV-1a).
std::uint64_t look_of(const Ship& ship) {
    std::uint64_t h = 14695981039346656037ULL;
    const auto add = [&h](std::uint8_t b) { h = (h ^ b) * 1099511628211ULL; };
    for (std::size_t b = 0; b <= kShipKind; ++b) {
        add(ship.raw[b]);
    }
    for (const std::size_t b : {kShipPicture, kShipBuilderOffset, kShipOwner}) {
        add(ship.raw[b]);
    }
    return h;
}

bool is_free(const PersonNumbers::Colony& c) {
    return !c.known;
}
bool is_free(const PersonNumbers::Ship& s) {
    return s.slot == kNoRecord;
}

// The entry of a new record in his list: the first one never used or free since an earlier turn, else a new one, and
// when the table is full the one that is free for the longest time.
template <class Entry>
Entry& entry_for(std::vector<Entry>& list, std::size_t most, std::uint32_t date) {
    const auto earlier = std::ranges::find_if(list, [date](const Entry& e) { return is_free(e) && e.gone < date; });
    if (earlier != list.end()) {
        return *earlier;
    }
    if (list.size() < most) {
        return list.emplace_back();
    }
    // There is a free one: he cannot know more records than the game has.
    return *std::ranges::min_element(list, {}, [](const Entry& e) { return std::pair{!is_free(e), e.gone}; });
}

// The planet of a colonist under way: a byte, and three more bits in a larger galaxy (sim/src/pop_words.hpp).
std::uint16_t traveller_planet(std::uint32_t word, bool large) {
    return static_cast<std::uint16_t>(((word >> 8U) & 0xFFU) | (large ? ((word >> 26U) & 7U) << 8U : 0U));
}
std::uint32_t with_traveller_planet(std::uint32_t word, std::uint16_t planet, bool large) {
    word = (word & ~0xFF00U) | ((planet & 0xFFU) << 8U);
    return large ? (word & ~(7U << 26U)) | (((planet >> 8U) & 7U) << 26U) : word;
}
std::uint32_t u32_at(ConstBytes b, std::size_t at) {
    return u16_at(b, at) | (static_cast<std::uint32_t>(u16_at(b, at + 2)) << 16U);
}
std::size_t travellers_of(ConstBytes empire) {
    return std::min<std::size_t>(u16_at(empire, kTravellers), kMostTravellers);
}

// The planets a copy names, in the order in which he gets numbers for them: star by star, then those of his orders.
void learn_planets(PersonNumbers& n, const SaveFile& copy, sim::PlayerId person) {
    const auto told = [&n, &copy](std::uint16_t planet) {
        if (planet < copy.planets.size() && std::ranges::find(n.planets, planet) == n.planets.end()) {
            n.planets.push_back(planet);
        }
    };
    for (std::size_t s = 0; s < copy.star_count && s < copy.stars.size(); ++s) {
        std::ranges::for_each(copy.stars[s].orbit, told);
    }
    for (const Colony& colony : copy.colonies) {
        if (colony.used()) {
            told(colony.planet);
        }
    }
    const auto& mine = copy.players[person].raw;
    told(u16_at(mine, kCapital));
    for (std::size_t k = 0; k < travellers_of(mine); ++k) {
        told(traveller_planet(u32_at(mine, kTravellers + 2 + 4 * k), copy.planets.size() > kPlanetSlots));
    }
    for (const Ship& ship : copy.ships) {
        if (ship.used() && ship.owner == person) {
            if (const auto planet = ordered_planet(ship.raw)) {
                told(*planet);
            }
        }
    }
}

void learn_colonies(PersonNumbers& n, const SaveFile& copy, std::uint32_t date) {
    std::vector<std::uint16_t> now;  // the planets with a colony he knows, by his own numbers
    for (const std::uint16_t planet : n.planets) {
        const bool settled =
            std::ranges::any_of(copy.colonies, [planet](const Colony& c) { return c.used() && c.planet == planet; });
        if (settled) {
            now.push_back(planet);
        }
    }
    for (PersonNumbers::Colony& c : n.colonies) {
        const bool here = std::ranges::find(now, c.planet) != now.end();
        if (c.known && !here) {
            c.gone = date;
        }
        c.known = c.known && here;
    }
    for (const std::uint16_t planet : now) {
        // One that was lost and founded anew on the same planet in this turn is the same place to him.
        const auto it = std::ranges::find_if(
            n.colonies, [&](const auto& c) { return c.planet == planet && (c.known || c.gone == date); });
        PersonNumbers::Colony& entry = it != n.colonies.end() ? *it : entry_for(n.colonies, copy.colonies.size(), date);
        entry = {.planet = planet, .known = true};
    }
}

void learn_ships(PersonNumbers& n, const SaveFile& game, const SaveFile& copy, sim::PlayerId person,
                 std::uint32_t date) {
    const Bytes blank = blank_record(copy_rules::kShip, kShipSize);
    // A ship another person has scrapped in this turn is still there for him (#1617), though its place may be taken.
    const auto built = [&game, person](std::size_t slot) {
        const GoneShip* gone = gone_ship(game, slot);
        const Ship& ship = gone != nullptr && gone->record.owner != person ? gone->record : game.ships[slot];
        return u16_at(ship.raw, kShipBuilt);
    };
    std::vector<bool> open(copy.ships.size(), false);  // ships he knows that have no number yet
    for (std::size_t s = 0; s < copy.ships.size(); ++s) {
        open[s] = ship_place(copy.ships[s], blank, person) == ShipPlace::known;
    }
    const auto set = [&](PersonNumbers::Ship& entry, std::size_t slot) {
        const Ship& ship = copy.ships[slot];
        entry = {.slot = static_cast<std::uint16_t>(slot),
                 .owner = ship.raw[kShipOwner],
                 .builder = ship.raw[kShipBuilderOffset],
                 .built = built(slot),
                 .look = look_of(ship)};
        open[slot] = false;
    };
    // The same ship as before: at the same place of the game, and it looks the same or is known by where and when it
    // was built (a new name, a refit). A new ship of a build list takes the place of one that was taken out of it.
    for (PersonNumbers::Ship& entry : n.ships) {
        if (entry.slot == kNoRecord) {
            continue;
        }
        const std::size_t slot = entry.slot;
        const Ship& ship = copy.ships[slot];
        const bool same = open[slot] && (look_of(ship) == entry.look ||
                                         (ship.mode != kQueued && ship.raw[kShipOwner] == entry.owner &&
                                          ship.raw[kShipBuilderOffset] == entry.builder && built(slot) == entry.built));
        if (same) {
            set(entry, slot);
        } else {
            entry.slot = kNoRecord;
            entry.gone = date;
        }
    }
    std::vector<std::size_t> fresh;
    for (std::size_t s = 0; s < open.size(); ++s) {
        if (open[s]) {
            fresh.push_back(s);
        }
    }
    // The order must not tell their places in the game, so it goes by what he sees.
    std::ranges::stable_sort(fresh, [&copy](std::size_t a, std::size_t b) {
        return std::ranges::lexicographical_compare(copy.ships[a].raw, copy.ships[b].raw);
    });
    for (const std::size_t slot : fresh) {
        // He cannot tell a ship that looks the same as one that went in this turn from that one: where the game puts it
        // decides nothing.
        const std::uint64_t look = look_of(copy.ships[slot]);
        const auto it = std::ranges::find_if(
            n.ships, [&](const auto& e) { return e.slot == kNoRecord && e.gone == date && e.look == look; });
        set(it != n.ships.end() ? *it : entry_for(n.ships, copy.ships.size(), date), slot);
    }
}

// ---- the places of a copy that hold a number ----

// From the number of one side to that of the other; kNoRecord for one that is not known.
struct Tables {
    std::vector<std::uint16_t> planets{}, colonies{}, ships{};
    static std::uint16_t at(const std::vector<std::uint16_t>& list, std::size_t n) {
        return n < list.size() ? list[n] : kNoRecord;
    }
    [[nodiscard]] std::uint16_t planet(std::size_t n) const { return at(planets, n); }
    [[nodiscard]] std::uint16_t colony(std::size_t n) const { return at(colonies, n); }
    [[nodiscard]] std::uint16_t ship(std::size_t n) const { return at(ships, n); }
    // An item of a build list.
    [[nodiscard]] std::uint16_t code(std::uint16_t item) const {
        const int value = static_cast<std::int16_t>(item);
        if (value > kFirstShipCode) {
            return item;
        }
        const std::uint16_t n = ship(static_cast<std::size_t>(kFirstShipCode - value));
        return n == kNoRecord ? kNoRecord : static_cast<std::uint16_t>(kFirstShipCode - static_cast<int>(n));
    }
};

Tables tables_of(const PersonNumbers& n, const SaveFile& copy) {
    Tables t{.planets = std::vector(copy.planets.size(), kNoRecord),
             .colonies = std::vector(copy.colonies.size(), kNoRecord),
             .ships = std::vector(copy.ships.size(), kNoRecord)};
    const auto put = [](std::vector<std::uint16_t>& list, std::size_t of_game, std::size_t his) {
        if (of_game < list.size()) {
            list[of_game] = static_cast<std::uint16_t>(his);
        }
    };
    for (std::size_t k = 0; k < n.planets.size(); ++k) {
        put(t.planets, n.planets[k], k);
    }
    for (std::size_t c = 0; c < copy.colonies.size(); ++c) {
        for (std::size_t k = 0; copy.colonies[c].used() && k < n.colonies.size(); ++k) {
            if (n.colonies[k].known && n.colonies[k].planet == copy.colonies[c].planet) {
                put(t.colonies, c, k);
            }
        }
    }
    for (std::size_t k = 0; k < n.ships.size(); ++k) {
        put(t.ships, n.ships[k].slot, k);
    }
    return t;
}

void planet_numbers(const Tables& t, MutBytes planet) {
    put16(planet, 0, t.colony(u16_at(planet, 0)));
}
void colony_numbers(const Tables& t, MutBytes colony) {
    put16(colony, kColonyPlanet, t.planet(u16_at(colony, kColonyPlanet)));
    for (std::size_t k = 0; k < kColonyListWords; ++k) {  // the list, and the item finished last
        const std::size_t at = kColonyList + 2 * k;
        put16(colony, at, t.code(u16_at(colony, at)));
    }
}
void star_numbers(const Tables& t, MutBytes star) {
    for (std::size_t o = 0; o < kOrbits; ++o) {
        put16(star, kStarOrbits + 2 * o, t.planet(u16_at(star, kStarOrbits + 2 * o)));
    }
}
void ship_numbers(const Tables& t, MutBytes ship) {
    if (const auto planet = ordered_planet(ship)) {
        put16(ship, kShipSettlesAt, t.planet(*planet));
    }
}
// The post of an officer is a ship; one that waits to be found has the star there.
void leader_numbers(const Tables& t, MutBytes leader) {
    if (leader[kLeaderKind] == 0 && leader[kLeaderStatus] != kLeaderWaits) {
        put16(leader, kLeaderPost, t.ship(u16_at(leader, kLeaderPost)));
    }
}
void empire_numbers(const Tables& t, MutBytes empire, bool large) {
    put16(empire, kCapital, t.planet(u16_at(empire, kCapital)));
    for (std::size_t k = 0; k < travellers_of(empire); ++k) {
        const std::size_t at = kTravellers + 2 + 4 * k;
        const std::uint32_t word = u32_at(empire, at);
        const std::uint32_t now = with_traveller_planet(word, t.planet(traveller_planet(word, large)), large);
        put16(empire, at, now & 0xFFFFU);
        put16(empire, at + 2, now >> 16U);
    }
}

// The events: what the target of a kind is stands in docs/re/events.md.
void event_numbers(const Tables& t, SaveFile& copy) {
    constexpr std::size_t kBytes = 9, kState = 1, kTarget = 3;
    constexpr std::array<std::size_t, 4> kAtPlanet{1, 10, 11, 12}, kAtColony{2, 7, 16, 17};
    constexpr std::array<std::size_t, 2> kAtShip{8, 27};
    const auto event = [&copy](std::size_t kind) {
        const std::size_t at = kEventOffset - kTailOffset + kind * kBytes;
        return at + kBytes <= copy.tail.size() ? MutBytes{copy.tail}.subspan(at, kBytes) : MutBytes{};
    };
    const auto change = [&](std::span<const std::size_t> kinds, auto number) {
        for (const std::size_t kind : kinds) {
            if (const MutBytes e = event(kind); !e.empty() && e[kState] != 0) {
                put16(e, kTarget, number(u16_at(e, kTarget)));
            }
        }
    };
    change(kAtPlanet, [&t](std::uint16_t n) { return t.planet(n); });
    change(kAtColony, [&t](std::uint16_t n) { return t.colony(n); });
    change(kAtShip, [&t](std::uint16_t n) { return t.ship(n); });
}

// One message of the turn summary (sim/src/summary_messages.cpp reads them).
void message_numbers(const Tables& t, sim::MessageRecord& m, bool large) {
    using enum sim::MessageKind;
    constexpr std::uint8_t kOutOfRange = 5;  // no routine sends it, its text exists
    const auto number = [&m](std::size_t at, auto map) {
        if (const std::uint16_t n = u16_at(m, at); n != kNoRecord) {
            put16(m, at, map(n));
        }
    };
    const auto ship = [&t](std::uint16_t n) { return t.ship(n); };
    if (m[0] == static_cast<std::uint8_t>(colony)) {
        const int extra = large ? m[sim::kColonyExtra] : 0;
        const std::uint16_t planet = t.planet(static_cast<std::size_t>(sim::colony_message_planet(m[2], extra)));
        m[2] = static_cast<std::uint8_t>(planet & 0xFFU);
        if (large) {
            m[sim::kColonyExtra] =
                static_cast<std::uint8_t>((m[sim::kColonyExtra] & sim::kRefitMark) | (((planet >> 8U) & 7U) << 1U));
        }
        if (m[3] == static_cast<std::uint8_t>(sim::ColonyNote::produced)) {
            put16(m, 4, t.code(u16_at(m, 4)));
            put16(m, 6, t.code(u16_at(m, 6)));
        }
    } else if (m[0] == static_cast<std::uint8_t>(colony_lost)) {
        number(2, [&t](std::uint16_t n) { return t.planet(n); });
    } else if (m[0] == static_cast<std::uint8_t>(ship_scrapped)) {
        number(6, ship);
    } else if (m[0] == static_cast<std::uint8_t>(warp_beast)) {
        number(2, ship);
    } else if (m[0] == kOutOfRange) {
        number(4, ship);
    }
}

// The messages of the turn and the reports of the spies.
void list_numbers(const Tables& t, SaveFile& copy, sim::PlayerId person) {
    const bool large = copy.planets.size() > kPlanetSlots;
    const std::size_t first = detail::tail_entry(copy, kMessageFirstOffset, person);
    const std::size_t count = detail::tail_entry(copy, kMessageCountOffset, person);
    for (std::size_t i = first; i < first + count; ++i) {
        sim::MessageRecord m{};
        for (std::size_t b = 0; b < m.size(); ++b) {
            m[b] = detail::list_byte(copy, detail::kMessageList, i, b);
        }
        message_numbers(t, m, large);
        for (std::size_t b = 0; b < m.size(); ++b) {
            detail::put_list_byte(copy, detail::kMessageList, i, b, m[b]);
        }
    }
    constexpr std::size_t kSabotage = 3, kPlanet = 6;
    const std::size_t reports = u16_at(copy.tail, kSpyReportCountOffset - kTailOffset);
    for (std::size_t r = 0; r < reports; ++r) {
        const auto byte = [&](std::size_t b) { return detail::list_byte(copy, detail::kSpyReportList, r, b); };
        if (byte(kSabotage) == 0) {
            continue;
        }
        const unsigned high = large ? byte(sim::kSpyPlanetHigh) : 0U;
        const std::uint16_t planet = t.planet(byte(kPlanet) | (high << 8U));
        detail::put_list_byte(copy, detail::kSpyReportList, r, kPlanet, static_cast<std::uint8_t>(planet & 0xFFU));
        if (large) {
            detail::put_list_byte(copy, detail::kSpyReportList, r, sim::kSpyPlanetHigh,
                                  static_cast<std::uint8_t>(planet >> 8U));
        }
    }
}

// More planets than a byte can name. In the original's tables a colonist under way, a colony message and the report of
// a sabotage hold only that byte; one star and its five planets more, and they hold the whole number.
constexpr std::size_t kPlanetsInAByte = 256;

// Gives a copy these tables when his own numbers need them (#1722, #1789). It hangs on what he knows alone, so the size
// of the tables tells him nothing. What the copy holds already keeps its meaning.
void make_room_for_planets(SaveFile& copy, const PersonNumbers& numbers, sim::PlayerId person) {
    const SaveLayout before = SaveLayout::of(copy);
    if (numbers.planets.size() <= kPlanetsInAByte || !before.original_galaxy()) {
        return;
    }
    detail::decode_record(blank_record(copy_rules::kStar, before.star_size()), copy.stars.emplace_back());
    for (std::size_t o = 0; o < kOrbits; ++o) {
        detail::decode_record(blank_record(copy_rules::kPlanet, kPlanetSize), copy.planets.emplace_back());
    }
    // The places of the high part, which nobody has read until now.
    const MutBytes mine = copy.players[person].raw;
    for (std::size_t k = 0; k < kMostTravellers; ++k) {
        const std::size_t at = kTravellers + 2 + 4 * k;
        const std::uint32_t word = u32_at(mine, at) & ~(7U << 26U);
        put16(mine, at, word & 0xFFFFU);
        put16(mine, at + 2, word >> 16U);
    }
    const std::size_t first = detail::tail_entry(copy, kMessageFirstOffset, person);
    const std::size_t count = detail::tail_entry(copy, kMessageCountOffset, person);
    for (std::size_t i = first; i < first + count; ++i) {
        if (detail::list_byte(copy, detail::kMessageList, i, 0) == static_cast<int>(sim::MessageKind::colony)) {
            const std::uint8_t extra = detail::list_byte(copy, detail::kMessageList, i, sim::kColonyExtra);
            detail::put_list_byte(copy, detail::kMessageList, i, sim::kColonyExtra,
                                  static_cast<std::uint8_t>(extra & sim::kRefitMark));
        }
    }
    const std::size_t reports = u16_at(copy.tail, kSpyReportCountOffset - kTailOffset);
    for (std::size_t r = 0; r < reports; ++r) {
        detail::put_list_byte(copy, detail::kSpyReportList, r, sim::kSpyPlanetHigh, 0);
    }
    for (std::size_t k = kColoniseDoneBytes; k < detail::colonise_done_bytes(copy); ++k) {  // of the star that is more
        detail::put_at(copy.tail, detail::colonise_done_place(k) - kTailOffset, 0);
    }
    OPENMOO2_LOG_DEBUG("save", "empire {} knows {} planets: his copy gets {} planet records", person,
                       numbers.planets.size(), copy.planets.size());
}

}  // namespace

void learn(PersonNumbers& numbers, const SaveFile& game, const SaveFile& copy, sim::PlayerId person) {
    const std::uint32_t date = full_stardate(copy);
    learn_planets(numbers, copy, person);
    learn_colonies(numbers, copy, date);
    learn_ships(numbers, game, copy, person, date);
}

Expected<SaveFile, SaveError> with_his_numbers(const SaveFile& of_game, const PersonNumbers& numbers,
                                               sim::PlayerId person, std::string_view name) {
    SaveFile copy = of_game;
    make_room_for_planets(copy, numbers, person);
    const Tables t = tables_of(numbers, copy);
    SaveFile work = copy;
    event_numbers(t, work);
    list_numbers(t, work, person);
    const auto image = serialize_save(work, name);
    if (!image) {
        return Unexpected{image.error()};
    }
    const SaveLayout l = SaveLayout::of(work);
    Bytes out = *image;
    // A table whose records move: all places blank, then every record he knows at its own place.
    const auto move = [&](std::size_t offset, const Bytes& blank, std::size_t places, auto place, auto change) {
        const std::size_t size = blank.size();
        for (std::size_t n = 0; n < places; ++n) {
            std::ranges::copy(blank, out.begin() + static_cast<std::ptrdiff_t>(offset + n * size));
        }
        for (std::size_t n = 0; n < places; ++n) {
            if (const std::uint16_t to = place(n); to != kNoRecord) {
                const MutBytes record = MutBytes{out}.subspan(offset + to * size, size);
                std::ranges::copy(ConstBytes{*image}.subspan(offset + n * size, size), record.begin());
                change(t, record);
            }
        }
    };
    move(
        l.at(kPlanetOffset), blank_record(copy_rules::kPlanet, kPlanetSize), copy.planets.size(),
        [&t](std::size_t n) { return t.planet(n); }, planet_numbers);
    move(
        kColonyOffset, blank_record(copy_rules::kColony, l.colony_size()), copy.colonies.size(),
        [&t](std::size_t n) { return t.colony(n); }, colony_numbers);
    move(
        l.at(kShipOffset), blank_record(copy_rules::kShip, kShipSize), copy.ships.size(),
        [&t](std::size_t n) { return t.ship(n); }, ship_numbers);
    // The others stay where they are.
    const auto each = [&](std::size_t offset, std::size_t size, std::size_t count, auto change) {
        for (std::size_t n = 0; n < count; ++n) {
            change(MutBytes{out}.subspan(offset + n * size, size));
        }
    };
    each(l.star_offset(), l.star_size(), copy.stars.size(), [&t](MutBytes star) { star_numbers(t, star); });
    each(l.star_gap_offset(), copy_rules::kLeaderBytes, copy_rules::kLeaderSlots,
         [&t](MutBytes leader) { leader_numbers(t, leader); });
    each(l.at(kPlayerOffset), l.player_size(), copy.players.size(),
         [&](MutBytes empire) { empire_numbers(t, empire, copy.planets.size() > kPlanetSlots); });

    // Free places for him, the first ones whose number is not of this turn.
    const std::uint32_t date = full_stardate(copy);
    const auto keep = [&](std::size_t kept, int most, std::size_t places, const auto& list, auto mark) {
        std::size_t end = 0;
        for (std::size_t n = 0; kept > 0 && most > 0 && n < places; ++n) {
            if (n >= list.size() || (is_free(list[n]) && list[n].gone < date)) {
                mark(n);
                end = n + 1;
                --kept;
                --most;
            }
        }
        return end;
    };
    const Bytes blank_ship = blank_record(copy_rules::kShip, kShipSize);
    const auto free_ships = static_cast<std::size_t>(std::ranges::count_if(
        copy.ships, [&](const Ship& s) { return ship_place(s, blank_ship, person) == ShipPlace::kept; }));
    const std::size_t ships_end =
        keep(free_ships, kFreeShipsTold, copy.ships.size(), numbers.ships, [&](std::size_t n) {
            out[l.at(kShipOffset) + n * kShipSize + kShipOwner] = static_cast<std::uint8_t>(person);
        });
    const auto free_colonies = static_cast<std::size_t>(std::ranges::count_if(
        copy.colonies, [&](const Colony& c) { return !c.used() && c.raw[kColonyKeptFor] == person; }));
    const std::size_t colonies_end =
        keep(free_colonies, kFreeColoniesTold, copy.colonies.size(), numbers.colonies, [&](std::size_t n) {
            out[kColonyOffset + n * l.colony_size() + kColonyKeptFor] = static_cast<std::uint8_t>(person);
        });
    const auto last_known = [](const auto& list) {
        std::size_t end = list.size();
        while (end > 0 && is_free(list[end - 1])) {
            --end;
        }
        return end;
    };
    put16(out, l.at(kPlanetCountOffset), static_cast<unsigned>(numbers.planets.size()));
    put16(out, l.at(kShipCountOffset), static_cast<unsigned>(std::max(ships_end, last_known(numbers.ships))));

    auto his = parse_save(out, name, l);
    if (!his) {
        return his;
    }
    his->header.colony_slot_high_water =
        static_cast<std::uint16_t>(std::max(colonies_end, last_known(numbers.colonies)));
    his->campaign_marks = copy.campaign_marks;
    OPENMOO2_LOG_DEBUG("save", "{}: copy for empire {} with {} planets, {} colonies and {} ships by his numbers",
                       log::untrusted(name), person, numbers.planets.size(), last_known(numbers.colonies),
                       last_known(numbers.ships));
    return his;
}

Expected<SaveFile, SaveError> numbered_copy_for(const SaveFile& game, sim::PlayerId person,
                                                const sim::ViewOptions& view, std::span<const std::string> journal,
                                                PersonNumbers& numbers, std::string_view name, const ToldNow& told) {
    const auto copy = copy_for(game, person, view, journal, name, told);
    if (!copy) {
        return copy;
    }
    learn(numbers, game, *copy, person);
    return with_his_numbers(*copy, numbers, person, name);
}

// ---- one number ----

std::optional<std::uint16_t> planet_of_game(const PersonNumbers& numbers, std::uint16_t his) noexcept {
    return his < numbers.planets.size() ? std::optional{numbers.planets[his]} : std::nullopt;
}
std::optional<std::uint16_t> colony_of_game(const PersonNumbers& numbers, const SaveFile& game,
                                            std::uint16_t his) noexcept {
    if (his >= numbers.colonies.size() || !numbers.colonies[his].known ||
        numbers.colonies[his].planet >= game.planets.size()) {
        return std::nullopt;
    }
    const std::uint16_t colony = game.planets[numbers.colonies[his].planet].colony;
    return colony < game.colonies.size() ? std::optional{colony} : std::nullopt;
}
std::optional<std::uint16_t> ship_of_game(const PersonNumbers& numbers, std::uint16_t his) noexcept {
    return his < numbers.ships.size() && numbers.ships[his].slot != kNoRecord ? std::optional{numbers.ships[his].slot}
                                                                              : std::nullopt;
}
std::optional<std::uint16_t> his_planet(const PersonNumbers& numbers, std::uint16_t planet) noexcept {
    const auto it = std::ranges::find(numbers.planets, planet);
    return it != numbers.planets.end() ? std::optional{static_cast<std::uint16_t>(it - numbers.planets.begin())}
                                       : std::nullopt;
}
std::optional<std::uint16_t> his_colony(const PersonNumbers& numbers, const SaveFile& game,
                                        std::uint16_t colony) noexcept {
    if (colony >= game.colonies.size()) {
        return std::nullopt;
    }
    const auto it = std::ranges::find_if(numbers.colonies, [planet = game.colonies[colony].planet](const auto& c) {
        return c.known && c.planet == planet;
    });
    return it != numbers.colonies.end() ? std::optional{static_cast<std::uint16_t>(it - numbers.colonies.begin())}
                                        : std::nullopt;
}
std::optional<std::uint16_t> his_ship(const PersonNumbers& numbers, std::uint16_t ship) noexcept {
    const auto it =
        ship == kNoRecord ? numbers.ships.end() : std::ranges::find(numbers.ships, ship, &PersonNumbers::Ship::slot);
    return it != numbers.ships.end() ? std::optional{static_cast<std::uint16_t>(it - numbers.ships.begin())}
                                     : std::nullopt;
}

namespace {

// Whether a leader serves on a ship, for the post that an order gives him.
std::function<bool(std::uint8_t)> officers_of(const SaveFile& game) {
    return [&game](std::uint8_t leader) {
        const std::size_t at = leader * copy_rules::kLeaderBytes + kLeaderKind;
        return at < game.star_gap.size() && game.star_gap[at] == 0;
    };
}

}  // namespace

sim::NumberMap to_game_numbers(const PersonNumbers& numbers, const SaveFile& game) {
    return {.ship = [&numbers](std::uint16_t n) { return ship_of_game(numbers, n); },
            .colony = [&numbers, &game](std::uint16_t n) { return colony_of_game(numbers, game, n); },
            .planet = [&numbers](std::uint16_t n) { return planet_of_game(numbers, n); },
            .officer = officers_of(game)};
}
sim::NumberMap to_his_numbers(const PersonNumbers& numbers, const SaveFile& game) {
    return {.ship = [&numbers](std::uint16_t n) { return his_ship(numbers, n); },
            .colony = [&numbers, &game](std::uint16_t n) { return his_colony(numbers, game, n); },
            .planet = [&numbers](std::uint16_t n) { return his_planet(numbers, n); },
            .officer = officers_of(game)};
}

// ---- beside the game ----

Sidecar with_other_numbers(Sidecar beside, const PersonNumbers& numbers, const SaveFile& game, bool back) {
    const sim::NumberMap map = back ? to_game_numbers(numbers, game) : to_his_numbers(numbers, game);
    std::vector<std::string> waits, scouts, log;
    for (const std::string& line : beside.build_waits) {
        if (auto wait = parse_build_wait(line)) {
            if (const auto colony = map.colony(wait->colony)) {
                wait->colony = *colony;
                waits.push_back(format_build_wait(*wait));
            }
        }
    }
    for (const std::string& line : beside.scouts) {
        if (auto scout = parse_scout(line)) {
            if (const auto ship = map.ship(scout->ship)) {
                scout->ship = *ship;
                scouts.push_back(format_scout(*scout));
            }
        }
    }
    // The log: a message that leads to a colony or a fleet, with the line behind it that says which one it was (#1144).
    // The marks `@<empire>` between them stay.
    std::vector<std::string> part;
    const auto close = [&] {
        if (part.empty()) {
            return;
        }
        MessageLog messages = MessageLog::from_lines(part, kLogLimitMax, nullptr, true);
        MessageLog changed(kLogLimitMax);
        for (TurnEvent event : messages.events()) {
            const bool colony = event.place == EventPlace::colony, fleet = event.place == EventPlace::fleet;
            if ((colony || fleet) && event.number >= 0 && event.number < kNoRecord) {
                const auto number = (colony ? map.colony : map.ship)(static_cast<std::uint16_t>(event.number));
                if (!number && event.anchor >= 0 && event.anchor < kNoRecord) {
                    // The colony or fleet is gone: as at one computer, the line still leads to its star (#2224).
                    int star = event.anchor;
                    if (colony) {
                        const auto planet = back ? map.planet(static_cast<std::uint16_t>(event.anchor))
                                                 : std::optional{static_cast<std::uint16_t>(event.anchor)};
                        star = planet && *planet < game.planets.size() ? int{game.planets[*planet].star} : -1;
                    }
                    if (star >= 0 && star < game.star_count) {
                        event.place = EventPlace::star;
                        event.number = star;
                        event.anchor = event.owner = -1;
                        changed.add(std::move(event));
                        continue;
                    }
                }
                event.place = number ? event.place : EventPlace::none;
                event.number = number.value_or(0);
                if (colony && event.anchor >= 0 && event.anchor < kNoRecord) {
                    const auto planet = map.planet(static_cast<std::uint16_t>(event.anchor));
                    event.anchor = planet ? std::int32_t{*planet} : -1;
                }
                event.anchor = number ? event.anchor : -1;
                event.owner = number ? event.owner : -1;
            }
            changed.add(std::move(event));
        }
        std::ranges::move(changed.to_lines(true), std::back_inserter(log));
        part.clear();
    };
    for (std::string& line : beside.message_log) {
        if (line.starts_with('@')) {
            close();
            log.push_back(std::move(line));
        } else {
            part.push_back(std::move(line));
        }
    }
    close();
    beside.build_waits = std::move(waits);
    beside.scouts = std::move(scouts);
    beside.message_log = std::move(log);
    return beside;
}

// ---- the lines of a save ----
// "<empire> planets <first number> <planet> ..."
// "<empire> colony <number> <planet> <known 0|1> <gone>"
// "<empire> ship <number> <slot> <gone> <owner> <builder> <built> <look, 16 hex digits>"

std::vector<std::string> number_lines(sim::PlayerId person, const PersonNumbers& numbers) {
    constexpr std::size_t kInLine = 64;
    std::vector<std::string> out;
    for (std::size_t first = 0; first < numbers.planets.size(); first += kInLine) {
        std::string line = std::format("{} planets {}", person, first);
        for (std::size_t n = first; n < std::min(first + kInLine, numbers.planets.size()); ++n) {
            line += std::format(" {}", numbers.planets[n]);
        }
        out.push_back(std::move(line));
    }
    for (std::size_t n = 0; n < numbers.colonies.size(); ++n) {
        const PersonNumbers::Colony& c = numbers.colonies[n];
        out.push_back(std::format("{} colony {} {} {} {}", person, n, c.planet, c.known ? 1 : 0, c.gone));
    }
    for (std::size_t n = 0; n < numbers.ships.size(); ++n) {
        const PersonNumbers::Ship& s = numbers.ships[n];
        out.push_back(std::format("{} ship {} {} {} {} {} {} {:016x}", person, n, s.slot, s.gone, s.owner, s.builder,
                                  s.built, s.look));
    }
    return out;
}

namespace {

// The words of a line between single blanks, read one after the other.
class Words {
public:
    explicit Words(std::string_view line) : rest_(line) {}
    [[nodiscard]] bool done() const noexcept { return rest_.empty(); }
    std::string_view word() {
        const std::size_t end = std::min(rest_.find(' '), rest_.size());
        const std::string_view out = rest_.substr(0, end);
        rest_.remove_prefix(std::min(end + 1, rest_.size()));
        return out;
    }
    // A number up to `most`; anything else turns ok() false.
    std::uint64_t number(std::uint64_t most, int base = 10) {
        const std::string_view text = word();
        std::uint64_t value = 0;
        const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value, base);
        if (error != std::errc{} || end != text.data() + text.size() || value > most) {
            ok_ = false;
            return 0;
        }
        return value;
    }
    [[nodiscard]] bool ok() const noexcept { return ok_; }

private:
    std::string_view rest_;
    bool ok_ = true;
};

}  // namespace

PersonNumbers parse_number_lines(std::span<const std::string> lines, sim::PlayerId person, const SaveFile& game) {
    PersonNumbers out;
    // A list grows line by line, so a number behind its end is a gap and the line none of ours.
    const auto next = [](std::size_t n, std::size_t have, std::size_t most) { return n == have && n < most; };
    constexpr std::uint64_t kDate = 0xFFFFFFFF, kByte = 0xFF;
    for (const std::string& line : lines) {
        Words w(line);
        const std::uint64_t empire = w.number(kNoRecord);
        if (w.ok() && empire != person) {
            continue;
        }
        const std::string_view kind = w.word();
        const auto n = static_cast<std::size_t>(w.number(kNoRecord));
        bool good = w.ok();
        if (good && kind == "planets") {
            good = n == out.planets.size();
            while (good && !w.done()) {
                const auto planet = static_cast<std::uint16_t>(w.number(kNoRecord));
                good = w.ok() && planet < game.planets.size() && out.planets.size() < game.planets.size() &&
                       std::ranges::find(out.planets, planet) == out.planets.end();
                if (good) {
                    out.planets.push_back(planet);
                }
            }
        } else if (good && kind == "colony") {
            PersonNumbers::Colony c;
            c.planet = static_cast<std::uint16_t>(w.number(kNoRecord));
            c.known = w.number(1) != 0;
            c.gone = static_cast<std::uint32_t>(w.number(kDate));
            good = w.ok() && w.done() && next(n, out.colonies.size(), game.colonies.size()) &&
                   (!c.known || c.planet < game.planets.size());
            if (good) {
                out.colonies.push_back(c);
            }
        } else if (good && kind == "ship") {
            PersonNumbers::Ship s;
            s.slot = static_cast<std::uint16_t>(w.number(kNoRecord));
            s.gone = static_cast<std::uint32_t>(w.number(kDate));
            s.owner = static_cast<std::uint8_t>(w.number(kByte));
            s.builder = static_cast<std::uint8_t>(w.number(kByte));
            s.built = static_cast<std::uint16_t>(w.number(kNoRecord));
            s.look = w.number(~std::uint64_t{0}, 16);
            const bool twice = s.slot != kNoRecord &&
                               std::ranges::find(out.ships, s.slot, &PersonNumbers::Ship::slot) != out.ships.end();
            good = w.ok() && w.done() && next(n, out.ships.size(), game.ships.size()) &&
                   (s.slot == kNoRecord || s.slot < game.ships.size()) && !twice;
            if (good) {
                out.ships.push_back(s);
            }
        } else {
            good = false;
        }
        if (!good) {
            OPENMOO2_LOG_WARN("save", "a line of the numbers of empire {} is none: {}", person, log::untrusted(line));
        }
    }
    return out;
}

}  // namespace openmoo2::save
