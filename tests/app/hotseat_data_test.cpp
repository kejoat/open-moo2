// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated comparison of the screens of a game of several humans at one computer with DOSBox captures of the original
// (docs/re/hotseat.md "Verification"; needs the player's own data, owner's PC only). Runs when MOO2_LBX_DIR names the
// data folder and OPENMOO2_HOTSEAT_CASES a local text file:
//
//   seed <n>                                  the galaxy seed of the games started from here on
//   case <capture.png> menu[:<save folder>]|<save.GAM> [step]...
//
// `menu` starts at the main menu (the lists show the saves of the folder), a save where the program is after loading
// it. Steps: `click:x,y`, `down:x,y` (the button stays down), `move:x,y`, `k:X` a key (a character, or esc enter back
// del left right), `text:ABC` types over the name of the ruler, `tick:N`, `region:x,y,w,h`, `ignore:x,y,w,h` (the
// capture's pointer), `phase:N` (the hologram of an audience runs on a clock of the original that a capture cannot be
// started with: up to N more ticks are tried at the end, every third one, because a picture of the hologram stays for
// six at least, and the case holds when the picture equals the capture at one of them), `skip:N` the game's generator
// makes N steps (what the original drew before by itself; the wording of an answer depends on it). `save:<file.GAM>` at
// the end compares the game with a save the original wrote at that moment, every byte but those of save_differences.hpp
// and of `free:0xFROM[-0xTO]`; the capture may then be `-` (no picture).
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "../test_tmp.hpp"
#include "new_game_walk.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/game_menu.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/save/seats.hpp"
#include "openmoo2/sim/rng.hpp"
#include "openmoo2/ui/audience_screen.hpp"
#include "openmoo2/ui/hotseat_screens.hpp"
#include "openmoo2/ui/human_answer_screen.hpp"
#include "openmoo2/ui/leaders_screen.hpp"
#include "openmoo2/ui/load_screen.hpp"
#include "openmoo2/ui/new_game_screens.hpp"
#include "openmoo2/ui/planets_list_screen.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "save_differences.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

// Parses numbers and rectangles of the case file.
std::vector<int> numbers(const std::string& text) {
    std::stringstream in(text);
    std::vector<int> out;
    for (std::string part; std::getline(in, part, ',');) {
        out.push_back(std::stoi(part));
    }
    return out;
}
render::Rect rect(const std::string& text) {
    const auto v = numbers(text);
    REQUIRE(v.size() == 4);
    return {v[0], v[1], v[2], v[3]};
}

// Input events for the screen under test.
ui::InputEvent key(const std::string& name) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::key_down;
    const std::pair<std::string_view, ui::Key> names[] = {{"esc", ui::Key::escape},     {"enter", ui::Key::enter},
                                                          {"back", ui::Key::backspace}, {"del", ui::Key::del},
                                                          {"left", ui::Key::left},      {"right", ui::Key::right}};
    for (const auto& [n, k] : names) {
        if (n == name) {
            e.key = k;
            return e;
        }
    }
    REQUIRE(name.size() == 1);
    e.key = ui::Key::character;
    e.shift = name[0] >= 'A' && name[0] <= 'Z';
    e.character = e.shift ? static_cast<char>(name[0] - 'A' + 'a') : name[0];
    return e;
}

constexpr int kScreenTicks = 60;  // longer than every fade

// Plays one scripted step of a case into the screen stack.
void run_step(ui::ScreenStack& stack, const std::string& step) {
    const std::string value = step.substr(step.find(':') + 1);
    const auto ticks = [&stack](int n) {
        for (; n > 0; --n) {
            stack.tick();
        }
    };
    if (step.starts_with("k:")) {
        stack.handle(key(value));
        ticks(kScreenTicks);
    } else if (step.starts_with("text:")) {
        for (int n = 0; n < 20; ++n) {
            stack.handle(key("back"));
        }
        for (const char c : value) {
            stack.handle(key(std::string{c}));
        }
    } else if (step.starts_with("tick:")) {
        ticks(std::stoi(value));
    } else {
        const auto at = numbers(value);
        REQUIRE(at.size() == 2);
        ui::InputEvent e;
        e.pos = {at[0], at[1]};
        e.type = ui::InputEvent::Type::mouse_move;
        stack.handle(e);
        if (step.starts_with("move:")) {
            return;
        }
        e.button = ui::MouseButton::left;
        e.type = ui::InputEvent::Type::mouse_down;
        stack.handle(e);
        if (step.starts_with("click:")) {
            e.type = ui::InputEvent::Type::mouse_up;
            stack.handle(e);
            ticks(kScreenTicks);
        }
    }
}

}  // namespace

