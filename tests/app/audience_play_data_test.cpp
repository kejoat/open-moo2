// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated replay of whole audiences against the original 1.31 (issue #249, docs/re/diplomacy-audience.md
// "Verification"): the same clicks on the same save, every menu and answer compared with DOSBox captures, then the
// whole saved game right after the audience and after the next turn. Needs the player's own data and saves (owner's PC
// only); runs when MOO2_LBX_DIR names the data folder and OPENMOO2_AUDIENCE_PLAY_CASES a local text file with blocks of
//
// clang-format off
//   case NAME START.GAM EMPIRE         the audience with EMPIRE opens (9: none, only the game is loaded)
//   pin                                the generator gets START's state again (as it was set in the running original)
//   skip N                             the generator makes N steps (a capture whose generator is not known)
//   draws N                            the generator made N steps since `pin` (counted in the running original)
//   click X,Y                          a click; `move X,Y` only moves the pointer
//   picture FILE.png [x,y,w,h]...      the screen equals the capture except in the rectangles (the capture's pointer)
//   closed                             the audience is over
//   records BEFORE.GAM                 the saved game equals the original's save
//   endturn                            one turn (nothing is compared)
//   order TEXT                         an order in its text form
//   audience EMPIRE                    the audience with EMPIRE opens (after `case ... 9`)
//   cut N                              the next scene's entrance ends with its picture N (a click of the player)
//   message                            the scene of the next empire that comes by itself after the turn (#270)
//   equals AFTER.GAM                   the windows are through: the saved game equals the original's
//   turn AFTER.GAM                     one turn with BEFORE's generator: the saved game equals the original's again
//   lost                               the empire surrendered: the map presses TURN by itself, the turn ends the game
// clang-format on
//
// (files: absolute or relative to the case file). The picture of the room and the hologram moves, so a capture is
// compared with every picture of the loop and the best one counts (the same for how long the message is shown). The
// bytes a save always has different (kNoise) are named in the code; an empty build queue may hold "trade goods"
// instead, which the original writes when its colony screen is left after a turn (docs/re/build-queue.md "Leaving the
// colony screen").
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <sstream>
#include <string>
#include <vector>

#include "../../src/app/src/turn_windows.hpp"
#include "../ui/diff_dump.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/sim/rng.hpp"
#include "openmoo2/ui/audience_screen.hpp"
#include "openmoo2/ui/galaxy_map.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

// `count` comma separated numbers.
std::vector<int> numbers(const std::string& text, std::size_t count) {
    std::stringstream in(text);
    std::vector<int> out;
    for (std::string part; std::getline(in, part, ',');) {
        out.push_back(std::stoi(part));
    }
    REQUIRE(out.size() == count);
    return out;
}

// What differs between two saves of the same game in the original: the name of the save, the slot used last, the
// generator (the original draws more numbers for its pictures; a turn always starts from the recorded state) and a byte
// of the map screen.
struct Range {
    std::size_t from, to;
};
constexpr std::array<Range, 5> kNoise{{{0x04, 0x29},          // the name
                                       {0x43, 0x44},          // the slot saved last
                                       {0x257, 0x25B},        // the generator: the map draws from it
                                       {0x31BE8, 0x31BE9},    // the map's animation
                                       {0x3283E, 0x3283F}}};  // the turn summary was shown: not opened here

// Where one record table lies in an original save: name, offset, records, record size.
struct Table {
    std::string_view name;
    std::size_t start, count, size;
};
// Place of the compared tables in the original's save format.
constexpr std::array<Table, 6> kTables{{{"colony", 0x25D, 250, 0x169},
                                        {"planet", 0x162E9, 360, 0x11},
                                        {"star", 0x17AD3, 72, 0x71},
                                        {"leader", 0x19A9B, 67, 59},
                                        {"empire", 0x1AA0E, 8, 0xEA9},
                                        {"ship", 0x21F58, 500, 0x81}}};

