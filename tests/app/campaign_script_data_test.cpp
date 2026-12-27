// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The script of a campaign with the player's own data (#159): the question before it runs, the example from its start
// to its end, and a turn that is left in the middle of its battle. Needs MOO2_LBX_DIR; writes into the folder of the
// tests.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "../../src/app/src/campaign_script.hpp"
#include "../campaign/campaign_support.hpp"
#include "../test_tmp.hpp"
#include "battle_play.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/campaign_game.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/research_state.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "openmoo2/ui/titled_box.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

const fs::path kSamples = fs::path(OPENMOO2_SOURCE_DIR) / "docs/design/campaign-format";

// The program with the player's data, without a window.
struct Program {
    app::Options options{};
    app::Session session{};
    ui::ScreenStack stack{};
    int menus = 0;

    Program(const std::string& dir, const fs::path& saves) {
        options.headless = true;
        options.data_dir = dir;
        session.program_mode = session.game_mode = save::SidecarMode::modern;
        auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
        REQUIRE(rules.has_value());
        session.rules = std::make_shared<content::GameRules>(std::move(*rules));
        session.language_chosen = true;
        session.save_dir = saves;
        session.main_menu = [this]() -> ui::Transition {
            ++menus;
            auto menu = app::open_main_menu(options, session);
            REQUIRE(menu.has_value());
            return ui::Transition::restart(std::move(*menu));
        };
        app::install_campaigns(options, session);
        stack.set_fade_speed(0);
        auto menu = app::open_main_menu(options, session);
        INFO((menu ? std::string{} : menu.error()));
        REQUIRE(menu.has_value());
        stack.push(std::move(*menu));
    }
    void press(ui::Key key) {
        ui::InputEvent e;
        e.type = ui::InputEvent::Type::key_down;
        e.key = key;
        stack.next_key_counts();  // no player: the test does not wait
        stack.handle(e);
    }
    [[nodiscard]] std::string shown() { return std::string{stack.top()->name()}; }
    void end_turn(const sim::TurnHooks& hooks = {}) {
        session.pending_reports.clear();
        const std::string error = app::end_turn(session, hooks);
        INFO(error);
        REQUIRE(error.empty());
    }
};

// The game without what belongs to its file: the name, the slot and the switches of the battle.
app::ReplayBytes image_of(const app::Session& s) {
    app::ReplayBytes out = app::replay_image(*s.save);
    std::fill_n(out.begin() + 0x04, 0x25, std::uint8_t{0});
    out[0x43] = 0;
    std::fill_n(out.begin() + save::kBattleSwitchOffset, 5, std::uint8_t{0});
    return out;
}

std::shared_ptr<const campaign::Package> sample(const std::string& name) {
    const auto files = campaign::read_folder(kSamples / name);
    REQUIRE(files.has_value());
    const auto package = campaign::open_package(*files);
    REQUIRE(package.has_value());
    return *package;
}

}  // namespace

