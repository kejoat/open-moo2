// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A turn, an order or a new game never goes on without a file of the game data (#541): an error names the file, the
// game stays as it was, and the next try works when the file is back. Made-up data; the [data] test takes files away
// from a copy of the player's own (MOO2_LBX_DIR), below local/tmp of this checkout.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "../../src/app/src/game_inputs.hpp"
#include "../../src/app/src/turn_run.hpp"
#include "../../src/app/src/turn_windows.hpp"
#include "../save/synthetic_save.hpp"
#include "../test_tmp.hpp"
#include "../ui/galaxy_fixture.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/replay_player.hpp"
#include "openmoo2/app/replay_record.hpp"
#include "openmoo2/app/turn_record.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/data_language.hpp"
#include "openmoo2/content/edition.hpp"
#include "openmoo2/content/first_start.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/save/save_with_sidecar.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/screen_stack.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

std::shared_ptr<const content::GameRules> game_rules() {
    auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    return std::make_shared<const content::GameRules>(std::move(*rules));
}

// The game of a session as bytes.
save::Bytes bytes_of_game(const app::Session& s) {
    auto bytes = save::serialize_save(*s.save, "state");
    REQUIRE(bytes.has_value());
    return *bytes;
}

// A file taken out of the folder for as long as this lives.
class Hidden {
public:
    explicit Hidden(fs::path file) : file_(std::move(file)), away_(file_.string() + ".away") {
        test::rename_when_free(file_, away_);
    }
    ~Hidden() { back(); }
    Hidden(const Hidden&) = delete;
    Hidden& operator=(const Hidden&) = delete;
    Hidden(Hidden&&) = delete;
    Hidden& operator=(Hidden&&) = delete;
    void back() {
        std::error_code ec;
        if (fs::exists(away_, ec)) {
            (void)test::try_rename_when_free(away_, file_);
        }
    }

private:
    fs::path file_, away_;
};

// A made-up game with its data folder.
struct Game {
    app::Options options;
    fs::path data;
    app::Session session;
};

void setup(Game& g, const std::string& name, bool first_plays = false) {
    g.data = test::make_galaxy_data(name);
    auto parsed = save::parse_save(test::loadable_galaxy_save_bytes(), "s.gam");
    REQUIRE(parsed.has_value());
    parsed->header.header_u32_0 = save::kFormatVersion;
    if (first_plays) {
        parsed->players.at(0).raw[0x24] = 0;  // the made-up empires are out of the game and take no orders
    }
    for (save::Colony& c : parsed->colonies) {
        c.owner = save::kColonyFreeOwner;
        c.raw[0] = save::kColonyFreeOwner;
    }
    parsed->header.colony_slot_high_water = 10;
    parsed->header.raw[save::kGameModeOffset] = 0;
    parsed->header.raw[save::kDifficultyOffset] = 2;
    parsed->header.stardate_x10 = 35001;
    parsed->header.raw[save::kStardateHighOffset] = 0;
    parsed->header.raw[save::kStardateHighOffset + 1] = 0;
    REQUIRE(save::write_original_save_file(g.data / "SAVE1.GAM", *parsed).has_value());
    g.options.load = (g.data / "SAVE1.GAM").string();
    g.options.data_dir = g.data.string();
    g.session.rules = game_rules();
    g.session.game_mode = save::SidecarMode::classic;
}

// Loads the game.
void load(Game& g) {
    const auto map = app::open_galaxy_map(g.options, g.session);
    INFO((map ? std::string{} : map.error()));
    REQUIRE(map);
    g.session.finish_edition_check(false);  // it reads the files that are taken away
}

// Opens the data folder anew: nothing of it is in memory.
void open_again(Game& g) {
    g.session.assets.reset();
    g.session.files = std::make_unique<content::DataFiles>(g.data);
    app::open_assets(g.session);
}

}  // namespace

