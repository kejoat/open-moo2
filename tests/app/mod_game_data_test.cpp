// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A whole game with the example mod (#158): switched on in the window of the main menu, begun, played, saved, and
// played on without the mod; and without a mod the same game byte for byte, whether there is a folder or not. Needs
// MOO2_LBX_DIR.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <span>
#include <string>
#include <vector>

#include "../formats/wav_builder.hpp"
#include "../made_up_png.hpp"
#include "../mods/mod_support.hpp"
#include "../test_tmp.hpp"
#include "new_game_walk.hpp"
#include "openmoo2/app/mod_choice.hpp"
#include "openmoo2/app/replay_player.hpp"
#include "openmoo2/app/running_rules.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/picture_book.hpp"
#include "openmoo2/core/access_settings.hpp"
#include "openmoo2/core/version.hpp"
#include "openmoo2/formats/own_picture.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/save/remake_save.hpp"
#include "openmoo2/save/save_with_sidecar.hpp"
#include "openmoo2/sim/running_rules.hpp"
#include "openmoo2/ui/galaxy_settings_screen.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/mods_screen.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/new_game_screens.hpp"
#include "openmoo2/ui/rules_screen.hpp"
#include "through_the_windows.hpp"

using namespace openmoo2;
using namespace new_game_walk;
namespace fs = std::filesystem;

namespace {

constexpr render::Point kAcceptOptions{480, 403}, kRacePicture{400, 158}, kBanner{140, 180};

render::Point middle(render::Rect r) {
    return {r.x + r.w / 2, r.y + r.h / 2};
}

// The window Mods, as run() sets it up.
void with_mods(Menu& game, const fs::path& folder) {
    game.options.mods_dir = folder.string();
    game.session.open_mods = [&game] {
        auto window = app::open_mods(game.options, game.session);
        REQUIRE(window.has_value());
        return ui::Transition::push(std::move(*window));
    };
}
// From the main menu into a new game for one with the settings as they stand.
void begin(Menu& game) {
    press(game.stack, ui::Key::character, 'n');
    click(game.stack, kAcceptOptions);
    REQUIRE(game.stack.top()->name() == "rules");
    press(game.stack, ui::Key::enter);
    REQUIRE(game.stack.top()->name() == "race-select");
    click(game.stack, kRacePicture);
    press(game.stack, ui::Key::enter);
    click(game.stack, kBanner);
    REQUIRE(game.session.save != nullptr);
}
std::string bytes_of_file(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}
void end_turns(app::Session& session, int count) {
    for (int n = 0; n < count; ++n) {
        const std::string error = app::end_turn(session);
        INFO(error);
        REQUIRE(error.empty());
    }
}

}  // namespace

// Numbers that make a galaxy no save holds: a box says it, and the game of before stays, with its automatic save
// (#1619). For one person and for two at one computer.
TEST_CASE("game with a mod: a new game nobody could open again does not begin (needs MOO2_LBX_DIR)",
          "[app][mods][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path root = test::unique_root("openmoo2-mod-size");
    fs::create_directories(root);
    Menu game(dir, save::SidecarMode::modern);
    app::Session& s = game.session;
    s.save_dir = root;
    const std::vector<app::NewGameChoices> people{{0, "ONE", 0, {}}, {1, "TWO", 1, {}}};
    REQUIRE(app::start_new_game(game.options, s, {.players = 5}, people.front()).has_value());
    end_turns(s, 1);
    const auto before = s.save;
    const auto files = [&root] {
        std::vector<std::string> out;
        for (const auto& entry : fs::directory_iterator(root)) {
            out.push_back(entry.path().filename().string() + bytes_of_file(entry.path()));
        }
        std::ranges::sort(out);
        return out;
    };
    const auto written = files();
    RuleFile numbers = s.rules.base();
    numbers.tables.at("galaxy.size").values[3 * 6] = 45;           // the stars of the largest size
    numbers.tables.at("galaxy.lane_join_parsecs").values[0] = 20;  // so that stars so far apart are in reach
    s.new_game_mods.changes = RuleChangeLines{rule_change_lines(s.rules.base(), numbers)};
    REQUIRE(s.new_game_mods.changes.lines().size() == 2);
    s.new_game_rule_options = {"opt.galaxy.triple_stars", "opt.galaxy.shape_32_9"};
    for (const std::size_t count : {std::size_t{1}, std::size_t{2}}) {
        CAPTURE(count);
        s.data_notice.clear();
        const auto map =
            app::start_new_game(game.options, s, {.galaxy_size = 3, .players = 5}, std::span{people}.first(count));
        CHECK_FALSE(map.has_value());
        CHECK_FALSE(s.data_notice.empty());
        CHECK(s.save == before);
        CHECK(s.in_game);
        CHECK(files() == written);
    }
    // With rule tables of the player's own, either may be the cause, and the box says both (#2157).
    auto own = std::make_shared<content::GameRules>(test::shipped_rules());
    own->own = true;
    s.rules = std::shared_ptr<const content::GameRules>{own};
    s.data_notice.clear();
    CHECK_FALSE(app::start_new_game(game.options, s, {.galaxy_size = 3, .players = 5}, people.front()).has_value());
    // The box speaks the language of the data.
    CHECK(s.data_notice.find(s.language == Language::german ? "Mods" : "mods") != std::string::npos);
    fs::remove_all(root);
}

