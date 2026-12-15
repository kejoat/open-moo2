#include "openmoo2/sim/player_view.hpp"

#include <algorithm>
#include <cstdlib>
#include <optional>

namespace openmoo2::sim {
namespace {

// The empire a star shows as its owner to `viewer` (docs/re/galaxy-map.md "Star names"): the viewer itself when it has
// a colony there, else the empire with the most colonies among those it has met (lowest number on a tie), else none.
// The original recomputes the star's owner byte this way before drawing; the byte in the save is not used.
std::uint8_t visible_owner(const Star& star, const Empire& viewer_empire, PlayerId viewer) noexcept {
    const auto counted = [&](std::size_t empire) {
        return empire == viewer || ((viewer_empire.known >> empire) & 1U) != 0;
    };
    if (viewer < kMaxPlayers && star.colonies[viewer] > 0) {
        return static_cast<std::uint8_t>(viewer);
    }
    std::uint8_t best = kNoOwner;
    std::uint8_t best_count = 0;
    for (std::size_t empire = 0; empire < kMaxPlayers; ++empire) {
        if (counted(empire) && star.colonies[empire] > best_count) {
            best = static_cast<std::uint8_t>(empire);
            best_count = star.colonies[empire];
        }
    }
    return best;
}

// ---- Fleets (docs/re/galaxy-map.md "Fleets") ----

constexpr std::uint8_t kModeTransit = 1;
constexpr std::uint16_t kTripBase = 500;      // star_or_trip: 500 + destination star while in transit
constexpr std::uint16_t kOrderedBase = 1000;  // 1000 + destination star when ordered to move
constexpr std::uint16_t kOrderedEnd = 1072;   // the original maps only 1000..1071 to a star number
constexpr std::uint16_t kLineLimit = 1500;    // star_or_trip values from here on get no movement line
constexpr int kStealthRacial = 500;
constexpr int kStealthSpecial = 500;
constexpr int kNoScanner = -300;
constexpr int kSameSpot = 1000;
constexpr unsigned kScannerSpecial = 5;                // a working special of this number adds 2 to a ship's scan range
constexpr unsigned kStealthSpecials[3] = {31, 6, 23};  // damaged-bit tests of the 1.31 stealth value (see docs)

bool bit_set(const std::array<std::uint8_t, kSpecialBytes>& bits, unsigned n) noexcept {
    return n / 8 < bits.size() && ((bits[n / 8] >> (n % 8)) & 1U) != 0;
}

// The original's distance in galaxy units: the larger axis difference plus half the smaller one.
int distance(int x1, int y1, int x2, int y2) noexcept {
    const int dx = std::abs(x2 - x1);
    const int dy = std::abs(y2 - y1);
    return dy < dx ? dy / 2 + dx : dx / 2 + dy;
}

// Parsecs rounded up.
int parsecs(int units) noexcept {
    return (units + 29) / 30;
}

int base_scan_range(const Empire& e) noexcept {
    int range = 2;
    if (e.scanner_state[0] == 3) {
        range = 4;
    }
    if (e.scanner_state[1] == 3) {
        range = 6;
    }
    if (e.scanner_state[2] == 3) {
        range = 9;
    }
    return range;
}

// The best "scan value" at a ship's position: the largest of (range - parsecs) over the viewer's colonies (range plus
// the range buildings) and ships; 1000 when one is on the same spot, -300 when there is none.
int best_scan_value(const GameState& state, const Empire& viewer_empire, PlayerId viewer, const Ship& target) {
    const int range = base_scan_range(viewer_empire);
    int best = kNoScanner;
    for (const ColonySite& c : state.colonies) {
        if (c.owner != viewer || c.star >= state.galaxy.stars.size()) {
            continue;
        }
        const Star& star = state.galaxy.stars[c.star];
        const int p = parsecs(distance(target.x, target.y, star.x, star.y));
        best = p == 0 ? kSameSpot : std::max(best, range + c.range_bonus - p);
    }
    for (const Ship& s : state.ships) {
        if (s.owner != viewer) {
            continue;
        }
        const int p = parsecs(distance(target.x, target.y, s.x, s.y));
        if (p == 0) {
            best = kSameSpot;
        } else {
            const bool scanner = bit_set(s.specials, kScannerSpecial) && !bit_set(s.damaged, kScannerSpecial);
            best = std::max(best, range - p + (scanner ? 2 : 0));
        }
    }
    return best;
}

// Whether the viewer sees one foreign ship (the original's "hide undetected" pass). Ships of empires 0..8 and
// monsters with a shield compare a stealth value with the best scan value; shieldless monsters are seen when the
// viewer has explored the star they are at.
bool ship_seen(const GameState& state, PlayerId viewer, const Ship& ship, int best) {
    if (ship.owner <= 8 || ship.shield != 0) {
        int stealth = 0;
        if (ship.owner == 8) {
            stealth = -5;
        } else if (ship.owner < 8 && ship.owner < state.empires.size() && state.empires[ship.owner].racial_stealth) {
            stealth = kStealthRacial;
        } else if (ship.mode == kModeTransit) {
            stealth = -static_cast<int>(ship.hull);
        }
        for (const unsigned n : kStealthSpecials) {
            if (bit_set(ship.damaged, n)) {
                stealth += kStealthSpecial;
            }
        }
        return stealth <= best;
    }
    // The original reads the explored bits at the star number stored in the ship, whatever its state; a moving
    // monster (number 500 or more) is therefore never seen this way.
    return ship.star_or_trip < state.galaxy.stars.size() && viewer < kMaxPlayers &&
           ((state.galaxy.stars[ship.star_or_trip].explored_by >> viewer) & 1U) != 0;
}

struct Group {
    std::vector<const Ship*> ships;
};

// Ships of modes 0..2 that share star/trip number, position and owner form a fleet, in table order.
std::vector<Group> group_ships(const GameState& state) {
    std::vector<Group> groups;
    for (const Ship& s : state.ships) {
        const auto same = [&s](const Group& g) {
            const Ship& h = *g.ships.front();
            return h.star_or_trip == s.star_or_trip && h.x == s.x && h.y == s.y && h.owner == s.owner;
        };
        const auto it = std::find_if(groups.begin(), groups.end(), same);
        if (it != groups.end()) {
            it->ships.push_back(&s);
        } else {
            groups.push_back({{&s}});
        }
    }
    return groups;
}

std::optional<std::uint16_t> star_at(const GameState& state, std::uint16_t x, std::uint16_t y) {
    for (std::size_t i = 0; i < state.galaxy.stars.size(); ++i) {
        if (state.galaxy.stars[i].x == x && state.galaxy.stars[i].y == y) {
            return static_cast<std::uint16_t>(i);
        }
    }
    return std::nullopt;
}

// The star a fleet is heading for, or kNoStar: ships in transit (500 + star) or ordered to move (1000 + star).
std::uint16_t heading_for(const GameState& state, const Ship& head) {
    if (head.star_or_trip < kTripBase || head.star_or_trip >= kLineLimit) {
        return kNoStar;
    }
    const std::uint16_t star = head.star_or_trip < kOrderedBase  ? head.star_or_trip - kTripBase
                               : head.star_or_trip < kOrderedEnd ? head.star_or_trip - kOrderedBase
                                                                 : head.star_or_trip;
    return star < state.galaxy.stars.size() ? star : kNoStar;
}

// Whether the viewer sees the movement line of a fleet (docs/re/galaxy-map.md "Movement lines"): always for its own
// fleets; for foreign ones that are not in orbit when the viewer has a colony at the destination or an outpost of
// anybody is there.
bool line_visible(const GameState& state, PlayerId viewer, const Ship& head, std::uint16_t dest) {
    if (head.owner == viewer) {
        return true;
    }
    if (head.mode == 0) {
        return false;
    }
    return std::any_of(state.colonies.begin(), state.colonies.end(),
                       [&](const ColonySite& c) { return c.star == dest && (c.owner == viewer || c.outpost); });
}

std::vector<FleetSight> fleet_sights(const GameState& state, PlayerId viewer, const Empire& me) {
    std::vector<Group> groups = group_ships(state);
    if (!me.omniscient) {
        for (Group& g : groups) {
            if (g.ships.front()->owner == viewer) {
                continue;
            }
            const int best = best_scan_value(state, me, viewer, *g.ships.front());
            std::erase_if(g.ships, [&](const Ship* s) { return !ship_seen(state, viewer, *s, best); });
        }
        std::erase_if(groups, [](const Group& g) { return g.ships.empty(); });
    }
    struct StarSlot {
        std::optional<std::uint8_t> primary_owner;
        std::size_t primary = 0;
        std::uint8_t count = 2;  // the next foreign fleet takes icon slot `count` (2, then 3 for all further ones)
    };
    std::vector<StarSlot> slots(state.galaxy.stars.size());
    const auto spot_of = [](std::uint8_t count) { return count <= 2 ? FleetSpot::star_second : FleetSpot::star_third; };
    std::vector<FleetSight> out;
    for (const Group& g : groups) {
        const Ship& head = *g.ships.front();
        FleetSight f{.owner = head.owner,
                     .picture = head.owner < 8 ? (head.owner < state.empires.size() ? state.empires[head.owner].colour
                                                                                    : std::uint8_t{0})
                                               : head.owner,
                     .x = head.x,
                     .y = head.y,
                     .ships = static_cast<std::uint16_t>(g.ships.size())};
        if (head.mode == kModeTransit) {
            f.spot = FleetSpot::in_transit;
        } else if (head.star_or_trip >= kTripBase) {
            const std::optional<std::uint16_t> here = star_at(state, head.x, head.y);
            if (head.star_or_trip < kOrderedBase || !here) {
                f.spot = FleetSpot::in_transit;
            } else if (head.star_or_trip - kOrderedBase == *here) {
                continue;  // ordered to the star it is at: the original draws no icon of its own (hypothesis)
            } else {
                f.spot = FleetSpot::star_ordered;
                f.star = *here;
            }
        } else if (head.star_or_trip < slots.size()) {
            f.star = head.star_or_trip;
            StarSlot& slot = slots[f.star];
            if (!slot.primary_owner) {
                f.spot = FleetSpot::star_primary;
                slot.primary_owner = head.owner;
                slot.primary = out.size();
            } else if (*slot.primary_owner != viewer && head.owner == viewer) {
                out[slot.primary].spot = spot_of(slot.count);  // the viewer's fleet takes the primary slot
                slot.count = std::min<std::uint8_t>(slot.count + 1, 3);
                f.spot = FleetSpot::star_primary;
                slot.primary_owner = head.owner;
                slot.primary = out.size();
            } else {
                f.spot = spot_of(slot.count);
                slot.count = std::min<std::uint8_t>(slot.count + 1, 3);
            }
        } else {
            continue;  // a star number outside the table: nothing to attach the icon to
        }
        const std::uint16_t dest = heading_for(state, head);
        if (dest != kNoStar && line_visible(state, viewer, head, dest)) {
            f.line_to = dest;
            if (head.star_or_trip < kOrderedBase) {
                f.eta = head.trip_turns_left;
            }
        }
        out.push_back(f);
    }
    return out;
}

}  // namespace

GalaxyView galaxy_view(const GameState& state, PlayerId viewer) {
    GalaxyView v;
    v.viewer = viewer;
    v.width = state.galaxy.width;
    v.height = state.galaxy.height;
    v.stars.reserve(state.galaxy.stars.size());
    const Empire none{};
    const Empire& me = viewer < state.empires.size() ? state.empires[viewer] : none;
    for (const Star& s : state.galaxy.stars) {
        StarSight sight{.x = s.x, .y = s.y, .size = s.size, .spectral = s.spectral, .name = s.name};
        // An owner's colour needs a colony of the viewer or of an empire it has met; otherwise an explored star shows
        // its name in the plain colour (verified with save variants 2026-12-15, issues #74 and #91).
        const std::uint8_t owner = visible_owner(s, me, viewer);
        if (owner < state.empires.size()) {
            sight.name_tone = NameTone::owner;
            sight.owner_colour = state.empires[owner].colour;
        } else if (viewer < kMaxPlayers && ((s.explored_by >> viewer) & 1U) != 0) {
            sight.name_tone = NameTone::plain;
        }
        v.stars.push_back(std::move(sight));
    }
    v.nebulae = state.galaxy.nebulae;
    v.fleets = fleet_sights(state, viewer, me);
    return v;
}

}  // namespace openmoo2::sim
