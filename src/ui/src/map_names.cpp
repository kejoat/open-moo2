// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/map_names.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <iterator>
#include <numeric>
#include <optional>
#include <utility>

namespace openmoo2::ui {
namespace {

// The box around a chosen star reaches from -5 to +5 (+6 below): a name begins behind it.
constexpr std::int32_t kRight = 8, kLeft = 7, kAbove = 6, kBelow = 8;

constexpr std::int32_t kBeside = 14;  // a name so close to the left or right of a star seems to be its name

constexpr std::size_t kPlaces = 20;
// A name with a line stands this much farther: the rings from the nearest to the farthest, and the step along a ring.
constexpr std::int32_t kNearest = 12, kFarthest = 42, kRing = 5, kSlide = 3;
constexpr std::int32_t kLineStart = 6;  // where the line begins: just outside the star

// The places around a star, the best one first: right, left, above, below, then the same moved a little. Above and
// below, a name moves along the star as far as the map's left and right edges ask for.
std::array<render::Rect, kPlaces> places_of(render::Point star, render::Size text, const render::Rect& inside) {
    std::array<render::Rect, kPlaces> out{};
    std::size_t n = 0;
    const std::int32_t level = star.y - text.h / 2;
    const auto beside = [&](std::int32_t dy) {
        out.at(n++) = {star.x + kRight, level + dy, text.w, text.h};
        out.at(n++) = {star.x - kLeft - text.w, level + dy, text.w, text.h};
    };
    const auto over = [&](std::int32_t wanted) {
        const std::int32_t x = std::max(std::min(wanted, inside.x + inside.w - text.w), inside.x);
        out.at(n++) = {x, star.y - kAbove - text.h, text.w, text.h};
        out.at(n++) = {x, star.y + kBelow, text.w, text.h};
    };
    beside(0);
    beside(-4);
    beside(4);
    over(star.x - text.w / 2);
    over(star.x - 4);
    over(star.x + 4 - text.w);
    beside(-8);
    beside(8);
    over(star.x - text.w / 4);
    over(star.x - 3 * text.w / 4);
    return out;
}

// Places farther from the star, the nearest ones first and at each distance above and below before the sides. The box
// slides along in small steps, so that the line finds a way between the other stars. They need a line.
std::vector<render::Rect> far_places_of(render::Point star, render::Size text, const render::Rect& inside) {
    std::vector<render::Rect> out;
    const auto add = [&](std::int32_t x, std::int32_t y) {
        out.push_back({std::max(std::min(x, inside.x + inside.w - text.w), inside.x), y, text.w, text.h});
    };
    for (std::int32_t away = kNearest; away <= kFarthest; away += kRing) {
        const std::int32_t reach = away + text.w / 2;  // how far the box's middle goes to a side
        for (std::int32_t off = 0; off <= reach; off += kSlide) {
            for (const std::int32_t x : {star.x - text.w / 2 + off, star.x - text.w / 2 - off}) {
                add(x, star.y - away - text.h);
                add(x, star.y + away);
            }
        }
        for (std::int32_t off = 0; off <= away; off += kSlide) {
            for (const std::int32_t y : {star.y - text.h / 2 - off, star.y - text.h / 2 + off}) {
                add(star.x + kRight + away, y);
                add(star.x - kLeft - away - text.w, y);
            }
        }
    }
    return out;
}

// The ends of the line from a star to a name farther away.
std::pair<render::Point, render::Point> line_of(render::Point star, const render::Rect& r) {
    const render::Point to{std::clamp(star.x, r.x, r.x + r.w - 1), std::clamp(star.y, r.y, r.y + r.h - 1)};
    const std::int32_t dx = to.x - star.x, dy = to.y - star.y;
    const std::int32_t longer = std::max({std::abs(dx), std::abs(dy), 1});
    return {{star.x + dx * kLineStart / longer, star.y + dy * kLineStart / longer}, to};
}

// True when a point of the line lies in `r`.
bool crosses(render::Point from, render::Point to, const render::Rect& r) {
    const std::int32_t steps = std::max({std::abs(to.x - from.x), std::abs(to.y - from.y), 1});
    for (std::int32_t s = 0; s <= steps; ++s) {
        const std::int32_t x = from.x + (to.x - from.x) * s / steps;
        const std::int32_t y = from.y + (to.y - from.y) * s / steps;
        if (x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h) {
            return true;
        }
    }
    return false;
}

// The names while they are being placed.
class Placer {
public:
    Placer(std::span<const MapNameWish> wishes, std::span<const render::Rect> taken, const render::Rect& inside)
        : wishes_(wishes), taken_(taken), inside_(inside), places_(wishes.size()) {}

