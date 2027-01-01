// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The animations of the tactical screen (issue #252, docs/re/tactical-animations.md): the frames of a flight or a turn
// against the pictures of the original (needs the player's own data, owner's PC only), and a battle that ends the same
// way with the animations on, off and skipped.
//
// The case file OPENMOO2_TACTICAL_CASES (the one of tactical_data_test.cpp) may hold lines of the form
//   anim <state.txt> move SHIP X Y | turn SHIP X Y | fire SHIP TARGET | stacks SIDE |
//        raid SHIP TARGET MARINES | capture SHIP TARGET MARINES | cloak SHIP CHANGE   tick=T viewer=V pointer=X,Y
//        [before=<palette.txt>] frame=N:<picture.png> ... frames=COUNT [ignore=x,y,w,h]...
// which original/tools/oracle/tactical_frames.py prints: the state before the action and frame N (from 0) of it.
// A line of the form
//   battle <state.txt> <folder> tick=T viewer=V pointer=X,Y [save=<game.GAM>] frames=COUNT
// is a battle recorded in the running original from its first round on, AUTO being the player's only order: the folder
// holds each picture that differs from the one before (0000.png ...); COUNT of them must be shown here in that order.
// With the save the battle came from, bombs strike the colony during the battle as in a game.
#include "openmoo2/ui/tactical_anim.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../sim/tactical_cases.inc"
#include "../sim/tactical_test_access.hpp"
#include "openmoo2/audio/game_audio.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/sim/colony_attack.hpp"
#include "openmoo2/sim/tactical.hpp"
#include "openmoo2/sim/turn.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/tactical_boarding.hpp"
#include "openmoo2/ui/tactical_panel.hpp"
#include "openmoo2/ui/tactical_screen.hpp"
#include "openmoo2/ui/wide_tactical.hpp"

using namespace openmoo2;

namespace {

// The rule tables a battle needs.
struct Rules {
    sim::CombatRules combat;
    sim::TacticalRules tactical;
    sim::DesignRules design;
};

// The classic rules from data/rules, loaded once.
const Rules& classic() {
    static const Rules rules = [] {
        const auto file = content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules",
                                                 content::kClassicRuleSet);
        REQUIRE(file.has_value());
        const auto c = sim::CombatRules::from_rule_file(*file);
        const auto t = sim::TacticalRules::from_rule_file(*file);
        const auto d = sim::DesignRules::from_rule_file(*file);
        REQUIRE(c.has_value());
        REQUIRE(t.has_value());
        REQUIRE(d.has_value());
        return Rules{*c, *t, *d};
    }();
    return rules;
}

// The whole file as bytes.
std::string read_all(const std::string& path) {
    std::ifstream f(content::from_utf8(path), std::ios::binary);
    return std::string{std::istreambuf_iterator<char>(f), {}};
}

// A comma separated list of numbers.
std::vector<int> numbers(const std::string& text) {
    std::stringstream in(text);
    std::vector<int> v;
    for (std::string part; std::getline(in, part, ',');) {
        v.push_back(std::stoi(part));
    }
    return v;
}

// One `anim` line of the case file.
struct AnimCase {
    std::string state;
    std::string action;
    std::vector<int> args;
    int tick = 0;
    int viewer = 0;
    std::string save;
    std::string before;  // the palette of the screen before the battle: 256 x 4 bytes in hex, red at byte 1
    render::Point pointer{};
    std::vector<std::pair<std::size_t, std::string>> frames;
    std::size_t count = 0;
    std::vector<render::Rect> ignore;
};

// Parses the words after `anim`: the action, its numbers, tick, viewer, pointer and the frames to compare.
AnimCase read_case(std::istringstream& words) {
    AnimCase c;
    words >> c.state >> c.action;
    for (std::string w; words >> w;) {
        const auto eq = w.find('=');
        const std::string key = w.substr(0, eq);
        const std::string value = eq == std::string::npos ? "" : w.substr(eq + 1);
        if (value.empty()) {
            c.args.push_back(std::stoi(w));
        } else if (key == "tick") {
            c.tick = std::stoi(value);
        } else if (key == "viewer") {
            c.viewer = std::stoi(value);
        } else if (key == "before") {
            c.before = value;
        } else if (key == "save") {
            c.save = value;
        } else if (key == "pointer") {
            const auto v = numbers(value);
            c.pointer = {v.at(0), v.at(1)};
        } else if (key == "frames") {
            c.count = static_cast<std::size_t>(std::stoi(value));
        } else if (key == "frame") {
            const auto colon = value.find(':');
            c.frames.emplace_back(static_cast<std::size_t>(std::stoi(value.substr(0, colon))), value.substr(colon + 1));
        } else if (key == "ignore") {
            const auto v = numbers(value);
            c.ignore.push_back({v.at(0), v.at(1), v.at(2), v.at(3)});
        } else {
            FAIL("unknown word " << w);
        }
    }
    return c;
}

// Bomb hits work on the game's tables (sim/turn.cpp does the same); what the colony's losses mean for the rest of the
// game does not matter here.
struct Bombed {
    sim::EconomyState game;
    sim::TurnRules rules;
    sim::ColonyAttackEnv env;  // the losses work with a reference to it
    sim::ColonyLoss loss{game, {&rules.economy, &rules.combat, &rules.design, &rules.ai, &rules.leaders}, env};

    Bombed(sim::EconomyState g, sim::TurnRules r) : game(std::move(g)), rules(std::move(r)) {}

    void hit(sim::TacticalState& s, sim::BombRecord& rec) {
        const auto swap = [&] {
            std::swap(game.players, s.combat.players);
            std::swap(game.leaders, s.combat.leaders);
            std::swap(game.ships, s.combat.ship_tab);
            std::swap(game.colonies, s.combat.colony_tab);
            std::swap(game.planets, s.planets);
            std::swap(game.rng, s.combat.rng);
        };
        swap();
        loss.apply_bomb_hits(rec);
        swap();
    }
};
// The colony of a recorded save, for the bombs of a recorded battle.
std::shared_ptr<Bombed> bombed_colony(const std::string& save_file) {
    const auto saved = save::read_save_file(content::from_utf8(save_file));
    REQUIRE(saved.has_value());
    auto game = save::to_economy_state(*saved, save_file);
    REQUIRE(game.has_value());
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    auto rules = sim::TurnRules::from_rule_file(*file);
    REQUIRE(rules.has_value());
    return std::make_shared<Bombed>(std::move(*game), std::move(*rules));
}

// For a look at the remake's own frames: PNG files <case>-<frame>.png in the folder OPENMOO2_TACTICAL_DUMP, if it is
// set.
void write_frame(const ui::Surface& surface, const formats::Palette& palette, const std::string& name) {
    const std::string folder = content::environment_variable("OPENMOO2_TACTICAL_DUMP");
    if (folder.empty()) {
        return;
    }
    std::vector<std::uint8_t> rgb;
    for (std::int32_t y = 0; y < 480; ++y) {
        for (std::int32_t x = 0; x < 640; ++x) {
            const formats::Rgb c = palette.colors[surface.pixels().at({x, y})];
            rgb.insert(rgb.end(), {c.r, c.g, c.b});
        }
    }
    const auto png = formats::encode_png_rgb(640, 480, rgb);
    std::ofstream out(content::from_utf8(folder + "/" + name + ".png"), std::ios::binary);
    for (const std::uint8_t byte : png) {
        out.put(static_cast<char>(byte));
    }
}

// The pixels of a frame (the first ones by their place) that are not the same on a larger canvas whose view starts
// `cells` cells further left and above. Not compared: the radar, whose frame shows the larger view, and column 639,
// where the original's clipping leaves stars out (render/sprite.hpp) that a wider map shows. Without the shield arcs: a
// line that is cut at the window's edge has other steps than one that goes on (tests of their own:
// wide_tactical_test.cpp).
std::string differ_on_larger_canvas(const ui::TacticalFrame& frame, const ui::TacticalFrameArt& art, render::Size size,
                                    render::Point cells) {
    const render::Point way{cells.x * ui::kTacticalCell, cells.y * ui::kTacticalCell};
    const auto moved = [&](const std::shared_ptr<const ui::TacticalScene>& scene) {
        if (!scene) {
            return scene;
        }
        auto out = std::make_shared<ui::TacticalScene>(*scene);
        out->setup.arcs_at.reset();
        out->setup.view_x -= cells.x;
        out->setup.view_y -= cells.y;
        out->setup.shift = way;
        for (std::size_t k = 0; k < out->setup.layers.size(); k += 2) {
            out->setup.layers.at(k) = (out->setup.layers.at(k) + way.x) % 640;
            out->setup.layers.at(k + 1) = (out->setup.layers.at(k + 1) + way.y) % 480;
        }
        out->setup.hover_x += out->setup.hover_x < 0 ? 0 : cells.x;
        out->setup.hover_y += out->setup.hover_y < 0 ? 0 : cells.y;
        return std::shared_ptr<const ui::TacticalScene>{std::move(out)};
    };
    const auto without_arcs = [](const std::shared_ptr<const ui::TacticalScene>& scene) {
        if (!scene || !scene->setup.arcs_at) {
            return scene;
        }
        auto out = std::make_shared<ui::TacticalScene>(*scene);
        out->setup.arcs_at.reset();
        return std::shared_ptr<const ui::TacticalScene>{std::move(out)};
    };
    ui::TacticalFrame plain = frame;
    plain.scene = without_arcs(plain.scene);
    plain.under = without_arcs(plain.under);
    plain.panel = without_arcs(plain.panel);
    ui::TacticalFrame f = frame;
    f.scene = moved(f.scene);
    f.under = moved(f.under);
    f.panel = moved(f.panel);
    ui::Surface narrow;
    ui::draw_tactical_frame(narrow, art, plain);
    ui::Surface wide;
    wide.set_size(size);
    ui::draw_tactical_frame(wide, art, f);
    ui::Surface panel;
    ui::draw_in_panel_rows(wide,
                           [&](ui::Surface& rows) { ui::TacticalPanelPlaces::for_width(size.w).gather(panel, rows); });
    std::string differ = narrow.palette() == wide.palette() ? "" : "palette";
    for (std::int32_t y = 0; y < 480; ++y) {
        for (std::int32_t x = 0; x < (y < ui::kTacticalPanelAt.y ? 639 : 640); ++x) {
            constexpr render::Rect kRadar{499, 360, 141, 112};
            const bool on_map = y < ui::kTacticalPanelAt.y;
            if (!on_map && frame.boarding != nullptr) {
                continue;  // a tall box reaches into the panel, whose parts stand elsewhere on a wide canvas
            }
            const std::uint8_t got = on_map ? wide.pixels().at({x + way.x, y + way.y}) : panel.pixels().at({x, y});
            constexpr std::size_t kEnough = 100;
            if (got != narrow.pixels().at({x, y}) && (on_map || !kRadar.contains({x, y})) && differ.size() < kEnough) {
                differ += ' ' + std::to_string(x) + ',' + std::to_string(y);
            }
        }
    }
    return differ;
}

}  // namespace

