// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Names on a small star map (#469): they never touch each other, a star or the edge, however crowded the map is.
#include "openmoo2/ui/map_names.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <vector>

using namespace openmoo2;

namespace {

// Numbers that look random and are the same on every computer.
class Numbers {
public:
    explicit Numbers(std::uint32_t seed) : state_(seed) {}
    std::int32_t below(std::int32_t limit) {
        state_ = state_ * 1664525U + 1013904223U;
        return static_cast<std::int32_t>((state_ >> 16) % static_cast<std::uint32_t>(limit));
    }

private:
    std::uint32_t state_;
};

struct Map {
    render::Rect inside{};
    std::vector<ui::MapNameWish> wishes{};
    std::vector<render::Rect> taken{};
};

// `stars` stars on a map, the first `own` of them with names; every third of those also with a leader's name.
Map crowded(std::uint32_t seed, std::int32_t width, std::int32_t stars, std::int32_t own) {
    Numbers next(seed);
    Map m;
    m.inside = {372, 236, width, 167};
    for (std::int32_t i = 0; i < stars; ++i) {
        const render::Point at{m.inside.x + 3 + next.below(width - 6), m.inside.y + 3 + next.below(161)};
        if (i >= own) {
            m.taken.push_back({at.x - 3, at.y - 3, 7, 7});
            continue;
        }
        m.taken.push_back({at.x - 5, at.y - 5, 11, 12});
        ui::MapNameWish wish{.star = at};
        const std::int32_t bare = 20 + next.below(50);
        if (i % 3 == 0) {
            wish.must = true;  // a leader
            wish.texts.push_back({bare + 30 + next.below(50), 10});
        }
        wish.texts.push_back({bare, 10});
        m.wishes.push_back(wish);
    }
    return m;
}

// Checks the rule and returns how many names stand on the map.
int check(const Map& m) {
    const auto places = ui::place_map_names(m.wishes, m.taken, m.inside);
    REQUIRE(places.size() == m.wishes.size());
    int shown = 0;
    int bad = 0;
    for (std::size_t i = 0; i < places.size(); ++i) {
        if (places[i].text < 0) {
            continue;
        }
        ++shown;
        const render::Rect& r = places[i].box;
        const render::Size& size = m.wishes[i].texts.at(static_cast<std::size_t>(places[i].text));
        bad += r.w != size.w || r.h != size.h ? 1 : 0;
        bad += r.x < m.inside.x || r.y < m.inside.y || r.x + r.w > m.inside.x + m.inside.w ||
                       r.y + r.h > m.inside.y + m.inside.h
                   ? 1
                   : 0;
        for (std::size_t k = 0; k < places.size(); ++k) {  // nor right beside the star of another name
            const render::Point other = m.wishes[k].star;
            bad += k != i && ui::overlaps(r, {other.x - 14, other.y - 6, 29, 13}) ? 1 : 0;
        }
        for (const render::Rect& t : m.taken) {
            bad += ui::overlaps(r, t) ? 1 : 0;
        }
        for (std::size_t k = i + 1; k < places.size(); ++k) {
            bad += places[k].text >= 0 && ui::overlaps(r, places[k].box) ? 1 : 0;
        }
        if (places[i].linked) {  // its line runs over no icon, no other star and no name
            CHECK(m.wishes[i].must);
            const render::Point a = places[i].from, b = places[i].to;
            const std::int32_t steps = std::max({std::abs(b.x - a.x), std::abs(b.y - a.y), 1});
            for (std::int32_t s = 0; s <= steps; ++s) {
                const render::Rect dot{a.x + (b.x - a.x) * s / steps, a.y + (b.y - a.y) * s / steps, 1, 1};
                const render::Rect own{m.wishes[i].star.x, m.wishes[i].star.y, 1, 1};
                for (const render::Rect& t : m.taken) {
                    bad += !ui::overlaps(t, own) && ui::overlaps(dot, t) ? 1 : 0;
                }
                for (std::size_t k = 0; k < places.size(); ++k) {
                    bad += k != i && places[k].text >= 0 && ui::overlaps(dot, places[k].box) ? 1 : 0;
                }
            }
        }
    }
    CHECK(bad == 0);
    return shown;
}

}  // namespace

