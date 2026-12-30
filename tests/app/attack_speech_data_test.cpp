// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated (#870): a computer empire that attacks as it had planned in secret says why before the popup that names
// it. The scene in a turn played through, saved and left at every place, in a turn saved by a program without the
// scene, in Classic, in the recording and without the file of its texts. Runs when MOO2_LBX_DIR names the data folder
// and OPENMOO2_SPEECH_SAVE a save whose next turn holds such an attack.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "../../src/app/src/game_inputs.hpp"
#include "../net/bad_line.hpp"
#include "../test_tmp.hpp"
#include "battle_play.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/net_game.hpp"
#include "openmoo2/app/replay_record.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/remake_save.hpp"
#include "save_differences.hpp"

using namespace openmoo2;
using namespace openmoo2::test;
namespace fs = std::filesystem;

namespace {

constexpr const char* kScene = "audience";
constexpr const char* kPopup = "battle-attacked";
constexpr int kSpeechAnswer = 10;  // the scene's number in a saved turn

// What the tests need, else they are skipped.
struct Given {
    std::string data = content::environment_variable("MOO2_LBX_DIR");
    Case turn;
    fs::path folder = unique_root("openmoo2-attack-speech");
    std::shared_ptr<const content::GameRules> rules;

    Given() {
        const std::string save = content::environment_variable("OPENMOO2_SPEECH_SAVE");
        if (data.empty() || save.empty()) {
            SKIP("MOO2_LBX_DIR or OPENMOO2_SPEECH_SAVE is not set");
        }
        turn.save = content::from_utf8(save);
        auto loaded = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
        REQUIRE(loaded);
        rules = std::make_shared<const content::GameRules>(std::move(*loaded));
        fs::create_directories(folder);
    }
    ~Given() { fs::remove_all(folder); }
    Given(const Given&) = delete;
    Given& operator=(const Given&) = delete;
    Given(Given&&) = delete;
    Given& operator=(Given&&) = delete;
};

// Runs until this window is open (or another one that waits for the player).
void run_to_window(Game& g) {
    for (int n = 0; n < 400 && (g.shown() == "turn-battles" || g.shown() == "galaxy-map"); ++n) {
        g.run(1);
    }
}
// Clicks through the rest of the turn; the windows in their order.
std::vector<std::string> walk(Game& g) {
    std::vector<std::string> out;
    std::size_t next = 0;
    int same = 0;  // clicks on the window that is open
    for (int n = 0; n < 20000 && g.session.save->header.stardate_x10 < g.until; ++n) {
        const std::string shown = g.shown();
        if (shown != "turn-battles" && shown != "galaxy-map" && (out.empty() || out.back() != shown)) {
            out.push_back(shown);
            same = 0;
        }
        if (same++ < 20) {
            g.click({320, 300});
        } else {
            g.answer({}, next);  // the council of this turn: one place after the other until one is an answer
        }
        g.run(20);
    }
    INFO("last window " << (out.empty() ? std::string{} : out.back()) << ", now " << g.shown());
    CHECK(g.session.save->header.stardate_x10 == g.until);
    return out;
}
std::vector<std::string> record_of(Game& g, const fs::path& file) {
    REQUIRE(app::write_quick_save(g.session, file).empty());
    auto saved = save::read_remake_save_file(file);
    REQUIRE(saved);
    return saved->turn;
}

}  // namespace

TEST_CASE("attack speech: the leader speaks before the popup of the attack, also from a save (#870)",
          "[app][turn][data]") {
    const Given given;
    for (const auto mode : {save::SidecarMode::modern, save::SidecarMode::classic}) {
        INFO("mode " << static_cast<int>(mode));
        auto g = open(given.turn.save, given.data, mode, given.rules, given.folder);
        g->until = g->session.save->header.stardate_x10 + 1;
        g->session.comforts.replays = mode == save::SidecarMode::modern;
        g->end_turn(given.turn);
        const std::vector<std::string> windows = walk(*g);
        CHECK_FALSE(app::replay_image(*g->session.save).empty());
        REQUIRE(windows.size() >= 2);
        CHECK(windows[0] == kScene);
        CHECK(windows[1] == kPopup);
        CHECK(std::ranges::count(windows, kScene) == 1);
        if (mode == save::SidecarMode::modern) {
            // The recording cannot compute this turn again, its player's texts are not in it: it is taken as it was.
            REQUIRE(g->session.replay.record() != nullptr);
            REQUIRE_FALSE(g->session.replay.record()->entries.empty());
            CHECK(g->session.replay.record()->entries.back().kind == app::ReplayEntry::Kind::taken);
        }
    }
    const Played through = play(given.turn, given.data, given.rules, given.folder, false);
    const Played left = play(given.turn, given.data, given.rules, given.folder, true);
    CHECK(left.loads >= 3);
    CHECK_FALSE(through.game.empty());
    CHECK(save_test::differences(left.game, through.game, {}) == "");
    CHECK(left.log == through.log);
}

