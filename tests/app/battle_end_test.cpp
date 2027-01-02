// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A game saved between the end of a battle and the next window (#1118): the battle is decided, its last flights are
// still shown. Loading goes on right after it, also with a save of an older program, whose record has no checksum for
// that moment. And a game saved again before its waiting turn has been played on (#1182): nothing of the turn is lost.
// Made-up games, ships and pictures; the program's own screens play them.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../new_game_input.hpp"
#include "../test_tmp.hpp"
#include "../ui/galaxy_fixture.hpp"
#include "battle_play.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/game_menu.hpp"
#include "openmoo2/app/last_save.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/save/remake_save.hpp"
#include "openmoo2/save/save_with_sidecar.hpp"
#include "openmoo2/save/seats.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/mission.hpp"
#include "openmoo2/sim/turn.hpp"
#include "openmoo2/ui/battle_dialogs.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/tactical_screen.hpp"
#include "save_differences.hpp"

using namespace openmoo2;
using namespace openmoo2::test;
using Order = sim::CampaignOrderKind;
namespace fs = std::filesystem;

namespace {

// ---- pictures ------------------------------------------------------------------------------------------------------

// An archive of equal small pictures: many frames, and a palette part from colour `first` on.
Bytes pictures(std::size_t count, std::int16_t first) {
    const PartSpec part{.start = first, .colours = std::vector<std::array<std::uint8_t, 3>>(32, {20, 30, 40})};
    std::vector<Bytes> frames;
    for (std::uint8_t f = 0; f < 24; ++f) {
        frames.push_back(RleFrame(0).run(0, Bytes(4, static_cast<std::uint8_t>(first + f))).done());
    }
    return make_lbx(std::vector<Bytes>(count, make_picture(4, 1, frames, 0, 0, 0, part)));
}

// The galaxy map's folder and everything a battle's screen loads.
fs::path battle_data(const std::string& name) {
    constexpr std::int16_t kShipColours = 32, kBeamColours = 144;
    const fs::path dir = make_galaxy_data(name);
    std::vector<Bytes> fonts(16, make_palette_entry());
    fonts[0] = make_galaxy_font_entry();
    write_galaxy_file(dir / "FONTS.LBX", make_lbx(fonts));
    for (const auto& [file, count] : {std::pair<const char*, std::size_t>{"COMBAT.LBX", 100},
                                      {"CMBTPLNT.LBX", 70},
                                      {"CMBTMISL.LBX", 200},
                                      {"CMBTFGTR.LBX", 100},
                                      {"CMBTSFX.LBX", 300},
                                      {"SPHERSFX.LBX", 4},
                                      {"BEAMS.LBX", 160},
                                      {"WARNING.LBX", 1},
                                      {"CONFIRM.LBX", 4},
                                      {"TEXTBOX.LBX", 4},
                                      {"MULTIGM.LBX", 300},
                                      {"MAINPUPS.LBX", 100},
                                      {"COLONY2.LBX", 60},
                                      {"RACEICON.LBX", 200}}) {
        write_galaxy_file(dir / file, pictures(count, kBeamColours));
    }
    write_galaxy_file(dir / "CMBTSHP.LBX", pictures(360, kShipColours));
    write_galaxy_file(dir / "FIREPTS.LBX", make_lbx({Bytes(4 + 8 * 0x310, 0)}));
    for (const char* messages : {"KENTEXT.LBX", "KENTEXT1.LBX"}) {  // six languages, 80 messages each
        write_galaxy_file(dir / messages, make_lbx(std::vector<Bytes>(480, make_table(1, 200, ""))));
    }
    return dir;
}

// The folder of the saves: the program never writes into one that holds game data.
fs::path save_folder(const std::string& name) {
    const fs::path dir = unique_root(name + "-saves");
    fs::create_directories(dir);
    return dir;
}

// ---- games ---------------------------------------------------------------------------------------------------------

// A new game in which empire 0 has a warship at a star far from everybody and empire 1 two ships that stay there; the
// two are at war. `weapon`: what the human's ship carries. `humans`: 2 = empire 1 is played at the same computer. The
// save is of a turn that has asked empire 0 whom to attack: loading it opens the battle.
fs::path battle_game(const fs::path& dir, std::uint8_t weapon, int humans = 1) {
    sim::NewGameSettings settings;
    settings.players = 2;
    settings.galaxy_size = 0;
    settings.tech_level = 1;
    settings.difficulty = 0;
    settings.tactical_combat = true;
    const std::vector<sim::HumanSetup> people{{.race = 5, .banner = 0}, {.race = 3, .banner = 1}};
    auto game = save::build_new_game_save(
        make_input(settings, 4711, plain_picks(), std::span{people}.first(static_cast<std::size_t>(humans))), "battle");
    REQUIRE(game.has_value());
    auto state = save::to_turn_state(*game, "battle");
    REQUIRE(state.has_value());
    state->hull_names = {"H0", "H1", "H2", "H3", "H4", "H5"};
    static const sim::TurnRules rules = [] {
        const auto file =
            content::load_rule_set(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
        REQUIRE(file.has_value());
        auto all = sim::TurnRules::from_rule_file(*file);
        REQUIRE(all.has_value());
        return *all;
    }();
    // The star without ships and colonies that is farthest from the first one with a colony.
    int star = -1, far = -1;
    const int home = state->planets.u8(state->colonies.i16(0, 2), 2);
    for (int k = 0; k < state->num_stars; ++k) {
        bool empty = state->stars.mask(k, 0x38) == 0;
        for (int i = 0; i < state->num_ships; ++i) {
            empty = empty && !(state->ships.u8(i, 0x64) == 0 && state->ships.i16(i, 0x65) == k);
        }
        const int dx = state->stars.i16(k, 0x0F) - state->stars.i16(home, 0x0F);
        const int dy = state->stars.i16(k, 0x11) - state->stars.i16(home, 0x11);
        if (empty && dx * dx + dy * dy > far) {
            far = dx * dx + dy * dy;
            star = k;
        }
    }
    REQUIRE(star >= 0);
    sim::Mission m;
    m.groups = 2;
    m.designs.resize(2);
    m.designs[0].hull = 2;
    m.designs[0].armour = 4;
    m.designs[0].shield = 3;
    m.designs[0].drive = 3;
    m.designs[0].weapons[0] = {.weapon = weapon, .count = 6, .arc = 16};
    m.designs[1].hull = 1;
    m.designs[1].armour = 2;
    m.designs[1].drive = 2;
    m.designs[1].weapons[0] = {.weapon = 3, .count = 2, .arc = 16};
    sim::MissionState mission = sim::start_mission(m, {});
    const auto order = [&](const sim::CampaignOrder& o) {
        const std::string refusal = sim::apply_campaign_order(*state, m, mission, o, nullptr, &rules);
        INFO(refusal);
        REQUIRE(refusal.empty());
    };
    order({.kind = Order::declare_war, .who = 0, .whom = 1});
    order({.kind = Order::create_ships,
           .who = 1,
           .star = star,
           .index = 0,
           .number = 1,
           .amount = 2,
           .hold = humans == 1});
    order({.kind = Order::create_ships, .who = 0, .star = star, .index = 1, .number = 0, .amount = 1});
    const auto error = save::apply_turn_state(*game, *state, "battle");
    REQUIRE_FALSE(error.has_value());
    if (humans > 1) {
        save::set_game_mode(*game, save::GameMode::hotseat);
        for (std::uint16_t empire = 0; empire < humans; ++empire) {
            save::set_turn_done(*game, empire, true);
        }
    }
    const fs::path path = dir / "BATTLE.omsave";
    save::Sidecar sidecar;
    sidecar.mode = save::SidecarMode::modern;
    sidecar.ruleset = test::rules().ruleset;
    sidecar.rules_hash = test::rules().rules_hash;
    sidecar.turn = {"answer 0 1 -1"};
    REQUIRE(save::write_remake_game(path, *game, sidecar, save::kOriginNewGame, "").empty());
    return path;
}

std::shared_ptr<const content::GameRules> shared_rules() {
    static const auto rules = std::make_shared<const content::GameRules>(test::rules());
    return rules;
}

ui::TacticalScreen* battle_of(Game& g) {
    return dynamic_cast<ui::TacticalScreen*>(g.stack.top());
}

// The save of battle_game() opened: the battle is on the screen.
std::unique_ptr<Game> to_battle(const fs::path& save, const fs::path& data) {
    auto g = open(save, data.string(), save::SidecarMode::modern, shared_rules(), save.parent_path());
    g->session.in_game = true;
    for (int n = 0; n < 2000 && g->shown() != "tactical"; ++n) {
        if (n % 60 == 59 && g->shown() != "turn-battles") {
            g->click({320, 300});  // two people: the notice that one attacks the other
        }
        g->run(1);
    }
    INFO("shown " << g->shown() << ", notice " << g->session.data_notice);
    REQUIRE(g->shown() == "tactical");
    return g;
}

// What the turn came to: the game without its name, slot and battle switches, and the message logs of all humans.
struct After {
    app::ReplayBytes game{};
    std::vector<std::string> log{};
    bool operator==(const After&) const = default;
};
After after(const Game& g) {
    After out{app::replay_image(*g.session.save), app::make_sidecar(g.session).message_log};
    std::fill_n(out.game.begin() + 0x04, 0x25, std::uint8_t{0});
    out.game[0x43] = 0;
    std::fill_n(out.game.begin() + save::kBattleSwitchOffset, 5, std::uint8_t{0});
    return out;
}

// Ticks until the turn is over; the last tick of `run` is the one that ends it.
bool to_end(Game& g, int stardate) {
    g.until = stardate + 1;
    for (int n = 0; n < 40000 && g.session.save->header.stardate_x10 == stardate; ++n) {
        if (g.shown() == "notice-box" || g.shown() == "galaxy-map") {
            return false;  // the turn was given up
        }
        if (auto* battle = battle_of(g); battle != nullptr && battle->box_waiting()) {
            g.click({320, 300});
        } else if (battle == nullptr && g.shown() != "turn-battles" && n % 60 == 59) {
            g.click({320, 300});  // a window that only tells something, or calls somebody
        }
        g.run(1);
    }
    return g.session.save->header.stardate_x10 == stardate + 1;
}

// How the human plays his battle: with a key, or with these orders one after the other, again and again.
struct Way {
    std::string name;
    char key = 0;
    std::vector<sim::TacticalOrder> orders{};
};
// One tick of a battle: a ship that waits gets the next order of `way`; a box is closed. `given` counts the orders.
void play_on(Game& g, const Way& way, std::size_t& given) {
    constexpr std::size_t kPatience = 80;  // then the computer ends it
    auto* battle = battle_of(g);
    if (battle == nullptr) {
        g.key(ui::Key::escape);  // why an order was refused
    } else if (battle->box_waiting()) {
        CHECK(battle->help().areas.empty());  // a right click explains nothing behind the box (#1326)
        g.click({320, 300});
    } else if (battle->waiting()) {
        if (way.key != 0 || given >= kPatience) {
            g.key(ui::Key::character, way.key != 0 ? way.key : 'a');
        } else {
            g.stack.request(battle->order(way.orders[given % way.orders.size()]));
        }
        ++given;
    }
    g.run(1);
}
// A battle is on the screen, or a box over it.
bool fights(Game& g) {
    return battle_of(g) != nullptr || g.shown().ends_with("-box");
}

std::vector<std::string> lines_of(const fs::path& save) {
    auto read = save::read_remake_save_file(save);
    REQUIRE(read);
    return read->turn;
}

// The same save with other lines of the waiting turn.
fs::path with_lines(const fs::path& from, const fs::path& to, const std::vector<std::string>& lines) {
    auto read = save::read_remake_save_file(from);
    REQUIRE(read);
    read->turn = lines;
    REQUIRE(save::write_remake_save_file(to, *read).has_value());
    return to;
}
std::vector<std::string> without_check(std::vector<std::string> lines) {
    std::erase_if(lines, [](const std::string& line) { return line.starts_with("check "); });
    return lines;
}

}  // namespace

TEST_CASE("battle end: a save made while the end of a battle is shown goes on after it (#1118)",
          "[app][turn][battle-save]") {
    const fs::path data = battle_data("openmoo2-battle-end");
    const fs::path folder = save_folder("openmoo2-battle-end");
    constexpr std::array<std::string_view, 3> kKinds{" F5", " autosave", " window closed"};
    using Kind = sim::TacticalOrder::Kind;
    const std::vector<Way> ways{
        {.name = "AUTO", .key = 'a'},
        {.name = "AUTO without pictures", .key = 'z'},
        {.name = "DONE", .orders = {{Kind::done}}},
        {.name = "retreat", .orders = {{Kind::retreat}, {Kind::done}}},
        {.name = "self-destruction", .orders = {{Kind::self_destruct}, {Kind::done}}},
        {.name = "shots", .orders = {{Kind::fire_ship, 1}, {Kind::fire_ship, 2}, {Kind::fire_ship, 3}, {Kind::done}}},
        {.name = "boarding",
         .orders = {{Kind::capture, 2, 5}, {Kind::raid, 3, 5}, {Kind::capture, 1, 5}, {Kind::done}}},
    };
    int in_flight = 0;  // saves with frames of the end still to come
    int tried = 0;
    for (const int humans : {1, 2}) {
        for (const std::uint8_t weapon : {std::uint8_t{9}, std::uint8_t{14}}) {  // a beam, a missile
            const fs::path start = battle_game(folder, weapon, humans);
            for (const Way& way : ways) {
                if (weapon != 14 && &way - ways.data() >= 3) {
                    continue;  // the first three with both weapons
                }
                INFO(humans << " humans, weapon " << int{weapon} << ", " << way.name);
                auto g = to_battle(start, data);
                const int stardate = g->session.save->header.stardate_x10;
                std::vector<fs::path> saves;
                const auto keep = [&](std::size_t kind) {
                    const fs::path file =
                        folder / ("END" + std::to_string(saves.size()) + std::string{kKinds.at(kind)} + ".omsave");
                    if (kind == 0) {
                        REQUIRE(app::write_quick_save(g->session, file) == "");
                    } else {
                        const fs::path slot = folder / "SAVE10.omsave";
                        fs::remove(slot);
                        if (kind == 1) {
                            REQUIRE(app::write_auto_save(g->session) == "");
                        } else {
                            REQUIRE(app::close_program(g->options, g->session, true) == nullptr);
                        }
                        fs::copy_file(slot, file, fs::copy_options::overwrite_existing);
                    }
                    REQUIRE_FALSE(lines_of(file).empty());
                    saves.push_back(file);
                };
                const auto keep_all = [&] {
                    for (std::size_t kind = 0; kind < kKinds.size(); ++kind) {
                        keep(kind);
                    }
                };
                g->until = stardate + 1;
                std::size_t since = 0;
                std::size_t given = 0;
                for (int n = 0; n < 60000 && fights(*g); ++n) {
                    if (const auto* battle = battle_of(*g); battle != nullptr && battle->ended()) {
                        // Every way to save at the first moment, then one a second.
                        if (since == 0) {
                            keep_all();
                            in_flight += battle->animating() ? 1 : 0;
                        } else if (since % 60 == 0) {
                            keep(since / 60 % kKinds.size());
                        }
                        ++since;
                    }
                    play_on(*g, way, given);
                }
                REQUIRE_FALSE(fights(*g));
                if (g->shown() == "turn-battles") {
                    keep_all();  // the battle's screen has closed, the turn has not gone on yet
                }
                REQUIRE(to_end(*g, stardate));
                const After through = after(*g);
                REQUIRE(saves.size() >= 2 * kKinds.size());
                for (const fs::path& file : saves) {
                    const std::vector<std::string> lines = lines_of(file);
                    CHECK(lines.back().starts_with("check "));
                    // As it is; those of F5 also as an older program wrote them.
                    std::vector<fs::path> forms{file};
                    if (file.filename().string().find(kKinds[0]) != std::string::npos) {
                        forms.push_back(with_lines(file, folder / "OLD.omsave", without_check(lines)));
                    }
                    for (const fs::path& save : forms) {
                        INFO(save.filename().string());
                        auto back = open(save, data.string(), save::SidecarMode::modern, shared_rules(), folder);
                        CHECK(back->shown() == "turn-battles");
                        CHECK(to_end(*back, stardate));
                        CHECK(save_test::differences(after(*back).game, through.game, {}) == "");
                        CHECK((after(*back) == through));
                        CHECK_FALSE(back->session.turn);
                        ++tried;
                    }
                }
            }
        }
    }
    CHECK(in_flight > 0);
    CHECK(tried > 0);
}

// The turn waits on its own thread while the game is saved, and goes away afterwards, as at the end of the program.
TEST_CASE("an error in a battle: the game before the turn is saved, nothing of the half turn (#1179)",
          "[app][turn][battle-save][saves]") {
    const fs::path data = battle_data("openmoo2-battle-error");
    for (const int humans : {1, 2}) {
        INFO(humans << " humans");
        const fs::path folder = save_folder("openmoo2-battle-error" + std::to_string(humans));
        const fs::path start = battle_game(folder, 9, humans);
        auto g = to_battle(start, data);
        const app::ReplayBytes before = after(*g).game;
        std::size_t given = 0;
        bool waits = false;
        const auto loop = [&] {
            app::LastSave net(g->session, app::write_error_save);
            for (int n = 0; n < 60000 && given < 2; ++n) {
                net.game_is_whole();
                play_on(*g, {.name = "DONE", .orders = {{sim::TacticalOrder::Kind::done}}}, given);
            }
            waits = g->session.turn && g->session.turn->waits;
            throw std::runtime_error("made up");
        };
        CHECK_THROWS_AS(loop(), std::runtime_error);
        REQUIRE(given == 2);
        REQUIRE(waits);
        CHECK(app::after_error().game == app::AfterError::Game::saved);
        g.reset();
        const fs::path file = folder / "RESCUED.omsave";
        CHECK(lines_of(file).empty());
        const auto saved = save::read_remake_save_file(file);
        REQUIRE(saved);
        // Of a turn that did not happen no line stands in the message log.
        for (const std::string& line : saved->message_log) {
            INFO(line);
            CHECK((line.starts_with('@') || std::stoi(line) <= static_cast<int>(saved->stardate_x10) - 35000));
        }
        auto back = open(file, data.string(), save::SidecarMode::modern, shared_rules(), folder);
        CHECK_FALSE(back->session.turn);
        CHECK(back->session.save->header.stardate_x10 == saved->stardate_x10);
        if (humans == 1) {
            CHECK(save_test::differences(after(*back).game, before, {}) == "");
        } else {  // everybody was done: one of them can go on, or the turn would run at once with the same error
            back->run(5);
            CHECK_FALSE(back->session.turn);
        }
    }
}

TEST_CASE("an error in the round in which a turn ends: loading does not run the turn at once (#1179)",
          "[app][turn][battle-save][saves]") {
    const fs::path data = battle_data("openmoo2-turn-error");
    for (const int humans : {1, 2}) {
        INFO(humans << " humans");
        const fs::path folder = save_folder("openmoo2-turn-error" + std::to_string(humans));
        auto g = to_battle(battle_game(folder, 9, humans), data);
        const int stardate = g->session.save->header.stardate_x10;
        std::size_t given = 0;
        const auto loop = [&] {
            app::LastSave net(g->session, app::write_error_save);
            for (int n = 0; n < 60000 && g->session.save->header.stardate_x10 == stardate; ++n) {
                net.game_is_whole();
                if (fights(*g)) {
                    play_on(*g, {.name = "AUTO without pictures", .key = 'z'}, given);
                } else {
                    if (g->shown() != "turn-battles" && n % 60 == 59) {
                        g->click({320, 300});
                    }
                    g->run(1);
                }
            }
            throw std::runtime_error("made up");
        };
        CHECK_THROWS_AS(loop(), std::runtime_error);
        CHECK(app::after_error().game == app::AfterError::Game::saved);
        CHECK(app::after_error().file.filename() == "RESCUED.omsave");
        g.reset();
        auto back = open(folder / "RESCUED.omsave", data.string(), save::SidecarMode::modern, shared_rules(), folder);
        CHECK(back->session.save->header.stardate_x10 == stardate);
        back->run(5);
        CHECK_FALSE(back->session.turn);
        CHECK(back->shown() != "turn-battles");
        CHECK(back->session.save->header.stardate_x10 == stardate);
    }
}

TEST_CASE("battle end: a battle that ends otherwise is told, not taken over (#1118)", "[app][turn][battle-save]") {
    const fs::path data = battle_data("openmoo2-battle-end-other");
    const fs::path folder = save_folder("openmoo2-battle-end-other");
    auto g = to_battle(battle_game(folder, 9), data);
    const int stardate = g->session.save->header.stardate_x10;
    std::size_t given = 0;
    for (int n = 0; n < 60000 && !battle_of(*g)->ended(); ++n) {
        play_on(*g, {.name = "AUTO", .key = 'a'}, given);
    }
    REQUIRE(battle_of(*g)->ended());
    const fs::path file = folder / "END.omsave";
    REQUIRE(app::write_quick_save(g->session, file) == "");
    std::vector<std::string> lines = lines_of(file);
    REQUIRE(lines.back().starts_with("check "));
    lines.back().back() = lines.back().back() == '0' ? '1' : '0';
    auto wrong = open(with_lines(file, folder / "WRONG.omsave", lines), data.string(), save::SidecarMode::modern,
                      shared_rules(), folder);
    const auto own = wrong->session.save;
    wrong->run(3);
    CHECK(wrong->shown() == "notice-box");
    CHECK(wrong->session.save == own);
    CHECK(wrong->session.save->header.stardate_x10 == stardate);
}

// The loaded battle is on its screen, which has not had a tick yet.
TEST_CASE("battle end: a loaded battle can be saved before its screen has started (#1118)",
          "[app][turn][battle-save]") {
    const fs::path data = battle_data("openmoo2-battle-end-at-once");
    const fs::path folder = save_folder("openmoo2-battle-end-at-once");
    auto g = to_battle(battle_game(folder, 9), data);
    const auto wait = [](Game& game) {
        for (int n = 0; n < 60000 && battle_of(game) != nullptr && !battle_of(game)->waiting(); ++n) {
            game.run(1);
        }
        REQUIRE(battle_of(game) != nullptr);
        REQUIRE(battle_of(game)->waiting());
    };
    wait(*g);
    g->stack.request(battle_of(*g)->order({sim::TacticalOrder::Kind::done}));
    wait(*g);
    const std::string state = sim::format_tactical_state(battle_of(*g)->run()->state);
    fs::path file = folder / "MIDDLE.omsave";
    REQUIRE(app::write_quick_save(g->session, file) == "");
    const std::vector<std::string> lines = lines_of(file);
    for (int k = 0; k < 3; ++k) {
        INFO("loaded " << k << " times before");
        g = open(file, data.string(), save::SidecarMode::modern, shared_rules(), folder);
        for (int n = 0; n < 20 && g->shown() == "turn-battles"; ++n) {
            g->run(1);
        }
        REQUIRE(g->shown() == "tactical");
        file = folder / ("AGAIN" + std::to_string(k) + ".omsave");
        REQUIRE(app::write_quick_save(g->session, file) == "");
        CHECK(lines_of(file) == lines);
    }
    wait(*g);
    CHECK(sim::format_tactical_state(battle_of(*g)->run()->state) == state);
}

TEST_CASE("battle end: a full disk and a file cut in the middle cost no game (#1118)", "[app][turn][battle-save]") {
    const fs::path data = battle_data("openmoo2-battle-end-disk");
    const fs::path folder = save_folder("openmoo2-battle-end-disk");
    auto g = to_battle(battle_game(folder, 14), data);
    const int stardate = g->session.save->header.stardate_x10;
    const fs::path file = folder / "END.omsave";
    REQUIRE(app::write_quick_save(g->session, file) == "");  // the open battle
    const auto bytes_of = [](const fs::path& path) {
        std::ifstream in(path, std::ios::binary);
        return std::vector<char>{std::istreambuf_iterator<char>(in), {}};
    };
    const auto before = bytes_of(file);
    std::size_t given = 0;
    for (int n = 0; n < 60000 && !battle_of(*g)->ended(); ++n) {
        play_on(*g, {.name = "AUTO", .key = 'a'}, given);
    }
    REQUIRE(battle_of(*g)->ended());
    // Nothing can be written there, as on a full disk: the player is told, the older save stays whole.
    fs::path temporary = file;
    temporary += ".tmp";
    fs::create_directories(temporary / "taken");
    CHECK_FALSE(app::write_quick_save(g->session, file).empty());
    CHECK((bytes_of(file) == before));
    fs::remove_all(temporary);
    REQUIRE(app::write_quick_save(g->session, file) == "");
    const auto whole = bytes_of(file);
    REQUIRE(to_end(*g, stardate));
    const After through = after(*g);
    // The writing ended anywhere: the file is refused, and the game that runs stays as it is.
    const fs::path cut = folder / "CUT.omsave";
    const auto running = g->session.save;
    for (std::size_t part = 0; part < 40; ++part) {
        const std::size_t size = part < 39 ? whole.size() * part / 39 : whole.size() - 1;
        INFO(size << " of " << whole.size() << " bytes");
        std::ofstream(cut, std::ios::binary).write(whole.data(), static_cast<std::streamsize>(size));
        CHECK_FALSE(app::load_into_session(g->options, g->session, cut).has_value());
        CHECK(g->session.save == running);
        CHECK_FALSE(g->session.turn);
    }
    // The whole one goes on, into the game that runs as well.
    g->until = 1'000'000;
    auto loaded = app::load_into_session(g->options, g->session, file);
    REQUIRE(loaded);
    g->stack.request(ui::Transition::replace(std::move(*loaded)));
    CHECK(to_end(*g, stardate));
    CHECK((after(*g).game == through.game));
}

namespace {

// Saves from the middle of the turn of `start`: the battle just open, after an order, over, and as an older program
// wrote the last one.
std::vector<fs::path> waiting_saves(const fs::path& start, const fs::path& data) {
    const fs::path folder = start.parent_path();
    std::vector<fs::path> out;
    auto g = to_battle(start, data);
    const auto keep = [&](std::string_view name) {
        out.push_back(folder / name);
        REQUIRE(app::write_quick_save(g->session, out.back()) == "");
    };
    keep("OPEN.omsave");
    for (int n = 0; n < 60000 && !battle_of(*g)->waiting(); ++n) {
        g->run(1);
    }
    g->stack.request(battle_of(*g)->order({sim::TacticalOrder::Kind::done}));
    keep("ORDER.omsave");
    std::size_t given = 0;
    for (int n = 0; n < 60000 && !battle_of(*g)->ended(); ++n) {
        play_on(*g, {.name = "AUTO", .key = 'a'}, given);
    }
    REQUIRE(battle_of(*g)->ended());
    keep("END.omsave");
    out.push_back(with_lines(out.back(), folder / "OLD.omsave", without_check(lines_of(out.back()))));
    return out;
}

// The game of a save once its turn has gone on and ended by AUTO.
After played_on(const fs::path& save, const fs::path& data) {
    auto g = open(save, data.string(), save::SidecarMode::modern, shared_rules(), save.parent_path());
    const int stardate = g->session.save->header.stardate_x10;
    g->until = stardate + 1;
    std::size_t given = 0;
    for (int n = 0; n < 60000 && g->session.save->header.stardate_x10 == stardate; ++n) {
        REQUIRE(g->shown() != "notice-box");
        REQUIRE(g->shown() != "galaxy-map");
        if (battle_of(*g) != nullptr) {
            play_on(*g, {.name = "AUTO", .key = 'a'}, given);
        } else {
            g->run(1);
        }
    }
    CHECK(g->session.save->header.stardate_x10 == stardate + 1);
    return after(*g);
}

}  // namespace

TEST_CASE("waiting turn: saved again before it has been played on, it stays as it was read (#1182)",
          "[app][turn][battle-save]") {
    const fs::path data = battle_data("openmoo2-saved-again");
    const fs::path folder = save_folder("openmoo2-saved-again");
    for (const int humans : {1, 2}) {
        for (const fs::path& save : waiting_saves(battle_game(folder, 9, humans), data)) {
            INFO(humans << " humans, " << save.filename().string());
            const std::vector<std::string> lines = lines_of(save);
            REQUIRE_FALSE(lines.empty());
            const After through = played_on(save, data);
            const fs::path slot = folder / "SAVE10.omsave";
            const auto load = [&](const fs::path& file) {
                auto g = open(file, data.string(), save::SidecarMode::modern, shared_rules(), folder);
                g->session.in_game = true;
                CHECK(g->shown() == "turn-battles");
                return g;
            };
            // The window is closed while the program still loads: before any tick, over the very file that was read.
            fs::copy_file(save, slot, fs::copy_options::overwrite_existing);
            {
                auto g = load(slot);
                REQUIRE(app::close_program(g->options, g->session, true) == nullptr);
            }
            CHECK(lines_of(slot) == lines);
            CHECK((played_on(slot, data) == through));
            // The box about other rules lies over the turn and stops its ticks: F5 only closes it, closing saves.
            fs::copy_file(save, slot, fs::copy_options::overwrite_existing);
            {
                auto g = load(slot);
                g->stack.push(std::make_unique<ui::NoticeBoxScreen>(nullptr, nullptr, "other rules"));
                for (int n = 0; n < 200; ++n) {
                    g->stack.tick();
                }
                REQUIRE(g->shown() == "notice-box");
                const fs::path quick = folder / "QUICKSAVE.omsave";
                REQUIRE(app::write_quick_save(g->session, quick) == "");
                CHECK(lines_of(quick) == lines);
                REQUIRE(app::close_program(g->options, g->session, true) == nullptr);
                CHECK(lines_of(slot) == lines);
                // It is read and closed: the turn goes on here as well, and a save made then holds the same place.
                g->key(ui::Key::escape);
                for (int n = 0; n < 20 && g->shown() == "turn-battles"; ++n) {
                    g->run(1);
                }
                if (g->shown() == "tactical") {
                    REQUIRE(app::write_quick_save(g->session, quick) == "");
                    CHECK(lines_of(quick) == lines);
                }
            }
            CHECK((played_on(slot, data) == through));
            // Read and written ten times without a tick; the switch for saving in a battle is about new saves.
            fs::path file = save;
            for (int k = 0; k < 10; ++k) {
                auto g = load(file);
                g->session.comforts.save_in_battle = k % 2 == 0;
                file = folder / ("AGAIN" + std::to_string(k) + ".omsave");
                REQUIRE(app::write_quick_save(g->session, file) == "");
                CHECK(lines_of(file) == lines);
            }
            CHECK((played_on(file, data) == through));
        }
    }
}

TEST_CASE("waiting turn: a record that cannot be read is not written again, Classic writes none (#1182)",
          "[app][turn][battle-save]") {
    const fs::path data = battle_data("openmoo2-saved-again-broken");
    const fs::path folder = save_folder("openmoo2-saved-again-broken");
    const fs::path start = battle_game(folder, 9);
    const fs::path slot = with_lines(start, folder / "SAVE10.omsave", {"nonsense"});
    {
        auto g = open(slot, data.string(), save::SidecarMode::modern, shared_rules(), folder);
        g->session.in_game = true;
        // Something was played: a mere look at a save writes nothing (#1122).
        auto played = std::make_shared<save::SaveFile>(*g->session.save);
        played->stars[0].x = static_cast<std::uint16_t>(played->stars[0].x + 1);
        g->session.save = std::move(played);
        const auto own = g->session.save;
        REQUIRE(app::close_program(g->options, g->session, true) == nullptr);
        CHECK(lines_of(slot).empty());
        g->run(3);  // told as before
        CHECK(g->shown() == "notice-box");
        CHECK(g->session.save == own);
    }
    // The game itself is whole: the one before the turn.
    auto back = open(slot, data.string(), save::SidecarMode::modern, shared_rules(), folder);
    CHECK(back->shown() == "galaxy-map");
    // Classic has no place for a waiting turn, whatever the session holds.
    auto g = open(start, data.string(), save::SidecarMode::modern, shared_rules(), folder);
    REQUIRE(g->session.turn);
    CHECK_FALSE(app::turn_record_lines(g->session).empty());
    g->session.game_mode = save::SidecarMode::classic;
    CHECK(app::turn_record_lines(g->session).empty());
}

// ---- a bombing (#2188, #2189) ---------------------------------------------------------------------------------------
namespace {

// A new game in which empire 0 has warships over a colony of empire 1 that nothing defends; the two are at war and
// battles are calculated. The save is of a turn that has asked empire 0 whom to attack: the colony is beaten next.
// `biological`: the ships carry such weapons, too, and the colony has one colonist and three buildings. Only the
// bombing of tactical combat knows these weapons; the battle over a colony without defence is won before it begins.
fs::path siege_game(const fs::path& dir, bool biological = false) {
    sim::NewGameSettings settings;
    settings.players = 2;
    settings.galaxy_size = 0;
    settings.tech_level = 1;
    settings.difficulty = 0;
    settings.tactical_combat = biological;
    const std::vector<sim::HumanSetup> people{{.race = 5, .banner = 0}};
    auto game = save::build_new_game_save(make_input(settings, 4711, plain_picks(), std::span{people}), "siege");
    REQUIRE(game.has_value());
    auto state = save::to_turn_state(*game, "siege");
    REQUIRE(state.has_value());
    state->hull_names = {"H0", "H1", "H2", "H3", "H4", "H5"};
    const auto file =
        content::load_rule_set(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto rules = sim::TurnRules::from_rule_file(*file);
    REQUIRE(rules.has_value());
    sim::Mission m;
    m.groups = 1;
    m.designs.resize(1);
    m.designs[0].hull = 3;
    m.designs[0].armour = 4;
    m.designs[0].shield = 3;
    m.designs[0].drive = 3;
    m.designs[0].weapons[0] = {.weapon = 9, .count = 10, .arc = 16};
    if (biological) {
        constexpr int kBiological = 0x80, kWeapons = 40;
        int weapon = 1;
        while (weapon < kWeapons && (rules->combat.weapon(weapon).flags & kBiological) == 0) {
            ++weapon;
        }
        REQUIRE(weapon < kWeapons);
        m.designs[0].weapons[1] = {.weapon = static_cast<std::uint8_t>(weapon), .count = 5, .arc = 16};
    }
    sim::MissionState mission = sim::start_mission(m, {});
    const auto order = [&](const sim::CampaignOrder& o) {
        return sim::apply_campaign_order(*state, m, mission, o, nullptr, &*rules);
    };
    REQUIRE(order({.kind = Order::declare_war, .who = 0, .whom = 1}).empty());
    // The first star without ships and colonies that has room for the colony.
    int star = -1;
    for (int k = 0; k < state->num_stars && star < 0; ++k) {
        bool empty = state->stars.mask(k, 0x38) == 0;
        for (int i = 0; i < state->num_ships; ++i) {
            empty = empty && !(state->ships.u8(i, 0x64) == 0 && state->ships.i16(i, 0x65) == k);
        }
        if (empty && order({.kind = Order::create_colony, .who = 1, .star = k, .amount = biological ? 1 : 6}).empty()) {
            star = k;
        }
    }
    REQUIRE(star >= 0);
    int buildings = 0;
    for (int kind = 10; biological && kind < 23 && buildings < 3; ++kind) {  // none that shields, shoots or trains
        buildings += order({.kind = Order::give_building, .who = 1, .star = star, .number = kind}).empty() ? 1 : 0;
    }
    REQUIRE(buildings == (biological ? 3 : 0));
    REQUIRE(order({.kind = Order::create_ships, .who = 0, .star = star, .index = 0, .number = 0, .amount = 6}).empty());
    int colony = -1;
    for (int c = 0; c < state->colonies.count(); ++c) {
        const int planet = state->colonies.i8(c, 0) == 1 ? state->colonies.i16(c, 2) : -1;
        colony = planet >= 0 && state->planets.u8(planet, 2) == star ? c : colony;
    }
    REQUIRE(colony >= 0);
    REQUIRE_FALSE(save::apply_turn_state(*game, *state, "siege").has_value());
    const fs::path path = dir / "SIEGE.omsave";
    save::Sidecar sidecar;
    sidecar.mode = save::SidecarMode::modern;
    sidecar.ruleset = test::rules().ruleset;
    sidecar.rules_hash = test::rules().rules_hash;
    sidecar.turn = {"answer 0 -1 " + std::to_string(colony)};
    REQUIRE(save::write_remake_game(path, *game, sidecar, save::kOriginNewGame, "").empty());
    return path;
}

ui::ColonyPopup& popup_of(Game& g) {
    auto* popup = dynamic_cast<ui::ColonyPopup*>(g.stack.top());
    INFO("shown " << g.shown() << ", notice " << g.session.data_notice);
    REQUIRE(popup != nullptr);
    return *popup;
}
// Presses a button of the popup over the colony, counted from the bottom.
void press_button(Game& g, std::size_t place) {
    const auto buttons = popup_of(g).held_buttons();
    REQUIRE(place + 1 < buttons.size());  // the last one is the whole screen
    g.click({buttons[place].field.x, buttons[place].field.y});
}
std::size_t bombs_fallen(const Game& g) {
    const auto fell = [](const app::TurnStep& s) { return s.kind == app::TurnStep::Kind::drop; };
    return g.session.turn ? static_cast<std::size_t>(std::ranges::count_if(g.session.turn->steps, fell)) : 0;
}

std::unique_ptr<Game> open_siege(const fs::path& save, const fs::path& data) {
    auto g = open(save, data.string(), save::SidecarMode::modern, shared_rules(), save.parent_path());
    g->session.in_game = true;
    for (int n = 0; n < 2000 && g->shown() != "colony-popup"; ++n) {
        if (n % 60 == 59 && g->shown() != "turn-battles") {
            g->click({320, 300});  // the report of the battle
        }
        g->run(1);
    }
    (void)popup_of(*g);
    return g;
}
// The bombing has begun, no bomb has fallen yet.
std::unique_ptr<Game> to_bombing(const fs::path& save, const fs::path& data) {
    auto g = open_siege(save, data);
    g->run(60);
    press_button(*g, 1);  // BOMBARD
    g->run(3);
    REQUIRE(bombs_fallen(*g) == 0);
    REQUIRE(popup_of(*g).bombing() == sim::BombingState::falling);
    REQUIRE(g->session.turn->steps.back().question == 1);  // the question before this popup is answered
    return g;
}
void until_fallen(Game& g, std::size_t bombs) {
    for (int n = 0; n < 6000 && bombs_fallen(g) < bombs && g.shown() == "colony-popup"; ++n) {
        g.run(1);
    }
    REQUIRE(bombs_fallen(g) == bombs);
}
// All bombs that are left, then the popup is closed and the turn ends.
After bombed_to_end(Game& g) {
    const int stardate = g.session.save->header.stardate_x10;
    for (int n = 0; n < 60000 && popup_of(g).bombing() != sim::BombingState::finished; ++n) {
        g.run(1);
    }
    REQUIRE(popup_of(g).bombing() == sim::BombingState::finished);
    g.run(ui::kMarkRestTicks);  // the buttons have changed by themselves: a key counts after the rest (#2479)
    g.key(ui::Key::escape);
    REQUIRE(to_end(g, stardate));
    return after(g);
}
std::ptrdiff_t bombed_lines(const After& a) {
    return std::ranges::count_if(a.log,
                                 [](const std::string& l) { return l.find(" was bombed by ") != std::string::npos; });
}

}  // namespace

TEST_CASE("bombing: a loaded game drops no bomb before the player says so (#2188)", "[app][turn][battle-save]") {
    const fs::path data = battle_data("openmoo2-siege");
    const fs::path folder = save_folder("openmoo2-siege");
    const fs::path start = siege_game(folder);
    auto played = to_bombing(start, data);
    const After through = bombed_to_end(*played);
    CHECK(bombed_lines(through) == 1);
    for (const std::size_t fallen : {std::size_t{0}, std::size_t{1}, std::size_t{3}}) {
        for (const bool halted : {true, false}) {
            INFO(fallen << " bombs, halted " << halted);
            auto g = to_bombing(start, data);
            until_fallen(*g, fallen);
            if (halted) {
                press_button(*g, 1);  // HALT
                REQUIRE(popup_of(*g).bombing() == sim::BombingState::halted);
                g->run(300);
                REQUIRE(bombs_fallen(*g) == fallen);
            }
            const fs::path file = folder / "HALTED.omsave";
            REQUIRE(app::write_quick_save(g->session, file) == "");
            const std::vector<std::string> lines = lines_of(file);
            g.reset();

            g = open_siege(file, data);
            CHECK(popup_of(*g).bombing() == sim::BombingState::halted);
            g->run(600);  // the player reads
            CHECK(bombs_fallen(*g) == fallen);
            const fs::path again = folder / "AGAIN.omsave";
            REQUIRE(app::write_quick_save(g->session, again) == "");
            CHECK(lines_of(again) == lines);  // the same colony, the same random numbers
            press_button(*g, 1);              // BOMBARD: on with it
            CHECK(popup_of(*g).bombing() == sim::BombingState::falling);
            CHECK((bombed_to_end(*g) == through));
        }
    }
    // Saved after the last bomb: nothing is left to go on with.
    auto g = to_bombing(start, data);
    for (int n = 0; n < 60000 && popup_of(*g).bombing() != sim::BombingState::finished; ++n) {
        g->run(1);
    }
    const fs::path file = folder / "FINISHED.omsave";
    REQUIRE(app::write_quick_save(g->session, file) == "");
    CHECK((bombed_to_end(*open_siege(file, data)) == through));
}

TEST_CASE("bombing: saved after the last colonist has died it goes on over the buildings (#2188)",
          "[app][turn][battle-save]") {
    const fs::path data = battle_data("openmoo2-siege-empty");
    const fs::path folder = save_folder("openmoo2-siege-empty");
    const fs::path start = siege_game(folder, true);
    const After through = bombed_to_end(*to_bombing(start, data));
    auto g = to_bombing(start, data);
    // Without people only the button that leaves is there; the last field is the whole screen.
    for (int n = 0; n < 6000 && popup_of(*g).held_buttons().size() > 2; ++n) {
        g->run(1);
    }
    REQUIRE(popup_of(*g).held_buttons().size() == 2);
    REQUIRE(popup_of(*g).bombing() == sim::BombingState::falling);  // bombs are left, and buildings to hit
    const std::size_t fallen = bombs_fallen(*g);
    const fs::path file = folder / "EMPTY.omsave";
    REQUIRE(app::write_quick_save(g->session, file) == "");
    g = open_siege(file, data);
    CHECK(popup_of(*g).bombing() == sim::BombingState::falling);
    for (int n = 0; n < 6000 && popup_of(*g).bombing() != sim::BombingState::finished; ++n) {
        g->run(1);
    }
    CHECK(bombs_fallen(*g) > fallen);
    CHECK((bombed_to_end(*g) == through));
}

TEST_CASE("bombing: left before the first bomb falls it leaves no line in the message log (#2189)",
          "[app][turn][log]") {
    const fs::path data = battle_data("openmoo2-siege-left");
    const fs::path start = siege_game(save_folder("openmoo2-siege-left"));
    for (const bool halt : {false, true}) {
        INFO("halted " << halt);
        auto g = to_bombing(start, data);
        const int stardate = g->session.save->header.stardate_x10;
        if (halt) {
            press_button(*g, 1);
        }
        g->key(ui::Key::escape);
        REQUIRE(to_end(*g, stardate));
        CHECK(bombed_lines(after(*g)) == 0);
    }
}

TEST_CASE("waiting turn: an answer that no window gives is no error, the game goes on before the turn (#2983)",
          "[app][turn][battle-save]") {
    const fs::path data = battle_data("openmoo2-odd-answer");
    const fs::path folder = save_folder("openmoo2-odd-answer");
    const fs::path battle = battle_game(folder, 9);
    const auto stays = [&](const fs::path& file) {
        auto g = open(file, data.string(), save::SidecarMode::modern, shared_rules(), folder);
        const auto own = g->session.save;
        for (int n = 0; n < 2000 && g->shown() == "turn-battles"; ++n) {
            g->run(1);
        }
        INFO("shown " << g->shown() << ", notice " << g->session.data_notice);
        CHECK(g->shown() == "notice-box");
        CHECK(g->session.data_notice.empty());  // no error of the turn
        CHECK(g->session.save == own);
        CHECK_FALSE(g->session.turn);
    };
    for (const std::string answer : {"answer 0 999 -1", "answer 0 -1 9999"}) {
        INFO(answer);
        stays(with_lines(battle, folder / "ODD.omsave", {answer}));
    }
    // A colony at another star, and one of his own: the fight for them would open its window (#2983).
    const fs::path siege = siege_game(folder);
    {
        const auto read = save::read_remake_save_file(siege);
        REQUIRE(read.has_value());
        const auto before = open(siege, data.string(), save::SidecarMode::modern, shared_rules(), folder);
        const save::SaveFile& game = *before->session.save;
        const int meant = std::stoi(read->turn.front().substr(std::string{"answer 0 -1 "}.size()));
        int tried = 0;
        for (std::size_t c = 0; c < game.colonies.size(); ++c) {
            if (game.colonies[c].used() && static_cast<int>(c) != meant) {
                INFO("colony " << c << " of empire " << static_cast<int>(game.colonies[c].owner));
                stays(with_lines(siege, folder / "ODD.omsave", {"answer 0 -1 " + std::to_string(c)}));
                ++tried;
            }
        }
        CHECK(tried >= 2);
    }
    // The planet of a beaten colony is not destroyed by a fleet that cannot do it, with the checksum or without.
    auto g = to_bombing(siege, data);
    const fs::path file = folder / "BOMBING.omsave";
    REQUIRE(app::write_quick_save(g->session, file) == "");
    std::vector<std::string> lines = lines_of(file);
    REQUIRE(lines.back().starts_with("check "));
    const auto choice = std::ranges::find_if(lines, [](const std::string& l) { return l.starts_with("answer 1 "); });
    REQUIRE(choice != lines.end());
    for (const std::string answer : {"answer 1 1 -1", "answer 1 3 -1", "answer 1 4 -1", "answer 1 77 -1"}) {
        INFO(answer);
        *choice = answer;
        stays(with_lines(file, folder / "ODD.omsave", lines));
        stays(with_lines(file, folder / "ODD.omsave", without_check(lines)));
    }
    // After the bombs the window has no button for more of them, and no other number.
    *choice = "answer 1 2 -1";
    for (const std::string after : {"answer 2 2 -1", "answer 2 1 -1", "answer 2 77 -1"}) {
        INFO(after);
        std::vector<std::string> more = without_check(lines);
        more.push_back(after);
        stays(with_lines(file, folder / "ODD.omsave", more));
    }
}