TEST_CASE("tactical screen: animation frames equal the original's (needs MOO2_LBX_DIR)", "[ui][tactical][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string cases_file = content::environment_variable("OPENMOO2_TACTICAL_CASES");
    if (dir.empty() || cases_file.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_TACTICAL_CASES is not set");
    }
    content::DataFiles files{content::from_utf8(dir)};
    ui::Assets assets(files);
    const auto panel = ui::load_tactical_panel_art(assets);
    REQUIRE(panel);
    std::ifstream cases(content::from_utf8(cases_file));
    REQUIRE(cases);
    int number_of_case = -1;
    for (std::string line; std::getline(cases, line);) {
        std::istringstream words(line);
        std::string first;
        if (!(words >> first) || first != "anim") {
            continue;
        }
        ++number_of_case;
        const AnimCase c = read_case(words);
        auto file = sim::parse_tactical_state(read_all(c.state));
        REQUIRE(file);
        sim::TacticalState& state = file->state;
        ui::TacticalSetup first_setup = ui::tactical_setup_from_state(state, c.viewer);
        if (!c.before.empty()) {
            const std::string hex = read_all(c.before);
            REQUIRE(hex.size() >= 2048);
            auto palette = std::make_shared<formats::Vga6Palette>();
            const auto byte = [&hex](std::size_t at) {
                return static_cast<std::uint8_t>(std::stoi(hex.substr(2 * at, 2), nullptr, 16));
            };
            for (std::size_t k = 0; k < palette->size(); ++k) {
                palette->at(k) = {byte(4 * k + 1), byte(4 * k + 2), byte(4 * k + 3)};
            }
            first_setup.screen_before = std::move(palette);
        }
        *assets.running_frames() = {};  // every battle was recorded in a run of its own
        auto art = ui::load_tactical_art(assets, first_setup);
        INFO((art ? std::string{} : art.error()));
        REQUIRE(art);
        sim::TacticalBattle battle(state, classic().combat, classic().tactical, file->pictures, {});
        ui::TacticalPlayer player(
            [&](const sim::TacticalState& s) { return ui::tactical_setup_at(s, c.viewer, c.pointer); });
        player.set_beam_art((*art)->beams);
        player.set_effect_art((*art)->effects);
        player.set_tick(c.tick);
        battle.on_event([&](const sim::TacticalEvent& e, const sim::TacticalState& s) { player.record(e, s); });
        using Access = sim::TacticalTestAccess;
        if (c.action == "move") {
            Access::move_ship(battle, c.args.at(0), c.args.at(1), c.args.at(2));
        } else if (c.action == "turn") {
            Access::turn_to_face(battle, c.args.at(0), c.args.at(1), c.args.at(2));
        } else if (c.action == "stacks") {
            Access::move_stacks(battle, c.args.at(0));
        } else if (c.action == "raid") {
            Access::raid(battle, c.args.at(0), c.args.at(1), c.args.at(2));
        } else if (c.action == "cloak") {
            Access::cloak(battle, c.args.at(0), c.args.at(1));
        } else if (c.action == "capture") {
            Access::capture(battle, c.args.at(0), c.args.at(1), c.args.at(2));
        } else {
            REQUIRE(c.action == "fire");
            Access::fire_ship(battle, c.args.at(0), c.args.at(1));
        }
        INFO(line.substr(0, 200));
        CHECK(player.size() == c.count);
        const ui::TacticalFrameArt frame_art{art->get(), panel->get(), &classic().combat, &classic().design, false};
        int equal_frames = 0;
        for (std::size_t n = 0; !player.empty(); ++n, player.pop()) {
            constexpr std::array<std::int32_t, 5> kWidths{704, 854, 1066, 1280, 1620};
            // The box stays in the middle of the canvas: at 1280 columns that is a whole number of cells to the right.
            const bool box = player.front().boarding != nullptr;
            const std::int32_t width = box ? 1280 : kWidths.at(n % kWidths.size());
            const std::int32_t free = width / ui::kTacticalCell - ui::kTacticalViewCells;
            const std::int32_t cells =  // never past the left end of the map
                std::min(box ? free / 2 : static_cast<std::int32_t>(n % 3) * free / 2,
                         player.front().scene->setup.view_x);
            CAPTURE(n, width, cells);
            if (!box || cells == free / 2) {
                CHECK(differ_on_larger_canvas(player.front(), frame_art, {width, 480}, {cells, 0}) == "");
            }
            // The same with more rows, on a canvas with and without more columns.
            constexpr std::array<std::int32_t, 4> kRows{45, 60, 240, 120};
            const std::int32_t more = box ? kRows.back() : kRows.at(n / 2 % kRows.size());
            const std::int32_t above = more / ui::kTacticalCell;
            const std::int32_t up = std::min(box ? above / 2 : static_cast<std::int32_t>(n % 3) * above / 2,
                                             player.front().scene->setup.view_y);
            CAPTURE(more, up);
            if (!box || (cells == free / 2 && up == above / 2)) {
                CHECK(differ_on_larger_canvas(player.front(), frame_art, {width, 480 + more}, {cells, up}) == "");
                if (!box) {
                    CHECK(differ_on_larger_canvas(player.front(), frame_art, {640, 480 + more}, {0, up}) == "");
                }
            }
            for (const auto& [number, picture] : c.frames) {
                if (number != n) {
                    continue;
                }
                ui::Surface surface;
                ui::draw_tactical_frame(surface, frame_art, player.front());
                const formats::Palette pal = surface.rgb_palette();
                write_frame(surface, pal, std::format("{}-{}", number_of_case, n));
                const std::string bytes = read_all(picture);
                const auto png = formats::decode_png(std::vector<std::uint8_t>(bytes.begin(), bytes.end()));
                REQUIRE(png);
                int differ = 0;
                int x1 = 640;
                int y1 = 480;
                int x2 = -1;
                int y2 = -1;
                std::ostringstream where;
                for (std::int32_t y = 0; y < 480; ++y) {
                    for (std::int32_t x = 0; x < 640; ++x) {
                        bool skip = false;
                        for (const render::Rect& r : c.ignore) {
                            skip = skip || r.contains({x, y});
                        }
                        const formats::Rgb got = pal.colors[surface.pixels().at({x, y})];
                        const std::size_t at = (static_cast<std::size_t>(y) * 640 + static_cast<std::size_t>(x)) * 3;
                        if (skip || (png->rgb[at] == got.r && png->rgb[at + 1] == got.g && png->rgb[at + 2] == got.b)) {
                            continue;
                        }
                        if (differ++ < 6) {
                            where << " (" << x << ',' << y << ") got " << int(got.r) << ',' << int(got.g) << ','
                                  << int(got.b) << " want " << int(png->rgb[at]) << ',' << int(png->rgb[at + 1]) << ','
                                  << int(png->rgb[at + 2]) << ';';
                        }
                        x1 = std::min(x1, x);
                        y1 = std::min(y1, y);
                        x2 = std::max(x2, x);
                        y2 = std::max(y2, y);
                    }
                }
                INFO("frame " << n << ": " << differ << " pixels differ in " << x1 << ',' << y1 << " .. " << x2 << ','
                              << y2 << where.str());
                CHECK(differ == 0);
                equal_frames += differ == 0 ? 1 : 0;
            }
        }
        WARN(c.action << ' ' << c.args.at(0) << ": " << equal_frames << " of " << c.frames.size() << " frames equal");
    }
}

namespace {

// End state and length of one played battle, to compare animations on, off and skipped.
struct Played {
    std::string state;  // text of the end state: ships, stacks, random state, everything
    int rounds = 0;
    std::int64_t ticks = 0;
    std::size_t sounds = 0;
    std::size_t places = 0;   // of them with a place in the picture
    std::size_t strange = 0;  // a spot without a place, or far outside of any battlefield
    bool animated = false;
    std::vector<int> stood{};  // how long the view was seen at each place, from its first jump to its last, in calls
};

// The computer fights an invented battle for both sides on the screen. `twice`: animations twice as fast, and a call
// is one of the 60 ticks a second.
enum class Pace : std::uint8_t { normal, half, fast };
Played play(std::string_view battle, bool animations, bool skip, std::int32_t canvas = 640, Pace pace = Pace::normal,
            bool independent = false, bool twice = false) {
    const auto file = sim::parse_tactical_state(battle);
    REQUIRE(file.has_value());
    auto run = std::make_unique<ui::TacticalRun>();
    run->state = file->state;
    run->state.effects = 1;  // as in a played battle: volleys are shown
    run->pictures = file->pictures;
    run->combat = &classic().combat;
    run->rules = &classic().tactical;
    run->wait_for_auto = true;
    run->animations = animations;
    if (pace != Pace::normal || independent) {
        run->options.screen_independent_rules = true;  // the fast animations change the battle without it
        run->three_paces = true;
        run->half_pace = pace == Pace::half;
        run->state.super_fast = pace == Pace::fast ? 1 : 0;
    }
    Played out;
    run->sound = [&out](const audio::EffectOrder& order) {
        ++out.sounds;
        out.places += order.place ? 1U : 0U;
        out.strange +=
            order.spot.has_value() != order.place.has_value() || (order.place && std::abs(order.place->across) > 600)
                ? 1U
                : 0U;
    };
    run->on_end = [&out](const ui::TacticalRun& r, int, int rounds, std::string_view) {
        out.state = sim::format_tactical_state(r.state, r.pictures);
        out.rounds = rounds;
    };
    auto setup = ui::tactical_setup_from_state(run->state, ui::tactical_human_side(run->state));
    ui::TacticalScreen screen(std::move(setup), std::make_shared<ui::TacticalArt>(), std::move(run));
    screen.set_canvas_width(canvas);
    const auto type = [&screen](char c) {
        ui::InputEvent e;
        e.type = ui::InputEvent::Type::key_down;
        e.key = ui::Key::character;
        e.character = c;
        screen.handle(e);
    };
    type('a');  // starts the battle
    constexpr std::int64_t kLongest = 4'000'000;
    render::Point seen = screen.shown_view();
    std::int64_t came = -1;
    for (; (!screen.ended() || screen.animating()) && out.ticks < kLongest; ++out.ticks) {
        ui::tick_access_clock();
        screen.tick();
        if (twice && screen.animating() && !screen.box_waiting()) {
            screen.tick();
        }
        if (const render::Point now = screen.shown_view(); now != seen) {
            if (came >= 0) {
                out.stood.push_back(static_cast<int>(out.ticks - came));
            }
            seen = now;
            came = out.ticks;
        }
        if (screen.box_waiting()) {  // the box after a boarding waits for the player
            ui::InputEvent click;
            click.type = ui::InputEvent::Type::mouse_down;
            click.button = ui::MouseButton::left;
            screen.handle(click);
        }
        out.animated = out.animated || screen.animating();
        if (screen.waiting()) {
            type('a');
        }
        if (skip && out.ticks % 50 == 0) {  // key z: no pauses, from the middle of an animation as well
            type('z');
        }
    }
    INFO("animations " << animations << ", skipped " << skip << ": round " << screen.run()->state.round << ", ship "
                       << screen.run()->state.current << ", waiting " << screen.waiting() << ", AUTO "
                       << screen.auto_on() << ", animating " << screen.animating());
    REQUIRE(screen.ended());
    return out;
}

// The same battle at the three paces of the Remake (#2427): one end, and a length between the two of the original. The
// ticks at normal, half and fast.
std::array<std::int64_t, 3> same_end_at_every_pace(std::string_view battle) {
    const Played normal = play(battle, true, false, 640, Pace::normal, true);
    const Played half = play(battle, true, false, 640, Pace::half);
    const Played fast = play(battle, true, false, 640, Pace::fast);
    const auto rules = [](std::string text) {  // but for the word of the switch itself
        const std::size_t from = text.find("value super_fast ");
        return from == std::string::npos ? text : text.erase(from, text.find('\n', from) - from + 1);
    };
    CHECK(half.state == normal.state);
    CHECK(rules(half.state) == rules(fast.state));
    CHECK(half.rounds == fast.rounds);
    CHECK(half.ticks >= fast.ticks);
    CHECK(half.ticks <= normal.ticks);
    return {normal.ticks, half.ticks, fast.ticks};
}

// Plays a battle three times; as it is with the animations on.
Played same_end(std::string_view battle) {
    const Played off = play(battle, false, false);
    const Played on = play(battle, true, false);
    const Played skipped = play(battle, true, true);
    CHECK_FALSE(off.state.empty());
    CHECK(on.state == off.state);
    CHECK(skipped.state == off.state);
    CHECK(on.rounds == off.rounds);
    CHECK(skipped.rounds == off.rounds);
    for (const std::int32_t canvas : {704, 854, 1280}) {  // what a window shows is nothing to the battle
        const Played wide = play(battle, true, false, canvas);
        CHECK(wide.state == off.state);
        CHECK(wide.rounds == off.rounds);
        CHECK(wide.animated);
    }
    CHECK_FALSE(off.animated);
    CHECK(off.sounds == 0);
    // Skipped, a round takes at least a tick; with the animations on, a round with nothing to show takes none.
    CHECK(on.ticks + on.rounds >= skipped.ticks);
    return on;
}

}  // namespace

