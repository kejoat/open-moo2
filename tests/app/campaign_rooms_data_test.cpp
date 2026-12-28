// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The sample in which somebody speaks in each room of the game (#1937), in the running program: from its first word to
// its ending in both languages, by keys and by mouse; saved and loaded in the middle of a talk; left with Escape; and
// with data in which every room is missing or damaged. Needs MOO2_LBX_DIR.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "../test_tmp.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/campaign_game.hpp"
#include "openmoo2/app/open_windows.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/app/turn_events.hpp"
#include "openmoo2/audio/stream.hpp"
#include "openmoo2/campaign/package.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/room_screen.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "openmoo2/ui/titled_box.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;
using Names = std::vector<std::string>;

namespace {

// `clip`: the sequence behind the map begins with a small film.
std::shared_ptr<const campaign::Package> sample(bool clip = false) {
    auto files = campaign::read_folder(fs::path(OPENMOO2_SOURCE_DIR) / "docs/design/campaign-format/the-visitors");
    REQUIRE(files.has_value());
    if (clip) {
        constexpr std::string_view kStep = "\"steps\": [{ \"show\": \"scene\"";
        std::string& main =
            std::ranges::find(files->files, "campaign.json", [](const auto& f) { return f.first; })->second;
        const std::size_t at = main.find(kStep);
        REQUIRE(at != std::string::npos);
        main.insert(at + 10, R"({ "show": "game_video", "clip": "guardian_beaten" }, )");
    }
    auto package = campaign::open_package(std::move(*files));
    INFO((package ? std::string{} : campaign::sentences_of(package.error())));
    REQUIRE(package.has_value());
    return *package;
}

// The windows in which the campaign speaks; everything else is the player's.
bool speaks(std::string_view name) {
    return name.starts_with("room-") || name == "portrait-box" || name == "titled-box" || name == "notice-box" ||
           name == "video" || name == "event-clip";
}

struct Program {
    app::Options options{};
    app::Session session{};
    ui::ScreenStack stack{};
    audio::NullSink sink{};
    bool mouse = false;
    Names seen{};         // windows in their order, one that stays with another page once
    std::string words{};  // everything that was said

