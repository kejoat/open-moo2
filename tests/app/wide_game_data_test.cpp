// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Games for 13 empires played with the player's data (#573, docs/design/more-empires.md). Owner's PC only. Runs when
// MOO2_LBX_DIR names the data folder and OPENMOO2_WIDE_GAME_CASES a local text file with turns as in
// battle_save_data_test.cpp. Per line:
//  - the game in the records for 13 empires against the same game in the original's, byte by byte after every turn;
//  - the game filled up to 13 empires: 40 turns, straight through and with saving and loading in between;
//  - two humans at one computer, one of them empire 12;
//  - its battle with the second empire as number 12, straight through and left at every question;
//  - Classic refuses it.
// OPENMOO2_WIDE_GAME_KEEP names a folder: only writes the games there, to play them in the program.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <format>
#include <memory>
#include <numeric>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "../../src/app/src/game_inputs.hpp"
#include "../log_to_file.hpp"
#include "../save/wide_game.hpp"
#include "../sim/wide_support.hpp"
#include "../test_tmp.hpp"
#include "battle_play.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/app/replay_record.hpp"
#include "openmoo2/app/running_rules.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/message_queue.hpp"
#include "openmoo2/save/planets_list.hpp"
#include "openmoo2/save/remake_save.hpp"
#include "openmoo2/save/save_with_sidecar.hpp"
#include "openmoo2/save/seats.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/save/wide_save.hpp"
#include "openmoo2/sim/new_game.hpp"
#include "openmoo2/sim/remembered_rules.hpp"
#include "openmoo2/sim/rule_options.hpp"
#include "openmoo2/ui/new_game_screens.hpp"
#include "save_differences.hpp"

using namespace openmoo2;
using namespace openmoo2::test;

