// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The pictures of a mod as its file is read (#2945): names, heads, sizes, damaged files and the limits, and that their
// size is known before anything is unpacked. All pictures are made up here.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <random>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../formats/gfx_builder.hpp"
#include "../made_up_png.hpp"
#include "mod_support.hpp"
#include "openmoo2/formats/own_picture.hpp"

using namespace openmoo2;
using test::mod_files;

namespace {

std::string text(const std::vector<std::uint8_t>& bytes) {
    return {bytes.begin(), bytes.end()};
}
// A PNG of one colour.
std::string png(std::uint32_t w, std::uint32_t h, std::uint8_t red = 0) {
    test::MadePng out{.width = w, .height = h};
    for (std::size_t i = 0; i < std::size_t{w} * h; ++i) {
        out.pixels.insert(out.pixels.end(), {red, 0, 0, 255});
    }
    return text(test::png_file(out));
}

// Data in which PICS.LBX has still pictures of `w` x `h` with the numbers 0 to 9, a button at 10 and one that is never
// shown at 11. Counts how often it was asked.
struct Book {
    std::uint16_t w = 4, h = 3;
    int asked = 0;
    bool held = false;
    formats::FindPicture find =
        [this](std::string_view archive,
               std::size_t number) -> Expected<std::shared_ptr<const formats::PictureSlot>, formats::PictureProblem> {
        ++asked;
        if (held || archive != "PICS.LBX" || number > 9) {
            return Unexpected{formats::PictureProblem{.en = held ? "held" : "nothing there",
                                                      .de = "nichts da",
                                                      .held = held,
                                                      .later = number == 10 || number == 11}};
        }
        auto slot = std::make_shared<formats::PictureSlot>();
        slot->entry = test::make_picture(w, h, {test::RleFrame(0).done()});
        slot->picture = *formats::parse_picture(slot->entry);
        slot->ways.emplace_back();
        slot->ways.front()[1] = {63, 0, 0};
        return std::shared_ptr<const formats::PictureSlot>{std::move(slot)};
    };
};

mods::ReadMod read(const test::ModFiles& more, const formats::FindPicture& find = {}, bool whole = false) {
    test::ModFiles files = mod_files("test.pictures", "");
    files.insert(files.end(), more.begin(), more.end());
    const auto archive = package::Archive::read_bytes(mods::mod_format(), test::mod_bytes(files), "test");
    REQUIRE(archive);
    return mods::read_mod(**archive, *test::shipped_rules().numbers, test::shipped_limits(), whole, find);
}
// The one sentence about a mod that is refused.
std::string mistake(const mods::ReadMod& read) {
    CHECK_FALSE(read.mod);
    for (const package::Problem& p : read.problems) {
        if (!p.warning) {
            CHECK_FALSE(p.text.de.empty());
            return p.sentence(Language::english);
        }
    }
    return {};
}
bool says(std::string_view all, std::string_view part) {
    return all.find(part) != std::string_view::npos;
}

}  // namespace

TEST_CASE("mod picture: a PNG of the right size and colours becomes an entry (#2945)", "[mods][pictures]") {
    Book book;
    const auto out = read({{"pictures/pics/7.png", png(4, 3, 255)}}, book.find);
    REQUIRE(out.mod);
    CHECK(out.problems.empty());
    REQUIRE(out.mod->pictures.size() == 1);
    const mods::ModPicture& p = out.mod->pictures.front();
    CHECK(p.archive == "PICS.LBX");
    CHECK(p.number == 7);
    CHECK(p.file == "pictures/pics/7.png");
    REQUIRE(p.entry);
    const auto picture = formats::parse_picture(*p.entry);
    REQUIRE(picture);
    CHECK(formats::decode_frame(*p.entry, *picture, 0)->pixels == std::vector<std::uint8_t>(12, 1));
    // What is only shown is no part of what a save says about the mod.
    CHECK(out.mod->content == read({}, book.find).mod->content);
    CHECK(out.mod->carried.empty());
}

TEST_CASE("mod picture: what does not fit refuses the mod with its reason (#2945)", "[mods][pictures]") {
    Book book;
    const auto why = [&](const std::string& name, const std::string& bytes) {
        return mistake(read({{"pictures/" + name, bytes}}, book.find));
    };
    CHECK(says(why("pics/7.png", png(3, 4)),
               "pictures/pics/7.png: the picture has 3 x 4 dots, the one it replaces has 4 x 3"));
    CHECK(says(why("pics/7.png", png(4, 3, 99)), "dot 0,0 has the colour #630000"));
    CHECK(says(why("pics/12.png", png(4, 3)), "nothing there"));
    CHECK(says(why("none/1.png", png(4, 3)), "nothing there"));
    CHECK(says(why("pics/7.png", "{}"), "it must be a PNG"));
    CHECK(says(why("pics/7.png", std::string(100, 'x')), "it must be a PNG"));
    const std::string good = png(4, 3, 255);
    CHECK(says(why("pics/7.png", good.substr(0, good.size() - 20)), "it must be a PNG"));
    CHECK(says(
        why("pics/7.png",
            text(test::png_file({.width = 4, .height = 3, .depth = 16, .pixels = std::vector<std::uint8_t>(96, 0)}))),
        "depth 16"));
    book.held = true;  // the data cannot be read now: no fault of the mod
    const auto held = read({{"pictures/pics/7.png", good}}, book.find);
    CHECK_FALSE(held.mod);
    CHECK(held.problems.front().held);
}

