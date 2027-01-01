// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The script of a campaign with the player's own data (#159): the question before it runs, the example from its start
// to its end, and a turn that is left in the middle of its battle. Needs MOO2_LBX_DIR; writes into the folder of the
// tests.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <filesystem>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "../../src/app/src/campaign_boxes.hpp"
#include "../../src/app/src/campaign_script.hpp"
#include "../campaign/campaign_support.hpp"
#include "../test_tmp.hpp"
#include "battle_play.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/campaign_game.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/app/turn_reports.hpp"
#include "openmoo2/campaign/run.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/research_state.hpp"
#include "openmoo2/save/save_with_sidecar.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/campaign_pages.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "openmoo2/ui/surface.hpp"
#include "openmoo2/ui/titled_box.hpp"
#include "screen_picture.hpp"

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
    void press(ui::Key key, char letter = 0) {
        ui::InputEvent e;
        e.type = ui::InputEvent::Type::key_down;
        e.key = key;
        e.character = letter;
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

TEST_CASE("campaign script: every page of a message says who speaks (#2879) (needs MOO2_LBX_DIR)",
          "[app][campaign][script][data][ui][native]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    Program p(dir, test::unique_root("campaign-message-pages"));
    app::Session& s = p.session;
    const auto fonts = s.assets->fonts();
    REQUIRE(fonts.has_value());
    std::string many;
    for (int i = 0; i < 50; ++i) {
        many += "\\nLine";
    }
    campaign::PackageFiles files = test::small_files();
    files.files[1].second =
        test::with(test::small_texts(), "{ \"title\"",
                   R"({ "news": "The gate is open.\n---\nA second page of the same message.", "many": "Lines:)" + many +
                       "\", \"title\"");
    const auto package = campaign::open_package(std::move(files), campaign::FilesFrom::author);
    REQUIRE(package.has_value());
    app::CampaignGame game{.package = *package, .run = campaign::start_run(**package, campaign::Level::normal, 5)};
    game.run.station = "first";
    using Kind = sim::MissionNews::Kind;
    for (const Language language : {Language::english, Language::german}) {
        s.language = language;
        const bool german = language == Language::german;
        const std::string who = german ? "Kampagne \"Small\"" : "Campaign \"Small\"";
        const std::string tail = german ? "-de" : "-en";
        // Between two turns.
        const auto told = [&](const char* text) {
            return app::news_reports(s, game, {{.kind = Kind::message, .text = text, .script = true}});
        };
        CHECK(told("many").size() == 3);
        for (const std::string& page : told("many")) {
            CHECK(page.starts_with(who + ":"));
            CHECK(ui::titled_box_pages(**fonts, page).size() == 1);
        }
        s.pending_reports = told("news");
        REQUIRE(s.pending_reports.size() == 2);
        for (const char* number : {"1", "2"}) {
            CHECK(s.pending_reports.front().starts_with(who + ":"));
            ui::Transition box = app::next_turn_report(s);
            REQUIRE(box.next != nullptr);
            p.stack.push(std::move(box.next));
            test::picture(p.stack, std::string{"campaign-message-page-"} + number + tail);
            p.press(ui::Key::enter);
        }
        // At the start of a map.
        ui::Transition box =
            app::show_campaign_boxes(s, {{.title = "First", .text = who + ": One.\n---\nTwo.", .head = who}}, {});
        REQUIRE(box.next != nullptr);
        p.stack.push(std::move(box.next));
        for (const char* number : {"1", "2"}) {
            const auto* shown = dynamic_cast<const ui::TitledBoxScreen*>(p.stack.top());
            REQUIRE(shown != nullptr);
            CHECK(shown->text().starts_with(who + ":"));
            test::picture(p.stack, std::string{"campaign-opening-page-"} + number + tail);
            p.press(ui::Key::enter);
        }
    }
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

namespace {
// Two maps, with `story` something told between them; the script fails on the first one, which is won after two turns,
// and greets on the second.
std::shared_ptr<const campaign::Package> two_maps(bool story) {
    auto files = campaign::read_folder(kSamples / "one-map");
    REQUIRE(files.has_value());
    for (auto& [name, text] : files->files) {
        if (name != "campaign.json") {
            continue;
        }
        const auto station = [&text](const char* id) {
            return text.rfind('{', text.find("\"id\": \"" + std::string{id}));
        };
        const std::size_t from = station("colony"), to = station("home");
        REQUIRE((from != std::string::npos && to != std::string::npos && from < to));
        const auto map = [](const std::string& id, const std::string& next) {
            return R"({ "id": ")" + id + R"(", "kind": "map", "title": "colony.title",
"galaxy": { "source": "generated", "seed": 1207, "size": 0, "age": 1, "tech_level": 1 },
"empires": [{ "id": "player", "control": "human" }, { "id": "rival", "control": "computer" }],
"goals": [{ "id": "wait", "need": "required", "points": 10, "when": { "is": "turn_reached", "turn": 2 } }], "links": [{ "on": "won", "to": ")" +
                   next + R"(" }] },
)";
        };
        const std::string told =
            R"({ "id": "told", "kind": "sequence", "title": "colony.title", "steps": [{ "show": "text", "text": "colony.title" }],
"links": [{ "to": "two" }] },
)";
        text = text.substr(0, from) + map("one", story ? "told" : "two") + (story ? told : "") + map("two", "home") +
               text.substr(to);
        text = test::with(text, "\"start\": \"colony\"", "\"start\": \"one\"");
        text = test::with(text, "\"nodes\": [", "\"script\": \"script/main.lua\",\n\"nodes\": [");
    }
    files->files.emplace_back("script/main.lua", R"lua(
        on("turn_end", function() if game.map() == "one" then error("x") end end)
        on("turn_start", function() if game.map() == "two" then act.set_flag("warned", true) end end))lua");
    std::ranges::sort(files->files);
    const auto package = campaign::open_package(*files);
    INFO((package ? std::string{} : campaign::sentences_of(package.error())));
    REQUIRE(package.has_value());
    return *package;
}

