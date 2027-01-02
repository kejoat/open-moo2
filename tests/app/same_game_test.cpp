// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The same save and the same orders give the same game (#938, #939, #940): no personal setting changes a Remake game,
// and with several humans at one computer it does not matter who of them ends the turn. The settings come from the
// table of the configuration file, so a new one is tried by itself. Made-up data; the [data] test plays the player's
// saves (MOO2_LBX_DIR, MOO2_SAVE_DIR).
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../../src/core/src/config_table.hpp"
#include "../new_game_input.hpp"
#include "../ui/galaxy_fixture.hpp"
#include "../ui/lost_press.hpp"
#include "../work_time.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/data_names.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/app/moved_settings.hpp"
#include "openmoo2/app/replay_player.hpp"
#include "openmoo2/app/replay_screen.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/core/config_file.hpp"
#include "openmoo2/core/sha256.hpp"
#include "openmoo2/core/version.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/save/research_state.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/save/seats.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/events.hpp"
#include "openmoo2/sim/remembered_rules.hpp"
#include "openmoo2/sim/research.hpp"
#include "openmoo2/sim/rule_options.hpp"
#include "openmoo2/sim/turn.hpp"
#include "openmoo2/sim/turn_calculation.hpp"
#include "openmoo2/sim/turn_reports.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

constexpr int kTurns = 50;
constexpr std::uint32_t kSeed = 0x0940'0050;

// Offsets in the records of the save (docs/re/formats/save.md).
constexpr std::size_t kTechState = 0x117, kContact = 0x584, kTreaty = 0x627, kResearchField = 0x321;
constexpr int kShipKind = 0x11, kShipOwner = 0x63, kShipMode = 0x64, kShipStar = 0x65, kShipX = 0x67, kShipY = 0x69,
              kShipOfficer = 0x74;
constexpr std::uint8_t kKnown = 3, kWar = 4;
constexpr std::size_t kTechs = 212;

std::vector<std::string> recommended_rules() {
    return sim::preset_options(sim::rule_option_registry(), sim::RuleMode::remake, sim::RulePreset::recommended);
}

// A game between the humans and computer players, five together, who are all at war, with fleets from the start and
// with battles on the battle screen, which nobody watches: AUTO fights them. The second human knows every technology.
save::SaveFile warlike_game(std::size_t humans) {
    constexpr std::array<sim::HumanSetup, 3> kSeats{{{5, 0}, {2, 3}, {7, 5}}};
    sim::NewGameSettings settings;
    settings.players = 5;
    settings.galaxy_size = 0;
    settings.tech_level = 2;
    settings.difficulty = 4;
    settings.tactical_combat = true;
    auto built = save::build_new_game_save(
        test::make_input(settings, kSeed, test::plain_picks(), std::span{kSeats}.first(humans)), "same game");
    REQUIRE(built.has_value());
    for (std::size_t p = 0; p < 5; ++p) {
        auto& raw = built->players[p].raw;
        for (std::size_t other = 0; other < 5; ++other) {
            if (other != p) {
                raw[kContact + other] = 1;
                raw[kTreaty + other] = kWar;
            }
        }
        if (humans > 1 && p == 1) {
            std::fill_n(raw.begin() + kTechState, kTechs, kKnown);
        }
    }
    return std::move(*built);
}

// The rule tables of the source, as they were read.
const std::shared_ptr<const content::GameRules>& raw_tables() {
    static const auto kRules = [] {
        auto loaded = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
        REQUIRE(loaded.has_value());
        return std::make_shared<const content::GameRules>(std::move(*loaded));
    }();
    return kRules;
}

// A program that plays such a game.
class Program {
public:
    Program(const fs::path& data, save::SaveFile game, std::vector<std::string> rules, const ComfortSettings& stored,
            bool classic = false) {
        s.rules = raw_tables();
        s.files = std::make_unique<content::DataFiles>(data);
        REQUIRE(s.files->error().empty());
        app::open_assets(s);
        s.game_mode = classic ? save::SidecarMode::classic : save::SidecarMode::modern;
        s.program_mode = s.game_mode;
        s.sidecar = save::Sidecar{};
        s.sidecar->mode = s.game_mode;
        s.sidecar->options = std::move(rules);
        s.sidecar->moved_settings = classic ? 0 : kMovedSettings;
        s.save = std::make_shared<const save::SaveFile>(std::move(game));
        s.save_name = "same game";
        s.in_game = true;
        app::apply_settings(s, effective_comfort_settings(stored, classic));
        s.first_of_april = false;  // a turn must not depend on the day of the test (#941)
    }

    // Everything of the game that a save keeps and the rules read.
    [[nodiscard]] std::vector<std::uint8_t> bytes() const {
        auto out = save::serialize_save(*s.save, "same game");
        REQUIRE(out.has_value());
        const save::Sidecar beside = app::make_sidecar(s);
        for (const std::string& option : beside.options) {
            out->insert(out->end(), option.begin(), option.end());
        }
        out->insert(out->end(), beside.invader_prices.begin(), beside.invader_prices.end());
        return std::move(*out);
    }

    // What a human orders in a turn: a tax rate, a research field when he has none, a building for each colony.
    void give_orders(std::uint16_t empire, std::uint32_t roll) {
        const auto give = [&](const auto& order) {
            return app::issue_command(s, sim::Command{.player = empire, .order = order}).ok();
        };
        (void)give(sim::SetTaxRate{.percent = static_cast<std::uint8_t>(10 * (roll % 4))});
        if (s.save->players[empire].raw[kResearchField] == 0) {
            auto research = save::to_research_state(*s.save, "same game");
            REQUIRE(research.has_value());
            const auto choices = sim::Research(*research, play_rules(s)->research).human_choices(empire);
            REQUIRE(choices.has_value());
            if (!choices->empty()) {
                const auto& pick = (*choices)[roll % choices->size()];
                (void)give(sim::ChooseResearch{.field = static_cast<std::uint8_t>(pick.field),
                                               .app = static_cast<std::uint16_t>(pick.apps.front())});
            }
        }
        for (std::uint16_t c = 0; c < s.save->header.colony_slot_high_water; ++c) {
            if (s.save->colonies[c].owner != empire) {
                continue;
            }
            for (std::uint32_t building = 0; building < 48; ++building) {
                sim::SetBuildQueue queue{.colony = c};
                queue.items.fill(-1);
                queue.items[0] = static_cast<std::int16_t>((building + roll) % 48 + 1);
                if (give(queue)) {
                    break;
                }
            }
        }
    }

    // One of the empire's ships in orbit sets out for a star.
    void move_a_ship(std::uint16_t empire, std::uint32_t roll) {
        auto state = save::to_turn_state(*s.save, "same game");
        REQUIRE(state.has_value());
        const auto stars = static_cast<std::uint32_t>(state->num_stars);
        for (int i = 0; i < state->num_ships; ++i) {
            if (state->ships.u8(i, kShipOwner) != empire || state->ships.u8(i, kShipMode) != 0) {
                continue;
            }
            for (std::uint32_t star = 0; star < stars; ++star) {
                const sim::MoveShips order{.ships = {static_cast<std::uint16_t>(i)},
                                           .star = static_cast<std::uint8_t>((roll * 7 + star) % stars)};
                if (app::issue_command(s, sim::Command{.player = empire, .order = order}).ok()) {
                    return;
                }
            }
        }
    }

    // The end of the turn, with everything it tells read away. The humans attack the ships of the first enemy at a
    // star, since early in a game the computer players seldom dare to; counts the battles of the humans.
    void end_turn() {
        sim::TurnHooks hooks;
        hooks.battle_attacked = [this](sim::TurnState&, sim::EconomyState&, int, int, int, int) { ++battles; };
        if (humans_attack) {
            hooks.battle_target = [this](sim::TurnState& turn, sim::EconomyState& tables, int star, int human) {
                for (int i = 0; i < turn.num_ships; ++i) {
                    const int owner = tables.ships.u8(i, kShipOwner);
                    if (owner != human && owner < turn.num_players && tables.ships.u8(i, kShipMode) == 0 &&
                        tables.ships.u16(i, kShipStar) == star && tables.ships.u8(i, kShipKind) == 0) {
                        ++battles;
                        return std::pair{owner, -1};
                    }
                }
                return std::pair{-1, -1};
            };
        }
        const std::string error = app::end_turn(s, hooks);
        INFO(error);
        REQUIRE(error.empty());
        s.pending_reports.clear();
        s.pending_news.clear();
        s.pending_effects.clear();
        s.pending_invaders.reset();
        s.pending_summary = false;
        s.data_notice.clear();
    }

    app::Session s{};
    bool humans_attack = true;  // off: turns without a decision, which a recording holds as turns
    int battles = 0;
};

// Something to fight about and to tell at the start of every fifth turn: the warships the game began with, every second
// one now the human's, stand at his home again, also those that were lost, and an event that comes with news begins.
// What changes depends on the game alone. `fleet` keeps the ships between the calls: slot and record.
using Fleet = std::vector<std::pair<int, std::vector<std::uint8_t>>>;
void stir_up(app::Session& s, int turn, Fleet& fleet) {
    if (turn % 5 != 0) {
        return;
    }
    auto next = std::make_shared<save::SaveFile>(*s.save);
    int home = -1;
    for (const save::Colony& c : next->colonies) {
        if (c.owner == 0) {
            home = next->planets[c.planet].star;
            break;
        }
    }
    if (home < 0) {
        return;
    }
    const save::Star& star = next->stars[static_cast<std::size_t>(home)];
    auto state = save::to_turn_state(*next, "same game");
    REQUIRE(state.has_value());
    sim::RecordTable& ships = state->ships;
    if (turn == 0) {
        for (int i = 0; i < state->num_ships; ++i) {
            if (ships.u8(i, kShipMode) == 0 && ships.u8(i, kShipKind) == 0 && ships.i16(i, kShipOfficer) < 0 &&
                ships.u8(i, kShipOwner) < state->num_players) {
                const auto record = ships.record(i);
                fleet.emplace_back(i, std::vector<std::uint8_t>(record.begin(), record.end()));
                if (fleet.size() % 2 == 0) {
                    fleet.back().second[static_cast<std::size_t>(kShipOwner)] = 0;
                }
            }
        }
    }
    for (const auto& [slot, record] : fleet) {
        // A lost ship left its slot free (mode 5); one that flies, or whose slot has a new ship, is left alone.
        const int mode = ships.u8(slot, kShipMode);
        if (turn != 0 && mode != 5 && (mode != 0 || ships.u8(slot, kShipOwner) != record[kShipOwner])) {
            continue;
        }
        for (std::size_t at = 0; at < record.size(); ++at) {
            ships.w8(slot, static_cast<int>(at), record[at]);
        }
        ships.w16(slot, kShipStar, home);
        ships.w16(slot, kShipX, star.x);
        ships.w16(slot, kShipY, star.y);
    }
    // An event of the whole galaxy, as the turn itself fills in a new one: state 1, no empire, no star.
    constexpr int kSlot = 9;
    state->events.w8(kSlot, 0, 0xFF);
    state->events.w8(kSlot, 1, sim::ev_new);
    state->events.w8(kSlot, 2, 0);
    state->events.w16(kSlot, 3, 0xFFFF);
    REQUIRE_FALSE(save::apply_turn_state(*next, *state, "same game").has_value());
    s.save = std::move(next);
}

