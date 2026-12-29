// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated (#1722, docs/design/one-door.md): a person at another computer goes through the same windows after a turn
// as at one computer, one after the other, on his map, with a talk and a colony; and the game stays the same byte for
// byte. Runs when MOO2_LBX_DIR and OPENMOO2_HOTSEAT_BATTLE_SAVE are set (seat_table.hpp).
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "../../src/app/src/battle_questions.hpp"
#include "../../src/app/src/door_seat.hpp"
#include "openmoo2/app/door.hpp"
#include "openmoo2/app/rules_of_game.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/seats.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/council.hpp"
#include "openmoo2/ui/audience_screen.hpp"
#include "openmoo2/ui/council_screen.hpp"
#include "same_view.hpp"
#include "seat_table.hpp"
#include "secrets.hpp"

using namespace openmoo2;
using namespace seat_test;

namespace {

constexpr std::uint16_t kGuest = 1;

std::vector<std::uint8_t> bytes_of(const app::Session& s) {
    auto out = save::serialize_save(*s.save, "one door");
    REQUIRE(out.has_value());
    return std::move(*out);
}

// Without the bytes in the message of a failure.
bool same_game(const Table& a, const Table& b) {
    return bytes_of(a.session) == bytes_of(b.session);
}

// Reads the windows of the turn away; their names in the order in which they came.
std::vector<std::string> windows_read(Table& t) {
    std::vector<std::string> out;
    for (int n = 0; n < 60 && t.shown() != "galaxy-map"; ++n) {
        const std::string shown = t.shown();
        out.push_back(shown);
        if (shown == "leader-offer") {
            same_view::press(t, ui::Key::character, 'r');  // he does not hire him
            same_view::press(t, ui::Key::enter);
            continue;
        }
        same_view::press(t, ui::Key::escape);
        if (t.shown() == shown) {
            t.click({320, 240});
        }
    }
    CHECK(t.shown() == "galaxy-map");
    return out;
}

void show(Table& t, Expected<std::unique_ptr<ui::Screen>, std::string> screen) {
    INFO((screen ? std::string{} : screen.error()));
    REQUIRE(screen.has_value());
    t.stack.reset(std::move(*screen));
    same_view::wait(t);
}

}  // namespace

TEST_CASE("one door: the windows after a turn at another computer (#1722)", "[app][one-door][hotseat][data]") {
    const Given given;
    // Without fleets of the two humans, so that the turn asks nothing.
    const fs::path file = given.made([](save::SaveFile& g) {
        secrets::prepare(g);
        take_ships(g, 0);
        for (const std::size_t human : {0U, 1U}) {
            constexpr std::size_t kPicksAgain = 0x117 + 62;  // its window cannot be left without a choice
            g.players[human].raw[kPicksAgain] = 0;
        }
    });
    const auto one = given.open(file), host = given.open(file);
    for (Table* t : {one.get(), host.get()}) {
        t->stack.set_fade_speed(0);
        t->session.sidecar->options =
            sim::preset_options(sim::rule_option_registry(), sim::RuleMode::remake, sim::RulePreset::recommended);
    }
    app::HostTable table(host->session);
    table.give_away(static_cast<sim::PlayerId>(kGuest));

    // The other computer: a program with the same data and no game.
    Table guest;
    guest.stack.set_fade_speed(0);
    app::Session& s = guest.session;
    s.rules = given.rules;
    s.game_mode = save::SidecarMode::modern;
    s.program_mode = s.game_mode;
    s.language = Language::english;
    s.language_chosen = true;
    s.comforts = one->session.comforts;
    s.options = one->session.options;
    s.files = app::open_data_files(s, content::from_utf8(given.dir));
    REQUIRE(s.files->error().empty());
    app::open_assets(s);
    s.door = std::make_shared<app::Door>(
        [&table](const app::Request& r) { return std::optional{table.answer(static_cast<sim::PlayerId>(kGuest), r)}; },
        static_cast<sim::PlayerId>(kGuest));

    std::size_t seen = 0;
    for (int turn = 0; turn < 4; ++turn) {
        INFO("turn " << turn);
        // The first human sits at the computer that decides.
        for (Table* t : {one.get(), host.get()}) {
            show(*t, app::take_seat(t->session, 0, "one door"));
            (void)windows_read(*t);
        }
        CHECK(same_game(*one, *host));
        for (Table* t : {one.get(), host.get()}) {
            CHECK_FALSE(app::finish_seat(t->session));
            app::leave_computer(t->session);
        }

        show(*one, app::take_seat(one->session, kGuest, "one door"));
        show(guest, app::take_far_seat(s, "one door"));
        const auto here = windows_read(*one), there = windows_read(guest);
        CHECK(here == there);
        seen += there.size();
        CHECK(same_game(*one, *host));

        // The talk with a computer player offers the same, and his first colony opens and closes.
        const auto own = secrets::colonies_of(*one->session.save, kGuest);
        const auto his = secrets::colonies_of(*s.save, kGuest);
        REQUIRE(own.size() == his.size());
        REQUIRE_FALSE(own.empty());
        for (std::size_t other = 2; other < one->session.save->player_count; ++other) {
            if (sim::empire_u8(one->session.save->players[kGuest].raw, secrets::kMet, other) == 0) {
                continue;
            }
            INFO("talk with empire " << other);
            const auto talk = app::open_audience_screen(one->session, other);
            const auto far = app::open_audience_screen(s, other);
            INFO((talk ? "" : talk.error()) << (far ? "" : far.error()));
            CHECK(talk.has_value() == far.has_value());
            CHECK(same_game(*one, *host));
        }
        const std::uint16_t colony =
            save::colony_of_game(host->session.person_numbers.at(kGuest), *host->session.save, his.front())
                .value_or(save::kNoRecord);
        for (auto& [t, number] : {std::pair{one.get(), colony}, std::pair{&guest, his.front()}}) {
            auto screen = app::open_colony_screen(t->session, number);
            REQUIRE(screen.has_value());
            t->stack.push(std::move(*screen));
            same_view::wait(*t);
            same_view::press(*t, ui::Key::escape);
            CHECK(t->shown() == "galaxy-map");
        }
        CHECK(same_game(*one, *host));

        CHECK(app::finish_seat(one->session));
        CHECK(app::finish_seat(s));
        const std::string error = app::end_turn(one->session);
        INFO(error);
        REQUIRE(error.empty());
        REQUIRE(app::end_turn(host->session, table.hooks({})).empty());
        CHECK(same_game(*one, *host));
    }
    CHECK(seen > 0);
}