TEST_CASE("app: the file an error names (#541)", "[app][turn]") {
    CHECK(app::data_file_of("archive 'TECHNAME.LBX' is not in the data folder 'C:/a.b/c'") == "TECHNAME.LBX");
    CHECK(app::data_file_of("C:/games/data/shipname.lbx: cannot open the file for reading") == "SHIPNAME.LBX");
    CHECK(app::data_file_of("C:\\data\\Rstring0.lbx:0: too short") == "RSTRING0.LBX");
    CHECK(app::data_file_of("C:/X.LBX.d/STARBG.LBX: x") == "STARBG.LBX");
    CHECK(app::data_file_of("colony slot 0: owner 200").empty());
    CHECK(app::data_file_of(".LBX").empty());
    CHECK(app::data_file_of("").empty());
}

TEST_CASE("app: a turn does not run without a file it reads, and runs when it is back (#541)", "[app][turn]") {
    Game whole;
    setup(whole, "openmoo2-safe-turn-whole");
    load(whole);
    REQUIRE(app::end_turn(whole.session).empty());
    const save::Bytes expected = bytes_of_game(whole.session);

    Game g;
    setup(g, "openmoo2-safe-turn");
    for (const bool gone_at_start : {false, true}) {
        for (const std::string& name : test::turn_files()) {
            INFO(name << (gone_at_start ? " missing when the folder is opened" : " taken away later"));
            g.session = app::Session{};
            g.session.rules = whole.session.rules;
            g.session.game_mode = save::SidecarMode::classic;
            load(g);
            std::unique_ptr<Hidden> away;
            if (gone_at_start) {
                away = std::make_unique<Hidden>(g.data / name);
                open_again(g);
            } else {
                open_again(g);
                away = std::make_unique<Hidden>(g.data / name);
            }
            const auto before = g.session.save;
            const save::Bytes bytes = bytes_of_game(g.session);
            const std::string error = app::end_turn(g.session);
            INFO(error);
            CHECK(app::data_file_of(error) == name);
            CHECK(g.session.save == before);
            CHECK((bytes_of_game(g.session) == bytes));
            CHECK(g.session.pending_reports.empty());
            // The button: no other map, and the notice in the player's language.
            for (const Language language : {Language::english, Language::german}) {
                g.session.language = language;
                const ui::Transition t = app::turn_button(g.session, "game");
                CHECK(t.kind == ui::Transition::Kind::stay);
                CHECK(g.session.save == before);
                CHECK(g.session.data_notice.find(name) != std::string::npos);
                CHECK(g.session.data_notice.starts_with(language == Language::german ? "Der Spielzug" : "The turn"));
                g.session.data_notice.clear();
            }
            away->back();
            const std::string again = app::end_turn(g.session);
            INFO(again);
            CHECK(again.empty());
            CHECK((bytes_of_game(g.session) == expected));
        }
    }
}

TEST_CASE("app: the window gets its moments while a longer turn runs, in the Remake only (#2121)", "[app][turn]") {
    for (const auto mode : {save::SidecarMode::classic, save::SidecarMode::modern}) {
        const bool remake = mode == save::SidecarMode::modern;
        INFO((remake ? "remake" : "classic"));
        std::array<save::Bytes, 2> games;
        for (const bool slow : {false, true}) {
            Game g;
            setup(g, "openmoo2-busy-turn");
            g.session.program_mode = g.session.game_mode = mode;
            load(g);
            const auto before = g.session.save;
            int moments = 0;
            std::optional<app::TurnStands> stands;
            // Three moments need little more than half a second; on a busy computer they come much later.
            g.session.test_turn_time = std::chrono::milliseconds{!slow ? 0 : remake ? 5000 : 900};
            g.session.while_turn_runs = [&](const std::function<app::TurnStands()>& until_it_stands) {
                if (++moments == 3) {  // the system ends the program: what has to wait for the turn
                    stands = until_it_stands();
                    CHECK(g.session.save != before);
                }
            };
            (void)app::turn_button(g.session, "game");
            CHECK(g.session.stood_still);
            if (slow && remake) {
                CHECK(moments == 3);
                CHECK(stands == app::TurnStands::happened);
            } else if (!remake) {  // a quick turn of the Remake may be slow on a busy computer
                CHECK(moments == 0);
            }
            games.at(slow ? 1 : 0) = bytes_of_game(g.session);
        }
        CHECK((games[0] == games[1]));
    }
}