TEST_CASE("hotseat: the screens equal DOSBox captures of the original (needs MOO2_LBX_DIR)", "[app][hotseat][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string cases_file = content::environment_variable("OPENMOO2_HOTSEAT_CASES");
    if (dir.empty() || cases_file.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_HOTSEAT_CASES is not set");
    }
    const std::string dump = content::environment_variable("OPENMOO2_HOTSEAT_DUMP");  // folder for the own pictures
    std::ifstream cases(content::from_utf8(cases_file));
    REQUIRE(cases);
    auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    const auto shared_rules = std::make_shared<content::GameRules>(std::move(*rules));
    std::uint32_t seed = 1;
    int checked = 0;
    for (std::string line; std::getline(cases, line);) {
        std::stringstream words(line);
        std::string word;
        words >> word;
        if (word.empty() || word[0] == '#') {
            continue;
        }
        if (word == "seed") {
            words >> seed;
            continue;
        }
        REQUIRE(word == "case");
        std::string capture, start;
        words >> capture >> start;
        INFO(line);
        app::Options options;
        options.data_dir = dir;
        options.seed = seed;
        app::Session session;
        session.rules = shared_rules;
        session.game_mode = save::SidecarMode::classic;
        session.program_mode = save::SidecarMode::classic;
        session.last_rules_classic = std::vector<std::string>{};
        const bool menu = start.starts_with("menu");
        if (!menu) {
            options.load = start;
        } else if (start.size() > 5) {
            session.save_dir = content::from_utf8(start.substr(5));  // only read: no case saves a game
        }
        auto first_screen = menu ? app::open_main_menu(options, session) : app::open_galaxy_map(options, session);
        INFO((first_screen ? std::string{} : first_screen.error()));
        REQUIRE(first_screen.has_value());
        ui::ScreenStack stack;
        stack.set_original_keys([&session] { return session.program_is_classic(); });  // as the program does
        stack.push(std::move(*first_screen));
        render::Rect region{0, 0, 640, 480};
        std::vector<render::Rect> ignore;
        int phase = 0;
        std::vector<save_test::Range> free_bytes;
        std::string saved;
        while (words >> word) {
            if (word.starts_with("phase:")) {
                phase = std::stoi(word.substr(6));
            } else if (word.starts_with("save:")) {
                saved = word.substr(5);
            } else if (word.starts_with("free:")) {
                free_bytes.push_back(save_test::free_range(word.substr(5)));
            } else if (word.starts_with("skip:")) {
                auto next = std::make_shared<save::SaveFile>(*session.save);
                sim::Rng rng(next->header.rng_seed);
                for (int k = std::stoi(word.substr(5)); k > 0; --k) {
                    (void)rng.next_raw();
                }
                next->header.rng_seed = rng.seed();
                session.save = std::move(next);
            } else if (word.starts_with("region:")) {
                region = rect(word.substr(7));
            } else if (word.starts_with("ignore:")) {
                ignore.push_back(rect(word.substr(7)));
            } else {
                run_step(stack, word);
            }
        }
        if (!saved.empty()) {
            const auto want = save::read_save_file(content::from_utf8(saved));
            REQUIRE(want.has_value());
            REQUIRE(session.save);  // the steps have opened a game
            const auto ours = save::serialize_save(*session.save);
            const auto theirs = save::serialize_save(*want);
            REQUIRE(ours.has_value());
            REQUIRE(theirs.has_value());
            CHECK(save_test::differences(*ours, *theirs, free_bytes) == "");
            ++checked;
        }
        if (capture == "-") {
            REQUIRE_FALSE(saved.empty());
            continue;
        }
        ui::Surface surface;
        std::ifstream cap(content::from_utf8(capture), std::ios::binary);
        const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(cap), {}};
        auto png = formats::decode_png(bytes);
        REQUIRE(png);
        REQUIRE(png->width == 640);
        REQUIRE(png->height == 480);
        int differ = 0;
        render::Point first{640, 480};
        render::Point last{-1, -1};
        std::vector<std::uint8_t> own, best_own;
        int best = -1;
        int best_phase = 0;
        constexpr int kPhaseStep = 3;
        for (int at_phase = 0; at_phase <= phase; at_phase += kPhaseStep) {
            for (int k = 0; at_phase > 0 && k < kPhaseStep; ++k) {
                stack.tick();
            }
            stack.draw(surface);
            differ = 0;
            first = {640, 480};
            last = {-1, -1};
            own.clear();
            const formats::Palette pal = surface.rgb_palette();
            for (std::int32_t y = 0; y < 480; ++y) {
                for (std::int32_t x = 0; x < 640; ++x) {
                    const formats::Rgb c = pal.colors[surface.pixels().at({x, y})];
                    own.insert(own.end(), {c.r, c.g, c.b});
                    const bool skip =
                        !region.contains({x, y}) ||
                        std::ranges::any_of(ignore, [&](const render::Rect& r) { return r.contains({x, y}); });
                    const std::size_t at = (static_cast<std::size_t>(y) * 640 + static_cast<std::size_t>(x)) * 3;
                    if (!skip && (png->rgb[at] != c.r || png->rgb[at + 1] != c.g || png->rgb[at + 2] != c.b)) {
                        first = {std::min(first.x, x), std::min(first.y, y)};
                        last = {std::max(last.x, x), std::max(last.y, y)};
                        ++differ;
                    }
                }
            }
            if (best < 0 || differ < best) {
                best = differ;
                best_phase = at_phase;
                best_own = own;
            }
            if (differ == 0) {
                break;
            }
        }
        if (!dump.empty()) {
            const std::vector<std::uint8_t> out = formats::encode_png_rgb(640, 480, best_own);
            std::ofstream(content::from_utf8(dump) / fs::path(content::from_utf8(capture)).filename(), std::ios::binary)
                // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
                .write(reinterpret_cast<const char*>(out.data()), static_cast<std::streamsize>(out.size()));
            if (phase > 0) {  // for the case line: `tick:` with this number makes the search short
                std::ofstream(content::from_utf8(dump) / "phases.txt", std::ios::app)
                    << fs::path(content::from_utf8(capture)).stem().string() << ' ' << best_phase << ' ' << best
                    << '\n';
            }
        }
        INFO("screen " << stack.top()->name() << ": " << differ << " differ in " << first.x << "," << first.y << " .. "
                       << last.x << "," << last.y << " (best " << best << " at phase " << best_phase << ")");
        CHECK(differ == 0);
        ++checked;
    }
    CHECK(checked > 0);
}