// One game at one computer and with the second person elsewhere, whose turn it is; `change` says what waits for that
// person at the end of the last turn.
struct Visit {
    template <class Change>
    Visit(const Given& given, Change change, bool silent = false) : no_talk(silent) {
        const fs::path file = given.made([&](save::SaveFile& g) {
            secrets::prepare(g);
            take_ships(g, 0);
            for (const std::size_t human : {0U, 1U}) {
                constexpr std::size_t kPicksAgain = 0x117 + 62;  // its window cannot be left without a choice
                g.players[human].raw[kPicksAgain] = 0;
            }
            g.players[kGuest].raw[secrets::kMet + kGiver] = 1;
            g.players[kGiver].raw[secrets::kMet + kGuest] = 1;
            auto state = save::to_turn_state(g, "one door");
            REQUIRE(state.has_value());
            change(*state);
            state->reports_done = 0;  // the windows of this turn are still to come
            REQUIRE_FALSE(save::apply_turn_state(g, *state, "one door").has_value());
        });
        one = given.open(file);
        host = given.open(file);
        for (Table* t : {one.get(), host.get()}) {
            t->stack.set_fade_speed(0);
            t->session.sidecar->options =
                sim::preset_options(sim::rule_option_registry(), sim::RuleMode::remake, sim::RulePreset::recommended);
        }
        table = std::make_unique<app::HostTable>(host->session);
        table->give_away(static_cast<sim::PlayerId>(kGuest));
        guest.stack.set_fade_speed(0);
        app::Session& s = guest.session;
        s.rules = given.rules;
        s.game_mode = save::SidecarMode::modern;
        s.program_mode = s.game_mode;
        s.language = Language::english;
        s.language_chosen = true;
        s.comforts = one->session.comforts;
        s.options = one->session.options;
        s.files = app::open_data_files(s, content::from_utf8(given.dir));
        REQUIRE(s.files->error().empty());
        app::open_assets(s);
        s.door = std::make_shared<app::Door>(
            [this](const app::Request& r) {
                if (no_talk && std::holds_alternative<app::Request::Talk>(r.what)) {
                    return std::optional<app::Answer>{};
                }
                return std::optional{table->answer(static_cast<sim::PlayerId>(kGuest), r)};
            },
            static_cast<sim::PlayerId>(kGuest));
        for (Table* t : {one.get(), host.get()}) {
            show(*t, app::take_seat(t->session, 0, "one door"));
            (void)windows_read(*t);
            CHECK_FALSE(app::finish_seat(t->session));
            app::leave_computer(t->session);
        }
        show(*one, app::take_seat(one->session, kGuest, "one door"));
        show(guest, app::take_far_seat(s, "one door"));
    }