// One human, `turns` turns; after each `look` sees the game and may say that it is enough.
int play_alone(Program& p, int turns, const std::function<bool(int, const std::vector<std::uint8_t>&)>& look) {
    Fleet fleet;
    for (int turn = 0; turn < turns; ++turn) {
        stir_up(p.s, turn, fleet);
        p.give_orders(0, static_cast<std::uint32_t>(turn * 5));
        p.end_turn();
        if (!look(turn, p.bytes())) {
            break;
        }
        if (p.s.game_end) {
            break;
        }
    }
    return p.battles;
}

// The game after every turn.
using Course = std::vector<std::vector<std::uint8_t>>;
Course course_of(const fs::path& data, const save::SaveFile& game, const std::vector<std::string>& rules,
                 const ComfortSettings& stored, bool classic, int* battles = nullptr) {
    Course out;
    Program p(data, game, rules, stored, classic);
    const int seen = play_alone(p, kTurns, [&out](int, const std::vector<std::uint8_t>& bytes) {
        out.push_back(bytes);
        return true;
    });
    if (battles != nullptr) {
        *battles = seen;
    }
    return out;
}

// The first turn whose end is another one with these settings; -1 = none.
int differs_after(const fs::path& data, const save::SaveFile& game, const std::vector<std::string>& rules,
                  const ComfortSettings& stored, bool classic, const Course& as) {
    int first = -1;
    Program p(data, game, rules, stored, classic);
    (void)play_alone(p, static_cast<int>(as.size()), [&](int turn, const std::vector<std::uint8_t>& bytes) {
        if (bytes != as[static_cast<std::size_t>(turn)]) {
            first = turn;
        }
        return first < 0;
    });
    return first;
}

// The defaults with the settings `which` at another allowed value, as the file explains it.
ComfortSettings changed(const std::function<bool(std::string_view)>& which, std::size_t* count = nullptr) {
    PlayerConfig config;
    for (const config_detail::Key& key : config_detail::table()) {
        if (which(key.name)) {
            INFO(key.name << " = " << key.example);
            REQUIRE(key.read(config, key.example));
            if (count != nullptr) {
                ++*count;
            }
        }
    }
    return config.comfort;
}

}  // namespace

TEST_CASE("same game: no personal setting changes a game of the Remake (#939, #940)", "[app][same-game]") {
    const fs::path data = test::make_galaxy_data("openmoo2-same-game");
    const save::SaveFile game = warlike_game(1);
    const std::vector<std::string> rules = recommended_rules();
    int battles = 0;
    const Course as = course_of(data, game, rules, {}, false, &battles);
    // Apart from the question of this test: a game without fights could not show a setting that counts in them.
    if (as.size() < 20 || battles < 5) {
        FAIL("the test itself is too weak, no setting is to blame: too few battles or turns ("
             << battles << " battles in " << as.size() << " turns)");
    }

    INFO(battles << " battles in " << as.size() << " turns");
    // All at once first; only when that is another game each one alone, to name it.
    std::size_t count = 0;
    const ComfortSettings all = changed([](std::string_view) { return true; }, &count);
    CHECK(count > 100);
    CHECK(all.game.ship_initiative);
    CHECK_FALSE(all.game.event_news);
    CHECK_FALSE(all.game.battle.missile_warning);
    CHECK(all.game.battle.fast);
    if (const int first = differs_after(data, game, rules, all, false, as); first >= 0) {
        for (const config_detail::Key& key : config_detail::table()) {
            INFO("THE GAMES DIFFER: the setting " << key.name << " changes the game");
            CHECK(differs_after(data, game, rules, changed([&](std::string_view k) { return k == key.name; }), false,
                                as) == -1);
        }
        FAIL_CHECK("THE GAMES DIFFER: the settings together change the game, first in turn " << first);
    }
}

// The same test sees the settings that do count in Classic, where the original keeps them with the player: they are not
// repaired there, and this shows that the test above would find one.
TEST_CASE("same game: Classic keeps the original's settings that count (#939, #940)", "[app][same-game]") {
    const fs::path data = test::make_galaxy_data("openmoo2-same-game-classic");
    const save::SaveFile game = warlike_game(1);
    const Course as = course_of(data, game, {}, {}, true);
    for (const std::string_view name :
         {"game_event_news", "ship_initiative", "battle_missile_warning", "battle_fast"}) {
        INFO(name);
        CHECK(differs_after(data, game, {}, changed([&](std::string_view k) { return k == name; }), true, as) >= 0);
    }
    // Ship initiative is a rule in the Remake: there it does change the game.
    std::vector<std::string> rules = recommended_rules();
    const Course without = course_of(data, game, rules, {}, false);
    save::Sidecar chosen{.options = rules};
    app::set_ship_initiative(chosen, true);
    CHECK(std::ranges::is_sorted(chosen.options));
    CHECK(differs_after(data, game, chosen.options, {}, false, without) >= 0);
}

namespace {

// Two humans at one computer give the same orders in the same sequence; then the first or the second ends the turn
// last.
// `look` sees the game after every turn.
std::vector<std::uint8_t> play_together(const fs::path& data, const std::vector<std::string>& rules,
                                        std::uint16_t ends_last,
                                        const std::function<void(const app::Session&)>& look = {}) {
    Program p(data, warlike_game(2), rules, {});
    REQUIRE(app::hotseat_game(p.s));
    const auto sit = [&p](std::uint16_t empire) {
        const auto map = app::take_seat(p.s, empire, "same game");
        INFO((map ? std::string{} : map.error()));
        REQUIRE(map.has_value());
    };
    for (int turn = 0; turn < kTurns && !p.s.game_end; ++turn) {
        if (save::living_seats(*p.s.save).size() < 2) {
            break;
        }
        for (const std::uint16_t empire : {std::uint16_t{0}, std::uint16_t{1}}) {
            sit(empire);
            p.give_orders(empire, static_cast<std::uint32_t>(turn * 5 + empire * 3));
        }
        for (const std::uint16_t empire : {static_cast<std::uint16_t>(1 - ends_last), ends_last}) {
            sit(empire);
            (void)app::finish_seat(p.s);
        }
        p.end_turn();
        if (look) {
            look(p.s);
        }
    }
    // Who sits there is no part of the question: the first human again.
    sit(0);
    sit(1);
    sit(0);
    INFO(p.s.save->header.stardate_x10);
    REQUIRE(p.s.save->header.stardate_x10 >= 35020);
    return p.bytes();
}

}  // namespace

TEST_CASE("same game: it does not matter who of the humans ends the turn last (#938)", "[app][same-game][hotseat]") {
    const fs::path data = test::make_galaxy_data("openmoo2-same-game-seats");
    std::vector<std::string> rules = recommended_rules();
    CHECK(play_together(data, rules, 0) == play_together(data, rules, 1));
    // Without the repair it does: the computer players design by the prices of whoever sat there last.
    REQUIRE(std::erase(rules, "fix.design.own_prices") == 1);
    CHECK(play_together(data, rules, 0) != play_together(data, rules, 1));
}

