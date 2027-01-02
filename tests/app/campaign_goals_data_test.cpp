// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The goals of a campaign as a player meets them (#2927), with the player's data: the strip beside the map, the window
// of the key O and the three lines after loading, in both languages and several windows. Needs MOO2_LBX_DIR.
// OPENMOO2_SCREEN_DUMP: a folder for the pictures.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../../src/app/src/campaign_boxes.hpp"
#include "../../src/app/src/mod_panels.hpp"
#include "../../src/app/src/wide_stage.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/campaign_game.hpp"
#include "openmoo2/app/comforts.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/mod_page_screen.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "openmoo2/ui/titled_box.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

// Six goals for the victory and six more, one of them hidden; two counters with a bar, one without, one not shown.
constexpr std::string_view kCampaign = R"({
"format": "openmoo2-campaign", "format_version": "1.0",
"package": { "id": "test.lamps", "version": "1.0.0", "title": "title", "authors": [{ "name": "A" }], "licence": "CC0", "languages": ["en", "de"], "default_language": "en" },
"start": "first",
"player": { "race": 3, "banner": 2 },
"variables": [
{ "id": "lamps", "type": "counter", "min": 0, "max": 12, "start": 5, "show": "count.lamps", "bar": true },
{ "id": "trust", "type": "counter", "min": -10, "max": 10, "start": -4, "show": "count.trust", "bar": true },
{ "id": "secret", "type": "counter", "min": 0, "max": 10, "start": 7 },
{ "id": "letters", "type": "counter", "min": 0, "max": 10, "start": 3, "show": "count.letters" }],
"nodes": [
{ "id": "first", "kind": "map", "title": "first.title",
"galaxy": { "source": "generated", "seed": 1207, "size": 0 },
"game": { "random_events": false, "invaders": false },
"empires": [{ "id": "player", "control": "human" }, { "id": "rival", "control": "computer" }],
"places": [{ "id": "gate", "star": 3 }],
"briefing": { "pages": [{ "text": "first.briefing" }] },
"goals": [
{ "id": "a", "need": "required", "when": { "is": "owns_systems", "who": "player", "count": 3 }, "hold_turns": 5 },
{ "id": "b", "need": "required", "text": "goal.lamps", "when": { "is": "counter", "variable": "lamps", "at_least": 12 } },
{ "id": "c", "need": "required", "when": { "is": "population", "who": "player", "at_least": 30 } },
{ "id": "d", "need": "required", "when": { "is": "ships_destroyed", "who": "player", "whom": "rival", "count": 4 } },
{ "id": "e", "need": "required", "when": { "is": "owns_star", "who": "player", "place": "gate" }, "until_turn": 90 },
{ "id": "f", "need": "required", "when": { "is": "technologies", "who": "player", "count": 2, "since": "start" } },
{ "id": "g", "need": "optional", "when": { "is": "treasury", "who": "player", "at_least": 5000 } },
{ "id": "h", "need": "optional", "when": { "not": { "is": "ships_lost", "who": "player", "count": 4 } }, "until_turn": 40 },
{ "id": "i", "need": "optional", "text": "goal.hidden", "hidden": true, "when": { "is": "treasury", "who": "player", "at_least": 9000 } },
{ "id": "j", "need": "optional", "when": { "is": "spies_caught", "who": "player", "count": 2 } },
{ "id": "k", "need": "optional", "text": "goal.met", "when": { "is": "turn_reached", "turn": 1 } },
{ "id": "l", "need": "optional", "text": "goal.friends", "when": { "is": "counter", "variable": "trust", "at_least": 10 } }],
"failures": [{ "id": "lost", "when": { "is": "ships_lost", "who": "player", "count": 9 } }],
"links": [{ "on": "won", "to": "good" }] },
{ "id": "good", "kind": "ending", "title": "good.title", "result": "victory" }
] })";