// OPENMOO2_HOTSEAT_TALK_SAVE: two humans who may talk, the first with a system to give away. The same clicks with and
// without the repair: only the picture of the question about the system differs.
TEST_CASE("hotseat: the one who offers a system asks whether the other takes it (#1384, needs MOO2_LBX_DIR)",
          "[app][hotseat][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string talk = content::environment_variable("OPENMOO2_HOTSEAT_TALK_SAVE");
    if (dir.empty() || talk.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_HOTSEAT_TALK_SAVE is not set");
    }
    const std::string dump = content::environment_variable("OPENMOO2_HOTSEAT_DUMP");
    auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    const auto shared_rules = std::make_shared<content::GameRules>(std::move(*rules));
    std::vector<std::uint32_t> generators;
    std::vector<std::vector<std::uint8_t>> games;
    std::string speakers_header;
    for (const bool repaired : {false, true}) {
        CAPTURE(repaired);
        app::Options options;
        options.data_dir = dir;
        options.load = talk;
        app::Session session;
        session.rules = shared_rules;
        session.game_mode = save::SidecarMode::classic;
        session.program_mode = save::SidecarMode::classic;
        auto first = app::open_galaxy_map(options, session);
        INFO((first ? std::string{} : first.error()));
        REQUIRE(first.has_value());
        if (!session.sidecar) {
            session.sidecar.emplace();
        }
        session.sidecar->options.clear();
        if (repaired) {
            session.sidecar->options = {"fix.ui.system_question_side"};
        }
        ui::ScreenStack stack;
        stack.push(std::move(*first));
        // The first human sits down, RACES, AUDIENCE, the other human; a treaty, the first one, "a better offer", a
        // system, a star.
        for (const char* step : {"click:250,222", "click:421,447", "click:378,432", "click:60,90", "tick:400",
                                 "click:80,145", "click:70,145", "click:60,187", "click:60,145", "click:167,255"}) {
            run_step(stack, step);
        }
        const auto* scene = dynamic_cast<const ui::AudienceScreen*>(stack.top());
        REQUIRE(scene != nullptr);
        REQUIRE(scene->state().level == ui::AudienceLevel::system_ask);
        REQUIRE(scene->state().system);
        CHECK((&scene->art_shown() != &scene->art()) == repaired);
        CHECK((scene->art_shown().header != scene->art().header) == repaired);
        if (repaired) {
            // The scene the other human had for the proposal itself: the first one's ambassador and name.
            CHECK(scene->art_shown().header.find(session.save->players[0].leader) != std::string::npos);
            CHECK(scene->art().header.find(session.save->players[1].leader) != std::string::npos);
            CHECK_FALSE(
                std::ranges::equal(scene->art_shown().loop.front().pixels(), scene->art().loop.front().pixels()));
        }
        if (!dump.empty()) {
            run_step(stack, "tick:150");
            ui::Surface surface;
            stack.draw(surface);
            const formats::Palette pal = surface.rgb_palette();
            std::vector<std::uint8_t> own;
            for (std::int32_t at = 0; at < 640 * 480; ++at) {
                const formats::Rgb c = pal.colors[surface.pixels().at({at % 640, at / 640})];
                own.insert(own.end(), {c.r, c.g, c.b});
            }
            const std::vector<std::uint8_t> out = formats::encode_png_rgb(640, 480, own);
            std::ofstream(content::from_utf8(dump) / (repaired ? "system-repaired.png" : "system-original.png"),
                          std::ios::binary)
                // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
                .write(reinterpret_cast<const char*>(out.data()), static_cast<std::streamsize>(out.size()));
        }
        run_step(stack, "click:40,129");  // yes
        CHECK(&scene->art_shown() == &scene->art());
        generators.push_back(session.save->header.rng_seed);
        const auto bytes = save::serialize_save(*session.save);
        REQUIRE(bytes.has_value());
        games.push_back(*bytes);
    }
    CHECK(generators[0] == generators[1]);
    CHECK(games[0] == games[1]);
}

