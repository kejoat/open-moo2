// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// `save convert` of a Remake save names everything that stays behind (#1824). Every optional part that the original's
// save and its companion file have no place for is filled here; a new part of that kind gets its line here, too.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

#include "../new_game_input.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/cli/tool.hpp"
#include "openmoo2/save/remake_save.hpp"
#include "openmoo2/save/save_with_sidecar.hpp"
#include "openmoo2/sim/remembered_rules.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

TEST_CASE("tool: the export names every part that stays behind (#1824)", "[cli][save]") {
    const auto game = save::build_new_game_save(test::make_input(2, 0, 1, 7), "left");
    REQUIRE(game.has_value());
    auto remake = save::from_original_save(*game, std::nullopt, save::kOriginNewGame, "", "left");
    REQUIRE(remake.has_value());
    remake->message_log = {"a line"};
    remake->map_notes = {"@0"};
    remake->build_waits = {"a line"};
    remake->scouts = {"a line"};
    remake->windows = {"a line"};
    remake->before_orders = {"a line"};
    remake->replay = {1, 2, 3};
    const auto bytes = save::serialize_remake_save(*remake, "left");
    INFO((bytes ? std::string{} : bytes.error().message));
    REQUIRE(bytes.has_value());
    const fs::path dir = test::unique_root("openmoo2-left-behind");
    fs::create_directories(dir);
    const std::string in = (dir / "GAME.omsave").string();
    const std::string out = (dir / "SAVE1.GAM").string();
    {
        std::ofstream file(in, std::ios::binary);
        file.write(reinterpret_cast<const char*>(bytes->data()), static_cast<std::streamsize>(bytes->size()));
    }
    const std::vector<std::string_view> args{"save", "convert", in, out, "--overwrite"};
    std::ostringstream said;
    std::ostringstream err;
    REQUIRE(cli::Tool{}.run(args, said, err) == 0);
    const std::string text = said.str() + err.str();
    for (const char* part :
         {"the message log", "the notes on the map", "the build items that wait", "the orders to explore",
          "the news nobody has read", "shall not see yet", "the recording"}) {
        INFO(part << ": " << text);
        CHECK(text.find(part) != std::string::npos);
    }
}

// The fonts of the original draw nothing above 0x7E: a letter of a game that went on with other data becomes one of
// them.
TEST_CASE("tool: the export has no letter in its names that the original does not have (#2149)", "[cli][save]") {
    auto game = save::build_new_game_save(test::make_input(2, 0, 1, 7), "letters");
    REQUIRE(game.has_value());
    game->stars[0].name = "M\xFCll";
    const fs::path dir = test::unique_root("openmoo2-export-letters");
    fs::create_directories(dir);
    using Known = std::optional<DataLanguage>;
    for (const auto& [language, wanted] :
         {std::pair{Known{DataLanguage::english}, "Mull"}, std::pair{Known{DataLanguage::german}, "M#ll"},
          std::pair{Known{}, "Mull"}}) {  // the last one: an older program has played on with it
        auto remake = save::from_original_save(*game, std::nullopt, save::kOriginNewGame, "", "letters");
        REQUIRE(remake.has_value());
        remake->names_language = language;
        REQUIRE(save::write_remake_save_file(dir / "GAME.omsave", *remake).has_value());
        const std::string in = (dir / "GAME.omsave").string();
        const std::string out = (dir / "SAVE1.GAM").string();
        const std::vector<std::string_view> args{"save", "convert", in, out, "--overwrite"};
        std::ostringstream said;
        std::ostringstream err;
        REQUIRE(cli::Tool{}.run(args, said, err) == 0);
        const auto given = save::read_save_file(dir / "SAVE1.GAM");
        REQUIRE(given.has_value());
        CHECK(given->stars[0].name == wanted);
    }
}

// A save of the original that nobody has turned over comes back byte for byte, whatever stands in its names.
TEST_CASE("tool: a save of the original comes back with every byte of its names (#2149)", "[cli][save]") {
    auto game = save::build_new_game_save(test::make_input(2, 0, 1, 7), "bytes");
    REQUIRE(game.has_value());
    game->stars[0].name = "M\xFCll \x80\xA6\xCC";
    game->players[0].leader = "\xE9\xFF";
    const fs::path dir = test::unique_root("openmoo2-export-bytes");
    fs::create_directories(dir);
    REQUIRE(save::write_original_save_file(dir / "SAVE1.GAM", *game).has_value());
    const std::string in = (dir / "SAVE1.GAM").string(), between = (dir / "GAME.omsave").string(),
                      out = (dir / "SAVE2.GAM").string();
    for (const std::vector<std::string_view>& args : {std::vector<std::string_view>{"save", "convert", in, between},
                                                      std::vector<std::string_view>{"save", "convert", between, out}}) {
        std::ostringstream said;
        std::ostringstream err;
        REQUIRE(cli::Tool{}.run(args, said, err) == 0);
    }
    CHECK(save::read_save_bytes(dir / "SAVE1.GAM").value() == save::read_save_bytes(dir / "SAVE2.GAM").value());
}

// The tool takes a game of the original over as the program does: it goes on the original's way, and what the Remake
// always did is switched on and said (#1818, #1819).
TEST_CASE("tool: a converted save of the original goes on the original's way and says what is on (#1819)",
          "[cli][save]") {
    const auto game = save::build_new_game_save(test::make_input(2, 0, 1, 7), "taken");
    REQUIRE(game.has_value());
    const fs::path dir = test::unique_root("openmoo2-taken-over");
    fs::create_directories(dir);
    const std::string in = (dir / "SAVE1.GAM").string();
    const std::string out = (dir / "GAME.omsave").string();
    REQUIRE(save::write_original_save_file(dir / "SAVE1.GAM", *game).has_value());
    const std::vector<std::string_view> args{"save", "convert", in, out};
    std::ostringstream said;
    std::ostringstream err;
    REQUIRE(cli::Tool{}.run(args, said, err) == 0);
    CHECK((said.str() + err.str()).find("Repairs the Remake always had") != std::string::npos);
    const auto taken = save::read_remake_save_file(dir / "GAME.omsave");
    REQUIRE(taken.has_value());
    const auto options = save::remake_settings_sidecar(*taken).options;
    CHECK(std::ranges::find(options, std::string{sim::kOriginalWays}) != options.end());
}