constexpr std::string_view kEnglish = R"({ "title": "The Lamp Lighters", "first.title": "Dark Harbours",
"good.title": "Light", "count.lamps": "Lamps lit", "count.trust": "Trust", "count.letters": "Letters",
"goal.lamps": "Light the twelve lamps of the old trade route", "goal.hidden": "Nobody knows of this one",
"goal.met": "Meet the keeper of the lamps", "goal.friends": "Win the full trust of the lamp lighters",
"first.briefing": "The old trade route lies in the dark. Nobody has lit its lamps for a hundred years, and no captain dares to fly there.\n\nBring the light back, and hold your new systems until the others believe you." })";
constexpr std::string_view kGerman = R"({ "title": "Die Lampenanzünder", "first.title": "Dunkle Häfen",
"good.title": "Licht", "count.lamps": "Brennende Lampen", "count.trust": "Vertrauen", "count.letters": "Briefe",
"goal.lamps": "Zünde die zwölf Lampen der alten Handelsstraße an", "goal.hidden": "Davon weiß niemand",
"goal.met": "Triff den Hüter der Lampen", "goal.friends": "Gewinne das volle Vertrauen der Lampenanzünder",
"first.briefing": "Die alte Handelsstraße liegt im Dunkeln. Seit hundert Jahren hat niemand ihre Lampen angezündet, und kein Kapitän traut sich dorthin.\n\nBring das Licht zurück und halte deine neuen Systeme, bis die anderen dir glauben." })";

// `also`: the game's own victories win the map, too.
std::shared_ptr<const campaign::Package> lamps(bool also = false) {
    std::string text{kCampaign};
    if (also) {
        constexpr std::string_view kBefore = "\"failures\": [";
        const std::size_t at = text.find(kBefore);
        REQUIRE(at != std::string::npos);
        text.insert(at, "\"usual_victory\": \"wins_map\", ");
    }
    const auto package = campaign::open_package({{{"campaign.json", std::move(text)},
                                                  {"text/en.json", std::string{kEnglish}},
                                                  {"text/de.json", std::string{kGerman}}}});
    INFO((package ? std::string{} : package.error().front().sentence()));
    REQUIRE(package.has_value());
    return *package;
}

// The program with its menus, without a window.
struct Program {
    app::Options options{};
    app::Session session{};
    ui::ScreenStack stack{};
    app::PanelsBeside beside{session, stack};
    app::WideStage stage{};
    render::Size size{1280, 540};

    Program(const std::string& data, const fs::path& saves, Language language) {
        options.headless = true;
        options.data_dir = data;
        options.seed = 2927;
        session.program_mode = session.game_mode = save::SidecarMode::modern;
        auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
        REQUIRE(rules.has_value());
        session.rules = std::make_shared<content::GameRules>(std::move(*rules));
        session.language = language;
        session.language_chosen = true;
        ui::set_access_language(language);
        session.comforts = ComfortFeatures{};  // as in the program: the setting is on at first
        session.save_dir = saves;
        app::install_campaigns(options, session);
        stack.set_fade_speed(0);
        auto menu = app::open_main_menu(options, session);
        REQUIRE(menu.has_value());
        stack.push(std::move(*menu));
    }
    Program(const Program&) = delete;
    Program& operator=(const Program&) = delete;

    void start(const std::shared_ptr<const campaign::Package>& package) {
        auto started = app::start_campaign(options, session, package, campaign::Level::normal);
        INFO((started ? std::string{} : started.error()));
        REQUIRE(started.has_value());
        stack.request(std::move(*started));
        REQUIRE(session.campaign);
        (void)read_boxes();
        REQUIRE(stack.top()->name() == "galaxy-map");
    }
    void load(const std::string& slot) {
        auto game = app::load_game(options, session, app::game_save_path(session, session.save_dir, slot));
        INFO((game ? std::string{} : game.error()));
        REQUIRE(game.has_value());
        stack.request(std::move(*game).transition());
    }
    void press(ui::Key key, char letter = 0) {
        stack.next_key_counts();  // no player: the test does not wait
        stack.handle(ui::InputEvent{.type = ui::InputEvent::Type::key_down, .key = key, .character = letter});
    }
    // Closes what comes over the map until nothing does any more; gives the texts.
    std::vector<std::string> read_boxes() {
        std::vector<std::string> texts;
        for (int quiet = 0, n = 0; quiet < 5 && n < 200; ++n) {
            stack.tick();
            if (stack.top()->name() == "galaxy-map") {
                ++quiet;
                continue;
            }
            quiet = 0;
            if (const auto* box = dynamic_cast<const ui::TitledBoxScreen*>(stack.top())) {
                texts.push_back(box->title() + "|" + box->text());
            }
            press(ui::Key::enter);
        }
        return texts;
    }
    void turn() {
        session.pending_reports.clear();
        session.pending_news.clear();
        const std::string error = app::end_turn(session);
        INFO(error);
        REQUIRE(error.empty());
    }