    // Reads up to the ambassador.
    static const sim::AudienceView& ambassador(Table& t) {
        for (int n = 0; n < 60 && t.shown() != "audience" && t.shown() != "galaxy-map"; ++n) {
            same_view::press(t, ui::Key::escape);
        }
        REQUIRE(t.shown() == "audience");
        const auto* audience = dynamic_cast<const ui::AudienceScreen*>(t.stack.top());
        REQUIRE(audience != nullptr);
        return audience->view();
    }

    static constexpr int kGiver = 2;
    bool no_talk;  // the line breaks when the guest asks what a talk offers
    std::unique_ptr<Table> one, host;
    std::unique_ptr<app::HostTable> table;
    Table guest;
};

// A copy knows nothing of another empire's treasury: the computer that decides has settled the terms, and the other one
// shows them as they stand (#2046).
TEST_CASE("one door: a present of money is named at the other computer as it is paid (#2046)",
          "[app][one-door][hotseat][data]") {
    constexpr int kMessage = 0x657, kGoodsMoney = 0x777, kTreasury = 0x32;
    static constexpr std::uint8_t kPresent = 0x60, kMoneyFact = 0x90;
    const Given given;
    Visit v(given, [](sim::TurnState& state) {
        state.players.w8_of(Visit::kGiver, kMessage, kGuest, kPresent);
        state.players.w16_of(Visit::kGiver, kGoodsMoney, kGuest, 500);
        state.players.w32(Visit::kGiver, kTreasury, 1000);
    });
    CHECK(Visit::ambassador(*v.one).facts.at(kMoneyFact) == "500 BC");
    CHECK(Visit::ambassador(v.guest).facts.at(kMoneyFact) == "500 BC");
}

namespace {

// The questions of a turn: what the person sees at one computer, and at another one with the copy that came along.
struct Questions {
    explicit Questions(const Given& given) : v(given, [](sim::TurnState&) {}), turn(state_of(*v.one->session.save)) {
        v.table->give_away(static_cast<sim::PlayerId>(kGuest), [this](const app::TurnQuestion& q) {
            asked = q;
            return std::pair{-1, -1};
        });
        hooks = v.table->hooks({});
        auto made = save::to_economy_state(*v.one->session.save, "one door");
        REQUIRE(made.has_value());
        tables = std::make_unique<sim::EconomyState>(std::move(*made));
    }
    static sim::TurnState state_of(const save::SaveFile& game) {
        auto state = save::to_turn_state(game, "one door");
        REQUIRE(state.has_value());
        return std::move(*state);
    }
    // Opens the window of a question over nothing else.
    void open(Table& t, const app::BattleQuestion& q, std::shared_ptr<const save::SaveFile> game) {
        show(t, app::battle_question_screen(t.session, q, std::move(game), std::make_shared<app::ConfirmedAttacks>(),
                                            [this](app::BattleAnswer said) { answers.push_back(said); }));
    }
    // The window at one computer; its question is about the tables of the turn.
    void open_here(app::BattleQuestion q) {
        q.turn = &turn;
        q.tables = tables.get();
        const auto game = app::battle_snapshot(v.one->session, q, kGuest);
        INFO((game ? std::string{} : game.error()));
        REQUIRE(game.has_value());
        open(*v.one, q, *game);
    }
    // The window at the other one, made of the last question and its copy as they come over the line.
    void open_there() {
        REQUIRE(asked.question);
        auto read = app::copy_from_bytes(asked.copy);
        INFO((read ? std::string{} : read.error()));
        REQUIRE(read.has_value());
        const auto copy = std::make_shared<const save::SaveFile>(std::move(read->game));
        his_turn = state_of(*copy);
        auto made = save::to_economy_state(*copy, "copy");
        REQUIRE(made.has_value());
        his_tables = std::make_unique<sim::EconomyState>(std::move(*made));
        app::BattleQuestion q = *asked.question;
        q.turn = &his_turn;
        q.tables = his_tables.get();
        open(v.guest, q, copy);
    }
    [[nodiscard]] int colony_of(int empire) const {
        int found = -1;
        for (int c = 0; c < tables->num_colonies; ++c) {
            const bool his = tables->colonies.i8(c, 0) == empire && tables->colonies.u8(c, 0x0A) > 0;
            found = his && (found < 0 || tables->colonies.u8(c, 0x0A) > tables->colonies.u8(found, 0x0A)) ? c : found;
        }
        REQUIRE(found >= 0);
        return found;
    }