namespace {

// What makes the luck of a turn depend on people, before every turn: the game begins with a luck that brings battles,
// waves and events at stars in plenty, it is late enough for random events and one is due, the first and the third
// human each miss one empire the others know, and with the news of every fifth turn a wave of the invaders sets out for
// the home of the first human. The next news tell of it, and it is gone before it arrives.
void tempt_luck(app::Session& s, int turn, int& wave) {
    constexpr int kShipTurns = 0x6D, kFlies = 1, kFree = 5, kStarBase = 500, kLate = 35200;
    constexpr std::uint32_t kLuck = 23757;  // 34 battles, 5 waves, 48 turns of an event at a star; most have as many
    auto next = std::make_shared<save::SaveFile>(*s.save);
    auto state = save::to_turn_state(*next, "same game");
    REQUIRE(state.has_value());
    if (turn == 0) {
        state->stardate = kLate;
        state->rng = sim::Rng{kLuck};
    }
    state->event_world.last_event = 35000;
    state->event_world.delay = 100;
    state->players.w8(0, static_cast<int>(kContact) + 3, 0);
    state->players.w8(2, static_cast<int>(kContact) + 4, 0);
    sim::RecordTable& ships = state->ships;
    if (wave >= 0) {
        ships.w8(wave, kShipMode, kFree);
        wave = -1;
    } else if (turn % 5 == 0 && state->num_ships < ships.count()) {
        int home = -1;
        for (int c = 0; c < state->num_colonies && home < 0; ++c) {
            home = state->colonies.i8(c, 0) == 0 ? state->planets.u8(state->colonies.i16(c, 2), 2) : -1;
        }
        if (home >= 0) {
            wave = state->num_ships++;
            for (int at = 0; at < static_cast<int>(ships.record(wave).size()); ++at) {
                ships.w8(wave, at, ships.u8(0, at));  // any ship; only what follows matters
            }
            ships.w8(wave, kShipOwner, sim::layout_of(state->players).code(sim::SpecialOwner::invaders));
            ships.w8(wave, kShipMode, kFlies);
            ships.w16(wave, kShipStar, kStarBase + home);
            ships.w16(wave, kShipOfficer, 0xFFFF);
            ships.w8(wave, kShipTurns, 9);
            state->invaders.last_attack = static_cast<std::uint32_t>(state->stardate);
        }
    }
    REQUIRE_FALSE(save::apply_turn_state(*next, *state, "same game").has_value());
    s.save = std::move(next);
}

// How three people sit down in a turn: each sits down, looks at the news, gives his orders and ends his turn before
// the next one comes, with his own settings.
struct Sitting {
    std::function<std::array<std::uint16_t, 3>(int)> order{};  // of a turn
    std::array<ComfortSettings, 3> settings{};                 // by empire
};

// What came of it: after every turn a check number of all that does not ask who sits there, to name the first turn that
// differs, and the whole game at the end.
struct Evening {
    std::vector<std::string> turns{};
    std::vector<std::uint8_t> game{};
    int battles = 0, waves = 0, events = 0;
};

// Colonies, planets, leaders, empires, ships and the random state. Not the stars: their marks show what one person
// knows.
std::string turn_digest(const Program& p) {
    const std::vector<std::uint8_t> all = p.bytes();
    const std::span<const std::uint8_t> game{all};
    Sha256 sha;
    sha.update(game.subspan(save::kColonyOffset, save::kStarOffset - save::kColonyOffset));
    sha.update(game.subspan(save::kLeaderOffset, save::kTailOffset - save::kLeaderOffset));
    return std::format("{} {:08X}", to_hex(sha.finish()), p.s.save->header.rng_seed);
}

Evening play_evening(const fs::path& data, const std::vector<std::string>& rules, const Sitting& how) {
    Program p(data, warlike_game(3), rules, {});
    REQUIRE(app::hotseat_game(p.s));
    const auto sit = [&](std::uint16_t empire) {
        app::apply_settings(p.s, effective_comfort_settings(how.settings.at(empire), false));
        const auto map = app::take_seat(p.s, empire, "same game");
        INFO((map ? std::string{} : map.error()));
        REQUIRE(map.has_value());
    };
    Evening out;
    Fleet fleet;
    int wave = -1;
    for (int turn = 0; turn < kTurns && !p.s.game_end; ++turn) {
        stir_up(p.s, turn, fleet);  // with news, whose opening lines are drawn by lot
        tempt_luck(p.s, turn, wave);
        for (const std::uint16_t empire : how.order(turn)) {
            const auto living = save::living_seats(*p.s.save);
            if (std::ranges::find(living, empire, &save::Seat::empire) == living.end()) {
                continue;
            }
            sit(empire);
            const auto roll = static_cast<std::uint32_t>(turn * 5 + empire * 3);
            p.give_orders(empire, roll);
            p.move_a_ship(empire, roll);
            (void)app::finish_seat(p.s);
        }
        p.end_turn();
        out.turns.push_back(turn_digest(p));
        const auto after = save::to_turn_state(*p.s.save, "same game");
        REQUIRE(after.has_value());
        sim::Rng luck = after->rng;  // whether the first human is warned when he is the first to look
        const auto notice = sim::invader_notice(sim::layout_of(after->players), after->ships, after->num_ships,
                                                after->stars, after->stardate, after->invaders.last_attack, 0, luck);
        out.waves += notice && notice->room ? 1 : 0;
        for (const int kind : {14, 15, 19, 20, 21, 22, 23, 25}) {  // those that look for a star
            out.events += after->events.u8(kind, 1) != sim::ev_free ? 1 : 0;
        }
    }
    // Who sits there now is no part of the question.
    for (const std::uint16_t empire : std::array<std::uint16_t, 4>{0, 1, 2, 0}) {
        sit(empire);
    }
    out.game = p.bytes();
    out.battles = p.battles;
    return out;
}

// The first turn after which two evenings differ; -1 = none.
int parts_after(const Evening& a, const Evening& b) {
    const auto at = std::ranges::mismatch(a.turns, b.turns);
    return at.in1 == a.turns.end() && at.in2 == b.turns.end() ? -1 : static_cast<int>(at.in1 - a.turns.begin());
}

}  // namespace

TEST_CASE("same game: three people sit down in any order, each with his own settings (#1460)",
          "[app][same-game][hotseat]") {
    const fs::path data = test::make_galaxy_data("openmoo2-same-game-three");
    const std::vector<std::string> rules = recommended_rules();
    std::array<std::uint16_t, 3> order{0, 1, 2};
    const auto always = [](const std::array<std::uint16_t, 3>& o) { return [o](int) { return o; }; };
    const Evening as = play_evening(data, rules, {.order = always(order)});
    INFO(as.battles << " battles, " << as.waves << " waves and " << as.events << " turns with an event at a star in "
                    << as.turns.size() << " turns");
    REQUIRE(as.turns.size() >= 20);
    REQUIRE(as.battles >= 5);
    REQUIRE(as.waves > 0);
    REQUIRE(as.events > 0);
    const auto same = [&as](const Evening& now) {
        CHECK(parts_after(as, now) == -1);
        CHECK(now.game == as.game);
    };
    // Every order, for the whole game.
    while (std::ranges::next_permutation(order).found) {
        INFO("order " << order[0] << order[1] << order[2]);
        same(play_evening(data, rules, {.order = always(order)}));
    }
    // Another order in every turn, and three people with different settings.
    const ComfortSettings all = changed([](std::string_view) { return true; });
    std::size_t place = 0;
    const ComfortSettings half = changed([&place](std::string_view) { return place++ % 2 == 0; });
    const auto turning = [](int turn) {
        const auto first = static_cast<std::uint16_t>(turn % 3);
        const auto step = static_cast<std::uint16_t>(turn % 2 + 1);
        return std::array<std::uint16_t, 3>{first, static_cast<std::uint16_t>((first + step) % 3),
                                            static_cast<std::uint16_t>((first + 2 * step) % 3)};
    };
    INFO("another order in every turn");
    same(play_evening(data, rules, {.order = turning}));
    INFO("with settings of their own");
    same(play_evening(data, rules, {.order = turning, .settings = {ComfortSettings{}, all, half}}));
    same(play_evening(data, rules, {.order = turning, .settings = {half, ComfortSettings{}, all}}));
}

// Without the switch, as in every game from before it and in Classic, the order goes on to count.
TEST_CASE("same game: without the repair the order of three people counts, as in the original (#1460)",
          "[app][same-game][hotseat]") {
    const fs::path data = test::make_galaxy_data("openmoo2-same-game-three-before");
    std::vector<std::string> rules = recommended_rules();
    REQUIRE(std::erase(rules, "fix.turn.order_of_people") == 1);
    // This evening's difference comes with the diplomatic events between people, which the repaired one never draws
    // (#1836).
    REQUIRE(std::erase(rules, "fix.events.diplomatic_events") == 1);
    const auto forward = [](int) { return std::array<std::uint16_t, 3>{0, 1, 2}; };
    const auto back = [](int) { return std::array<std::uint16_t, 3>{2, 1, 0}; };
    CHECK(parts_after(play_evening(data, rules, {.order = forward}), play_evening(data, rules, {.order = back})) >= 0);
}

TEST_CASE("same game: a game and a player from before ship initiative was a rule take the setting over once (#940)",
          "[app][same-game][settings]") {
    app::Session s;
    s.game_mode = save::SidecarMode::modern;
    const std::vector<std::string> with{std::string{sim::kShipInitiativeRule}};
    // A game of before: the player's setting becomes its rule, and from then on the setting says nothing.
    for (const bool on : {false, true}) {
        INFO(on);
        s.sidecar = save::Sidecar{.mode = save::SidecarMode::modern};
        s.options.ship_initiative = on;
        app::take_over_settings(s);
        CHECK(s.sidecar->options == (on ? with : std::vector<std::string>{}));
        CHECK(s.sidecar->moved_settings == kMovedSettings);
        s.options.ship_initiative = !on;
        app::take_over_settings(s);
        CHECK(app::ship_initiative(s) == on);
        CHECK(app::turn_switches(s).ship_initiative == on);
    }
    // In Classic it stays the player's setting, as in the original.
    s.game_mode = save::SidecarMode::classic;
    s.sidecar = save::Sidecar{};
    s.options.ship_initiative = true;
    app::take_over_settings(s);
    CHECK(s.sidecar->options.empty());
    CHECK(app::ship_initiative(s));

    // A new game: offered as chosen to a player who has the setting on, until he has once accepted the rules.
    s.game_mode = save::SidecarMode::modern;
    const auto offered = [&s] {
        const std::vector<std::string> rules = app::remembered_rules(s, sim::RuleMode::remake);
        CHECK(std::ranges::is_sorted(rules));
        CHECK(sim::validate_rule_options(sim::rule_option_registry(), sim::RuleMode::remake, rules).has_value());
        return std::ranges::find(rules, sim::kShipInitiativeRule) != rules.end();
    };
    CHECK(offered());
    s.last_rules_remake = std::vector<std::string>{};  // a choice of before: he has not seen this rule yet
    CHECK(offered());
    s.moved_settings = kMovedSettings;  // he has, and left it out
    CHECK_FALSE(offered());
    s.moved_settings = 0;
    s.options.ship_initiative = false;
    CHECK_FALSE(offered());
    s.options.ship_initiative = true;
    CHECK(app::remembered_rules(s, sim::RuleMode::classic) ==
          sim::preset_options(sim::rule_option_registry(), sim::RuleMode::classic, sim::RulePreset::recommended));
}

// A game with more colony and ship slots (opt.newgame.room_for_ships, #1382) is recorded and played again, and it goes
// on alike after saving and loading; Classic refuses it.
TEST_CASE("same game: a game with room for more ships is recorded, saved and loaded (#1382)",
          "[app][same-game][replay][limits]") {
    const fs::path data = test::make_galaxy_data("openmoo2-same-game-room");
    save::SaveFile game = warlike_game(1);
    REQUIRE_FALSE(game.colonies.back().used());
    REQUIRE_FALSE(game.ships.back().used());
    game.colonies.resize(360, save::Colony{game.colonies.back()});
    game.ships.resize(2000, save::Ship{game.ships.back()});
    Program p(data, game, recommended_rules(), ComfortSettings{});
    p.humans_attack = false;
    p.s.replay.load(p.s, {});
    REQUIRE(p.s.replay.recording());
    const auto play_on = [](Program& who) {
        (void)play_alone(who, 12, [](int, const std::vector<std::uint8_t>&) { return true; });
    };
    play_on(p);
    CHECK(p.s.save->ships.size() == 2000);
    REQUIRE(p.s.replay.record() != nullptr);
    const app::ReplayRecord record = *p.s.replay.record();
    CHECK(record.tables.ship_slots == 2000);
    CHECK(record.tables.colony_slots == 360);
    auto player = app::ReplayPlayer::open(p.s, record);
    INFO((player ? std::string{} : player.error()));
    REQUIRE(player.has_value());
    CHECK((*player)->go_to((*player)->turns() - 1));
    CHECK((*player)->problem().empty());
    // Saved, loaded and played on: the same game as the one that never stopped.
    const fs::path file = data / "ROOM.omsave";
    REQUIRE(app::write_game_save(p.s, *p.s.save, file).empty());
    const auto read = save::load_save_with_sidecar(file);
    INFO((read ? std::string{} : read.error().message));
    REQUIRE(read.has_value());
    Program again(data, read->save, recommended_rules(), ComfortSettings{});
    again.humans_attack = false;
    CHECK((*save::serialize_save(*again.s.save, "a") == *save::serialize_save(*p.s.save, "b")));
    // Classic has no such game.
    app::Session classic;
    classic.rules = raw_tables();
    classic.files = std::make_unique<content::DataFiles>(data);
    app::open_assets(classic);
    classic.game_mode = save::SidecarMode::classic;
    classic.program_mode = save::SidecarMode::classic;
    app::Options options;
    for (const auto& [language, words] : {std::pair<Language, std::string>{Language::english, "Classic has 500"},
                                          {Language::german, "Classic hat h"}}) {
        classic.language = language;
        const auto refused = app::load_into_session(options, classic, file);
        REQUIRE_FALSE(refused.has_value());
        CHECK(refused.error().find(words) != std::string::npos);
    }
    fs::remove_all(data);
}