TEST_CASE("the example with other race pick prices: the sheet of a new game has them (#1886, needs MOO2_LBX_DIR)",
          "[app][mods][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path root = test::unique_root("openmoo2-mod-picks");
    fs::create_directories(root / "mods");
    fs::copy(fs::path(OPENMOO2_SOURCE_DIR) / "examples" / "mods" / "fair-picks", root / "mods" / "fair-picks",
             fs::copy_options::recursive);
    Menu game(dir, save::SidecarMode::modern);
    with_mods(game, root / "mods");
    press(game.stack, ui::Key::character, 'd');
    REQUIRE(game.stack.top()->name() == "mods");
    click(game.stack, middle(ui::mod_switch_rect(0)));
    press(game.stack, ui::Key::escape);
    press(game.stack, ui::Key::character, 'n');
    click(game.stack, kAcceptOptions);
    REQUIRE(game.stack.top()->name() == "rules");
    press(game.stack, ui::Key::enter);
    REQUIRE(game.stack.top()->name() == "race-select");
    click(game.stack, {537, 398});  // a race of one's own
    click(game.stack, kRacePicture);
    REQUIRE(game.stack.top()->name() == "custom-race");
    const auto& race = app::new_game_race_rules(game.session);
    CHECK(race.ability_cost[13] == 10);
    CHECK(race.government_cost[3] == 7);
    CHECK(race.stat_cost[2][2] == 7);
    click(game.stack, {540, 458});  // ACCEPT
    press(game.stack, ui::Key::enter);
    click(game.stack, kBanner);
    REQUIRE(game.session.sidecar);
    CHECK(game.session.sidecar->rule_changes.lines().size() == 17);
    CHECK(app::play_rules(game.session)->picks_again.race.ability_cost[13] == 10);
    fs::remove_all(root);
}

