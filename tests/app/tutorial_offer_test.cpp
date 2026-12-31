// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The question of the first start (#306, #1068): who is asked, what the answer does, nothing while there is none. No
// game data; that YES opens the tutorial is checked with them (campaign_guide_data_test.cpp).
#include "openmoo2/app/tutorial_offer.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "../test_tmp.hpp"
#include "openmoo2/app/campaign_game.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/config_file.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/tutorial_layer.hpp"

using namespace openmoo2;

namespace {

// A screen that has nothing but a name.
class Named final : public ui::Screen {
public:
    [[nodiscard]] std::string_view name() const noexcept override { return "main-menu"; }
    ui::Transition handle(const ui::InputEvent& /*event*/) override { return ui::Transition::stay(); }
    void draw(ui::Surface& /*surface*/) override {}
};

}  // namespace

TEST_CASE("tutorial offer: only a start by a person in the Remake is asked", "[app][tutorial]") {
    const app::Options plain;
    CHECK(app::tutorial_may_offer(plain, false));
    CHECK_FALSE(app::tutorial_may_offer(plain, true));
    const auto asked = [](auto change) {
        app::Options o;
        change(o);
        return app::tutorial_may_offer(o, false);
    };
    CHECK_FALSE(asked([](app::Options& o) { o.headless = true; }));
    CHECK_FALSE(asked([](app::Options& o) { o.frames = 3; }));
    CHECK_FALSE(asked([](app::Options& o) { o.input_script = "script.txt"; }));
    CHECK_FALSE(asked([](app::Options& o) { o.load = "SAVE1.GAM"; }));
    CHECK_FALSE(asked([](app::Options& o) { o.campaign = "somewhere"; }));
    // A headless test can ask for the question, but Classic never has it.
    app::Options o;
    o.headless = true;
    o.tutorial_offer = true;
    CHECK(app::tutorial_may_offer(o, false));
    CHECK_FALSE(app::tutorial_may_offer(o, true));
}

TEST_CASE("tutorial offer: it names the right click and F1, for who says no (#1524)", "[app][tutorial]") {
    for (const bool german : {false, true}) {
        const std::string text = app::tutorial_offer_text(german, KeyBindings{});
        INFO(text);
        CHECK(text.find("F1") != std::string::npos);
        CHECK(text.find(german ? "Rechtsklick" : "right click") != std::string::npos);
    }
}

TEST_CASE("tutorial offer: its text fits the box in both languages (needs MOO2_LBX_DIR)",
          "[app][ui][native][tutorial][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    content::DataFiles files{content::from_utf8(dir)};
    ui::Assets assets(files);
    const auto art = ui::load_metal_art(assets);
    REQUIRE(art);
    const auto shown = [&art](const std::string& text, bool german, render::Size picture) {
        ui::TutorialLayer layer;
        layer.set_art(*art);
        ui::TutorialBox box;
        box.title = german ? "Einführung" : "Tutorial";
        box.text = text;
        box.buttons = ui::tutorial_offer_labels(german);
        box.keep.inside = ui::tutorial_inside("main-menu", picture);
        box.modal = true;
        layer.show(std::move(box), picture);
        ui::Surface surface;
        surface.set_size(picture);
        surface.set_palette((*art)->palette);
        surface.pixels().fill_rect({0, 0, picture.w, picture.h}, 0);
        layer.draw(surface);
        const auto pixels = surface.pixels().pixels();
        return std::pair{std::vector<std::uint8_t>(pixels.begin(), pixels.end()), layer.layout()};
    };
    KeyBindings long_name;  // the player's own key has a longer name than F1
    std::string error;
    REQUIRE(parse_key_line("key_help", "Shift+Space, Shift+Tab", long_name, error));
    REQUIRE(error.empty());
    for (const bool german : {false, true}) {
        for (const KeyBindings& keys : {KeyBindings{}, long_name}) {
            for (const render::Size picture : {render::Size{640, 480}, render::Size{1172, 480}}) {
                const std::string text = app::tutorial_offer_text(german, keys);
                CAPTURE(text, picture.w);
                const auto [whole, at] = shown(text, german, picture);
                REQUIRE(at);
                CHECK(render::intersect(at->box, {0, 0, picture.w, picture.h}) == at->box);
                // Another last word changes the picture: it is there (#2606).
                const std::string other = text.substr(0, text.find_last_of(' ')) + " WWWW.";
                CHECK(whole != shown(other, german, picture).first);
            }
        }
    }
}