    void lay_out() {
        beside.look(size, 1);
        stack.set_canvas({size.w - beside.panels().strip(), size.h});
    }
    // The window as the main loop puts it together.
    const render::Rgba32Image& frame() {
        lay_out();
        beside.fill();
        ui::Surface surface;
        stack.draw(surface);
        beside.panels().draw_over_picture(surface);
        return stage.compose(surface, size, nullptr, 10, false, &beside.panels());
    }
    void picture(const std::string& name) {
        const render::Rgba32Image& all = frame();
        const std::string folder = content::environment_variable("OPENMOO2_SCREEN_DUMP");
        if (folder.empty()) {
            return;
        }
        std::vector<std::uint8_t> rgb;
        for (std::size_t i = 0; i < all.bytes.size(); i += 4) {
            rgb.insert(rgb.end(), {all.bytes[i], all.bytes[i + 1], all.bytes[i + 2]});
        }
        const auto png =
            formats::encode_png_rgb(static_cast<std::uint32_t>(size.w), static_cast<std::uint32_t>(size.h), rgb);
        std::ofstream(fs::path{folder} / (name + ".png"), std::ios::binary)
            .write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
    }
    // A click in the middle of a place of the strip, as the main loop hands it on.
    void click_strip(const render::Rect& at) {
        const render::Point p{at.x + at.w / 2, at.y + at.h / 2};
        const render::Point picture{p.x - beside.panels().strip(), p.y};
        for (const auto type : {ui::InputEvent::Type::mouse_down, ui::InputEvent::Type::mouse_up}) {
            CHECK(beside.mouse({.type = type, .pos = picture, .button = ui::MouseButton::left}, p, picture));
        }
    }
    [[nodiscard]] const ui::ModPageScreen* goals() { return dynamic_cast<const ui::ModPageScreen*>(stack.top()); }
};

// Every text of the strip, a line each.
std::string words_of(const ui::ModPanelBlock& block) {
    std::string out = block.whose;
    for (const ui::ModPanelBlock::Line& line : block.lines) {
        out += "\n";
        for (const ui::ModPageRow::Piece& piece : line.row.pieces) {
            out += piece.text + " ";
        }
    }
    return out;
}
std::string words_of(const std::vector<ui::ModPagePart>& parts) {
    std::string out;
    for (const ui::ModPagePart& part : parts) {
        out += part.text + (part.value ? std::format(" {}", *part.value) : std::string{}) +
               (part.state.empty() ? "" : " [" + part.state + "]") + "\n";
    }
    return out;
}

constexpr std::array<render::Size, 5> kWindows{{{640, 480}, {854, 480}, {960, 720}, {1280, 540}, {1720, 720}}};
bool has_strip(render::Size window) {
    return window.w * 9 >= window.h * 16 - 9;  // from 16:9 on; 854 x 480 is a little narrower
}

}  // namespace