TEST_CASE("tactical screen: a battle ends the same way with its animations on, off and skipped", "[ui][tactical]") {
    std::array<std::int64_t, 3> all{};
    for (const auto& battle : sim::tactical_cases::kBattles) {
        CHECK(same_end(battle.state).animated);
        const auto ticks = same_end_at_every_pace(battle.state);
        for (std::size_t k = 0; k < all.size(); ++k) {
            all.at(k) += ticks.at(k);
        }
    }
    INFO("ticks: normal " << all[0] << ", half " << all[1] << ", fast " << all[2]);
    CHECK(all[1] < all[0]);  // one of the short battles alone may be equal
    CHECK(all[2] < all[1]);
}

// The same for battles of the original, in which the ships do fight: some of those of tactical_played_test.cpp.
TEST_CASE("tactical screen: played battles end the same way with their animations (needs OPENMOO2_TACTICAL_BATTLES)",
          "[ui][tactical][data]") {
    const std::string dir = content::environment_variable("OPENMOO2_TACTICAL_BATTLES");
    if (dir.empty()) {
        SKIP("OPENMOO2_TACTICAL_BATTLES is not set");
    }
    std::vector<std::filesystem::path> files;
    for (const auto& entry : std::filesystem::directory_iterator(content::from_utf8(dir))) {
        if (entry.path().extension() == ".case") {
            files.push_back(entry.path());
        }
    }
    std::ranges::sort(files);
    REQUIRE_FALSE(files.empty());
    constexpr std::size_t kPlayed = 24;
    const std::size_t step = std::max<std::size_t>(1, files.size() / kPlayed);
    std::size_t sounds = 0;
    std::size_t animated = 0;
    std::size_t played = 0;
    for (std::size_t k = 0; k < files.size(); k += step, ++played) {
        std::ifstream in(files[k], std::ios::binary);
        std::string state;
        for (std::string line; std::getline(in, line) && line != "=== end";) {
            if (line.rfind("expect ", 0) != 0) {
                state += line + "\n";
            }
        }
        INFO(content::to_utf8(files[k].filename()));
        const Played on = same_end(state);
        sounds += on.sounds;
        animated += on.animated ? 1 : 0;
    }
    CHECK(animated > played / 2);  // some battles end before a ship moves
    CHECK(sounds > played);
}

namespace {

// A picture's sum (FNV-1a): a whole battle's pictures would need gigabytes.
std::uint64_t sum_of(const std::vector<std::uint8_t>& rgb) {
    std::uint64_t h = 0xCBF29CE484222325U;
    const std::uint8_t* const end = rgb.data() + rgb.size();
    for (const std::uint8_t* byte = rgb.data(); byte != end; ++byte) {
        h = (h ^ *byte) * 0x100000001B3U;
    }
    return h;
}

}  // namespace

TEST_CASE("tactical screen: a recorded battle shows the original's pictures in their order (needs MOO2_LBX_DIR)",
          "[ui][tactical][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string cases_file = content::environment_variable("OPENMOO2_TACTICAL_CASES");
    if (dir.empty() || cases_file.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_TACTICAL_CASES is not set");
    }
    content::DataFiles files{content::from_utf8(dir)};
    ui::Assets assets(files);
    std::ifstream cases(content::from_utf8(cases_file));
    REQUIRE(cases);
    for (std::string line; std::getline(cases, line);) {
        std::istringstream words(line);
        std::string first;
        if (!(words >> first) || first != "battle") {
            continue;
        }
        INFO(line);
        const AnimCase c = read_case(words);
        const auto file = sim::parse_tactical_state(read_all(c.state));
        REQUIRE(file);
        std::vector<std::uint64_t> pictures;
        for (std::size_t n = 0;; ++n) {
            const std::string bytes = read_all(std::format("{}/{:04}.png", c.action, n));
            if (bytes.empty()) {
                break;
            }
            const auto png = formats::decode_png(std::vector<std::uint8_t>(bytes.begin(), bytes.end()));
            REQUIRE(png);
            pictures.push_back(sum_of(png->rgb));
        }
        REQUIRE_FALSE(pictures.empty());

        auto run = std::make_unique<ui::TacticalRun>();
        run->state = file->state;
        run->pictures = file->pictures;
        run->combat = &classic().combat;
        run->rules = &classic().tactical;
        run->design = &classic().design;
        run->in_turn = true;
        auto panel = ui::load_tactical_panel_art(assets);
        REQUIRE(panel);
        run->panel = std::move(*panel);
        run->time_of_day = 0;  // recorded with a clock that stands still
        if (!c.save.empty()) {
            run->colony_hits = [bombed = bombed_colony(c.save)](sim::TacticalState& s, sim::BombRecord& rec) {
                bombed->hit(s, rec);
            };
        }
        auto setup = ui::tactical_setup_from_state(run->state, c.viewer);
        *assets.running_frames() = {};  // every battle was recorded in a run of its own
        auto art = ui::load_tactical_art(assets, setup);
        REQUIRE(art);
        setup.tick = c.tick;
        ui::TacticalScreen screen(std::move(setup), std::move(*art), std::move(run));
        ui::InputEvent pointer;
        pointer.type = ui::InputEvent::Type::mouse_move;
        pointer.pos = c.pointer;
        screen.handle(pointer);

        std::size_t found = 0;
        std::size_t shown = 0;
        std::string missing;
        std::vector<std::uint64_t> ours;
        const auto look = [&] {
            ui::Surface surface;
            screen.draw(surface);
            const formats::Palette pal = surface.rgb_palette();
            std::vector<std::uint8_t> rgb(std::size_t{640} * 480 * 3);
            std::uint8_t* to = rgb.data();  // plain pointers: a whole battle has thousands of pictures
            for (std::int32_t y = 0; y < 480; ++y) {
                const std::span<const std::uint8_t> row = std::as_const(surface).pixels().row(y);
                for (const std::uint8_t* from = row.data(); from != row.data() + 640; ++from) {
                    const formats::Rgb& p = pal.colors[*from];
                    *to++ = p.r;
                    *to++ = p.g;
                    *to++ = p.b;
                }
            }
            const std::uint64_t sum = sum_of(rgb);
            if (!ours.empty() && sum == ours.back()) {
                return;
            }
            write_frame(surface, pal, std::format("b-{:04}", shown));
            ++shown;
            ours.push_back(sum);
        };
        bool ordered = false;
        constexpr int kLongest = 200'000;
        for (int t = 0; t < kLongest && (!screen.ended() || screen.animating()) &&
                        ours.size() < pictures.size() + pictures.size() / 4;
             ++t) {
            screen.tick();
            if (screen.waiting() && !ordered) {
                look();
                ui::InputEvent e;
                e.type = ui::InputEvent::Type::key_down;
                e.key = ui::Key::character;
                e.character = 'a';
                screen.handle(e);
                ordered = true;
            }
            look();
            if (screen.box_waiting()) {  // the report of a boarding or a raid
                ui::InputEvent e;
                e.type = ui::InputEvent::Type::key_down;
                e.key = ui::Key::escape;
                screen.handle(e);
            }
        }
        std::size_t next = 0;  // each picture is looked for among all that follow the one found before it
        for (std::size_t n = 0; n < pictures.size(); ++n) {
            const auto from = ours.begin() + static_cast<std::ptrdiff_t>(next);
            const auto at = std::find(from, ours.end(), pictures[n]);
            if (at == ours.end()) {
                constexpr std::size_t kEnough = 300;
                missing += missing.size() < kEnough ? ' ' + std::to_string(n) : std::string{};
                continue;
            }
            next = static_cast<std::size_t>(at - ours.begin()) + 1;
            ++found;
        }
        WARN(found << " of " << pictures.size() << " recorded pictures shown, " << shown
                   << " drawn; not shown:" << missing);
        CHECK(found >= c.count);
    }
}

// The extra star has a planet of its own without a colony; elsewhere the slot of the planet is removed then.
TEST_CASE("tactical screen: the planet of the extra star is shown (#252)", "[ui][tactical]") {
    auto file = sim::parse_tactical_state(sim::tactical_cases::kBattles[0].state);
    REQUIRE(file.has_value());
    sim::TacticalState& s = file->state;
    s.combat.colony_slot = -1;
    s.combat.ships.w8(0, sim::sf::removed, 5);
    CHECK(ui::tactical_setup_from_state(s, 0).planet_type == -1);
    s.combat.ships.w8(0, sim::sf::removed, 0);
    CHECK(ui::tactical_setup_from_state(s, 0).planet_type == 10);  // the block behind the ten types
    CHECK(ui::tactical_setup_from_state(s, 0).planet_size == 2);
}

// Two weapons and a building make the colours of the beams start black.
TEST_CASE("tactical screen: when the beams' colours start black (#252)", "[ui][tactical]") {
    auto file = sim::parse_tactical_state(sim::tactical_cases::kBattles[0].state);
    REQUIRE(file.has_value());
    sim::CombatState& c = file->state.combat;
    const auto black = [&] { return ui::tactical_setup_from_state(file->state, 0).beams_black; };
    constexpr int kFleetShip = 0x1E, kDefence = 0x160;
    c.colony_slot = 0;
    c.colony_tab.w8(0, kDefence, 0);
    for (int i = 0; i < c.count; ++i) {
        for (int k = 0; k < 8; ++k) {
            c.ships.w16(i, sim::sf::weapon(k, sim::sf::w_id), 3);
        }
    }
    CHECK_FALSE(black());
    c.colony_tab.w8(0, kDefence, 1);
    CHECK(black());
    c.colony_tab.w8(0, kDefence, 0);
    for (const int weapon : {0x25, 0x26}) {
        CAPTURE(weapon);
        c.ships.w16(1, sim::sf::weapon(7, sim::sf::w_id), weapon);
        c.ships.w16(1, kFleetShip, 4);
        CHECK(black());
        c.ships.w16(1, kFleetShip, -1);  // a base of the colony
        CHECK_FALSE(black());
        c.colony_slot = -1;  // the defence of the extra star
        CHECK(black());
        c.colony_slot = 0;
    }
}

// On AUTO the view goes to a ship that shoots and back after a moment: as in the original without the switch, and for a
// third of a second at the least with it (#2876, #2924). The battle itself is the same, and only jumps cost time.
TEST_CASE("tactical screen: with \"Epilepsy friendly\" the view stays at each place for a moment (#2924)",
          "[ui][tactical][access]") {
    constexpr int kLeast = 20;
    std::size_t jumps = 0, short_ones = 0;
    for (const auto& battle : sim::tactical_cases::kBattles) {
        const auto played = [&](bool epilepsy) {
            ui::set_access_look({.epilepsy = epilepsy});
            Played out = play(battle.state, true, false, 640, Pace::normal, false, true);
            ui::set_access_look({});
            return out;
        };
        const Played plain = played(false), calm = played(true);
        CHECK(plain.state == calm.state);
        jumps += calm.stood.size();
        short_ones += static_cast<std::size_t>(std::ranges::count_if(plain.stood, [](int n) { return n < kLeast; }));
        for (const int n : calm.stood) {
            CHECK(n >= kLeast);
        }
        CHECK(calm.ticks >= plain.ticks);
        CHECK(calm.ticks <= plain.ticks + (kLeast + 1) * static_cast<std::int64_t>(calm.stood.size() + 2));
    }
    CHECK(jumps > 0);
    CHECK(short_ones > 0);  // or the switch has nothing to do here
}