TEST_CASE("game with a mod: from the window to the save, and on without the mod (needs MOO2_LBX_DIR)",
          "[app][mods][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path root = test::unique_root("openmoo2-mod-game");
    fs::create_directories(root / "mods");
    fs::copy(fs::path(OPENMOO2_SOURCE_DIR) / "examples" / "mods" / "busy-yards", root / "mods" / "busy-yards",
             fs::copy_options::recursive);
    const fs::path file = root / "SAVE1.omsave";
    std::string at_the_end;
    {
        Menu game(dir, save::SidecarMode::modern);
        game.session.comforts.replays = true;
        with_mods(game, root / "mods");
        press(game.stack, ui::Key::character, 'd');
        REQUIRE(game.stack.top()->name() == "mods");
        click(game.stack, middle(ui::mod_switch_rect(0)));
        CHECK(game.session.mods == std::vector<std::string>{"example.busy-yards:folder"});
        press(game.stack, ui::Key::escape);
        begin(game);
        REQUIRE(game.session.sidecar);
        CHECK(game.session.sidecar->rule_changes.lines().size() == 9);
        CHECK(app::play_rules(game.session)->economy.building_cost[7] == 45);
        end_turns(game.session, 3);
        REQUIRE(app::write_game_save(game.session, *game.session.save, file).empty());
        end_turns(game.session, 5);
        REQUIRE(app::write_game_save(game.session, *game.session.save, root / "END1.omsave").empty());
        at_the_end = bytes_of_file(root / "END1.omsave");
    }
    // The mod is gone. The game has its numbers, plays the same turns, and its recording can be watched.
    fs::remove_all(root / "mods");
    {
        Menu game(dir, save::SidecarMode::modern);
        game.options.load = file.string();
        game.session.comforts.replays = true;
        const auto map = app::open_galaxy_map(game.options, game.session);
        INFO((map ? std::string{} : map.error()));
        REQUIRE(map.has_value());
        CHECK(game.session.rules_notice[0].empty());
        CHECK(app::play_rules(game.session)->economy.building_cost[7] == 45);
        end_turns(game.session, 5);
        REQUIRE(app::write_game_save(game.session, *game.session.save, root / "END2.omsave").empty());
        CHECK(bytes_of_file(root / "END2.omsave") == at_the_end);
        const auto watched = app::ReplayPlayer::open(game.session);
        INFO((watched ? std::string{} : watched.error()));
        REQUIRE(watched.has_value());
        CHECK((*watched)->turns() == 9);  // the places between and around eight turns
        CHECK((*watched)->go_to((*watched)->turns() - 1));
        INFO((*watched)->problem());
        CHECK((*watched)->problem().empty());
        const auto read = save::read_remake_save_file(root / "END2.omsave");
        REQUIRE(read.has_value());
        REQUIRE(read->meta.mods.size() == 1);
        CHECK(read->meta.mods[0].id == "example.busy-yards");
        // Exported for the original, with the settings file beside it.
        REQUIRE(save::write_save_with_sidecar(root / "SAVE2.GAM", *game.session.save, *game.session.sidecar).empty());
    }
    // The rules of the running game are changed: the numbers of the mod stay, in the game, its copy and its recording.
    {
        Menu game(dir, save::SidecarMode::modern);
        game.options.load = file.string();
        game.session.save_dir = root / "saves";
        game.session.comforts.replays = true;
        REQUIRE(app::open_galaxy_map(game.options, game.session).has_value());
        test::through_the_windows(game.session);
        std::vector<std::string> wanted = app::known_ones(game.session.sidecar->options);
        const auto open =
            std::ranges::find(wanted, sim::RunningMark::open, [](const auto& id) { return sim::running_mark(id); });
        REQUIRE(open != wanted.end());
        wanted.erase(open);
        const std::string error = app::change_running_rules(game.session, wanted);
        INFO(error);
        REQUIRE(error.empty());
        CHECK(app::play_rules(game.session)->economy.building_cost[7] == 45);
        CHECK(game.session.sidecar->rule_changes.lines().size() == 9);
        end_turns(game.session, 1);
        const auto watched = app::ReplayPlayer::open(game.session);
        INFO((watched ? std::string{} : watched.error()));
        REQUIRE(watched.has_value());
        CHECK((*watched)->go_to((*watched)->turns() - 1));
        INFO((*watched)->problem());
        CHECK((*watched)->problem().empty());
    }
    // Classic has no mods, so it takes no game with their numbers (rule 0), neither the Remake's file nor the export.
    for (const fs::path& save : {file, root / "SAVE2.GAM"}) {
        INFO(save.filename().string());
        Menu classic(dir, save::SidecarMode::classic);
        classic.session.program_mode = save::SidecarMode::classic;
        classic.session.language = Language::english;  // whatever language the data has
        classic.options.load = save.string();
        const auto refused = app::open_galaxy_map(classic.options, classic.session);
        REQUIRE_FALSE(refused.has_value());
        const std::string_view reason =
            classic.session.language == Language::german ? "Classic kennt keine Mods" : "Classic has no mods";
        CHECK(refused.error().find(reason) != std::string::npos);
        CHECK(classic.session.save == nullptr);
    }
    fs::remove_all(root);
}

TEST_CASE("game with a mod: a folder with mods that are off changes no byte, in no mode (needs MOO2_LBX_DIR)",
          "[app][mods][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path root = test::unique_root("openmoo2-mods-off");
    fs::create_directories(root / "mods");
    fs::copy(fs::path(OPENMOO2_SOURCE_DIR) / "examples" / "mods" / "busy-yards", root / "mods" / "busy-yards",
             fs::copy_options::recursive);
    for (const auto mode : {save::SidecarMode::classic, save::SidecarMode::modern}) {
        INFO("Remake " << (mode == save::SidecarMode::modern));
        const std::string name = mode == save::SidecarMode::classic ? "SAVE1.GAM" : "SAVE1.omsave";
        const int looks = app::mod_folder_looks();
        std::vector<std::string> games;
        for (const bool folder : {false, true}) {
            Menu game(dir, mode);
            if (folder) {
                with_mods(game, root / "mods");
                // Classic does not even look when the settings say that one is on.
                game.session.mods = {mode == save::SidecarMode::classic ? "example.busy-yards:folder"
                                                                        : "-example.busy-yards:folder"};
            }
            begin(game);
            end_turns(game.session, 3);
            REQUIRE(app::write_game_save(game.session, *game.session.save, root / name).empty());
            games.push_back(bytes_of_file(root / name));
        }
        CHECK_FALSE(games[0].empty());
        CHECK(games[0] == games[1]);
        CHECK(app::mod_folder_looks() == looks);
    }
    fs::remove_all(root);
}