// Where the saves differ, e.g. "star 10 +0x6A FF/00" (the original's byte / ours); at most 40 places.
std::string differences(const save::Bytes& want, const save::Bytes& ours) {
    std::string out;
    int n = 0;
    const auto empty_queue = [&](std::size_t k) {  // the queue's head 0xFFFE (trade goods) / 0xFFFF (empty)
        const Table& colonies = kTables[0];
        return k >= colonies.start && k < colonies.start + colonies.count * colonies.size &&
               (k - colonies.start) % colonies.size == 0x115 && want[k] == 0xFE && ours[k] == 0xFF &&
               want[k + 1] == 0xFF && ours[k + 1] == 0xFF;
    };
    for (std::size_t k = 0; k < std::min(want.size(), ours.size()); ++k) {
        if (want[k] == ours[k] || empty_queue(k) ||
            std::ranges::any_of(kNoise, [k](Range r) { return k >= r.from && k < r.to; })) {
            continue;
        }
        if (++n > 40) {
            return out + "...";
        }
        std::string place = std::format("0x{:X}", k);
        for (const Table& t : kTables) {
            if (k >= t.start && k < t.start + t.count * t.size) {
                place = std::format("{} {} +0x{:X}", t.name, (k - t.start) / t.size, (k - t.start) % t.size);
            }
        }
        out += std::format("{} {:02X}/{:02X}; ", place, want[k], ours[k]);
    }
    return want.size() == ours.size() ? out : out + std::format("sizes {}/{}", want.size(), ours.size());
}

// The whole file.
save::Bytes bytes_of(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    INFO(path.string());
    REQUIRE(in);
    return {std::istreambuf_iterator<char>(in), {}};
}

// Gives the loaded game the generator state of the case.
void set_generator(app::Session& session, std::uint32_t seed) {
    auto next = std::make_shared<save::SaveFile>(*session.save);
    next->header.rng_seed = seed;
    session.save = std::move(next);
}

constexpr std::int32_t kMessageRows = 400;  // the message and its outline lie below

// The running replay: the case folder, the session and the screen.
struct Replay {
    fs::path folder;
    app::Session session;
    std::unique_ptr<ui::Screen> map;
    std::unique_ptr<ui::Screen> screen;
    std::uint32_t start_seed = 0;
    bool closed = false;
    std::optional<std::int32_t> cut{};
    int pictures = 0;
    int saves = 0;

    [[nodiscard]] fs::path file(const std::string& name) const { return folder / content::from_utf8(name); }

    void pointer(ui::InputEvent::Type type, const std::string& at) {
        const auto p = numbers(at, 2);
        ui::InputEvent e;
        e.type = type;
        e.button = ui::MouseButton::left;
        e.pos = {p[0], p[1]};
        const bool popped = screen->handle(e).kind == ui::Transition::Kind::pop;
        closed = closed || popped;
        ui::Surface surface;
        screen->draw(surface);  // as in the program: every state is seen once
    }

    // The entrance runs to its end, or to the room picture where the original's player clicked.
    void open(std::unique_ptr<ui::Screen> scene) {
        screen = std::move(scene);
        closed = false;
        const auto* audience = dynamic_cast<const ui::AudienceScreen*>(screen.get());
        REQUIRE(audience != nullptr);
        constexpr auto kLast = static_cast<std::int32_t>(ui::kAudienceEntranceFrames) - 1;
        while (!audience->state().empty_room && audience->state().frame < cut.value_or(kLast)) {
            (void)screen->tick();
        }
        if (cut) {
            ui::InputEvent key;
            key.type = ui::InputEvent::Type::key_down;
            key.key = ui::Key::space;
            (void)screen->handle(key);
        }
        cut.reset();
        for (int t = 0; t < ui::AudienceScreen::kTicksPerFrame; ++t) {
            (void)screen->tick();
        }
    }

