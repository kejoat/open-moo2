// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The sample with three endings (#1778), played from its first word to each of its endings, in both languages, once
// with the keys and once with the mouse; saved and loaded at a choice and behind it. Needs MOO2_LBX_DIR.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../test_tmp.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/campaign_editor.hpp"
#include "openmoo2/app/campaign_game.hpp"
#include "openmoo2/app/data_names.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/campaign/package.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/campaign_pages.hpp"
#include "openmoo2/ui/choice_box.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "openmoo2/ui/titled_box.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

std::string data_folder() {
    return content::environment_variable("MOO2_LBX_DIR");
}

std::shared_ptr<const campaign::Package> sample(const std::string& folder = "three-endings") {
    auto files = campaign::read_folder(fs::path(OPENMOO2_SOURCE_DIR) / "docs/design/campaign-format" / folder);
    REQUIRE(files.has_value());
    auto package = campaign::open_package(std::move(*files));
    INFO((package ? std::string{} : campaign::sentences_of(package.error())));
    REQUIRE(package.has_value());
    return *package;
}

// A program with the player's data and a save folder of its own.
struct Program {
    app::Options options{};
    app::Session session{};
    ui::ScreenStack stack{};
    bool mouse = false;
    std::string read_all{};  // every word that was shown

    Program(const std::string& data, const fs::path& saves, Language language) {
        options.headless = true;
        options.data_dir = data;
        options.seed = 1207;
        session.program_mode = session.game_mode = save::SidecarMode::modern;
        auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
        REQUIRE(rules.has_value());
        session.rules = std::make_shared<content::GameRules>(std::move(*rules));
        session.language = language;
        session.language_chosen = true;
        session.save_dir = saves;
        session.main_menu = [this]() -> ui::Transition {
            auto menu = app::open_main_menu(options, session);
            REQUIRE(menu.has_value());
            return ui::Transition::restart(std::move(*menu));
        };
        app::install_campaigns(options, session);
        stack.set_fade_speed(0);
        auto menu = app::open_main_menu(options, session);
        REQUIRE(menu.has_value());
        stack.push(std::move(*menu));
    }
    void start(const std::shared_ptr<const campaign::Package>& package,
               campaign::Level level = campaign::Level::normal) {
        auto started = app::start_campaign(options, session, package, level);
        INFO((started ? std::string{} : started.error()));
        REQUIRE(started.has_value());
        stack.request(std::move(*started));
    }
    [[nodiscard]] std::string top() { return std::string{stack.top()->name()}; }
    void wait() {
        for (int n = 0; n < ui::kMarkRestTicks; ++n) {
            stack.tick();
        }
    }
    void press(ui::Key k, char character = 0) {
        wait();
        ui::InputEvent e;
        e.type = ui::InputEvent::Type::key_down;
        e.key = k;
        e.character = character;
        stack.handle(e);
    }
    void click(render::Point at) {
        wait();
        const ui::Screen* const before = stack.top();
        for (const auto type : {ui::InputEvent::Type::mouse_down, ui::InputEvent::Type::mouse_up}) {
            ui::InputEvent e;
            e.type = type;
            e.pos = at;
            if (stack.top() == before) {
                stack.handle(e);
            }
        }
    }
    // Reads box after box until the choice, the map or the main menu is the player's; whether it was the choice.
    bool read() {
        int still = 0;
        for (int guard = 0; guard < 400 && still < 5; ++guard) {
            const std::string name = top();
            if (name == "main-menu" || name == "choice-box") {
                return name == "choice-box";
            }
            if (name == "galaxy-map") {
                ++still;
                stack.tick();
                continue;
            }
            still = 0;
            if (const auto* titled = dynamic_cast<const ui::TitledBoxScreen*>(stack.top())) {
                read_all += titled->title() + ": " + titled->text() + "\n";
            } else if (const auto* page = dynamic_cast<const ui::CampaignPage*>(stack.top())) {
                read_all += page->words();
            }
            if (mouse && (name == "titled-box" || name == "campaign-result")) {
                click({320, 240});
            } else {
                press(ui::Key::enter);
            }
        }
        return false;
    }
    [[nodiscard]] const ui::ChoiceBoxScreen& choice() {
        const auto* box = dynamic_cast<const ui::ChoiceBoxScreen*>(stack.top());
        INFO("on top: " << top());
        REQUIRE(box != nullptr);
        return *box;
    }
    void choose(std::size_t option) {
        if (mouse) {
            const auto place = choice().option_rect(option);
            REQUIRE(place.has_value());
            click({place->x + place->w / 2, place->y + place->h / 2});
        } else {
            press(ui::Key::character, static_cast<char>('1' + option));
        }
    }
    // The running map ends so, with these variables, and its end is shown.
    void end_map(const std::string& result, bool chest) {
        REQUIRE(session.campaign);
        auto game = std::make_shared<app::CampaignGame>(*session.campaign);
        game->state.result = result;
        game->state.variables[1] = chest ? 1 : game->state.variables[1];
        session.campaign = game;
        show_end();
    }
    void show_end() {
        auto map = app::build_galaxy_map(session, "test");
        REQUIRE(map.has_value());
        app::arm_campaign_end(session, **map);
        stack.reset(std::move(*map));
    }
    // Whether the player has read this text of the campaign.
    [[nodiscard]] bool has_read(const campaign::Package& package, std::string_view key) const {
        const std::string text = package.texts.find(key, session.language == Language::german ? "de" : "en");
        return read_all.find(render::utf8_to_font_text(text).substr(0, 25)) != std::string::npos;
    }
};

}  // namespace