TEST_CASE("mod details: the box with everything a mod can say is no higher than the screen (needs MOO2_LBX_DIR)",
          "[app][mods][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const auto words = [](std::size_t letters) {  // of ordinary width
        std::string out;
        while (out.size() < letters) {
            out += "handsome words ";
        }
        out.resize(letters);
        out.back() = 'x';
        return out;
    };
    std::string authors, numbers;
    for (int k = 0; k < 9; ++k) {
        authors +=
            std::string{k == 0 ? "" : ", "} + R"({"name": ")" + words(80) + R"(", "role": ")" + words(80) + "\"}";
        numbers += std::string{k == 0 ? "" : ", "} + "\"combat.weapons." + std::to_string(k + 1) + ".4\": 200";
    }
    test::ModFiles files =
        test::mod_files("test." + std::string(75, 'i'), numbers, {}, "1.0.0", R"("summary": "summary")");
    for (auto& [name, text] : files) {
        if (name.starts_with("text/")) {
            text = R"({"title": ")" + words(60) + R"(", "summary": ")" + words(1000) + "\"}";
        } else if (name == "mod.json") {
            const auto put = [&text](const std::string& from, const std::string& to) {
                const std::size_t at = text.find(from);
                REQUIRE(at != std::string::npos);
                text.replace(at, from.size(), to);
            };
            put(R"([{"name": "Test"}])", "[" + authors + "]");
            put("CC0-1.0", words(80));
        }
    }
    // And everything else a mod can bring, a line of the box for each.
    files.emplace_back("rules/switches.json", R"({"switches": {"opt.galaxy.no_wormholes": true}})");
    files.emplace_back("script/main.lua", "local a = 1");
    files.emplace_back("names/en.json", R"({"building:7": "Yard", "building:8": "Store"})");
    files.emplace_back("names/de.json", R"({"building:7": "Werft", "building:8": "Lager"})");
    for (const char* sound : {"sounds/click.wav", "music/map-1.wav"}) {
        const auto bytes = test::wav({.rate = 44100, .channels = 2, .seconds = 1.0});
        files.emplace_back(sound, std::string{bytes.begin(), bytes.end()});
    }
    {
        content::DataFiles data(dir);
        content::PictureBook book(data);
        const auto slot = book.find("STARBG.LBX", 9);
        REQUIRE(slot);
        const auto image = formats::picture_for_author(**slot);
        REQUIRE(image);
        const auto bytes = test::png_file({.width = image->width, .height = image->height, .pixels = image->rgba});
        files.emplace_back("pictures/starbg/9.png", std::string{bytes.begin(), bytes.end()});
    }
    const fs::path root = test::unique_root("openmoo2-mod-details");
    // Once as a file with its check number, once as a folder with many files that are none of a mod.
    test::write_mod(root / "full.ommod", files);
    for (const auto& [name, text] : files) {
        fs::create_directories((root / "full" / name).parent_path());
        std::ofstream(root / "full" / name, std::ios::binary) << text;
    }
    for (int k = 0; k < 9; ++k) {
        std::ofstream(root / "full" / "rules" / (std::to_string(k) + std::string(70, 'n') + ".json.txt")) << "x";
    }
    // And one that cannot be used, with more long mistakes than the box tells.
    std::string unknown;
    for (int k = 0; k < 9; ++k) {
        unknown += std::string{k == 0 ? "" : ", "} + "\"" + std::string(90, 'n') + "." + std::to_string(k) + "\": 1";
    }
    test::write_mod(root / "bad.ommod", test::mod_files("test.bad", unknown));
    Menu game(dir, save::SidecarMode::modern);
    game.options.mods_dir = root.string();
    const auto art = ui::load_metal_art(*game.session.assets);
    REQUIRE(art.has_value());
    REQUIRE((*art)->help);
    for (const Language language : {Language::english, Language::german}) {
        game.session.language = language;
        const auto rows = app::mod_rows(app::look_at_mods(game.options, game.session), game.session);
        REQUIRE(rows.size() == 3);
        INFO(rows[0].text << "\n" << rows[1].text);
        CHECK(std::ranges::count(rows, false, &ui::ModRow::usable) == 1);
        for (const ui::ModRow& row : rows) {
            ui::Surface surface;
            const ui::NativePainter painter(surface, (*art)->palette, (*art)->fonts.get());
            const auto lines = ui::wrap_paragraphs(painter, ui::kHelpBoxText, row.details, ui::kHelpBoxTextWidth);
            const render::Point first =
                ui::draw_help_box(surface, painter, *(*art)->help->box, row.title, lines.size());
            INFO(row.details << "\n" << lines.size() << " lines, the first one at " << first.y);
            constexpr std::int32_t kFrame = 20;  // of the box above its title and below its text
            CHECK(first.y >= kFrame);
            CHECK(first.y + static_cast<std::int32_t>(lines.size()) * ui::kHelpBoxPitch <= ui::kScreenSize.h - kFrame);
        }
    }
    fs::remove_all(root);
}

