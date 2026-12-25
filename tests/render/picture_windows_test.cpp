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
        "picture 1600 900\nwindow 100 100 534 60 0\n",    // more than a third of the picture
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

TEST_CASE("own pictures: thousands of altered text files give an error or windows inside the picture",
          "[render][own]") {
    const render::Size size{1600, 900};
    const std::string good = render::write_hall_places(size, {.windows = test::hall_windows(size)});
    std::uint32_t seed = 904;
    const auto next = [&seed](std::uint32_t below) {
        seed = (seed * 1664525U) + 1013904223U;
        return (seed >> 8) % below;
    };
    int read = 0;
    for (int n = 0; n < 5000; ++n) {
        std::string text = good;
        for (std::uint32_t k = next(6); k < 6; ++k) {
            const std::size_t at = next(static_cast<std::uint32_t>(text.size()));
            switch (next(4)) {
                case 0:
                    text[at] = static_cast<char>(next(256));
                    break;
                case 1:
                    text.erase(at, next(40));
                    break;
                case 2:
                    text.insert(at, std::string(1 + next(12), static_cast<char>('0' + next(10))));
                    break;
                default:
                    text.insert(at, text.substr(next(static_cast<std::uint32_t>(text.size())), next(60)));
                    break;
            }
        }
        const auto places = render::parse_hall_places(text, size);
        if (!places) {
            continue;
        }
        ++read;
        const bool inside = std::ranges::all_of(places->windows, [&](const render::PictureWindow& w) {
            return w.x >= 0 && w.y >= 0 && w.x < size.w && w.y < size.h && w.w >= render::kSmallestPictureWindow &&
                   w.h >= render::kSmallestPictureWindow && w.w <= size.w / 3 && w.h <= size.h / 3 &&
                   std::abs(w.lean) <= render::kLargestWindowLean;
        });
        if (!inside || places->windows.size() > render::kMostPictureWindows || places->apart < 0 ||
            places->apart > render::kMostApart) {
            FAIL("altered text " << n << " was taken:\n" << text);
        }
    }
    CHECK(read > 100);  // some changes hit only a comment or a digit
}

TEST_CASE("own pictures: a text file with a UTF-8 mark is read, UTF-16 is named", "[render][own]") {
    const render::Size size{1600, 900};
    const std::string good = render::write_hall_places(size, {.windows = test::hall_windows(size)});
    const auto plain = render::parse_hall_places(good, size);
    const auto marked = render::parse_hall_places("\xEF\xBB\xBF" + good, size);
    REQUIRE(plain);
    REQUIRE(marked);
    CHECK(marked->windows == plain->windows);
    std::string wide = "\xFF\xFE";
    for (const char c : good) {
        wide += c;
        wide += '\0';
    }
    const auto refused = render::parse_hall_places(wide, size);
    REQUIRE_FALSE(refused);
    CHECK(refused.error().find("UTF-16") != std::string::npos);
}