// A recording is played by the same build, by another one and by one that wrote no number yet; a difference names both
// builds. Turns from before #939 drew the news only when they were shown and are played like that.
TEST_CASE("same game: a recording knows its build and how its news were drawn (#939, #943)",
          "[app][same-game][replay]") {
    const fs::path data = test::make_galaxy_data("openmoo2-same-game-replay");
    const auto record_of = [&data](const ComfortSettings& stored, bool before_939) {
        auto p = std::make_unique<Program>(data, warlike_game(1), recommended_rules(), stored);
        p->s.news_drawn_as_shown = before_939;
        p->humans_attack = false;
        p->s.replay.load(p->s, {});
        REQUIRE(p->s.replay.recording());
        (void)play_alone(*p, kTurns, [](int, const std::vector<std::uint8_t>&) { return true; });
        REQUIRE(p->s.replay.record() != nullptr);
        return p;
    };
    const auto plays = [](const app::Session& running, const app::ReplayRecord& record,
                          std::string* problem = nullptr) {
        auto player = app::ReplayPlayer::open(running, record);
        INFO((player ? std::string{} : player.error()));
        REQUIRE(player.has_value());
        const bool all = (*player)->go_to((*player)->turns() - 1);
        if (problem != nullptr) {
            *problem = (*player)->problem();
        }
        return all;
    };
    const auto now = record_of({}, false);
    app::ReplayRecord record = *now->s.replay.record();
    CHECK(record.version == app::this_replay_program());
    CHECK(plays(now->s, record));
    const std::string plain = full_version().substr(0, full_version().find(' '));
    const std::string other = plain + " build 0123456789";
    const std::string alike = std::format("{} turns {}", other, sim::kTurnCalculation);
    for (const std::string& by : {plain, other, alike}) {
        INFO(by);
        record.version = by;
        CHECK(plays(now->s, record));
    }
    const auto turn = std::ranges::find(record.entries, app::ReplayEntry::Kind::turn, &app::ReplayEntry::kind);
    REQUIRE(turn != record.entries.end());
    turn->after[0] = static_cast<std::uint8_t>(turn->after[0] ^ 1U);
    std::string problem;
    CHECK_FALSE(plays(now->s, record, &problem));
    INFO(problem);
    CHECK(problem.find("0123456789") != std::string::npos);
    CHECK(problem.find(std::string{build_number()}) != std::string::npos);
    // Another version: with the number of its turns it is played like every other program's, without one it is refused.
    record.version = std::format("0.0.0 build {}", build_number());
    CHECK_FALSE(app::ReplayPlayer::open(now->s, record).has_value());
    const auto refused = app::ReplayPlayer::open(now->s, record);
    REQUIRE_FALSE(refused.has_value());
    CHECK(refused.error().find("cannot be played again with this one") != std::string::npos);
    record.version = std::format("0.0.0 build 0123456789 turns {}", sim::kTurnCalculation);
    CHECK(app::ReplayPlayer::open(now->s, record).has_value());

    // Recorded before #939 with the news switched off.
    const auto before = record_of(changed([](std::string_view key) { return key == "game_event_news"; }), true);
    record = *before->s.replay.record();
    CHECK_FALSE(plays(before->s, record));  // as if it had been recorded since
    for (app::ReplayEntry& e : record.entries) {
        e.options = static_cast<std::uint16_t>(e.options & ~(1U << kPackedNewsDrawn));
    }
    CHECK(plays(before->s, record));
}

namespace {

// ---- a recording that another program goes on with (#1102) ---------------------------------------------------------

// A game that is recorded; the human gives orders, but no turn asks him for a decision.
std::unique_ptr<Program> recorded(const fs::path& data) {
    auto p = std::make_unique<Program>(data, warlike_game(1), recommended_rules(), ComfortSettings{});
    p->humans_attack = false;
    p->s.replay.load(p->s, {});
    REQUIRE(p->s.replay.recording());
    CHECK(p->s.replay.record()->version == app::this_replay_program());
    return p;
}

void play(Program& p, int turns) {
    (void)play_alone(p, turns, [](int, const std::vector<std::uint8_t>&) { return true; });
}

// The game is saved, and this program loads it again. `change` sees the recording as it stands in the file.
void save_and_load(Program& p, const std::function<void(app::ReplayRecord&)>& change = {}) {
    auto saved = app::parse_replay(p.s.replay.encode(p.s, *p.s.save));
    REQUIRE(saved.has_value());
    if (change) {
        change(saved->record);
    }
    p.s.replay.load(p.s, app::encode_replay(saved->record, saved->end));
    REQUIRE(p.s.replay.recording());
}

// What was recorded until now was the work of a program whose turns have the number `turns` (0 = none).
void by_another_program(Program& p, std::uint32_t turns) {
    save_and_load(p, [turns](app::ReplayRecord& record) {
        const std::string version = app::read_replay_program(record.version).version;
        const std::string other = turns == 0 ? version : std::format("{} build 0123456789 turns {}", version, turns);
        std::string* last = &record.version;
        for (app::ReplayEntry& e : record.entries) {
            if (e.kind == app::ReplayEntry::Kind::program) {
                last = nullptr;
                auto part = app::parse_replay_part(e.data);
                REQUIRE(part.has_value());
                part->version = other;
                e.data = app::encode_replay_part(*part);
            }
        }
        if (last != nullptr) {
            *last = other;
        }
    });
}

// The player starts the program with other rule tables, or with his own again, and loads the game.
void with_tables(Program& p, const std::string& hash) {
    auto other = std::make_shared<content::GameRules>(*raw_tables());
    other->rules_hash = hash;
    p.s.rules = std::move(other);
    save_and_load(p);
}

// The recorded entries that begin a part: with a game of their own, and only with a name.
std::pair<int, int> parts_of(const app::ReplayRecord& record) {
    std::pair<int, int> out{0, 0};
    for (const app::ReplayEntry& e : record.entries) {
        if (e.kind == app::ReplayEntry::Kind::program) {
            const auto part = app::parse_replay_part(e.data);
            REQUIRE(part.has_value());
            ++(part->start.empty() ? out.second : out.first);
        }
    }
    return out;
}

std::unique_ptr<app::ReplayPlayer> watch(const app::Session& running, const app::ReplayRecord& record) {
    auto player = app::ReplayPlayer::open(running, record);
    INFO((player ? std::string{} : player.error()));
    REQUIRE(player.has_value());
    return std::move(*player);
}

// Every turn one after the other: nothing is jumped over.
bool all_turns(app::ReplayPlayer& player) {
    while (player.turn() + 1 < player.turns()) {
        if (!player.next_turn()) {
            return false;
        }
    }
    return player.problem().empty();
}

// Entry `n` of a kind says something else than what comes out.
app::ReplayRecord spoilt(app::ReplayRecord record, app::ReplayEntry::Kind kind, std::size_t n) {
    std::size_t seen = 0;
    for (app::ReplayEntry& e : record.entries) {
        if (e.kind == kind && seen++ == n) {
            e.rng ^= 1U;
            e.after[0] = static_cast<std::uint8_t>(e.after[0] ^ 1U);
            return record;
        }
    }
    throw std::logic_error("the recording has no entry " + std::to_string(n) + " of the kind");
}

}  // namespace

TEST_CASE("replay: a recording says which program calculated its turns (#1102)", "[app][replay]") {
    const app::ReplayProgram here = app::read_replay_program(app::this_replay_program());
    CHECK("OpenMOO2 " + here.version == version_string());
    CHECK(here.build == build_number());
    CHECK(here.turns == sim::kTurnCalculation);
    const app::ReplayProgram older = app::read_replay_program("0.1.0 build 3f2a91c04d");
    CHECK(older.version == "0.1.0");
    CHECK(older.build == "3f2a91c04d");
    CHECK(older.turns == 0);
    CHECK(app::read_replay_program("0.1.0").version == "0.1.0");
    CHECK(app::read_replay_program("0.1.0").build.empty());
    CHECK(app::read_replay_program("").version.empty());
    CHECK(app::read_replay_program("1.0.0 turns x").turns == 0);
    // A part comes back as it was; a cut one is damage.
    const app::ReplayPart part{.version = "a", .rules_hash = "b", .invader_prices = "", .start = {1, 2, 3}};
    const app::ReplayBytes bytes = app::encode_replay_part(part);
    const auto back = app::parse_replay_part(bytes);
    REQUIRE(back.has_value());
    CHECK(back->version == "a");
    CHECK(back->start == part.start);
    for (std::size_t size = 0; size < bytes.size(); ++size) {
        CHECK_FALSE(app::parse_replay_part(std::span{bytes}.first(size)).has_value());
    }
}

