// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The lines of the battle step in the message log (#293): an attack on the player, a battle's report, a bombing, an
// invasion; whose log they go to and where a click on them leads. Synthetic data.
#include "../../src/app/src/battle_log.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <filesystem>
#include <memory>
#include <string_view>
#include <utility>

#include "../save/synthetic_save.hpp"
#include "../ui/galaxy_fixture.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/app/turn_events.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/planets_list.hpp"
#include "openmoo2/save/seats.hpp"
#include "openmoo2/sim/combat.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/turn.hpp"
#include "openmoo2/ui/assets.hpp"
#include "running_game.hpp"

using namespace openmoo2;
using Kind = app::BattleQuestion::Kind;

namespace {

constexpr int kPlanet = 5, kStar = 3, kColony = 2;

// Empire 0 owns colony 2 on planet 5 of star 3; the battle step holds the tables, the turn's own are empty.
struct Battle {
    app::Session session;
    std::shared_ptr<save::SaveFile> save;
    sim::TurnState turn;
    sim::EconomyState tables;

    explicit Battle(bool hotseat = false) {
        auto parsed = save::parse_save(test::loadable_galaxy_save_bytes(), "s.gam");
        REQUIRE(parsed.has_value());
        save = std::make_shared<save::SaveFile>(std::move(*parsed));
        save->header.stardate_x10 = 35012;
        save->header.raw[save::kDifficultyOffset] = 2;
        for (auto& c : save->colonies) {
            c.owner = save::kColonyFreeOwner;
            c.raw[0] = save::kColonyFreeOwner;
        }
        save->header.colony_slot_high_water = 10;
        save::set_game_mode(*save, hotseat ? save::GameMode::hotseat : save::GameMode::single);
        const std::array<const char*, 5> races{"Reds", "Blues", "Greens", "Whites", "Browns"};
        for (std::size_t p = 0; p < save->players.size(); ++p) {
            save->players[p].race = p < races.size() ? races.at(p) : "";
            save->players[p].raw[save::kSeatEliminatedOffset] = p < 5 ? 0 : 1;
            save->players[p].raw[save::kSeatControlOffset] = p == 0 || (hotseat && p < 3) ? save::kHumanControl : 0;
        }
        save->header.raw[0x2B] = save->header.raw[0x2C] = 0;  // the upper half of the date
        session.save = save;
        session.comforts = ComfortFeatures{};
        session.viewer = 0;
        auto economy = save::to_economy_state(*save);
        REQUIRE(economy.has_value());
        tables = std::move(*economy);
        tables.colonies.w8(kColony, 0, 0);
        tables.colonies.w16(kColony, 2, kPlanet);
        tables.planets.w8(kPlanet, 2, kStar);
        if (hotseat) {
            session.seats = std::make_shared<app::SeatMemory>();
            session.seats->at_computer = 0;
        }
    }
    app::BattleQuestion ask(Kind kind) {
        app::BattleQuestion q;
        q.kind = kind;
        q.turn = &turn;
        q.tables = &tables;
        q.colony = kColony;
        q.attacker = 1;
        q.defender = 0;
        return q;
    }
    void log(const app::BattleQuestion& q) { app::log_battle(session, q, *save, "Place"); }
    // The one line of a log.
    static TurnEvent only(const MessageLog& log) {
        REQUIRE(log.size() == 1);
        return log.events().front();
    }
};

bool contains(std::string_view text, std::string_view part) {
    return text.find(part) != std::string_view::npos;
}

}  // namespace

TEST_CASE("battle log: an attack on the player leaves a line that leads to the star", "[app][log]") {
    Battle b;
    app::BattleQuestion q = b.ask(Kind::attacked);
    q.star = kStar;
    b.log(q);
    const TurnEvent e = Battle::only(b.session.log);
    CHECK(e.text == "You are attacked at Place by Blues.");
    CHECK(e.kind == EventKind::fleet);
    CHECK(e.turn == 13);  // the date after this turn end, as every other line of it
    CHECK(e.place == EventPlace::star);
    CHECK(e.number == kStar);

    b.session.log.clear();
    b.session.language = Language::german;
    q.attacker = 8;  // the invaders
    b.log(q);
    CHECK(Battle::only(b.session.log).text == "Du wirst bei Place von Invasoren angegriffen.");
    b.session.log.clear();
    q.attacker = 10;
    b.log(q);
    CHECK(Battle::only(b.session.log).text == "Du wirst bei Place von Monstern angegriffen.");
    b.session.log.clear();
    q = b.ask(Kind::bombed);
    q.attacker = 10;
    b.log(q);
    CHECK(Battle::only(b.session.log).text == "Place wurde von Monstern bombardiert.");
    b.session.log.clear();
    q = b.ask(Kind::report);
    q.summary.attacker = 0;
    q.summary.defender = 10;
    b.log(q);
    CHECK(Battle::only(b.session.log).text.starts_with("Kampf bei Place: Reds gegen Monster;"));
}