TEST_CASE("app: the log's line about a leader needs the texts only, no pictures (#575)", "[app][reports]") {
    Game g;
    setup(g, "openmoo2-leader-line");
    std::vector<std::string> strings(800, "RANK");  // the ranks stand from 776 on
    strings[1] = "%s is better.";                   // the sentence of the window
    test::write_galaxy_file(g.data / "ESTRINGS.LBX", test::make_lbx({test::string_table(strings)}));
    load(g);
    REQUIRE_FALSE(fs::exists(g.data / "OFFICER.LBX"));   // the portraits and signs
    REQUIRE_FALSE(fs::exists(g.data / "MAINPUPS.LBX"));  // the frame
    const std::string line = app::leader_level_sentence(g.session, 3);
    INFO(line);
    CHECK(line.starts_with("RANK "));
    CHECK(line.ends_with(" is better."));
}

TEST_CASE("app: the reports of a seat wait for every text of the summary (#575)", "[app][reports]") {
    Game g;
    setup(g, "openmoo2-summary-file");
    load(g);
    CHECK(app::check_report_data(g.session).empty());
    const Hidden away(g.data / "KENTEXT1.LBX");
    open_again(g);
    CHECK(app::data_file_of(app::check_report_data(g.session)) == "KENTEXT1.LBX");
}

TEST_CASE("app: an order is not carried out without the names it may write (#541)", "[app][commands]") {
    Game g;
    setup(g, "openmoo2-safe-order");
    load(g);
    const auto order = sim::Command{.player = g.session.viewer, .order = sim::NameStar{.star = 0, .name = "NEW"}};
    for (const std::string name : {"TECHNAME.LBX", "KENTEXT1.LBX", "ESTRINGS.LBX"}) {
        INFO(name);
        open_again(g);
        const Hidden away(g.data / name);
        const auto before = g.session.save;
        const sim::CommandResult r = app::issue_command(g.session, order);
        CHECK_FALSE(r.ok());
        CHECK(app::data_file_of(r.message) == name);
        CHECK(g.session.save == before);
        CHECK(g.session.data_notice.find(name) != std::string::npos);
        g.session.data_notice.clear();
    }
    // With the files the answer is the rules' own.
    CHECK(app::data_file_of(app::issue_command(g.session, order).message).empty());
    CHECK(g.session.data_notice.empty());
}

TEST_CASE("app: data of an edition without the later text files still play (#541)", "[app][turn]") {
    Game g;
    setup(g, "openmoo2-safe-turn-old");
    load(g);
    for (const char* name : {"ESTRINGS.LBX", "KENTEXT1.LBX", "JIMTEXT2.LBX", "RSTRING0.LBX", "HESTRNGS.LBX"}) {
        fs::remove(g.data / name);
    }
    open_again(g);
    const std::string error = app::end_turn(g.session);
    INFO(error);
    CHECK(error.empty());
}

TEST_CASE("app: a window that needs a missing file waits for TURN (#541)", "[app][reports]") {
    Game g;
    setup(g, "openmoo2-safe-window");
    load(g);
    CHECK_FALSE(app::hold_question(g.session, "no field is left"));
    CHECK_FALSE(g.session.windows_held);
    CHECK(app::hold_question(g.session, "archive 'SCIENCE.LBX' is not in the data folder"));
    CHECK(g.session.windows_held);
    CHECK(g.session.data_notice.find("SCIENCE.LBX") != std::string::npos);
    auto map = app::build_galaxy_map(g.session, "game");
    REQUIRE(map);
    auto& galaxy = dynamic_cast<ui::GalaxyMapScreen&>(**map);
    const auto before = g.session.save;
    // TURN asks for the window again and does not end the turn.
    CHECK(galaxy.press_turn().kind == ui::Transition::Kind::stay);
    CHECK_FALSE(g.session.windows_held);
    CHECK(galaxy.has_start_prompt());
    CHECK(g.session.save == before);
}

