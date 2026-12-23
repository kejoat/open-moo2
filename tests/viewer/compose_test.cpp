// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The viewer's compose mode: composition files, drawing and comparison with a capture, on made-up data.
#include "openmoo2/viewer/compose.hpp"

#include <catch2/catch_test_macros.hpp>
#include <fstream>

#include "openmoo2/content/paths.hpp"
#include "openmoo2/viewer/run.hpp"
#include "viewer_fixture.hpp"

using namespace openmoo2;
using namespace openmoo2::viewer;

namespace {
constexpr const char* kSpec = R"(# synthetic composition
size 200 100
palette 0
layer PICS.LBX:1@10,20
text font=0 colours=50,60 @30,40 "A"
cursor 0 @100,90
cursor 1 @90,60
ignore 10,20,1,1
)";
}

TEST_CASE("a composition spec parses and reports the line of an error", "[viewer][compose]") {
    const auto spec = parse_composition(kSpec);
    REQUIRE(spec.has_value());
    CHECK(spec->size == render::Size{200, 100});
    CHECK(spec->steps.size() == 4);
    CHECK(spec->steps[0].layer.archive == "PICS.LBX");
    CHECK(spec->steps[0].layer.pos == render::Point{10, 20});
    CHECK(spec->ignore.size() == 1);
    CHECK(parse_composition(
              "palette 3\nlayer X:1:2@3,4 alone\ntext font=2 style=1 outline=9 colours=1,2,3 @1,2 \"a b\"\n")
              .has_value());

    const auto bad = parse_composition("palette 0\nlayer PICS.LBX\n");
    REQUIRE_FALSE(bad.has_value());
    CHECK(bad.error().find("line 2") != std::string::npos);
    CHECK(parse_composition("palette 0\nfrobnicate\n").error().find("unknown command 'frobnicate'") !=
          std::string::npos);
    CHECK(parse_composition("layer PICS.LBX:0\n").error().find("palette") != std::string::npos);
    CHECK_FALSE(parse_composition("palette 0\ntext font=9 colours=1 @1,1 \"x\"\n").has_value());
    CHECK_FALSE(parse_composition("palette 0\ntext font=1 colours=1 @1,1 \"x\n").has_value());
    CHECK_FALSE(parse_composition("palette 0\ncursor 20 @1,1\n").has_value());
}

TEST_CASE("compose draws layers, strings and cursors; compare counts equal, differing and ignored pixels",
          "[viewer][compose]") {
    const auto dir = test::make_viewer_data("viewer-compose");
    Catalog catalog(dir);
    const auto spec = parse_composition(kSpec);
    REQUIRE(spec.has_value());
    const auto composed = compose(*spec, catalog);
    REQUIRE(composed.has_value());
    const auto& c = composed->canvas;
    CHECK(c.at({10, 20}) == 5);
    CHECK(c.at({11, 20}) == 6);
    CHECK(c.at({10, 21}) == 7);
    CHECK(c.at({11, 21}) == 4);
    CHECK(c.at({30, 40}) == 50);  // glyph A: slot 0 at x0, slot 1 at x2, slot 0 at (2, 1)
    CHECK(c.at({32, 40}) == 60);
    CHECK(c.at({32, 41}) == 50);
    CHECK(c.at({100, 90}) == 1);  // cursor 0, pixel 0 = colour 1
    CHECK(c.at({90, 60}) == 2);   // cursor 1
    CHECK(composed->covered[20 * 200 + 10] == 1);
    CHECK(composed->covered[0] == 0);

    RgbImage capture;
    capture.width = 200;
    capture.height = 100;
    capture.rgb = canvas_to_rgb(composed->canvas, composed->palette);
    const auto same = compare_with_capture(*spec, *composed, capture);
    REQUIRE(same.has_value());
    CHECK(same->differ == 0);
    CHECK(same->ignored == 1);
    CHECK(same->equal == 3 + 3 + 2);  // picture (3 not ignored) + text (3) + two cursor pixels
    CHECK(same->exact());
    CHECK(same->total == 20000);
    CHECK(same->uncovered == 20000 - 8 - 1);

    capture.rgb[(20 * 200 + 11) * 3] ^= 0x40;  // pixel (11,20) off
    const auto off = compare_with_capture(*spec, *composed, capture);
    REQUIRE(off.has_value());
    CHECK(off->differ == 1);
    CHECK_FALSE(off->exact());
    CHECK(off->diff_rgb[(20 * 200 + 11) * 3] == 255);

    RgbImage wrong;
    wrong.width = 10;
    wrong.height = 10;
    wrong.rgb.assign(300, 0);
    CHECK_FALSE(compare_with_capture(*spec, *composed, wrong).has_value());
}

TEST_CASE("compose names the layer and line when data is missing", "[viewer][compose]") {
    const auto dir = test::make_viewer_data("viewer-compose-err");
    Catalog catalog(dir);
    CHECK(compose(*parse_composition("palette 0\nlayer NOPE.LBX:0\n"), catalog).error().find("line 2") !=
          std::string::npos);
    CHECK(compose(*parse_composition("palette 0\nlayer PICS.LBX:9\n"), catalog).error().find("no entry 9") !=
          std::string::npos);
    CHECK(compose(*parse_composition("palette 0\nlayer PICS.LBX:1:4\n"), catalog).error().find("not frame 4") !=
          std::string::npos);
    CHECK(compose(*parse_composition("palette 7\n"), catalog).error().find("no palette 7") != std::string::npos);
}

TEST_CASE("compose mode end to end: exit code 0 for equal, 1 for differing captures", "[viewer][compose]") {
    const auto dir = test::make_viewer_data("viewer-e2e");
    const auto work = test::unique_root("viewer-e2e-out");
    std::filesystem::create_directories(work);
    {
        std::ofstream(work / "spec.txt") << kSpec;
    }
    ViewerOptions o;
    o.data_dir = dir;
    o.compose = work / "spec.txt";
    o.out = work / "composed.png";
    REQUIRE(run_compose(o) == 0);
    CHECK(std::filesystem::exists(o.out));

    o.compare = o.out;  // the composition's own PNG is a perfect capture
    o.diff = work / "diff.png";
    CHECK(run_compose(o) == 0);
    CHECK(std::filesystem::exists(o.diff));

    std::ifstream in(o.out, std::ios::binary);
    std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    auto img = decode_png(bytes);
    REQUIRE(img.has_value());
    img->rgb[(21 * 200 + 10) * 3 + 1] ^= 0x20;
    const auto altered = encode_png_rgb(img->width, img->height, img->rgb);
    {
        std::ofstream out(work / "altered.png", std::ios::binary);
        out.write(reinterpret_cast<const char*>(altered.data()), static_cast<std::streamsize>(altered.size()));
    }
    o.compare = work / "altered.png";
    CHECK(run_compose(o) == 1);

    o.out = dir / "inside.png";  // never into the data folder
    CHECK(run_compose(o) == 2);
}