// While the computer plays a ship it has no ring, and the battle tells the pictures between its shots.
TEST_CASE("tactical screen: a ship the computer plays has no ring and pictures between its shots", "[ui][tactical]") {
    const auto file = sim::parse_tactical_state(sim::tactical_cases::kBattles[0].state);
    REQUIRE(file.has_value());
    sim::TacticalState state = file->state;
    state.effects = 1;
    state.fast_forward = 0;
    constexpr int kHuman = 0x64;
    state.current = 1;
    const int owner = state.combat.ships.u8(1, sim::sf::owner);
    REQUIRE(owner < 8);
    state.combat.players.w8(owner, sim::pf::control, kHuman);
    state.side_auto = 0;
    CHECK(ui::tactical_setup_from_state(state, owner).ring);
    state.side_auto = 1;
    CHECK_FALSE(ui::tactical_setup_from_state(state, owner).ring);

    int drawn = 0;
    int shots = 0;
    for (const auto& kase : sim::tactical_cases::kBattles) {
        const auto start = sim::parse_tactical_state(kase.state);
        REQUIRE(start.has_value());
        sim::TacticalState s = start->state;
        s.effects = 1;
        s.fast_forward = 0;
        s.auto_attacker = 1;
        s.auto_defender = 1;
        sim::TacticalBattle battle(s, classic().combat, classic().tactical, start->pictures, {});
        battle.on_event([&](const sim::TacticalEvent& e, const sim::TacticalState&) {
            drawn += e.kind == sim::TacticalEvent::Kind::drawn ? 1 : 0;
            shots += e.kind == sim::TacticalEvent::Kind::fire_begin && e.computer ? 1 : 0;
        });
        constexpr int kSteps = 60;
        for (int k = 0; k < kSteps && battle.round_result() == 0; ++k) {
            if (battle.step() == sim::TacticalBattle::Step::waiting) {
                break;
            }
        }
    }
    CHECK(drawn > 0);
    CHECK(shots > 0);
}

// Making the screen again shows it, too: the picture after a turn on the spot (0x3fa61, 0x2c601).
TEST_CASE("tactical screen: a turn of the computer's ship ends with a picture of its own", "[ui][tactical]") {
    using Kind = sim::TacticalEvent::Kind;
    int turns = 0;
    int pictures = 0;
    for (const auto& kase : sim::tactical_cases::kBattles) {
        const auto start = sim::parse_tactical_state(kase.state);
        REQUIRE(start.has_value());
        sim::TacticalState s = start->state;
        s.effects = 1;
        s.fast_forward = 0;
        s.auto_attacker = 1;
        s.auto_defender = 1;
        sim::TacticalBattle battle(s, classic().combat, classic().tactical, start->pictures, {});
        bool turning = false;
        Kind before = Kind::drawn;
        battle.on_event([&](const sim::TacticalEvent& e, const sim::TacticalState&) {
            if (e.kind == Kind::turn_begin && e.computer) {
                turning = true;
                ++turns;
            } else if (turning && before == Kind::panel && e.kind != Kind::view) {
                // With `view` it was an explosion on the way (point defence), which shows the screen itself: the turn
                // goes on after it.
                pictures += e.kind == Kind::drawn ? 1 : 0;
                turning = false;
            }
            before = e.kind;
        });
        constexpr int kPasses = 40;
        for (int k = 0; k < kPasses && battle.step() != sim::TacticalBattle::Step::waiting; ++k) {
        }
    }
    CHECK(turns > 0);
    CHECK(pictures == turns);
}

// Making the screen again shows it wherever it happens: after a retreat's jump of the view, and once more at the end of
// a ship's turn when a box was closed in it (0x4337b).
TEST_CASE("tactical screen: a retreat and a raid of the computer tell their pictures", "[ui][tactical]") {
    using Kind = sim::TacticalEvent::Kind;
    namespace sf = sim::sf;
    const auto start = sim::parse_tactical_state(sim::tactical_cases::kBattles[0].state);
    REQUIRE(start.has_value());
    constexpr int kHuman = 0x64;
    const auto play = [&](const auto& change, int passes) {
        sim::TacticalState s = start->state;
        s.effects = 1;
        s.fast_forward = 0;
        s.auto_attacker = 1;
        s.auto_defender = 1;
        s.side_auto = 1;
        change(s);
        sim::TacticalBattle battle(s, classic().combat, classic().tactical, start->pictures, {});
        std::vector<sim::TacticalEvent> told;
        battle.on_event([&](const sim::TacticalEvent& e, const sim::TacticalState&) { told.push_back(e); });
        for (int k = 0; k < passes && battle.step() != sim::TacticalBattle::Step::waiting; ++k) {
        }
        return told;
    };
    const auto leaves = play(
        [](sim::TacticalState& s) {
            for (int i = 1; i < s.combat.count; ++i) {
                sim::RecordTable& S = s.combat.ships;
                S.w8(i, sf::retreating, 1);
                S.w8(i, sf::drive, 1);  // a ship without speed would not retreat
                S.w8(i, sf::base_speed, 10);
                S.w16(i, sf::drive_max, 40);
                S.w16(i, sf::drive_hp, 40);
            }
        },
        40);
    const auto leave = std::ranges::find(leaves, Kind::leave, &sim::TacticalEvent::kind);
    REQUIRE(leave != leaves.end());
    CHECK(leave->ship > 0);
    CHECK(leave->computer);  // the panel stays
    CHECK(std::find_if(leaves.begin(), leave, [](const auto& e) { return e.kind == Kind::drawn; }) != leave);

    // Everybody can raid from afar, and nobody can shoot.
    const auto raids = play(
        [](sim::TacticalState& s) {
            constexpr int kTransporter = 0x23;
            for (int i = 1; i < s.combat.count; ++i) {
                sim::RecordTable& S = s.combat.ships;
                const int at = sf::specials + kTransporter / 8;
                S.w8(i, at, S.u8(i, at) | 1 << kTransporter % 8);
                S.w8(i, sf::marines, 20);
                S.w8(i, sf::drive, 1);
                S.w16(i, sf::drive_max, 40);
                S.w16(i, sf::drive_hp, 40);
                for (int f = 0; f < 4; ++f) {
                    S.w16(i, sf::shield_facing + 2 * f, 0);
                }
                S.w8(i, sf::grid_x, 28 + 2 * i);
                S.w8(i, sf::grid_y, 34);
                for (int k = 0; k < 8; ++k) {
                    S.w16(i, sf::weapon(k, sf::w_id), 0);
                }
                if (S.u8(i, sf::owner) < 8) {
                    s.combat.players.w8(S.u8(i, sf::owner), sim::pf::control, kHuman);
                }
            }
        },
        40);
    const auto raid = std::ranges::find_if(raids, [](const auto& e) {
        return (e.kind == Kind::raid && !e.raid.wait) || (e.kind == Kind::boarding && !e.boarding.wait);
    });
    REQUIRE(raid != raids.end());
    REQUIRE(raids.end() - raid > 2);
    CHECK(raid[1].kind == Kind::panel);
    CHECK(raid[2].kind == Kind::drawn);
}

TEST_CASE("tactical panel: tabs and AUTO follow the word that is set after a ship's first picture", "[ui][tactical]") {
    const auto file = sim::parse_tactical_state(sim::tactical_cases::kBattles[0].state);
    REQUIRE(file.has_value());
    sim::TacticalState made = file->state;
    constexpr int kHuman = 0x64;
    constexpr int kShip = 1;
    const int owner = made.combat.ships.u8(kShip, sim::sf::owner);
    REQUIRE(owner < 8);
    made.combat.players.w8(owner, sim::pf::control, kHuman);
    const int viewer = made.combat.attacker_player;
    made.auto_attacker = 1;
    made.side_auto = 0;
    sim::TacticalState now = made;
    using Look = ui::TacticalAutoLook;
    // The player's ship after one of the computer: no tabs, then with them.
    CHECK(ui::tactical_auto_look(now, made, true, kShip, viewer) == Look{.tabs = false, .pressed = true});
    now.side_auto = 1;
    CHECK(ui::tactical_auto_look(now, made, true, kShip, viewer) == Look{.tabs = true, .pressed = true});
    // The computer's ship after one of the player with AUTO: the tabs once more, then no longer.
    made.side_auto = 1;
    CHECK(ui::tactical_auto_look(now, made, true, kShip, viewer) == Look{.tabs = true, .pressed = true});
    now.side_auto = 0;
    CHECK(ui::tactical_auto_look(now, made, true, kShip, viewer) == Look{.tabs = false, .pressed = true});
    // The player's own ship that waits for an order.
    made.side_auto = 0;
    CHECK(ui::tactical_auto_look(now, made, false, kShip, viewer) == Look{.tabs = true, .pressed = false});
}

// A volley is told and planned without a change to the battle.
TEST_CASE("tactical screen: a shot that is shown does the same as one that is not", "[ui][tactical]") {
    std::size_t frames = 0;
    for (const auto& battle : sim::tactical_cases::kBattles) {
        const auto file = sim::parse_tactical_state(battle.state);
        REQUIRE(file.has_value());
        for (int ship = 1; ship < file->state.combat.count; ++ship) {
            for (int target = 1; target < file->state.combat.count; ++target) {
                sim::TacticalState plain = file->state;
                plain.effects = 1;
                plain.fast_forward = 0;
                if (plain.combat.ships.u8(ship, sim::sf::owner) == plain.combat.ships.u8(target, sim::sf::owner)) {
                    continue;
                }
                // Side by side, with a beam that is ready in every slot.
                sim::RecordTable& ships = plain.combat.ships;
                ships.w8(target, sim::sf::grid_x, ships.u8(ship, sim::sf::grid_x) < 30 ? 36 : 24);
                ships.w8(target, sim::sf::grid_y, ships.u8(ship, sim::sf::grid_y));
                for (int slot = 0; slot < 8; ++slot) {
                    namespace sf = sim::sf;
                    ships.w16(ship, sf::weapon(slot, sf::w_id), 1 + slot);
                    ships.w8(ship, sf::weapon(slot, sf::w_count), 2);
                    ships.w8(ship, sf::weapon(slot, sf::w_arc), 0x0F);
                    ships.w16(ship, sf::weapon(slot, sf::w_mods), slot % 2 == 1 ? 0x80 : 0);
                    ships.w8(ship, sf::weapon(slot, sf::w_state), 1);
                    ships.w8(ship, sf::weapon(slot, sf::w_shots), 2);
                }
                sim::TacticalState shown = plain;
                sim::TacticalBattle a(plain, classic().combat, classic().tactical, file->pictures, {});
                sim::TacticalBattle b(shown, classic().combat, classic().tactical, file->pictures, {});
                ui::TacticalPlayer player([](const sim::TacticalState& s) { return ui::tactical_setup_at(s, 0, {}); });
                b.on_event([&](const sim::TacticalEvent& e, const sim::TacticalState& s) { player.record(e, s); });
                sim::TacticalTestAccess::fire_ship(a, ship, target);
                sim::TacticalTestAccess::fire_ship(b, ship, target);
                INFO("ship " << ship << " at " << target);
                CHECK(sim::compare_tactical_states(plain, shown).empty());
                CHECK(plain.combat.rng.seed() == shown.combat.rng.seed());
                frames += player.size();
            }
        }
    }
    CHECK(frames > 100);
}