TEST_CASE("campaign goals: beside the map in a wide window, nothing in the others (needs MOO2_LBX_DIR)",
          "[app][campaign][goals][panel][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const auto package = lamps();
    for (const Language language : {Language::english, Language::german}) {
        const bool german = language == Language::german;
        const std::string_view code = german ? "de" : "en";
        Program p{dir, test::unique_root("campaign-goals") / "saves", language};
        p.start(package);
        p.turn();
        p.session.pending_reports.clear();
        for (const render::Size window : kWindows) {
            CAPTURE(code, window.w, window.h);
            p.size = window;
            p.picture(std::format("goals-map-{}x{}-{}", window.w, window.h, code));
            const ui::ModPanels& panels = p.beside.panels();
            CHECK((panels.strip() > 0) == has_strip(window));
            CHECK_FALSE(panels.tab().has_value());
            // The map is the one of a window of that width, dot for dot.
            ui::Surface alone;
            p.stack.draw(alone);
            CHECK(alone.pixels().size() == render::Size{window.w - panels.strip(), window.h});
            const render::Rgba32Image& all = p.frame();
            const formats::Palette palette = alone.rgb_palette();
            std::size_t other = 0;
            for (std::int32_t y = 0; y < alone.height(); ++y) {
                for (std::int32_t x = 0; x < alone.width(); ++x) {
                    const auto& c = palette.colors[alone.pixels().at({x, y})];
                    const std::uint8_t* seen = all.bytes.data() + static_cast<std::size_t>(y) * all.pitch() +
                                               static_cast<std::size_t>(panels.strip() + x) * 4;
                    other += seen[0] != c.r || seen[1] != c.g || seen[2] != c.b ? std::size_t{1} : std::size_t{0};
                }
            }
            CHECK(other == 0);
            if (panels.strip() == 0) {
                continue;
            }
            REQUIRE(panels.blocks().size() == 1);
            const ui::ModPanelBlock& block = panels.blocks().front();
            const std::string words = words_of(block);
            INFO(words);
            CHECK(block.whose == (german ? "Dunkle Häfen" : "Dark Harbours"));
            CHECK(words.find(german ? "Brennende Lampen 5" : "Lamps lit 5") != std::string::npos);  // not cut
            CHECK(words.find(german ? "Briefe 3" : "Letters 3") != std::string::npos);
            CHECK(words.find(german ? "Triff den Hüter" : "Meet the keeper") == std::string::npos);  // reached
            CHECK(words.find(german ? "Davon weiß" : "Nobody knows") == std::string::npos);          // hidden
            // All of it above the button.
            CHECK(10 + block.height <= panels.goals_button().y - 4);
            CHECK(panels.goals_button().y + panels.goals_button().h <= window.h - 8);
            if (window.h == 720) {
                CHECK(block.lines.back().row.pieces.front().text != "...");  // twelve goals find room here
            }
        }
        // Folded away the map has the whole window, and the tab opens it again.
        p.size = {1280, 540};
        (void)p.frame();
        p.click_strip(p.beside.panels().fold_button());
        p.picture(std::format("goals-map-folded-{}", code));
        CHECK(p.beside.panels().strip() == 0);
        CHECK(p.beside.panels().tab().has_value());
        CHECK(p.beside.next());
        (void)p.frame();
        CHECK(p.beside.panels().strip() > 0);
        // Switched off it is as if there was none.
        p.session.comforts.campaign_goals = false;
        (void)p.frame();
        CHECK(p.beside.shape() == 0);
        CHECK(p.beside.panels().strip() == 0);
        CHECK_FALSE(p.beside.panels().tab().has_value());
    }
}