// Seen in the original (2026-12-28) with the same save: a tribute demanded, and a treaty proposed by somebody who has
// neither money nor a technology for the other one, with and without a system he could hand over.
TEST_CASE("hotseat: a better offer is asked for only where there can be one (#2061, needs MOO2_LBX_DIR)",
          "[app][hotseat][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string talk = content::environment_variable("OPENMOO2_HOTSEAT_TALK_SAVE");
    if (dir.empty() || talk.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_HOTSEAT_TALK_SAVE is not set");
    }
    auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    const auto shared_rules = std::make_shared<content::GameRules>(std::move(*rules));
    // The same game with a first human who owns nothing the other one could want, or only a system.
    const fs::path folder = test::unique_root("poor-proposer", fs::path(OPENMOO2_SOURCE_DIR) / "local" / "tmp");
    fs::create_directories(folder);
    const fs::path poor = folder / "SAVE1.GAM", landed = folder / "SAVE2.GAM";
    {
        auto game = save::read_save_file(content::from_utf8(talk));
        REQUIRE(game.has_value());
        constexpr std::size_t kTechs = 0x117, kTechCount = 0xD4, kPromised = 0x67;
        game->players[0].treasury_bc = 0;
        for (std::size_t k = 0; k < kTechCount; ++k) {
            game->players[0].raw[kTechs + k] = game->players[1].raw[kTechs + k];
        }
        REQUIRE(save::write_original_save_file(landed, *game).has_value());
        for (auto& star : game->stars) {
            star.raw[kPromised] = 1;  // his byte of the star: it is promised to somebody already
        }
        REQUIRE(save::write_original_save_file(poor, *game).has_value());
    }
    enum class Case : std::uint8_t { proposal, only_a_system, poor_proposal, demand };
    std::vector<std::string> headings;
    for (const Case what : {Case::proposal, Case::only_a_system, Case::poor_proposal, Case::demand}) {
        CAPTURE(static_cast<int>(what));
        app::Options options;
        options.data_dir = dir;
        options.load = what == Case::poor_proposal   ? content::to_utf8(poor)
                       : what == Case::only_a_system ? content::to_utf8(landed)
                                                     : talk;
        app::Session session;
        session.rules = shared_rules;
        session.game_mode = save::SidecarMode::classic;
        session.program_mode = save::SidecarMode::classic;
        auto first = app::open_galaxy_map(options, session);
        INFO((first ? std::string{} : first.error()));
        REQUIRE(first.has_value());
        ui::ScreenStack stack;
        stack.push(std::move(*first));
        run_step(stack, "click:250,222");  // the first human sits down
        for (const char* step : {"click:421,447", "click:378,432", "click:60,90", "tick:400"}) {
            run_step(stack, step);
        }
        if (what == Case::demand) {
            run_step(stack, "click:40,187");
            run_step(stack, "click:60,208");
        } else {
            run_step(stack, "click:80,145");
            run_step(stack, "click:70,145");
        }
        const auto* asked = dynamic_cast<const ui::HumanAnswerScreen*>(stack.top());
        REQUIRE(asked != nullptr);
        const bool more = what == Case::proposal || what == Case::only_a_system;
        CHECK(asked->answers().entries.size() == (more ? 3 : 2));
        headings.push_back(asked->answers().heading);
    }
    CHECK(headings[0] == headings[1]);
    CHECK(headings[0] == headings[2]);
    CHECK(headings[3] != headings[0]);
    CHECK_FALSE(headings[3].empty());
}

