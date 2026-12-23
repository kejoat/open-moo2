// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/map_names.hpp"

#include <algorithm>
#include <array>
#include <optional>

namespace openmoo2::ui {
namespace {

// The box around a chosen star reaches from -5 to +5 (+6 below): a name begins behind it.
constexpr std::int32_t kRight = 8, kLeft = 7, kAbove = 6, kBelow = 8;

constexpr std::int32_t kBeside = 14;  // a name so close to the left or right of a star seems to be its name

constexpr std::size_t kPlaces = 20;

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
        for (std::size_t i = 0; i < wishes_.size(); ++i) {
            for (std::int32_t text = 0; text < places_[i].text; ++text) {
                if (put(i, static_cast<std::size_t>(text))) {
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
               std::ranges::none_of(taken_, [&](const render::Rect& t) { return overlaps(r, t); });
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

std::vector<std::int32_t> place_map_signs(std::span<const MapSignWish> wishes, std::span<const render::Rect> names,
                                          std::span<const render::Rect> middles,
                                          std::span<const render::Rect> rather_not) {
    std::vector<std::int32_t> out(wishes.size(), -1);
    std::vector<render::Rect> placed;
    for (std::size_t w = 0; w < wishes.size(); ++w) {
        const MapSignWish& wish = wishes[w];
        if (wish.places.empty()) {
            continue;
        }
        const render::Rect around = around_of(wish.places);
        const auto name = near(names, around, wish.own);
        const auto middle = near(middles, around, wish.own);
        const auto soft = near(rather_not, around, rather_not.size());
        const auto signs = near(placed, around, placed.size());
        const auto free = [](const render::Rect& r, const std::vector<render::Rect>& from) {
            return std::ranges::none_of(from, [&](const render::Rect& t) { return overlaps(r, t); });
        };
        // From the strictest wish to the least: 3 = clear of everything, 1 = of names and signs only.
        for (int strict = 3; strict >= (wish.stays ? 1 : 2) && out[w] < 0; --strict) {
            for (std::size_t p = 0; p < wish.places.size(); ++p) {
                const render::Rect& r = wish.places[p];
                if (free(r, name) && free(r, signs) && (strict < 2 || free(r, middle)) &&
                    (strict < 3 || free(r, soft))) {
                    out[w] = static_cast<std::int32_t>(p);
                    break;
                }
            }
        }
        if (out[w] < 0 && wish.stays) {
            out[w] = 0;
        }
        if (out[w] >= 0) {
            placed.push_back(wish.places[static_cast<std::size_t>(out[w])]);
        }
    }
    return out;
}

std::vector<MapNamePlace> place_map_names(std::span<const MapNameWish> wishes, std::span<const render::Rect> taken,
                                          const render::Rect& inside) {
    return Placer(wishes, taken, inside).run();
}

}  // namespace openmoo2::ui