namespace {

constexpr int kTurns = 40;
constexpr auto kModern = save::SidecarMode::modern;

save::SaveFile load(const fs::path& file) {
    auto s = save::load_save_with_sidecar(file);
    INFO((s ? std::string{} : s.error().message));
    REQUIRE(s.has_value());
    return std::move(s->save);
}

// The game with a colour of its own for every empire, all met by the first one, which has explored every star: pictures
// of it show all 13 colours (#616). The first empire gets `own`, the next ones the new colours, then the old ones.
save::SaveFile all_colours(save::SaveFile game, int own) {
    auto state = save::to_economy_state(game, "colours");
    REQUIRE(state.has_value());
    std::vector<int> colours{own};
    for (int k = 0; k < sim::kEmpireColours; ++k) {
        const int colour = (k + sim::kDataColours) % sim::kEmpireColours;
        if (colour != own) {
            colours.push_back(colour);
        }
    }
    for (int e = 0; e < state->num_players; ++e) {
        state->players.w8(e, static_cast<int>(save::kPlayerColourOffset), colours.at(static_cast<std::size_t>(e)));
        if (e > 0) {
            state->players.w8_of(0, static_cast<int>(save::kPlayerKnownOffset), e, 1);
            state->players.w8_of(e, static_cast<int>(save::kPlayerKnownOffset), 0, 1);
        }
    }
    for (int star = 0; star < state->stars.count(); ++star) {
        state->stars.add_to_mask(star, static_cast<int>(save::kStarExploredOffset), 1);
    }
    state->players.w8(0, static_cast<int>(save::kPlayerGalacticLoreOffset), 1);
    const auto error = save::apply_economy_state(game, *state, "colours");
    REQUIRE_FALSE(error);
    return game;
}

fs::path write(const fs::path& file, const save::SaveFile& s) {
    save::Sidecar settings;
    settings.mode = kModern;
    const std::string error = save::write_remake_game(file, s, settings, save::kOriginNewGame, "");
    INFO(error);
    REQUIRE(error.empty());
    return file;
}

void end_turn(Game& g) {
    const std::string error = app::end_turn(g.session);
    INFO(error);
    REQUIRE(error.empty());
    g.session.pending_reports.clear();
    g.session.pending_news.clear();
    g.session.pending_effects.clear();
    g.session.pending_invaders.reset();
    g.session.game_end.reset();
}

// The game's bytes in the original's records, without the name, the slot and the shares of the message queue, which is
// longer in a game for 13 empires.
save::Bytes comparable(const save::SaveFile& s) {
    auto narrow = save::narrow_save(s, "n");
    REQUIRE(narrow.has_value());
    auto b = save::serialize_save(*narrow, "n");
    REQUIRE(b.has_value());
    std::fill_n(b->begin() + 0x04, 0x25, std::uint8_t{0});
    (*b)[0x43] = 0;
    std::fill(b->begin() + save::kMessageQueueOffset, b->begin() + save::kMessagesShownOffset, std::uint8_t{0});
    return std::move(*b);
}

// The save with its empires at the numbers `to`; every other number is an empire that is out.
save::SaveFile moved(const save::SaveFile& from, const sim::test::Places& to) {
    auto wide = save::widen_save(from, "moved");
    auto state = save::to_economy_state(from, "moved");
    const auto map = save::to_game_state(from, "moved");
    REQUIRE(wide.has_value());
    REQUIRE(state.has_value());
    REQUIRE(map.has_value());
    const auto error =
        save::apply_economy_state(*wide, sim::test::moved_state(*state, to, state->num_players), "moved");
    INFO((error ? error->message : std::string{}));
    REQUIRE_FALSE(error);
    save::set_current_player(*wide, static_cast<std::uint16_t>(to.at(map->current_player)));
    // What each empire has seen of the last turn.
    auto turn = save::to_turn_state(*wide, "moved");
    REQUIRE(turn.has_value());
    turn->reports_done = 0;
    save::clear_news_shown(*wide);
    for (int e = 0; e < state->num_players; ++e) {
        const auto old = static_cast<std::uint16_t>(e);
        const int there_now = to.at(old);
        if (save::reports_done(from, old)) {
            turn->reports_done = static_cast<sim::EmpireMask>(turn->reports_done | 1U << there_now);
        }
        if (save::news_shown(from, old)) {
            save::set_news_shown(*wide, static_cast<std::uint16_t>(there_now));
        }
        if (save::messages_shown(from, e)) {
            save::set_messages_shown(*wide, there_now);
        }
    }
    REQUIRE_FALSE(save::apply_turn_state(*wide, *turn, "moved"));
    return std::move(*wide);
}

// Where two games for 13 empires differ first: a table, its record and the byte.
std::string first_difference(const save::SaveFile& a, const save::SaveFile& b) {
    const auto s = save::to_economy_state(a, "a");
    const auto t = save::to_economy_state(b, "b");
    REQUIRE(s.has_value());
    REQUIRE(t.has_value());
    std::string out;
    const auto look = [&out](const char* name, const sim::RecordTable& x, const sim::RecordTable& y) {
        for (std::size_t i = 0; i < x.bytes().size() && i < y.bytes().size() && out.empty(); ++i) {
            if (x.bytes()[i] != y.bytes()[i]) {
                const auto size = static_cast<std::size_t>(x.record_size());
                out = std::string(name) + " " + std::to_string(i / size) + " byte " + std::to_string(i % size) + ": " +
                      std::to_string(x.bytes()[i]) + " and " + std::to_string(y.bytes()[i]);
            }
        }
    };
    look("player", s->players, t->players);
    look("colony", s->colonies, t->colonies);
    look("star", s->stars, t->stars);
    look("ship", s->ships, t->ships);
    look("leader", s->leaders, t->leaders);
    look("event", s->events, t->events);
    look("planet", s->planets, t->planets);
    for (std::size_t i = 0; i < a.tail.size() && out.empty(); ++i) {
        out = a.tail[i] != b.tail[i] ? "tail byte " + std::to_string(i) : out;
    }
    for (std::size_t i = 0; i < a.wide_tail.size() && out.empty(); ++i) {
        out = a.wide_tail[i] != b.wide_tail[i] ? "wide tail byte " + std::to_string(i) : out;
    }
    return out;
}

using Rules = std::shared_ptr<const content::GameRules>;

// The same game in both records, byte for byte after every turn.
void both_records(const save::SaveFile& start, const std::string& data, const Rules& rules, const fs::path& folder) {
    auto widened = save::widen_save(start, "wide");
    REQUIRE(widened.has_value());
    auto narrow = open(write(folder / "EIGHT.omsave", start), data, kModern, rules, folder);
    auto wide = open(write(folder / "WIDE.omsave", *widened), data, kModern, rules, folder);
    REQUIRE(save::is_wide(*wide->session.save));
    // What the attacks of invaders and monsters (8 to 14) write behind the array of grievances in the original's
    // records (colony_loss.cpp).
    std::vector<save_test::Range> free;
    for (std::size_t p = 0; p < save::kPlayerSlots; ++p) {
        const std::size_t at = save::kPlayerOffset + p * save::kPlayerSize + 0x70F;
        free.push_back({at, at + 14, "grievance against no empire"});
    }
    for (int turn = 1; turn <= kTurns; ++turn) {
        INFO("both records, turn " << turn);
        end_turn(*narrow);
        end_turn(*wide);
        const auto got = comparable(*wide->session.save);
        REQUIRE(save_test::differences(got, comparable(*narrow->session.save), free) == "");
    }
}

// 13 empires, straight through and with loads in between. Returns how many turns ended with colonies of the empires 8
// to 12; `last` = the game at the end.
int thirteen(const fs::path& many, const std::string& data, const Rules& rules, const fs::path& folder,
             save::SaveFile& last) {
    int lived = 0;
    auto through = open(many, data, kModern, rules, folder);
    auto left = open(many, data, kModern, rules, folder);
    REQUIRE(through->session.save->player_count == 13);
    for (int turn = 1; turn <= kTurns; ++turn) {
        INFO("13 empires, turn " << turn);
        end_turn(*through);
        end_turn(*left);
        if (turn % 5 == 0) {
            const fs::path held = folder / "HELD.omsave";
            const std::string error = app::write_game_save(left->session, *left->session.save, held);
            INFO(error);
            REQUIRE(error.empty());
            left = open(held, data, kModern, rules, folder);
        }
        const auto got = app::replay_image(*left->session.save);
        const auto want = app::replay_image(*through->session.save);
        INFO("first difference: " << first_difference(*left->session.save, *through->session.save));
        REQUIRE((got == want));
        lived += std::ranges::any_of(through->session.save->colonies,
                                     [](const save::Colony& k) { return k.used() && k.owner > 7; })
                     ? 1
                     : 0;
    }
    last = *through->session.save;
    return lived;
}

// Empire 0 and empire 12 at one computer: each one's map, his log, the hand-over, the turn, a save.
void two_humans(save::SaveFile game, const std::string& data, const Rules& rules, const fs::path& folder) {
    save::set_game_mode(game, save::GameMode::hotseat);
    for (save::Player& p : game.players) {
        p.raw[save::kSeatControlOffset] = 0;
    }
    for (const std::size_t e : {std::size_t{0}, std::size_t{12}}) {
        game.players[e].raw[save::kSeatControlOffset] = save::kHumanControl;
        game.players[e].raw[save::kSeatEliminatedOffset] = 0;
    }
    save::clear_turn_done(game);
    auto g = open(write(folder / "TWO.omsave", game), data, kModern, rules, folder);
    REQUIRE(app::hotseat_game(g->session));
    for (const std::uint16_t e : {std::uint16_t{0}, std::uint16_t{12}}) {
        INFO("human " << e);
        const auto map = app::take_seat(g->session, e, "seat");
        INFO((map ? std::string{} : map.error()));
        REQUIRE(map);
        CHECK(g->session.viewer == e);
        CHECK(app::hand_over_screen(g->session, e) != nullptr);
        g->session.log.add({.turn = 1, .text = "of empire " + std::to_string(e)});
        CHECK(app::finish_seat(g->session) == (e == 12));
    }
    end_turn(*g);
    if (save::living_seats(*g->session.save).size() < 2) {
        return;  // one of them fell in this turn: from here on it is a game of one
    }
    const fs::path seats = folder / "SEATS.omsave";
    REQUIRE(app::write_game_save(g->session, *g->session.save, seats).empty());
    const auto lines = app::seat_log_lines(g->session);
    CHECK(std::ranges::find(lines, "@12") != lines.end());
    auto again = open(seats, data, kModern, rules, folder);
    CHECK((app::replay_image(*again->session.save) == app::replay_image(*g->session.save)));
    CHECK(app::seat_log_lines(again->session) == lines);
}

// The turn of the case with its second empire as number 12: played through and left at every question. Returns the
// number of its battles.
int battle_with_12(Case c, const save::SaveFile& start, const std::string& data, const Rules& rules,
                   const fs::path& folder) {
    sim::test::Places to = sim::test::kSame;
    to[1] = 12;
    c.save = write(folder / "TWELVE.omsave", moved(start, to));
    const Played through = play(c, data, rules, folder, false);
    const Played left = play(c, data, rules, folder, true);
    CHECK((left.game == through.game));
    CHECK(left.log == through.log);
    WARN("with empire 12: " << through.battles << " battles, " << left.loads << " loads, the slowest "
                            << left.slowest_ms << " ms");
    return through.battles;
}

// Classic never opens such a game, however many empires play it; the running game stays. And it never writes one.
void classic_refuses(const fs::path& classic_game, const std::string& data, const Rules& rules,
                     const fs::path& folder) {
    auto g = open(classic_game, data, save::SidecarMode::classic, rules, folder);
    const auto running = g->session.save;
    for (const auto& [language, words] : {std::pair<Language, std::string>{Language::english, "Classic has 8 at most"},
                                          {Language::german, "Classic hat höchstens 8"}}) {
        g->session.language = language;
        for (const char* name : {"MANY.omsave", "WIDE.omsave"}) {
            const auto refused = app::load_into_session(g->options, g->session, folder / name);
            REQUIRE_FALSE(refused);
            CHECK(refused.error().find(words) != std::string::npos);
            CHECK(g->session.save == running);
        }
    }
    CHECK_FALSE(app::write_game_save(g->session, load(folder / "MANY.omsave"), folder / "NEVER.GAM").empty());
    CHECK_FALSE(fs::exists(folder / "NEVER.GAM"));
}

// The number of empires with a colony.
int living(const save::SaveFile& s) {
    std::set<int> owners;
    for (const save::Colony& c : s.colonies) {
        if (c.used()) {
            owners.insert(c.owner);
        }
    }
    return static_cast<int>(owners.size());
}

// A session of the Remake at its main menu, with the fixes and the map a player chose.
std::unique_ptr<Game> at_menu(const std::string& data, const Rules& rules, const fs::path& folder,
                              save::SidecarMode mode) {
    auto g = std::make_unique<Game>();
    g->options.data_dir = data;
    g->session.rules = rules;
    g->session.game_mode = mode;
    g->session.program_mode = mode;
    g->session.comforts = mode == save::SidecarMode::classic ? ComfortFeatures::none() : ComfortFeatures{};
    g->session.comforts.turn_warning = false;
    g->session.save_dir = folder;
    g->session.files = std::make_unique<content::DataFiles>(content::from_utf8(data));
    app::open_assets(g->session);
    return g;
}

}  // namespace