// The picture of the game at the change has its names in other signs than the turns before it left them.
// Classic with other data leaves the names as they are: the part it adds says its own language, not theirs.
TEST_CASE("replay: names of a third language are found behind a part of Classic (#2149)",
          "[app][replay][same-game][names]") {
    const fs::path data = test::make_galaxy_data("openmoo2-replay-three-letters");
    const auto p = recorded(data);
    for (const char* file : {"ESTRINGS.LBX", "HESTRNGS.LBX"}) {
        fs::copy_file(data / file, data / (file[0] == 'E' ? "ESTRFREN.LBX" : "HFSTRNGS.LBX"));
    }
    const auto speaks = [](app::Session& s, DataLanguage language) {
        s.assets.reset();
        s.files = std::make_unique<content::DataFiles>(s.files->dir());
        s.files->choose_language(language);
        app::open_assets(s);
        REQUIRE(app::names_language(s) == language);
    };
    const auto goes_on_in = [&](DataLanguage from, DataLanguage to) {
        const auto bytes = p->s.replay.encode(p->s, *p->s.save);
        speaks(p->s, to);
        p->s.names_in = from;
        p->s.replay.load(p->s, bytes);
        REQUIRE(p->s.replay.recording());
        p->s.names_in.reset();
        auto next = std::make_shared<save::SaveFile>(*p->s.save);
        app::turn_names(*next, from, to);
        p->s.save = std::move(next);
        p->s.replay.catch_up(p->s);
    };
    speaks(p->s, DataLanguage::english);
    {
        auto next = std::make_shared<save::SaveFile>(*p->s.save);
        next->stars[0].name = "M#ll";  // in the signs of German data
        p->s.save = std::move(next);
    }
    p->s.replay.reset();
    p->s.replay.load(p->s, {});
    play(*p, 3);
    goes_on_in(DataLanguage::german, DataLanguage::french);
    CHECK(p->s.save->stars[0].name == "M\xFCll");
    goes_on_in(DataLanguage::french, DataLanguage::english);  // the made-up data have only their texts for a turn
    play(*p, 2);
    const auto player = watch(p->s, *p->s.replay.record());
    CHECK(player->go_to(5));
    INFO(player->problem());
    CHECK(player->problem().empty());
    CHECK(all_turns(*player));
}

TEST_CASE("replay: a game that went on with other data and came back is watched through the turned names (#2149)",
          "[app][replay][same-game][names]") {
    const fs::path data = test::make_galaxy_data("openmoo2-replay-letters");
    const auto p = recorded(data);
    for (const char* file : {"ESTRINGS.LBX", "HESTRNGS.LBX"}) {
        fs::copy_file(data / file, data / (file[0] == 'E' ? "ESTRGERM.LBX" : "HGSTRNGS.LBX"));
    }
    const auto speaks = [](app::Session& s, DataLanguage language) {
        s.assets.reset();
        s.files = std::make_unique<content::DataFiles>(s.files->dir());
        s.files->choose_language(language);
        app::open_assets(s);
        REQUIRE(app::names_language(s) == language);
    };
    // As a load does it: the recorder reads the game as the file has it, then the names are turned.
    const auto goes_on_in = [&](DataLanguage from, DataLanguage to) {
        const auto bytes = p->s.replay.encode(p->s, *p->s.save);
        speaks(p->s, to);
        p->s.names_in = from;
        p->s.replay.load(p->s, bytes);
        REQUIRE(p->s.replay.recording());
        p->s.names_in.reset();
        auto next = std::make_shared<save::SaveFile>(*p->s.save);
        app::turn_names(*next, from, to);
        p->s.save = std::move(next);
    };
    for (const int between : {0, 2}) {
        CAPTURE(between);
        speaks(p->s, DataLanguage::english);
        {
            auto next = std::make_shared<save::SaveFile>(*p->s.save);
            next->stars[0].name = "M\xFCll #1";
            p->s.save = std::move(next);
        }
        p->s.replay.reset();
        p->s.replay.load(p->s, {});
        play(*p, 3);
        goes_on_in(DataLanguage::english, DataLanguage::german);
        CHECK(p->s.save->stars[0].name ==
              "M#ll \xCA"
              "1");
        p->s.replay.catch_up(p->s);
        speaks(p->s, DataLanguage::english);  // the made-up data have only their texts for a turn
        play(*p, between);
        goes_on_in(DataLanguage::german, DataLanguage::english);
        play(*p, 3);
        CHECK(p->s.save->stars[0].name == "M\xFCll #1");
        CHECK(parts_of(*p->s.replay.record()) == std::pair{2, 0});
        const auto player = watch(p->s, *p->s.replay.record());
        CHECK(player->notice().empty());
        CHECK(player->go_to(3));
        if (between == 0) {
            CHECK(all_turns(*player));
        } else {
            CHECK_FALSE(player->go_to(4));
            CHECK(player->turn() == 3);
            CHECK(player->problem().find("another language") != std::string::npos);
            CHECK(player->goes_on_at() == 5U);
            CHECK(player->go_to(8));
        }
    }
}

TEST_CASE("replay: another program goes on with a recorded game (#1102)", "[app][replay][same-game]") {
    using Kind = app::ReplayEntry::Kind;
    const fs::path data = test::make_galaxy_data("openmoo2-replay-programs");
    const auto p = recorded(data);
    const std::string own = p->s.rules.identity().rules_hash;
    const std::string other(64, 'a');
    const auto record = [&p]() -> const app::ReplayRecord& { return *p->s.replay.record(); };

    SECTION("another build that calculates alike leaves its name only") {
        play(*p, 6);
        by_another_program(*p, sim::kTurnCalculation);
        play(*p, 6);
        CHECK(parts_of(record()) == std::pair{0, 1});
        const auto player = watch(p->s, record());
        CHECK(player->notice().empty());
        CHECK(player->turns() == 13);
        CHECK(all_turns(*player));
        const auto stops = watch(p->s, spoilt(record(), Kind::turn, 2));
        CHECK_FALSE(stops->go_to(12));
        CHECK(stops->problem().find("0123456789") != std::string::npos);  // it is a fault, and both builds are named
        CHECK_FALSE(stops->goes_on_at().has_value());
        CHECK_FALSE(stops->go_to(12));
        CHECK(stops->turn() == 2);
    }
    SECTION("turns calculated differently: tried, told before, and watched on from the change") {
        for (const std::uint32_t number : {0U, sim::kTurnCalculation + 1}) {
            CAPTURE(number);
            const auto q = recorded(data);
            play(*q, 6);
            by_another_program(*q, number);
            play(*q, 6);
            const app::ReplayRecord& two = *q->s.replay.record();
            CHECK(parts_of(two) == std::pair{1, 0});
            // Here both calculate alike in truth: the whole game can be watched, after one sentence.
            const auto player = watch(q->s, two);
            CHECK_FALSE(player->notice().empty());
            CHECK(player->turns() == 13);
            CHECK(all_turns(*player));
            CHECK(player->go_to(3));
            CHECK(player->turn() == 3);
            CHECK(player->problem().empty());
            // A turn that comes out differently: a plain sentence without check numbers, and +1 goes on at the change.
            const auto stops = watch(q->s, spoilt(two, Kind::turn, 2));
            CHECK_FALSE(stops->go_to(12));  // nothing is jumped over unseen
            CHECK(stops->turn() == 2);
            INFO(stops->problem());
            CHECK(stops->problem().find("instead of") == std::string::npos);
            CHECK(stops->problem().find("+1") != std::string::npos);
            REQUIRE(stops->goes_on_at().has_value());
            CHECK(*stops->goes_on_at() == 6);
            CHECK(stops->go_to(stops->turn() + 1));
            CHECK(stops->turn() == 6);
            CHECK(stops->problem().empty());
            CHECK(stops->go_to(12));
            CHECK(stops->go_to(8));
            CHECK(stops->turn() == 8);
            CHECK(stops->go_to(1));
            CHECK_FALSE(stops->go_to(3));
            // Behind the last change this very program calculated: a difference there is a fault.
            const auto late = watch(q->s, spoilt(two, Kind::turn, 9));
            CHECK_FALSE(late->go_to(12));
            CHECK(late->turn() == 9);
            CHECK(late->problem().find("instead of") != std::string::npos);
            CHECK_FALSE(late->goes_on_at().has_value());
        }
    }
    SECTION("a stop in the very turn in which the program was changed") {
        for (const int before : {0, 4}) {
            CAPTURE(before);
            const auto q = recorded(data);
            play(*q, before);
            q->give_orders(0, 3);  // orders, the save in the middle of the turn, the other program
            const auto orders = static_cast<std::size_t>(
                std::ranges::count(q->s.replay.record()->entries, Kind::order, &app::ReplayEntry::kind));
            REQUIRE(orders > 0);
            by_another_program(*q, 0);
            play(*q, 5);
            const auto turn = static_cast<std::size_t>(before);
            const auto stops = watch(q->s, spoilt(*q->s.replay.record(), Kind::order, orders - 1));
            CHECK_FALSE(stops->go_to(turn + 5));
            CHECK(stops->turn() == turn);
            INFO(stops->problem());
            CHECK(stops->problem().find("+1") != std::string::npos);
            CHECK(stops->goes_on_at() == turn);
            CHECK(stops->go_to(turn + 1));
            CHECK(stops->turn() == turn + 1);
            CHECK(stops->go_to(turn + 5));
            CHECK(stops->go_to(turn + 2));
            // The turn itself is shown as it began, not from the middle on.
            CHECK(stops->go_to(turn));
            CHECK(stops->problem().empty());
            (void)stops->next_turn();
            CHECK(stops->turn() == turn);  // the same stop again
            CHECK_FALSE(stops->problem().empty());
        }
    }
    SECTION("an update brings new rule tables: the running game is recorded anew from there") {
        // The game began with the tables of the program before; nobody has those any more.
        auto before = std::make_shared<content::GameRules>(*raw_tables());
        before->rules_hash = other;
        p->s.rules = before;
        p->s.replay.load(p->s, {});
        play(*p, 6);
        with_tables(*p, own);
        play(*p, 6);
        CHECK(parts_of(record()) == std::pair{1, 0});
        const auto player = watch(p->s, record());
        INFO(player->notice());
        CHECK(player->notice().find("begins at stardate 3500.6") != std::string::npos);
        CHECK(player->notice().find("other rule tables than the program has now") != std::string::npos);
        CHECK(player->turns() == 7);
        CHECK(all_turns(*player));
        // Before the first turn with the new tables there is one picture to see, with the same sentence.
        const auto q = recorded(data);
        q->s.rules = before;
        q->s.replay.load(q->s, {});
        play(*q, 3);
        with_tables(*q, own);
        const auto one = watch(q->s, *q->s.replay.record());
        CHECK(one->turns() == 1);
        CHECK_FALSE(one->notice().empty());
        CHECK(one->problem().empty());
        // Nothing of the old part is thrown away: it still stands in the save.
        const auto saved = app::parse_replay(p->s.replay.encode(p->s, *p->s.save));
        REQUIRE(saved.has_value());
        CHECK(std::ranges::count(saved->record.entries, Kind::turn, &app::ReplayEntry::kind) == 12);
    }
    SECTION("the update comes while the switch is off, or in Classic: the recording goes on unseen (#989)") {
        play(*p, 4);
        const ComfortFeatures on = p->s.comforts;
        p->s.comforts = ComfortFeatures::none();  // as Classic has them, too
        with_tables(*p, other);
        CHECK(p->s.replay.recording());
        play(*p, 3);
        save_and_load(*p);
        p->s.comforts = on;
        save_and_load(*p);
        play(*p, 2);
        CHECK(parts_of(record()) == std::pair{1, 0});
        const auto player = watch(p->s, record());
        CHECK(player->notice().find("begins at stardate 3500.4") != std::string::npos);
        CHECK(player->turns() == 6);  // three unseen turns and two more
        CHECK(all_turns(*player));
        // Back at the tables of before, the first four can still be watched.
        with_tables(*p, own);
        const auto back = watch(p->s, record());
        CHECK(back->notice().empty());
        CHECK(back->turns() == 10);
        CHECK(back->go_to(4));
        CHECK_FALSE(back->go_to(5));
        // Without a recording in the save none begins.
        p->s.comforts = ComfortFeatures::none();
        p->s.replay.load(p->s, {});
        CHECK_FALSE(p->s.replay.recording());
    }
    SECTION("other rule tables at the beginning are left out") {
        with_tables(*p, other);
        play(*p, 6);
        with_tables(*p, own);
        play(*p, 6);
        const auto player = watch(p->s, record());
        INFO(player->notice());
        // The part with the program's own tables before it had no turn.
        CHECK(player->turns() == 13);
        CHECK_FALSE(player->go_to(12));
        CHECK(player->turn() == 0);
        CHECK(player->problem().find("other rule tables") != std::string::npos);
        CHECK(player->goes_on_at() == 6U);
        CHECK(player->go_to(1));
        CHECK(player->turn() == 6);
        CHECK(player->go_to(12));

        app::ReplayRecord foreign = record();
        foreign.rules_hash = other;  // a recording that began with them
        const auto left = watch(p->s, foreign);
        INFO(left->notice());
        CHECK(left->notice().find("begins at stardate") != std::string::npos);
        CHECK(left->notice().find("other rule tables") != std::string::npos);
        CHECK(left->turns() == 7);
        CHECK(all_turns(*left));
        // Only such turns: refused, with a sentence.
        foreign.entries.resize(3);
        CHECK_FALSE(app::ReplayPlayer::open(p->s, foreign).has_value());
    }
    SECTION("other rule tables in the middle are a stop, what fits before them stays") {
        for (const int between : {0, 2}) {
            CAPTURE(between);
            const auto q = recorded(data);
            play(*q, 6);
            with_tables(*q, other);
            play(*q, between);
            with_tables(*q, own);
            play(*q, 6);
            const auto player = watch(q->s, *q->s.replay.record());
            CHECK(player->notice().empty());
            CHECK(player->go_to(6));
            if (between == 0) {
                CHECK(all_turns(*player));
            } else {
                CHECK_FALSE(player->go_to(9));
                CHECK(player->turn() == 6);
                CHECK(player->goes_on_at() == 8U);
                CHECK(player->go_to(7));
                CHECK(player->turn() == 8);
                CHECK(player->go_to(14));
                CHECK(player->go_to(5));
                CHECK(player->turn() == 5);
            }
        }
    }
    SECTION("data in another language are such a part, too") {
        play(*p, 3);
        save_and_load(*p, [](app::ReplayRecord& r) { ++r.language; });
        play(*p, 3);
        CHECK(parts_of(record()) == std::pair{1, 0});
        const auto player = watch(p->s, record());
        INFO(player->notice());
        CHECK(player->notice().find("another language") != std::string::npos);
        CHECK(player->turns() == 4);
        CHECK(all_turns(*player));
    }
    SECTION("saved and loaded by the same program: nothing is added") {
        play(*p, 2);
        save_and_load(*p);
        play(*p, 2);
        save_and_load(*p);
        CHECK(parts_of(record()) == std::pair{0, 0});
        CHECK(all_turns(*watch(p->s, record())));
    }
    SECTION("an order that comes out differently without a random number shows at the change of the program") {
        play(*p, 2);
        p->give_orders(0, 3);
        by_another_program(*p, sim::kTurnCalculation + 1);
        play(*p, 2);
        app::ReplayRecord wrong = record();
        for (app::ReplayEntry& e : wrong.entries) {
            if (e.kind == Kind::program) {
                auto part = app::parse_replay_part(e.data);
                REQUIRE(part.has_value());
                app::ReplayBytes image(wrong.tables.image_size, 0);
                REQUIRE(app::apply_replay_patch(image, part->start));
                image[0x25D + 0x20] =
                    static_cast<std::uint8_t>(image[0x25D + 0x20] ^ 1U);  // a byte of the first colony
                part->start = app::replay_patch(app::ReplayBytes(image.size(), 0), image);
                e.data = app::encode_replay_part(*part);
            }
        }
        wrong.version = app::this_replay_program();  // as if this very program had calculated it
        const auto player = watch(p->s, wrong);
        CHECK_FALSE(player->go_to(4));
        CHECK(player->turn() == 2);
        CHECK(player->problem().find("checksum") != std::string::npos);
    }
}