// Seen in the original (2026-12-30) with the same save: the first human demands a system of the second one.
TEST_CASE("hotseat: who is asked for a system sees it on the map (#2068, needs MOO2_LBX_DIR)", "[app][hotseat][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string talk = content::environment_variable("OPENMOO2_HOTSEAT_TALK_SAVE");
    if (dir.empty() || talk.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_HOTSEAT_TALK_SAVE is not set");
    }
    auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    const auto shared_rules = std::make_shared<content::GameRules>(std::move(*rules));
    constexpr std::size_t kStar = 13, kPromised = 0x68;
    std::string system_heading;
    for (const auto mode : {save::SidecarMode::classic, save::SidecarMode::modern}) {
        for (const bool of_system : {true, false}) {
            CAPTURE(static_cast<int>(mode), of_system);
            app::Options options;
            options.data_dir = dir;
            options.load = talk;
            app::Session session;
            session.rules = shared_rules;
            session.game_mode = mode;
            session.program_mode = mode;
            auto first = app::open_galaxy_map(options, session);
            INFO((first ? std::string{} : first.error()));
            REQUIRE(first.has_value());
            ui::ScreenStack stack;
            stack.push(std::move(*first));
            for (const char* step :
                 {"click:250,222", "click:421,447", "click:378,432", "click:60,90", "tick:400", "click:60,187"}) {
                run_step(stack, step);
            }
            run_step(stack, of_system ? "click:60,292" : "click:60,208");
            std::size_t of_asker = 0;
            if (of_system) {
                const auto* map = dynamic_cast<const ui::AudienceScreen*>(stack.top());
                REQUIRE(map != nullptr);
                REQUIRE(map->state().map_pick);
                of_asker = session.save->star_count;
                run_step(stack, "click:78,242");
            }
            const auto* asked = dynamic_cast<const ui::HumanAnswerScreen*>(stack.top());
            REQUIRE(asked != nullptr);
            REQUIRE(asked->answers().entries.size() == 2);
            REQUIRE(asked->system().has_value() == of_system);
            if (of_system) {
                CHECK(asked->system()->name.find(session.save->stars[kStar].name) != std::string::npos);
                CHECK(asked->system()->colonists.find('5') != std::string::npos);
                CHECK(asked->system()->planets.size() == 1);
                CHECK(asked->view().star_dots.size() == of_asker);
                CHECK(asked->lit_line() == 0);
                system_heading = asked->answers().heading;
                CHECK_FALSE(system_heading.empty());
                CHECK(system_heading == asked->system()->heading);
                run_step(stack, "click:40,129");  // yes: the star is promised to the one who asked
                CHECK(session.save->stars[kStar].raw[kPromised] == 0);
            } else {
                CHECK(asked->answers().heading != system_heading);  // the other demands have one of their own
            }
        }
    }
}

TEST_CASE("hotseat: the Remake calls a human to his battle and hides the game of the others (needs MOO2_LBX_DIR)",
          "[app][hotseat][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string save = content::environment_variable("OPENMOO2_HOTSEAT_BATTLE_SAVE");
    if (dir.empty() || save.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_HOTSEAT_BATTLE_SAVE is not set");
    }
    auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    app::Options options;
    options.data_dir = dir;
    options.load = save;  // the fleets of the humans 0 and 1 stand at one star, human 1 will be asked
    app::Session session;
    session.rules = std::make_shared<content::GameRules>(std::move(*rules));
    session.game_mode = save::SidecarMode::modern;
    session.program_mode = save::SidecarMode::modern;
    auto screen = app::open_galaxy_map(options, session);
    INFO((screen ? std::string{} : screen.error()));
    REQUIRE(screen.has_value());
    ui::ScreenStack stack;
    stack.push(std::move(*screen));
    const auto shown = [&stack] { return std::string{stack.top()->name()}; };
    const auto rows = [&stack] {
        const auto* next = dynamic_cast<const ui::NextPlayerScreen*>(stack.top());
        REQUIRE(next != nullptr);
        return next->rows();
    };
    REQUIRE(shown() == "next-player");
    for (const ui::SeatRow& row : rows()) {
        CHECK(row.text.find_first_of("0123456789") == std::string::npos);  // no score of another empire
    }
    // Human 1 looks at his map somewhere else and ends his turn.
    run_step(stack, "click:250,258");
    REQUIRE(shown() == "galaxy-map");
    CHECK(session.viewer == 1);
    session.map_camera.scale = 10;
    session.fleet_filters.combat = false;
    session.last_destination = 3;
    run_step(stack, "click:576,455");
    REQUIRE(shown() == "next-player");
    CHECK(session.map_camera.scale == 0);  // nothing of him stays while nobody has sat down
    CHECK(session.fleet_filters.combat);
    CHECK_FALSE(session.last_destination.has_value());
    CHECK(rows()[1].done);
    run_step(stack, "click:250,258");  // he cannot come back
    REQUIRE(shown() == "next-player");
    run_step(stack, "click:250,222");
    REQUIRE(shown() == "galaxy-map");
    CHECK(session.viewer == 0);
    CHECK(session.map_camera.scale == 0);
    // Human 0 ends the turn; the battle asks human 1, who is not at the computer.
    run_step(stack, "click:576,455");
    REQUIRE(shown() == "hand-over");
    run_step(stack, "click:320,300");
    REQUIRE(shown() == "battle-target");
    run_step(stack, "click:174,352");
    REQUIRE(shown() == "battle-attacked");
    run_step(stack, "click:320,300");
    REQUIRE(shown() == "combat-report");
    run_step(stack, "click:320,300");
    REQUIRE(shown() == "next-player");
    CHECK_FALSE(rows()[0].done);
    // Human 1 finds his own map again.
    run_step(stack, "click:250,258");
    CHECK(session.viewer == 1);
    CHECK(session.map_camera.scale == 10);
    CHECK_FALSE(session.fleet_filters.combat);
    CHECK(session.last_destination == 3);
}