    void picture(const std::string& name, const std::vector<render::Rect>& ignore) {
        const save::Bytes bytes = bytes_of(file(name));
        const auto png = formats::decode_png(bytes);
        REQUIRE(png);
        REQUIRE(png->width == 640);
        REQUIRE(png->height == 480);
        ui::Surface surface;
        const auto* audience = dynamic_cast<const ui::AudienceScreen*>(screen.get());
        REQUIRE(audience != nullptr);
        screen->draw(surface);
        // The differing pixels of the rows [from, to) when the audience is in `state`, which is drawn to `surface`.
        render::Point first{-1, -1};
        const auto differing = [&](const ui::AudienceState& state, std::int32_t from, std::int32_t to,
                                   std::span<int> rows = {}) {
            ui::draw_audience(surface, audience->art(), audience->view(), state);
            const formats::Palette pal = surface.rgb_palette();
            int differ = 0;
            for (std::int32_t y = from; y < to; ++y) {
                for (std::int32_t x = 0; x < 640; ++x) {
                    const formats::Rgb c = pal.colors[surface.pixels().at({x, y})];
                    const std::size_t k = (static_cast<std::size_t>(y) * 640 + static_cast<std::size_t>(x)) * 3;
                    if ((png->rgb[k] == c.r && png->rgb[k + 1] == c.g && png->rgb[k + 2] == c.b) ||
                        std::ranges::any_of(ignore, [&](const render::Rect& r) { return r.contains({x, y}); })) {
                        continue;
                    }
                    if (differ++ == 0) {
                        first = {x, y};
                    }
                    if (!rows.empty()) {
                        ++rows[static_cast<std::size_t>(y - from)];
                    }
                }
            }
            return differ;
        };
        constexpr auto kLoop = static_cast<std::int32_t>(ui::kAudienceLoopFrames);
        constexpr auto kEntrance = static_cast<std::int32_t>(ui::kAudienceEntranceFrames);
        constexpr auto kPictures = static_cast<std::int32_t>(ui::kAudienceLoopPictures);
        ui::AudienceState best_state = audience->state();
        // The rows above the message: the picture of the loop. The game and DOSBox draw a picture piece by piece, so
        // some rows of a capture can still show the picture before.
        int above = std::numeric_limits<int>::max();
        std::array<int, static_cast<std::size_t>(kMessageRows)> before{};
        for (std::int32_t n = 0; n < kPictures && above > 0; ++n) {
            ui::AudienceState state = audience->state();
            state.frame = kEntrance + n;
            std::array<int, static_cast<std::size_t>(kMessageRows)> rows{};
            (void)differing(state, 0, kMessageRows, rows);
            int sum = 0;
            for (std::size_t k = 0; k < rows.size(); ++k) {
                sum += n == 0 ? rows.at(k) : std::min(rows.at(k), before.at(k));
            }
            if (sum < above) {
                above = sum;
                best_state = state;
            }
            before = rows;
        }
        // The message's rows: its outline depends on the time it is shown and on the messages before.
        const std::int32_t picture_frame = best_state.frame;
        int message = std::numeric_limits<int>::max();
        constexpr auto kSearch = 3 * kLoop * kLoop;
        const auto mixes = std::max<std::int32_t>(1, static_cast<std::int32_t>(audience->state().past.size()));
        for (std::int32_t k = 0; k < mixes * kSearch && message > 0; ++k) {
            ui::AudienceState state = audience->state();
            const std::int32_t n = k % kSearch;
            const std::int32_t brief = k < kSearch ? mixes : k / kSearch;  // so many of the last messages were brief
            // In the first round, the second (its first 32 pictures may look the same) or a later one.
            const std::int32_t round = n / (kLoop * kLoop);
            state.frame = picture_frame + (round == 0 ? 0 : (round == 1 ? kLoop - 1 : 3 * (kLoop - 1)));
            state.message_frames = n / kLoop % kLoop;
            // The messages before: each of them shown for the same time, or the older ones for a whole round.
            std::int32_t ended = state.message_frames + 1;
            std::int32_t index = 0;
            for (auto past = state.past.rbegin(); past != state.past.rend(); ++past) {
                const std::int32_t length = index++ < brief ? n % kLoop : kLoop;
                past->first = ended;
                past->last = ended + length;
                ended += length + 1;
            }
            // The first message is there since the hologram started, so its time is no unknown.
            const std::int32_t since_start = state.frame - kEntrance + 1;
            if (state.past.empty()) {
                if (n % (kLoop * kLoop) != 0) {
                    continue;
                }
                state.message_frames = since_start;
            } else {
                if ((state.past.size() == 1 && n % kLoop != 0) || state.past.front().first > since_start) {
                    continue;
                }
                state.past.front().last = since_start;
            }
            if (const int differ = differing(state, kMessageRows, 480); differ < message) {
                message = differ;
                best_state = state;
            }
        }
        const int best = above + message;
        if (best > 0) {
            (void)differing(best_state, 0, 480);
            test::dump_screen_case(name, surface, surface.rgb_palette(), *png);
        }
        INFO(name << ": " << best << " pixels differ, the first at " << first.x << "," << first.y << "; loop frame "
                  << best_state.frame - kEntrance << ", message for " << best_state.message_frames << " frames, "
                  << best_state.past.size() << " before");
        CHECK(best == 0);
        ++pictures;
    }