TEST_CASE("app: a turn that never comes to the saved question does not count (#547)", "[app][turn][battle-save]") {
    Game g;
    setup(g, "openmoo2-missed-turn");
    load(g);
    const auto before = g.session.save;
    const save::Bytes bytes = bytes_of_game(g.session);
    const int today = static_cast<int>(before->header.stardate_x10) - 35000;
    const TurnEvent old_line{.kind = EventKind::fleet, .turn = today, .text = "a battle of the last turn"};
    g.session.log.add(old_line);
    // This turn asks nothing at all: an answer is left over, or the place of the save is missing.
    for (const std::vector<std::string>& lines :
         {std::vector<std::string>{"options 0", "answer 0 -1 -1"}, {"options 0", "battle", "step 3"}, {"options 0"}}) {
        INFO(lines.back());
        auto record = app::parse_turn_record(lines);
        REQUIRE(record);
        g.session.turn = std::make_shared<app::TurnRecord>(std::move(*record));
        const std::uint64_t revision = g.session.revision;
        g.session.log.add({.kind = EventKind::fleet, .turn = today + 1, .text = "a battle of the saved turn"});
        ui::ScreenStack stack;
        stack.push(app::turn_screen(g.session, "game"));
        stack.tick();
        CHECK(stack.top()->name() == "galaxy-map");  // the made-up data have no pictures for the notice
        CHECK(g.session.save == before);
        CHECK((bytes_of_game(g.session) == bytes));
        CHECK(g.session.revision == revision);
        CHECK_FALSE(g.session.turn);
        CHECK(g.session.data_notice.empty());
        // The log tells no battle of a turn that has not happened.
        REQUIRE(g.session.log.size() == 1);
        CHECK(g.session.log.events().front() == old_line);
    }
    // The turn itself still runs.
    CHECK(app::end_turn(g.session).empty());
    CHECK(g.session.save != before);
}

TEST_CASE("app: a turn that goes on after loading leaves the player's battle switches alone",
          "[app][turn][battle-save]") {
    Game g;
    setup(g, "openmoo2-loaded-switches");
    load(g);
    const BattleSwitches mine{.fast = true, .moves = false, .missile_warning = false, .shields = true, .grid = false};
    g.session.options.battle = mine;
    int stored = 0;
    g.session.remember_options = [&stored](const GameOptions&) { ++stored; };
    // The turn was begun with other switches, and nobody changed one in it.
    app::TurnRecord record;
    record.options.battle = {.fast = false, .moves = true, .missile_warning = true, .shields = false, .grid = true};
    record.again = true;
    g.session.turn = std::make_shared<app::TurnRecord>(std::move(record));
    const std::string err = app::end_turn(g.session);
    INFO(err);
    REQUIRE(err.empty());
    CHECK(g.session.options.battle == mine);
    CHECK(stored == 0);
}

namespace {

// What a new game and its first turns come to with the data as they are: the error, or the game's bytes.
struct Outcome {
    std::string error{};
    save::Bytes bytes{};
    DataLanguage language = DataLanguage::automatic;  // of the texts it took
};
Outcome play(const fs::path& data, const std::shared_ptr<const content::GameRules>& rules, DataLanguage language) {
    app::Options options;
    options.seed = 4711;
    app::Session s;
    s.rules = rules;
    s.files = std::make_unique<content::DataFiles>(data);
    s.files->choose_language(language);
    const DataLanguage taken = s.files->language();
    app::open_assets(s);
    const sim::NewGameSettings settings;
    auto map = app::start_new_game(options, s, settings, app::NewGameChoices{0, "RULER", 0, std::nullopt});
    if (!map) {
        return {.error = map.error(), .language = taken};
    }
    for (int turn = 0; turn < 3; ++turn) {
        if (std::string error = app::end_turn(s); !error.empty()) {
            return {.error = std::move(error), .language = taken};
        }
    }
    return {.bytes = bytes_of_game(s), .language = taken};
}

}  // namespace