TEST_CASE("map names: a lonely star has its whole name at the right", "[ui][leaders][wide]") {
    const std::vector<ui::MapNameWish> wish{{.star = {500, 300}, .texts = {{80, 10}, {30, 10}}}};
    const render::Rect inside{372, 236, 500, 167};
    const std::vector<render::Rect> star{{495, 295, 11, 12}};
    const auto places = ui::place_map_names(wish, star, inside);
    REQUIRE(places.size() == 1);
    CHECK(places[0] == ui::MapNamePlace{0, {508, 295, 80, 10}});
    // At the right edge it goes to the left, and a name that fits nowhere is left out.
    const std::vector<ui::MapNameWish> edge{{.star = {865, 300}, .texts = {{80, 10}, {30, 10}}}};
    CHECK(ui::place_map_names(edge, {}, inside).at(0).box.x == 865 - 7 - 80);
    const std::vector<ui::MapNameWish> huge{{.star = {500, 300}, .texts = {{600, 10}}}, {.star = {700, 300}}};
    CHECK(ui::place_map_names(huge, {}, inside).at(0).text == -1);
    CHECK(ui::place_map_names(huge, {}, inside).at(1).text == -1);  // no text at all
}

TEST_CASE("map names: a name moves aside for the next star, a long one gets shorter", "[ui][leaders][wide]") {
    // The second star has room at its left only, where the name of the first one would stand.
    const render::Rect inside{0, 0, 200, 40};
    const std::vector<ui::MapNameWish> two{{.star = {60, 20}, .texts = {{60, 10}}},
                                           {.star = {190, 20}, .texts = {{100, 10}}}};
    std::vector<render::Rect> taken{{55, 15, 11, 12}, {185, 15, 11, 12}, {70, 0, 130, 14}, {70, 27, 130, 13}};
    const auto places = ui::place_map_names(two, taken, inside);
    CHECK(places.at(1).text == 0);
    CHECK(places.at(0).text == 0);
    CHECK(places.at(0).box.x < 60);
    const std::vector<ui::MapNameWish> both{{.star = {20, 20}, .texts = {{170, 10}, {40, 10}}},
                                            {.star = {110, 20}, .texts = {{70, 10}}}};
    taken = {{0, 0, 200, 12}, {0, 28, 200, 12}, {105, 15, 11, 12}};
    const auto shorter = ui::place_map_names(both, taken, inside);
    CHECK(shorter.at(0).text == 1);  // its leader has no room
    CHECK(shorter.at(1).text == 0);
}

TEST_CASE("map names: never over each other, a star or the edge on crowded maps", "[ui][leaders][wide]") {
    // The map's width at 854, 960 and 1280 columns (with and without the card); 72 stars are the original's most,
    // 216 the Remake's.
    for (const std::int32_t width : {440, 564, 626, 874}) {
        for (const std::int32_t stars : {20, 72, 144, 216}) {
            int shown = 0;
            for (std::uint32_t seed = 1; seed <= 12; ++seed) {
                CAPTURE(width, stars, seed);
                shown += check(crowded(seed, width, stars, 8));
                check(crowded(seed, width, stars, stars / 2));
                check(crowded(seed, width, stars, stars));
            }
            // A small empire's names: nearly all in the original's galaxies, and still many where 216 stars leave next
            // to no room.
            CAPTURE(width, stars);
            CHECK(shown >= 12 * 8 * (stars <= 72 ? 90 : 35) / 100);
        }
    }
}

// The place a single wish takes, as the index of its places; -1 = none.
int taken_place(const std::vector<ui::MapSignWish>& wishes, const std::vector<render::Rect>& names,
                const std::vector<render::Rect>& middles, const std::vector<render::Rect>& rather_not) {
    const auto chosen = ui::place_map_signs(wishes, names, middles, rather_not, {0, 0, 200, 200});
    for (std::size_t p = 0; chosen.at(0) && p < wishes[0].places.size(); ++p) {
        if (wishes[0].places[p] == *chosen.at(0)) {
            return static_cast<int>(p);
        }
    }
    return -1;
}

