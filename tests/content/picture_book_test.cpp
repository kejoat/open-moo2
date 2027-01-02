// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Finding a still picture of the data with the palettes it is shown with (#2945): the parts under it, its own part, and
// pictures that have no base palette. Made-up archives with the names of the real ones.
#include "openmoo2/content/picture_book.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <system_error>
#include <vector>

#include "../test_tmp.hpp"
#include "../ui/galaxy_fixture.hpp"

using namespace openmoo2;
using test::PartSpec;
using test::RleFrame;
namespace fs = std::filesystem;

namespace {

// One dot of number `n`, with a palette part of one colour.
formats::Bytes dot(std::uint8_t n, std::int16_t start, std::uint8_t red) {
    return test::make_picture(1, 1, {RleFrame(0).run(0, {n}).done()}, 0, 0, 0,
                              PartSpec{.start = start, .colours = {{red, 1, 2}}});
}

struct Data {
    fs::path dir = test::make_galaxy_data("openmoo2-picture-book");
    Data() {
        std::vector<formats::Bytes> fonts{test::make_galaxy_font_entry()};
        fonts.resize(14, test::make_palette_entry());
        test::write_galaxy_file(dir / "FONTS.LBX", test::make_lbx(fonts));
    }
    ~Data() {
        std::error_code ec;
        fs::remove_all(dir, ec);
    }
    Data(const Data&) = delete;
    Data& operator=(const Data&) = delete;
};

bool offers(const formats::PictureSlot& slot, std::uint8_t n) {
    const auto all = formats::free_numbers(slot);
    return std::ranges::find(all, n) != all.end();
}

}  // namespace

TEST_CASE("picture book: a picture has the colours of what lies under it (#2945)", "[content][pictures]") {
    const Data data;
    // Thirty landscapes that differ in colour 100, each shown alone; buildings stand on all of them.
    std::vector<formats::Bytes> land, houses{test::make_picture(1, 1, {RleFrame(0).run(0, {5}).done()})};
    for (std::uint8_t k = 0; k < 30; ++k) {
        land.push_back(dot(100, 100, k));
    }
    test::write_galaxy_file(data.dir / "PLANETS.LBX", test::make_lbx(land));
    test::write_galaxy_file(data.dir / "COLROADS.LBX", test::make_lbx(houses));
    content::DataFiles files(data.dir);
    {
        content::PictureBook book(files);
        const auto landscape = book.find("planets.lbx", 7);
        REQUIRE(landscape);
        CHECK((*landscape)->ways.size() == 1);
        CHECK((*landscape)->ways.front()[100].r == 7);
        const auto house = book.find("COLROADS.LBX", 0);
        REQUIRE(house);
        CHECK((*house)->ways.size() == 30);
        CHECK_FALSE(offers(**house, 100));
        CHECK(offers(**house, 101));
    }
    CHECK_FALSE(files.is_open("PLANETS.LBX"));  // nobody else had opened it
}

TEST_CASE("picture book: without a base palette only the numbers of its parts have a colour (#2945)",
          "[content][pictures]") {
    const Data data;
    test::write_galaxy_file(data.dir / "WARNING.LBX", test::make_lbx({dot(40, 40, 9)}));
    content::DataFiles files(data.dir);
    content::PictureBook book(files);
    const auto box = book.find("WARNING.LBX", 0);
    REQUIRE(box);
    CHECK(formats::free_numbers(**box) == std::vector<std::uint8_t>{40});
}

TEST_CASE("picture book: a number whose colour changes on the screen is offered only where the picture has it (#2945)",
          "[content][pictures]") {
    const Data data;
    // Two star fields of the map, where the planets of a star have the colours from 192 on.
    test::write_galaxy_file(data.dir / "STARBG.LBX", test::make_lbx({dot(5, 5, 9), dot(200, 5, 9)}));
    content::DataFiles files(data.dir);
    content::PictureBook book(files);
    const auto plain = book.find("STARBG.LBX", 0);
    REQUIRE(plain);
    CHECK(offers(**plain, 191));
    CHECK_FALSE(offers(**plain, 192));
    CHECK_FALSE(offers(**plain, 255));
    const auto with = book.find("STARBG.LBX", 1);
    REQUIRE(with);
    CHECK(offers(**with, 200));
    CHECK_FALSE(offers(**with, 201));
}

TEST_CASE("picture book: what cannot be replaced has its reason (#2945)", "[content][pictures]") {
    const Data data;
    const formats::Bytes frame = RleFrame(0).run(0, {1}).done();
    test::write_galaxy_file(data.dir / "GAME.LBX", test::make_lbx({test::make_picture(1, 1, {frame, frame}), {1, 2}}));
    content::DataFiles files(data.dir);
    content::PictureBook book(files);
    CHECK(book.find("GAME.LBX", 0).error().later);          // two pictures
    CHECK_FALSE(book.find("GAME.LBX", 1).error().later);    // no picture at all
    CHECK_FALSE(book.find("GAME.LBX", 99).error().later);   // no such number
    CHECK_FALSE(book.find("NOTHING.LBX", 0).error().held);  // no such archive
    CHECK(book.find("SPHERSFX.LBX", 0));
    CHECK(book.find("RACESTUF.LBX", 0).error().en.starts_with("RACESTUF.LBX has no picture 0"));
    // An archive that is there and cannot be read is no fault of the mod.
    test::write_galaxy_file(data.dir / "INFO.LBX", {1, 2, 3});
    content::DataFiles damaged(data.dir);
    content::PictureBook other(damaged);
    CHECK(other.find("INFO.LBX", 0).error().held);
}
