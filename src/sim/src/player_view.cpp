// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// What one empire sees of the game (player_view.hpp): the stars with their marks and owners' colours, the fleets it can
// detect with their icons and movement lines, and the data of the map overlays. Read-only on the game state.
#include "openmoo2/sim/player_view.hpp"

#include <algorithm>
#include <cstdlib>
#include <limits>
#include <optional>
#include <tuple>
#include <utility>

#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/map_overlay.hpp"

namespace openmoo2::sim {
namespace {

constexpr int kSpecialPictures = 8;  // fleet pictures: one per colour, then the owners that are no empires

// The empire a star shows as its owner to `viewer` (docs/re/galaxy-map.md "Star names"): the viewer itself when it has
// a colony there, else the empire with the most colonies among those it has met (an all-seeing viewer or one with a
// lore officer: among all; lowest number on a tie), else none. The original recomputes the star's owner byte this way
// before drawing; the byte in the save is not used.
std::uint8_t visible_owner(const Star& star, const Empire& viewer_empire, PlayerId viewer) noexcept {
    const auto counted = [&](std::size_t empire) {
        return empire == viewer || viewer_empire.sees_everything() || ((viewer_empire.known >> empire) & 1U) != 0;
    };
    if (viewer < star.colonies.size() && star.colonies[viewer] > 0) {
        return static_cast<std::uint8_t>(viewer);
    }
    std::uint8_t best = kNoOwner;
    std::uint8_t best_count = 0;
    for (std::size_t empire = 0; empire < star.colonies.size(); ++empire) {
        if (counted(empire) && star.colonies[empire] > best_count) {
            best = static_cast<std::uint8_t>(empire);
            best_count = star.colonies[empire];
        }
    }
    return best;
}

// The same behind the windows of a turn: the owner noted for the star, but his colour needs a colony there of the
// viewer or of an empire he knows by now, whichever it is.
std::uint8_t held_owner(std::uint8_t noted, const Star& star, const Empire& viewer_empire, PlayerId viewer) noexcept {
    if (viewer_empire.sees_everything()) {
        return noted;
    }
    for (std::size_t empire = 0; empire < star.colonies.size(); ++empire) {
        if (star.colonies[empire] > 0 && (empire == viewer || ((viewer_empire.known >> empire) & 1U) != 0)) {
            return noted;
        }
    }
    return kNoOwner;
}

// The small things of a star on the map (docs/re/galaxy-map.md "Star names" and "Marks at a star"). `owner`: the empire
// the star shows as its owner.
void add_star_marks(StarSight& sight, const Star& star, const GameState& state, PlayerId viewer, std::uint8_t owner,
                    bool all_seeing, bool unmet_hidden) {
    if (all_seeing && owner != viewer && !sight.explored) {
        sight.foreign_unexplored = true;
        if (sight.name_tone == NameTone::hidden) {
            sight.name_tone = NameTone::plain;
        }
    }
    sight.outposts_only = star.outposts_only;
    const unsigned known = all_seeing ? state.layout.all_empires() : state.empires[viewer].known | (1U << viewer);
    // The original counts the colonies of all empires; the window of an explored star shows them all, too.
    if (unmet_hidden && !sight.explored) {
        int colonies = 0;
        int outposts = 0;
        for (std::size_t n = 0; n < star.colonies.size(); ++n) {
            colonies += ((known >> n) & 1U) != 0 ? star.colonies[n] : 0;
            outposts += ((known >> n) & 1U) != 0 ? star.outposts[n] : 0;
        }
        sight.outposts_only = outposts > 0 && outposts == colonies;
    }
    for (std::size_t n = 0; n < star.colonies.size() && n < state.empires.size(); ++n) {
        if (star.colonies[n] != 0 && ((known >> n) & 1U) != 0) {
            sight.shares.push_back({.colour = state.empires[n].colour, .colonies = star.colonies[n]});
        }
    }
    // A plain name behind the windows of a turn stays plain, whoever has met the viewer meanwhile; only who knows the
    // whole galaxy by now sees the colours of several empires at once, as in the original.
    if (sight.shares.size() < 2 || (sight.name_tone != NameTone::owner && !all_seeing)) {
        sight.shares.clear();
    }
    if (star.promised_to[viewer] < state.empires.size()) {
        sight.promised_to_colour = state.empires[star.promised_to[viewer]].colour;
    }
    sight.gate_first = sight.explored && ((star.gate_first_empires >> viewer) & 1U) != 0;
    sight.gate_second = sight.explored && ((star.gate_second_empires >> viewer) & 1U) != 0;
}

// ---- Fleets (docs/re/galaxy-map.md "Fleets") ----

constexpr std::uint8_t kModeTransit = 1;
constexpr std::uint16_t kTripBase = 500;      // star_or_trip: 500 + destination star while in transit
constexpr std::uint16_t kOrderedBase = 1000;  // 1000 + destination star when ordered to move
// The original maps only 1000..1071 to a star number (its 72 slots); a larger Remake galaxy maps all of its stars.
constexpr std::size_t kOriginalSlots = 72;
constexpr std::uint16_t kLineLimit = 1500;         // star_or_trip values from here on get no movement line
constexpr std::uint16_t kHiddenGoal = kLineLimit;  // in a view only: the viewer must not know where the ship flies
constexpr int kStealthRacial = 500;
constexpr int kStealthSpecial = 500;
constexpr int kNoScanner = -300;
constexpr int kSameSpot = 1000;
constexpr unsigned kFuelSpecial = 11;                  // half as much range again
constexpr unsigned kScannerSpecial = 5;                // a working special of this number adds 2 to a ship's scan range
constexpr unsigned kStealthSpecials[3] = {31, 6, 23};  // damaged-bit tests of the 1.31 stealth value (see docs)

// Bit `n` of a ship's special or damaged mask.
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

// Parsecs a colony or ship scans, from the three scanner technologies.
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
        if (s.owner != viewer || s.gone) {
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
// monsters that can move compare a stealth value with the best scan value; those that stand guard are seen when the
// viewer has explored the star they are at.
bool ship_seen(const GameState& state, PlayerId viewer, const Ship& ship, int best, const ViewOptions& options) {
    const auto explored = [&] {
        return ship.star_or_trip < state.galaxy.stars.size() && state.layout.empire(viewer) &&
               ((state.galaxy.stars[ship.star_or_trip].explored_by >> viewer) & 1U) != 0;
    };
    if (ship.raids && state.layout.special(ship.owner) && explored()) {
        return true;  // the story speaks of it, so it is there on the map, too (#2928)
    }
    if (!state.layout.from_guardian(ship.owner) || ship.parsecs != 0) {
        int stealth = 0;
        if (state.layout.is(SpecialOwner::invaders, ship.owner)) {
            stealth = -5;
        } else if (state.layout.empire(ship.owner) && ship.owner < state.empires.size() &&
                   state.empires[ship.owner].racial_stealth) {
            stealth = kStealthRacial;
        } else if (ship.mode == kModeTransit) {
            stealth = -static_cast<int>(ship.hull);
        }
        for (const unsigned n : kStealthSpecials) {
            // The original looks at the damaged devices instead of the installed ones: a broken one hides the ship.
            const bool broken = bit_set(ship.damaged, n);
            if (options.cloaked_ships_stay_hidden ? bit_set(ship.specials, n) && !broken : broken) {
                stealth += kStealthSpecial;
            }
        }
        return stealth <= best;
    }
    // The original reads the explored bits at the star number stored in the ship, whatever its state; a moving
    // monster (number 500 or more) is therefore never seen this way.
    return explored();
}

// One fleet of the map.
struct Group {
    std::vector<const Ship*> ships;
};

// Ships of modes 0..2 that share star/trip number, position and owner form a fleet, in table order; one that is gone
// belongs to none.
std::vector<Group> group_ships(const GameState& state) {
    std::vector<Group> groups;
    for (const Ship& s : state.ships) {
        if (s.gone) {
            continue;
        }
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

// The star at exactly this map position.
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
    const auto ordered_end =
        static_cast<std::uint16_t>(kOrderedBase + std::max(kOriginalSlots, state.galaxy.stars.size()));
    const std::uint16_t star = head.star_or_trip < kOrderedBase  ? head.star_or_trip - kTripBase
                               : head.star_or_trip < ordered_end ? head.star_or_trip - kOrderedBase
                                                                 : head.star_or_trip;
    return star < state.galaxy.stars.size() ? star : kNoStar;
}

// Whether the viewer sees the movement line of a fleet (docs/re/galaxy-map.md "Movement lines"): always for its own
// fleets; for foreign ones that are not in orbit when the viewer has a colony at the destination or an outpost of
// anybody is there. `unmet_hidden`: only one the viewer can know of, at an explored star or of an empire he has met.
bool line_visible(const GameState& state, PlayerId viewer, const Ship& head, std::uint16_t dest, bool unmet_hidden) {
    if (head.owner == viewer) {
        return true;
    }
    if (head.mode == 0) {
        return false;
    }
    const Empire none{};
    const Empire& me = viewer < state.empires.size() ? state.empires[viewer] : none;
    const bool explored =
        dest < state.galaxy.stars.size() && ((state.galaxy.stars[dest].explored_by >> viewer) & 1U) != 0;
    const auto told = [&](std::uint8_t owner) {
        return !unmet_hidden || explored || me.sees_everything() || ((me.known >> owner) & 1U) != 0;
    };
    return std::any_of(state.colonies.begin(), state.colonies.end(), [&](const ColonySite& c) {
        return c.star == dest && (c.owner == viewer || (c.outpost && told(c.owner)));
    });
}

// The original orders its icon list with its C library's qsort (a shell sort with the gaps 3 and 1 below 16 elements,
// else a quicksort with median-of-3 / median-of-9 pivots and the smaller part first), by slot number, highest first
// (docs/re/galaxy-map.md "Icon order"). It is not stable, and the icon drawn on top of overlapping slots depends on the
// exact result, so the algorithm is reproduced as it is. `v` is sorted in place; indices stand for the pointers.
class IconSorter {
public:
    explicit IconSorter(std::vector<FleetSight>& v) : v_(v) {}

    void run() {
        std::vector<std::pair<std::size_t, std::size_t>> stack;
        std::size_t base = 0;
        std::size_t n = v_.size();
        for (;;) {
            if (n > 1) {
                if (n < 16) {
                    shell(base, n);
                } else {
                    partition_step(base, n, stack);
                    continue;
                }
            }
            if (stack.empty()) {
                return;
            }
            std::tie(base, n) = stack.back();
            stack.pop_back();
        }
    }

private:
    // Positive when `a` has to move behind `b`: the higher slot number goes first.
    int cmp(std::size_t a, std::size_t b) const { return static_cast<int>(v_[b].spot) - static_cast<int>(v_[a].spot); }
    void swap_ranges(std::size_t a, std::size_t b, std::size_t len) {
        for (std::size_t k = 0; k < len; ++k) {
            std::swap(v_[a + k], v_[b + k]);
        }
    }
    std::size_t median(std::size_t a, std::size_t b, std::size_t c) const {
        if (cmp(a, b) > 0) {
            if (cmp(a, c) > 0) {
                return cmp(b, c) > 0 ? b : c;
            }
            return a;
        }
        if (cmp(a, c) >= 0) {
            return a;
        }
        return cmp(b, c) > 0 ? c : b;
    }
    void shell(std::size_t base, std::size_t n) {
        const std::size_t end = base + n;
        for (std::size_t gap = 3; gap > 0; gap = gap == 3 ? 1 : 0) {
            for (std::size_t p = base + gap; p < end; p += gap) {
                std::size_t e = p;
                while (e > base && cmp(e - gap, e) > 0) {
                    std::swap(v_[e], v_[e - gap]);
                    e -= gap;
                }
            }
        }
    }
    void partition_step(std::size_t& base, std::size_t& n, std::vector<std::pair<std::size_t, std::size_t>>& stack) {
        std::size_t mid = base + (n >> 1);
        if (n > 29) {
            std::size_t first = base;
            std::size_t last = base + n - 1;
            if (n > 42) {
                const std::size_t step = n >> 3;
                first = median(base, base + step, base + 2 * step);
                mid = median(mid - step, mid, mid + step);
                last = median(last - 2 * step, last - step, last);
            }
            mid = median(first, mid, last);
        }
        std::swap(v_[base], v_[mid]);
        const std::size_t pivot = base;  // the pivot stays at the first place while the two sides are sorted out
        std::size_t left = base;
        std::size_t left_equal = base;
        // Indices can run one past the ends, so the right side uses signed ones.
        auto j = static_cast<std::ptrdiff_t>(base + n - 1);
        auto right_equal = j;
        const auto L = [&] { return static_cast<std::ptrdiff_t>(left); };
        for (;;) {
            while (L() <= j) {
                const int r = cmp(left, pivot);
                if (r > 0) {
                    break;
                }
                if (r == 0) {
                    std::swap(v_[left], v_[left_equal]);
                    ++left_equal;
                }
                ++left;
            }
            while (L() <= j) {
                const int r = cmp(static_cast<std::size_t>(j), pivot);
                if (r < 0) {
                    break;
                }
                if (r == 0) {
                    std::swap(v_[static_cast<std::size_t>(j)], v_[static_cast<std::size_t>(right_equal)]);
                    --right_equal;
                }
                --j;
            }
            if (L() > j) {
                break;
            }
            std::swap(v_[left], v_[static_cast<std::size_t>(j)]);
            ++left;
            --j;
        }
        const std::size_t end = base + n;
        const std::size_t left_run = std::min(left_equal - base, left - left_equal);
        swap_ranges(base, left - left_run, left_run);
        // Equal elements collected on the right side move to the end the same way.
        const auto right_len = static_cast<std::size_t>(right_equal - j);
        const auto after_equal = static_cast<std::size_t>(static_cast<std::ptrdiff_t>(end) - right_equal - 1);
        const std::size_t k = std::min(right_len, after_equal);
        swap_ranges(left, end - k, k);
        const std::size_t left_size = left - left_equal;
        const std::size_t right_base = end - right_len;
        if (right_len >= left_size) {
            stack.emplace_back(right_base, right_len);
            n = left_size;
        } else if (left_size <= 1) {
            n = 0;
        } else {
            stack.emplace_back(base, left_size);
            base = right_base;
            n = right_len;
        }
    }

    std::vector<FleetSight>& v_;
};

// The tooltip's counts: every ship of the head's owner at the head's position (the original walks the whole ship table,
// without the visibility test). `counted`: the repair leaves out what the viewer does not see. Ships with orders are a
// fleet of their own but stand here, too, so the ships of the head's fleet alone would be too few.
template <class Counted>
FleetCounts fleet_counts(const GameState& state, const Ship& head, Counted counted) {
    FleetCounts c;
    for (const Ship& s : state.ships) {
        if (s.gone || s.owner != head.owner || s.x != head.x || s.y != head.y || !counted(s)) {
            continue;
        }
        switch (s.kind) {
            case 0:
                ++c.by_hull[std::min<std::size_t>(s.hull, c.by_hull.size() - 1)];
                break;
            case 1:
                ++c.colony_ships;
                break;
            case 2:
                ++c.transports;
                break;
            case 4:
                ++c.outpost_ships;
                break;
            default:
                break;
        }
    }
    return c;
}

// The fleets the viewer sees, each with its icon place at or between the stars, its destination and arrival time.
std::vector<FleetSight> fleet_sights(const GameState& state, PlayerId viewer, const Empire& me,
                                     const ViewOptions& options) {
    std::vector<Group> groups = group_ships(state);
    // Foreign ships that stay undetected are dropped from their fleets.
    if (!me.all_seeing) {
        for (Group& g : groups) {
            if (g.ships.front()->owner == viewer) {
                continue;
            }
            if (options.held && options.held->ships) {
                std::erase_if(g.ships, [&seen = *options.held->ships](const Ship* s) {
                    return !std::ranges::binary_search(seen, s->slot);
                });
                continue;
            }
            const int best = best_scan_value(state, me, viewer, *g.ships.front());
            std::erase_if(g.ships, [&](const Ship* s) { return !ship_seen(state, viewer, *s, best, options); });
        }
        std::erase_if(groups, [](const Group& g) { return g.ships.empty(); });
    }
    struct StarSlot {
        std::optional<std::uint8_t> primary_owner;
        std::size_t primary = 0;
        std::uint8_t count = 2;  // the next foreign fleet takes icon slot `count` (2, then 3 for all further ones)
    };
    // At each star the first fleet takes the primary icon place; the viewer's own takes it over from a foreign one.
    std::vector<StarSlot> slots(state.galaxy.stars.size());
    const auto spot_of = [](std::uint8_t count) { return count <= 2 ? FleetSpot::star_second : FleetSpot::star_third; };
    std::vector<FleetSight> out;
    for (const Group& g : groups) {
        const Ship& head = *g.ships.front();
        const bool all = !options.count_seen_ships || me.all_seeing || head.owner == viewer;
        const int best = all ? 0 : best_scan_value(state, me, viewer, head);
        const auto counted = [&](const Ship& s) { return all || ship_seen(state, viewer, s, best, options); };
        FleetSight f{
            .owner = head.owner,
            .picture = !state.layout.special(head.owner)
                           ? (head.owner < state.empires.size() ? colour_picture(state.empires[head.owner].colour)
                                                                : std::uint8_t{0})
                           : static_cast<std::uint8_t>(kSpecialPictures + state.layout.special_index(head.owner)),
            .x = head.x,
            .y = head.y,
            .ships = static_cast<std::uint16_t>(g.ships.size()),
            .counts = fleet_counts(state, head, counted),
            .head_name = head.name};
        for (const Ship* member : g.ships) {
            f.members.push_back(static_cast<std::uint16_t>(member - state.ships.data()));
        }
        if (head.owner == viewer && viewer < state.empires.size()) {
            f.range = std::numeric_limits<std::uint16_t>::max();
            for (const Ship* member : g.ships) {
                f.range = std::min(f.range, ship_range_parsecs(state.empires[viewer], *member));
            }
        }
        if (head.mode == kModeTransit) {
            f.spot = FleetSpot::in_transit;
            f.goal_hidden = head.star_or_trip == kHiddenGoal;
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
        if (dest != kNoStar) {
            f.route_to = dest;
            if (head.star_or_trip < kOrderedBase) {
                f.route_eta = head.trip_turns_left;
            } else if (head.owner == viewer) {
                f.order_eta = head.trip_turns_left;
            }
            if (line_visible(state, viewer, head, dest, options.unmet_hidden)) {
                f.line_to = f.route_to;
                f.eta = f.route_eta;
            }
        }
        out.push_back(f);
    }
    // Only a list with an icon in transit is sorted (by the original's own, unstable sort).
    if (std::any_of(out.begin(), out.end(), [](const FleetSight& f) { return f.spot == FleetSpot::in_transit; })) {
        sort_icons(out);
    }
    return out;
}

}  // namespace

void sort_icons(std::vector<FleetSight>& fleets) {
    IconSorter(fleets).run();
}

void fill_system_fleets(StarSystemView& view, const GalaxyView& galaxy) {
    view.fleets.clear();
    // When any fleet is on its way, the original sorts its icon list by slot number, highest first (a C qsort; ties
    // seen in list order, verified with 14 icons): the strip follows that list.
    std::vector<const FleetSight*> list;
    for (const FleetSight& f : galaxy.fleets) {
        list.push_back(&f);
    }
    const bool travelling =
        std::any_of(list.begin(), list.end(), [](const FleetSight* f) { return f->spot == FleetSpot::in_transit; });
    if (travelling) {
        std::stable_sort(list.begin(), list.end(),
                         [](const FleetSight* a, const FleetSight* b) { return a->spot > b->spot; });
    }
    for (const FleetSight* f : list) {
        const bool at_star =
            f->spot == FleetSpot::star_primary || f->spot == FleetSpot::star_second || f->spot == FleetSpot::star_third;
        if (at_star && f->star == view.star && galaxy.layout.special_index(f->owner) < kSpecialOwners) {
            view.fleets.push_back(
                {.owner = f->owner, .picture = f->picture, .counts = f->counts, .head_name = f->head_name});
        }
    }
}

ViewOptions view_options_from(const std::vector<std::string>& enabled) {
    ViewOptions o;
    const auto on = [&](std::string_view id) { return std::ranges::find(enabled, id) != enabled.end(); };
    o.cloaked_ships_stay_hidden = on("opt.view.cloaked_ships_stay_hidden");
    o.count_seen_ships = on("fix.ui.hidden_ship_counts");
    o.name_unseen_guards = on("fix.ui.unseen_guard");
    o.owners_at_brown_stars = on("fix.ui.star_and_planet_icons");
    o.planet_numbers = on("fix.ui.planet_numbers");
    o.left_over_production = on("fix.colony.bought_item_locked");
    o.blackout_stops_turns = on("fix.ui.build_time");
    o.whole_net = on("fix.popup.colony_numbers");
    return o;
}

namespace {

// The game with the ordered ships of others back in orbit at the star where they stand, with those they have scrapped
// or unloaded in this turn, and without the goals of those that can be sent elsewhere on their way; nullopt = there are
// none.
std::optional<GameState> without_orders_of_others(const GameState& state, PlayerId viewer) {
    const auto ordered = [viewer](const Ship& s) {
        return s.owner != viewer && s.mode != kModeTransit && s.star_or_trip >= kOrderedBase;
    };
    const auto open = [viewer](const Ship& s) { return s.owner != viewer && s.open_goal; };
    const auto gone = [viewer](const Ship& s) { return s.owner != viewer && s.gone; };
    if (std::ranges::none_of(state.ships, [&](const Ship& s) { return ordered(s) || open(s) || gone(s); })) {
        return std::nullopt;
    }
    GameState out = state;
    for (Ship& s : out.ships) {
        s.gone = s.gone && s.owner == viewer;
        if (open(s)) {  // also when it has got a new goal in this turn
            s.mode = kModeTransit;
            s.star_or_trip = kHiddenGoal;
            s.trip_turns_left = 0;
            continue;
        }
        if (const auto here = ordered(s) ? star_at(state, s.x, s.y) : std::nullopt) {
            s.mode = 0;
            s.star_or_trip = *here;
            s.trip_turns_left = 0;
        }
    }
    return out;
}

}  // namespace

GalaxyView galaxy_view(const GameState& state, PlayerId viewer, const ViewOptions& options) {
    if (options.orders_of_others_hidden) {
        if (const auto shown = without_orders_of_others(state, viewer)) {
            ViewOptions rest = options;
            rest.orders_of_others_hidden = false;
            return galaxy_view(*shown, viewer, rest);
        }
    }
    OPENMOO2_LOG_TRACE("sim", "galaxy view of empire {}: {} stars, {} ships", viewer, state.galaxy.stars.size(),
                       state.ships.size());
    GalaxyView v;
    v.layout = state.layout;
    v.viewer = viewer;
    v.width = state.galaxy.width;
    v.height = state.galaxy.height;
    v.stardate_x10 = state.stardate_x10;
    v.date_shift = options.date_shift;
    v.hyperspace_flux = state.hyperspace_flux;
    v.stars.reserve(state.galaxy.stars.size());
    const Empire none{};
    const Empire& me = viewer < state.empires.size() ? state.empires[viewer] : none;
    const bool is_empire = state.layout.empire(viewer);
    for (const Star& s : state.galaxy.stars) {
        StarSight sight{.x = s.x, .y = s.y, .size = s.size, .spectral = s.spectral, .name = s.name};
        // An owner's colour needs a colony of the viewer or of an empire it has met; otherwise an explored star shows
        // its name in the plain colour (verified with save variants 2026-12-15, issues #74 and #91).
        sight.explored = is_empire && ((s.explored_by >> viewer) & 1U) != 0;
        if (s.wormhole < state.galaxy.stars.size() && (sight.explored || me.sees_everything())) {
            sight.wormhole_to = s.wormhole;
        }
        if (is_empire && s.relocation[viewer] < state.galaxy.stars.size()) {
            sight.relocation_to = s.relocation[viewer];
        }
        const std::size_t number = v.stars.size();
        const std::uint8_t owner = options.held && number < options.held->owners.size()
                                       ? held_owner(options.held->owners[number], s, me, viewer)
                                       : visible_owner(s, me, viewer);
        if (owner < state.empires.size()) {
            sight.name_tone = NameTone::owner;
            sight.owner_colour = state.empires[owner].colour;
        } else if (is_empire && ((s.explored_by >> viewer) & 1U) != 0) {
            sight.name_tone = NameTone::plain;
        }
        if (is_empire && viewer < state.empires.size()) {
            // A hired officer with the lore skill (+0xE75) sees as much as the all-seeing byte (+0x8BA), #286.
            add_star_marks(sight, s, state, viewer, owner, me.sees_everything(), options.unmet_hidden);
        }
        v.stars.push_back(std::move(sight));
    }
    v.nebulae = state.galaxy.nebulae;
    v.fleets = fleet_sights(state, viewer, me, options);
    return v;
}

}  // namespace openmoo2::sim

// ---- Overlays (#170) ----

namespace openmoo2::sim {

int scan_range_parsecs(const Empire& empire) noexcept {
    return base_scan_range(empire);
}

std::uint16_t ship_range_parsecs(const Empire& empire, const Ship& ship) noexcept {
    const int range = empire.fuel_range;
    return static_cast<std::uint16_t>(bit_set(ship.specials, kFuelSpecial) ? (range * 3 + 1) / 2 : range);
}

std::vector<Arrival> own_arrivals(const GalaxyView& view) {
    std::vector<Arrival> out;
    for (const FleetSight& f : view.fleets) {
        if (f.owner != view.viewer || f.line_to == kNoStar || f.eta < 0) {
            continue;
        }
        const auto it = std::find_if(out.begin(), out.end(), [&](const Arrival& a) { return a.star == f.line_to; });
        if (it == out.end()) {
            out.push_back({.star = f.line_to, .turns = f.eta, .ships = f.ships});
        } else {
            it->turns = std::min(it->turns, f.eta);
            it->ships = static_cast<std::uint16_t>(it->ships + f.ships);
        }
    }
    std::sort(out.begin(), out.end(), [](const Arrival& a, const Arrival& b) { return a.star < b.star; });
    return out;
}

std::vector<HeldStar> held_stars(const GalaxyView& view) {
    std::vector<HeldStar> out;
    for (std::size_t i = 0; i < view.stars.size(); ++i) {
        const StarSight& star = view.stars[i];
        if (star.name_tone == NameTone::owner && star.spectral != StarClass::black_hole) {  // those have no name
            out.push_back({.star = static_cast<std::uint16_t>(i), .colour = star.owner_colour});
        }
    }
    return out;
}

MapOverlayView map_overlay_view(const GameState& state, const GalaxyView& view) {
    OPENMOO2_LOG_TRACE("sim", "map overlay of empire {}", view.viewer);
    MapOverlayView out;
    out.stars.assign(view.stars.size(), {});
    const Empire none{};
    const Empire& me = view.viewer < state.empires.size() ? state.empires[view.viewer] : none;
    if (view.viewer < state.empires.size()) {
        out.viewer_colour = me.colour;
    }
    const int range = base_scan_range(me);
    for (const ColonySite& c : state.colonies) {
        if (c.owner != view.viewer || c.star >= out.stars.size()) {
            continue;
        }
        StarOverlay& s = out.stars[c.star];
        std::uint8_t& count = c.outpost ? s.own_outposts : s.own_colonies;
        count = static_cast<std::uint8_t>(std::min(255, count + 1));
        s.scan_units = std::max<std::uint16_t>(s.scan_units,
                                               static_cast<std::uint16_t>((range + c.range_bonus) * kUnitsPerParsec));
    }
    out.arrivals = own_arrivals(view);
    out.ship_range = me.fuel_range;
    // Supply stars: a colony of the viewer or of an ally.
    const auto supplies = [&](const Star& star) {
        for (std::size_t n = 0; n < star.colonies.size(); ++n) {
            if (star.colonies[n] > 0 && (n == view.viewer || ((me.allies >> n) & 1U) != 0)) {
                return true;
            }
        }
        return false;
    };
    for (std::size_t i = 0; i < state.galaxy.stars.size(); ++i) {
        if (supplies(state.galaxy.stars[i])) {
            out.supply.push_back(static_cast<std::uint16_t>(i));
        }
    }
    return out;
}

std::optional<std::size_t> fleet_at_star(const GalaxyView& view, std::size_t star, std::uint8_t owner) noexcept {
    for (std::size_t i = 0; i < view.fleets.size(); ++i) {
        const FleetSight& f = view.fleets[i];
        const bool in_orbit =
            f.spot == FleetSpot::star_primary || f.spot == FleetSpot::star_second || f.spot == FleetSpot::star_third;
        if (in_orbit && f.star == star && f.owner == owner) {
            return i;
        }
    }
    return std::nullopt;
}

std::optional<std::size_t> fleet_of_ship(const GalaxyView& view, std::uint16_t ship) noexcept {
    for (std::size_t i = 0; i < view.fleets.size(); ++i) {
        if (std::ranges::find(view.fleets[i].members, ship) != view.fleets[i].members.end()) {
            return i;
        }
    }
    return std::nullopt;
}

}  // namespace openmoo2::sim