    // Returns the original's save.
    save::SaveFile compare_save(const std::string& name) {
        const auto ours = save::serialize_save(*session.save);
        REQUIRE(ours.has_value());
        const std::string diff = differences(bytes_of(file(name)), *ours);
        INFO(name << " (original / ours): " << diff);
        CHECK(diff.empty());
        if (const std::string dump = content::environment_variable("OPENMOO2_SCREEN_DUMP"); !dump.empty()) {
            std::ofstream(content::from_utf8(dump) / file(name).filename(), std::ios::binary)
                .write(reinterpret_cast<const char*>(ours->data()), static_cast<std::streamsize>(ours->size()));
        }
        ++saves;
        auto want = save::read_save_file(file(name));
        REQUIRE(want.has_value());
        return std::move(*want);
    }
};

}  // namespace

TEST_CASE("audience play: the same clicks give the original's pictures and saves (needs MOO2_LBX_DIR)",
          "[app][audience][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string cases_file = content::environment_variable("OPENMOO2_AUDIENCE_PLAY_CASES");
    if (dir.empty() || cases_file.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_AUDIENCE_PLAY_CASES is not set");
    }
    std::ifstream cases(content::from_utf8(cases_file));
    REQUIRE(cases);
    auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    const auto shared_rules = std::make_shared<content::GameRules>(std::move(*rules));
    const std::string only = content::environment_variable("OPENMOO2_AUDIENCE_PLAY_ONLY");  // one case by its name
    std::optional<Replay> play;
    std::string name;
    int checked = 0;
    int pictures = 0;
    int saves = 0;
    const auto finish = [&] {
        if (play) {
            pictures += play->pictures;
            saves += play->saves;
            ++checked;
        }
        play.reset();
    };
    for (std::string line; std::getline(cases, line);) {
        std::stringstream words(line);
        std::string what;
        std::string value;
        words >> what >> value;
        if (what.empty() || what[0] == '#') {
            continue;
        }
        if (what == "case") {
            finish();
            name = value;
            if (!only.empty() && only != name) {
                continue;
            }
            std::string start;
            std::size_t empire = 0;
            words >> start >> empire;
            INFO("case " << name);
            play.emplace();
            play->folder = content::from_utf8(cases_file).parent_path();
            app::Options options;
            options.data_dir = dir;
            options.load = content::to_utf8(play->file(start));
            play->session.rules = shared_rules;
            play->session.game_mode = save::SidecarMode::classic;
            play->session.program_mode = save::SidecarMode::classic;
            auto map = app::open_galaxy_map(options, play->session);
            INFO((map ? std::string{} : map.error()));
            REQUIRE(map.has_value());
            play->map = std::move(*map);
            play->start_seed = play->session.save->header.rng_seed;
            if (empire < 8) {
                auto screen = app::open_audience_screen(play->session, empire);
                INFO((screen ? std::string{} : screen.error()));
                REQUIRE(screen.has_value());
                play->open(std::move(*screen));
            }
            continue;
        }
        if (!play) {
            continue;  // a case left out
        }
        INFO("case " << name << ": " << line);
        if (what == "pin") {
            set_generator(play->session, play->start_seed);
        } else if (what == "skip") {
            sim::Rng rng(play->session.save->header.rng_seed);
            for (int k = std::stoi(value); k > 0; --k) {
                (void)rng.next_raw();
            }
            set_generator(play->session, rng.seed());
        } else if (what == "draws") {
            sim::Rng rng(play->start_seed);
            int steps = 0;
            while (rng.seed() != play->session.save->header.rng_seed && steps < 10000) {
                (void)rng.next_raw();
                ++steps;
            }
            CHECK(steps == std::stoi(value));
        } else if (what == "click") {
            play->pointer(ui::InputEvent::Type::mouse_move, value);
            play->pointer(ui::InputEvent::Type::mouse_down, value);
        } else if (what == "move") {
            play->pointer(ui::InputEvent::Type::mouse_move, value);
        } else if (what == "picture") {
            std::vector<render::Rect> ignore;
            for (std::string r; words >> r;) {
                const auto v = numbers(r, 4);
                ignore.push_back({v[0], v[1], v[2], v[3]});
            }
            play->picture(value, ignore);
        } else if (what == "cut") {
            play->cut = std::stoi(value);
        } else if (what == "audience") {
            auto screen = app::open_audience_screen(play->session, static_cast<std::size_t>(std::stoi(value)));
            REQUIRE(screen.has_value());
            play->open(std::move(*screen));
        } else if (what == "message") {  // the next empire that comes by itself
            auto window = app::message_window(play->session);
            REQUIRE(window.has_value());
            play->open(std::move(window->next));
        } else if (what == "order") {  // an order of another window that the original's player answered first
            const auto command = sim::parse_command(line.substr(line.find(value)));
            REQUIRE(command.has_value());
            CHECK(app::issue_command(play->session, *command).ok());
        } else if (what == "endturn") {
            const std::string error = app::end_turn(play->session);
            INFO(error);
            REQUIRE(error.empty());
        } else if (what == "equals") {
            app::finish_turn_windows(play->session);
            (void)play->compare_save(value);
        } else if (what == "closed") {
            CHECK(play->closed);
        } else if (what == "records") {
            set_generator(play->session, play->compare_save(value).header.rng_seed);
        } else if (what == "lost") {
            // The empire surrendered: the map presses TURN by itself, and the turn ends the game.
            auto* map = dynamic_cast<ui::GalaxyMapScreen*>(play->map.get());
            REQUIRE(map != nullptr);
            int pressed = 0;
            map->set_turn_handler([&pressed] {
                ++pressed;
                return ui::Transition::stay();
            });
            for (int t = 0; t < 5; ++t) {
                (void)map->tick();
            }
            CHECK(pressed == 1);
            const std::string error = app::end_turn(play->session);
            INFO(error);
            REQUIRE(error.empty());
            REQUIRE(play->session.game_end.has_value());
            CHECK(play->session.game_end->ending == ui::EndingCase::no_human_left);
        } else {
            REQUIRE(what == "turn");
            const std::string error = app::end_turn(play->session);
            INFO(error);
            REQUIRE(error.empty());
            app::finish_turn_windows(play->session);  // as the original's player closed them before saving
            (void)play->compare_save(value);
        }
    }
    finish();
    CHECK(checked > 0);
    WARN(checked << " audiences: " << pictures << " pictures and " << saves << " saves compared");
}