TEST_CASE("campaign goals: the key O and the button open the same window (needs MOO2_LBX_DIR)",
          "[app][campaign][goals][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const auto package = lamps();
    for (const Language language : {Language::english, Language::german}) {
        const bool german = language == Language::german;
        const std::string_view code = german ? "de" : "en";
        Program p{dir, test::unique_root("campaign-goals-window") / "saves", language};
        p.start(package);
        p.turn();
        p.session.pending_reports.clear();
        ComfortSettings settings{};
        app::Comforts comforts(p.options, p.session, p.stack, settings);
        (void)p.frame();
        const auto key_o = [&] {
            return comforts.key({.type = ui::InputEvent::Type::key_down, .key = ui::Key::character, .character = 'o'});
        };
        REQUIRE(key_o());
        REQUIRE(p.stack.top()->name() == "campaign-goals");
        const std::string by_key = words_of(p.goals()->page().parts);
        {
            INFO(by_key);
            CHECK(by_key.find(german ? "Für den Sieg:" : "To win:") != std::string::npos);
            CHECK(by_key.find(german ? "[erreicht]" : "[reached]") != std::string::npos);
            CHECK(by_key.find(german ? "Brennende Lampen 5" : "Lamps lit 5") != std::string::npos);
            CHECK(by_key.find(german ? "Davon weiß" : "Nobody knows") == std::string::npos);
            CHECK(by_key.find(german ? "liegt im Dunkeln" : "lies in the dark") != std::string::npos);
        }
        for (const render::Size window : {render::Size{640, 480}, {960, 720}, {1280, 540}}) {
            CAPTURE(code, window.w, window.h);
            p.size = window;
            p.picture(std::format("goals-window-{}x{}-{}", window.w, window.h, code));
            const auto* page = p.goals();
            REQUIRE(page != nullptr);
            for (const ui::ModPageRow& row : page->rows()) {
                for (const ui::ModPageRow::Piece& piece : row.pieces) {
                    INFO(piece.text);
                    CHECK(piece.whole.empty());  // nothing of it is cut
                }
            }
        }
        p.size = {1280, 540};
        // Another language, chosen over the open window (F10): its words follow.
        p.session.language = german ? Language::english : Language::german;
        ui::set_access_language(p.session.language);
        (void)p.frame();
        CHECK(words_of(p.goals()->page().parts).find(german ? "To win:" : "Für den Sieg:") != std::string::npos);
        p.session.language = language;
        ui::set_access_language(language);
        (void)p.frame();
        CHECK(words_of(p.goals()->page().parts) == by_key);
        p.press(ui::Key::character, 'o');  // and closes it
        REQUIRE(p.stack.top()->name() == "galaxy-map");
        (void)p.frame();
        p.click_strip(p.beside.panels().goals_button());
        REQUIRE(p.stack.top()->name() == "campaign-goals");
        CHECK(words_of(p.goals()->page().parts) == by_key);
        // The words beside the map stay below the window, and no click goes there.
        (void)p.frame();
        CHECK(p.beside.panels().strip() > 0);
        CHECK_FALSE(p.beside.covers({20, 20}, {-194, 20}));
        p.press(ui::Key::escape);
        CHECK(p.stack.top()->name() == "galaxy-map");
    }
}

// Where the goals stand beside the map a new map begins with one box less; what it said stands on the last page.
TEST_CASE("campaign goals: no box with the goals at the start when they stand beside the map (needs MOO2_LBX_DIR)",
          "[app][campaign][goals][panel][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    enum class Case : std::uint8_t { beside, narrow, off, folded };
    for (const Language language : {Language::english, Language::german}) {
        const bool german = language == Language::german;
        const auto in_font = [](std::string_view text) { return render::utf8_to_font_text(text); };
        for (const Case c : {Case::beside, Case::narrow, Case::off, Case::folded}) {
            CAPTURE(german, static_cast<int>(c));
            Program p{dir, test::unique_root("campaign-goals-start") / "saves", language};
            p.size = c == Case::narrow ? render::Size{960, 720} : render::Size{1280, 540};
            p.session.comforts.campaign_goals = c != Case::off;
            p.lay_out();  // the main menu, as the main loop does before the first map
            if (c == Case::folded) {
                p.start(lamps(true));
                (void)p.frame();
                REQUIRE(p.beside.next());
                p.lay_out();
            }
            auto started = app::start_campaign(p.options, p.session, lamps(true), campaign::Level::normal);
            REQUIRE(started.has_value());
            p.stack.request(std::move(*started));
            for (int n = 0; n < 20 && p.stack.top()->name() != "titled-box"; ++n) {
                p.stack.tick();
            }
            if (c == Case::beside) {
                p.picture(std::format("goals-start-1280x540-{}", german ? "de" : "en"));
            }
            std::string all;
            for (const std::string& text : p.read_boxes()) {
                all += "[" + text + "]";
            }
            std::ranges::replace(all, '\n', ' ');
            INFO(all);
            // The signs between title and text are the test's own: not every font has them in the same place.
            const bool box = all.find("[" + in_font(german ? "Ziele" : "Goals") + "|") != std::string::npos;
            CHECK(box == (c != Case::beside));
            // Nothing of it is lost.
            CHECK(all.find(in_font(german ? "Die Karte ist verloren, wenn:" : "The map is lost when:")) !=
                  std::string::npos);
            CHECK(all.find(in_font(german ? "Die Karte ist auch gewonnen, wenn:" : "The map is also won when:")) !=
                  std::string::npos);
            CHECK(all.find(in_font(german ? "Der galaktische Rat wählt dich" : "The galactic council elects you")) !=
                  std::string::npos);
            CHECK(all.find(in_font(german ? "Taste O" : "key O")) != std::string::npos);
            CHECK((all.find(in_font(german ? "neben der Karte" : "beside the map")) != std::string::npos) == !box);
        }
    }
}