// Needs the player's pictures for the bar.
TEST_CASE("replay: V goes back to a running game, after its end it changes the view (#2428, needs MOO2_LBX_DIR)",
          "[app][replay][data]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    if (data.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const auto p = recorded(content::from_utf8(data));
    play(*p, 2);
    ui::InputEvent v;
    v.key = ui::Key::character;
    v.character = 'v';
    ui::InputEvent held = v;
    held.repeat = true;
    KeyBindings keys;
    const auto words = [&keys](const app::ReplayScreen& screen, app::ReplayButton b) {
        const render::Rect r = screen.button(b);
        return screen.tooltip({r.x + r.w / 2, r.y + r.h / 2}, keys);
    };

    auto running = app::ReplayScreen::open(p->s);
    REQUIRE(running.has_value());
    (*running)->player().session().language = Language::english;
    CHECK(words(**running, app::ReplayButton::leave) == "Leave the replay (V or Esc)");
    CHECK(words(**running, app::ReplayButton::play).empty());
    CHECK((*running)->handle(held).kind == ui::Transition::Kind::stay);
    CHECK((*running)->handle(v).kind == ui::Transition::Kind::pop);

    // The same recording, as if its last turn had ended the game.
    save_and_load(*p, [](app::ReplayRecord& record) {
        const auto last = std::find_if(record.entries.rbegin(), record.entries.rend(), [](const app::ReplayEntry& e) {
            return e.kind == app::ReplayEntry::Kind::turn || e.kind == app::ReplayEntry::Kind::taken;
        });
        REQUIRE(last != record.entries.rend());
        last->over = true;
    });
    auto over = app::ReplayScreen::open(p->s);
    REQUIRE(over.has_value());
    (*over)->player().session().language = Language::english;
    REQUIRE((*over)->player().game_over());
    const int before = (*over)->view();
    CHECK((*over)->handle(held).kind == ui::Transition::Kind::stay);
    CHECK((*over)->view() == before);
    CHECK((*over)->handle(v).kind == ui::Transition::Kind::stay);
    CHECK((*over)->view() != before);
    keys.keys[static_cast<std::size_t>(std::ranges::find(kKeyActions, "replay", &KeyAction::id) -
                                       kKeyActions.begin())] = {key_of('y'), KeyChord{}};
    CHECK(words(**over, app::ReplayButton::view) == "Next empire or the whole map (Y)");
    CHECK(words(**over, app::ReplayButton::leave) == "Leave the replay (Esc)");
}

// Clicks while a long way is played count from its goal, with the mouse as with the keys. Needs the player's pictures
// for the bar.
TEST_CASE("replay: buttons pressed on the way count from the goal (needs MOO2_LBX_DIR)", "[app][replay][data]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    if (data.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const auto p = recorded(content::from_utf8(data));
    play(*p, 24);
    auto opened = app::ReplayScreen::open(p->s);
    INFO((opened ? std::string{} : opened.error()));
    REQUIRE(opened.has_value());
    app::ReplayScreen& screen = **opened;
    // The focus is lost with a button held: nothing is pressed (#1507).
    std::vector<render::Point> bar;
    for (int b = 0; b <= static_cast<int>(app::ReplayButton::leave); ++b) {
        const render::Rect r = screen.button(static_cast<app::ReplayButton>(b));
        bar.push_back({r.x + r.w / 2, r.y + r.h / 2});
    }
    lost_press::check<app::ReplayScreen>(
        [&p]() -> std::unique_ptr<ui::Screen> {
            auto again = app::ReplayScreen::open(p->s);
            REQUIRE(again.has_value());
            return std::move(*again);
        },
        {.points = bar, .grid = false});
    const auto click = [&screen](app::ReplayButton b) {
        const render::Rect at = screen.button(b);
        for (const auto type : {ui::InputEvent::Type::mouse_down, ui::InputEvent::Type::mouse_up}) {
            ui::InputEvent e;
            e.type = type;
            e.pos = {at.x + at.w / 2, at.y + at.h / 2};
            (void)screen.handle(e);
        }
    };
    const auto arrive = [&screen] {
        for (int tick = 0; tick < 1000 && screen.player().turn() != screen.player().target(); ++tick) {
            (void)screen.tick();
        }
        (void)screen.tick();
    };
    click(app::ReplayButton::forward_ten);
    CHECK(screen.player().turn() < 10);  // still on the way
    click(app::ReplayButton::forward_ten);
    CHECK(screen.player().target() == 20);
    arrive();
    CHECK(screen.player().turn() == 20);
    click(app::ReplayButton::forward_ten);
    arrive();
    REQUIRE(screen.player().turn() == 24);  // the last turn: nothing ahead
    click(app::ReplayButton::back_ten);
    click(app::ReplayButton::forward);  // at once: the button must be lit already
    CHECK(screen.player().target() == 15);
    arrive();
    CHECK(screen.player().turn() == 15);
    CHECK(screen.player().problem().empty());
}