// The battle asks for a target, but the pictures of the dialog are not there: nobody decides for the player (#541).
TEST_CASE("hotseat: LOAD of the set-up opens games for several only, in both modes (#586, needs MOO2_LBX_DIR)",
          "[app][hotseat][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string save = content::environment_variable("OPENMOO2_HOTSEAT_BATTLE_SAVE");
    if (dir.empty() || save.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_HOTSEAT_BATTLE_SAVE is not set");
    }
    // Slot 1: a game of two; slot 2: the same as a game for one; slot 3 is empty; slots 4 and 5: played over a network
    // and over a line (#605).
    const fs::path folder = test::unique_root("set-up-load", fs::path(OPENMOO2_SOURCE_DIR) / "local" / "tmp");
    fs::create_directories(folder);
    auto game = save::read_save_file(content::from_utf8(save));
    REQUIRE(game.has_value());
    REQUIRE(save::write_original_save_file(folder / "SAVE1.GAM", *game).has_value());
    save::set_game_mode(*game, save::GameMode::single);
    REQUIRE(save::write_original_save_file(folder / "SAVE2.GAM", *game).has_value());
    save::set_game_mode(*game, save::GameMode::network);
    REQUIRE(save::write_original_save_file(folder / "SAVE4.GAM", *game).has_value());
    save::set_game_mode(*game, save::GameMode::modem);
    REQUIRE(save::write_original_save_file(folder / "SAVE5.GAM", *game).has_value());
    for (const int slot : {1, 2, 4, 5}) {  // the Remake's page has the save written last first
        fs::last_write_time(folder / std::format("SAVE{}.GAM", slot),
                            fs::file_time_type::clock::now() - std::chrono::hours(slot));
    }
    auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    const auto shared_rules = std::make_shared<content::GameRules>(std::move(*rules));
    for (const auto mode : {save::SidecarMode::classic, save::SidecarMode::modern}) {
        const bool classic = mode == save::SidecarMode::classic;
        INFO((classic ? "Classic" : "Remake"));
        app::Options options;
        options.headless = true;  // the page LOAD waits until every save is read
        options.data_dir = dir;
        app::Session session;
        session.rules = shared_rules;
        session.game_mode = mode;
        session.program_mode = mode;
        session.save_dir = folder;
        const auto list = [&] {
            auto menu = app::open_main_menu(options, session);  // opens the data
            REQUIRE(menu.has_value());
            auto setup = app::open_multiplayer_setup(options, session);
            REQUIRE(setup.has_value());
            auto stack = std::make_unique<ui::ScreenStack>();
            stack->push(std::move(*menu));
            stack->push(std::move(*setup));
            run_step(*stack, "click:425,208");
            CHECK(stack->top()->name() == (classic ? "multiplayer-load" : "load-list"));
            return stack;
        };
        // The Remake's page has no line for the empty slot 3.
        const auto row = [](int slot) {
            const auto line = static_cast<std::size_t>(slot > 3 ? slot - 2 : slot - 1);
            return ui::load_row_rect(ui::LoadPage::saves, line).y + 14;
        };
        // Chooses a slot and says which screen is on top then.
        const auto after = [&](int slot) {
            const auto stack = list();
            run_step(*stack, std::format("click:250,{}", classic ? 122 + 27 * (slot - 1) : row(slot)));
            return std::string{stack->top()->name()};
        };
        CHECK(after(1) == (classic ? "next-player" : "rules"));  // the Remake asks for the rules of such a game first
        const auto line = [&session] { return session.save->players[0].raw[save::kSeatLineOffset]; };
        CHECK(line() == (classic ? 0xFF : game->players[0].raw[save::kSeatLineOffset]));  // the original's list only
        CHECK(after(2) == (classic ? "warning-box" : "notice-box"));
        CHECK((!classic || after(3) == "warning-box"));
        for (const int slot : {4, 5}) {
            CHECK(after(slot) == (classic ? "next-player" : "rules"));
            CHECK(save::game_mode(*session.save) == save::GameMode::hotseat);
            CHECK(line() == 0xFF);
        }
        // The main menu's own list refuses them in both modes.
        auto menu = app::open_main_menu(options, session);
        auto own_list = app::open_load_list(options, session);
        REQUIRE(menu.has_value());
        REQUIRE(own_list.has_value());
        ui::ScreenStack main_menu;
        main_menu.push(std::move(*menu));
        main_menu.push(std::move(*own_list));
        run_step(main_menu, std::format("click:250,{}", classic ? 85 + 31 * 3 : row(4)));
        CHECK(main_menu.top()->name() == (classic ? "warning-box" : "notice-box"));
        if (classic) {
            // The bug-fix menu's two entries change what the list and its notice show, and nothing else (#604).
            const auto picture = [&](bool refused) {
                const auto stack = list();
                if (refused) {
                    run_step(*stack, std::format("click:250,{}", 122 + 27));
                }
                ui::Surface surface;
                stack->draw(surface);
                const formats::Palette pal = surface.rgb_palette();
                std::vector<std::uint8_t> rgb;
                for (std::int32_t y = 0; y < 480; ++y) {
                    for (std::int32_t x = 0; x < 640; ++x) {
                        const formats::Rgb c = pal.colors[surface.pixels().at({x, y})];
                        rgb.insert(rgb.end(), {c.r, c.g, c.b});
                    }
                }
                return rgb;
            };
            const auto original_list = picture(false);
            const auto original_notice = picture(true);
            session.last_rules_classic = {"fix.ui.load_list_month", "fix.ui.load_slot_number"};
            const auto fixed_list = picture(false);
            const auto fixed_notice = picture(true);
            CHECK(fixed_list != original_list);
            CHECK(fixed_notice != original_notice);
        }
    }
}