// OPENMOO2_SCREEN_DUMP: a folder for the pictures.
TEST_CASE("mod choice: the longest box before a new game fits the screen (#1728, needs MOO2_LBX_DIR)",
          "[app][mods][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path root = test::unique_root("openmoo2-mod-box");
    // One of each kind, with the longest ids: a changed one, a changed one with a mistake, one with a mistake, others
    // that are not to be found.
    const std::string tail = "." + std::string(70, 'm');
    test::ModFiles usable = test::mod_files("test" + tail + "a", R"("council.interval": 20)");
    for (auto& [name, text] : usable) {
        text = name.starts_with("text/") ? std::string{R"({"title": "A"})"} : text;
    }
    test::write_mod(root / "a.ommod", usable);
    test::write_mod(root / "b.ommod", test::mod_files("test" + tail + "b", R"("council.interval.of.nothing": 20)"));
    Menu game(dir, save::SidecarMode::modern);
    game.options.mods_dir = root.string();
    for (const char* name : {"a", "b", "c", "d"}) {
        game.session.mods.push_back("test" + tail + name + ":12345678");
    }
    const auto art = ui::load_notice_box_art(*game.session.assets);
    const auto fonts = game.session.assets->fonts();
    REQUIRE(art.has_value());
    REQUIRE(fonts.has_value());
    const std::vector<std::string> wished = game.session.mods;
    for (const Language language : {Language::english, Language::german}) {
        game.session.language = language;
        game.session.mods = wished;
        const std::string told = app::take_mods(game.options, game.session);
        INFO(told);
        for (const char* hint : {"before every new game until", "Every new game names", "vor jedem neuen Spiel, bis",
                                 "nennt jedes neue Spiel"}) {  // both ways it ends
            CHECK((told.find(hint) != std::string::npos) ==
                  ((language == Language::german) == (std::string_view{hint}.find("neue") != std::string::npos)));
        }
        ui::Surface menu, surface;
        game.stack.draw(menu);
        game.stack.draw(surface);
        ui::NoticeBoxScreen(*art, *fonts, render::utf8_to_font_text(told)).draw(surface);
        const auto pixels = surface.pixels().pixels();
        const auto untouched = [&](std::size_t line) {
            return std::ranges::equal(pixels.subspan(line * 640, 640), menu.pixels().pixels().subspan(line * 640, 640));
        };
        CHECK(untouched(4));
        CHECK(untouched(475));
        CHECK_FALSE(untouched(240));
        if (const std::string shots = content::environment_variable("OPENMOO2_SCREEN_DUMP"); !shots.empty()) {
            const formats::Palette pal = surface.rgb_palette();
            std::vector<std::uint8_t> rgb;
            for (const std::uint8_t i : pixels) {
                rgb.insert(rgb.end(), {pal.colors[i].r, pal.colors[i].g, pal.colors[i].b});
            }
            const auto png = formats::encode_png_rgb(640, 480, rgb);
            std::ofstream(fs::path{shots} / (language == Language::german ? "mods-box-de.png" : "mods-box-en.png"),
                          std::ios::binary)
                .write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
        }
    }
    fs::remove_all(root);
}

