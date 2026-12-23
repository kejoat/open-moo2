// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated exit check of milestone M2 (needs the player's own data, owner's PC only): the reference compositions of
// docs/tools/viewer-compositions/ must equal DOSBox captures pixel for pixel. Runs only when MOO2_LBX_DIR points to a
// folder with the LBX files and OPENMOO2_CAPTURE_MAINMENU / OPENMOO2_CAPTURE_RACESEL name the raw 640x480 captures.
#include <catch2/catch_test_macros.hpp>
#include <fstream>
#include <sstream>

#include "openmoo2/content/paths.hpp"
#include "openmoo2/viewer/compose.hpp"
#include "openmoo2/viewer/png.hpp"

using namespace openmoo2;
using namespace openmoo2::viewer;

namespace {

// Compares one viewer screen with a capture, when the data and the capture are there.
void check_screen(const char* spec_file, const char* capture_var, std::size_t expect_ignored) {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string capture = content::environment_variable(capture_var);
    if (dir.empty() || capture.empty()) {
        SKIP("MOO2_LBX_DIR or " << capture_var << " is not set");
    }
    std::ifstream spec_in(std::string(OPENMOO2_SOURCE_DIR) + "/docs/tools/viewer-compositions/" + spec_file);
    REQUIRE(spec_in);
    std::stringstream text;
    text << spec_in.rdbuf();
    const auto spec = parse_composition(text.str());
    REQUIRE(spec.has_value());
    Catalog catalog{std::filesystem::path(dir)};
    const auto composed = compose(*spec, catalog);
    REQUIRE(composed.has_value());
    std::ifstream cap(capture, std::ios::binary);
    const std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(cap)), std::istreambuf_iterator<char>());
    const auto png = decode_png(bytes);
    REQUIRE(png.has_value());
    const auto result = compare_with_capture(*spec, *composed, *png);
    REQUIRE(result.has_value());
    CHECK(result->differ == 0);
    CHECK(result->uncovered == 0);
    CHECK(result->ignored == expect_ignored);
    CHECK(result->equal + result->ignored == 307200);
}

}  // namespace

TEST_CASE("exit check: the main menu composition equals the DOSBox capture (needs MOO2_LBX_DIR)", "[viewer][data]") {
    check_screen("main-menu.txt", "OPENMOO2_CAPTURE_MAINMENU", 0);
}

TEST_CASE("exit check: the race selection composition equals the DOSBox capture (needs MOO2_LBX_DIR)",
          "[viewer][data]") {
    check_screen("race-selection.txt", "OPENMOO2_CAPTURE_RACESEL", 9280);
}