TEST_CASE("hotseat: only Classic opens the planets list and the leaders as they were left (needs MOO2_LBX_DIR)",
          "[app][hotseat][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string save = content::environment_variable("OPENMOO2_HOTSEAT_BATTLE_SAVE");
    if (dir.empty() || save.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_HOTSEAT_BATTLE_SAVE is not set");
    }
    for (const auto mode : {save::SidecarMode::classic, save::SidecarMode::modern}) {
        const bool classic = mode == save::SidecarMode::classic;
        INFO((classic ? "Classic" : "Remake"));
        auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
        REQUIRE(rules.has_value());
        app::Options options;
        options.data_dir = dir;
        options.load = save;
        app::Session session;
        session.rules = std::make_shared<content::GameRules>(std::move(*rules));
        session.game_mode = mode;
        session.program_mode = mode;
        auto screen = app::open_galaxy_map(options, session);
        REQUIRE(screen.has_value());
        ui::ScreenStack stack;
        stack.push(std::move(*screen));
        run_step(stack, "click:250,222");
        run_step(stack, "click:117,447");
        run_step(stack, "k:5");  // the restriction to planets in range goes off
        run_step(stack, "k:esc");
        run_step(stack, "click:350,447");
        // In this prepared save a hero who waits at a star names the first empire: only Classic lists him (#595).
        const auto* first = dynamic_cast<const ui::LeadersScreen*>(stack.top());
        REQUIRE(first != nullptr);
        const auto& listed = first->view().rows[1];
        CHECK(std::ranges::any_of(listed, [](const sim::LeaderRow& row) { return row.status == 5; }) == classic);
        run_step(stack, "k:s");  // the ship officers
        run_step(stack, "k:esc");
        run_step(stack, "click:576,455");
        run_step(stack, "click:250,258");  // the next human
        CHECK(session.viewer == 1);
        run_step(stack, "click:117,447");
        const auto* planets = dynamic_cast<const ui::PlanetsListScreen*>(stack.top());
        REQUIRE(planets != nullptr);
        CHECK(planets->state().filters.in_range != classic);
        run_step(stack, "k:esc");
        run_step(stack, "click:350,447");
        const auto* leaders = dynamic_cast<const ui::LeadersScreen*>(stack.top());
        REQUIRE(leaders != nullptr);
        CHECK(leaders->state().page == (classic ? 0U : 1U));
        // The last human ends the turn: in Classic his map fades out before anything of the turn shows.
        run_step(stack, "k:esc");
        REQUIRE(stack.fade_level() == ui::ScreenStack::kFadeSteps);
        ui::InputEvent e;
        e.pos = {576, 455};
        e.button = ui::MouseButton::left;
        for (const auto type :
             {ui::InputEvent::Type::mouse_move, ui::InputEvent::Type::mouse_down, ui::InputEvent::Type::mouse_up}) {
            e.type = type;
            stack.handle(e);
        }
        CHECK((stack.fade_level() < ui::ScreenStack::kFadeSteps) == classic);
    }
}