// The energy a ship has stored leaves it before its weapons fire: a volley of its own with the number after the table.
TEST_CASE("tactical screen: released energy is shown as a beam", "[ui][tactical]") {
    namespace sf = sim::sf;
    const auto file = sim::parse_tactical_state(sim::tactical_cases::kBattles[0].state);
    REQUIRE(file.has_value());
    sim::TacticalState state = file->state;
    state.effects = 1;
    state.fast_forward = 0;
    sim::RecordTable& ships = state.combat.ships;
    constexpr int kShip = 1;
    int target = 2;
    while (ships.u8(target, sf::owner) == ships.u8(kShip, sf::owner)) {
        REQUIRE(++target < state.combat.count);
    }
    constexpr int kStore = 10;           // the special that stores energy
    constexpr int kSpecialWorks = 0xB8;  // the first installed special
    ships.w8(kShip, sf::specials, 0);
    ships.w8(kShip, sf::specials + 1, 1 << (kStore - 8));
    ships.w8(kShip, kSpecialWorks, 1);
    ships.w16(kShip, sf::absorbed_energy, 40);
    ships.w8(target, sf::grid_x, ships.u8(kShip, sf::grid_x) + (ships.u8(kShip, sf::grid_x) < 30 ? 6 : -6));
    ships.w8(target, sf::grid_y, ships.u8(kShip, sf::grid_y));
    for (int slot = 0; slot < 8; ++slot) {
        ships.w16(kShip, sf::weapon(slot, sf::w_id), 0);
    }
    sim::TacticalBattle battle(state, classic().combat, classic().tactical, file->pictures, {});
    std::vector<sim::TacticalEvent> volleys;
    ui::TacticalPlayer player([](const sim::TacticalState& s) { return ui::tactical_setup_at(s, 0, {}); });
    battle.on_event([&](const sim::TacticalEvent& e, const sim::TacticalState& s) {
        player.record(e, s);
        if (e.kind == sim::TacticalEvent::Kind::volley) {
            volleys.push_back(e);
        }
    });
    sim::TacticalTestAccess::fire_ship(battle, kShip, target);
    REQUIRE(volleys.size() == 1);
    REQUIRE(volleys.front().shots.size() == 1);
    const sim::TacticalShot& shot = volleys.front().shots.front();
    CHECK(shot.weapon == sim::kShotStoredEnergy);
    CHECK(shot.count == 1);
    CHECK(shot.damage + shot.absorbed > 0);
    CHECK(ships.i16(kShip, sf::absorbed_energy) == 0);
    CHECK(player.size() > 3);
}

// Missiles that fly, hit and are caught, ships that break up and explode: told and planned without a change to the
// battle. The shaken ships and the sound of a ship that breaks up draw random numbers in the original (Q8), shown or
// not.
TEST_CASE("tactical screen: shown missiles and explosions do the same as others", "[ui][tactical]") {
    namespace sf = sim::sf;
    using Kind = sim::TacticalEvent::Kind;
    std::map<Kind, int> seen;
    std::array<std::map<Kind, int>, 3> told;  // at the normal pace, at the one between (#2427), and fast
    std::size_t frames = 0;
    for (const auto& battle : sim::tactical_cases::kBattles) {
        const auto file = sim::parse_tactical_state(battle.state);
        REQUIRE(file.has_value());
        for (int kase = 0; kase < 24; ++kase) {
            sim::TacticalState plain = file->state;
            plain.effects = 1;
            plain.fast_forward = 0;
            plain.super_fast = kase % 2;
            sim::RecordTable& ships = plain.combat.ships;
            const int ship = 1 + kase % (plain.combat.count - 1);
            int target = 1;
            while (target < plain.combat.count && ships.u8(target, sf::owner) == ships.u8(ship, sf::owner)) {
                ++target;
            }
            if (target == plain.combat.count) {
                continue;
            }
            const int x = ships.u8(ship, sf::grid_x);
            ships.w8(target, sf::grid_x, x + (x < 30 ? 6 : -6));
            ships.w8(target, sf::grid_y, ships.u8(ship, sf::grid_y));
            ships.w8(target, sf::hull_class, kase % 6);
            ships.w16(target, sf::armour, 0);
            ships.w8(target, sf::shield_type, 0);
            ships.w16(target, sf::shield_hp, 0);
            if (kase % 3 != 2) {  // nearly destroyed, some of them with a drive that goes first
                ships.w16(target, sf::structure_damage, ships.i16(target, sf::structure_max) - 1);
                ships.w16(target, sf::drive_hp, kase % 4 < 2 ? 1 : 5000);
            }
            if (kase % 3 == 1) {
                ships.w8(target, sf::original_owner, 10 + kase % 5);
            }
            constexpr std::array<int, 12> kWeapons{14, 15, 18, 19, 20, 16, 17, 14, 2, 5, 12, 40};
            for (int slot = 0; slot < 8; ++slot) {
                const bool first = slot == 0;
                ships.w16(ship, sf::weapon(slot, sf::w_id),
                          first ? kWeapons.at(static_cast<std::size_t>(kase) % kWeapons.size()) : 0);
                ships.w8(ship, sf::weapon(slot, sf::w_count), first ? 60 : 0);
                ships.w8(ship, sf::weapon(slot, sf::w_arc), 0x0F);
                ships.w16(ship, sf::weapon(slot, sf::w_mods), 0);
                const int weapon = ships.i16(ship, sf::weapon(slot, sf::w_id));
                ships.w16(ship, sf::weapon(slot, sf::w_ammo), weapon >= 18 && weapon <= 20 ? 0 : 5);
                ships.w8(ship, sf::weapon(slot, sf::w_state), 1);
                ships.w8(ship, sf::weapon(slot, sf::w_shots), 60);
            }
            const int side = ships.u8(target, sf::owner);  // stacks fly in the turn of the side they are aimed at
            for (const bool draws : {false, true}) {
                sim::TacticalState a_state = plain;
                sim::TacticalState b_state = plain;
                const sim::TacticalOptions options{.explosion_draws = draws};
                sim::TacticalBattle a(a_state, classic().combat, classic().tactical, file->pictures, options);
                sim::TacticalBattle b(b_state, classic().combat, classic().tactical, file->pictures, options);
                ui::TacticalPlayer player([](const sim::TacticalState& s) { return ui::tactical_setup_at(s, 0, {}); });
                b.on_event([&](const sim::TacticalEvent& e, const sim::TacticalState& s) {
                    ++seen[e.kind];
                    player.record(e, s);
                });
                sim::TacticalTestAccess::fire_ship(a, ship, target);
                sim::TacticalTestAccess::fire_ship(b, ship, target);
                sim::TacticalTestAccess::move_stacks(a, side);
                sim::TacticalTestAccess::move_stacks(b, side);
                INFO("case " << kase << " draws " << draws);
                CHECK(sim::compare_tactical_states(a_state, b_state).empty());
                CHECK(a_state.combat.rng.seed() == b_state.combat.rng.seed());
                frames += player.size();
                // The three paces: the same battle, fewer steps are told.
                std::array<std::string, 3> ends;
                for (std::size_t pace = 0; pace < told.size(); ++pace) {
                    sim::TacticalState state = plain;
                    state.super_fast = pace == 2 ? 1 : 0;
                    sim::TacticalBattle one(state, classic().combat, classic().tactical, file->pictures,
                                            {.explosion_draws = draws, .screen_independent_rules = true});
                    one.show_half_pace(pace == 1);
                    one.on_event(
                        [&](const sim::TacticalEvent& e, const sim::TacticalState&) { ++told.at(pace)[e.kind]; });
                    sim::TacticalTestAccess::fire_ship(one, ship, target);
                    sim::TacticalTestAccess::move_stacks(one, side);
                    state.super_fast = 0;
                    ends.at(pace) = sim::format_tactical_state(state, file->pictures);
                }
                CHECK(ends[1] == ends[0]);
                CHECK(ends[2] == ends[0]);
            }
        }
    }
    for (const Kind k : {Kind::stacks_step, Kind::blast_step}) {
        INFO("kind " << static_cast<int>(k) << ": " << told[0][k] << ", " << told[1][k] << ", " << told[2][k]);
        CHECK(told[1][k] < told[0][k]);
        CHECK(told[2][k] < told[1][k]);
    }
    CHECK(frames > 100);
    for (const Kind k : {Kind::launch, Kind::stacks_step, Kind::stack_hit, Kind::break_up}) {
        INFO("kind " << static_cast<int>(k));
        CHECK(seen[k] > 0);
    }
}

// The still picture of a flight stays the stored screen (0x3ee0f, 0x124dec): until the screen is made again every
// picture with stacks draws all ships over the ones of that moment.
TEST_CASE("tactical screen: after a computer's flight pictures are drawn over its still one (#252)", "[ui][tactical]") {
    using Kind = sim::TacticalEvent::Kind;
    const auto file = sim::parse_tactical_state(sim::tactical_cases::kBattles[0].state);
    REQUIRE(file.has_value());
    const sim::TacticalState& s = file->state;
    ui::TacticalPlayer player([](const sim::TacticalState& state) { return ui::tactical_setup_at(state, 0, {}); });
    player.enable(true);
    const auto last_under = [&](const sim::TacticalEvent& event) {
        while (!player.empty()) {
            player.pop();
        }
        player.record(event, s);
        REQUIRE_FALSE(player.empty());
        return player.front().under != nullptr;
    };
    const sim::TacticalEvent step{.kind = Kind::stacks_step, .visible = true};
    const sim::TacticalEvent drawn{.kind = Kind::drawn, .ship = 1};
    player.record({.kind = Kind::panel, .ship = 1}, s);
    CHECK_FALSE(last_under(step));
    player.record({.kind = Kind::flight_begin, .ship = 1, .computer = true}, s);
    player.record({.kind = Kind::flight_end, .ship = 1, .computer = true}, s);
    CHECK(last_under(step));
    CHECK(last_under(drawn));
    player.record({.kind = Kind::panel, .ship = 1}, s);
    CHECK_FALSE(last_under(drawn));
    CHECK_FALSE(last_under(step));
}

TEST_CASE("tactical screen: the stacks aimed at a turning ship stay in the picture below it (#252)", "[ui][tactical]") {
    const auto file = sim::parse_tactical_state(sim::tactical_cases::kBattles[0].state);
    REQUIRE(file.has_value());
    sim::TacticalState s = file->state;
    for (const int current : {1, 2}) {
        s.current = current;
        ui::TacticalPlayer player([](const sim::TacticalState& state) { return ui::tactical_setup_at(state, 0, {}); });
        player.enable(true);
        player.record({.kind = sim::TacticalEvent::Kind::turn_step, .ship = 1, .facing = 1, .from = 0}, s);
        REQUIRE_FALSE(player.empty());
        CHECK(player.front().scene->setup.hidden == 1);
        CHECK_FALSE(player.front().scene->setup.stacks_apart);  // only a flight's still picture leaves them out
    }
}

TEST_CASE("tactical screen: volleys and turns after a flight start with its still picture (#252)", "[ui][tactical]") {
    using Kind = sim::TacticalEvent::Kind;
    const auto file = sim::parse_tactical_state(sim::tactical_cases::kBattles[0].state);
    REQUIRE(file.has_value());
    const sim::TacticalState& s = file->state;
    const sim::TacticalEvent volley{.kind = Kind::volley,
                                    .ship = 1,
                                    .target = 2,
                                    .x = 100,
                                    .y = 100,
                                    .x2 = 300,
                                    .y2 = 100,
                                    .shots = {{.weapon = 3, .count = 1, .damage = 7, .hull_hit = true}}};
    const sim::TacticalEvent turn{.kind = Kind::turn_step, .ship = 1, .computer = true, .facing = 1, .from = 0};
    for (const sim::TacticalEvent& event : {volley, turn}) {
        for (const bool flown : {false, true}) {
            ui::TacticalPlayer player(
                [](const sim::TacticalState& state) { return ui::tactical_setup_at(state, 0, {}); });
            player.enable(true);
            player.record({.kind = Kind::panel, .ship = 1}, s);
            if (flown) {
                player.record({.kind = Kind::flight_begin, .ship = 1, .computer = true}, s);
                player.record({.kind = Kind::flight_end, .ship = 1, .computer = true}, s);
            }
            player.record(event, s);
            REQUIRE_FALSE(player.empty());
            while (!player.empty()) {
                CHECK((player.front().under != nullptr) == flown);
                player.pop();
            }
        }
    }
}

