// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The random draws the pictures of a fighter attack leave behind (#235, docs/re/original-bugs.md Q8). Invented places.
#include "openmoo2/sim/tactical_fighters.hpp"

#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <fstream>
#include <string>

#include "openmoo2/content/paths.hpp"

using namespace openmoo2::sim;

TEST_CASE("fighters: a beam of more than six pictures flies twice as fast", "[sim][tactical]") {
    const FighterBeam beam{4, 20};
    CHECK(fighter_beam_time(beam, 70).frames == 6);
    CHECK(fighter_beam_time(beam, 80).frames == 3);  // seven at the usual speed
    CHECK(fighter_beam_time(beam, 0).frames == 2);
    CHECK(fighter_beam_time(beam, 0).hit == 0);
    CHECK(fighter_beam_time(beam, 70).hit == 4);
    CHECK(fighter_beam_time(beam, 80).hit == 1);
}

TEST_CASE("fighters: draws stay when a unit's beam is over before the others'", "[sim][tactical]") {
    // Four units at (8, -6), (8, 6), (-8, 6), (-8, -6) round the middle, two pixels up and to the left.
    FighterAttack a{.weapon = 1, .count = 16, .facing = 0, .x = 100, .y = 100, .target_x = 100, .target_y = 100};
    CHECK(fighter_attack_draws(a) == 0);  // all beams last equally long
    // Ranges 77, 89, 89, 77: six, three, three and six pictures. In picture 4 the first beam is at the target (two
    // draws), the second is over, and the third unit ends the pictures.
    a.target_y = 15;
    CHECK(fighter_attack_draws(a) == 2);
    // Ranges 90, 90, 74, 74: the first unit is over and the second already ends the pictures: nothing was drawn.
    a.target_x = 16;
    a.target_y = 100;
    CHECK(fighter_attack_draws(a) == 0);
    // Ranges 74, 74, 90, 90: the last beam is over in picture 3, which is the last one and puts the state back.
    a.target_x = 180;
    CHECK(fighter_attack_draws(a) == 0);
    a.weapon = 0;  // no beam
    a.target_x = 100;
    a.target_y = 15;
    CHECK(fighter_attack_draws(a) == 0);
    a.weapon = 1;
    a.count = 4;  // one unit: its own beam ends the pictures
    CHECK(fighter_attack_draws(a) == 0);
}

namespace {
using Row = std::array<int, 9>;  // weapon, count, facing, odd date, stack x, y, target x, y, draws
// Made-up attacks played by the original's own routine (oracle/fighter_draws_ref.py).
constexpr std::array<Row, 36> kOriginal{{
    {46, 26, 1, 0, 392, 168, 398, 224, 4},  {46, 43, 8, 1, 311, 190, 288, 246, 8},
    {46, 41, 8, 0, 240, 121, 280, 123, 4},  {12, 26, 8, 1, 157, 231, 56, 261, 2},
    {40, 39, 15, 1, 527, 240, 591, 348, 2}, {43, 19, 7, 1, 104, 160, 59, 263, 2},
    {12, 42, 9, 1, 410, 304, 309, 345, 6},  {2, 42, 13, 1, 46, 276, 62, 231, 2},
    {12, 26, 14, 0, 246, 181, 346, 122, 6}, {46, 34, 11, 0, 415, 220, 254, 339, 4},
    {46, 28, 12, 0, 439, 233, 374, 315, 2}, {46, 24, 7, 0, 257, 190, 312, 137, 2},
    {46, 27, 13, 0, 475, 287, 500, 329, 8}, {40, 25, 0, 0, 386, 115, 310, 97, 6},
    {12, 31, 14, 0, 183, 174, 77, 203, 2},  {43, 42, 12, 0, 241, 111, 256, 44, 2},
    {43, 35, 6, 0, 212, 254, 243, 344, 2},  {46, 25, 13, 0, 318, 196, 564, 232, 4},
    {40, 43, 9, 1, 512, 214, 589, 238, 2},  {43, 24, 13, 1, 268, 88, 381, 285, 6},
    {46, 29, 1, 1, 583, 41, 510, 39, 10},   {46, 29, 6, 0, 375, 168, 47, 98, 4},
    {46, 27, 5, 1, 476, 265, 576, 159, 2},  {1, 38, 10, 1, 401, 202, 359, 254, 2},
    {9, 23, 0, 1, 295, 66, 160, 57, 0},     {40, 18, 5, 1, 203, 76, 128, 124, 0},
    {41, 9, 4, 0, 45, 147, 133, 92, 0},     {6, 11, 9, 1, 243, 144, 186, 100, 0},
    {27, 20, 0, 1, 464, 124, 391, 81, 0},   {11, 20, 0, 1, 107, 198, 87, 297, 0},
    {42, 21, 5, 1, 523, 130, 58, 131, 0},   {1, 23, 12, 0, 468, 227, 454, 265, 0},
    {1, 29, 1, 0, 241, 100, 324, 52, 0},    {41, 23, 11, 1, 513, 95, 603, 188, 0},
    {10, 3, 13, 0, 253, 214, 274, 260, 0},  {5, 22, 8, 0, 359, 202, 327, 137, 0},
}};

// The draws for one row of the table above.
int draws_of(const Row& r) {
    return fighter_attack_draws({.weapon = r[0],
                                 .count = r[1],
                                 .facing = r[2],
                                 .odd_date = r[3] != 0,
                                 .x = r[4],
                                 .y = r[5],
                                 .target_x = r[6],
                                 .target_y = r[7]});
}
}  // namespace

TEST_CASE("fighters: the draws left behind are the original's", "[sim][tactical]") {
    for (const Row& r : kOriginal) {
        INFO("weapon " << r[0] << " count " << r[1] << " at " << r[4] << ' ' << r[5]);
        CHECK(draws_of(r) == r[8]);
    }
}

TEST_CASE("fighters: the draws of 1,500 recorded attacks (needs OPENMOO2_FIGHTER_DRAWS)", "[sim][tactical][data]") {
    const std::string path = openmoo2::content::environment_variable("OPENMOO2_FIGHTER_DRAWS");
    if (path.empty()) {
        SKIP("OPENMOO2_FIGHTER_DRAWS is not set");
    }
    std::ifstream in(path);
    int rows = 0;
    for (Row r{}; in >> r[0] >> r[1] >> r[2] >> r[3] >> r[4] >> r[5] >> r[6] >> r[7] >> r[8]; ++rows) {
        INFO("row " << rows);
        CHECK(draws_of(r) == r[8]);
    }
    CHECK(rows > 0);
}