// A save of an older program may hold numbers that no mod may bring today (#1983): it opens and goes on.
TEST_CASE("game with a mod: a save from before the limits opens and goes on (needs MOO2_LBX_DIR)",
          "[app][mods][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path root = test::unique_root("openmoo2-mod-old-numbers");
    fs::create_directories(root);
    const fs::path file = root / "OLD.omsave";
    const RuleChangeLines old{
        std::vector<std::string>{"design.hull 5 0 40000", "design.weapon 5 0 250", "leaders.max_per_kind 0 0 6"}};
    {
        Menu game(dir, save::SidecarMode::modern);
        begin(game);
        REQUIRE(game.session.sidecar);
        CHECK_FALSE(game.session.rules.new_game_fault(old).empty());
        CHECK(game.session.rules.fault(old).empty());
        game.session.sidecar->rule_changes = old;
        REQUIRE(app::write_game_save(game.session, *game.session.save, file).empty());
    }
    Menu game(dir, save::SidecarMode::modern);
    game.options.load = file.string();
    game.session.save_dir = root / "saves";
    const auto map = app::open_galaxy_map(game.options, game.session);
    INFO((map ? std::string{} : map.error()));
    REQUIRE(map.has_value());
    test::through_the_windows(game.session);
    CHECK(app::play_rules(game.session)->design.hull[5][0] == 20000);
    CHECK(app::play_rules(game.session)->leaders.max_per_kind == 4);
    CHECK(app::play_rules(game.session)->design.stop_sums);
    end_turns(game.session, 3);
    REQUIRE(game.session.sidecar);
    CHECK(game.session.sidecar->rule_changes == old);  // the save keeps what it held
    fs::remove_all(root);
}