TEST_CASE("campaign story: the sample to each of its endings, by keys and by mouse (needs MOO2_LBX_DIR)",
          "[app][campaign][data]") {
    const std::string dir = data_folder();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const auto package = sample();
    struct Way {
        std::string first;
        std::size_t option;
        std::string second, ending;
    };
    const std::vector<Way> ways{{"won", 0, "", "harbour"}, {"lost", 1, "won", "tower"}, {"won", 2, "lost", "night"}};
    for (const Language language : {Language::english, Language::german}) {
        for (const bool mouse : {false, true}) {
            for (const Way& way : ways) {
                INFO((language == Language::german ? "de" : "en")
                     << (mouse ? " mouse to " : " keys to ") << way.ending);
                Program p{dir, test::unique_root("campaign-story") / "saves", language};
                p.mouse = mouse;
                p.start(package);
                CHECK(p.top() == "titled-box");  // the letter, over the main menu
                CHECK_FALSE(p.session.campaign);
                CHECK_FALSE(p.read());
                CHECK(p.top() == "galaxy-map");
                CHECK(p.has_read(*package, "letter.two"));
                // The name of the ruler stands in the letter. In plain words: the sign has another code with some data
                // (#2849).
                CHECK(app::data_name(p.session, p.read_all).find('{') == std::string::npos);
                REQUIRE(p.session.campaign);
                CHECK(p.session.campaign->run.station == "lamps");
                CHECK(p.session.campaign->run.variables == std::vector<std::int64_t>{0, 0, 2});

                p.end_map(way.first, way.option == 1);
                REQUIRE(p.read());
                CHECK(p.has_read(*package, "retreat.text") == (way.first == "lost"));
                CHECK(p.choice().options().size() == 3);
                CHECK(p.choice().options()[1].open == (way.option == 1));
                CHECK(p.choice().options()[1].reason.empty() == (way.option == 1));
                if (way.option != 1) {
                    p.choose(1);  // closed: nothing happens
                    REQUIRE(p.top() == "choice-box");
                }
                p.choose(way.option);
                if (!way.second.empty()) {
                    CHECK_FALSE(p.read());
                    REQUIRE(p.session.campaign);
                    CHECK(p.session.campaign->run.station == "storm");
                    CHECK(p.session.campaign->run.decisions.size() == 1);
                    CHECK(p.has_read(*package, "storm.briefing.beaten") == (way.first == "lost"));
                    p.end_map(way.second, false);
                }
                CHECK_FALSE(p.read());
                CHECK(p.top() == "main-menu");
                CHECK_FALSE(p.session.campaign);
                CHECK(p.has_read(*package, "dawn.text") == (way.ending != "night"));
                for (const std::string ending : {"harbour", "tower", "night"}) {
                    CHECK(p.has_read(*package, ending + ".text") == (ending == way.ending));
                }
            }
        }
    }
}

TEST_CASE("campaign story: saved and loaded at a choice and behind it (needs MOO2_LBX_DIR)",
          "[app][campaign][saves][data]") {
    const std::string dir = data_folder();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path saves = test::unique_root("campaign-story-saves") / "saves";
    Program p{dir, saves, Language::english};
    p.start(sample());
    CHECK_FALSE(p.read());
    p.end_map("won", true);
    REQUIRE(p.read());
    const auto closed_and_loaded = [&](Program& from, Program& to) {
        const std::string error = app::write_closing_save(from.session);
        INFO(error);
        REQUIRE(error.empty());
        auto map = app::load_into_session(to.options, to.session, saves / "SAVE10.omsave");
        INFO((map ? std::string{} : map.error()));
        REQUIRE(map.has_value());
        to.stack.reset(std::move(*map));
    };
    // At the choice: the result of the map comes again, then the choice, as it was.
    Program second{dir, saves, Language::english};
    closed_and_loaded(p, second);
    REQUIRE(second.read());
    CHECK(second.choice().options()[1].open);
    second.choose(1);
    CHECK_FALSE(second.read());
    REQUIRE(second.session.campaign);
    const campaign::Run run = second.session.campaign->run;
    CHECK(run.station == "storm");
    CHECK(run.variables == std::vector<std::int64_t>{0, 1, 3});
    CHECK(run.decisions == std::vector<campaign::Decision>{{.station = "crossing", .option = "build"}});
    // Behind it: the run knows what was chosen.
    Program third{dir, saves, Language::english};
    closed_and_loaded(second, third);
    REQUIRE(third.session.campaign);
    CHECK(third.session.campaign->run == run);
    third.end_map("won", false);
    CHECK_FALSE(third.read());
    CHECK(third.has_read(*sample(), "tower.text"));
}