TEST_CASE("wide game: 13 empires play a new game from its first turn (#585)", "[app][wide-game][data]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    if (data.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    auto loaded = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(loaded);
    const Rules rules = std::make_shared<const content::GameRules>(std::move(*loaded));
    const fs::path folder = test::unique_root("openmoo2-new-wide-game");
    fs::create_directories(folder);
    const auto registry = sim::rule_option_registry();
    const auto remake =
        sim::preset_options(registry, sim::RuleMode::remake, sim::default_preset(sim::RuleMode::remake));
    // Every number of empires, all start levels, difficulties and both kinds of battles.
    for (int n = 0; n < 6; ++n) {
        sim::NewGameSettings s;
        s.players = static_cast<std::uint8_t>(n == 5 ? 13 : 9 + n);
        s.galaxy_size = static_cast<std::uint8_t>(3 - n % 2);
        s.galaxy_age = static_cast<std::uint8_t>(n % 3);
        s.tech_level = static_cast<std::uint8_t>((n + 1) % 3);
        s.difficulty = static_cast<std::uint8_t>(n % 5);
        s.tactical_combat = n % 2 == 1;
        INFO("game " << n << ", empires " << int{s.players} << ", start level " << int{s.tech_level});
        auto g = at_menu(data, rules, folder, kModern);
        g->options.seed = 585U + static_cast<std::uint32_t>(n);
        g->session.new_game_rule_options = remake;
        const auto map = app::start_new_game(
            g->options, g->session, s,
            app::NewGameChoices{static_cast<std::uint8_t>(n), "RULER", static_cast<std::uint8_t>(n), std::nullopt});
        INFO((map ? std::string{} : map.error()));
        REQUIRE(map);
        REQUIRE(save::is_wide(*g->session.save));
        CHECK(living(*g->session.save) == s.players);
        const fs::path start = folder / ("NEW" + std::to_string(n) + ".omsave");
        const std::string error = app::write_game_save(g->session, *g->session.save, start);
        INFO(error);
        REQUIRE(error.empty());
        auto through = open(start, data, kModern, rules, folder);
        CHECK((app::replay_image(*through->session.save) == app::replay_image(*g->session.save)));
        auto left = open(start, data, kModern, rules, folder);
        for (int turn = 1; turn <= kTurns; ++turn) {
            INFO("turn " << turn);
            end_turn(*through);
            end_turn(*left);
            if (turn % 5 == 0) {
                const fs::path held = folder / "HELD.omsave";
                REQUIRE(app::write_game_save(left->session, *left->session.save, held).empty());
                left = open(held, data, kModern, rules, folder);
            }
            INFO("first difference: " << first_difference(*left->session.save, *through->session.save));
            REQUIRE((app::replay_image(*left->session.save) == app::replay_image(*through->session.save)));
        }
        CHECK(living(*through->session.save) > 8);
    }
    fs::remove_all(folder);
}