// The switches of a mod (#2942): from the Rules window into the game, and on without the mod. What the player has of
// his own in the settings never gets them. OPENMOO2_SCREEN_DUMP: a folder for the pictures.
TEST_CASE(
    "game with a mod: its switches are laid over the player's rules, and the save goes on without it (needs "
    "MOO2_LBX_DIR)",
    "[app][mods][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path root = test::unique_root("openmoo2-mod-borders");
    fs::create_directories(root / "mods");
    fs::copy(fs::path(OPENMOO2_SOURCE_DIR) / "examples" / "mods" / "quiet-borders", root / "mods" / "quiet-borders",
             fs::copy_options::recursive);
    // The sample names the first version that knows switches; a build on the way there has a lower number.
    const fs::path main = root / "mods" / "quiet-borders" / "mod.json";
    std::string head = bytes_of_file(main);
    const std::string needs = "\"needs_game\": \"0.174.0\"";
    REQUIRE(head.find(needs) != std::string::npos);
    const Version own = version();
    head.replace(head.find(needs), needs.size(),
                 std::format("\"needs_game\": \"{}.{}.{}\"", own.major, own.minor, own.patch));
    std::ofstream(main, std::ios::binary) << head;
    const fs::path file = root / "SAVE1.omsave";
    const std::string holes = "opt.galaxy.no_wormholes", monsters = "opt.galaxy.rare_space_monsters";
    const auto on = [](const app::Session& s, const std::string& id) {
        return std::ranges::find(s.sidecar->options, id) != s.sidecar->options.end();
    };
    std::string at_the_end;
    {
        Menu game(dir, save::SidecarMode::modern);
        with_mods(game, root / "mods");
        game.session.mods = {"example.quiet-borders:folder"};
        std::vector<std::string> kept;
        game.session.remember_rules = [&](bool, const std::vector<std::string>& words) { kept = words; };
        begin(game);
        REQUIRE(game.session.sidecar);
        CHECK(on(game.session, holes));
        CHECK(on(game.session, monsters));
        CHECK(kept == std::vector<std::string>{"recommended"});
        CHECK(game.session.rules_against_mods.empty());
        end_turns(game.session, 2);
        REQUIRE(app::write_game_save(game.session, *game.session.save, file).empty());
        end_turns(game.session, 3);
        REQUIRE(app::write_game_save(game.session, *game.session.save, root / "END1.omsave").empty());
        at_the_end = bytes_of_file(root / "END1.omsave");
    }
    // One of them switched off in the window: that counts, now and in the next new game.
    std::vector<std::string> against;
    for (const bool again : {false, true}) {
        CAPTURE(again);
        Menu game(dir, save::SidecarMode::modern);
        with_mods(game, root / "mods");
        game.session.mods = {"example.quiet-borders:folder"};
        game.session.rules_against_mods = against;
        game.session.remember_against_mods = [&](const std::vector<std::string>& now) { against = now; };
        press(game.stack, ui::Key::character, 'n');
        click(game.stack, kAcceptOptions);
        if (!again) {
            press(game.stack, ui::Key::tab);
            const auto& window = dynamic_cast<const ui::RulesScreen&>(*game.stack.top());
            for (int n = 0;
                 n < 300 && (!window.state().cursor || window.page_rows()[*window.state().cursor]->id != holes); ++n) {
                press(game.stack, ui::Key::down);
            }
            press(game.stack, ui::Key::space);
        }
        press(game.stack, ui::Key::enter);
        REQUIRE(game.stack.top()->name() == "race-select");
        CHECK(against == std::vector<std::string>{"example.quiet-borders:-" + holes});
        CHECK_FALSE(std::ranges::count(game.session.new_game_rule_options, holes) > 0);
        CHECK(std::ranges::count(game.session.new_game_rule_options, monsters) == 1);
    }
    // The window in both languages at both sizes, with a marked line and its help box in larger letters, too.
    const std::string shots = content::environment_variable("OPENMOO2_SCREEN_DUMP");
    for (const Language language : {Language::english, Language::german}) {
        for (const render::Size canvas : {render::Size{640, 480}, {1280, 540}}) {
            Menu game(dir, save::SidecarMode::modern);
            with_mods(game, root / "mods");
            game.session.language = language;
            game.session.mods = {"example.quiet-borders:folder"};
            press(game.stack, ui::Key::character, 'n');
            click(game.stack, kAcceptOptions);
            REQUIRE(game.stack.top()->name() == "rules");
            game.stack.set_canvas(canvas);
            const auto picture = [&](std::string_view what) {
                ui::Surface surface;
                surface.set_size(canvas);
                game.stack.draw(surface);
                CHECK(std::ranges::any_of(surface.pixels().pixels(), [](std::uint8_t p) { return p != 0; }));
                if (shots.empty()) {
                    return;
                }
                const formats::Palette pal = surface.rgb_palette();
                std::vector<std::uint8_t> rgb;
                for (const std::uint8_t i : surface.pixels().pixels()) {
                    rgb.insert(rgb.end(), {pal.colors[i].r, pal.colors[i].g, pal.colors[i].b});
                }
                const auto png = formats::encode_png_rgb(static_cast<std::uint32_t>(canvas.w),
                                                         static_cast<std::uint32_t>(canvas.h), rgb);
                std::ofstream(fs::path{shots} / std::format("mod-switches-{}-{}-{}.png", what, canvas.w,
                                                            language == Language::german ? "de" : "en"),
                              std::ios::binary)
                    .write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
            };
            press(game.stack, ui::Key::tab);
            picture("open");
            const auto& window = dynamic_cast<const ui::RulesScreen&>(*game.stack.top());
            while (!window.state().cursor || window.page_rows()[*window.state().cursor]->id != holes) {
                press(game.stack, ui::Key::down);
            }
            picture("marked");
            press(game.stack, ui::Key::character, 'e');
            CHECK(game.stack.top()->name() != "rules");
            picture("help");
            press(game.stack, ui::Key::escape);
            press(game.stack, ui::Key::space);
            picture("own");
            press(game.stack, ui::Key::character, 'g');
            REQUIRE(game.stack.top()->name() == "galaxy-settings");
            press(game.stack, ui::Key::character, 'o');
            for (std::size_t n = 0; n < sim::galaxy_settings().size() &&
                                    dynamic_cast<const ui::GalaxySettingsScreen&>(*game.stack.top()).mod_note().empty();
                 ++n) {
                press(game.stack, ui::Key::down);
            }
            picture("galaxy");
            // The help box of that row names the mod, too (#3026).
            const auto row = dynamic_cast<const ui::GalaxySettingsScreen&>(*game.stack.top()).cursor();
            ui::InputEvent right;
            right.type = ui::InputEvent::Type::mouse_down;
            right.button = ui::MouseButton::right;
            right.pos = middle(ui::galaxy_row_rect(row, canvas));
            game.stack.handle(right);
            settle(game.stack);
            REQUIRE(game.stack.top()->name() == "help-box");
            CHECK(dynamic_cast<const ui::HelpBoxScreen&>(*game.stack.top())
                      .text()
                      .starts_with(language == Language::german ? "Vom Mod" : "Set by the mod"));
        }
    }
    // The mod is gone: the game has its rules and plays the same turns.
    fs::remove_all(root / "mods");
    {
        Menu game(dir, save::SidecarMode::modern);
        game.options.load = file.string();
        const auto map = app::open_galaxy_map(game.options, game.session);
        INFO((map ? std::string{} : map.error()));
        REQUIRE(map.has_value());
        CHECK(on(game.session, holes));
        CHECK(on(game.session, monsters));
        CHECK(game.session.sidecar->mods.empty());
        end_turns(game.session, 3);
        REQUIRE(app::write_game_save(game.session, *game.session.save, root / "END2.omsave").empty());
        CHECK(bytes_of_file(root / "END2.omsave") == at_the_end);
    }
    fs::remove_all(root);
}