    std::vector<MapNamePlace> run() {
        for (std::size_t i = 0; i < wishes_.size(); ++i) {
            if (wishes_[i].texts.empty()) {
                continue;
            }
            const std::size_t bare = wishes_[i].texts.size() - 1;
            if (!put(i, bare)) {
                move_one_aside(i, bare);
            }
        }
        // A star that must have its name: a line to a place farther away, else the place of another name (#524).
        for (std::size_t i = 0; i < wishes_.size(); ++i) {
            if (!wishes_[i].must || wishes_[i].texts.empty() || places_[i].text >= 0) {
                continue;
            }
            const std::size_t bare = wishes_[i].texts.size() - 1;
            if (!put_far(i, bare)) {
                take_place(i, bare);
            }
        }
        for (std::size_t i = 0; i < wishes_.size(); ++i) {
            for (std::int32_t text = 0; text < places_[i].text; ++text) {
                if (put(i, static_cast<std::size_t>(text)) ||
                    (places_[i].linked && put_far(i, static_cast<std::size_t>(text)))) {
                    break;
                }
            }
        }
        return std::move(places_);
    }

private:
    // Inside the map, clear of everything that is not a name, and not where it would seem to name another star.
    [[nodiscard]] bool clear(std::size_t i, const render::Rect& r) const {
        for (std::size_t k = 0; k < wishes_.size(); ++k) {
            const render::Point other = wishes_[k].star;
            if (k != i && overlaps(r, {other.x - kBeside, other.y - kAbove, 2 * kBeside + 1, 2 * kAbove + 1})) {
                return false;
            }
        }
        return r.x >= inside_.x && r.y >= inside_.y && r.x + r.w <= inside_.x + inside_.w &&
               r.y + r.h <= inside_.y + inside_.h &&
               std::ranges::none_of(taken_, [&](const render::Rect& t) { return overlaps(r, t); }) && off_lines(i, r);
    }

    // No line to another name runs through `r`.
    [[nodiscard]] bool off_lines(std::size_t i, const render::Rect& r) const {
        for (std::size_t k = 0; k < places_.size(); ++k) {
            if (k != i && places_[k].linked && crosses(places_[k].from, places_[k].to, r)) {
                return false;
            }
        }
        return true;
    }

    // The line to star `i` crosses no star but its own, no icon and no name (a name of `may_go` does not count).
    [[nodiscard]] bool line_clear(std::size_t i, render::Point from, render::Point to, bool may_go) const {
        const render::Point star = wishes_[i].star;
        const render::Rect itself{star.x, star.y, 1, 1};
        for (const render::Rect& t : taken_) {
            if (!overlaps(t, itself) && crosses(from, to, t)) {
                return false;
            }
        }
        for (std::size_t k = 0; k < places_.size(); ++k) {
            if (k != i && places_[k].text >= 0 && !(may_go && !wishes_[k].must) && crosses(from, to, places_[k].box)) {
                return false;
            }
        }
        return true;
    }