TEST_CASE("map signs: a sign takes its usual place, another side of a crowded star, or none", "[ui][access]") {
    const std::vector<render::Rect> places{{10, 20, 9, 9}, {30, 20, 9, 9}, {20, 5, 9, 9}};
    const std::vector<ui::MapSignWish> letter{{.own = 0, .places = places}};
    const std::vector<render::Rect> own_only{{0, 0, 50, 50}, {}};
    // The own star's name and middle do not count, the other star's do.
    CHECK(taken_place(letter, own_only, own_only, {}) == 0);
    const std::vector<render::Rect> other{{}, {0, 22, 15, 10}};
    CHECK(taken_place(letter, other, {}, {}) == 1);
    CHECK(taken_place(letter, {}, other, {}) == 1);
    CHECK(taken_place(letter, {}, {}, {{0, 22, 15, 10}}) == 1);
    // No free side: the letter is left out, a sign that stays takes its usual place.
    const std::vector<render::Rect> everywhere{{}, {0, 0, 50, 50}};
    CHECK(taken_place(letter, everywhere, {}, {}) == -1);
    const std::vector<ui::MapSignWish> owner{{.own = 0, .places = places, .stays = true}};
    CHECK(taken_place(owner, everywhere, {}, {}) == 0);
    // A sign that stays rather covers a star's middle than a name.
    CHECK(taken_place(owner, other, {{}, {0, 0, 50, 50}}, {}) == 1);
}

TEST_CASE("map signs: a class letter leaves its own name free where it can", "[ui][access]") {
    const std::vector<render::Rect> places{{10, 20, 9, 9}, {30, 20, 9, 9}};
    const std::vector<ui::MapSignWish> letter{{.own = 0, .places = places}};
    const std::vector<render::Rect> own{{0, 22, 15, 10}};
    CHECK(taken_place(letter, own, {}, {}) == 1);
    // Both sides on the own name: as before, the usual one.
    CHECK(taken_place(letter, {{0, 0, 50, 50}}, {}, {}) == 0);
}

TEST_CASE("map signs: a sign stands whole inside the map's window", "[ui][access]") {
    const render::Rect window{22, 22, 100, 100};
    // The usual place reaches out of the left edge: another side is taken.
    const std::vector<ui::MapSignWish> owner{{.own = 0, .places = {{18, 50, 9, 9}, {60, 50, 9, 9}}, .stays = true}};
    CHECK(ui::place_map_signs(owner, {}, {}, {}, window).at(0) == render::Rect{60, 50, 9, 9});
    // No side is inside: the usual place moves inward, at every edge.
    const std::vector<ui::MapSignWish> edges{{.own = 0, .places = {{18, 18, 9, 9}}, .stays = true},
                                             {.own = 1, .places = {{120, 120, 9, 9}}, .stays = true}};
    const auto moved = ui::place_map_signs(edges, {}, {}, {}, window);
    CHECK(moved.at(0) == render::Rect{22, 22, 9, 9});
    CHECK(moved.at(1) == render::Rect{113, 113, 9, 9});
    // The star itself is outside the window: its sign does not come in.
    const std::vector<ui::MapSignWish> away{{.own = 0, .places = {{5, 50, 9, 9}}, .stays = true, .seen = false}};
    CHECK_FALSE(ui::place_map_signs(away, {}, {}, {}, window).at(0));
}

