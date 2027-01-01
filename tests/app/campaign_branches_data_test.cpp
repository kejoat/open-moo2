// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A campaign with branches, played from its first map to each of its endings; at every box the window is closed and the
// save loaded again (#1571): the player reads everything that was still to come. Needs MOO2_LBX_DIR.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../test_tmp.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/campaign_game.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/campaign/package.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/ui/campaign_pages.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "openmoo2/ui/titled_box.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

// A map that ends in its third turn as the flags say it: lost, fled or won.
std::string map_station(const std::string& id, const std::string& links) {
    std::string out = R"({ "id": "ID", "kind": "map", "title": "ID.title",
"galaxy": { "source": "generated", "seed": 1207, "size": 0, "age": 1, "tech_level": 1 },
"game": { "tactical_combat": true, "random_events": false, "invaders": false },
"empires": [{ "id": "player", "control": "human" }, { "id": "rival", "control": "computer" }],
"briefing": { "pages": [{ "text": "ID.one" }, { "text": "ID.two" }] },
"at_start": [{ "do": "message", "text": "ID.hello" }],
"goals": [{ "id": "stay", "need": "optional", "points": 40, "when": { "is": "turn_reached", "turn": 1 } },
          { "id": "all", "need": "required", "points": 10, "when": { "is": "turn_reached", "turn": 90 } }],
"triggers": [
{ "id": "last", "when": { "is": "turn_reached", "turn": 3 }, "then": [{ "do": "message", "text": "ID.last" }] },
{ "id": "lost", "when": { "all": [{ "is": "turn_reached", "turn": 3 }, { "is": "flag", "variable": "lose" }] },
  "then": [{ "do": "end_map", "outcome": "lost" }] },
{ "id": "fled", "when": { "all": [{ "is": "turn_reached", "turn": 3 }, { "is": "flag", "variable": "flee" }] },
  "then": [{ "do": "end_map", "outcome": "fled" }] },
{ "id": "won", "when": { "is": "turn_reached", "turn": 3 }, "then": [{ "do": "end_map", "outcome": "won" }] }],
"medals": { "gold_turns": 20, "silver_turns": 35 }, "links": [LINKS] })";
    for (std::size_t at = out.find("ID"); at != std::string::npos; at = out.find("ID", at + id.size())) {
        out.replace(at, 2, id);
    }
    return out.replace(out.find("LINKS"), 5, links);
}

std::string ending(const std::string& id, const std::string& result) {
    return R"({ "id": ")" + id + R"(", "kind": "ending", "title": ")" + id + R"(.title", "result": ")" + result +
           R"(", "points": 50, "epilogue": [{ "text": ")" + id + R"(.one" }, { "text": ")" + id + R"(.two" }] })";
}

std::shared_ptr<const campaign::Package> branches() {
    campaign::PackageFiles files;
    files.files.emplace_back(
        "campaign.json",
        R"({ "format": "openmoo2-campaign", "format_version": "1.0",
"package": { "id": "test.branches", "version": "1.0.0", "title": "title", "summary": "title",
  "authors": [{ "name": "OpenMOO2 project", "role": "author" }], "licence": "CC-BY-4.0",
  "languages": ["en", "de"], "default_language": "en" },
"start": "first", "saving": "any_time", "player": { "race": 3, "banner": 2 },
"difficulty": { "game_levels": { "easy": 0, "normal": 1, "hard": 3 } }, "rules": { "preset": "recommended" },
"variables": [{ "id": "lose", "type": "flag" }, { "id": "flee", "type": "flag" }],
"nodes": [)" +
            map_station("first", R"({ "on": "won", "to": "high" }, { "on": "fled", "to": "low" })") + ",\n" +
            map_station(
                "high",
                R"({ "on": "won", "to": "glory" }, { "on": "lost", "to": "ruin" }, { "on": "fled", "to": "peace" })") +
            ",\n" + map_station("low", R"({ "to": "peace" })") + ",\n" + ending("glory", "victory") + ",\n" +
            ending("ruin", "defeat") + ",\n" + ending("peace", "victory") + "] }");
    for (const std::string language : {"de", "en"}) {
        std::string text = "{ \"title\": \"" + language + " branches\"";
        for (const std::string station : {"first", "high", "low", "glory", "ruin", "peace"}) {
            for (const std::string part : {"title", "one", "two", "hello", "last"}) {
                if ((station == "first" || station == "high" || station == "low") || part.size() < 4 ||
                    part == "title") {
                    text += ",\n\"";
                    text += station + "." + part + "\": \"" + language + " " + station + " " + part + "\"";
                }
            }
        }
        files.files.emplace_back("text/" + language + ".json", text + " }");
    }
    std::ranges::sort(files.files);
    auto package = campaign::open_package(std::move(files));
    INFO((package ? std::string{} : campaign::sentences_of(package.error())));
    REQUIRE(package.has_value());
    return *package;
}