    Program(const std::string& data, const fs::path& saves, Language language) {
        options.headless = true;
        options.data_dir = data;
        options.seed = 1937;
        session.program_mode = session.game_mode = save::SidecarMode::modern;
        auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
        REQUIRE(rules.has_value());
        session.rules = std::make_shared<content::GameRules>(std::move(*rules));
        session.language = language;
        session.language_chosen = true;
        session.save_dir = saves;
        session.audio_sink = &sink;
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
    void start(bool clip = false) {
        auto started = app::start_campaign(options, session, sample(clip), campaign::Level::normal);
        INFO((started ? std::string{} : started.error()));
        REQUIRE(started.has_value());
        stack.request(std::move(*started));
    }
    [[nodiscard]] std::string top() { return std::string{stack.top()->name()}; }
    void wait() {
        for (int n = 0; n < 2 * ui::kMarkRestTicks; ++n) {
            stack.tick();
        }
    }
    void input(ui::Key key) {
        const ui::Screen* const before = stack.top();
        if (!mouse || key == ui::Key::escape) {
            ui::InputEvent e;
            e.key = key;
            stack.handle(e);
            return;
        }
        for (const auto type : {ui::InputEvent::Type::mouse_down, ui::InputEvent::Type::mouse_up}) {
            ui::InputEvent e;
            e.type = type;
            e.pos = {320, 240};
            if (stack.top() == before) {
                stack.handle(e);
            }
        }
    }
    // What the window on top says now.
    void read_top() {
        const ui::Screen* const now = stack.top();
        const auto add = [this](const ui::SpokenPage& page) {
            words += page.who + " ";
            for (const std::string& line : page.lines) {
                words += line + " ";
            }
        };
        if (const auto* room = dynamic_cast<const ui::RoomScreen*>(now)) {
            add(room->pages()[room->page()]);
        } else if (const auto* portrait = dynamic_cast<const ui::PortraitBoxScreen*>(now)) {
            add(portrait->pages()[portrait->page()]);
        } else if (const auto* box = dynamic_cast<const ui::TitledBoxScreen*>(now)) {
            words += box->text() + " ";
        } else if (const auto* notice = dynamic_cast<const ui::NoticeBoxScreen*>(now)) {
            words += notice->text() + " ";
        }
    }
    // Waits for the map's windows, then listens until nobody speaks any more, or until the window `stop` opens.
    void listen(std::string_view stop = {}) {
        const ui::Screen* last = nullptr;
        int quiet = 0;
        for (int guard = 0; guard < 300 && quiet < 3; ++guard) {
            wait();  // as somebody who looks first; a film goes on, and black behind it ends
            const std::string name = top();
            if (!speaks(name)) {
                last = nullptr;
                ++quiet;
                continue;
            }
            quiet = 0;
            if (stack.top() != last) {
                seen.push_back(name);
                last = stack.top();
            }
            if (name == stop) {
                return;
            }
            read_top();
            ui::Surface surface;
            stack.draw(surface);
            input(ui::Key::enter);
        }
    }
    void show_map() {
        auto map = app::build_galaxy_map(session, "test");
        REQUIRE(map.has_value());
        app::arm_research_prompt(session, **map);
        app::arm_campaign_end(session, **map);
        stack.reset(std::move(*map));
    }
    void turn() {
        const std::string error = app::end_turn(session);
        INFO(error);
        REQUIRE(error.empty());
        show_map();
    }
    void end_map() {
        REQUIRE(session.campaign);
        auto game = std::make_shared<app::CampaignGame>(*session.campaign);
        game->state.result = "won";
        session.campaign = game;
        show_map();
    }
    // Whether the beginning of a text of the campaign was said; the boxes break their lines by themselves.
    [[nodiscard]] bool heard(std::string_view key, std::size_t letters = 30) const {
        const std::string wanted =
            render::utf8_to_font_text(sample()->texts.find(key, session.language == Language::german ? "de" : "en"));
        std::string said = words;
        std::ranges::replace(said, '\n', ' ');
        return said.find(wanted.substr(0, letters)) != std::string::npos;
    }
    [[nodiscard]] std::size_t times(std::string_view name) const {
        return static_cast<std::size_t>(std::ranges::count(seen, std::string{name}));
    }
    void load(const fs::path& file) {
        auto map = app::load_into_session(options, session, file);
        INFO((map ? std::string{} : map.error()));
        REQUIRE(map.has_value());
        stack.reset(std::move(*map));
    }
};

// The data without some files, or with them cut off: links to the player's own, never a change of them.
fs::path data_without(const std::string& dir, const fs::path& root, const Names& gone, bool cut) {
    const fs::path data = root / (cut ? "cut" : "gone");
    fs::create_directories(data);
    for (const auto& entry : fs::directory_iterator(content::from_utf8(dir))) {
        const fs::path to = data / entry.path().filename();
        if (!entry.is_regular_file()) {
            continue;
        }
        if (std::ranges::find(gone, content::to_utf8(entry.path().filename())) != gone.end()) {
            if (cut) {
                std::ifstream in(entry.path(), std::ios::binary);
                std::string head(600, '\0');
                in.read(head.data(), static_cast<std::streamsize>(head.size()));
                std::ofstream(to, std::ios::binary) << head;
            }
            continue;
        }
        std::error_code ec;
        fs::create_hard_link(entry.path(), to, ec);
        if (ec) {
            fs::copy_file(entry.path(), to);
        }
    }
    return data;
}

}  // namespace

TEST_CASE("campaign rooms: the sample from its first word to its end, by keys and by mouse (needs MOO2_LBX_DIR)",
          "[app][campaign][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    for (const Language language : {Language::english, Language::german}) {
        for (const bool mouse : {false, true}) {
            INFO((language == Language::german ? "de" : "en") << (mouse ? " mouse" : " keys"));
            Program p{dir, test::unique_root("campaign-rooms") / "saves", language};
            p.mouse = mouse;
            p.start();
            CHECK(p.top() == "room-news");
            CHECK(p.session.pending_reports.empty());
            p.listen();
            // The evening, then on the map the briefing, the goals and the adviser of its start.
            CHECK(p.seen == Names{"room-news", "video", "titled-box", "room-audience", "titled-box", "titled-box",
                                  "portrait-box"});
            for (const char* const key : {"evening.news", "evening.film", "evening.envoy_goes", "harbour.briefing",
                                          "adviser.one", "adviser.two", "envoy.name"}) {
                INFO(key);
                CHECK(p.heard(key));
            }
            CHECK(p.words.find('{') == std::string::npos);
            CHECK(p.top() != "portrait-box");
            REQUIRE(p.session.campaign);
            CHECK(p.session.campaign->state.scenes.empty());
            CHECK(p.session.campaign->state.variables == std::vector<std::int64_t>{1});

            p.seen.clear();
            p.turn();
            CHECK(app::scene_waits(p.session));
            p.listen();
            CHECK(p.times("room-invaders") == 1);
            CHECK(p.heard("guest.two"));
            p.turn();
            p.listen();
            CHECK(p.times("room-invaders") == 1);  // not again
            CHECK(p.times("room-council") == 0);
            p.turn();
            p.listen();
            CHECK(p.times("room-council") == 1);
            CHECK(p.heard("assembly.one"));
            CHECK(p.heard("assembly.heard"));  // the flag of the evening

            p.seen.clear();
            p.end_map();
            p.listen();
            CHECK(p.top() == "main-menu");
            CHECK(p.heard("farewell.one"));
            CHECK(p.heard("end.text"));
        }
    }
}