TEST_CASE("attack speech: a turn saved by a program without the scene goes on as it was played (#870)",
          "[app][turn][data]") {
    const Given given;
    const auto to_scene = [&given] {
        auto g = open(given.turn.save, given.data, save::SidecarMode::modern, given.rules, given.folder);
        g->until = g->session.save->header.stardate_x10 + 1;
        g->end_turn(given.turn);
        run_to_window(*g);
        REQUIRE(g->shown() == kScene);
        return g;
    };
    // The record while the scene is open is, but for "told", what the older program wrote at the popup: it had drawn
    // nothing in between.
    const fs::path file = given.folder / "OLD.omsave";
    auto g = to_scene();
    const int until = g->until;
    {
        // A run of several turns ends here, the player has to look (#294).
        auto run = open(given.turn.save, given.data, save::SidecarMode::modern, given.rules, given.folder);
        run->session.run.active = true;
        run->session.run.limit = 5;
        run->end_turn(given.turn);
        run_to_window(*run);
        CHECK(run->shown() == kScene);
        CHECK_FALSE(run->session.run.active);
    }
    std::vector<std::string> lines = record_of(*g, file);
    REQUIRE_FALSE(lines.empty());
    CHECK(std::ranges::none_of(lines, [](const std::string& l) { return l.starts_with("answer"); }));
    g.reset();
    const auto saved = save::read_remake_save_file(file);
    REQUIRE(saved);
    auto old = *saved;
    const auto check = std::ranges::find_if(old.turn, [](const std::string& l) { return l.starts_with("check "); });
    REQUIRE(check != old.turn.end());
    old.turn.insert(check, "told");
    REQUIRE(save::write_remake_save_file(file, old).has_value());
    g = open(file, given.data, save::SidecarMode::modern, given.rules, given.folder);
    g->until = until;
    run_to_window(*g);
    CHECK(g->shown() == kPopup);
    // Later in the turn: the older record holds the popup's answer and nothing of the scene.
    g->click({320, 300});
    g->run(20);
    run_to_window(*g);
    const std::string later = g->shown();
    CHECK(later != kScene);
    lines = record_of(*g, file);
    const std::string scene = "answer " + std::to_string(kSpeechAnswer) + " ";
    CHECK(std::ranges::none_of(lines, [&scene](const std::string& l) { return l.starts_with(scene); }));
    const std::vector<std::string> rest = walk(*g);
    const auto end = app::replay_image(*g->session.save);
    g = open(file, given.data, save::SidecarMode::modern, given.rules, given.folder);
    g->until = until;
    run_to_window(*g);
    CHECK(g->shown() == later);
    CHECK(walk(*g) == rest);
    CHECK(save_test::differences(app::replay_image(*g->session.save), end, {}) == "");
    // The new program's own record holds the scene's answer, the number of wordings.
    g = to_scene();
    g->click({320, 300});
    g->run(20);
    g->click({320, 300});
    g->run(60);
    run_to_window(*g);
    REQUIRE(g->shown() == kPopup);
    lines = record_of(*g, file);
    CHECK(std::ranges::any_of(lines, [&scene](const std::string& l) { return l.starts_with(scene); }));
}