TEST_CASE("map signs: never over another star's name, a star, a sign or the edge on crowded maps", "[ui][access]") {
    for (const std::int32_t width : {505, 825, 1145}) {  // the map's window at 640, 960 and 1280 columns
        const render::Rect window{22, 22, width, 400};
        for (std::uint32_t seed = 1; seed <= 12; ++seed) {
            CAPTURE(width, seed);
            Numbers next(seed);
            std::vector<render::Rect> names, middles;
            std::vector<ui::MapSignWish> wishes;
            constexpr std::int32_t kStars = 216;
            for (std::int32_t i = 0; i < kStars; ++i) {
                // Every eighth star lies right at one of the four edges.
                render::Point at{window.x + next.below(width), window.y + next.below(400)};
                if (i % 8 == 0) {
                    const std::int32_t edge = i / 8 % 4;
                    at.x = edge == 0 ? window.x : (edge == 1 ? window.x + width - 1 : at.x);
                    at.y = edge == 2 ? window.y : (edge == 3 ? window.y + 399 : at.y);
                }
                const std::int32_t w = 20 + next.below(30);
                names.push_back({at.x - w / 2, at.y + 7, w, 8});
                middles.push_back({at.x - 4, at.y - 4, 9, 9});
                ui::MapSignWish wish{.own = static_cast<std::size_t>(i), .places = {}, .stays = i % 4 == 0};
                for (const std::int32_t dy : {2, -10}) {
                    wish.places.push_back({at.x - 9, at.y + dy, 7, 9});
                    wish.places.push_back({at.x + 3, at.y + dy, 7, 9});
                }
                wishes.push_back(std::move(wish));
            }
            const auto chosen = ui::place_map_signs(wishes, names, middles, {}, window);
            REQUIRE(chosen.size() == wishes.size());
            std::vector<render::Rect> placed;
            int bad = 0;
            int out = 0;
            int shown = 0;
            for (std::size_t i = 0; i < wishes.size(); ++i) {
                REQUIRE((chosen[i].has_value() || !wishes[i].stays));
                if (!chosen[i]) {
                    continue;
                }
                const render::Rect r = *chosen[i];
                out += r.x < window.x || r.y < window.y || r.x + r.w > window.x + window.w ||
                               r.y + r.h > window.y + window.h
                           ? 1
                           : 0;
                if (wishes[i].stays) {
                    continue;
                }
                ++shown;
                for (std::size_t k = 0; k < wishes.size(); ++k) {
                    bad += k != i && ui::overlaps(r, names[k]) ? 1 : 0;
                    bad += k != i && ui::overlaps(r, middles[k]) ? 1 : 0;
                }
                for (const render::Rect& t : placed) {
                    bad += ui::overlaps(r, t) ? 1 : 0;
                }
                placed.push_back(r);
            }
            CHECK(bad == 0);
            CHECK(out == 0);
            CHECK(shown > kStars / 4);  // most letters still find a side
        }
    }
}

TEST_CASE("map names: a star with a leader gets its name farther away, or takes a place", "[ui][leaders][wide]") {
    const render::Rect inside{0, 0, 200, 100};
    // Icons close above and below the star and at both sides: no place beside it, free room farther up, and a gap for
    // the line.
    const std::vector<render::Rect> taken{{95, 45, 11, 12},  {60, 34, 39, 10}, {102, 34, 40, 10}, {60, 58, 39, 10},
                                          {102, 58, 40, 10}, {78, 45, 14, 12}, {108, 45, 14, 12}};
    std::vector<ui::MapNameWish> wish{{.star = {100, 50}, .texts = {{80, 10}, {30, 10}}}};
    CHECK(ui::place_map_names(wish, taken, inside).at(0).text == -1);  // without a leader as before
    wish[0].must = true;
    const auto places = ui::place_map_names(wish, taken, inside);
    REQUIRE(places.at(0).text >= 0);
    CHECK(places.at(0).linked);
    CHECK(places.at(0).box.y + places.at(0).box.h <= 34);
    check({.inside = inside, .wishes = wish, .taken = taken});

    // Only one place in the whole map: the star with the leader gets it, the other name goes without.
    const render::Rect strip{0, 40, 200, 20};
    const std::vector<ui::MapNameWish> two{{.star = {60, 50}, .texts = {{60, 10}}},
                                           {.star = {150, 50}, .texts = {{60, 10}}, .must = true}};
    const std::vector<render::Rect> full{{55, 45, 11, 12}, {145, 45, 11, 12}, {0, 40, 55, 20}, {158, 40, 42, 20}};
    const auto one = ui::place_map_names(two, full, strip);
    CHECK(one.at(0).text == -1);
    CHECK(one.at(1).text == 0);
    check({.inside = strip, .wishes = two, .taken = full});
}