bool box_there(Program& p) {
    return dynamic_cast<const ui::TitledBoxScreen*>(p.stack.top()) != nullptr ||
           dynamic_cast<const ui::CampaignPage*>(p.stack.top()) != nullptr;
}

// Reads every box until another screen is on top; its name.
std::string read_on(Program& p) {
    for (int n = 0; n < 200; ++n) {
        if (box_there(p)) {
            p.press(ui::Key::enter);
        } else if (p.shown() == "galaxy-map" && app::campaign_map_ended(p.session)) {
            p.stack.tick();
        } else if (p.shown() != "campaign-script") {
            break;
        } else {
            p.stack.tick();
        }
    }
    return p.shown();
}
}  // namespace

TEST_CASE("campaign script: after a script that stopped the next map asks and begins with it (needs MOO2_LBX_DIR)",
          "[app][campaign][script][saves][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const bool story = GENERATE(false, true);  // whether the campaign tells something between the maps (#1778)
    CAPTURE(story);
    const fs::path root = test::unique_root("campaign-script-maps");
    fs::create_directories(root);
    const auto package = two_maps(story);
    {
        Program p(dir, root);
        app::allow_script(p.session, *package, false);
        REQUIRE(app::start_campaign(p.options, p.session, package, campaign::Level::normal).has_value());
        p.end_turn();
        CHECK(p.session.campaign->script.gone());
        REQUIRE(app::save_to_slot(p.session, 3, "one").empty());
    }
    // Loads a slot with a player who has not said yes, and ends the map when it is not over yet.
    // `refused`: the next map needs another galaxy than comes out.
    const auto finish = [](Program& q, const std::string& slot, bool refused = false) {
        auto game = app::load_game(q.options, q.session, app::game_save_path(q.session, q.session.save_dir, slot));
        INFO((game ? std::string{} : game.error()));
        REQUIRE(game.has_value());
        q.stack.request(std::move(*game).transition());
        CHECK(q.shown() == "galaxy-map");  // the script does not run on this map: nothing to ask
        if (refused) {
            auto changed = std::make_shared<app::CampaignGame>(*q.session.campaign);
            auto other = std::make_shared<campaign::Package>(*changed->package);
            for (campaign::Station& station : other->campaign.stations) {
                station.map.fingerprint = station.id == "two" ? "another galaxy" : station.map.fingerprint;
            }
            changed->package = other;
            q.session.campaign = changed;
        }
        if (!app::campaign_map_ended(q.session)) {
            q.end_turn();
            q.session.pending_reports.clear();
            auto map = app::build_galaxy_map(q.session, "test");
            REQUIRE(map.has_value());
            app::arm_campaign_end(q.session, **map);
            q.stack.reset(std::move(*map));
        }
        REQUIRE(app::campaign_map_ended(q.session));
        if (refused) {
            // Up to the box that says why: the program may end while it stands, and the map is saved already (#2002).
            const auto title = [&q] {
                const auto* box = dynamic_cast<const ui::TitledBoxScreen*>(q.stack.top());
                return box != nullptr ? box->title() : std::string{};
            };
            for (int n = 0; n < 200 && title() != "Campaign"; ++n) {
                if (box_there(q)) {
                    q.press(ui::Key::enter);
                } else {
                    q.stack.tick();
                }
            }
            REQUIRE(title() == "Campaign");
            CHECK(fs::exists(q.session.save_dir / "SAVE10.omsave"));
        }
        CHECK(read_on(q) == (refused ? "main-menu" : "confirm-box"));
    };
    {
        // A no that cannot save says so and asks; a no there comes back to the script, with the map still there.
        Program held(dir, root);
        for (const char* name : {"SAVE10.omsave", "CLOSED.omsave"}) {
            fs::remove_all(root / name);
            fs::create_directories(root / name / "in-the-way");
        }
        finish(held, "SAVE3");
        const auto asked = [&held] {
            const auto* box = dynamic_cast<const ui::ConfirmBoxScreen*>(held.stack.top());
            return box != nullptr ? box->text() : std::string{};
        };
        const std::string script = asked();
        held.press(ui::Key::escape);
        CHECK(asked().find("could not be saved") != std::string::npos);
        held.press(ui::Key::escape);
        CHECK(asked() == script);
        REQUIRE(held.session.campaign);
        CHECK(app::campaign_map_ended(held.session));
        held.press(ui::Key::escape);
        held.press(ui::Key::character, 'y');  // leave all the same; ENTER alone would stay (#2341)
        CHECK(held.shown() == "main-menu");
        CHECK_FALSE(held.session.campaign);
        for (const char* name : {"SAVE10.omsave", "CLOSED.omsave"}) {
            fs::remove_all(root / name);
        }
    }
    {
        // The next map cannot be entered: the finished one is saved before the main menu comes.
        Program stopped(dir, root);
        app::allow_script(stopped.session, *package, false);
        REQUIRE_FALSE(fs::exists(root / "SAVE10.omsave"));
        finish(stopped, "SAVE3", true);
        CHECK_FALSE(stopped.session.campaign);
        CHECK(fs::exists(root / "SAVE10.omsave"));
        fs::remove(root / "SAVE10.omsave");
    }
    {
        Program no(dir, root);
        finish(no, "SAVE3");
        no.press(ui::Key::escape);
        CHECK(no.shown() == "main-menu");
        CHECK_FALSE(no.session.campaign);
    }
    // The finished map is still there; now with a yes.
    Program yes(dir, root);
    finish(yes, "SAVE10");
    yes.press(ui::Key::enter);
    REQUIRE(yes.shown() == "galaxy-map");
    REQUIRE(yes.session.campaign);
    CHECK(yes.session.campaign->run.station == "two");
    CHECK(yes.session.campaign->script.runs());
    CHECK(yes.session.campaign->state.variables[0] == 1);  // it heard of the first turn
    // Nothing is closed and no turn ended: slot 10 holds the new map already (#2002), and the one before is kept.
    const auto station_of = [&root](const std::string& name) {
        const auto saved = save::load_save_with_sidecar(root / (name + ".omsave"));
        REQUIRE(saved.has_value());
        REQUIRE(saved->sidecar.has_value());
        const auto run = campaign::parse_run(saved->sidecar->campaign_run);
        REQUIRE(run.has_value());
        return run->station;
    };
    CHECK(station_of("SAVE10") == "two");
    CHECK(station_of("KEPT1") == "one");
}