TEST_CASE("hotseat: the Remake gives a turn up whose question cannot be shown (needs MOO2_LBX_DIR)",
          "[app][hotseat][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string save = content::environment_variable("OPENMOO2_HOTSEAT_BATTLE_SAVE");
    if (dir.empty() || save.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_HOTSEAT_BATTLE_SAVE is not set");
    }
    constexpr std::string_view kDialog = "CONFIRM.LBX";
    const fs::path source = content::from_utf8(dir);
    const fs::path data = test::unique_root("safe-battle-data", fs::path(OPENMOO2_SOURCE_DIR) / "local" / "tmp");
    fs::create_directories(data);
    for (const auto& file : fs::directory_iterator(source)) {
        const std::string name = content::to_upper_ascii(content::to_utf8(file.path().filename()));
        constexpr std::uintmax_t kLargest = 8U << 20U;  // no videos and music
        if (file.is_regular_file() && name.ends_with(".LBX") && name != kDialog && file.file_size() <= kLargest) {
            fs::copy_file(file.path(), data / name);
        }
    }
    auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    app::Options options;
    options.data_dir = content::to_utf8(data);
    options.load = save;
    app::Session session;
    session.rules = std::make_shared<content::GameRules>(std::move(*rules));
    session.game_mode = save::SidecarMode::modern;
    session.program_mode = save::SidecarMode::modern;
    auto screen = app::open_galaxy_map(options, session);
    INFO((screen ? std::string{} : screen.error()));
    REQUIRE(screen.has_value());
    ui::ScreenStack stack;
    stack.push(std::move(*screen));
    const auto shown = [&stack] { return std::string{stack.top()->name()}; };
    const auto game = [&session] {
        auto bytes = save::serialize_save(*session.save);
        REQUIRE(bytes.has_value());
        return *bytes;
    };
    run_step(stack, "click:250,258");  // human 1 ends his turn, then human 0
    REQUIRE(shown() == "galaxy-map");
    run_step(stack, "click:576,455");
    run_step(stack, "click:250,222");
    REQUIRE(shown() == "galaxy-map");
    const save::Bytes before = game();
    run_step(stack, "click:576,455");
    REQUIRE(shown() == "hand-over");
    run_step(stack, "click:320,300");
    REQUIRE(shown() == "hand-over");  // human 1 sits there: the console calls human 0 back to his map
    run_step(stack, "click:320,300");
    CHECK(shown() == "galaxy-map");
    CHECK(session.viewer == 0);
    CHECK_FALSE(session.turn);
    CHECK(session.data_notice.find(kDialog) != std::string::npos);
    CHECK(save_test::differences(game(), before, {}) == "");
    // The file is back: the same button asks for the target now.
    session.data_notice.clear();
    fs::copy_file(source / kDialog, data / kDialog);
    run_step(stack, "click:576,455");
    REQUIRE(shown() == "hand-over");
    run_step(stack, "click:320,300");
    CHECK(shown() == "battle-target");
    CHECK(session.data_notice.empty());
}

// The original changes the picture at once, for several people as for one (seen 2026-12-30).
TEST_CASE("hotseat: Escape from the pictures of an own race does not fade (#2640, needs MOO2_LBX_DIR)",
          "[app][newgame][hotseat][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    for (const auto mode : {save::SidecarMode::classic, save::SidecarMode::modern}) {
        for (const bool several : {false, true}) {
            CAPTURE(mode == save::SidecarMode::classic, several);
            new_game_walk::Menu game(dir, mode);
            ui::ScreenStack& stack = game.stack;
            const auto top = [&] { return std::string{stack.top()->name()}; };
            const auto races = [&]() -> const ui::RaceSelectState& {
                const auto* screen = dynamic_cast<const ui::RaceSelectScreen*>(stack.top());
                INFO("on top: " << top());
                REQUIRE(screen != nullptr);
                return screen->state();
            };
            run_step(stack, several ? "k:m" : "k:n");
            if (several) {
                run_step(stack, "click:425,177");
            }
            run_step(stack, "click:480,403");
            run_step(stack, "k:enter");
            if (several) {  // the second human: the race of the first one is taken
                run_step(stack, "click:400,110");
                run_step(stack, "k:enter");
                REQUIRE(top() == "banner-select");
                run_step(stack, "click:140,180");
                REQUIRE(top() == "hotseat-setup");
                run_step(stack, "click:300,228");
            }
            const auto taken = races().taken;
            CHECK(std::ranges::count(taken, true) == (several ? 1 : 0));
            run_step(stack, "click:537,398");
            REQUIRE(races().picture_mode);
            // The lowest light of the picture while Escape does its work: 10 = no fade.
            const auto escape = [&] {
                stack.handle(key("esc"));
                int least = stack.fade_level();
                for (int n = 0; n < kScreenTicks; ++n) {
                    stack.tick();
                    least = std::min(least, static_cast<int>(stack.fade_level()));
                }
                return least;
            };
            CHECK(escape() == 10);
            CHECK_FALSE(races().picture_mode);
            CHECK(races().taken == taken);
            CHECK(escape() == 0);  // one step further back is the original's fade
            CHECK(top() == (several ? "hotseat-setup" : "new-game-options"));
        }
    }
}