// A program with the player's data and a save folder of its own.
struct Program {
    app::Options options{};
    app::Session session{};
    ui::ScreenStack stack{};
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
        INFO((menu ? std::string{} : menu.error()));
        REQUIRE(menu.has_value());
        stack.push(std::move(*menu));
    }
};

struct Box {
    std::string kind{}, text{};
    bool first_day = false;  // before the first turn of a map
    friend bool operator==(const Box&, const Box&) = default;
};

// Reads box after box with Enter until the map or the main menu is the player's; `look` is called at each open one.
std::vector<Box> read_on(Program& p, const std::function<void()>& look) {
    std::vector<Box> out;
    int still = 0;
    for (int guard = 0; guard < 400 && still < 5; ++guard) {
        const std::string name{p.stack.top()->name()};
        if (name == "main-menu") {
            break;
        }
        if (name == "galaxy-map") {
            ++still;
            p.stack.tick();
            continue;
        }
        still = 0;
        Box box{.kind = name, .first_day = p.session.save->header.stardate_x10 == 35000};
        if (const auto* titled = dynamic_cast<const ui::TitledBoxScreen*>(p.stack.top())) {
            box.text = titled->title() + ": " + titled->text();
        } else if (const auto* page = dynamic_cast<const ui::CampaignPage*>(p.stack.top())) {
            box.text = page->words();
        } else if (const auto* notice = dynamic_cast<const ui::NoticeBoxScreen*>(p.stack.top())) {
            box.text = notice->text();
        } else if (const auto* question = dynamic_cast<const ui::ConfirmBoxScreen*>(p.stack.top())) {
            box.text = question->text();
        }
        out.push_back(box);
        look();
        p.stack.next_key_counts();  // no player: the test does not wait
        ui::InputEvent enter;
        enter.type = ui::InputEvent::Type::key_down;
        enter.key = ui::Key::enter;
        p.stack.handle(enter);
    }
    return out;
}

std::string text_of(const std::vector<Box>& boxes) {
    std::string out;
    for (const Box& b : boxes) {
        out += "[" + b.kind + "] " + b.text + "\n";
    }
    return out;
}

// Whether `boxes` ends with those of `all` from `from` on.
bool ends_with(const std::vector<Box>& boxes, const std::vector<Box>& all, std::size_t from) {
    const std::size_t count = all.size() - from;
    return boxes.size() >= count && std::equal(all.begin() + static_cast<std::ptrdiff_t>(from), all.end(),
                                               boxes.end() - static_cast<std::ptrdiff_t>(count));
}

}  // namespace