TEST_CASE("campaign script: the player is asked before a start and before a loaded game (needs MOO2_LBX_DIR)",
          "[app][campaign][script][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path root = test::unique_root("campaign-script-question");
    fs::create_directories(root / "saves");
    Program p(dir, root / "saves");
    const auto package = sample("the-ledger");
    const auto start = [&] {
        auto started = app::start_campaign(p.options, p.session, package, campaign::Level::normal);
        INFO((started ? std::string{} : started.error()));
        REQUIRE(started.has_value());
        p.stack.request(std::move(*started));
    };
    start();
    REQUIRE(p.shown() == "confirm-box");
    p.press(ui::Key::escape);  // no
    CHECK(p.shown() == "main-menu");
    CHECK_FALSE(p.session.campaign);
    CHECK_FALSE(app::script_allowed(p.session, *package));
    start();
    REQUIRE(p.shown() == "confirm-box");
    p.press(ui::Key::enter);  // yes
    REQUIRE(p.shown() == "galaxy-map");
    REQUIRE(p.session.campaign);
    CHECK(p.session.campaign->script.runs());
    CHECK(p.session.campaign->script.first_texts == std::vector<std::string>{"loan.here"});
    REQUIRE(app::save_to_slot(p.session, 3, "loan").empty());
    start();  // known now
    CHECK(p.shown() == "galaxy-map");

    // Somebody else's program: the save asks. No leads to the main menu, yes to the game with its briefing.
    for (const bool yes : {false, true}) {
        Program q(dir, root / "saves");
        auto game = app::load_game(q.options, q.session, app::game_save_path(q.session, q.session.save_dir, "SAVE3"));
        INFO((game ? std::string{} : game.error()));
        REQUIRE(game.has_value());
        q.stack.request(std::move(*game).transition());
        for (int n = 0; n < 5 && q.shown() != "confirm-box"; ++n) {
            q.stack.tick();
        }
        REQUIRE(q.shown() == "confirm-box");
        q.press(yes ? ui::Key::enter : ui::Key::escape);
        for (int n = 0; n < 5 && q.shown() == "campaign-script"; ++n) {
            q.stack.tick();
        }
        CHECK(q.shown() == (yes ? "galaxy-map" : "main-menu"));
        CHECK(static_cast<bool>(q.session.campaign) == yes);
        std::vector<std::string> texts;
        for (int n = 0; yes && n < 50; ++n) {
            q.stack.tick();
            if (dynamic_cast<const ui::TitledBoxScreen*>(q.stack.top()) != nullptr) {
                texts.push_back(dynamic_cast<const ui::TitledBoxScreen*>(q.stack.top())->text());
                q.press(ui::Key::enter);
            } else if (!texts.empty()) {
                break;
            }
        }
        std::string all;
        for (const std::string& text : texts) {
            all += "[" + text + "]";
        }
        INFO(all);
        CHECK((!yes ||
               std::ranges::any_of(texts, [](const std::string& t) { return t.find("The 200 BC are") != t.npos; })));
    }
}

TEST_CASE("campaign script: the example is played to its end, the same through saves (needs MOO2_LBX_DIR)",
          "[app][campaign][script][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path root = test::unique_root("campaign-script-play");
    fs::create_directories(root / "a");
    fs::create_directories(root / "b");
    Program whole(dir, root / "a"), pieces(dir, root / "b");
    const auto package = sample("the-ledger");
    for (Program* p : {&whole, &pieces}) {
        p->options.seed = 5;
        app::allow_script(p->session, *package, false);
        const auto started = app::start_campaign(p->options, p->session, package, campaign::Level::normal);
        INFO((started ? std::string{} : started.error()));
        REQUIRE(started.has_value());
    }
    const std::int64_t debt = whole.session.campaign->state.variables[0];
    CHECK(debt == 200);
    int turns = 0;
    for (; turns < 150 && !app::campaign_map_ended(whole.session); ++turns) {
        INFO("turn " << turns + 1);
        if (turns % 4 == 0) {
            REQUIRE(app::save_to_slot(pieces.session, 3, "piece").empty());
            const auto map = app::load_into_session(
                pieces.options, pieces.session, app::game_save_path(pieces.session, pieces.session.save_dir, "SAVE3"));
            REQUIRE(map.has_value());
            CHECK((*map)->name() == "galaxy-map");
        }
        whole.end_turn();
        pieces.end_turn();
        REQUIRE(whole.session.campaign->script.end == campaign::ScriptEnd::none);
        REQUIRE(whole.session.campaign->state == pieces.session.campaign->state);
        REQUIRE(whole.session.campaign->script == pieces.session.campaign->script);
        REQUIRE((image_of(whole.session) == image_of(pieces.session)));
        REQUIRE(whole.session.pending_reports == pieces.session.pending_reports);
    }
    WARN("the example ended after " << turns << " turns: " << whole.session.campaign->state.result << ", debt "
                                    << whole.session.campaign->state.variables[0]);
    CHECK(app::campaign_map_ended(whole.session));
}