// The way of a player: number of players and size by clicks, the rules, a race, a name, a banner, the map.
TEST_CASE("wide game: 13 empires play from the windows of a new game, Classic ends at 8 (#647)",
          "[app][wide-game][data]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    if (data.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    auto loaded = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(loaded);
    const Rules rules = std::make_shared<const content::GameRules>(std::move(*loaded));
    const fs::path folder = test::unique_root("openmoo2-new-wide-windows");
    fs::create_directories(folder);
    struct Way {
        save::SidecarMode mode;
        int size_clicks;  // from medium: large, huge, small
        std::vector<std::string> remembered;
        int shown;    // after the clicks up to the end
        bool notice;  // the sentence about the room, in the tooltip of the number
    };
    const std::vector<Way> ways{{kModern, 0, {}, 13, false},
                                {kModern, 3, {}, 8, true},
                                {kModern, 3, {"opt.galaxy.half_more_stars"}, 13, false},
                                {kModern, 0, {"opt.galaxy.star_cluster"}, 11, true},
                                {save::SidecarMode::classic, 0, {}, 8, false},
                                {save::SidecarMode::classic, 2, {}, 8, false}};
    for (const Way& way : ways) {
        const bool classic = way.mode == save::SidecarMode::classic;
        INFO("classic " << classic << ", size clicks " << way.size_clicks << ", shown " << way.shown);
        auto g = at_menu(data, rules, folder, way.mode);
        g->options.seed = 647;
        g->session.last_rules_remake = way.remembered;
        auto window = app::open_new_game_options(g->options, g->session);
        INFO((window ? std::string{} : window.error()));
        REQUIRE(window);
        const auto* options = dynamic_cast<const ui::NewGameOptionsScreen*>(window->get());
        REQUIRE(options != nullptr);
        g->stack.push(std::move(*window));
        const auto wait = [&] {
            for (int n = 0; n < 60; ++n) {
                g->stack.tick();
            }
        };
        CHECK(options->state().settings.players == 5);
        for (int n = 0; n < way.size_clicks; ++n) {
            g->click({325, 155});
        }
        int most = 0;
        for (int n = 0; n < 12; ++n) {  // once round
            most = std::max<int>(most, options->state().settings.players);
            g->click({168, 300});
        }
        CHECK(most == way.shown);
        while (options->state().settings.random_players || options->state().settings.players != most) {
            g->click({168, 300});
        }
        const std::string told = options->tooltip({168, 300});  // in the language of the player's data
        CHECK((told.find("have room here") != std::string::npos || told.starts_with("Hier haben")) == way.notice);
        g->click({480, 403});
        wait();
        REQUIRE(g->shown() == "rules");
        g->click({530, 451});
        wait();
        g->click({410, 351});
        wait();
        g->click({322, 238});
        wait();
        const render::Point banner = ui::banner_at_place(0, sim::banner_count(static_cast<std::uint8_t>(most)));
        g->click({banner.x + 20, banner.y + 20});
        wait();
        INFO("at the end: " << g->shown());
        REQUIRE(g->session.save);
        CHECK(int{g->session.save->player_count} == most);
        CHECK(living(*g->session.save) == most);
        CHECK(save::is_wide(*g->session.save) == (most > 8));
    }
    // The random number (#705) on the same way: the banners are the eight of every game, the save has the drawn number.
    for (const std::uint32_t seed : {705U, 706U, 707U}) {
        INFO("random, seed " << seed);
        auto g = at_menu(data, rules, folder, kModern);
        g->options.seed = seed;
        auto window = app::open_new_game_options(g->options, g->session);
        REQUIRE(window);
        const auto* options = dynamic_cast<const ui::NewGameOptionsScreen*>(window->get());
        REQUIRE(options != nullptr);
        g->stack.push(std::move(*window));
        for (int n = 0; n < 12 && !options->state().settings.random_players; ++n) {
            g->click({168, 300});
        }
        REQUIRE(options->state().settings.random_players);
        const render::Point banner = ui::banner_at_place(0, sim::kBannerCount);
        for (const render::Point at :
             {render::Point{480, 403}, {530, 451}, {410, 351}, {322, 238}, {banner.x + 20, banner.y + 20}}) {
            g->click(at);
            for (int n = 0; n < 60; ++n) {
                g->stack.tick();
            }
        }
        INFO("at the end: " << g->shown());
        REQUIRE(g->session.save);
        CHECK(int{g->session.save->player_count} == int{sim::draw_players(seed, 2, 13)});
    }
    fs::remove_all(folder);
}