TEST_CASE("tutorial offer: NO clicks and NEW GAME beside the box is silent (#2672, needs MOO2_LBX_DIR)",
          "[app][tutorial][audio][input-script][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    namespace fs = std::filesystem;
    for (const std::string command : {"click", "window_click"}) {
        INFO(command);
        const auto root = test::unique_root("openmoo2-offer-" + command);
        fs::create_directories(root);
        // The Remake menu at 640 x 480, with the question in the lower left corner.
        // Beside the box; NO before anybody can have read the question; twice quickly on its text over NO, of which the
        // second half is dropped; and NO.
        std::ofstream script(root / "script.txt");
        for (const char* const click : {"at 30 @ 480 194", "at 40 @ 288 394", "at 190 @ 288 360", "at 198 @ 288 360",
                                        "at 260 @ 288 394"}) {
            std::string line = click;
            script << line.replace(line.find('@'), 1, command) << '\n';
        }
        script.close();
        app::Options o;
        o.headless = o.mute = o.skip_intro = o.tutorial_offer = true;
        o.window_size = {640, 480};
        o.data_dir = dir;
        o.rules_dir = content::to_utf8(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
        o.campaign_dir = content::to_utf8(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "campaigns");
        o.settings_file = content::to_utf8(root / "settings.ini");
        o.input_script = content::to_utf8(root / "script.txt");
        log::Config config;
        config.read_env = false;
        config.recent_capacity = 4096;
        REQUIRE(log::init(config));
        REQUIRE(app::run(o) == 0);

        int presses = 0, clicks = 0;
        bool refused = false;
        for (const auto& line : log::recent_lines()) {
            if (line.find("screen 'main-menu': left mouse button pressed") != std::string::npos) {
                ++presses;
            }
            if (presses > 0 && line.find("effect: ") != std::string::npos) {
                CHECK((presses == 3 || presses == 5));
                CHECK(line.find("effect: click (entry 41)") != std::string::npos);
                ++clicks;
            }
            refused = refused || line.find("tutorial: offer refused") != std::string::npos;
        }
        CHECK(presses == 5);
        CHECK(clicks == 2);
        CHECK(refused);
    }
}

TEST_CASE("tutorial offer: without the question nothing is drawn and no event is taken", "[app][tutorial]") {
    for (const bool due : {false, true}) {  // due, but there are no pictures of the game: nothing either
        app::Session session;
        ui::ScreenStack stack;
        stack.push(std::make_unique<Named>());
        int answers = 0;
        app::TutorialOffer offer(session, stack, due, [&](bool) { ++answers; });
        ui::Surface surface;
        surface.pixels().fill_rect({0, 0, 640, 480}, 7);
        const std::vector<std::uint8_t> before(surface.pixels().pixels().begin(), surface.pixels().pixels().end());
        offer.tick();
        offer.draw(surface);
        CHECK(std::equal(before.begin(), before.end(), surface.pixels().pixels().begin()));
        CHECK_FALSE(offer.layer().shown());
        ui::InputEvent click;
        click.type = ui::InputEvent::Type::mouse_down;
        click.pos = {100, 300};
        CHECK_FALSE(offer.mouse(click));
        ui::InputEvent escape;
        escape.key = ui::Key::escape;
        CHECK_FALSE(offer.key(escape));
        CHECK(answers == 0);
    }
}

TEST_CASE("tutorial offer: the tutorial is found where the program or --campaign-dir has it (#1068)",
          "[app][tutorial]") {
    app::Options options;
    options.campaign_dir = content::to_utf8(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "campaigns");
    CHECK(app::tutorial_folder(options).filename() == "tutorial");
    options.campaign_dir.clear();
    options.rules_dir = content::to_utf8(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    CHECK(app::tutorial_folder(options).filename() == "tutorial");
    options.campaign_dir = content::to_utf8(test::unique_root("no-tutorial"));
    CHECK(app::tutorial_folder(options).empty());
    // A package without it says so in the log (#2530). A run by a machine: the player's own folder is not looked into.
    options.campaign_dir.clear();
    options.headless = true;
    const std::filesystem::path rules = test::unique_root("no-campaigns") / "rules";
    std::filesystem::create_directories(rules);
    options.rules_dir = content::to_utf8(rules);
    const auto said = [] {
        return std::ranges::count_if(log::recent_lines(), [](const std::string& line) {
            return line.find("no tutorial: campaigns/tutorial/campaign.json") != std::string::npos;
        });
    };
    const auto before = said();
    CHECK(app::tutorial_folder(options).empty());
    CHECK(said() == before + 1);
}

TEST_CASE("tutorial offer: a settings file with the first tour of older versions is read without a warning (#1068)",
          "[core][config]") {
    const std::string old = "[gameplay]\ntutorial = true\n[remembered]\ntutorial_offered = true\ntutorial_step = 7\n";
    const ConfigParse parsed = parse_config(old);
    CHECK(parsed.warnings.empty());
    CHECK(parsed.config.comfort.tutorial_offered);
    PlayerConfig wanted = silent_file_config();
    wanted.comfort.tutorial_offered = true;  // the answer to the question, and nothing else
    CHECK(parsed.config == wanted);
    // The lines stay where they are, and no new file has them.
    const std::string updated = update_config(old, parsed.config);
    CHECK(updated.find("\ntutorial = true\n") != std::string::npos);
    CHECK(updated.find("\ntutorial_step = 7\n") != std::string::npos);
    CHECK(format_config({}).find("\ntutorial = ") == std::string::npos);
    CHECK(format_config({}).find("tutorial_step") == std::string::npos);
}