TEST_CASE("campaign script: a turn left in its battle ends like one played through (needs MOO2_LBX_DIR)",
          "[app][campaign][script][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    // The sample with held ships, and a script that counts the rounds of its battle and pays for them: whatever is told
    // twice or not at all shows in the treasury.
    auto files = campaign::read_folder(kSamples / "the-watch");
    REQUIRE(files.has_value());
    for (auto& [name, text] : files->files) {
        if (name == "campaign.json") {
            text = test::with(text, "\"nodes\": [",
                              "\"variables\": [{ \"id\": \"rounds\", \"type\": \"counter\" }, { \"id\": \"battles\", "
                              "\"type\": \"counter\" }],\n\"script\": \"script/main.lua\",\n\"nodes\": [");
        }
    }
    files->files.emplace_back("script/main.lua", R"lua(
        on("battle_start", function() act.add("battles", 1) act.give_money("player", 1000) end)
        on("battle_round", function(e) act.add("rounds", e.round) end)
        on("turn_end", function(e)
            act.give_money("player", 100 * game.counter("rounds") + 10000 * game.counter("battles"))
        end))lua");
    std::ranges::sort(files->files);
    const auto package = campaign::open_package(*files);
    INFO((package ? std::string{} : campaign::sentences_of(package.error())));
    REQUIRE(package.has_value());

    const fs::path root = test::unique_root("campaign-script-battle");
    fs::create_directories(root);
    Program p(dir, root);
    p.options.seed = 5;
    app::allow_script(p.session, **package, true);
    REQUIRE(app::start_campaign(p.options, p.session, *package, campaign::Level::normal).has_value());
    for (int turn = 1; turn <= 3; ++turn) {
        p.end_turn();
    }
    REQUIRE_FALSE(app::campaign_map_ended(p.session));
    // Read already, and the scientists and the colonies have their work: the first click ends the turn.
    auto research = save::to_research_state(*p.session.save, "script");
    REQUIRE(research.has_value());
    const auto choices = sim::Research(*research, app::play_rules(p.session)->research).human_choices(0);
    REQUIRE((choices.has_value() && !choices->empty()));
    REQUIRE(
        app::issue_command(
            p.session, {.player = 0,
                        .order = sim::ChooseResearch{.field = static_cast<std::uint8_t>(choices->front().field),
                                                     .app = static_cast<std::uint16_t>(choices->front().apps.front())}})
            .ok());
    for (std::uint16_t colony = 0; colony < p.session.save->header.colony_slot_high_water; ++colony) {
        for (int building = 1; building < 49 && p.session.save->colonies[colony].owner == 0; ++building) {
            sim::SetBuildQueue queue{.colony = colony};
            queue.items.fill(-1);
            queue.items[0] = static_cast<std::int16_t>(building);
            if (app::issue_command(p.session, {.player = 0, .order = queue}).ok()) {
                break;
            }
        }
    }
    p.session.pending_reports.clear();
    p.session.pending_news.clear();
    p.session.pending_summary = false;
    const fs::path file = root / "BEFORE.omsave";
    REQUIRE(app::write_quick_save(p.session, file).empty());

    test::scripts_allowed_in_tests = p.session.options.allowed_scripts;
    test::Case c;
    c.save = file;
    const auto rules = std::make_shared<const content::GameRules>(
        *content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules"));
    const test::Played through = test::play(c, dir, rules, root, false);
    const test::Played left = test::play(c, dir, rules, root, true);
    test::scripts_allowed_in_tests.clear();
    WARN(through.battles << " battles, " << left.loads << " loads");
    CHECK(through.battles > 0);
    CHECK(left.loads > 0);
    CHECK(left.game == through.game);
    CHECK(left.log == through.log);
}

TEST_CASE(
    "campaign script: the question and the words of its end fit their boxes in both languages (needs MOO2_LBX_DIR)",
    "[app][campaign][script][data][ui][native]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    Program p(dir, test::unique_root("campaign-script-words"));
    const auto fonts = p.session.assets->fonts();
    REQUIRE(fonts.has_value());
    for (const Language language : {Language::english, Language::german}) {
        p.session.language = language;
        auto question =
            app::ask_for_script(p.session, *sample("the-ledger"), [](bool) { return ui::Transition::stay(); });
        REQUIRE(question.has_value());
        const auto* box = dynamic_cast<const ui::ConfirmBoxScreen*>(question->next.get());
        REQUIRE(box != nullptr);
        CHECK(box->text().find('?') == box->text().size() - 1);  // every letter is one of the game's fonts
        CHECK(ui::titled_box_pages(**fonts, box->text()).size() == 1);
        campaign::ScriptRun run{.end = campaign::ScriptEnd::fault};
        run.state.stop = scripting::ScriptStop{
            .fault = scripting::Fault::memory, .event = scripting::Event::goal_reached, .turn = 1000};
        const std::string stopped = render::utf8_to_font_text(app::script_stopped_text(p.session, run));
        CHECK(stopped.find('?') == std::string::npos);
        CHECK(ui::titled_box_pages(**fonts, stopped).size() == 1);
    }
}