TEST_CASE("campaign rooms: a save in the middle of a talk neither loses nor repeats it (needs MOO2_LBX_DIR)",
          "[app][campaign][saves][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path saves = test::unique_root("campaign-rooms-saves") / "saves";
    const auto save = [&](Program& p, int slot) {
        const std::string error = app::save_to_slot(p.session, slot, "talk");
        INFO(error);
        REQUIRE(error.empty());
        return app::game_save_path(p.session, saves, "SAVE" + std::to_string(slot));
    };
    Program p{dir, saves, Language::english};
    p.start();
    // At the start of the map, while the adviser speaks, and behind him.
    p.listen("portrait-box");
    REQUIRE(p.top() == "portrait-box");
    const fs::path adviser = save(p, 1);
    p.listen();
    const fs::path start = save(p, 2);
    {
        Program again{dir, saves, Language::english};
        again.load(adviser);
        again.listen();
        CHECK(again.times("portrait-box") == 1);
        CHECK(again.heard("adviser.two"));
    }
    {
        Program behind{dir, saves, Language::english};
        behind.load(start);
        behind.listen();
        CHECK(behind.times("titled-box") >= 2);  // the briefing and the goals come again, as before
        CHECK(behind.times("portrait-box") == 0);
    }
    // In the middle of the map: before anything was seen, on the second page of the talk, and behind it.
    p.turn();
    const fs::path before = save(p, 3);
    p.seen.clear();
    p.listen("room-invaders");
    REQUIRE(p.top() == "room-invaders");
    p.input(ui::Key::enter);
    REQUIRE(p.top() == "room-invaders");
    const fs::path middle = save(p, 4);
    p.listen();
    REQUIRE_FALSE(app::scene_waits(p.session));
    const fs::path after = save(p, 5);
    for (const auto& [file, times] : {std::pair{before, 1}, {middle, 1}, {after, 0}}) {
        INFO(content::to_utf8(file));
        Program other{dir, saves, Language::english};
        other.load(file);
        CHECK(app::scene_waits(other.session) == (times == 1));
        other.listen();
        CHECK(other.times("room-invaders") == static_cast<std::size_t>(times));
        CHECK(other.heard("guest.one") == (times == 1));
        CHECK(other.session.campaign->state == p.session.campaign->state);
        // Whoever has only listened has done something that is worth saving: else it would come once more.
        CHECK(app::nothing_played(other.session) == (times == 0));
    }
    // The map is over while somebody waits: he speaks before the result.
    Program ends{dir, saves, Language::english};
    ends.load(before);
    ends.end_map();
    ends.listen();
    REQUIRE(ends.times("room-invaders") == 1);
    const auto room = std::ranges::find(ends.seen, "room-invaders");
    CHECK(std::find(room, ends.seen.end(), "titled-box") != ends.seen.end());
    CHECK(ends.top() == "main-menu");
}