TEST_CASE("battle log: the guardian is the subject when it attacks, and the object when it is attacked (#2831)",
          "[app][log]") {
    for (const bool german : {false, true}) {
        CAPTURE(german);
        Battle b;
        b.session.language = german ? Language::german : Language::english;
        const int guardian = sim::layout_for_slots(b.save->players.size()).code(sim::SpecialOwner::guardian);
        const auto line = [&b](const app::BattleQuestion& q) {
            b.session.log.clear();
            b.log(q);
            return Battle::only(b.session.log).text;
        };
        app::BattleQuestion q = b.ask(Kind::report);
        q.summary.attacker = guardian;
        q.summary.defender = 0;
        CHECK(line(q).starts_with(german ? "Kampf bei Place: der Wächter gegen Reds;"
                                         : "Battle at Place: the guardian against Reds;"));
        std::swap(q.summary.attacker, q.summary.defender);
        CHECK(line(q).starts_with(german ? "Kampf bei Place: Reds gegen den Wächter;"
                                         : "Battle at Place: Reds against the guardian;"));
        q.summary.defender = 10;  // names without an article stay as they are
        CHECK(line(q).starts_with(german ? "Kampf bei Place: Reds gegen Monster;"
                                         : "Battle at Place: Reds against monsters;"));
        std::swap(q.summary.attacker, q.summary.defender);
        CHECK(line(q).starts_with(german ? "Kampf bei Place: Monster gegen Reds;"
                                         : "Battle at Place: monsters against Reds;"));
        q = b.ask(Kind::attacked);
        q.star = kStar;
        q.attacker = guardian;
        CHECK(line(q) == (german ? "Du wirst bei Place von dem Wächter angegriffen."
                                 : "You are attacked at Place by the guardian."));
    }
}

TEST_CASE("battle log: a bombing and an invasion name the attacker and lead to the colony while it is his",
          "[app][log]") {
    Battle b;
    app::BattleQuestion q = b.ask(Kind::bombed);
    CHECK(app::battle_place_of(q).star == kStar);  // from the lent tables
    b.log(q);
    TurnEvent e = Battle::only(b.session.log);
    CHECK(e.text == "Place was bombed by Blues.");
    CHECK(e.place == EventPlace::colony);
    CHECK(e.number == kColony);
    CHECK(e.anchor == kPlanet);  // the number may be another colony's one day (#1144)

    b.session.log.clear();
    q = b.ask(Kind::invasion);
    b.log(q);
    e = Battle::only(b.session.log);
    CHECK(e.text == "Invasion of Place by Blues: the colony holds.");
    CHECK(e.place == EventPlace::colony);

    b.session.log.clear();
    q.won = true;
    b.tables.colonies.w8(kColony, 0, 1);  // it is the attacker's now
    b.log(q);
    e = Battle::only(b.session.log);
    CHECK(e.text == "Invasion of Place by Blues: the colony is lost.");
    CHECK(e.place != EventPlace::colony);

    // The player is the attacker.
    b.session.log.clear();
    q.attacker = 0;
    b.tables.colonies.w8(kColony, 0, 0);
    b.log(q);
    e = Battle::only(b.session.log);
    CHECK(e.text == "Invasion of Place by Reds: the colony is taken.");
    CHECK(e.place == EventPlace::colony);
    b.session.log.clear();
    q.won = false;
    b.tables.colonies.w8(kColony, 0, 1);
    b.log(q);
    CHECK(Battle::only(b.session.log).text == "Invasion of Place by Reds: the invasion failed.");
    b.session.log.clear();
    b.session.language = Language::german;
    b.log(q);
    CHECK(Battle::only(b.session.log).text == "Invasion von Place durch Reds: die Invasion scheiterte.");
}

