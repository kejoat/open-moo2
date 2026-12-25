// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Saves are never lost (docs/design/save-games.md: "a full disk or a crash never costs the old save"), asked of the
// Remake's own format: so far only the original's file with its companion was tested against it (#1167).
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

#include "../test_tmp.hpp"
#include "openmoo2/save/remake_save.hpp"
#include "openmoo2/save/save_with_sidecar.hpp"
#include "synthetic_save.hpp"

using namespace openmoo2;
using namespace openmoo2::save;
namespace fs = std::filesystem;

namespace {

SaveFile a_game(const char* name) {
    auto parsed = parse_save(test::synthetic_galaxy_save_bytes(5), "s.gam");
    REQUIRE(parsed.has_value());
    parsed->header.header_u32_0 = kFormatVersion;
    parsed->header.colony_slot_high_water = 10;
    parsed->header.description = name;
    return std::move(*parsed);
}

Sidecar settings() {
    Sidecar sc;
    sc.remake_version = "0.1.0";
    sc.mode = SidecarMode::modern;
    sc.rules_hash = std::string(64, 'c');
    return sc;
}

std::string content_of(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

}  // namespace

TEST_CASE("remake save: a save that cannot be written leaves the one of before, byte for byte", "[save][remake]") {
    const fs::path dir = test::unique_root("openmoo2-remake-refused");
    fs::create_directories(dir);
    const fs::path file = dir / "GAME.omsave";
    REQUIRE(write_remake_game(file, a_game("Before"), settings(), kOriginNewGame, "").empty());
    const std::string before = content_of(file);
    REQUIRE_FALSE(before.empty());

    Sidecar next = settings();
    SECTION("no room for the new file") {
        fs::create_directories(dir / "GAME.omsave.tmp" / "x");  // a folder has the name it is written through
    }
    SECTION("a game that cannot be saved") {
        next.journal = {"35000 tax 0 10\n35000 tax 0 20"};  // a line break in one line
    }
    const std::string error = write_remake_game(file, a_game("After"), next, kOriginNewGame, "");
    INFO(error);
    CHECK_FALSE(error.empty());
    CHECK(content_of(file) == before);
    const auto back = load_save_with_sidecar(file);
    REQUIRE(back.has_value());
    CHECK(back->save.header.description == "Before");

    // Free again: the next save works, and nothing is left beside it.
    fs::remove_all(dir / "GAME.omsave.tmp");
    REQUIRE(write_remake_game(file, a_game("After"), settings(), kOriginNewGame, "").empty());
    const auto after = load_save_with_sidecar(file);
    REQUIRE(after.has_value());
    CHECK(after->save.header.description == "After");
    CHECK(std::distance(fs::directory_iterator(dir), fs::directory_iterator()) == 1);
}