// The units a beam has hit are gone from the next picture on (0xa8f5d).
TEST_CASE("tactical screen: a stack that beams have destroyed does not outlast the hit (#252)", "[ui][tactical]") {
    constexpr int kFighter = 0x1C;
    const auto file = sim::parse_tactical_state(sim::tactical_cases::kBattles[0].state);
    REQUIRE(file.has_value());
    sim::TacticalState s = file->state;
    s.combat.stacks.w16(0, sim::mf::weapon, kFighter);
    s.combat.stacks.w16(0, sim::mf::count, 4);
    for (const int killed : {3, 4}) {
        ui::TacticalPlayer player([](const sim::TacticalState& state) { return ui::tactical_setup_at(state, 0, {}); });
        player.enable(true);
        player.record({.kind = sim::TacticalEvent::Kind::volley,
                       .ship = 1,
                       .target = 0,
                       .at_stack = true,
                       .x = 100,
                       .y = 100,
                       .x2 = 300,
                       .y2 = 100,
                       .shots = {{.weapon = 3, .count = 1, .damage = killed, .hull_hit = true}}},
                      s);
        REQUIRE(player.size() > 9);
        const auto units = [&] {
            const sim::RecordTable& K = player.front().scene->state.combat.stacks;
            return K.i16(0, sim::mf::weapon) == 0 ? 0 : static_cast<int>(K.i16(0, sim::mf::count));
        };
        int before = 0;
        while (!player.empty() && units() == 4) {
            ++before;
            player.pop();
        }
        CAPTURE(killed);
        CHECK(before > 1);  // also in the picture of the hit
        REQUIRE_FALSE(player.empty());
        while (!player.empty()) {
            CHECK(units() == 4 - killed);
            player.pop();
        }
        CHECK(s.combat.stacks.i16(0, sim::mf::count) == 4);
    }
}

TEST_CASE("tactical screen: lasting web damage rises as numbers without a shield (#252)", "[ui][tactical]") {
    using Kind = sim::TacticalEvent::Kind;
    const auto file = sim::parse_tactical_state(sim::tactical_cases::kBattles[0].state);
    REQUIRE(file.has_value());
    for (const Kind kind : {Kind::web_hit, Kind::stack_hit}) {
        ui::TacticalPlayer player([](const sim::TacticalState& state) { return ui::tactical_setup_at(state, 0, {}); });
        player.enable(true);
        player.record({.kind = kind, .ship = 1, .target = 1, .x = 200, .y = 200, .damage = 5, .absorbed = 80},
                      file->state);
        if (kind == Kind::web_hit) {
            CHECK(player.size() == 9);
        }
        bool shield = false, number = false;
        while (!player.empty()) {
            REQUIRE(player.front().beams.has_value());
            for (const ui::TacticalBeamOp& op : player.front().beams->ops) {
                shield = shield || op.kind == ui::TacticalBeamOp::Kind::shield;
                number = number || op.kind == ui::TacticalBeamOp::Kind::number;
            }
            player.pop();
        }
        CHECK(number);
        CHECK(shield == (kind == Kind::stack_hit));
    }
}

TEST_CASE("tactical screen: the colours of the last beams stay for the pictures after them (#252)", "[ui][tactical]") {
    using Kind = sim::TacticalEvent::Kind;
    const auto file = sim::parse_tactical_state(sim::tactical_cases::kBattles[0].state);
    REQUIRE(file.has_value());
    auto art = std::make_shared<ui::TacticalBeamArt>();
    art->first_colours.fill({1, 2, 3});
    art->colours.assign(256, {40, 0, 0});
    ui::TacticalPlayer player([](const sim::TacticalState& state) { return ui::tactical_setup_at(state, 0, {}); });
    player.enable(true);
    player.set_beam_art(art);
    player.record({.kind = Kind::panel, .ship = 1}, file->state);
    const auto after = [&] {
        while (!player.empty()) {
            player.pop();
        }
        player.record({.kind = Kind::drawn, .ship = 1}, file->state);
        REQUIRE_FALSE(player.empty());
        REQUIRE(player.front().beams.has_value());
        CHECK(player.front().beams->ops.empty());
        return player.front().beams->colours;
    };
    CHECK(after() == art->first_colours);
    player.record({.kind = Kind::volley,
                   .ship = 1,
                   .target = 2,
                   .x = 100,
                   .y = 100,
                   .x2 = 300,
                   .y2 = 100,
                   .shots = {{.weapon = 3, .count = 1, .damage = 7, .hull_hit = true}}},
                  file->state);
    const auto last = player.colours();
    CHECK(last != art->first_colours);
    CHECK(after() == last);
}

// Seen in the running original (2026-12-24): the second battle of a run goes on with the field's pictures.
TEST_CASE("tactical screen: the field that catches missiles runs on into the next battle (#252)", "[ui][tactical]") {
    using Kind = sim::TacticalEvent::Kind;
    const auto file = sim::parse_tactical_state(sim::tactical_cases::kBattles[0].state);
    REQUIRE(file.has_value());
    auto art = std::make_shared<ui::TacticalEffectArt>();
    art->pictures[0].resize(7);  // the field's entry has seven pictures
    std::vector<int> first;
    for (int battle = 0; battle < 2; ++battle) {
        ui::TacticalPlayer player([](const sim::TacticalState& state) { return ui::tactical_setup_at(state, 0, {}); });
        player.set_effect_art(art);
        player.record({.kind = Kind::stack_field, .ship = 1, .x = 200, .y = 200}, file->state);
        REQUIRE(player.size() == 15);
        first.push_back(player.front().ops.back().frame);
    }
    CHECK(first == std::vector<int>{0, 1});
}

// The line of a transporter that sets the bombs down: old lists, the ship a tick ahead (recording of 2026-12-24).
TEST_CASE("tactical screen: bombs set down by a transporter come after a line of eight pictures (#252)",
          "[ui][tactical]") {
    using Kind = sim::TacticalEvent::Kind;
    const auto file = sim::parse_tactical_state(sim::tactical_cases::kBattles[0].state);
    REQUIRE(file.has_value());
    ui::TacticalPlayer player([](const sim::TacticalState& state) { return ui::tactical_setup_at(state, 0, {}); });
    player.record({.kind = Kind::panel, .ship = 1}, file->state);
    while (!player.empty()) {
        player.pop();
    }
    sim::TacticalEvent bombs{.kind = Kind::bombs, .ship = 1, .x = 600, .y = 200, .x2 = 200, .y2 = 200, .damage = 5};
    bombs.at_stack = true;
    player.record(bombs, file->state);
    int lines = 0;
    std::shared_ptr<const ui::TacticalScene> panel;
    while (!player.empty()) {
        const ui::TacticalFrame& f = player.front();
        const bool line = !f.ops.empty() && f.ops.front().kind == ui::TacticalEffectOp::Kind::line;
        if (line) {
            CHECK(f.ops_tick == f.tick + 1);
            CHECK((lines == 0 || f.panel == panel));
            panel = f.panel;
            ++lines;
        }
        player.pop();
    }
    CHECK(lines == 8);
}

// Ships without a drive turn at the start of a round, in nobody's turn: the panel is the one made before.
TEST_CASE("tactical screen: a turn without an order leaves the panel alone (#252)", "[ui][tactical]") {
    using Kind = sim::TacticalEvent::Kind;
    const auto file = sim::parse_tactical_state(sim::tactical_cases::kBattles[0].state);
    REQUIRE(file.has_value());
    ui::TacticalPlayer player([](const sim::TacticalState& state) { return ui::tactical_setup_at(state, 0, {}); });
    player.enable(true);
    player.record({.kind = Kind::panel, .ship = 1}, file->state);
    player.record({.kind = Kind::turn_step, .ship = 1, .facing = 1, .from = 0}, file->state);
    REQUIRE_FALSE(player.empty());
    CHECK(player.front().panel != nullptr);
}

TEST_CASE("tactical screen: a monster that takes a ship says so in a box (#252)", "[ui][tactical]") {
    using Kind = sim::TacticalEvent::Kind;
    const auto file = sim::parse_tactical_state(sim::tactical_cases::kBattles[0].state);
    REQUIRE(file.has_value());
    ui::TacticalPlayer player([](const sim::TacticalState& state) { return ui::tactical_setup_at(state, 0, {}); });
    player.enable(true);
    player.record({.kind = Kind::control, .ship = 2, .target = 1}, file->state);
    REQUIRE(player.size() == 1);
    REQUIRE(player.front().boarding != nullptr);
    CHECK(player.front().boarding->control);
}

// A fight without orders shows the original's box for three seconds only (#1600).
TEST_CASE("tactical screen: with messages that wait the result of a boarding stays for a click",
          "[ui][tactical][access]") {
    using Kind = sim::TacticalEvent::Kind;
    const auto file = sim::parse_tactical_state(sim::tactical_cases::kBattles[0].state);
    REQUIRE(file.has_value());
    sim::TacticalEvent event{.kind = Kind::boarding, .ship = 2, .target = 1};
    event.boarding.wait = false;
    const auto boxes = [&](ui::TacticalPlayer& player) {
        player.enable(true);
        player.record(event, file->state);
        REQUIRE(player.size() == 1);
        return player.open_boxes();
    };
    const auto setup = [](const sim::TacticalState& state) { return ui::tactical_setup_at(state, 0, {}); };
    ui::TacticalPlayer original(setup);
    CHECK(boxes(original) == 0);
    CHECK(original.front().wait > 0);
    // Saved with the switch on (one box waits), loaded with it off: no box, and the battle goes on.
    original.keep_boxes(1);
    CHECK(original.empty());
    ui::set_access_look({.messages_stay = true});
    ui::TacticalPlayer waits(setup);
    CHECK(boxes(waits) == 1);
    CHECK(waits.front().wait == 0);
    waits.keep_boxes(0);  // saved with it off, loaded with it on: the box had gone already
    CHECK(waits.empty());
    ui::set_access_look({});
}

// 0x33f60: a picture for every 6 pixels of the way, then the explosion with the number over it.
TEST_CASE("tactical screen: bombs fall on the planet and the damage rises (#252)", "[ui][tactical]") {
    using Kind = sim::TacticalEvent::Kind;
    constexpr int kNumberPictures = 9;
    const auto file = sim::parse_tactical_state(sim::tactical_cases::kBattles[0].state);
    REQUIRE(file.has_value());
    for (const bool people : {false, true}) {
        for (const bool transporter : {false, true}) {
            CAPTURE(people, transporter);
            ui::TacticalPlayer player(
                [](const sim::TacticalState& state) { return ui::tactical_setup_at(state, 0, {}); });
            player.enable(true);
            player.record({.kind = Kind::bombs,
                           .ship = 1,
                           .target = 0,
                           .at_stack = transporter,
                           .x = 400,
                           .y = 300,
                           .x2 = 160,
                           .y2 = 300,
                           .centre2 = 40,
                           .weapon = 21,
                           .damage = 35,
                           .roll = people ? 1 : 0},
                          file->state);
            std::size_t numbers = 0, beams = 0, falling = 0, sounds = 0;
            while (!player.empty()) {
                const ui::TacticalFrame& f = player.front();
                CHECK(f.under != nullptr);
                REQUIRE(f.beams.has_value());
                for (const ui::TacticalBeamOp& op : f.beams->ops) {
                    CHECK(op.kind == ui::TacticalBeamOp::Kind::number);
                    CHECK(op.killed == people);
                    CHECK(op.value == 35);
                    ++numbers;
                }
                for (const ui::TacticalEffectOp& op : f.ops) {
                    beams += op.kind == ui::TacticalEffectOp::Kind::line ? 1 : 0;
                    if (op.entry >= ui::kBombPictures) {
                        ++falling;
                        CHECK((op.entry >= ui::kBombPictures + 16) == people);
                    }
                }
                sounds += static_cast<std::size_t>(std::ranges::count_if(f.effects, [](const audio::EffectOrder& o) {
                    return o.effect == audio::Effect::explosion_small && o.kind == audio::EffectOrder::Kind::play;
                }));
                player.pop();
            }
            CHECK(numbers == kNumberPictures);
            CHECK(sounds == 1);
            CHECK(beams == (transporter ? 8 : 0));
            if (transporter) {
                CHECK(falling > 0);
                CHECK(falling < 240 / 6);
            } else {
                CHECK(falling == 240 / 6);
            }
        }
    }
}