    // Puts a text of star `i` at the first free place farther away.
    bool put_far(std::size_t i, std::size_t text) {
        for (const render::Rect& r : far_places_of(wishes_[i].star, wishes_[i].texts[text], inside_)) {
            const auto [from, to] = line_of(wishes_[i].star, r);
            if (clear(i, r) && !in_the_way(i, r) && line_clear(i, from, to, false)) {
                places_[i] = {static_cast<std::int32_t>(text), r, true, from, to};
                return true;
            }
        }
        return false;
    }

    // Star `i` must have its name: names that need not be there give way, beside the star before farther away. They
    // then look for another place.
    void take_place(std::size_t i, std::size_t text) {
        const render::Point star = wishes_[i].star;
        for (const bool far : {false, true}) {
            std::vector<render::Rect> rects;
            if (far) {
                rects = far_places_of(star, wishes_[i].texts[text], inside_);
            } else {
                std::ranges::copy(places_of(star, wishes_[i].texts[text], inside_), std::back_inserter(rects));
            }
            for (const render::Rect& r : rects) {
                const auto [from, to] = line_of(star, r);
                const auto stays = [&](std::size_t k) {
                    return k != i && places_[k].text >= 0 && wishes_[k].must && overlaps(places_[k].box, r);
                };
                bool blocked = !clear(i, r) || (far && !line_clear(i, from, to, true));
                for (std::size_t k = 0; !blocked && k < places_.size(); ++k) {
                    blocked = stays(k);
                }
                if (blocked) {
                    continue;
                }
                std::vector<std::size_t> gone;
                for (std::size_t k = 0; k < places_.size(); ++k) {
                    if (k != i && places_[k].text >= 0 && !wishes_[k].must &&
                        (overlaps(places_[k].box, r) || (far && crosses(from, to, places_[k].box)))) {
                        places_[k] = {};
                        gone.push_back(k);
                    }
                }
                places_[i] = far ? MapNamePlace{static_cast<std::int32_t>(text), r, true, from, to}
                                 : MapNamePlace{static_cast<std::int32_t>(text), r};
                for (const std::size_t k : gone) {
                    put(k, wishes_[k].texts.size() - 1);
                }
                return;
            }
        }
    }

    // The names of other stars that `r` would touch: none, one, or more than one (= its own number `i`).
    [[nodiscard]] std::optional<std::size_t> in_the_way(std::size_t i, const render::Rect& r) const {
        std::optional<std::size_t> found;
        for (std::size_t k = 0; k < places_.size(); ++k) {
            if (k != i && places_[k].text >= 0 && overlaps(places_[k].box, r)) {
                if (found) {
                    return i;
                }
                found = k;
            }
        }
        return found;
    }

    // Puts a text of star `i` at the first free place; its old place stays when there is none.
    bool put(std::size_t i, std::size_t text) {
        for (const render::Rect& r : places_of(wishes_[i].star, wishes_[i].texts[text], inside_)) {
            if (clear(i, r) && !in_the_way(i, r)) {
                places_[i] = {static_cast<std::int32_t>(text), r};
                return true;
            }
        }
        return false;
    }

    // Star `i` found no room: another single name goes to another place if that helps.
    void move_one_aside(std::size_t i, std::size_t text) {
        for (const render::Rect& r : places_of(wishes_[i].star, wishes_[i].texts[text], inside_)) {
            const auto other = clear(i, r) ? in_the_way(i, r) : std::nullopt;
            if (!other || *other == i) {
                continue;
            }
            places_[i] = {static_cast<std::int32_t>(text), r};
            if (put(*other, static_cast<std::size_t>(places_[*other].text))) {
                return;
            }
            places_[i] = {};
        }
    }