TEST_CASE("campaign rooms: only the player it is for hears a scene (needs MOO2_LBX_DIR)", "[app][campaign][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    Program p{dir, test::unique_root("campaign-rooms-seat") / "saves", Language::english};
    p.start();
    p.listen();
    p.turn();
    REQUIRE(app::scene_waits(p.session));
    p.session.viewer = 1;
    CHECK_FALSE(app::scene_waits(p.session));
    CHECK(app::show_waiting_scenes(p.session).kind == ui::Transition::Kind::stay);
    CHECK(p.session.campaign->state.scenes.size() == 1);
    p.session.pending_reports.clear();
    p.session.pending_news.clear();
    p.session.pending_invaders.reset();
    p.session.pending_summary = false;
    CHECK_FALSE(app::waiting_windows(p.session));
    p.session.viewer = 0;
    CHECK(app::scene_waits(p.session));
    CHECK(app::waiting_windows(p.session));  // so a map that is loaded asks for it
}

TEST_CASE("campaign rooms: two who wait speak one after the other, a save between them knows it (needs MOO2_LBX_DIR)",
          "[app][campaign][saves][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path saves = test::unique_root("campaign-rooms-two") / "saves";
    Program p{dir, saves, Language::english};
    p.start();
    p.listen();
    p.turn();
    auto game = std::make_shared<app::CampaignGame>(*p.session.campaign);
    REQUIRE(game->state.scenes.size() == 1);
    game->state.scenes.push_back({.scene = 2, .turn = 1});  // the assembly, behind the cold guest
    p.session.campaign = game;
    p.show_map();
    p.listen("room-council");
    CHECK(p.times("room-invaders") == 1);
    REQUIRE(p.top() == "room-council");
    CHECK(p.session.campaign->state.scenes == std::vector<sim::WaitingScene>{{.scene = 2, .turn = 1}});
    REQUIRE(app::save_to_slot(p.session, 1, "two").empty());
    Program other{dir, saves, Language::english};
    other.load(app::game_save_path(other.session, saves, "SAVE1"));
    other.listen();
    CHECK(other.times("room-invaders") == 0);
    CHECK(other.times("room-council") == 1);
    CHECK(other.session.campaign->state.scenes.empty());
}

TEST_CASE("campaign rooms: a scene without a line for now is not announced and goes away (needs MOO2_LBX_DIR)",
          "[app][campaign][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    Program p{dir, test::unique_root("campaign-rooms-silent") / "saves", Language::english};
    p.start();
    p.listen();
    p.turn();
    const auto announced = [&] {
        return std::ranges::any_of(app::collect_turn_events(p.session).events, [](const app::CollectedEvent& e) {
            return e.event.text.find("Somebody speaks to you") != std::string::npos;
        });
    };
    CHECK(app::somebody_speaks(p.session));
    CHECK(announced());
    // Every line of the scene that waits now asks for a flag that is not set.
    auto game = std::make_shared<app::CampaignGame>(*p.session.campaign);
    auto package = std::make_shared<campaign::Package>(*game->package);
    game->state.variables = {0};
    for (campaign::TalkLine& line : package->campaign.scenes.at(1).talk) {
        line.when = {campaign::Condition{.kind = sim::ConditionKind::flag, .ref = "listened"}};
    }
    game->package = package;
    p.session.campaign = game;
    CHECK(app::scene_waits(p.session));
    CHECK_FALSE(app::somebody_speaks(p.session));
    CHECK_FALSE(announced());
    p.show_map();
    p.listen();
    CHECK(p.times("room-invaders") == 0);
    CHECK_FALSE(app::scene_waits(p.session));
}

