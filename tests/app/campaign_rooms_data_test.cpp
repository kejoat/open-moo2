// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The sample in which somebody speaks in each room of the game (#1937), in the running program: from its first word to
// its ending in both languages, by keys and by mouse; saved and loaded in the middle of a talk; left with Escape; and
// with data in which every room is missing or damaged. Needs MOO2_LBX_DIR.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "../../src/app/src/campaign_boxes.hpp"
#include "../../src/app/src/campaign_story.hpp"
#include "../test_tmp.hpp"
#include "goals_window.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/campaign_game.hpp"
#include "openmoo2/app/data_names.hpp"
#include "openmoo2/app/open_windows.hpp"
#include "openmoo2/app/replay_player.hpp"
#include "openmoo2/app/rules_of_game.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/app/turn_events.hpp"
#include "openmoo2/audio/stream.hpp"
#include "openmoo2/campaign/package.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/ui/campaign_pages.hpp"
#include "openmoo2/ui/choice_box.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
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
           name == "video" || name == "event-clip" || name == "choice-box" || name == test::kGoalsWindow ||
           name == "campaign-result" || name == "campaign-card";
}

struct Program {
    app::Options options{};
    app::Session session{};
    ui::ScreenStack stack{};
    audio::NullSink sink{};
    bool mouse = false;
    Names seen{};                // windows in their order, one that stays with another page once
    std::string words{};         // everything that was said
    std::vector<int> answers{};  // the options that are taken, in their order; behind them always the last one
    std::size_t answered = 0;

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
    // Takes an option of a question, with its number or with the mouse.
    void answer(const ui::ChoiceBoxScreen& box) {
        const std::size_t option =
            answered < answers.size() ? static_cast<std::size_t>(answers[answered]) : box.options().size() - 1;
        ++answered;
        REQUIRE(option < box.options().size());
        INFO("option " << option << " of " << box.words().text);
        ui::InputEvent e;
        if (!mouse) {
            e.key = ui::Key::character;
            e.character = static_cast<char>('1' + option);
            stack.handle(e);
            return;
        }
        const auto at = box.option_rect(option);
        REQUIRE(at.has_value());
        for (const auto type : {ui::InputEvent::Type::mouse_down, ui::InputEvent::Type::mouse_up}) {
            e.type = type;
            e.pos = {at->x + at->w / 2, at->y + 3};
            stack.handle(e);
        }
    }
    void input(ui::Key key) {
        const ui::Screen* const before = stack.top();
        if (const auto* box = dynamic_cast<const ui::ChoiceBoxScreen*>(before);
            box != nullptr && key == ui::Key::enter) {
            answer(*box);
            return;
        }
        if (!mouse || key == ui::Key::escape || before->name() == test::kGoalsWindow) {
            ui::InputEvent e;
            e.key = key;
            stack.handle(e);
            return;
        }
        const std::uint64_t window = stack.window_number();
        for (const auto type : {ui::InputEvent::Type::mouse_down, ui::InputEvent::Type::mouse_up}) {
            ui::InputEvent e;
            e.type = type;
            e.pos = {320, 240};
            if (const auto* page = dynamic_cast<const ui::CampaignPage*>(before)) {  // the card waits for its button
                const render::Rect r = page->buttons().rect(0);
                e.pos = {r.x + r.w / 2, r.y + r.h / 2};
            }
            if (stack.window_number() == window) {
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
        } else if (now->name() == test::kGoalsWindow) {
            words += test::goals_words(now) + " ";
        } else if (const auto* page = dynamic_cast<const ui::CampaignPage*>(now)) {
            words += page->words() + " ";
        } else if (const auto* choice = dynamic_cast<const ui::ChoiceBoxScreen*>(now)) {
            words += choice->words().text + " ";
            for (const ui::ChoiceOption& o : choice->options()) {
                words += o.text + " " + (o.open ? "" : o.reason + " ");
            }
        } else if (const auto* notice = dynamic_cast<const ui::NoticeBoxScreen*>(now)) {
            words += notice->text() + " ";
        }
    }
    // Waits for the map's windows, then listens until nobody speaks any more, or until the window `stop` opens.
    void listen(std::string_view stop = {}) {
        // By the stack's own number: a new window can get the address of the one that has just closed.
        std::uint64_t last = 0;
        int quiet = 0;
        for (int guard = 0; guard < 300 && quiet < 3; ++guard) {
            wait();  // as somebody who looks first; a film goes on, and black behind it ends
            const std::string name = top();
            if (!speaks(name)) {
                last = 0;
                ++quiet;
                continue;
            }
            quiet = 0;
            if (stack.window_number() != last) {
                seen.push_back(name);
                last = stack.window_number();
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
            // The evening, then on the map the adviser, who asks whether anything else is needed, the briefing, the
            // goals.
            CHECK(p.seen == Names{"room-news", "video", "titled-box", "room-audience", "portrait-box", "choice-box",
                                  "titled-box", "titled-box"});
            for (const char* const key : {"evening.news", "evening.film", "evening.envoy_goes", "harbour.briefing",
                                          "adviser.one", "adviser.two", "envoy.name"}) {
                INFO(key);
                CHECK(p.heard(key, key == std::string_view{"harbour.briefing"} ? 12 : 30));  // then comes the date
            }
            // In plain words: the sign has another code with some data (#2849).
            CHECK(app::data_name(p.session, p.words).find('{') == std::string::npos);
            CHECK(p.top() != "portrait-box");
            REQUIRE(p.session.campaign);
            CHECK(p.session.campaign->state.scenes.empty());
            CHECK(p.session.campaign->state.variables == std::vector<std::int64_t>{1, 0, 0});
            // As the player's data write it.
            CHECK((p.words.find("4120,0") != std::string::npos || p.words.find("4120.0") != std::string::npos));

            // The guest: why, then the lamps go out; the reply comes in his room.
            p.seen.clear();
            p.answers = {0, 0};
            p.answered = 0;
            p.turn();
            CHECK(app::scene_waits(p.session));
            p.listen();
            CHECK(p.answered == 2);
            CHECK(p.times("choice-box") == 2);
            for (const char* const key : {"guest.two", "guest.because", "guest.pleased"}) {
                CHECK(p.heard(key, 20));
            }
            CHECK(p.session.campaign->state.variables[1] == 1);
            const std::size_t rooms = p.times("room-invaders");
            p.turn();
            p.listen();
            CHECK(p.times("room-invaders") == rooms);  // not again
            CHECK(p.times("room-council") == 0);
            p.turn();
            p.listen();
            CHECK(p.times("room-council") == 1);
            CHECK(p.heard("assembly.one"));
            CHECK(p.heard("assembly.heard"));  // the flag of the evening

            p.seen.clear();
            p.answers = {0};
            p.answered = 0;
            p.end_map();
            p.listen();
            CHECK(p.top() == "main-menu");
            CHECK(p.heard("farewell.one"));
            CHECK(p.heard("farewell.burn"));
            CHECK(p.heard("end.text"));
            CHECK(p.heard("end.dark"));  // of the answer on the map
            CHECK(p.heard("end.lamp"));  // and of the one behind it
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
        CHECK(behind.times("choice-box") == 0);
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
        CHECK((other.times("room-invaders") > 0) == (times == 1));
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
    REQUIRE(ends.times("room-invaders") >= 1);
    const auto room = std::ranges::find(ends.seen, "room-invaders");
    CHECK(std::find(room, ends.seen.end(), "campaign-result") != ends.seen.end());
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
    game->state.scenes.push_back({.scene = 3, .turn = 1});  // the assembly, behind the cold guest
    p.session.campaign = game;
    p.show_map();
    p.listen("room-council");
    CHECK(p.times("room-invaders") >= 1);
    REQUIRE(p.top() == "room-council");
    CHECK(p.session.campaign->state.scenes == std::vector<sim::WaitingScene>{{.scene = 3, .turn = 1}});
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
    CHECK(app::question_waits(p.session));
    CHECK_FALSE(announced());  // it says that somebody waits for an answer
    // The same scene without its question.
    auto game = std::make_shared<app::CampaignGame>(*p.session.campaign);
    game->mission.talks.clear();
    p.session.campaign = game;
    CHECK(announced());
    // Every line of the scene that waits now asks for a flag that is not set.
    game = std::make_shared<app::CampaignGame>(*game);
    auto package = std::make_shared<campaign::Package>(*game->package);
    game->state.variables = {0, 0, 0};
    for (campaign::TalkLine& line : package->campaign.scenes.at(1).talk) {
        line.when = {campaign::Condition{.kind = sim::ConditionKind::flag, .ref = "listened"}};
    }
    package->campaign.scenes.at(1).answers.clear();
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

TEST_CASE("campaign rooms: without the picture of the box a plain one asks and tells (needs MOO2_LBX_DIR)",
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
    CHECK(p.times("choice-box") >= 1);
    CHECK(p.heard("adviser.two"));
    p.turn();
    p.answers = {1};
    p.answered = 0;
    p.listen();
    CHECK(p.times("room-invaders") >= 1);
    CHECK(p.heard("guest.two"));
    CHECK(p.session.campaign->state.variables[1] == 1);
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
        CHECK(p.session.campaign->state.variables == std::vector<std::int64_t>{1, 0, 0});
        p.listen("portrait-box");
        REQUIRE(p.top() == "portrait-box");
        p.input(ui::Key::escape);
        // Up to his question; before the briefing that has to be answered.
        REQUIRE(p.top() == "choice-box");
        p.input(ui::Key::escape);
        CHECK(p.top() == "choice-box");
        p.listen();
        CHECK(p.session.campaign->state.scenes.empty());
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
        CHECK(p.heard("farewell.two"));  // the question comes also to who leaves the rest
        CHECK(p.heard("end.text"));      // the ending is another station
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
            CHECK((name == "titled-box" || name == "notice-box" || name == "choice-box" ||
                   name.starts_with("campaign-")));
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

TEST_CASE("campaign talks: a question can be put off, TURN asks again, and the turn does not end (needs MOO2_LBX_DIR)",
          "[app][campaign][saves][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path saves = test::unique_root("campaign-talks-later") / "saves";
    Program p{dir, saves, Language::english};
    p.start();
    p.listen();
    p.turn();
    p.listen("choice-box");
    REQUIRE(p.top() == "choice-box");
    p.input(ui::Key::escape);
    p.wait();
    // The map stands there; the talk does not come back by itself.
    for (int n = 0; n < 12; ++n) {
        p.wait();
        CHECK_FALSE(speaks(p.top()));
        if (p.top() != "galaxy-map") {  // the usual windows of the turn
            p.input(n % 2 == 0 ? ui::Key::escape : ui::Key::enter);
        }
    }
    INFO(p.top());
    CHECK_FALSE(app::scene_waits(p.session));
    CHECK(app::question_waits(p.session));
    CHECK_FALSE(app::end_turn(p.session).empty());
    const auto date = save::full_stardate(*p.session.save);
    REQUIRE(app::save_to_slot(p.session, 1, "later").empty());
    auto* map = dynamic_cast<ui::GalaxyMapScreen*>(p.stack.top());
    REQUIRE(map != nullptr);
    p.stack.request(map->press_turn());
    p.seen.clear();
    p.answers = {1};
    p.answered = 0;
    p.listen();
    CHECK(p.times("choice-box") == 1);
    CHECK(save::full_stardate(*p.session.save) == date);
    CHECK_FALSE(app::question_waits(p.session));
    // A load asks at once.
    Program other{dir, saves, Language::english};
    other.load(app::game_save_path(other.session, saves, "SAVE1"));
    CHECK(app::scene_waits(other.session));
    other.answers = {1};
    other.listen();
    CHECK(other.session.campaign->state == p.session.campaign->state);
    // Another human at the computer is not asked.
    Program seat{dir, saves, Language::english};
    seat.load(app::game_save_path(seat.session, saves, "SAVE1"));
    seat.session.viewer = 1;
    CHECK_FALSE(app::question_waits(seat.session));
}

TEST_CASE(
    "campaign talks: the same answers give the same game, also through a save and in the replay "
    "(needs MOO2_LBX_DIR)",
    "[app][campaign][saves][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path saves = test::unique_root("campaign-talks-same") / "saves";
    std::vector<save::SaveFile> ends;
    std::vector<sim::MissionState> states;
    std::vector<std::vector<std::string>> journals;
    for (const bool through : {false, true}) {
        Program p{dir, saves, Language::english};
        p.session.comforts.replays = true;
        p.start();
        p.listen();
        p.turn();
        if (through) {  // in front of the question
            p.listen("choice-box");
            REQUIRE(app::save_to_slot(p.session, 2, "").empty());
            p.load(app::game_save_path(p.session, saves, "SAVE2"));
        }
        const std::uint32_t money = p.session.save->players[0].treasury_bc;
        p.answers = {2, 0};  // money, and the price is paid
        p.answered = 0;
        p.listen();
        CHECK(p.answered == 2);
        CHECK(p.session.save->players[0].treasury_bc + 40 == money);
        CHECK(std::ranges::any_of(p.session.journal, [](const std::string& line) {
            return line.find("campaign_answer 0 1 2") != std::string::npos;
        }));
        // What was said cannot be taken back.
        p.session.undo.observe(p.session);
        CHECK_FALSE(p.session.undo.take_back(p.session).has_value());
        for (int n = 0; n < 3; ++n) {
            p.turn();
            p.listen();
        }
        // The recording plays to this very game.
        p.session.replay.catch_up(p.session);
        auto player = app::ReplayPlayer::open(p.session);
        INFO((player ? std::string{} : player.error()));
        REQUIRE(player.has_value());
        while (!(*player)->at_end() && (*player)->problem().empty()) {
            REQUIRE((*player)->step());
        }
        CHECK((*player)->problem().empty());
        ends.push_back(*p.session.save);
        ends.back().header.description.clear();
        states.push_back(p.session.campaign->state);
        journals.push_back(p.session.journal);
    }
    CHECK(ends[0].players == ends[1].players);
    CHECK(ends[0].header.rng_seed == ends[1].header.rng_seed);
    CHECK(states[0] == states[1]);
    CHECK(journals[0] == journals[1]);
}

TEST_CASE("campaign talks: every answer once, a closed one says why and cannot be taken (needs MOO2_LBX_DIR)",
          "[app][campaign][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path saves = test::unique_root("campaign-talks-each") / "saves";
    Program p{dir, saves, Language::german};
    p.start();
    p.listen();
    p.turn();
    REQUIRE(app::save_to_slot(p.session, 1, "").empty());
    const fs::path file = app::game_save_path(p.session, saves, "SAVE1");
    for (const std::vector<int>& way : std::vector<std::vector<int>>{{0, 0}, {0, 1, 1}, {0, 2}, {1}, {2, 0}, {3}}) {
        Program one{dir, saves, Language::german};
        one.load(file);
        one.answers = way;
        one.listen();
        CHECK(one.answered == way.size());
        CHECK(one.session.campaign->state.scenes.empty());
        CHECK_FALSE(app::question_waits(one.session));
    }
    Program poor{dir, saves, Language::german};
    poor.load(file);
    auto game = std::make_shared<save::SaveFile>(*poor.session.save);
    constexpr std::size_t kTreasury = 0x32;
    std::fill_n(game->players[0].raw.begin() + kTreasury, 4, std::uint8_t{0});
    poor.session.save = game;
    poor.listen("choice-box");
    const auto* box = dynamic_cast<const ui::ChoiceBoxScreen*>(poor.stack.top());
    REQUIRE(box != nullptr);
    CHECK_FALSE(box->options().at(2).open);
    CHECK(box->options().at(2).reason.starts_with("Daf"));
    CHECK_FALSE(app::answer_campaign(poor.session, 1, 2).empty());
    CHECK(app::question_waits(poor.session));
    // Nobody is there to answer: the first that is open and ends the talk.
    app::answer_by_itself(poor.session);
    CHECK_FALSE(app::question_waits(poor.session));
    CHECK(poor.session.campaign->state.variables[1] == 1);
}

TEST_CASE("campaign talks: the date of the map is shown everywhere and counts nowhere (needs MOO2_LBX_DIR)",
          "[app][campaign][saves][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path saves = test::unique_root("campaign-talks-date") / "saves";
    Program p{dir, saves, Language::english};
    CHECK(app::date_shift(p.session) == 0);
    p.start();
    p.listen();
    CHECK(save::full_stardate(*p.session.save) == 35000);
    const std::string shown = app::stardate_text(p.session, 35000);
    CHECK((shown == "4120.0" || shown == "4120,0"));  // as the player's data write it
    p.show_map();
    const auto* map = dynamic_cast<const ui::GalaxyMapScreen*>(p.stack.top());
    REQUIRE(map != nullptr);
    CHECK(map->view().stardate_x10 == 35000);
    CHECK(map->view().date_shift == 6200);
    REQUIRE(app::save_to_slot(p.session, 1, "").empty());
    // The list of the saves knows it without the campaign.
    Program menu{dir, saves, Language::english};
    const app::SaveSlot slot = app::read_save_slot(app::game_save_path(menu.session, saves, "SAVE1"), 1);
    CHECK(slot.stardate_x10 == 35000);
    CHECK(slot.date_shift == 6200);
    // Behind the campaign every other game has the usual dates again.
    p.end_map();
    p.listen();
    REQUIRE(p.top() == "main-menu");
    CHECK(app::date_shift(p.session) == 0);
}

TEST_CASE("campaign talks: after the victory the player plays on and ends it with the key O (needs MOO2_LBX_DIR)",
          "[app][campaign][saves][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path saves = test::unique_root("campaign-talks-on") / "saves";
    Program p{dir, saves, Language::english};
    const auto won = [](Program& of) {
        auto game = std::make_shared<app::CampaignGame>(*of.session.campaign);
        game->state.result = "won";
        game->state.goals[0].state = sim::GoalState::reached;
        game->state.play_on = sim::PlayOn::offered;
        of.session.campaign = game;
        of.show_map();
    };
    p.start();
    p.listen();
    p.turn();
    p.listen();
    won(p);
    REQUIRE(app::save_to_slot(p.session, 1, "").empty());
    p.seen.clear();
    p.answers = {1};
    p.answered = 0;
    p.listen();
    CHECK(p.answered == 1);
    REQUIRE(p.session.campaign);
    CHECK_FALSE(app::campaign_map_ended(p.session));
    CHECK(p.session.campaign->state.play_on == sim::PlayOn::chosen);
    // A defeat of the game takes nothing away: the turn goes on as usual.
    p.turn();
    p.listen();
    CHECK_FALSE(app::campaign_map_ended(p.session));
    REQUIRE(app::save_to_slot(p.session, 2, "").empty());
    // The goals (key O) say so, and ask again.
    for (const int option : {1, 0}) {
        p.words.clear();
        p.answers = {option, 1};
        p.answered = 0;
        p.stack.request(app::open_campaign_goals(p.session, p.stack.top()));
        p.listen();
        CHECK(p.words.find("The map is won") != std::string::npos);
        CHECK(p.words.find("The map is lost when") == std::string::npos);
        CHECK((p.top() == "main-menu") == (option == 0));
    }
    CHECK(p.heard("farewell.two"));
    // Saved in front of the question, and while he plays on.
    Program asked{dir, saves, Language::german};
    asked.load(app::game_save_path(asked.session, saves, "SAVE1"));
    asked.answers = {0};
    asked.listen();
    CHECK(asked.top() == "main-menu");
    Program on{dir, saves, Language::german};
    on.load(app::game_save_path(on.session, saves, "SAVE2"));
    on.listen();
    CHECK(on.session.campaign->state.play_on == sim::PlayOn::chosen);
    CHECK_FALSE(app::campaign_map_ended(on.session));
}

TEST_CASE(
    "campaign talks: a put off question and the winning turn's windows are not lost at the end of the map "
    "(needs MOO2_LBX_DIR)",
    "[app][campaign][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path saves = test::unique_root("campaign-talks-end") / "saves";
    const auto change = [](Program& of, const auto& what) {
        auto game = std::make_shared<app::CampaignGame>(*of.session.campaign);
        what(*game);
        of.session.campaign = game;
    };
    // Who plays on still gets the invader notice and the summary of the turn that brought the victory.
    Program p{dir, saves, Language::english};
    p.start();
    p.listen();
    p.turn();
    p.listen();
    change(p, [](app::CampaignGame& g) {
        g.state.result = "won";
        g.state.goals[0].state = sim::GoalState::reached;
        g.state.play_on = sim::PlayOn::offered;
    });
    p.session.pending_summary = true;
    p.session.pending_invaders = sim::InvaderNotice{};
    p.show_map();
    p.listen("choice-box");
    REQUIRE(p.top() == "choice-box");
    CHECK(p.session.pending_summary);
    CHECK(p.session.pending_invaders.has_value());
}

TEST_CASE(
    "campaign talks: a question that was put off comes before the map is left by the key O "
    "(needs MOO2_LBX_DIR)",
    "[app][campaign][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    Program q{dir, test::unique_root("campaign-talks-on-asked") / "saves", Language::english};
    q.start();
    q.listen();
    q.turn();
    q.listen();
    auto game = std::make_shared<app::CampaignGame>(*q.session.campaign);
    game->state.play_on = sim::PlayOn::chosen;
    game->state.scenes = {{.scene = 1}};
    game->answer_later = true;
    q.session.campaign = game;
    CHECK_FALSE(app::scene_waits(q.session));
    auto map = app::build_galaxy_map(q.session, "test");  // without the windows of the turn
    REQUIRE(map.has_value());
    q.stack.reset(std::move(*map));
    q.stack.request(app::open_campaign_goals(q.session, q.stack.top()));
    q.listen("choice-box");  // the victory
    REQUIRE(q.top() == "choice-box");
    q.answers = {0};  // go on with the story
    q.answered = 0;
    q.words.clear();
    q.input(ui::Key::enter);
    q.listen("choice-box");
    REQUIRE(q.top() == "choice-box");
    CHECK(app::question_waits(q.session));
    CHECK(q.heard("guest.one"));
    CHECK_FALSE(q.heard("farewell.one"));  // the next station asks something, too
}

TEST_CASE("campaign talks: with no goal left open the victory does not offer to play on (needs MOO2_LBX_DIR)",
          "[app][campaign][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    Program p{dir, test::unique_root("campaign-talks-none") / "saves", Language::english};
    p.start();
    p.listen();
    p.turn();
    p.listen();
    // As after an answer that ended the last optional goal in the winning turn.
    auto game = std::make_shared<app::CampaignGame>(*p.session.campaign);
    game->state.result = "won";
    for (sim::GoalProgress& goal : game->state.goals) {
        goal.state = sim::GoalState::reached;
    }
    game->state.play_on = sim::PlayOn::offered;
    p.session.campaign = game;
    p.show_map();
    p.words.clear();
    p.listen();
    CHECK(p.words.find("The map is won, nothing") == std::string::npos);
    // While he plays on, the key O still offers to go on; the sentence about what is left stays away.
    auto on = std::make_shared<app::CampaignGame>(*game);
    on->state.result.clear();
    on->state.play_on = sim::PlayOn::chosen;
    p.session.campaign = on;
    auto map = app::build_galaxy_map(p.session, "test");
    REQUIRE(map.has_value());
    p.stack.reset(std::move(*map));
    p.words.clear();
    p.stack.request(app::open_campaign_goals(p.session, p.stack.top()));
    p.listen("choice-box");
    REQUIRE(p.top() == "choice-box");
    p.read_top();
    CHECK(p.words.find("The map is won, nothing") != std::string::npos);
    CHECK(p.words.find("This can still be reached") == std::string::npos);
}

TEST_CASE("campaign talks: Classic knows none of it", "[app][campaign][classic]") {
    const app::Options options;
    app::Session session;
    session.program_mode = session.game_mode = save::SidecarMode::classic;
    CHECK_FALSE(app::start_campaign(options, session, sample(), campaign::Level::normal));
    CHECK_FALSE(session.campaign);
    CHECK(app::date_shift(session) == 0);
    CHECK(app::session_view_options(session).date_shift == 0);
    CHECK_FALSE(app::scene_waits(session));
    CHECK_FALSE(app::question_waits(session));
    app::note_campaign_talk(session, 1);
    app::answer_by_itself(session);
    CHECK_FALSE(app::answer_campaign(session, 0, 0).empty());
    CHECK(app::open_campaign_goals(session).kind == ui::Transition::Kind::stay);
}

TEST_CASE("campaign rooms: a long title stays in every box of a story (#2363, needs MOO2_LBX_DIR)",
          "[app][campaign][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    Program p{dir, test::unique_root("campaign-rooms-title") / "saves", Language::english};
    const auto fonts = p.session.assets->fonts();
    REQUIRE(fonts.has_value());
    const std::string title(60, 'W');
    const std::string cut = ui::fitting_box_title(**fonts, title);
    REQUIRE(cut != title);
    const auto show = [&](campaign::Room room) {
        app::StoryItem item{.title = title, .room = room};
        item.lines = {{.text = "words"}};
        p.stack.request(app::show_story(p.session, {std::move(item)}, {}));
    };
    show({});
    const auto* plain = dynamic_cast<const ui::TitledBoxScreen*>(p.stack.top());
    REQUIRE(plain != nullptr);
    CHECK(plain->title() == cut);
    show({.kind = campaign::RoomKind::leader, .leader = 12});
    const auto* leader = dynamic_cast<const ui::PortraitBoxScreen*>(p.stack.top());
    REQUIRE(leader != nullptr);
    CHECK(leader->title() == cut);

    // The choice between two maps.
    auto files = campaign::read_folder(fs::path(OPENMOO2_SOURCE_DIR) / "docs/design/campaign-format/three-endings");
    REQUIRE(files.has_value());
    std::string& words = std::ranges::find(files->files, "text/en.json", [](const auto& f) { return f.first; })->second;
    constexpr std::string_view kKey = "\"crossing.title\": \"";
    const std::size_t at = words.find(kKey);
    REQUIRE(at != std::string::npos);
    const std::size_t from = at + kKey.size();
    words.replace(from, words.find('"', from) - from, title);
    const auto package = campaign::open_package(std::move(*files));
    INFO((package ? std::string{} : campaign::sentences_of(package.error())));
    REQUIRE(package.has_value());
    campaign::Run run = campaign::start_run(**package, campaign::Level::normal, 5);
    run.station = "crossing";
    p.stack.request(app::show_campaign_fork(p.session, **package, run, {}, {}));
    const auto* choice = dynamic_cast<const ui::ChoiceBoxScreen*>(p.stack.top());
    REQUIRE(choice != nullptr);
    CHECK(choice->words().title == cut);
}

TEST_CASE("campaign rooms: without its room no line before a wordless question is lost (#2366, needs MOO2_LBX_DIR)",
          "[app][campaign][damage][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path root = test::unique_root("campaign-rooms-wordless", fs::path(OPENMOO2_SOURCE_DIR) / "local" / "tmp");
    const fs::path data = data_without(dir, root, {"EVENTS.LBX"}, false);
    for (const bool wordless : {true, false}) {
        CAPTURE(wordless);
        Program p{content::to_utf8(data), root / "saves", Language::english};
        auto ask = std::make_shared<app::StoryQuestion>();
        ask->text = wordless ? "" : "the last line";
        ask->options = {{.text = "yes"}};
        ask->choose = [](std::size_t) { return ui::Transition::pop(); };
        app::StoryItem item{.title = "title", .room = {.kind = campaign::RoomKind::news}, .ask = ask};
        item.lines = {{.text = "the first line"}, {.text = "the last line"}};
        p.stack.request(app::show_story(p.session, {item}, {}));
        p.listen("choice-box");
        REQUIRE(p.top() == "choice-box");
        CHECK(p.words.find("the first line") != std::string::npos);
        CHECK((p.words.find("the last line") != std::string::npos) == wordless);  // else it stands with the question
    }
    std::error_code ec;
    fs::remove_all(root, ec);
}