// Every archive of the data in turn, not only the ones the program is known to read: without it a new game and its
// first turns are an error that names it, or the game is the same byte by byte. Data with several languages: the one of
// the whole data is chosen, as in the settings. Else the program would take another whole language when a file of its
// own is gone (#1980), and the names in the game would be those of that language (#2852).
TEST_CASE("app: no missing file of the player's data changes the game (#541)", "[app][turn][data]") {
    const std::string source = content::environment_variable("MOO2_LBX_DIR");
    if (source.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path data = test::unique_root("safe-turn-data", fs::path(OPENMOO2_SOURCE_DIR) / "local" / "tmp");
    fs::create_directories(data);
    constexpr std::uintmax_t kLargest = 8U << 20U;  // videos, music and the rooms of the audiences stay out
    std::vector<std::string> names;
    for (const auto& file : fs::directory_iterator(content::from_utf8(source))) {
        std::string name = content::to_upper_ascii(content::to_utf8(file.path().filename()));
        if (file.is_regular_file() && name.ends_with(".LBX") && file.file_size() <= kLargest) {
            fs::copy_file(file.path(), data / name);
            names.push_back(std::move(name));
        }
    }
    REQUIRE(names.size() > 100);
    const auto rules = game_rules();
    const Outcome whole = play(data, rules, DataLanguage::automatic);
    INFO(whole.error);
    REQUIRE(whole.error.empty());
    int needed = 0;
    for (const std::string& name : names) {
        INFO(name);
        const Hidden away(data / name);
        const Outcome without = play(data, rules, whole.language);
        INFO(without.error);
        if (without.language != whole.language) {  // English without its first file beside others is not there at all
            CHECK(name == content::language_files(whole.language).e_strings);
            continue;
        }
        if (without.error.empty()) {
            CHECK((without.bytes == whole.bytes));
        } else {
            CHECK(app::data_file_of(without.error) == name);
            // The start names it, too, whatever the language of the data (#1442, #1588).
            content::DataFiles files(data);
            files.choose_language(whole.language);
            const auto missing = content::needed_files_missing(files);
            CHECK(std::ranges::find(missing, name) != missing.end());
            ++needed;
        }
    }
    CHECK(needed >= 12);
}

TEST_CASE("app: a replay that lacks a file says so in the player's language (#2171)", "[app][replay]") {
    for (const Language language : {Language::english, Language::german}) {
        const bool german = language == Language::german;
        for (const bool order_first : {true, false}) {
            INFO((german ? "German, " : "English, ") << (order_first ? "at an order" : "at a turn"));
            Game g;
            setup(g, "openmoo2-replay-file", order_first);
            g.session.game_mode = save::SidecarMode::modern;
            load(g);
            g.session.comforts = ComfortFeatures{};
            g.session.language = language;
            g.session.replay.load(g.session, {});
            if (order_first) {
                const auto order = sim::Command{.player = g.session.viewer, .order = sim::SetTaxRate{.percent = 10}};
                const sim::CommandResult ordered = app::issue_command(g.session, order);
                INFO(ordered.message);
                REQUIRE(ordered.ok());
            } else {
                REQUIRE(app::end_turn(g.session).empty());
            }
            const save::Bytes running = bytes_of_game(g.session);

            auto player = app::ReplayPlayer::open(g.session);
            INFO((player ? std::string{} : player.error()));
            REQUIRE(player);
            {
                const Hidden away(g.data / "TECHNAME.LBX");
                // The player has the names in memory since it was opened: it reads the folder anew.
                app::Session& shadow = (*player)->session();
                shadow.assets.reset();
                shadow.files = std::make_unique<content::DataFiles>(g.data);
                app::open_assets(shadow);
                CHECK_FALSE((*player)->next_turn());
                const std::string& told = (*player)->problem();
                INFO(told);
                CHECK(told.find("TECHNAME.LBX") != std::string::npos);
                CHECK(told.find(german ? "schadet das nicht" : "is not harmed") != std::string::npos);
                CHECK(told.find("archive '") == std::string::npos);
                CHECK(told.find("end turn:") == std::string::npos);
            }
            CHECK((bytes_of_game(g.session) == running));     // the running game is not touched
            auto again = app::ReplayPlayer::open(g.session);  // as the box says: open it again
            REQUIRE(again);
            CHECK((*again)->next_turn());
            CHECK((bytes_of_game((*again)->session()) == running));
        }
        // The whole folder is gone when the replay is opened.
        Game g;
        setup(g, "openmoo2-replay-folder");
        g.session.game_mode = save::SidecarMode::modern;
        load(g);
        g.session.comforts = ComfortFeatures{};
        g.session.language = language;
        g.session.replay.load(g.session, {});
        const Hidden away(g.data);
        const auto player = app::ReplayPlayer::open(g.session);
        REQUIRE_FALSE(player);
        INFO(player.error());
        CHECK(player.error().find(german ? "Die Wiederholung geht nicht" : "The replay cannot start") == 0);
    }
}