// Who has switched on larger boxes gets larger letters in the strip and in the window, which are no boxes that could be
// enlarged as a whole; the three lines are one.
TEST_CASE("campaign goals: larger letters for who has larger boxes (needs MOO2_LBX_DIR)",
          "[app][campaign][goals][panel][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    struct Back {
        ~Back() { ui::set_access_look({}); }
    } back;
    for (const Language language : {Language::english, Language::german}) {
        const std::string_view code = language == Language::german ? "de" : "en";
        const fs::path saves = test::unique_root("campaign-goals-large") / "saves";
        fs::create_directories(saves);
        Program p{dir, saves, language};
        p.start(lamps());
        p.turn();
        p.session.pending_reports.clear();
        REQUIRE(app::save_to_slot(p.session, 4, "later").empty());
        (void)p.frame();
        const std::int32_t usual =
            p.beside.panels().blocks().at(0).lines.at(1).y - p.beside.panels().blocks().at(0).lines.at(0).y;
        ui::set_access_look({.large_boxes = true}, language);  // while it is seen, as the settings do it
        for (const render::Size window : {render::Size{854, 480}, {1280, 540}, {1720, 720}}) {
            CAPTURE(code, window.w, window.h);
            p.size = window;
            p.picture(std::format("goals-large-map-{}x{}-{}", window.w, window.h, code));
            const ui::ModPanels& panels = p.beside.panels();
            const ui::ModPanelBlock& block = panels.blocks().at(0);
            CHECK(block.lines.at(1).y - block.lines.at(0).y > usual);
            CHECK(10 + block.height <= panels.goals_button().y - 4);
        }
        p.stack.request(app::open_campaign_goals(p.session, p.stack.top()));
        for (const render::Size window : {render::Size{640, 480}, {960, 720}, {1280, 540}}) {
            CAPTURE(code, window.w, window.h);
            p.size = window;
            p.picture(std::format("goals-large-window-{}x{}-{}", window.w, window.h, code));
            REQUIRE(p.goals() != nullptr);
            CHECK(p.goals()->page().large);
            CHECK(p.goals()->layout().rows.h % ui::mod_page_pitch(true) == 0);
            for (const ui::ModPageRow& row : p.goals()->rows()) {
                CHECK(row.large);
                for (const ui::ModPageRow::Piece& piece : row.pieces) {
                    INFO(piece.text);
                    CHECK(piece.whole.empty());
                }
            }
        }
        ui::set_access_look({}, language);  // and back, over the open window
        (void)p.frame();
        CHECK_FALSE(p.goals()->page().large);
        ui::set_access_look({.large_boxes = true}, language);
        Program q{dir, saves, language};
        q.load("SAVE4");
        for (int n = 0; n < 5 && q.stack.top()->name() == "galaxy-map"; ++n) {
            q.stack.tick();
        }
        REQUIRE(q.stack.top()->name() == "titled-box");
        for (const render::Size window : {render::Size{1280, 540}, {1280, 720}, {640, 480}}) {
            q.size = window;
            q.picture(std::format("goals-large-recap-{}x{}-{}", window.w, window.h, code));
        }
        ui::set_access_look({}, language);
    }
}

