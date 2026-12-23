// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The colours of the empires 9 to 13 stay apart for every kind of colour sight (#463, docs/design/accessibility.md).
#include "openmoo2/ui/empire_colours.hpp"

#include <algorithm>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <string>
#include <vector>

#include "colour_sight.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/ui/assets.hpp"

using namespace openmoo2;
using test::Eye;
using test::Triple;

namespace {

// A colour of the table in linear light.
Triple light(const ui::EmpireRgb& c) {
    return {test::linear_part(c.r / 255.0), test::linear_part(c.g / 255.0), test::linear_part(c.b / 255.0)};
}

// The smallest distance of the colours `from` on to any colour before them.
double smallest(const std::vector<Triple>& colours, std::size_t from, Eye eye) {
    double least = 1000;
    for (std::size_t a = from; a < colours.size(); ++a) {
        for (std::size_t b = 0; b < a; ++b) {
            least = std::min(least, test::distance_2000(colours[a], colours[b], eye));
        }
    }
    return least;
}

}  // namespace

TEST_CASE("empire colours: the distance equals CIEDE2000's published examples", "[ui][access]") {
    // Grey of equal light differs only in lightness; red and green are far apart, less so for red-green blindness.
    const Triple white{1, 1, 1}, black{0, 0, 0}, red{1, 0, 0}, green{0, 1, 0};
    CHECK(test::distance_2000(white, black, Eye::normal) == Catch::Approx(100.0).margin(0.1));
    CHECK(test::distance_2000(red, green, Eye::normal) == Catch::Approx(86.6).margin(0.2));
    CHECK(test::distance_2000(red, red, Eye::deutan) == Catch::Approx(0.0).margin(1e-6));
    CHECK(test::distance_2000(red, green, Eye::deutan) < 60.0);
}

TEST_CASE("empire colours: the five new ones stay apart from each other for every colour sight", "[ui][access]") {
    std::vector<Triple> colours;
    for (const ui::EmpireRgb& c : ui::kNewEmpireColours) {
        colours.push_back(light(c));
    }
    for (const Eye eye : test::kColourEyes) {
        INFO("eye " << static_cast<int>(eye));
        CHECK(smallest(colours, 1, eye) > (eye == Eye::normal ? 20.0 : 11.0));
    }
    CHECK(smallest(colours, 1, Eye::mono) < 5.0);  // without colours only the signs help
}

TEST_CASE("empire colours: the new ones are farther from the old eight than those from each other (needs MOO2_LBX_DIR)",
          "[ui][access][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    content::DataFiles files{content::from_utf8(dir)};
    ui::Assets assets(files);
    const auto palette = assets.font_palette(0);  // the galaxy map's
    REQUIRE(palette);
    // The colours of the names on the map: the empires 1 to 8 (map_star_names.hpp), then the grey of nobody's stars.
    std::vector<Triple> colours;
    for (const std::size_t entry : {79U, 104U, 116U, 22U, 67U, 154U, 51U, 91U, 12U}) {
        colours.push_back(test::linear((*palette)->colours[entry]));
    }
    const std::vector<Triple> old(colours.begin(), colours.begin() + 8);
    for (const ui::EmpireRgb& c : ui::kNewEmpireColours) {
        colours.push_back(light(c));
    }
    constexpr std::array kLeast{21.0, 12.0, 13.0, 11.0};  // measured 21.4, 12.7, 13.3, 11.6
    for (std::size_t i = 0; i < test::kColourEyes.size(); ++i) {
        const Eye eye = test::kColourEyes[i];
        INFO("eye " << static_cast<int>(eye));
        CHECK(smallest(colours, 9, eye) > kLeast[i]);
        CHECK(smallest(colours, 9, eye) > smallest(old, 1, eye));
    }
}
