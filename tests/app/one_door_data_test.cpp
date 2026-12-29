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

#include "../../src/app/src/door_seat.hpp"
#include "openmoo2/app/door.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/save/seats.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/ui/audience_screen.hpp"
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
    show(v.guest, app::take_far_seat(v.guest.session, "one door"));
    const sim::AudienceView& there = Visit::ambassador(v.guest);
    CHECK(there.request.techs == list);
    CHECK(there.facts == Visit::ambassador(*v.one).facts);
}