TEST_CASE("mod picture: what a later version can use is only told (#2945)", "[mods][pictures]") {
    Book book;
    for (const char* name : {"pics/10.png", "pics/11.png", "pics/7-2.png", "pics/own.png", "pics/007.png",
                             "pics/99999999999999999999.png"}) {
        INFO(name);
        const auto out = read({{std::string{"pictures/"} + name, png(4, 3)}}, book.find);
        REQUIRE(out.mod);
        CHECK(out.mod->pictures.empty());
        REQUIRE(out.problems.size() == 1);
        CHECK(out.problems.front().warning);
        CHECK(says(out.problems.front().sentence(Language::english), ": the file is left out"));
        CHECK(says(out.problems.front().sentence(Language::german), "Die Datei bleibt weg"));
    }
}

TEST_CASE("mod picture: a size that does not fit is refused before the picture is unpacked (#2945)",
          "[mods][pictures]") {
    Book book;
    // Heads that promise 8192 x 8192 dots with nothing behind them, and with something that is no picture.
    for (const std::string& bytes : {text(test::png_file({.width = 8192, .height = 8192})), png(4, 3).substr(0, 24)}) {
        const auto out = read({{"pictures/pics/7.png", bytes}}, book.find);
        CHECK_FALSE(out.mod);
    }
    CHECK(
        says(mistake(read({{"pictures/pics/7.png", text(test::png_file({.width = 8192, .height = 8192}))}}, book.find)),
             "has 8192 x 8192 dots"));
    // Without the data the largest picture there can be is the limit, also for an author.
    CHECK(
        says(mistake(read({{"pictures/pics/7.png", text(test::png_file({.width = 8192, .height = 8192}))}}, {}, true)),
             "more than any picture of the game has"));
}

TEST_CASE("mod picture: all pictures of a mod together have a limit (#2945)", "[mods][pictures]") {
    test::ModFiles many;
    for (int n = 0; n < 20; ++n) {  // heads only: nothing of them is unpacked here
        many.emplace_back("pictures/pics/" + std::to_string(n) + ".png",
                          text(test::png_file({.width = 1024, .height = 1024})));
    }
    const auto out = read(many);
    CHECK(says(mistake(out), "may have 16 million dots"));
    CHECK(out.problems.size() == 1);
    many.resize(16);
    CHECK(read(many).mod);
}

TEST_CASE("mod picture: without the player's data only heads are looked at, and nothing can be shown (#2945)",
          "[mods][pictures]") {
    const auto out = read({{"pictures/pics/7.png", png(5, 5).substr(0, 60)}});
    REQUIRE(out.mod);
    REQUIRE(out.mod->pictures.size() == 1);
    CHECK_FALSE(out.mod->pictures.front().entry);
    CHECK(out.mod->pictures.front().size.width == 5);
    // An author's file is unpacked all the same.
    CHECK_FALSE(read({{"pictures/pics/7.png", png(5, 5).substr(0, 60)}}, {}, true).mod);
    CHECK(read({{"pictures/pics/7.png", png(5, 5)}}, {}, true).mod);
}

TEST_CASE("mod picture: damaged files are refused or used, never more (#2945)", "[mods][pictures]") {
    Book book;
    std::mt19937 dice(174);
    const std::string good = png(4, 3, 255);
    for (int round = 0; round < 400; ++round) {
        std::string bytes = good;
        const std::size_t changes = 1 + dice() % 4;
        for (std::size_t k = 0; k < changes; ++k) {
            bytes[dice() % bytes.size()] = static_cast<char>(dice() % 256);
        }
        if (dice() % 3 == 0) {
            bytes.resize(dice() % bytes.size());
        }
        const auto out = read({{"pictures/pics/7.png", bytes}}, book.find);
        INFO("round " << round);
        CHECK(out.mod.operator bool() == !package::has_mistake(out.problems));
        if (out.mod) {
            REQUIRE(out.mod->pictures.size() == 1);
            CHECK(formats::parse_picture(*out.mod->pictures.front().entry));
        }
    }
}