TEST_CASE("campaign goals: the words stay under a box, and the map does not move (needs MOO2_LBX_DIR)",
          "[app][campaign][goals][panel][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    Program p{dir, test::unique_root("campaign-goals-box") / "saves", Language::english};
    p.start(lamps());
    const auto strip = [&p] {
        const render::Rgba32Image& all = p.frame();
        std::vector<std::uint8_t> out;
        for (std::int32_t y = 0; y < all.size.h; ++y) {
            const auto* row = all.bytes.data() + static_cast<std::size_t>(y) * all.pitch();
            out.insert(out.end(), row, row + static_cast<std::size_t>(ui::kModPanelWidth) * 4);
        }
        return out;
    };
    const auto before = strip();
    REQUIRE(p.beside.panels().strip() == ui::kModPanelWidth);
    ComfortSettings settings{};
    app::Comforts comforts(p.options, p.session, p.stack, settings);
    // The list of the colonies fills the window: there the strip is gone.
    REQUIRE(comforts.key({.type = ui::InputEvent::Type::key_down, .key = ui::Key::character, .character = 'c'}));
    REQUIRE(p.stack.top()->name() == "colonies-list");
    (void)p.frame();
    CHECK(p.beside.panels().strip() == 0);
    p.press(ui::Key::escape);
    REQUIRE(p.stack.top()->name() == "galaxy-map");
    CHECK((strip() == before));
    p.stack.request(app::open_campaign_goals(p.session, p.stack.top()));
    REQUIRE(p.stack.top()->name() == "campaign-goals");
    CHECK((strip() == before));
}

TEST_CASE("campaign goals: three lines after loading, none at the start of a map (needs MOO2_LBX_DIR)",
          "[app][campaign][goals][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const auto package = lamps();
    for (const Language language : {Language::english, Language::german}) {
        const bool german = language == Language::german;
        const std::string title = german ? "Wo du stehst|" : "Where you are|";
        const auto recaps = [&title](const std::vector<std::string>& texts) {
            return std::ranges::count_if(texts, [&](const std::string& t) { return t.starts_with(title); });
        };
        const fs::path saves = test::unique_root("campaign-goals-recap-data") / "saves";
        fs::create_directories(saves);
        Program p{dir, saves, language};
        p.start(package);
        REQUIRE(app::save_to_slot(p.session, 3, "start").empty());
        p.turn();
        p.session.pending_reports.clear();
        REQUIRE(app::save_to_slot(p.session, 4, "later").empty());

        Program q{dir, saves, language};
        q.load("SAVE3");
        CHECK(recaps(q.read_boxes()) == 0);  // the briefing says it
        q.load("SAVE4");
        for (int n = 0; n < 5 && q.stack.top()->name() == "galaxy-map"; ++n) {
            q.stack.tick();
        }
        q.picture(std::format("goals-recap-1280x540-{}", german ? "de" : "en"));
        q.size = {640, 480};
        q.picture(std::format("goals-recap-640x480-{}", german ? "de" : "en"));
        const std::vector<std::string> texts = q.read_boxes();
        CHECK(recaps(texts) == 1);
        REQUIRE_FALSE(texts.empty());
        INFO(texts.front());
        CHECK(texts.front().starts_with(title));  // before everything else
        CHECK(texts.front().find(render::utf8_to_font_text(german ? "Spielzug 2. 9 Ziele sind offen."
                                                                  : "Turn 2. 9 goals are open.")) != std::string::npos);
        CHECK(recaps(q.read_boxes()) == 0);  // once
        q.session.comforts.campaign_goals = false;
        q.load("SAVE4");
        CHECK(recaps(q.read_boxes()) == 0);
    }
}

TEST_CASE("campaign goals: the same game with the strip on and off (needs MOO2_LBX_DIR)",
          "[app][campaign][goals][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const auto package = lamps();
    const auto play = [&](bool on) {
        Program p{dir, test::unique_root("campaign-goals-same") / "saves", Language::english};
        p.session.comforts.campaign_goals = on;
        p.start(package);
        std::vector<save::Bytes> out;
        for (int t = 0; t < 6; ++t) {
            const auto before = p.session.save;
            (void)p.frame();
            (void)p.beside.next();
            (void)p.frame();
            CHECK(p.session.save == before);
            CHECK((p.beside.runs() > 0) == on);
            p.turn();
            auto bytes = save::serialize_save(*p.session.save, "strip");
            REQUIRE(bytes.has_value());
            out.push_back(std::move(*bytes));
        }
        return std::pair{std::move(out), p.session.campaign->state};
    };
    const auto with = play(true), without = play(false);
    CHECK((with.first == without.first));
    CHECK((with.second == without.second));
}