// The page before the Rules window counts with the galaxy the mods make (#3026), and the windows with the mods as they
// are after a visit to the window Mods.
TEST_CASE(
    "game with a mod: room for the empires follows its galaxy, and F10 over the rules counts at once (needs "
    "MOO2_LBX_DIR)",
    "[app][mods][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path root = test::unique_root("openmoo2-mod-room");
    const auto add = [&root](const std::string& name, const std::string& id) {
        auto files = test::mod_files("test." + name, {});
        files.back().second = "{\"switches\": {\"" + id + "\": true}}";
        for (const auto& [file, text] : files) {
            fs::create_directories((root / name / file).parent_path());
            std::ofstream(root / name / file, std::ios::binary) << text;
        }
    };
    add("many", "opt.galaxy.triple_stars");
    add("few", "opt.galaxy.half_stars");
    const auto players = [](Menu& game) {
        return int{dynamic_cast<const ui::NewGameOptionsScreen&>(*game.stack.top()).state().settings.players};
    };
    const int plain = sim::most_empires(0, {});
    for (const std::string name : {"", "few", "many"}) {
        CAPTURE(name);
        Menu game(dir, save::SidecarMode::modern);
        with_mods(game, root);
        game.session.options.new_game.galaxy_size = 0;
        game.session.options.new_game.players = 13;
        if (!name.empty()) {
            game.session.mods = {"test." + name + ":folder"};
        }
        const int looks = app::mod_folder_looks();
        press(game.stack, ui::Key::character, 'n');
        const int there = players(game);
        CHECK((name.empty() ? there == plain : name == "few" ? there < plain : there == 13));
        CHECK(app::mod_folder_looks() == looks + (name.empty() ? 0 : 1));  // once, not in every picture
        if (name != "many") {
            continue;
        }
        click(game.stack, kAcceptOptions);
        REQUIRE(game.stack.top()->name() == "rules");
        press(game.stack, ui::Key::enter);
        REQUIRE(game.stack.top()->name() == "race-select");
        press(game.stack, ui::Key::escape);
        CHECK(players(game) == 13);
        // Over the Rules window the other mod takes its place.
        click(game.stack, kAcceptOptions);
        game.session.mods = {"-test.many:folder", "test.few:folder"};
        settle(game.stack);
        press(game.stack, ui::Key::enter);
        REQUIRE(game.stack.top()->name() == "race-select");
        CHECK(std::ranges::count(game.session.new_game_rule_options, "opt.galaxy.half_stars") == 1);
        CHECK(std::ranges::count(game.session.new_game_rule_options, "opt.galaxy.triple_stars") == 0);
        press(game.stack, ui::Key::escape);
        CHECK(players(game) < plain);
        // Its author changes the folder while the Rules window is open, and switches it off and on: the list of the
        // mods is the same as before, and the new text counts all the same (#2942).
        click(game.stack, kAcceptOptions);
        REQUIRE(game.stack.top()->name() == "rules");
        std::ofstream(root / "few" / "rules" / "numbers.json", std::ios::binary)
            << R"({"switches": {"opt.galaxy.no_nebulae": true}})";
        const std::vector<std::string> list = game.session.mods;
        const auto shelf = std::make_shared<app::ModShelf>(app::look_at_mods(game.options, game.session));
        const auto few = std::ranges::find(shelf->files, "test.few", [](const app::ModFile& f) { return f.id(); });
        REQUIRE(few != shelf->files.end());
        const auto actions = app::mod_actions(game.session, shelf);
        (void)actions.toggle(static_cast<std::size_t>(few - shelf->files.begin()));
        (void)actions.toggle(static_cast<std::size_t>(few - shelf->files.begin()));
        REQUIRE(game.session.mods == list);
        settle(game.stack);
        press(game.stack, ui::Key::enter);
        REQUIRE(game.stack.top()->name() == "race-select");
        CHECK(std::ranges::count(game.session.new_game_rule_options, "opt.galaxy.no_nebulae") == 1);
        CHECK(std::ranges::count(game.session.new_game_rule_options, "opt.galaxy.half_stars") == 0);
    }
    fs::remove_all(root);
}