TEST_CASE("campaign story: Escape at a choice asks before the campaign is left (needs MOO2_LBX_DIR)",
          "[app][campaign][data]") {
    const std::string dir = data_folder();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    Program p{dir, test::unique_root("campaign-story-leave") / "saves", Language::german};
    p.start(sample());
    CHECK_FALSE(p.read());
    p.end_map("won", false);
    REQUIRE(p.read());
    p.press(ui::Key::escape);
    CHECK(p.top() == "confirm-box");
    p.press(ui::Key::escape);  // no
    CHECK(p.top() == "choice-box");
    p.press(ui::Key::escape);
    p.press(ui::Key::character, 'j');
    if (p.top() == "confirm-box") {  // the letter of the player's data
        p.press(ui::Key::character, 'y');
    }
    CHECK(p.top() == "main-menu");
    CHECK_FALSE(p.session.campaign);
}

namespace {

// The question that lies over the choice.
std::string question_of(Program& p) {
    const auto* box = dynamic_cast<const ui::ConfirmBoxScreen*>(p.stack.top());
    INFO("on top: " << p.top());
    REQUIRE(box != nullptr);
    return box->text();
}

}  // namespace

TEST_CASE("campaign story: whoever leaves at a choice keeps the map that was won (needs MOO2_LBX_DIR)",
          "[app][campaign][saves][data]") {
    const std::string dir = data_folder();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path saves = test::unique_root("campaign-story-kept") / "saves";
    Program p{dir, saves, Language::english};
    p.start(sample());
    CHECK_FALSE(p.read());
    p.end_map("won", true);
    REQUIRE(p.read());
    CHECK_FALSE(fs::exists(saves / "SAVE10.omsave"));
    p.press(ui::Key::escape);
    CHECK(question_of(p).find("go on here later") != std::string::npos);
    p.press(ui::Key::character, 'y');
    REQUIRE(p.top() == "main-menu");
    REQUIRE(fs::exists(saves / "SAVE10.omsave"));
    Program other{dir, saves, Language::english};
    auto map = app::load_into_session(other.options, other.session, saves / "SAVE10.omsave");
    INFO((map ? std::string{} : map.error()));
    REQUIRE(map.has_value());
    other.stack.reset(std::move(*map));
    REQUIRE(other.read());
    CHECK(other.choice().options()[1].open);  // the chest of the map that was won
}

TEST_CASE(
    "campaign story: the question at a choice says what is saved, and a test goes back to its editor (needs "
    "MOO2_LBX_DIR)",
    "[app][campaign][data]") {
    const std::string dir = data_folder();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    // The sample, beginning with its choice.
    auto files = campaign::read_folder(fs::path(OPENMOO2_SOURCE_DIR) / "docs/design/campaign-format/three-endings");
    REQUIRE(files.has_value());
    for (auto& [name, text] : files->files) {
        if (const std::size_t at = text.find("\"start\": \"letter\""); at != std::string::npos) {
            text.replace(at, 17, "\"start\": \"crossing\"");
        }
    }
    const auto opened = campaign::open_package(std::move(*files));
    REQUIRE(opened.has_value());
    const fs::path saves = test::unique_root("campaign-story-words") / "saves";
    {
        Program p{dir, saves, Language::english};
        p.start(*opened);
        REQUIRE(p.top() == "choice-box");
        p.press(ui::Key::escape);
        CHECK(question_of(p).find("before the first map") != std::string::npos);
    }
    {
        auto never = std::make_shared<campaign::Package>(**opened);
        never->campaign.saving = campaign::Saving::never;
        Program p{dir, saves, Language::english};
        p.start(never);
        p.press(ui::Key::escape);
        CHECK(question_of(p).find("Nothing is saved.") != std::string::npos);
    }
    // A test of the editor, while the campaign of a game that was left for a new one is still there.
    Program p{dir, saves, Language::english};
    p.start(sample());
    CHECK_FALSE(p.read());
    const auto old = p.session.campaign;
    REQUIRE(old);
    p.start(*opened);
    CHECK_FALSE(p.session.campaign);
    bool back = false;
    p.session.editor_test = std::make_shared<const app::EditorTest>(app::EditorTest{.campaign = "another", .back = [&] {
                                                                                        back = true;
                                                                                        return p.session.main_menu();
                                                                                    }});
    p.press(ui::Key::escape);
    CHECK(question_of(p).find("back to the editor") != std::string::npos);
    p.press(ui::Key::character, 'y');
    CHECK(back);
}