TEST_CASE("campaign: with branches to each ending, saved and loaded at every box (needs MOO2_LBX_DIR)",
          "[app][campaign][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const auto package = branches();
    // What the player does on each map, and the ending it leads to.
    enum class Plays { win, lose, flee };
    using enum Plays;
    struct Route {
        std::vector<Plays> maps;
        std::string end;
    };
    const std::vector<Route> routes{
        {{win, win}, "glory"}, {{win, lose}, "ruin"}, {{flee, win}, "peace"}, {{lose, win, win}, "glory"}};
    for (const Language language : {Language::english, Language::german}) {
        const std::string words = language == Language::german ? "de " : "en ";
        for (const Route& route : routes) {
            INFO(words << "to " << route.end << ", " << route.maps.size() << " maps");
            const fs::path saves = test::unique_root("campaign-branches") / "saves";
            fs::remove_all(saves);
            Program p{dir, saves, language};
            auto started = app::start_campaign(p.options, p.session, package, campaign::Level::normal);
            INFO((started ? std::string{} : started.error()));
            REQUIRE(started.has_value());
            p.stack.request(std::move(*started));

            // At every box: closed, saved, loaded by another program, read on there.
            std::string all_read;
            const auto read = [&] {
                std::vector<std::vector<Box>> loaded;
                const std::vector<Box> boxes = read_on(p, [&] {
                    const std::string error = app::write_closing_save(p.session);
                    INFO(error);
                    REQUIRE(error.empty());
                    Program other{dir, saves, language};
                    auto map = app::load_into_session(other.options, other.session, saves / "SAVE10.omsave");
                    INFO((map ? std::string{} : map.error()));
                    REQUIRE(map.has_value());
                    other.stack.reset(std::move(*map));
                    loaded.push_back(read_on(other, [] {}));
                });
                for (std::size_t i = 0; i < boxes.size(); ++i) {
                    INFO("saved at box " << i << " of\n"
                                         << text_of(boxes) << "\nafter the load\n"
                                         << text_of(loaded[i]));
                    // Before the first turn the briefing is #1490, an open message of the last turn #1541; both have
                    // tests of their own.
                    const std::size_t from = boxes[i].first_day              ? boxes.size() - 1
                                             : boxes[i].kind == "notice-box" ? i + 1
                                                                             : i;
                    CHECK(ends_with(loaded[i], boxes, from));
                }
                all_read += text_of(boxes);
                return boxes;
            };
            std::vector<Box> last = read();
            CHECK(last.size() == 5);  // two pages, the goals, the message, the name of the home star
            // The next map takes ruler and race from the one before: when nobody knows in which language's signs they
            // are, nobody knows it there either (#2149).
            const bool unknown = route.maps.size() == 3;
            CHECK_FALSE(p.session.names_unknown);
            p.session.names_unknown = unknown;
            for (const Plays plays : route.maps) {
                REQUIRE(p.session.campaign);
                CHECK(p.session.names_unknown == unknown);
                CHECK(app::make_sidecar(p.session).names_language.has_value() == !unknown);
                auto game = std::make_shared<app::CampaignGame>(*p.session.campaign);
                game->state.variables = {plays == lose ? 1 : 0, plays == flee ? 1 : 0};
                p.session.campaign = game;
                for (int turn = 0; turn < 3; ++turn) {
                    p.session.pending_reports.clear();
                    p.session.pending_news.clear();
                    const std::string error = app::end_turn(p.session);
                    INFO(error);
                    REQUIRE(error.empty());
                }
                REQUIRE(app::campaign_map_ended(p.session));
                auto map = app::build_galaxy_map(p.session, "test");
                REQUIRE(map.has_value());
                app::arm_campaign_end(p.session, **map);
                p.stack.reset(std::move(*map));
                last = read();
                const std::string told = text_of(last);
                INFO(told);
                CHECK(told.find(" last") != std::string::npos);  // the message of the last turn, then the result
                // On the page after this map; the card tells of all maps.
                const bool medal = std::ranges::any_of(last, [&](const Box& b) {
                    return b.kind == "campaign-result" &&
                           b.text.find(language == Language::german ? "Medaille" : "Medal") != std::string::npos;
                });
                CHECK(medal == (plays == win));  // #1576
            }
            CHECK(p.stack.top()->name() == "main-menu");
            CHECK_FALSE(p.session.campaign);
            INFO(all_read);
            CHECK(all_read.find(words + route.end + " one") != std::string::npos);
            CHECK(all_read.find(words + route.end + " two") != std::string::npos);
            CHECK(all_read.find(words + "first hello") != std::string::npos);
        }
    }
}