TEST_CASE("attack speech: a run of turns reads it and the reports away when battles do not stop it (#1443)",
          "[app][turn][run][data]") {
    constexpr std::size_t kTacticalOff = 0x106;  // header byte: battles are calculated
    const Given given;
    // An open network game whose people all sit here, or whose only guest has fallen, changes nothing (#2489).
    std::int64_t now = 0;
    const auto line = std::make_shared<bad_line::Connector>(now, bad_line::Weather{}, 1);
    const auto run_with = [&](bool battles, bool diplomacy, bool by_hand, bool net = false) {
        auto g = open(given.turn.save, given.data, save::SidecarMode::modern, given.rules, given.folder);
        auto game = std::make_shared<save::SaveFile>(*g->session.save);
        game->header.raw[kTacticalOff] = by_hand ? 0 : 1;
        g->session.save = std::move(game);
        g->session.comforts.run_turns = true;
        g->session.comforts.stop_battles = battles;
        g->session.comforts.stop_diplomacy = diplomacy;
        g->session.run.active = true;
        g->session.run.limit = 5;
        g->until = g->session.save->header.stardate_x10 + 1;
        if (net) {
            auto hosted = std::make_shared<app::HostedGame>(g->session, line, [&now] { return ++now; });
            REQUIRE(hosted->open({}).has_value());
            g->session.net_game = hosted;
        }
        g->end_turn(given.turn);
        run_to_window(*g);
        g->session.net_game.reset();
        return g;
    };
    const auto noted = [](const Game& g) { return g.session.run.note_english; };
    // On: the first window ends the run, as before.
    auto g = run_with(true, false, false);
    CHECK(g->shown() == kScene);
    CHECK(noted(*g) == "Run stopped at a battle.");
    CHECK(noted(*run_with(false, false, false, true)) != "Run stopped at a battle.");
    // Off: neither the speech, nor the popup, nor the report opens. What stops the run is something else.
    g = run_with(false, false, false);
    INFO("shown " << g->shown() << ", " << noted(*g));
    CHECK(noted(*g) != "Run stopped at a battle.");
    CHECK(g->shown() != kScene);
    CHECK(g->shown() != kPopup);
    CHECK(g->shown() != "combat-report");
    const std::vector<std::string> rest = walk(*g);
    // The message log tells of the attack, and the game is that of a single turn with every window clicked away.
    auto single = open(given.turn.save, given.data, save::SidecarMode::modern, given.rules, given.folder);
    {
        auto game = std::make_shared<save::SaveFile>(*single->session.save);
        game->header.raw[kTacticalOff] = 1;
        single->session.save = std::move(game);
    }
    single->until = g->until;
    single->end_turn(given.turn);
    const std::vector<std::string> windows = walk(*single);
    REQUIRE(windows.size() > rest.size());
    CHECK(save_test::differences(app::replay_image(*g->session.save), app::replay_image(*single->session.save), {}) ==
          "");
    CHECK(app::make_sidecar(g->session).message_log == app::make_sidecar(single->session).message_log);
    // The speech is diplomacy, too.
    CHECK(run_with(false, true, false)->shown() == kScene);
    // Before a battle by hand the player sees who attacks.
    CHECK(run_with(false, false, true)->shown() == kScene);
}

TEST_CASE("attack speech: without the file of its texts the turn is given up, and goes on with it (#870)",
          "[app][turn][data]") {
    const Given given;
    const fs::path some = given.folder / "data";
    fs::create_directories(some);
    constexpr std::uintmax_t kLargest = 64U << 20U;  // with the scene's pictures, without most of the videos
    for (const auto& f : fs::directory_iterator(content::from_utf8(given.data))) {
        const std::string name = content::to_upper_ascii(content::to_utf8(f.path().filename()));
        if (f.is_regular_file() && name.ends_with(".LBX") && f.file_size() <= kLargest) {
            fs::copy_file(f.path(), some / name);
        }
    }
    const fs::path held = some / "DIPLOMSE.LBX";
    test::rename_when_free(held, some / "away");
    auto g = open(given.turn.save, content::to_utf8(some), save::SidecarMode::modern, given.rules, given.folder);
    const auto before = app::replay_image(*g->session.save);
    g->end_turn(given.turn);
    g->run(200);
    CHECK(app::data_file_of(g->session.data_notice) == "DIPLOMSE.LBX");
    CHECK(g->shown() == "galaxy-map");
    CHECK(save_test::differences(app::replay_image(*g->session.save), before, {}) == "");
    test::rename_when_free(some / "away", held);
    g->session.data_notice.clear();
    g->click(given.turn.start.front());
    run_to_window(*g);
    INFO(g->session.data_notice << ", date " << g->session.save->header.stardate_x10 << ", missing "
                                << g->session.data_missing << ", turn " << static_cast<bool>(g->session.turn));
    CHECK(g->shown() == kScene);
}