// Needs the player's pictures for the bar.
TEST_CASE("replay: new ships count at once, on the way back too (#1450, needs MOO2_LBX_DIR)", "[app][replay][data]") {
    constexpr int kNewShip = 0x80;
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    if (data.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    // The first turn of a quiet game, in which the warships of the human were completed; his colony waits for orders.
    auto game = save::build_new_game_save(test::make_input(3, 0, 1, 1207), "new ships");
    REQUIRE(game.has_value());
    auto state = save::to_turn_state(*game, "new ships");
    REQUIRE(state.has_value());
    int fresh = 0;
    for (int i = 0; i < state->num_ships; ++i) {
        if (state->ships.u8(i, kShipOwner) != 0 || state->ships.u8(i, kShipMode) != 0) {
            continue;
        }
        if (state->ships.u8(i, kShipKind) == 0) {
            state->ships.w8(i, kNewShip, 1);
            ++fresh;
        } else {  // a colony ship would ask whether to settle before the new ships count
            state->ships.w8(i, kShipMode, 5);
            state->ships.w16(i, kShipStar, 0xFFFF);
        }
    }
    REQUIRE(fresh > 0);
    REQUIRE_FALSE(save::apply_turn_state(*game, *state, "new ships").has_value());
    const auto p =
        std::make_unique<Program>(content::from_utf8(data), std::move(*game), recommended_rules(), ComfortSettings{});
    p->humans_attack = false;
    p->s.replay.load(p->s, {});
    p->end_turn();
    REQUIRE(p->s.new_ships_unread.command_used > 0);  // in the game a window waits first
    p->end_turn();
    auto opened = app::ReplayScreen::open(p->s);
    INFO((opened ? std::string{} : opened.error()));
    REQUIRE(opened.has_value());
    app::ReplayScreen& screen = **opened;
    const auto go = [&screen](app::ReplayButton b, std::size_t turn) {
        screen.press(b);
        for (int tick = 0; tick < 1000 && screen.player().turn() != screen.player().target(); ++tick) {
            (void)screen.tick();
        }
        (void)screen.tick();
        INFO(screen.player().problem());
        REQUIRE(screen.player().turn() == turn);
        const app::Session::NewShipsCount& held = screen.player().session().new_ships_unread;
        CHECK(held.command_points == 0);
        CHECK(held.command_used == 0);
        CHECK(held.income == 0);
        CHECK(held.leaving.empty());
    };
    go(app::ReplayButton::forward, 1);
    go(app::ReplayButton::back, 0);
}

TEST_CASE("replay: a recording is held to the game it belongs to (#1116)", "[app][replay][limits]") {
    using Kind = app::ReplayEntry::Kind;
    const fs::path data = test::make_galaxy_data("openmoo2-replay-limits");
    const auto p = recorded(data);
    play(*p, 2);
    const auto good = app::parse_replay(p->s.replay.encode(p->s, *p->s.save));
    REQUIRE(good.has_value());
    const auto entries_after_load = [&](const app::ReplayRecord& record) {
        app::ReplayRecorder recorder;
        recorder.load(p->s, app::encode_replay(record, good->end));
        REQUIRE(recorder.recording());
        return recorder.record()->entries.size();
    };
    CHECK(entries_after_load(good->record) == good->record.entries.size());
    // Another size or shape than the game's: a new recording starts.
    for (const auto& change : std::vector<std::function<void(app::ReplayRecord&)>>{
             [](app::ReplayRecord& r) { ++r.tables.image_size; }, [](app::ReplayRecord& r) { --r.tables.star_slots; },
             [](app::ReplayRecord& r) { ++r.tables.planet_slots; },
             [](app::ReplayRecord& r) { r.tables.wide = !r.tables.wide; }}) {
        app::ReplayRecord other = good->record;
        change(other);
        CHECK(entries_after_load(other) == 0);
    }
    // Very many entries: refused when no turn ends between them, else opened at once, and played in slices.
    const auto many = [&](std::size_t count, const app::ReplayBytes& start) {
        app::ReplayRecord r = good->record;
        const app::ReplayPart part{.version = r.version,
                                   .rules_hash = r.rules_hash,
                                   .language = r.language,
                                   .invader_prices = "",
                                   .start = start};
        r.entries.insert(r.entries.begin(), count,
                         app::ReplayEntry{.kind = Kind::program, .data = app::encode_replay_part(part)});
        return r;
    };
    CHECK_FALSE(app::parse_replay(app::encode_replay(many(20'001, {}), good->end)).has_value());
    const double begun = test::worked_seconds();
    const auto player = watch(p->s, many(19'000, {0, 0}));
    CHECK(test::worked_seconds() - begun < 20.0);  // generous: also with sanitizers
    player->aim(1);
    CHECK_FALSE(player->play_on());  // the first of them holds no game: a stop with a sentence
    CHECK_FALSE(player->problem().empty());
    const auto long_way = watch(p->s, many(500, {}));
    long_way->aim(2);
    int slices = 1;
    while (long_way->play_on()) {
        ++slices;
    }
    CHECK(slices > 5);
    CHECK(long_way->turn() == 2);
}

// The message of 1 April hangs on the computer's date and stands in the save (#941).
TEST_CASE("replay: a turn with the message of 1 April is played on every day (#941)", "[app][replay][same-game]") {
    using Kind = app::ReplayEntry::Kind;
    const fs::path data = test::make_galaxy_data("openmoo2-replay-april");
    for (const bool april : {false, true}) {
        CAPTURE(april);
        const auto p = recorded(data);
        p->s.first_of_april = april;
        play(*p, 26);  // over stardate 3502.4
        const app::ReplayRecord& record = *p->s.replay.record();
        CHECK(std::ranges::count(record.entries, Kind::taken, &app::ReplayEntry::kind) == (april ? 1 : 0));
        const auto player = watch(p->s, record);
        CHECK(all_turns(*player));
        INFO(player->problem());
        CHECK(player->turn() == 26);
    }
}

namespace {

// The game with another state of the turn, as if it had come to that by itself.
void change_state(app::Session& s, const std::function<void(sim::TurnState&, save::SaveFile&)>& change) {
    auto next = std::make_shared<save::SaveFile>(*s.save);
    auto state = save::to_turn_state(*next, "same game");
    REQUIRE(state.has_value());
    change(*state, *next);
    REQUIRE_FALSE(save::apply_turn_state(*next, *state, "same game").has_value());
    s.save = std::move(next);
}

// A wave of the invaders set out in the last turn, with one ship of the first human's enemy, to his home.
void send_wave(app::Session& s) {
    constexpr int kOnTheWay = 1, kTurnsLeft = 0x6D, kFlyingTo = 500;
    change_state(s, [](sim::TurnState& state, save::SaveFile& game) {
        int home = -1;
        for (const save::Colony& c : game.colonies) {
            if (c.owner == 0) {
                home = game.planets[c.planet].star;
                break;
            }
        }
        REQUIRE(home >= 0);
        int slot = 0;
        while (slot < state.num_ships &&
               (state.ships.u8(slot, kShipOwner) == 0 || state.ships.u8(slot, kShipKind) != 0)) {
            ++slot;
        }
        REQUIRE(slot < state.num_ships);
        state.ships.w8(slot, kShipOwner, sim::layout_of(state.players).code(sim::SpecialOwner::invaders));
        state.ships.w8(slot, kShipMode, kOnTheWay);
        state.ships.w16(slot, kShipStar, kFlyingTo + home);
        state.ships.w16(slot, kShipX, 0);
        state.ships.w16(slot, kShipY, 0);
        state.ships.w8(slot, kTurnsLeft, 9);
        state.invaders.last_attack = static_cast<std::uint32_t>(state.stardate);
    });
}

}  // namespace

// The warning of a wave is drawn by lot for the player who sits at the computer. Whoever watches the game through the
// eyes of another empire must not change that (#1120).
TEST_CASE("replay: the empire that is looked at changes no turn (#1120)", "[app][replay][same-game]") {
    const fs::path data = test::make_galaxy_data("openmoo2-replay-view");
    const auto p = recorded(data);
    play(*p, 1);
    send_wave(p->s);
    p->end_turn();
    play(*p, 2);
    const app::ReplayRecord& record = *p->s.replay.record();
    REQUIRE(std::ranges::count(record.entries, app::ReplayEntry::Kind::turn, &app::ReplayEntry::kind) == 4);
    for (std::uint16_t empire = 0; empire < p->s.save->player_count; ++empire) {
        CAPTURE(empire);
        const auto player = watch(p->s, record);
        while (player->turn() + 1 < player->turns()) {
            // The screen shows the map of this empire before every entry, not only before a turn.
            player->session().viewer = empire;
            if (!player->step()) {
                break;
            }
        }
        INFO(player->problem());
        CHECK(player->turn() == 4);
    }
}

// Without fix.invaders.tables_in_save the invaders' tables are those the program has in its memory, also after a load,
// and no save holds them. The first turn after a load is therefore recorded as it was (#1121).
TEST_CASE("replay: the invaders' tables of a program that loads the game are in the recording (#1121)",
          "[app][replay][same-game]") {
    using Kind = app::ReplayEntry::Kind;
    const fs::path data = test::make_galaxy_data("openmoo2-replay-tables");
    for (const bool saved : {false, true}) {
        CAPTURE(saved);
        std::vector<std::string> rules = recommended_rules();
        if (!saved) {
            REQUIRE(std::erase(rules, "fix.invaders.tables_in_save") == 1);
        }
        Program p(data, warlike_game(1), rules, {});
        p.humans_attack = false;
        p.s.replay.load(p.s, {});
        play(p, 3);
        REQUIRE(p.s.invader_prices.has_value());
        const sim::InvaderPrices own = *p.s.invader_prices;
        if (!saved) {
            // Another program loads it, in which the costs have been cut already.
            for (int& cost : p.s.invader_prices->cost) {
                cost /= 2;
            }
            p.s.invader_prices->cut = true;
        }
        save_and_load(p);
        play(p, 2);
        // The invaders have points for a ship at the lower price only.
        change_state(p.s, [&own](sim::TurnState& state, save::SaveFile&) {
            state.invaders.offense_points = static_cast<std::int16_t>(2 * *std::ranges::max_element(own.cost));
        });
        play(p, 3);
        const app::ReplayRecord& record = *p.s.replay.record();
        CHECK(std::ranges::count(record.entries, Kind::taken, &app::ReplayEntry::kind) == (saved ? 0 : 1));
        const auto player = watch(p.s, record);
        CHECK(all_turns(*player));
        INFO(player->problem());
        CHECK(player->turn() == 8);
        // Also from its middle, and from a save that is loaded once more.
        CHECK(player->go_to(4));
        CHECK(player->go_to(8));
        save_and_load(p);
        save_and_load(p);
        play(p, 1);
        CHECK(all_turns(*watch(p.s, *p.s.replay.record())));
    }
}

// A turn that waits in the save (#439) brings the tables it began with, but only after the recording has begun: so also
// one that begins anew, for another program or without a recording in the save, does not have them (#1121).
TEST_CASE("replay: the invaders' tables of a turn that waits in a save are in the recording (#1121)",
          "[app][replay][same-game]") {
    const fs::path data = test::make_galaxy_data("openmoo2-replay-waiting");
    std::vector<std::string> rules = recommended_rules();
    REQUIRE(std::erase(rules, "fix.invaders.tables_in_save") == 1);
    for (const bool recorded_before : {true, false}) {
        CAPTURE(recorded_before);
        Program p(data, warlike_game(1), rules, {});
        p.humans_attack = false;
        p.s.replay.load(p.s, {});
        play(p, 3);
        REQUIRE(p.s.invader_prices.has_value());
        const sim::InvaderPrices own = *p.s.invader_prices;
        sim::InvaderPrices cut = own;
        for (int& cost : cut.cost) {
            cost /= 2;
        }
        cut.cut = true;
        // A fresh program has no tables; those of the waiting turn come after the recording, as open_galaxy_map does
        // it.
        p.s.invader_prices.reset();
        p.s.sidecar->turn = {"a turn that waits"};
        if (recorded_before) {
            by_another_program(p, sim::kTurnCalculation + 1);
        } else {
            p.s.replay.load(p.s, {});
        }
        p.s.sidecar->turn.clear();
        p.s.invader_prices = cut;
        play(p, 1);
        change_state(p.s, [&own](sim::TurnState& state, save::SaveFile&) {
            state.invaders.offense_points = static_cast<std::int16_t>(2 * *std::ranges::max_element(own.cost));
        });
        play(p, 3);
        const auto player = watch(p.s, *p.s.replay.record());
        CHECK(all_turns(*player));
        INFO(player->problem());
        CHECK(player->turn() == (recorded_before ? 7 : 4));
    }
}

namespace {

// ---- the guard of sim::kTurnCalculation (#1102) --------------------------------------------------------------------

using Results = std::vector<std::pair<std::string, std::string>>;

// What tests/app/turn_calculation.txt holds: the number, the rule tables, the options of three recorded games as a save
// writes them, and the check numbers of what those games became.
struct TurnRecordFile {
    std::uint32_t number = 0;
    std::string rules{};
    std::vector<std::string> recommended{};
    std::vector<std::string> none{};
    Results results{};
};

const fs::path kTurnFile = fs::path(OPENMOO2_SOURCE_DIR) / "tests" / "app" / "turn_calculation.txt";

TurnRecordFile read_turn_file() {
    TurnRecordFile out;
    std::ifstream in(kTurnFile);
    REQUIRE(in);
    for (std::string line; std::getline(in, line);) {
        std::erase(line, '\r');
        const std::size_t space = line.find(' ');
        if (line.empty() || line.front() == '#' || space == std::string::npos) {
            continue;
        }
        const std::string key = line.substr(0, space);
        const std::string value = line.substr(space + 1);
        if (key == "number") {
            out.number = static_cast<std::uint32_t>(std::stoul(value));
        } else if (key == "rules") {
            out.rules = value;
        } else if (key == "recommended") {
            out.recommended.push_back(value);
        } else if (key == "none") {
            out.none.push_back(value);
        } else {
            out.results.emplace_back(key, value);
        }
    }
    return out;
}

// The games of the guard, each as one check number over all its turns. The options are those of the file: a switch that
// comes later is not in them, as it is not in a game recorded before it.
Results play_the_guard(const TurnRecordFile& file) {
    const fs::path data = test::make_galaxy_data("openmoo2-turn-calculation");
    const auto rules_of = [](const std::vector<std::string>& saved) {
        return sim::read_saved_options(sim::rule_option_registry(), saved);
    };
    const auto start = [&](std::size_t humans) {
        Program p(data, warlike_game(humans), {}, {});
        return to_hex(app::replay_digest(app::replay_image(*p.s.save)));
    };
    Results out{{"start-one", start(1)}, {"start-two", start(2)}};
    // One check number over all turns so far, noted after every tenth.
    struct Sum {
        std::string name{};
        Results& out;
        Sha256 sha{};
        int turns = 0;
        void operator()(const app::Session& s) {
            sha.update(app::replay_image(*s.save));
            if (++turns % 10 == 0) {
                out.emplace_back(std::format("{}-{}", name, turns), to_hex(Sha256{sha}.finish()));
            }
        }
    };
    const auto alone = [&](const std::string& name, const std::vector<std::string>& options) {
        Program p(data, warlike_game(1), rules_of(options), {});
        Sum sum{.name = name, .out = out};
        (void)play_alone(p, kTurns, [&](int, const std::vector<std::uint8_t>&) {
            sum(p.s);
            return true;
        });
    };
    alone("alone-recommended", file.recommended);
    alone("alone-none", file.none);
    Sum two{.name = "two-humans", .out = out};
    (void)play_together(data, rules_of(file.recommended), 1, [&](const app::Session& s) { two(s); });
    return out;
}

}  // namespace

// What a colony gets became tables after 0.172.0 (#2943). Their shipped values are those the program held itself, so a
// recording of then is still one of the same rules, and every turn of it comes out the same.
TEST_CASE("replay: a recording of 0.172.0 is watched to its end with the tables of the colonies (#2943)",
          "[app][replay][same-game]") {
    const fs::path data = test::make_galaxy_data("openmoo2-replay-0172");
    const auto p = recorded(data);
    play(*p, 12);
    app::ReplayRecord old = *p->s.replay.record();
    old.version = "0.172.0 build 0123456789 turns 22";
    old.rules_hash =
        "b2052e7528bd2e65784e1a8bd25ed4353ae23f0f9b8e3d29cea4e24f15482b4a";  // its rules, without the tables
    REQUIRE(app::read_replay_program(old.version).turns == 22);
    const auto player = watch(p->s, old);
    INFO(player->notice());
    CHECK(player->turns() == 13);
    CHECK(player->notice().empty() == (sim::kTurnCalculation == 22));
    CHECK(all_turns(*player));
    CHECK(player->problem().empty());
}

// Fails when the same orders on the same save give another game than they did, and says what to do about it.
TEST_CASE("turns: whoever changes how they are calculated raises the number (#1102)", "[app][same-game][turns]") {
    const TurnRecordFile file = read_turn_file();
    REQUIRE(file.recommended.size() > 30);
    REQUIRE(file.none.size() > 5);
    const std::string rules_now =
        Program(test::make_galaxy_data("openmoo2-turn-number"), warlike_game(1), {}, {}).s.rules.identity().rules_hash;
    const bool same_tables = rules_now == file.rules;
    const Results now = play_the_guard(file);
    const std::string renew =
        "run openmoo2_tests \"[.write-turn-calculation]\" and commit tests/app/turn_calculation.txt";
    const auto is_start = [](const auto& result) { return result.first.starts_with("start-"); };
    const auto first = std::ranges::mismatch(now, file.results);
    if (now != file.results && same_tables && file.number == sim::kTurnCalculation) {
        REQUIRE(first.in1 != now.end());
        if (is_start(*first.in1)) {
            FAIL("THE GAMES OF THIS TEST BEGIN OTHERWISE ("
                 << first.in1->first
                 << "): a new game, the map or a helper of the tests changed, not "
                    "a turn. Do NOT raise kTurnCalculation for that; "
                 << renew
                 << ". Did a turn change as well? Then see to it first, with the "
                    "old beginning.");
        }
        FAIL("THE SAME ORDERS GIVE ANOTHER GAME THAN BEFORE ("
             << first.in1->first
             << " is the first that differs), with the same switches and "
                "rule tables. Not meant? Then this is a fault, or the "
                "change needs a switch (docs/design/rule-options.md). "
                "Meant? Then raise kTurnCalculation in "
                "src/sim/include/openmoo2/sim/turn_calculation.hpp, so that "
                "recordings of before say so, and "
             << renew);
    }
    INFO("The number, a rule table or a game changed: " << renew);
    CHECK(file.number == sim::kTurnCalculation);
    CHECK(same_tables);
    CHECK(now == file.results);
}

// Writes the file anew: the numbers of today, and the options as a game that begins today has them.
TEST_CASE("turns: write tests/app/turn_calculation.txt", "[.write-turn-calculation]") {
    TurnRecordFile file;
    const auto registry = sim::rule_option_registry();
    file.recommended = sim::saved_options(registry, recommended_rules());
    file.none = sim::saved_options(registry, {});
    file.rules =
        Program(test::make_galaxy_data("openmoo2-turn-number"), warlike_game(1), {}, {}).s.rules.identity().rules_hash;
    std::string text =
        "# How turns are calculated (#1102, src/sim/include/openmoo2/sim/turn_calculation.hpp, "
        "docs/design/replay.md).\n"
        "# Written by openmoo2_tests \"[.write-turn-calculation]\", read by tests/app/same_game_test.cpp. Three "
        "made-up\n"
        "# games of 50 turns: the options they were begun with, their beginnings, and a check number after every tenth "
        "turn.\n";
    text += std::format("number {}\nrules {}\n", sim::kTurnCalculation, file.rules);
    for (const std::string& id : file.recommended) {
        text += std::format("recommended {}\n", id);
    }
    for (const std::string& id : file.none) {
        text += std::format("none {}\n", id);
    }
    for (const auto& [name, digest] : play_the_guard(file)) {
        text += std::format("{} {}\n", name, digest);
    }
    std::ofstream out(kTurnFile, std::ios::binary);
    out << text;
    REQUIRE(out.good());
}

// The player's own data: real texts, pictures and saves. Every save plays `kDataTurns` turns with the defaults and with
// every setting changed.
TEST_CASE("same game: no personal setting changes a game of the player's saves (needs MOO2_LBX_DIR)",
          "[app][same-game][data]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    const std::string saves = content::environment_variable("MOO2_SAVE_DIR");
    if (data.empty() || saves.empty()) {
        SKIP("set MOO2_LBX_DIR and MOO2_SAVE_DIR to the player's data and saves");
    }
    constexpr std::size_t kEvery = 17;  // of the saves in name order
    std::vector<fs::path> files;
    for (const fs::directory_entry& entry : fs::directory_iterator(content::from_utf8(saves))) {
        if (entry.path().extension() == ".GAM") {
            files.push_back(entry.path());
        }
    }
    std::ranges::sort(files);
    const ComfortSettings all = changed([](std::string_view) { return true; });
    std::size_t played = 0;
    for (std::size_t k = 0; k < files.size(); k += kEvery) {
        INFO(files[k].filename().string());
        auto game = save::read_save_file(files[k]);
        REQUIRE(game.has_value());
        game->header.raw[save::kTacticalOffOffset] = 0;  // battles on the battle screen
        const Course as = course_of(content::from_utf8(data), *game, recommended_rules(), {}, false);
        played += as.size();
        CHECK(differs_after(content::from_utf8(data), *game, recommended_rules(), all, false, as) == -1);
    }
    CHECK(played > 100);
}