// A stack that reaches a ship while it turns on the spot: the ship is drawn apart, with the panel as last made.
TEST_CASE("tactical screen: a stack can hit a ship in the middle of its turn (#252)", "[ui][tactical]") {
    using Kind = sim::TacticalEvent::Kind;
    const auto file = sim::parse_tactical_state(sim::tactical_cases::kBattles[0].state);
    REQUIRE(file.has_value());
    const sim::TacticalEvent hit{
        .kind = Kind::stack_hit, .ship = 1, .target = 1, .x = 200, .y = 200, .damage = 5, .absorbed = 0};
    for (const bool turning : {false, true}) {
        CAPTURE(turning);
        ui::TacticalPlayer player([](const sim::TacticalState& state) { return ui::tactical_setup_at(state, 0, {}); });
        player.enable(true);
        player.record({.kind = Kind::panel, .ship = 1}, file->state);
        player.record({.kind = Kind::turn_step, .ship = 1, .computer = true, .facing = 1, .from = 0}, file->state);
        if (!turning) {
            player.record({.kind = Kind::drawn, .ship = 1}, file->state);
        }
        while (!player.empty()) {
            player.pop();
        }
        player.record(hit, file->state);
        REQUIRE_FALSE(player.empty());
        CHECK((player.front().mover.slot == 1) == turning);
        CHECK((player.front().scene->setup.hidden == 1) == turning);
    }
}

// A blast of a ship that the last blast has destroyed lies over the map of that one until the screen is made anew.
TEST_CASE("tactical screen: a second blast is drawn over the map of the first (#252)", "[ui][tactical]") {
    using Kind = sim::TacticalEvent::Kind;
    const auto file = sim::parse_tactical_state(sim::tactical_cases::kBattles[0].state);
    REQUIRE(file.has_value());
    for (const bool made_anew : {false, true}) {
        CAPTURE(made_anew);
        ui::TacticalPlayer player([](const sim::TacticalState& state) { return ui::tactical_setup_at(state, 0, {}); });
        player.enable(true);
        const auto blast = [&](int ship) {
            const std::vector<sim::TacticalHarm> harm{{.ship = 2, .damage = 4}};
            player.record({.kind = Kind::blast, .ship = ship, .x = 200, .y = 200, .sphere = 100, .harm = harm},
                          file->state);
            player.record({.kind = Kind::blast_step, .ship = ship, .frame = 0}, file->state);
            const auto scene = player.empty() ? nullptr : player.front().scene;
            player.record({.kind = Kind::blast_harm, .ship = ship, .harm = harm}, file->state);
            while (!player.empty()) {
                player.pop();
            }
            return scene;
        };
        const auto first = blast(1);
        REQUIRE(first != nullptr);
        CHECK(first->below == nullptr);
        if (made_anew) {
            player.record({.kind = Kind::panel, .ship = 1}, file->state);
        }
        const auto second = blast(2);
        REQUIRE(second != nullptr);
        CHECK((second->below != nullptr) == !made_anew);
    }
}

// The radar of the panel keeps the stacks of the moment it was made while the stacks fly.
TEST_CASE("tactical screen: stacks in flight do not move on the panel's radar (#252)", "[ui][tactical]") {
    using Kind = sim::TacticalEvent::Kind;
    constexpr int kMissile = 14;
    const auto file = sim::parse_tactical_state(sim::tactical_cases::kBattles[0].state);
    REQUIRE(file.has_value());
    sim::TacticalState s = file->state;
    ui::TacticalPlayer player([](const sim::TacticalState& state) { return ui::tactical_setup_at(state, 0, {}); });
    player.enable(true);
    player.record({.kind = Kind::panel, .ship = 1}, s);
    const int before = s.combat.stacks.i16(0, sim::mf::weapon);
    REQUIRE(before != kMissile);
    s.combat.stacks.w16(0, sim::mf::weapon, kMissile);  // launched since
    player.record({.kind = Kind::stacks_begin, .visible = true}, s);
    while (!player.empty()) {
        player.pop();
    }
    player.record({.kind = Kind::stacks_step, .visible = true}, s);
    REQUIRE_FALSE(player.empty());
    REQUIRE(player.front().panel != nullptr);
    CHECK(player.front().panel->state.combat.stacks.i16(0, sim::mf::weapon) == before);
    CHECK(player.front().scene->state.combat.stacks.i16(0, sim::mf::weapon) == kMissile);
}

// After the point defence of the current ship the lists of the panel are drawn again before the fighters shoot, the
// portrait and its bars are not (word 0x1918f4).
TEST_CASE("tactical screen: the lists lose a weapon before the fighters' next shots (#252)", "[ui][tactical]") {
    using Kind = sim::TacticalEvent::Kind;
    const auto file = sim::parse_tactical_state(sim::tactical_cases::kBattles[0].state);
    REQUIRE(file.has_value());
    const int slot = sim::sf::weapon(0, sim::sf::w_count);
    for (const bool answered : {false, true}) {
        CAPTURE(answered);
        sim::TacticalState s = file->state;
        s.current = 1;
        s.combat.stacks.w16(0, sim::mf::weapon, 0x1C);
        s.combat.stacks.w16(0, sim::mf::count, 4);
        s.combat.ships.w8(1, slot, 7);
        ui::TacticalPlayer player([](const sim::TacticalState& state) { return ui::tactical_setup_at(state, 0, {}); });
        player.enable(true);
        player.record({.kind = Kind::panel, .ship = 1}, s);
        player.record({.kind = Kind::stacks_begin, .visible = true}, s);
        if (answered) {
            player.record({.kind = Kind::fire_begin, .ship = 1, .target = 0, .at_stack = true, .answer = true}, s);
            player.record({.kind = Kind::volley,
                           .ship = 1,
                           .target = 0,
                           .at_stack = true,
                           .x = 100,
                           .y = 100,
                           .x2 = 300,
                           .y2 = 100,
                           .shots = {{.weapon = 3, .count = 1, .damage = 1, .hull_hit = true}}},
                          s);
        }
        while (!player.empty()) {
            player.pop();
        }
        s.combat.ships.w8(1, slot, 2);
        player.record({.kind = Kind::fighter_attack,
                       .ship = 1,
                       .target = 0,
                       .x = 300,
                       .y = 100,
                       .x2 = 100,
                       .y2 = 100,
                       .weapon = 3},
                      s);
        REQUIRE_FALSE(player.empty());
        REQUIRE(player.front().panel != nullptr);
        CHECK(player.front().panel->state.combat.ships.u8(1, slot) == 7);  // drawn on the page behind
        player.pop();
        REQUIRE_FALSE(player.empty());
        REQUIRE(player.front().panel != nullptr);
        CHECK(player.front().panel->state.combat.ships.u8(1, slot) == (answered ? 2 : 7));
    }
}

// The sounds in the player's frames, up to and including the last picture.
static std::vector<audio::EffectOrder> sounds_in(ui::TacticalPlayer& player) {
    std::vector<audio::EffectOrder> out;
    while (!player.empty()) {
        std::ranges::copy(player.front().effects, std::back_inserter(out));
        player.pop();
    }
    return out;
}

TEST_CASE("tactical screen: a device leaves one closing fade after its last picture (#2670)", "[ui][tactical]") {
    using Kind = sim::TacticalEvent::Kind;
    using audio::Effect;
    const auto file = sim::parse_tactical_state(sim::tactical_cases::kBattles[0].state);
    REQUIRE(file.has_value());
    ui::TacticalPlayer player([](const sim::TacticalState& s) { return ui::tactical_setup_at(s, 0, {}); });
    const auto check = [&](Kind kind, Effect effect, int weapon = 0) {
        INFO(audio::effect_name(effect) << " weapon " << weapon);
        player.record({.kind = kind,
                       .ship = 1,
                       .target = 2,
                       .x = 100,
                       .y = 120,
                       .x2 = 500,
                       .y2 = 240,
                       .centre = 20,
                       .centre2 = 30,
                       .weapon = weapon,
                       .damage = 5,
                       .roll = 5},
                      file->state);
        const auto heard = sounds_in(player);
        REQUIRE(std::ranges::any_of(heard, [effect](const audio::EffectOrder& order) {
            return order.effect == effect && order.kind == audio::EffectOrder::Kind::play;
        }));
        const auto fades = player.take_fades();
        REQUIRE(fades.size() == 1);
        CHECK(fades.front().kind == audio::EffectOrder::Kind::fade);
        CHECK(fades.front().effect == effect);
        CHECK(player.take_fades().empty());
    };
    check(Kind::teleport, Effect::teleport);
    check(Kind::cloak, Effect::device_10);
    check(Kind::stack_field, Effect::field_4);
    check(Kind::bombs, Effect::explosion_small);
    constexpr int kSpinner = 0x22, kWeb = 0x23, kConverter = 0x26, kSecondWeb = 0x2D;
    check(Kind::device, Effect::device_10, sim::kWeaponFreeze);
    check(Kind::device, Effect::device_3, kSpinner);
    check(Kind::device, Effect::device_68, kWeb);
    check(Kind::device, Effect::device_68, kSecondWeb);
    check(Kind::device, Effect::device_10, sim::kWeaponVortex);
    check(Kind::device, Effect::blast_20, kConverter);

    // The slowing beam has no sound. A launch still waits for the picture that shows it.
    player.record({.kind = Kind::device, .ship = 1, .target = 2, .weapon = sim::kWeaponSlowing}, file->state);
    CHECK(sounds_in(player).empty());
    player.record({.kind = Kind::launch, .ship = 1, .weapon = 15}, file->state);
    CHECK(player.take_fades().empty());
    player.record({.kind = Kind::drawn, .ship = 1}, file->state);
    const auto launch = sounds_in(player);
    REQUIRE(launch.size() == 1);
    CHECK(launch.front().effect == Effect::missile_launch);
}