    Visit v;
    app::TurnQuestion asked{};
    std::vector<app::BattleAnswer> answers{};
    sim::TurnHooks hooks{};
    sim::TurnState turn, his_turn{};
    std::unique_ptr<sim::EconomyState> tables{}, his_tables{};
};

constexpr int kFoe = 2;

}  // namespace

// Of an enemy colony, of the other side in a ground battle and of the council a copy holds less than the window shows;
// what is missing comes with the question. So the pictures are the same.
TEST_CASE("one door: the windows of a turn's questions show the same at the other computer (#2386, #2387, #2388)",
          "[app][one-door][hotseat][data]") {
    const Given given;
    Questions a(given);
    sim::EconomyState& st = *a.tables;
    constexpr int kKnown = 3, kBestTanks = 0x12F, kBestInfantry = 0x1A7;
    st.players.w8(kFoe, kBestTanks, kKnown);
    st.players.w8(kFoe, kBestInfantry, kKnown);
    const auto same_pictures = [&a](const char* what) {
        INFO(what);
        for (int n = 0; n < 4; ++n) {
            CHECK(same_view::look(*a.v.one, {0, 0}) == same_view::look(a.v.guest, {0, 0}));
            same_view::wait(*a.v.one);
            same_view::wait(a.v.guest);
        }
    };
    SECTION("the box over an enemy colony") {
        const int colony = a.colony_of(kFoe);
        const int star = st.planets.u8(st.colonies.i16(colony, 2), 2);
        for (const int b : {3, 5, 9, 12, 0x17, 33}) {
            st.colonies.w8(colony, 0x136 + b, 1);
        }
        st.colonies.w32(colony, 0x0C, (st.colonies.u32(colony, 0x0C) & ~0x180U) | (2U << 7U));
        int ship = 0;
        while (ship < st.num_ships && (st.ships.u8(ship, 0x63) != kGuest || st.ships.u8(ship, 0x64) != 0)) {
            ++ship;
        }
        REQUIRE(ship < st.num_ships);
        st.ships.w16(ship, 0x65, star);
        st.stars.w8(star, 0x33, st.stars.u8(star, 0x33) | (1 << kGuest));
        const sim::ColonyChoice choice{.colony = colony,
                                       .attacker = kGuest,
                                       .bombs = 4,
                                       .troops = 2,
                                       .attackers = {0, 2, 0, 0},
                                       .defenders = {3, 4, 0, 0}};
        (void)a.hooks.colony_choice(a.turn, st, choice);
        a.open_here({.kind = app::BattleQuestion::Kind::choice, .choice = choice});
        a.open_there();
        CHECK(a.v.guest.shown() == "colony-popup");
        same_pictures("colony");
    }
    SECTION("a ground battle on his own colony") {
        const int colony = a.colony_of(kGuest);
        int officer = 1;
        while (officer < st.leaders.count() &&
               (st.leaders.u8(officer, 0) == 0 || st.leaders.i8(officer, 0x3A) == kGuest)) {
            ++officer;
        }
        REQUIRE(officer < st.leaders.count());
        st.leaders.w8(officer, 0x3A, kFoe);
        // Buildings everywhere: the houses between them take their looks from the colony's number, and he has his own.
        for (int b = 1; b <= 48; ++b) {
            st.colonies.w8(colony, 0x136 + b, 1);
        }
        // Without the state of the luck, which another computer never gets: its fight is not that of the turn yet.
        sim::InvasionResult fight{.planet = st.colonies.i16(colony, 2)};
        for (auto* side : {&fight.attacker, &fight.defender}) {
            (*side)[0x0C] = 3;   // infantry
            (*side)[0x04] = 10;  // its strength
            (*side)[0x13] = 1;   // its hits
            (*side)[0x36] = 0xFF;
        }
        fight.attacker[0] = kFoe;
        fight.defender[0] = kGuest;
        fight.attacker[0x34] = 5;
        fight.attacker[0x36] = static_cast<std::uint8_t>(officer);
        a.hooks.invasion_shown(a.turn, st, colony, kFoe, false, fight);
        a.open_here({.kind = app::BattleQuestion::Kind::invasion, .colony = colony, .attacker = kFoe, .replay = fight});
        a.open_there();
        CHECK(a.v.guest.shown() == "ground-combat");
        same_pictures("ground battle");
    }
    SECTION("the council") {
        sim::CouncilState meeting = a.turn.council;
        meeting.players = a.turn.players;
        meeting.num_players = a.turn.num_players;
        meeting.players.w8(0, 0x24, 1);           // he is the last person
        meeting.players.w16(kGuest, 0xA6, 2000);  // and can elect himself
        meeting.current = kGuest;
        meeting.stardate = a.turn.stardate;
        const sim::CouncilRules rules = app::play_rules(a.v.host->session)->council;
        sim::Council(meeting, rules).open();
        (void)a.hooks.council_vote(meeting, rules);
        int here = 0;
        show(*a.v.one,
             app::open_council_screen(a.v.one->session, meeting, rules, [&here](sim::CouncilPlan) { ++here; }));
        a.open_there();
        CHECK(a.v.guest.shown() == "council");
        // Through the opening, the votes of the others and his own menu.
        for (int n = 0; n < 12; ++n) {
            same_pictures("council");
            for (Table* t : {a.v.one.get(), &a.v.guest}) {
                const auto* chamber = dynamic_cast<const ui::CouncilScreen*>(t->stack.top());
                if (chamber != nullptr && chamber->state().stage < ui::CouncilStage::vote_menu) {
                    t->click({320, 300});
                }
            }
        }
        // He votes for himself and accepts. The computer that decides hears of it before the ceremony; at one computer
        // the turn goes on after it, as always.
        const char row = meeting.cand[0] == kGuest ? '1' : '2';
        for (Table* t : {a.v.one.get(), &a.v.guest}) {
            const auto* chamber = dynamic_cast<const ui::CouncilScreen*>(t->stack.top());
            REQUIRE(chamber != nullptr);
            REQUIRE(chamber->state().stage == ui::CouncilStage::vote_menu);
            same_view::press(*t, ui::Key::character, row);
            t->click({320, 300});
            t->click({320, 300});
            REQUIRE(chamber->state().stage == ui::CouncilStage::answer_menu);
            CHECK(a.answers.empty());
            same_view::press(*t, ui::Key::character, '1');
            CHECK(chamber->state().stage == ui::CouncilStage::ceremony);
        }
        CHECK(here == 0);
        CHECK(a.answers == std::vector{app::BattleAnswer{row - '1', 0}});
    }
}