TEST_CASE("campaign script: the question can be seen as the first screen of the program (needs MOO2_LBX_DIR)",
          "[app][campaign][script][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path root = test::unique_root("campaign-script-seen");
    fs::create_directories(root);
    const auto package = sample("the-ledger");
    Program p(dir, root);
    app::allow_script(p.session, *package, false);
    REQUIRE(app::start_campaign(p.options, p.session, package, campaign::Level::normal).has_value());
    REQUIRE(app::save_to_slot(p.session, 3, "loan").empty());
    Program q(dir, root);
    q.options.load = content::to_utf8(app::game_save_path(q.session, root, "SAVE3"));
    auto first = app::open_galaxy_map(q.options, q.session);
    REQUIRE(first.has_value());
    ui::ScreenStack stack;
    stack.set_fade_speed(0);
    stack.push(std::move(*first));
    for (int n = 0; n < 5 && stack.top()->name() != "confirm-box"; ++n) {
        stack.tick();
    }
    REQUIRE(stack.top()->name() == "confirm-box");
    ui::Surface surface;  // as new as at the start of the program: its palette is black
    stack.draw(surface);
    const formats::Palette colours = surface.rgb_palette();
    std::set<std::uint8_t> bright;
    for (std::int32_t y = 0; y < surface.height(); ++y) {
        for (std::int32_t x = 0; x < surface.width(); ++x) {
            const std::uint8_t index = surface.pixels().at({x, y});
            const auto& c = colours.colors[index];
            if (c.r > 100 || c.g > 100 || c.b > 100) {
                bright.insert(index);
            }
        }
    }
    CHECK(bright.size() > 10);                                             // the box, its buttons and the letters
    CHECK(colours.colors[surface.pixels().at({0, 0})] == formats::Rgb{});  // on black
}