TEST_CASE("battle log: the report counts the losses of both sides", "[app][log]") {
    Battle b;
    app::BattleQuestion q = b.ask(Kind::report);
    q.summary.attacker = 1;
    q.summary.defender = 0;
    q.summary.star = kStar;
    q.summary.colony = -1;
    q.summary.result = -1;
    q.summary.attacker_killed = {1, 2, 0, 0, 0, 0};
    q.summary.defender_killed = {0, 0, 1, 0, 0, 0};
    b.log(q);
    CHECK(Battle::only(b.session.log).text ==
          "Battle at Place: Blues against Reds; the defender won. Ships lost: 3 and 1.");
}

TEST_CASE("battle log: where the attacking guardian holds out nobody has won (#3045)", "[app][log]") {
    const bool repaired = GENERATE(true, false);
    CAPTURE(repaired);
    Battle b;
    b.save->stars.at(kStar).name = "Place";
    auto rules = content::load_game_rules(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    b.session.rules = std::make_shared<const content::GameRules>(std::move(*rules));
    b.session.game_mode = save::SidecarMode::modern;
    b.session.sidecar = save::Sidecar{};
    b.session.sidecar->mode = save::SidecarMode::modern;
    if (repaired) {
        b.session.sidecar->options = {"fix.combat.guardian_must_fall"};
    }
    const int guardian = sim::layout_for_slots(b.save->players.size()).code(sim::SpecialOwner::guardian);
    constexpr int kOwner = 0x63, kMode = 0x64, kAt = 0x65, kGone = 5;
    b.tables.ships.w8(0, kOwner, guardian);
    b.tables.ships.w8(0, kMode, 0);
    b.tables.ships.w16(0, kAt, kStar);
    sim::CombatSummary summary;
    summary.attacker = guardian;
    summary.defender = 0;
    summary.star = kStar;
    summary.result = -1;  // the original's result when the rounds run out
    sim::CombatState combat(1, 0, 8, 0);
    combat.attacker_player = guardian;
    combat.defender_player = 0;
    const auto line = [&](bool by_hand, int result) {
        b.session.log.clear();
        summary.result = result;
        if (by_hand) {
            app::log_tactical_battle(b.session, b.tables, combat, kStar, result);
        } else {
            app::log_computed_battle(b.session, b.tables, summary);
        }
        return Battle::only(b.session.log).text;
    };
    for (const bool by_hand : {false, true}) {
        CAPTURE(by_hand);
        b.session.language = Language::english;
        CHECK(contains(line(by_hand, -1), repaired ? "nobody won" : "the defender won"));
        CHECK(contains(line(by_hand, 1), "the attacker won"));
        b.session.language = Language::german;
        CHECK(contains(line(by_hand, -1), repaired ? "keiner siegte" : "der Verteidiger siegte"));
    }
    summary.result = -1;
    CHECK(app::told_summary(b.session, b.tables, summary).result == (repaired ? 0 : -1));
    // Classic keeps the original's words, also with this repair.
    b.session.program_mode = save::SidecarMode::classic;
    CHECK(app::told_summary(b.session, b.tables, summary).result == -1);
    b.session.program_mode = save::SidecarMode::modern;
    // Away from the star or destroyed it is beaten, and nobody else is meant.
    b.tables.ships.w8(0, kMode, kGone);
    CHECK(app::told_summary(b.session, b.tables, summary).result == -1);
    b.tables.ships.w8(0, kMode, 0);
    b.tables.ships.w16(0, kAt, kStar + 1);
    CHECK(app::told_summary(b.session, b.tables, summary).result == -1);
    b.tables.ships.w16(0, kAt, kStar);
    b.tables.ships.w8(0, kOwner, 1);
    summary.attacker = 1;
    CHECK(app::told_summary(b.session, b.tables, summary).result == -1);
}

TEST_CASE("battle log: a tactical battle leaves the same report for both players (#2633)", "[app][log][hotseat]") {
    Battle b(true);
    b.save->stars.at(kStar).name = "Place";
    // Empire 1 lost ship 1 and the captured ship 2; empire 0 the ships 3 and 7 (without a drive) and its base, which is
    // no ship. Ship 5 is there still, ship 6 escaped.
    constexpr int kCampaignShip = 0x1E, kShipOwner = 0x63, kBase = 4;
    sim::CombatState combat(8, 0, 8, 0);
    combat.attacker_player = 1;
    combat.defender_player = 0;
    auto& ships = combat.ships;
    for (int i = 0; i < combat.count; ++i) {
        ships.w16(i, kCampaignShip, i == kBase ? -1 : i);
        combat.ship_tab.w8(i, kShipOwner, i < 3 ? 1 : 0);
        ships.w8(i, sim::sf::owner, i < 2 ? 1 : 0);
        ships.w8(i, sim::sf::hull_class, i % 6);
        ships.w8(i, sim::sf::drive, i == kBase || i == 7 ? 0 : 1);
        ships.w8(i, sim::sf::removed, i == 2 || i == 5 ? 0 : 5);
    }
    ships.w8(6, sim::sf::retreating, 2);
    const auto report = [&](int result) { app::log_tactical_battle(b.session, b.tables, combat, kStar, result); };
    auto& views = b.session.seats->views;
    SECTION("Classic") {
        b.session.program_mode = save::SidecarMode::classic;
        report(-1);
        CHECK(b.session.log.empty());
        CHECK(views[1].log.empty());
    }
    SECTION("log switched off") {
        b.session.comforts.message_log = false;
        report(-1);
        CHECK(b.session.log.empty());
        CHECK(views[1].log.empty());
    }
    SECTION("Remake") {
        report(-1);
        const TurnEvent e = Battle::only(b.session.log);
        CHECK(e.text == "Battle at Place: Blues against Reds; the defender won. Ships lost: 2 and 2.");
        CHECK(e.turn == 13);
        CHECK(e.place == EventPlace::star);
        CHECK(e.number == kStar);
        CHECK(Battle::only(views[1].log).text == e.text);
        CHECK(views[2].log.empty());
        // A loaded turn that does not know whether the line was written writes none twice.
        app::log_tactical_battle(b.session, b.tables, combat, kStar, -1, 0, true);
        CHECK(b.session.log.size() == 1);
        CHECK(views[1].log.size() == 1);
        b.session.log.clear();
        app::log_tactical_battle(b.session, b.tables, combat, kStar, -1, 0, true);
        CHECK(b.session.log.size() == 1);
    }
    SECTION("the defender's mines took a ship before anybody saw it: only its owner reads of it") {
        app::log_tactical_battle(b.session, b.tables, combat, kStar, -1, 1);
        CHECK(Battle::only(b.session.log).text.ends_with("Ships lost: 1 and 2."));
        CHECK(Battle::only(views[1].log).text.ends_with("Ships lost: 2 and 2."));
    }
    SECTION("the mines took them all and no battle followed: only their owner reads of it (#2892)") {
        for (int i = 1; i < combat.count; ++i) {  // ship 1 alone, and nobody of the defender is lost
            ships.w8(i, sim::sf::removed, i == 1 ? 5 : 0);
            ships.w8(i, sim::sf::owner, combat.ship_tab.u8(i, kShipOwner));
        }
        app::log_tactical_battle(b.session, b.tables, combat, kStar, -1, 1, false, false);
        CHECK(b.session.log.empty());
        CHECK(Battle::only(views[1].log).text ==
              "Battle at Place: Blues against Reds; the defender won. Ships lost: 1 and 0.");
        CHECK(views[2].log.empty());
        views[1].log.clear();
        b.session.language = Language::german;
        app::log_tactical_battle(b.session, b.tables, combat, kStar, -1, 1, false, false);
        CHECK(Battle::only(views[1].log).text.ends_with("Verlorene Schiffe: 1 und 0."));
        // Somebody who plays alone and defends reads nothing either.
        b.session.seats.reset();
        app::log_tactical_battle(b.session, b.tables, combat, kStar, -1, 1, false, false);
        CHECK(b.session.log.empty());
        b.session.viewer = 1;
        app::log_tactical_battle(b.session, b.tables, combat, kStar, -1, 1, false, false);
        CHECK(b.session.log.size() == 1);
    }
    SECTION("the program had to fight the battle to its end") {
        sim::CombatSummary summary;
        summary.attacker = 1;
        summary.defender = 0;
        summary.star = kStar;
        summary.result = 1;
        summary.defender_killed = {0, 2, 0, 0, 0, 0};
        app::log_computed_battle(b.session, b.tables, summary);
        CHECK(Battle::only(b.session.log).text ==
              "Battle at Place: Blues against Reds; the attacker won. Ships lost: 0 and 2.");
        CHECK(Battle::only(views[1].log).text == Battle::only(b.session.log).text);
    }
    SECTION("at the home of the invaders: a captured ship without a record of the campaign is their loss") {
        const int invaders = sim::layout_for_slots(b.save->players.size()).code(sim::SpecialOwner::invaders);
        combat.defender_player = invaders;
        for (int i = 3; i < combat.count; ++i) {
            ships.w16(i, kCampaignShip, -1);
            ships.w8(i, sim::sf::drive, i == kBase ? 0 : 5);
            ships.w8(i, sim::sf::owner, i == 3 ? 1 : invaders);  // number 3 is the attacker's now
            ships.w8(i, sim::sf::original_owner, invaders);
            ships.w8(i, sim::sf::removed, i == 5 ? 5 : 0);
        }
        report(1);
        CHECK(Battle::only(views[1].log).text ==
              "Battle at Place: Blues against invaders; the attacker won. Ships lost: 2 and 2.");
        CHECK(b.session.log.empty());
    }
    SECTION("the guardian has its name") {
        combat.defender_player = sim::layout_for_slots(b.save->players.size()).code(sim::SpecialOwner::guardian);
        report(-1);
        CHECK(Battle::only(views[1].log).text.starts_with("Battle at Place: Blues against the guardian; "));
        views[1].log.clear();
        b.session.language = Language::german;
        report(-1);
        CHECK(Battle::only(views[1].log).text.starts_with("Kampf bei Place: Blues gegen den Wächter; "));
    }
    SECTION("a draw at a colony") {
        combat.colony_slot = kColony;
        combat.colony_tab = b.tables.colonies;
        b.session.language = Language::german;
        report(0);
        const TurnEvent e = Battle::only(b.session.log);
        CHECK(e.text.ends_with("Blues gegen Reds; keiner siegte. Verlorene Schiffe: 2 und 2."));
        CHECK(e.place == EventPlace::colony);
        CHECK(e.anchor == kPlanet);
        CHECK(Battle::only(views[1].log).place == EventPlace::star);
    }
}

TEST_CASE("message log: a save without the turn it was made in has no lines of that turn (#2633)",
          "[app][log][saves]") {
    auto g = test::saves::running_game("log-of-no-turn", save::SidecarMode::modern);
    auto& s = g.session;
    s.program_mode = save::SidecarMode::modern;
    constexpr int kFirstStardate = 35000;
    const int today = static_cast<int>(save::full_stardate(*s.save)) - kFirstStardate;
    s.log.clear();
    s.log.add({.kind = EventKind::fleet, .turn = today, .text = "a battle of the last turn"});
    s.log.add({.kind = EventKind::fleet, .turn = today + 1, .text = "a battle that has not happened"});
    REQUIRE(app::save_to_slot(s, 3, "log").empty());
    const auto map = app::load_into_session(g.options, s, app::game_save_path(s, s.save_dir, "SAVE3"));
    INFO((map ? std::string{} : map.error()));
    REQUIRE(map.has_value());
    REQUIRE(s.log.size() == 1);
    CHECK(s.log.events().front().text == "a battle of the last turn");
}

// One ship, or none: the sentence has no plural that could be wrong (#1936).
TEST_CASE("battle log: the losses read right with no ship and with one", "[app][log]") {
    Battle b;
    app::BattleQuestion q = b.ask(Kind::report);
    q.summary.attacker = 1;
    q.summary.defender = 0;
    q.summary.star = kStar;
    q.summary.colony = -1;
    q.summary.result = 1;
    q.summary.attacker_killed = {};
    q.summary.defender_killed = {1, 0, 0, 0, 0, 0};
    b.session.language = Language::german;
    b.log(q);
    CHECK(Battle::only(b.session.log).text.ends_with("Verlorene Schiffe: 0 und 1."));
}

TEST_CASE("battle log: technologies captured with a colony are told to the conqueror alone (#1196)", "[app][log]") {
    Battle b(true);
    app::BattleQuestion q = b.ask(Kind::captured);
    q.attacker = 1;
    q.techs = {50, 155};
    b.tables.colonies.w8(kColony, 0, 1);
    b.log(q);
    CHECK(b.session.log.empty());  // empire 0 sits at the computer
    const TurnEvent e = Battle::only(b.session.seats->views[1].log);
    CHECK(e.text == "Technologies captured with Place: 2.");  // no game data, no names
    CHECK(e.place == EventPlace::colony);
    CHECK(e.number == kColony);
    CHECK(b.session.seats->views[2].log.empty());
}

TEST_CASE("battle log: ships lost without a fight and the reward for the guardian are told (#1443)",
          "[app][log][run]") {
    // The way of a run of turns: the window is made and dropped, only its line stays.
    content::DataFiles files(test::make_galaxy_data("openmoo2-battle-lines", true));
    const auto line = [&files](const auto& change, Language language) {
        Battle b;
        b.session.assets = std::make_unique<ui::Assets>(files);
        b.session.language = language;
        app::BattleQuestion q;
        q.turn = &b.turn;
        q.tables = &b.tables;
        change(q);
        (void)app::battle_question_screen(b.session, q, b.save, std::make_shared<app::ConfirmedAttacks>(),
                                          [](app::BattleAnswer) {});
        return Battle::only(b.session.log);
    };
    const auto lost = [](app::BattleQuestion& q) {
        q.kind = Kind::noncombat;
        q.human = 0;
    };
    CHECK(line(lost, Language::english).text == "Your ships without weapons were lost to an attacker.");
    CHECK(line(lost, Language::german).text == "Deine unbewaffneten Schiffe gingen an einen Angreifer verloren.");
    CHECK(line(lost, Language::english).place == EventPlace::none);
    const auto reward = [](app::BattleQuestion& q) {
        q.kind = Kind::film;
        q.film.empire = 0;
        q.film.officer = true;
        q.film.techs = {5000, 5001};  // the made-up data have no names for them: the line counts them
    };
    CHECK(line(reward, Language::english).text ==
          "The guardian of the star is beaten. New technologies: 2. An officer joins you.");
    CHECK(line(reward, Language::german).text ==
          "Der Wächter des Sterns ist besiegt. Neue Technologien: 2. Ein Offizier schließt sich dir an.");
    // The other films show what another line tells already.
    app::BattleQuestion other;
    other.kind = Kind::film;
    other.film.kind = sim::BattleFilm::Kind::colony_devoured;
    CHECK_FALSE(app::leaves_log_line(other));
}

TEST_CASE("battle log: questions leave no line, nor does a switched off log", "[app][log]") {
    Battle b;
    for (const Kind kind : {Kind::target, Kind::choice, Kind::bombing, Kind::monster}) {
        b.log(b.ask(kind));
    }
    CHECK(b.session.log.empty());
    b.session.comforts = ComfortFeatures::none();  // Classic
    b.log(b.ask(Kind::attacked));
    CHECK(b.session.log.empty());
}

TEST_CASE("battle log: with several humans only those who took part are told", "[app][log][hotseat]") {
    Battle b(true);  // humans 0 (at the computer), 1 and 2
    b.log(b.ask(Kind::attacked));
    auto& views = b.session.seats->views;
    CHECK(b.session.log.size() == 1);  // the attacked one only
    CHECK(views[0].log.empty());       // his log is in the session while he sits there
    CHECK(views[1].log.empty());
    CHECK(views[2].log.empty());

    b.session.log.clear();
    b.session.seats->at_computer = 2;  // the uninvolved one ended the turn
    b.session.viewer = 2;
    app::BattleQuestion q = b.ask(Kind::invasion);
    b.log(q);
    CHECK(b.session.log.empty());
    CHECK(b.session.viewer == 2);
    CHECK(Battle::only(views[0].log).text == "Invasion of Place by Blues: the colony holds.");
    CHECK(Battle::only(views[1].log).text == "Invasion of Place by Blues: the invasion failed.");
    CHECK(Battle::only(views[0].log).place == EventPlace::colony);
    CHECK(Battle::only(views[1].log).place != EventPlace::colony);
}

TEST_CASE("battle log: a human's bombing is one line for him and for the bombed human", "[app][log][hotseat]") {
    Battle b(true);  // humans 0 (at the computer), 1 and 2
    app::BattleQuestion q = b.ask(Kind::bombing);
    q.colony = -1;
    q.attacker = -1;
    q.choice.colony = kColony;
    q.choice.attacker = 1;
    sim::BombRecord record{};
    q.bombing.record = &record;
    auto& views = b.session.seats->views;
    app::log_human_bombing(b.session, q, *b.save, "Place");  // left before the first hit (#2189)
    CHECK(b.session.log.empty());
    CHECK(views[1].log.empty());
    record[0x41] = 1;  // a hit has fallen
    app::log_human_bombing(b.session, q, *b.save, "Place");
    app::log_human_bombing(b.session, q, *b.save, "Place");                   // bombed again in the same turn
    CHECK(Battle::only(b.session.log).text == "Place was bombed by Blues.");  // the bombed one, at the computer
    CHECK(Battle::only(b.session.log).place == EventPlace::colony);
    CHECK(Battle::only(views[1].log).text == "Place was bombed by Blues.");  // the attacker
    CHECK(Battle::only(views[1].log).place != EventPlace::colony);
    CHECK(views[2].log.empty());

    // The bombs destroy the colony: the line does not lead to it.
    b.session.log.clear();
    record[0x42] = 1;
    app::log_human_bombing(b.session, q, *b.save, "Place");
    CHECK(Battle::only(b.session.log).place != EventPlace::colony);
}

TEST_CASE("battle log: two colonies with one name bombed in a turn are two lines (#2190)", "[app][log][hotseat]") {
    constexpr int kOtherColony = 3, kOtherPlanet = 6, kOtherStar = 4;
    for (const Language language : {Language::english, Language::german}) {
        Battle b(true);  // human 1 bombs human 0
        b.session.language = language;
        b.tables.colonies.w8(kOtherColony, 0, 0);
        b.tables.colonies.w16(kOtherColony, 2, kOtherPlanet);
        b.tables.planets.w8(kOtherPlanet, 2, kOtherStar);
        sim::BombRecord record{};
        record[0x41] = 1;
        const auto bomb = [&](int colony) {
            app::BattleQuestion q = b.ask(Kind::bombing);
            q.choice.colony = colony;
            q.choice.attacker = 1;
            q.bombing.record = &record;
            app::log_human_bombing(b.session, q, *b.save, "Place");
        };
        // Both logs as a save keeps them: the rest of the turn may follow after loading.
        const auto reload = [&b] {
            for (MessageLog* log : {&b.session.log, &b.session.seats->views[1].log}) {
                *log = MessageLog::from_lines(log->to_lines(), log->limit());
            }
        };
        bomb(kColony);
        reload();
        bomb(kOtherColony);
        reload();
        bomb(kColony);
        record[0x42] = 1;  // now it is gone: its line would lead to the star, but it is the same colony
        bomb(kColony);
        const auto& victim = b.session.log.events();
        const auto& attacker = b.session.seats->views[1].log.events();
        REQUIRE(victim.size() == 2);
        CHECK(victim[0].text == victim[1].text);
        CHECK(victim[0].number == kColony);
        CHECK(victim[1].number == kOtherColony);
        REQUIRE(attacker.size() == 2);
        CHECK(attacker[0].place == EventPlace::star);
        CHECK(attacker[0].number == kStar);
        CHECK(attacker[1].number == kOtherStar);
    }
}

TEST_CASE("battle log: the first battle at a star leads there once the turn is over (#1347)", "[app][log]") {
    Battle b;
    // Before the turn he has not been there: the session holds that game while the battles are fought.
    const auto explored = [&b](std::uint8_t empires) {
        auto next = std::make_shared<save::SaveFile>(*b.save);
        next->stars[kStar].raw[save::kStarExploredOffset] = empires;
        for (save::Player& p : next->players) {
            p.raw[save::kPlayerAllSeeingOffset] = 0;
            p.raw[save::kPlayerGalacticLoreOffset] = 0;
        }
        b.session.save = std::move(next);
    };
    const auto shown = [&b](const TurnEvent& line) {
        const auto view = app::session_galaxy_view(b.session);
        REQUIRE(view.has_value());
        return app::reachable_place(b.session, *view, line).place;
    };
    explored(0);
    app::BattleQuestion q = b.ask(Kind::report);
    q.summary.attacker = 0;
    q.summary.defender = 10;
    q.summary.star = kStar;
    q.summary.colony = -1;
    b.log(q);
    const TurnEvent line = Battle::only(b.session.log);
    CHECK(shown(line) == EventPlace::none);  // nobody has been there: no way is offered
    explored(1);                             // the turn is over: his ships were there
    CHECK(shown(line) == EventPlace::star);
    b.session.viewer = 1;  // another human at the same computer has not been there
    CHECK(shown(line) == EventPlace::none);
}