TEST_CASE("one door: an empire that asks for an exchange offers the same at the other computer (#2292)",
          "[app][one-door][hotseat][data]") {
    constexpr int kTechState = 0x117, kKnown = 3, kMessage = 0x657, kPrice = 0x78F, kWanted = 0x7AF, kWish = 50;
    const Given given;
    Visit v(
        given,
        [](sim::TurnState& state) {
            sim::RecordTable& pl = state.players;
            pl.w8(kGuest, kTechState + kWish, kKnown);
            pl.w8(Visit::kGiver, kTechState + kWish, 0);
            for (const int tech : {25, 71, 77, 101}) {
                pl.w8(kGuest, kTechState + tech, 0);
                pl.w8(Visit::kGiver, kTechState + tech, kKnown);
            }
            for (const int treaty : {0x627, 0x62F, 0x637}) {  // no war between the two, so the request fits
                pl.w8_of(kGuest, treaty, Visit::kGiver, 0);
                pl.w8_of(Visit::kGiver, treaty, kGuest, 0);
            }
            pl.w8_of(Visit::kGiver, kMessage, kGuest, 0x65);
            pl.w8_of(Visit::kGiver, kWanted, kGuest, kWish);
            pl.w32_of(Visit::kGiver, kPrice, kGuest, 0x7FFFFFFF);
        },
        true);
    const std::vector<std::uint16_t> list = Visit::ambassador(*v.one).request.techs;
    REQUIRE(list.size() >= 4);
    // The line breaks before the list has come: no window that can only be refused, and the request stays.
    for (int n = 0; n < 60 && v.guest.shown() != "galaxy-map"; ++n) {
        same_view::press(v.guest, ui::Key::escape);
    }
    CHECK(v.guest.shown() != "audience");
    CHECK(sim::empire_u8(v.host->session.save->players[Visit::kGiver].raw, kMessage, kGuest) == 0x65);
    CHECK_FALSE(v.guest.session.data_notice.empty());
    v.guest.session.data_notice.clear();  // the main loop has shown it
    v.no_talk = false;
    v.guest.click(kTurn);  // it sits him down anew
    const sim::AudienceView& there = Visit::ambassador(v.guest);
    CHECK(there.request.techs == list);
    CHECK(there.facts == Visit::ambassador(*v.one).facts);
}
