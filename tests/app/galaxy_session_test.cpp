// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The read-only game end to end with synthetic data (no game data): save + data folder -> galaxy map screen, and the
// program run headless with --load/--data/--snap.
#include <catch2/catch_test_macros.hpp>
#include <fstream>
#include <iterator>

#include "../save/synthetic_save.hpp"
#include "../ui/galaxy_fixture.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/ui/surface.hpp"

using namespace openmoo2;

namespace {

app::Options galaxy_options(const std::string& name) {
    const auto data = test::make_galaxy_data(name + "-data");
    const auto save = data / "SAVE1.GAM";
    test::write_galaxy_file(save, test::synthetic_galaxy_save_bytes());
    app::Options o;
    o.load = save.string();
    o.data_dir = data.string();
    return o;
}

}  // namespace

TEST_CASE("session: a save opens as the galaxy map showing the whole galaxy", "[app][galaxy]") {
    const app::Options o = galaxy_options("openmoo2-session");
    app::Session session;
    auto screen = app::open_galaxy_map(o, session);
    REQUIRE(screen);
    CHECK((*screen)->name() == "galaxy-map");
    ui::Surface s;
    (*screen)->draw(s);
    // star 0 of the synthetic save: (40, 30), class 0, size 0, step 1 -> sprite 1 (5 wide, colour 101), centre (47, 41)
    CHECK(s.pixels().at({47, 41}) == 101);
    // the nebula (99, 132), kind 6, step 1: top-left (87, 109)
    CHECK(s.pixels().at({87, 109}) == 50 + 24 + 1);
}

TEST_CASE("session: errors name the save or the data folder", "[app][galaxy]") {
    app::Options o = galaxy_options("openmoo2-session-errors");
    app::Session s1;
    o.load += ".missing";
    auto missing = app::open_galaxy_map(o, s1);
    REQUIRE_FALSE(missing);
    CHECK(missing.error().find(".missing") != std::string::npos);

    app::Options o2 = galaxy_options("openmoo2-session-nodata");
    o2.data_dir = (std::filesystem::path(o2.data_dir) / "empty").string();
    std::filesystem::create_directories(o2.data_dir);
    app::Session s2;
    auto nodata = app::open_galaxy_map(o2, s2);
    REQUIRE_FALSE(nodata);
    CHECK(nodata.error().find("no *.LBX files") != std::string::npos);
}

TEST_CASE("program: headless run of a save writes the 640x480 screen", "[app][galaxy][platform]") {
    app::Options o = galaxy_options("openmoo2-run");
    o.headless = true;
    o.frames = 2;
    o.presentation = app::Presentation::modern;
    o.window_size = {1280, 960};
    o.snap = (std::filesystem::path(o.data_dir) / "shot.png").string();
    REQUIRE(app::run(o) == 0);
    std::ifstream in(o.snap, std::ios::binary);
    const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(in), {}};
    auto png = formats::decode_png(bytes);
    REQUIRE(png);
    CHECK(png->width == 640);
    CHECK(png->height == 480);
    // colour 101 of the synthetic palette (101 % 64, 202 % 64, 303 % 64) = (37, 10, 47), widened to 8 bits
    const std::size_t at = (41U * 640U + 47U) * 3U;
    CHECK(png->rgb[at] == formats::expand_6bit(37));
    CHECK(png->rgb[at + 1] == formats::expand_6bit(10));
    CHECK(png->rgb[at + 2] == formats::expand_6bit(47));
}

TEST_CASE("program: a broken save ends with exit code 1 before any window opens", "[app][galaxy]") {
    app::Options o = galaxy_options("openmoo2-run-bad");
    o.headless = true;
    o.frames = 1;
    o.load += ".missing";
    CHECK(app::run(o) == 1);
}

TEST_CASE("session: data of no known edition opens with a warning, not a refusal", "[app][galaxy][edition]") {
    const app::Options o = galaxy_options("openmoo2-session-edition");
    app::Session session;
    REQUIRE(app::open_galaxy_map(o, session));
    session.finish_edition_check(true);
    bool warned = false;
    for (const std::string& line : log::recent_lines()) {
        warned = warned || line.find("does not match a known edition") != std::string::npos ||
                 line.find("cannot tell the edition") != std::string::npos;
    }
    CHECK(warned);
}
