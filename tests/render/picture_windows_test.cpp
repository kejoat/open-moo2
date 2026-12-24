// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The round windows of a painted hall (#904): found in a made-up painting, written, read back, and what a broken file
// does.
#include "openmoo2/render/picture_windows.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <string>
#include <vector>

#include "../made_up_hall.hpp"

using namespace openmoo2;

TEST_CASE("own pictures: the windows of a painted hall are found in the order of the seats", "[render][own]") {
    for (const render::Size size : {render::Size{1600, 900}, render::Size{1867, 800}, render::Size{2400, 675}}) {
        INFO(size.w << "x" << size.h);
        const std::vector<render::PictureWindow> there = test::hall_windows(size);
        const std::vector<render::PictureWindow> found = render::find_picture_windows(test::painted_hall(size, there));
        REQUIRE(found.size() == 12);
        for (std::size_t i = 0; i < found.size(); ++i) {
            INFO("window " << i << ": " << found[i].x << "," << found[i].y << " " << found[i].w << "x" << found[i].h
                           << " lean " << found[i].lean);
            CHECK(std::abs(found[i].x - there[i].x) <= 1);
            CHECK(std::abs(found[i].y - there[i].y) <= 1);
            CHECK(std::abs(found[i].w - there[i].w) <= 3);
            CHECK(std::abs(found[i].h - there[i].h) <= 3);
            CHECK(std::abs(found[i].lean - there[i].lean) <= 25);
        }
    }
}

TEST_CASE("own pictures: a wall without windows and a broken picture have none", "[render][own]") {
    CHECK(render::find_picture_windows(test::painted_hall({640, 360}, {})).empty());
    CHECK(render::find_picture_windows({}).empty());
    formats::RgbImage cut = test::painted_hall({640, 360}, {});
    cut.rgb.resize(1000);
    CHECK(render::find_picture_windows(cut).empty());
    // A dark rectangle is no window.
    formats::RgbImage door = test::painted_hall({640, 360}, {});
    for (std::int32_t y = 100; y < 180; ++y) {
        for (std::int32_t x = 100; x < 160; ++x) {
            test::set_pixel(door, x, y, 36, 36, 38);
        }
    }
    CHECK(render::find_picture_windows(door).empty());
}

TEST_CASE("own pictures: the text file of the windows goes there and back", "[render][own]") {
    const render::Size size{1600, 900};
    const std::vector<render::PictureWindow> there = test::hall_windows(size);
    const std::string text = render::write_hall_places(size, {.windows = there});
    auto back = render::parse_hall_places(text, size);
    INFO((back ? std::string{} : back.error()));
    REQUIRE(back);
    CHECK(back->windows == there);
    // Line ends of Windows, empty lines and comments change nothing.
    std::string other = "\r\n";
    for (const char c : text) {
        other += c == '\n' ? std::string{"\r\n  \r\n"} : std::string(1, c);
    }
    back = render::parse_hall_places(other, size);
    REQUIRE(back);
    CHECK(back->windows == there);
}

TEST_CASE("own pictures: the text file says how far apart the candidates stand", "[render][own]") {
    CHECK(render::parse_hall_places("picture 10 10\n", {10, 10})->apart == render::HallPlaces{}.apart);
    CHECK(render::parse_hall_places("candidates 0\n", {10, 10})->apart == 0);
    const auto back =
        render::parse_hall_places(render::write_hall_places({10, 10}, {.windows = {}, .apart = 20}), {10, 10});
    REQUIRE(back);
    CHECK(back->apart == 20);
}

TEST_CASE("own pictures: every number of the text file is checked", "[render][own]") {
    const render::Size size{1600, 900};
    const auto error = [&](const std::string& text) {
        const auto read = render::parse_hall_places(text, size);
        return read ? std::string{} : read.error();
    };
    CHECK(error("picture 1600 900\nwindow 100 100 50 60 0\n").empty());
    CHECK(error("").empty());  // no windows; the caller wants more
    const std::vector<std::string> bad{
        "picture 1600 901\n",                                      // another picture
        "picture 1600 900\npicture 1600 900\n",                    // twice
        "window 100 100 50 60 0\n",                                // before the size
        "picture 1600 900\nwindow 100 100 50 60\n",                // a number is missing
        "picture 1600 900\nwindow 100 100 50 60 0 1\n",            // one too many
        "picture 1600 900\nwindow 100 100 50 6x 0\n",              // no number
        "picture 1600 900\nwindow 100 100 50 99999999999999 0\n",  // too large for a number
        "picture 1600 900\nwindow -1 100 50 60 0\n",               // outside
        "picture 1600 900\nwindow 1600 100 50 60 0\n",
        "picture 1600 900\nwindow 100 100 0 60 0\n",      // no size
        "picture 1600 900\nwindow 100 100 1601 60 0\n",   // larger than the picture
        "picture 1600 900\nwindow 100 100 50 60 1000\n",  // a line, no ellipse
        "picture 1600 900\nseat 100 100 50 60 0\n",       // another word
        "candidates 111\n",                               // out of the screen
        "candidates -1\n",
        "candidates\n",
    };
    for (const std::string& text : bad) {
        INFO(text);
        CHECK(error(text).starts_with("line "));
    }
    std::string many = "picture 1600 900\n";
    for (std::size_t i = 0; i <= render::kMostPictureWindows; ++i) {
        many += "window 100 100 50 60 0\n";
    }
    CHECK(error(many).find("one too many") != std::string::npos);
    CHECK(error(std::string(render::kLargestWindowFile + 1, '#')).find("bytes") != std::string::npos);
}
