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
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../../src/core/src/config_table.hpp"
#include "../new_game_input.hpp"
#include "../ui/galaxy_fixture.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/app/moved_settings.hpp"
#include "openmoo2/app/replay_player.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/core/config_file.hpp"
#include "openmoo2/core/version.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/save/research_state.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/save/seats.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/events.hpp"
#include "openmoo2/sim/research.hpp"
#include "openmoo2/sim/rule_options.hpp"
#include "openmoo2/sim/turn.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

constexpr int kTurns = 50;
constexpr std::uint32_t kSeed = 0x0940'0050;

// Offsets in the records of the save (docs/re/formats/save.md).
constexpr std::size_t kControl = 0x28, kTechState = 0x117, kContact = 0x584, kTreaty = 0x627, kResearchField = 0x321;
constexpr int kShipKind = 0x11, kShipOwner = 0x63, kShipMode = 0x64, kShipStar = 0x65, kShipX = 0x67, kShipY = 0x69,
              kShipOfficer = 0x74;
constexpr std::uint8_t kHuman = 100, kKnown = 3, kWar = 4;
constexpr std::size_t kTechs = 212;

std::vector<std::string> recommended_rules() {
    return sim::preset_options(sim::rule_option_registry(), sim::RuleMode::remake, sim::RulePreset::recommended);
}

// A game between the humans and three computer players who are all at war, with fleets from the start and with battles
// on the battle screen, which nobody watches: AUTO fights them. The second human knows every technology.
save::SaveFile warlike_game(std::size_t humans) {
    constexpr std::array<sim::HumanSetup, 2> kSeats{{{5, 0}, {2, 3}}};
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

// A program that plays such a game.
class Program {
public:
    Program(const fs::path& data, save::SaveFile game, std::vector<std::string> rules, const ComfortSettings& stored,
            bool classic = false) {
        static const auto kRules = [] {
            auto loaded = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
            REQUIRE(loaded.has_value());
            return std::make_shared<const content::GameRules>(std::move(*loaded));
        }();
        s.rules = kRules;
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
            const auto choices = sim::Research(*research, s.rules->research).human_choices(empire);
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
    for (const std::string_view name : {"game_event_news", "ship_initiative", "battle_missile_warning", "battle_fast"}) {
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
std::vector<std::uint8_t> play_together(const fs::path& data, const std::vector<std::string>& rules,
                                        std::uint16_t ends_last) {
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
    CHECK(record.version == full_version());
    CHECK(plays(now->s, record));
    const std::string plain = full_version().substr(0, full_version().find(' '));
    for (const std::string& by : {plain, plain + " build 0123456789"}) {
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
    record.version = "0.0.0 build " + std::string{build_number()};
    CHECK_FALSE(app::ReplayPlayer::open(now->s, record).has_value());

    // Recorded before #939 with the news switched off.
    const auto before = record_of(changed([](std::string_view key) { return key == "game_event_news"; }), true);
    record = *before->s.replay.record();
    CHECK_FALSE(plays(before->s, record));  // as if it had been recorded since
    for (app::ReplayEntry& e : record.entries) {
        e.options = static_cast<std::uint16_t>(e.options & ~(1U << kPackedNewsDrawn));
    }
    CHECK(plays(before->s, record));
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