TEST_CASE("campaign rooms: without the picture of the box the rooms are shown all the same (needs MOO2_LBX_DIR)",
          "[app][campaign][damage][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path root = test::unique_root("campaign-rooms-box", fs::path(OPENMOO2_SOURCE_DIR) / "local" / "tmp");
    Program p{content::to_utf8(data_without(dir, root, {"TEXTBOX.LBX"}, false)), root / "saves", Language::english};
    p.start();
    p.listen();
    CHECK(p.times("room-news") == 1);
    CHECK(p.times("room-audience") == 1);
    CHECK(p.times("titled-box") == 0);
    p.turn();
    p.listen();
    CHECK(p.times("room-invaders") == 1);
    CHECK(p.heard("guest.two"));
    CHECK_FALSE(app::scene_waits(p.session));
    std::error_code ec;
    fs::remove_all(root, ec);
}

TEST_CASE("campaign rooms: Escape leaves the whole sequence, and a talk on the map (needs MOO2_LBX_DIR)",
          "[app][campaign][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    // From the studio, the film, the box behind it and the audience.
    for (const std::string from : {"room-news", "video", "titled-box", "room-audience"}) {
        INFO(from);
        Program p{dir, test::unique_root("campaign-rooms-escape") / "saves", Language::german};
        p.start();
        p.listen(from);
        REQUIRE(p.top() == from);
        CHECK_FALSE(p.session.campaign);
        p.input(ui::Key::escape);
        REQUIRE(p.session.campaign);  // the map is there, and the story knows of the evening
        CHECK(p.session.campaign->run.station == "harbour");
        CHECK(p.session.campaign->state.variables == std::vector<std::int64_t>{1});
        p.listen("portrait-box");
        REQUIRE(p.top() == "portrait-box");
        p.input(ui::Key::escape);
        CHECK(p.session.campaign->state.scenes.empty());
        CHECK(p.top() != "portrait-box");
    }
}

TEST_CASE("campaign rooms: a small film stands over the map, and Escape in it leaves the story (needs MOO2_LBX_DIR)",
          "[app][campaign][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    for (const bool escape : {false, true}) {
        Program p{dir, test::unique_root("campaign-rooms-film") / "saves", Language::english};
        p.start(true);
        p.listen();
        p.end_map();
        p.listen("event-clip");
        REQUIRE(p.top() == "event-clip");
        CHECK(p.stack.size() == 2);
        p.input(escape ? ui::Key::escape : ui::Key::enter);
        p.listen();
        CHECK(p.top() == "main-menu");
        CHECK(p.heard("farewell.one") == !escape);
        CHECK(p.heard("end.text"));  // the ending is another station
    }
}

TEST_CASE("campaign rooms: without the rooms, or with damaged ones, the words come in boxes (needs MOO2_LBX_DIR)",
          "[app][campaign][damage][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path root = test::unique_root("campaign-rooms-damage", fs::path(OPENMOO2_SOURCE_DIR) / "local" / "tmp");
    const Names rooms{"DIPLOMAT.LBX", "EVENTS.LBX", "ANTAROOM.LBX", "COUNCIL.LBX", "OFFICER.LBX", "ANATKFIN.LBX"};
    for (const bool cut : {false, true}) {
        INFO((cut ? "cut off" : "gone"));
        Program p{content::to_utf8(data_without(dir, root, rooms, cut)), root / "saves", Language::english};
        p.start();
        p.listen();
        for (int n = 0; n < 3; ++n) {
            p.turn();
            p.listen();
        }
        p.end_map();
        p.listen();
        CHECK(p.top() == "main-menu");
        for (const std::string& name : p.seen) {
            CHECK((name == "titled-box" || name == "notice-box"));
        }
        for (const char* const key :
             {"evening.news", "evening.film", "evening.envoy", "evening.envoy_goes", "adviser.one", "adviser.two",
              "guest.one", "guest.two", "assembly.one", "assembly.heard", "farewell.one"}) {
            INFO(key);
            CHECK(p.heard(key, key == std::string_view{"evening.envoy"} ? 0 : 20));
        }
        CHECK(p.heard("envoy.name"));
        // Told once, however many rooms are missing.
        constexpr std::string_view kTold = "spoke here in a room";
        std::string said = p.words;
        std::ranges::replace(said, '\n', ' ');
        const std::size_t first = said.find(kTold);
        CHECK(first != std::string::npos);
        CHECK(said.find(kTold, first + 1) == std::string::npos);
    }
    std::error_code ec;
    fs::remove_all(root, ec);
}