// Not part of a normal run (hidden tag, #647): three games of 13 computer players over 400 turns, straight through and
// with saving and loading after every 25th, equal after every turn; then the time of a turn against the same galaxy
// with eight. Takes many minutes.
TEST_CASE("long game: 13 computer players for 400 turns, saved and loaded in between (#647)", "[.long-game]") {
    using Clock = std::chrono::steady_clock;
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    if (data.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    auto loaded = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(loaded);
    const Rules rules = std::make_shared<const content::GameRules>(std::move(*loaded));
    struct Long {
        std::uint8_t size;
        bool tactical;
        std::uint8_t difficulty;
        std::vector<std::string> galaxy;
    };
    const std::vector<Long> games{{0, true, 4, {"opt.galaxy.half_more_stars"}},
                                  {1, false, 2, {}},
                                  {3, true, 3, {"opt.galaxy.double_stars", "opt.galaxy.wide"}}};
    constexpr int kLongTurns = 400;
    const int number = GENERATE(0, 1, 2);
    const Long& game = games[static_cast<std::size_t>(number)];
    const fs::path folder = test::unique_root("openmoo2-long-" + std::to_string(number));
    fs::create_directories(folder);
    std::array<std::vector<double>, 2> spent;  // of a turn with 13 and with 8 empires, milliseconds
    for (const std::uint8_t empires : {std::uint8_t{13}, std::uint8_t{8}}) {
        INFO("game " << number << ", empires " << int{empires});
        auto g = at_menu(data, rules, folder, kModern);
        g->options.seed = 647U + static_cast<std::uint32_t>(number);
        auto enabled = sim::preset_options(sim::rule_option_registry(), sim::RuleMode::remake,
                                           sim::default_preset(sim::RuleMode::remake));
        enabled.insert(enabled.end(), game.galaxy.begin(), game.galaxy.end());
        g->session.new_game_rule_options = enabled;
        sim::NewGameSettings s;
        s.players = empires;
        s.galaxy_size = game.size;
        s.difficulty = game.difficulty;
        s.tactical_combat = game.tactical;
        const auto map = app::start_new_game(g->options, g->session, s, app::NewGameChoices{0, "RULER", 0, {}});
        INFO((map ? std::string{} : map.error()));
        REQUIRE(map);
        save::SaveFile first = *g->session.save;
        first.players[0].raw[save::kSeatControlOffset] = 0;  // the computer plays the human's empire too
        g->session.save = std::make_shared<const save::SaveFile>(std::move(first));
        const fs::path start = folder / "START.omsave";
        REQUIRE(app::write_game_save(g->session, *g->session.save, start).empty());
        auto through = open(start, data, kModern, rules, folder);
        auto left = empires == 13 ? open(start, data, kModern, rules, folder) : nullptr;
        int loads = 0;
        for (int turn = 1; turn <= kLongTurns; ++turn) {
            INFO("turn " << turn);
            const auto from = Clock::now();
            end_turn(*through);
            spent[empires == 13 ? 0 : 1].push_back(
                std::chrono::duration<double, std::milli>(Clock::now() - from).count());
            if (!left) {
                continue;
            }
            end_turn(*left);
            if (turn % 25 == 0) {
                const fs::path held = folder / "HELD.omsave";
                REQUIRE(app::write_game_save(left->session, *left->session.save, held).empty());
                left = open(held, data, kModern, rules, folder);
                ++loads;
            }
            const bool equal = app::replay_image(*left->session.save) == app::replay_image(*through->session.save);
            if (!equal) {
                INFO("first difference: " << first_difference(*left->session.save, *through->session.save));
                REQUIRE(equal);
            }
        }
        const save::SaveFile& end = *through->session.save;
        WARN("game " << number << ", " << int{empires} << " empires, " << end.star_count << " stars: stardate x 10 "
                     << end.header.stardate_x10 << ", " << living(end) << " empires left, "
                     << std::ranges::count_if(end.colonies, [](const save::Colony& c) { return c.used(); })
                     << " colonies, "
                     << std::ranges::count_if(end.ships, [](const save::Ship& ship) { return ship.used(); })
                     << " ships, " << loads << " loads");
    }
    // The mean and the slowest turn of every hundred.
    for (int part = 0; part < 4; ++part) {
        std::string line = "turns " + std::to_string(part * 100 + 1) + " to " + std::to_string(part * 100 + 100) + ":";
        for (std::size_t k = 0; k < 2; ++k) {
            const auto from = spent[k].begin() + part * 100;
            const double sum = std::accumulate(from, from + 100, 0.0);
            line += (k == 0 ? " 13 empires " : "; 8 empires ") + std::to_string(sum / 100) + " ms, slowest " +
                    std::to_string(*std::max_element(from, from + 100));
        }
        WARN("game " << number << ", " << line);
    }
    fs::remove_all(folder);
}

TEST_CASE("wide game: 13 empires play only in the Remake, and only where they have room (#585)",
          "[app][wide-game][data]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    if (data.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    auto loaded = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(loaded);
    const Rules rules = std::make_shared<const content::GameRules>(std::move(*loaded));
    const fs::path folder = test::unique_root("openmoo2-new-wide-refused");
    fs::create_directories(folder);
    sim::NewGameSettings s;
    s.players = 13;
    s.galaxy_size = 0;
    for (const auto mode : {kModern, save::SidecarMode::classic}) {
        const bool classic = mode == save::SidecarMode::classic;
        for (const auto& [language, words] :
             {std::pair<Language, std::string>{Language::english, classic ? "Classic has 8" : "room for 13 empires"},
              {Language::german, classic ? "Classic hat h" : "in der 13 Reiche Platz haben"}}) {
            auto g = at_menu(data, rules, folder, mode);
            g->session.language = language;
            g->options.seed = 585;
            const auto map =
                app::start_new_game(g->options, g->session, s, app::NewGameChoices{0, "RULER", 0, std::nullopt});
            REQUIRE_FALSE(map);
            CHECK(map.error().find(words) != std::string::npos);
            CHECK(g->session.data_notice.find(words) != std::string::npos);  // the window that says it
            CHECK_FALSE(g->session.save);
        }
    }
    fs::remove_all(folder);
}

// The game with a random number is, byte for byte, the game of the same seed with that number chosen by hand: the draw
// takes nothing from the game's random numbers. And no text on the way tells the number.
TEST_CASE("new game: a random number of empires is a game like any other (#705)", "[app][wide-game][data]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    if (data.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    auto loaded = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(loaded);
    const Rules rules = std::make_shared<const content::GameRules>(std::move(*loaded));
    const fs::path folder = test::unique_root("openmoo2-new-random");
    fs::create_directories(folder);
    const auto play = [&](std::uint32_t seed, bool random, std::uint8_t players, save::SidecarMode mode) {
        auto g = at_menu(data, rules, folder, mode);
        g->options.seed = seed;
        sim::NewGameSettings s;
        s.players = players;
        s.random_players = random;
        const auto map = app::start_new_game(g->options, g->session, s, app::NewGameChoices{0, "RULER", 0, {}});
        INFO((map ? std::string{} : map.error()));
        REQUIRE(map);
        return *g->session.save;
    };
    std::set<int> numbers;
    for (std::uint32_t seed = 705; seed < 717; ++seed) {
        CAPTURE(seed);
        const save::SaveFile drawn = play(seed, true, 13, kModern);
        const auto players = static_cast<std::uint8_t>(drawn.player_count);
        CHECK(players == sim::draw_players(seed, 2, 13));
        CHECK((app::replay_image(drawn) == app::replay_image(play(seed, false, players, kModern))));
        numbers.insert(players);
    }
    CHECK(numbers.size() > 4);
    // Classic knows no random number: the setting is ignored there.
    CHECK(play(705, true, 5, save::SidecarMode::classic).player_count == 5);

    // The log says at its usual level that the number is secret (#1263), the detailed one names it under a mark. A
    // number chosen by hand stands there as ever.
    for (const bool random : {true, false}) {
        CAPTURE(random);
        test::log_to(folder / "x.log");
        const int players = play(709, random, 13, kModern).player_count;
        const auto has = [](const std::string& line, const std::string& words) {
            return line.find(words) != std::string::npos;
        };
        int told = 0;
        int secret = 0;
        int marked = 0;
        for (const std::string& line : test::end_log(folder / "x.log")) {
            const bool usual = !has(line, "DEBUG") && !has(line, "TRACE");
            told += usual && (has(line, std::format("{} players", players)) ||
                              has(line, std::format("{} empires", players)))
                        ? 1
                        : 0;
            secret += usual && has(line, "a secret number of players") ? 1 : 0;
            marked += has(line, std::format("the player shall not know it: {} empires", players)) ? 1 : 0;
        }
        CHECK(told == (random ? 0 : 2));
        CHECK(secret == (random ? 2 : 0));
        CHECK(marked == (random ? 1 : 0));
    }
    fs::remove_all(folder);
}

// A game begun without any rule has the place for them from its first turn on, not only after a load (#1508).
TEST_CASE("new game: begun without rules it can get some at once, in the Remake only (#1508)",
          "[app][rules][running][data]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    if (data.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    auto loaded = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(loaded);
    const Rules rules = std::make_shared<const content::GameRules>(std::move(*loaded));
    const fs::path folder = test::unique_root("openmoo2-new-without-rules");
    fs::create_directories(folder);
    for (const save::SidecarMode mode : {kModern, save::SidecarMode::classic}) {
        const bool remake = mode == kModern;
        INFO((remake ? "Remake" : "Classic"));
        auto g = at_menu(data, rules, folder, mode);
        app::Session& s = g->session;
        g->options.seed = 1508U;
        s.new_game_rule_options.clear();
        const auto map =
            app::start_new_game(g->options, s, sim::NewGameSettings{}, app::NewGameChoices{0, "RULER", 0, {}});
        INFO((map ? std::string{} : map.error()));
        REQUIRE(map);
        // No rule; the Remake's game only says that it was begun now (#1818).
        CHECK(app::active_rule_options(s).size() == (remake ? 1U : 0U));
        CHECK(s.sidecar.has_value() == remake);
        const std::vector<std::string> wanted{"fix.ui.spy_points"};
        const std::string why = app::change_running_rules(s, wanted);
        INFO(why);
        CHECK(why.empty() == remake);
        CHECK(app::rule_option_on(s, wanted.front()) == remake);
    }
    fs::remove_all(folder);
}

// An advanced start of eight empires with Tactical Combat on. The computer players' first designs: with
// fix.design.tech_of_player_zero they look at their own technologies, not at the first player's. The technologies all
// begin with are chosen as a computer player would: with fix.research.ai_quirks by the repaired choice (#995). Without
// switches the Remake starts as Classic.
TEST_CASE("new game: the first designs follow the repairs of the game (#976, #995)", "[app][wide-game][data]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    if (data.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    auto loaded = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(loaded);
    const Rules rules = std::make_shared<const content::GameRules>(std::move(*loaded));
    const fs::path folder = test::unique_root("openmoo2-new-designs");
    fs::create_directories(folder);
    const auto start = [&](std::uint32_t seed, save::SidecarMode mode, const std::vector<std::string>& options) {
        auto g = at_menu(data, rules, folder, mode);
        g->options.seed = seed;
        g->session.new_game_rule_options = options;
        sim::NewGameSettings s;
        s.players = 8;
        s.tech_level = 2;
        s.tactical_combat = true;
        const auto map = app::start_new_game(g->options, g->session, s, app::NewGameChoices{0, "RULER", 0, {}});
        INFO((map ? std::string{} : map.error()));
        REQUIRE(map);
        return *g->session.save;
    };
    // The five warship designs of an empire: player record +0x326 on, 99 bytes each.
    const auto designs = [](const save::SaveFile& game, std::size_t empire) {
        const auto& raw = game.players.at(empire).raw;
        return std::vector<std::uint8_t>(raw.begin() + 0x326, raw.begin() + 0x326 + 5 * sim::kDesignBytes);
    };
    // What an empire knows: a byte for every technology.
    const auto technologies = [](const save::SaveFile& game, std::size_t empire) {
        const auto& raw = game.players.at(empire).raw;
        return std::vector<std::uint8_t>(raw.begin() + 0x117, raw.begin() + 0x117 + sim::kResearchApps);
    };
    // Other designs draw other random numbers, so the empires after them can know other technologies: only those count
    // that know the same and still design otherwise.
    int changed = 0;
    int learned = 0;
    for (std::uint32_t seed = 976; seed < 980; ++seed) {
        CAPTURE(seed);
        const save::SaveFile plain = start(seed, kModern, {});
        const save::SaveFile fixed = start(seed, kModern, {"fix.design.tech_of_player_zero"});
        CHECK((app::replay_image(plain) == app::replay_image(start(seed, save::SidecarMode::classic, {}))));
        for (std::size_t empire = 1; empire < 8; ++empire) {
            const bool same_start = technologies(plain, empire) == technologies(fixed, empire);
            changed += same_start && designs(plain, empire) != designs(fixed, empire) ? 1 : 0;
        }
        const save::SaveFile chosen = start(seed, kModern, {"fix.research.ai_quirks"});
        for (std::size_t empire = 0; empire < 8; ++empire) {
            learned += technologies(plain, empire) != technologies(chosen, empire) ? 1 : 0;
        }
    }
    CHECK(changed > 0);
    CHECK(learned > 0);
    fs::remove_all(folder);
}

TEST_CASE("wide game: 13 empires play, save, fight and load (#573)", "[app][wide-game][data]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    const std::string file = content::environment_variable("OPENMOO2_WIDE_GAME_CASES");
    if (data.empty() || file.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_WIDE_GAME_CASES is not set");
    }
    auto loaded = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(loaded);
    const Rules rules = std::make_shared<const content::GameRules>(std::move(*loaded));
    int battles = 0;
    int lived = 0;
    for (const Case& c : read_cases(content::from_utf8(file))) {
        INFO(content::to_utf8(c.save));
        const fs::path folder = test::unique_root("openmoo2-wide-game");
        fs::create_directories(folder);
        const save::SaveFile start = load(c.save);
        both_records(start, data, rules, folder);
        if (const std::string keep = content::environment_variable("OPENMOO2_WIDE_GAME_KEEP"); !keep.empty()) {
            write(content::from_utf8(keep) / (content::to_utf8(c.save.stem()) + "-13.omsave"), many_empires(start));
            write(content::from_utf8(keep) / (content::to_utf8(c.save.stem()) + "-8.omsave"), start);
            write(content::from_utf8(keep) / (content::to_utf8(c.save.stem()) + "-colours.omsave"),
                  all_colours(many_empires(start), 0));
            write(content::from_utf8(keep) / (content::to_utf8(c.save.stem()) + "-own-colour.omsave"),
                  all_colours(many_empires(start), sim::kDataColours));
            sim::test::Places to = sim::test::kSame;
            to[1] = 12;
            write(content::from_utf8(keep) / (content::to_utf8(c.save.stem()) + "-12th.omsave"), moved(start, to));
            continue;
        }
        save::SaveFile last;
        lived += thirteen(write(folder / "MANY.omsave", many_empires(start)), data, rules, folder, last);
        two_humans(std::move(last), data, rules, folder);
        battles += battle_with_12(c, start, data, rules, folder);
        classic_refuses(c.save, data, rules, folder);
        fs::remove_all(folder);
    }
    if (content::environment_variable("OPENMOO2_WIDE_GAME_KEEP").empty()) {
        CHECK(battles > 0);
        CHECK(lived > 0);
    }
}

// The wide galaxies (#1430) as the program starts them with the player's data: the windows before the game and the game
// itself name the same number of stars, and the game is played, saved and loaded.
TEST_CASE("new game: a wide galaxy has the stars its window names, and can be saved and loaded",
          "[app][wide-game][data]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    if (data.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    auto loaded = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(loaded);
    const Rules rules = std::make_shared<const content::GameRules>(std::move(*loaded));
    const fs::path folder = test::unique_root("openmoo2-wide-shapes");
    fs::create_directories(folder);
    const std::vector<std::pair<std::string, std::size_t>> shapes{
        {"opt.galaxy.shape_16_9", 102}, {"opt.galaxy.shape_21_9", 139}, {"opt.galaxy.shape_32_9", 217}};
    for (const auto& [id, stars] : shapes) {
        INFO(id);
        auto g = at_menu(data, rules, folder, kModern);
        g->options.seed = 1430U;
        g->session.new_game_rule_options = {id};
        sim::NewGameSettings s;
        s.players = 8;
        s.galaxy_size = 3;
        const auto named = app::dimensions_of(g->session)(s.galaxy_size, sim::galaxy_options_from({id}));
        CHECK(static_cast<std::size_t>(named.stars) == stars);
        const auto map = app::start_new_game(g->options, g->session, s, app::NewGameChoices{0, "RULER", 0, {}});
        INFO((map ? std::string{} : map.error()));
        REQUIRE(map);
        CHECK(g->session.save->star_count == stars);
        REQUIRE(g->session.sidecar);
        CHECK(g->session.sidecar->options == std::vector<std::string>{id, std::string{sim::kOriginalWays}});
        for (int turn = 0; turn < 3; ++turn) {
            end_turn(*g);
        }
        const save::SaveFile again = load(write(folder / "wide.omsave", *g->session.save));
        CHECK(again.star_count == stars);
        CHECK(*save::serialize_save(again, "again") == *save::serialize_save(*g->session.save, "played"));
    }
}

// The repair of the generator says that the limit looks at the planet it is about, not that finds are spared: that is
// the Remake's alone, and Classic with the repair makes the galaxy it made before.
TEST_CASE("new game: only the Remake spares the finds at the planet limit (#2634, #2635)", "[app][wide-game][data]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    if (data.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    auto loaded = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(loaded);
    loaded->galaxy.planet_limit = 90;  // the shipped limit is never reached in Classic
    const Rules rules = std::make_shared<const content::GameRules>(std::move(*loaded));
    const fs::path folder = test::unique_root("openmoo2-new-limit");
    fs::create_directories(folder);
    for (const save::SidecarMode mode : {kModern, save::SidecarMode::classic}) {
        int lost = 0;
        for (std::uint32_t seed = 1; seed <= 12; ++seed) {
            auto g = at_menu(data, rules, folder, mode);
            g->options.seed = seed;
            g->session.new_game_rule_options = {"fix.galaxy.generator_quirks"};
            sim::NewGameSettings s;
            s.galaxy_size = 3;
            const auto map = app::start_new_game(g->options, g->session, s, app::NewGameChoices{0, "RULER", 0, {}});
            INFO((map ? std::string{} : map.error()));
            REQUIRE(map);
            const save::SaveFile& game = *g->session.save;
            for (std::size_t n = 0; n < game.stars.size(); ++n) {
                constexpr std::size_t kSpecial = 0x28;
                const int find = game.stars[n].raw[kSpecial];
                if ((find >= 4 && find <= 7) || find == 10 || find == 11) {
                    const bool there = std::ranges::any_of(game.stars[n].orbit, [&](std::uint16_t p) {
                        return p < game.planets.size() && game.planets[p].special == find;
                    });
                    lost += there ? 0 : 1;
                }
            }
        }
        INFO("Remake " << (mode == kModern) << ", finds without a planet " << lost);
        CHECK((lost > 0) == (mode == save::SidecarMode::classic));
    }
    fs::remove_all(folder);
}