TEST_CASE("tactical screen: a sound comes from the ship that acts or from what it reaches (#1979)", "[ui][tactical]") {
    using Kind = sim::TacticalEvent::Kind;
    using audio::Effect;
    namespace sf = sim::sf;
    const auto file = sim::parse_tactical_state(sim::tactical_cases::kBattles[0].state);
    REQUIRE(file.has_value());
    sim::TacticalState state = file->state;
    ui::TacticalPlayer player([](const sim::TacticalState& s) { return ui::tactical_setup_at(s, 0, {}); });
    const auto spot_of = [&](const std::vector<audio::EffectOrder>& orders, Effect effect, int which = 0) {
        for (const audio::EffectOrder& o : orders) {
            if (o.effect == effect && o.kind == audio::EffectOrder::Kind::play && which-- == 0) {
                return o.spot;
            }
        }
        FAIL_CHECK("no such sound: " << audio::effect_name(effect));
        return std::optional<audio::EffectSpot>{};
    };
    using Spot = audio::EffectSpot;
    // Bombs: they go off on the planet; a transporter's line begins at the ship.
    sim::TacticalEvent bombs{.kind = Kind::bombs, .ship = 1, .x = 600, .y = 200, .x2 = 220, .y2 = 180, .damage = 5};
    bombs.at_stack = true;
    player.record(bombs, state);
    auto heard = sounds_in(player);
    CHECK(spot_of(heard, Effect::blast_20) == Spot{600, 200});
    CHECK(spot_of(heard, Effect::explosion_small) == Spot{220, 180});
    // A device: its beam at the ship, its work at the target.
    sim::TacticalEvent freeze{.kind = Kind::device,
                              .ship = 1,
                              .target = 2,
                              .x = 100,
                              .y = 120,
                              .x2 = 500,
                              .y2 = 240,
                              .centre = 20,
                              .centre2 = 30,
                              .weapon = sim::kWeaponFreeze};
    player.record(freeze, state);
    heard = sounds_in(player);
    CHECK(spot_of(heard, Effect::device_10) == Spot{120, 140});
    CHECK(spot_of(heard, Effect::device_10, 1) == Spot{530, 270});
    // A volley: the shot at the ship, the shield and the hull at the target.
    sim::TacticalEvent volley{.kind = Kind::volley,
                              .ship = 1,
                              .target = 2,
                              .x = 100,
                              .y = 120,
                              .x2 = 500,
                              .y2 = 240,
                              .centre = 20,
                              .centre2 = 20};
    volley.shots = {{.weapon = 2, .count = 1, .damage = 9, .absorbed = 4, .shield_hit = true, .hull_hit = true}};
    player.record(volley, state);
    heard = sounds_in(player);
    CHECK(spot_of(heard, Effect::beam_15) == Spot{120, 140});
    CHECK(spot_of(heard, Effect::beam_hit_shield) == Spot{520, 260});
    // A sound that waits for the next picture keeps its place when another ship brings that picture.
    sim::RecordTable& ships = state.combat.ships;
    ships.w8(1, sf::hull_class, 0);
    ships.w8(1, sf::grid_x, 7);
    ships.w8(1, sf::grid_y, 5);
    player.record({.kind = Kind::launch, .ship = 1, .weapon = 15}, state);
    player.record({.kind = Kind::cloak, .ship = 2, .roll = 1}, state);
    heard = sounds_in(player);
    CHECK(spot_of(heard, Effect::missile_launch) == Spot{150, 110});
    CHECK(spot_of(heard, Effect::device_10).has_value());
    // A ship that falls apart on its way does so where it is, not in the cell it left.
    player.record({.kind = Kind::break_up, .ship = 1, .x = 333, .y = 222, .roll = 2}, state);
    CHECK(spot_of(sounds_in(player), Effect::explosion_small) == Spot{343, 232});
    // A box has none.
    player.record({.kind = Kind::boarding, .ship = 1, .target = 2}, state);
    CHECK_FALSE(spot_of(sounds_in(player), Effect::boarding).has_value());
}

TEST_CASE("tactical screen: no sound tells where a cloaked ship is (#1979)", "[ui][tactical]") {
    using Kind = sim::TacticalEvent::Kind;
    namespace sf = sim::sf;
    const auto file = sim::parse_tactical_state(sim::tactical_cases::kBattles[0].state);
    REQUIRE(file.has_value());
    constexpr int kShip = 1;
    const int owner = file->state.combat.ships.u8(kShip, sf::owner);
    for (const bool cloaked : {false, true}) {
        for (const bool own : {false, true}) {
            CAPTURE(cloaked, own);
            sim::TacticalState state = file->state;
            state.combat.ships.w8(kShip, sf::cloak_state, cloaked ? 4 : 0);
            const int viewer = own ? owner : owner + 1;
            ui::TacticalPlayer player(
                [viewer](const sim::TacticalState& s) { return ui::tactical_setup_at(s, viewer, {}); });
            player.record({.kind = Kind::flight_begin, .ship = kShip, .x = 200, .y = 200, .x2 = 400, .y2 = 200}, state);
            // The sound waits for a picture that another ship brings: its place does not become that one's.
            player.record({.kind = Kind::stack_field, .ship = 2, .x = 40, .y = 60}, state);
            const auto heard = sounds_in(player);
            REQUIRE_FALSE(heard.empty());
            REQUIRE(heard.front().effect == audio::Effect::engine_start);
            CHECK(heard.front().spot.has_value() == (!cloaked || own));
            if (heard.front().spot) {
                const int hull = state.combat.ships.u8(kShip, sf::hull_class);
                const int half = hull == 0 ? 10 : hull < 3 ? 20 : 30;
                CHECK(*heard.front().spot == audio::EffectSpot{200 + half, 200 + half});  // the middle of its picture
            }
        }
    }
}

TEST_CASE(
    "tactical screen: a whole battle is the same with places, and its sounds lie where the window shows them "
    "(#1979)",
    "[ui][tactical]") {
    // More sounds than places only for boxes; the end is that of the battle without anybody who listens.
    for (const std::int32_t canvas : {640, 1280}) {
        CAPTURE(canvas);
        const Played with = play(sim::tactical_cases::kBattles[0].state, true, false, canvas);
        const Played without = play(sim::tactical_cases::kBattles[0].state, false, false, canvas);
        CHECK(with.state == without.state);
        CHECK(with.places > 0);
        CHECK(with.places <= with.sounds);
        CHECK(with.strange == 0);
    }
}

TEST_CASE("tactical screen: a beam that is thrown back sounds the other way round, and never tells a secret (#1979)",
          "[ui][tactical]") {
    using audio::Effect;
    namespace sf = sim::sf;
    const auto file = sim::parse_tactical_state(sim::tactical_cases::kBattles[0].state);
    REQUIRE(file.has_value());
    sim::TacticalEvent volley{.kind = sim::TacticalEvent::Kind::volley,
                              .ship = 1,
                              .target = 2,
                              .x = 100,
                              .y = 200,
                              .x2 = 400,
                              .y2 = 200,
                              .centre = 20,
                              .centre2 = 30};
    volley.shots = {
        {.weapon = 3, .count = 1},
        {.weapon = 3, .count = 1, .damage = 9, .absorbed = 5, .shield_hit = true, .hull_hit = true, .reflected = true}};
    const audio::EffectSpot shooter{120, 220};
    const audio::EffectSpot field{430, 230};
    const int owner = file->state.combat.ships.u8(1, sf::owner);
    for (const bool cloaked : {false, true}) {
        CAPTURE(cloaked);
        sim::TacticalState state = file->state;
        state.combat.ships.w8(1, sf::cloak_state, cloaked ? 4 : 0);
        ui::TacticalPlayer player(
            [owner](const sim::TacticalState& s) { return ui::tactical_setup_at(s, owner + 1, {}); });
        player.record(volley, state);
        std::vector<audio::EffectSpot> shots;
        std::vector<audio::EffectSpot> hits;
        for (const audio::EffectOrder& o : sounds_in(player)) {
            if (o.kind != audio::EffectOrder::Kind::play) {
                continue;
            }
            CHECK(o.spot.has_value() == !cloaked);
            if (o.spot) {
                (ui::at_the_target(o.effect) ? hits : shots).push_back(*o.spot);
            }
        }
        if (!cloaked) {
            CHECK(shots == std::vector{shooter, field});
            REQUIRE_FALSE(hits.empty());
            CHECK(std::ranges::all_of(hits, [&](const audio::EffectSpot& s) { return s == shooter; }));
        }
    }
}

TEST_CASE("tactical screen: a ship that comes out of its cloak is heard where it appears (#1979)", "[ui][tactical]") {
    namespace sf = sim::sf;
    const auto file = sim::parse_tactical_state(sim::tactical_cases::kBattles[0].state);
    REQUIRE(file.has_value());
    sim::TacticalState state = file->state;
    state.combat.ships.w8(1, sf::cloak_state, 4);
    const int viewer = state.combat.ships.u8(1, sf::owner) + 1;
    ui::TacticalPlayer player([viewer](const sim::TacticalState& s) { return ui::tactical_setup_at(s, viewer, {}); });
    player.record({.kind = sim::TacticalEvent::Kind::cloak, .ship = 1, .roll = 5}, state);
    const auto heard = sounds_in(player);
    REQUIRE_FALSE(heard.empty());
    CHECK(heard.front().effect == audio::Effect::device_10);
    CHECK(heard.front().spot.has_value());
    // Outside the picture nothing is seen of it, and nothing is heard.
    player.record({.kind = sim::TacticalEvent::Kind::cloak, .ship = 1, .visible = false, .roll = 5}, state);
    CHECK(sounds_in(player).empty());
}

TEST_CASE("tactical screen: what a planet launches comes from its middle, by its size (#1979)", "[ui][tactical]") {
    namespace sf = sim::sf;
    const auto file = sim::parse_tactical_state(sim::tactical_cases::kBattles[0].state);
    REQUIRE(file.has_value());
    sim::TacticalState state = file->state;
    state.combat.ships.w8(0, sf::grid_x, 10);
    state.combat.ships.w8(0, sf::grid_y, 5);
    constexpr std::array<int, 5> kMiddle{30, 40, 60, 70, 80};  // as the rules count it
    for (int size = 0; size < 5; ++size) {
        CAPTURE(size);
        ui::TacticalPlayer player([size](const sim::TacticalState& s) {
            ui::TacticalSetup setup = ui::tactical_setup_at(s, 0, {});
            setup.planet_size = size;
            return setup;
        });
        player.record({.kind = sim::TacticalEvent::Kind::launch, .ship = 0, .weapon = 15}, state);
        player.record({.kind = sim::TacticalEvent::Kind::stack_field, .ship = 1, .x = 40, .y = 60}, state);
        const auto heard = sounds_in(player);
        REQUIRE_FALSE(heard.empty());
        REQUIRE(heard.front().spot);
        const int half = kMiddle.at(static_cast<std::size_t>(size));
        CHECK(*heard.front().spot == audio::EffectSpot{200 + half, 100 + half});
    }
}

TEST_CASE("tactical panel: the tabs are lit through the battle's first ship turn, then as the word says (#1781)",
          "[ui][tactical]") {
    using Kind = sim::TacticalEvent::Kind;
    const auto file = sim::parse_tactical_state(sim::tactical_cases::kBattles[0].state);
    REQUIRE(file.has_value());
    sim::TacticalState s = file->state;
    s.round = 0;
    s.current = 1;
    ui::TacticalPlayer player([](const sim::TacticalState& state) { return ui::tactical_setup_at(state, 0, {}); });
    player.enable(true);
    const auto drawn = [&] {
        while (!player.empty()) {
            player.pop();
        }
        player.record({.kind = Kind::drawn, .ship = s.current, .computer = true}, s);
        REQUIRE_FALSE(player.empty());
        return player.front().first_turn;
    };
    player.record({.kind = Kind::panel, .ship = 1}, s);
    CHECK_FALSE(drawn());  // the battle's first picture is older than the buttons
    CHECK(drawn());
    player.record({.kind = Kind::panel, .ship = 1}, s);  // the screen made again, the same ship
    CHECK(drawn());
    s.current = 2;
    player.record({.kind = Kind::panel, .ship = 2}, s);
    CHECK_FALSE(drawn());
    s.current = 1;  // the first ship again, in a later turn
    player.record({.kind = Kind::panel, .ship = 1}, s);
    CHECK_FALSE(drawn());

    // A battle that goes on after loading, still in its first round: this panel is not that of the first ship turn.
    ui::TacticalPlayer loaded([](const sim::TacticalState& state) { return ui::tactical_setup_at(state, 0, {}); });
    loaded.enable(true);
    loaded.goes_on();
    loaded.record({.kind = Kind::panel, .ship = 1}, s);
    for (int k = 0; k < 2; ++k) {
        while (!loaded.empty()) {
            loaded.pop();
        }
        loaded.record({.kind = Kind::drawn, .ship = 1, .computer = true}, s);
        REQUIRE_FALSE(loaded.empty());
        CHECK_FALSE(loaded.front().first_turn);
    }
}