    std::span<const MapNameWish> wishes_;
    std::span<const render::Rect> taken_;
    render::Rect inside_;
    std::vector<MapNamePlace> places_;
};

// What stands near a sign: the rectangles that touch `around`, without the one at `skip`.
std::vector<render::Rect> near(std::span<const render::Rect> all, const render::Rect& around, std::size_t skip) {
    std::vector<render::Rect> out;
    for (std::size_t i = 0; i < all.size(); ++i) {
        if (i != skip && all[i].w > 0 && overlaps(all[i], around)) {
            out.push_back(all[i]);
        }
    }
    return out;
}

bool clear_of(const render::Rect& r, std::span<const render::Rect> from) {
    return std::ranges::none_of(from, [&](const render::Rect& t) { return overlaps(r, t); });
}

bool is_inside(const render::Rect& r, const render::Rect& inside) {
    return r.x >= inside.x && r.y >= inside.y && r.x + r.w <= inside.x + inside.w && r.y + r.h <= inside.y + inside.h;
}

// `r` moved inward until it is whole inside.
render::Rect moved_inside(render::Rect r, const render::Rect& inside) {
    r.x = std::max(std::min(r.x, inside.x + inside.w - r.w), inside.x);
    r.y = std::max(std::min(r.y, inside.y + inside.h - r.h), inside.y);
    return r;
}

// Where a sign may stand (#549): its places that are whole inside, then, for a star that is inside itself, the others
// moved inward, those off the own name first.
std::vector<render::Rect> places_inside(const MapSignWish& wish, std::span<const render::Rect> names,
                                        const render::Rect& inside) {
    std::vector<render::Rect> out, moved;
    for (const render::Rect& r : wish.places) {
        if (is_inside(r, inside)) {
            out.push_back(r);
        } else if (wish.seen) {
            moved.push_back(moved_inside(r, inside));
        }
    }
    if (wish.own < names.size() && names[wish.own].w > 0) {
        std::ranges::stable_partition(moved, [&](const render::Rect& r) { return !overlaps(r, names[wish.own]); });
    }
    out.insert(out.end(), moved.begin(), moved.end());
    return out;
}

// The pixels of `r` that lie on one of `from`.
std::int32_t covered(const render::Rect& r, std::span<const render::Rect> from) {
    std::int32_t pixels = 0;
    for (const render::Rect& t : from) {
        if (overlaps(r, t)) {
            pixels += (std::min(r.x + r.w, t.x + t.w) - std::max(r.x, t.x)) *
                      (std::min(r.y + r.h, t.y + t.h) - std::max(r.y, t.y));
        }
    }
    return pixels;
}

// A sign that stays and finds no free place: its usual one if that is inside, else the place inside that covers the
// fewest pixels of names, its own too, of signs and of stars.
render::Rect crowded_place(const MapSignWish& wish, std::span<const render::Rect> candidates,
                           std::span<const render::Rect> names, std::span<const render::Rect> middles,
                           std::span<const render::Rect> signs, const render::Rect& inside) {
    if (is_inside(wish.places.front(), inside)) {
        return wish.places.front();
    }
    return *std::ranges::min_element(candidates, {}, [&](const render::Rect& r) {
        return covered(r, names) + covered(r, middles) + covered(r, signs);
    });
}

// The order in which signs get their places: those that stay first, among them those whose usual place is inside, so
// that a sign that must give way takes nobody's usual place.
std::vector<std::size_t> signs_order(std::span<const MapSignWish> wishes, const render::Rect& inside) {
    const auto rank = [&](std::size_t w) {
        const MapSignWish& wish = wishes[w];
        return !wish.stays ? 2 : (!wish.places.empty() && is_inside(wish.places.front(), inside) ? 0 : 1);
    };
    std::vector<std::size_t> order(wishes.size());
    std::iota(order.begin(), order.end(), std::size_t{0});
    std::ranges::stable_sort(order, {}, rank);
    return order;
}

// A sign that need not stay and covers a part of its own name moves to a place that is free of every name (#550),
// if there is one. Done after all signs have a place, so no sign that was to be shown gets lost by it.
void leave_own_names(std::span<const MapSignWish> wishes, std::span<const std::vector<render::Rect>> candidates,
                     std::span<const render::Rect> names, std::span<const render::Rect> middles,
                     std::span<const render::Rect> rather_not, std::span<std::optional<render::Rect>> out) {
    for (std::size_t w = 0; w < wishes.size(); ++w) {
        const std::size_t own = wishes[w].own;
        if (wishes[w].stays || !out[w] || own >= names.size() || names[own].w == 0 || !overlaps(*out[w], names[own])) {
            continue;
        }
        const auto free = [&](const render::Rect& r, bool soft) {
            for (std::size_t k = 0; k < middles.size(); ++k) {
                if (k != own && overlaps(r, middles[k])) {
                    return false;
                }
            }
            for (std::size_t k = 0; k < out.size(); ++k) {
                if (k != w && out[k] && overlaps(r, *out[k])) {
                    return false;
                }
            }
            return std::ranges::none_of(names, [&](const render::Rect& t) { return t.w > 0 && overlaps(r, t); }) &&
                   (!soft || clear_of(r, rather_not));
        };
        for (const bool soft : {true, false}) {
            const auto found =
                std::ranges::find_if(candidates[w], [&](const render::Rect& r) { return free(r, soft); });
            if (found != candidates[w].end()) {
                out[w] = *found;
                break;
            }
        }
    }
}

// The smallest rectangle around all places of a wish.
render::Rect around_of(const std::vector<render::Rect>& places) {
    std::int32_t x1 = places.front().x, y1 = places.front().y;
    std::int32_t x2 = x1, y2 = y1;
    for (const render::Rect& r : places) {
        x1 = std::min(x1, r.x);
        y1 = std::min(y1, r.y);
        x2 = std::max(x2, r.x + r.w);
        y2 = std::max(y2, r.y + r.h);
    }
    return {x1, y1, x2 - x1, y2 - y1};
}

}  // namespace

std::vector<std::optional<render::Rect>> place_map_signs(std::span<const MapSignWish> wishes,
                                                         std::span<const render::Rect> names,
                                                         std::span<const render::Rect> middles,
                                                         std::span<const render::Rect> rather_not,
                                                         const render::Rect& inside) {
    std::vector<std::optional<render::Rect>> out(wishes.size());
    std::vector<std::vector<render::Rect>> candidates(wishes.size());
    std::vector<render::Rect> placed;
    for (const std::size_t w : signs_order(wishes, inside)) {
        const MapSignWish& wish = wishes[w];
        if (wish.places.empty()) {
            continue;
        }
        candidates[w] = places_inside(wish, names, inside);
        if (candidates[w].empty()) {
            continue;
        }
        const render::Rect around = around_of(candidates[w]);
        const auto name = near(names, around, wish.own);
        const auto middle = near(middles, around, wish.own);
        const auto soft = near(rather_not, around, rather_not.size());
        const auto signs = near(placed, around, placed.size());
        // From the strictest wish to the least: 3 = clear of everything, 1 = of names and signs only.
        for (int strict = 3; strict >= (wish.stays ? 1 : 2) && !out[w]; --strict) {
            for (const render::Rect& r : candidates[w]) {
                if (clear_of(r, name) && clear_of(r, signs) && (strict < 2 || clear_of(r, middle)) &&
                    (strict < 3 || clear_of(r, soft))) {
                    out[w] = r;
                    break;
                }
            }
        }
        if (!out[w] && wish.stays) {
            out[w] = crowded_place(wish, candidates[w], names, middles, placed, inside);
        }
        if (out[w]) {
            placed.push_back(*out[w]);
        }
    }
    leave_own_names(wishes, candidates, names, middles, rather_not, out);
    return out;
}

std::vector<MapNamePlace> place_map_names(std::span<const MapNameWish> wishes, std::span<const render::Rect> taken,
                                          const render::Rect& inside) {
    return Placer(wishes, taken, inside).run();
}

}  // namespace openmoo2::ui
