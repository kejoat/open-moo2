// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// What a person at another computer sends is checked against what this computer knows, never against itself
// (docs/design/one-door.md "What is checked at the side that decides"). His program can be a changed one: the requests
// here are made by hand. Made-up data.
#include "../../src/app/src/door_check.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "openmoo2/app/door.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/save/colonies_list.hpp"
#include "openmoo2/save/player_copy.hpp"
#include "openmoo2/save/races_screen.hpp"
#include "two_tables.hpp"

using namespace openmoo2;
using namespace two_tables;
using Code = app::Answer::Code;

namespace {

constexpr std::size_t kDesignName = 16;  // bytes of its name, the first of a design

sim::DesignRecordBytes design_of(const save::SaveFile& game, std::size_t empire, std::size_t slot) {
    sim::DesignRecordBytes out{};
    for (std::size_t b = 0; b < out.size(); ++b) {
        out[b] = game.players[empire].raw[save::kPlayerDesignNamesOffset + slot * out.size() + b];
    }
    return out;
}

// The first colony of empire 1 in his numbers.
std::uint16_t his_colony(const app::Answer& sat) {
    const auto copy = app::copy_from_bytes(sat.copy);
    REQUIRE(copy.has_value());
    const auto at = std::ranges::find_if(copy->game.colonies, [](const auto& c) { return c.owner == 1; });
    REQUIRE(at != copy->game.colonies.end());
    return static_cast<std::uint16_t>(at - copy->game.colonies.begin());
}

// A ship of the design in `slot` first in the list, with the bytes of a design beside it.
sim::SetBuildQueue ship_with(std::uint16_t colony, std::size_t slot, const sim::DesignRecordBytes& design) {
    sim::SetBuildQueue out{.colony = colony};
    out.items.fill(-1);
    out.items[0] = static_cast<std::int16_t>(-50 - static_cast<int>(slot));
    out.kept = {{.item = 0, .design = design}};
    return out;
}

// Person 1 at one computer, as after the first one has ended his turn.
void second_at_one_computer(app::Session& one) {
    first_is_done(one);
    REQUIRE(app::take_seat(one, 1, "one door").has_value());
}

}  // namespace

TEST_CASE("one door: a design that comes with an order is one that this computer knows (#2646)", "[app][one-door]") {
    TwoTables t(test::make_galaxy_data("openmoo2-door-design"), 2, {1});
    first_is_done(*t.host);
    Asker ask(t.table);
    const app::Answer sat = ask(app::Request::Sit{});
    REQUIRE(sat.code == Code::ok);
    const std::uint16_t colony = his_colony(sat);
    // The design of a slot of his that this colony can build.
    std::optional<std::size_t> slot;
    for (std::size_t s = 0; s < 5 && !slot; ++s) {
        const auto r = ask(order_of(ship_with(colony, s, design_of(*t.host->save, 1, s))));
        slot = r.code == Code::ok ? std::optional{s} : std::nullopt;
    }
    REQUIRE(slot.has_value());
    const sim::DesignRecordBytes own = design_of(*t.host->save, 1, *slot);
    // Every byte behind the name says something about the ship: price, speed, arcs, ammunition. None may be another.
    const auto before = t.host->save;
    for (std::size_t b = kDesignName; b < own.size(); ++b) {
        CAPTURE(b);
        sim::DesignRecordBytes other = own;
        other[b] = static_cast<std::uint8_t>(other[b] + 1);
        CHECK(ask(order_of(ship_with(colony, *slot, other))).code == Code::refused);
        CHECK(t.host->save == before);
    }
    // A design of somebody else is none of his either.
    CHECK(ask(order_of(ship_with(colony, *slot, design_of(*t.host->save, 2, 0)))).code == Code::refused);

    // The same for the design of a refit; and the signs of the name can be those of another language.
    app::ToldHim told;
    app::note_designs(told, *t.host->save, 1);
    const auto check = [&told, &t](const sim::DesignRecordBytes& design, sim::DesignRecordBytes* taken = nullptr) {
        sim::Command order{.player = 1, .order = sim::SetBuildQueue{.refits = {{.ship = 3, .kept = design}}}};
        const auto fault = app::check_what_came(told, *t.host->save, order);
        if (taken != nullptr) {
            *taken = *std::get<sim::SetBuildQueue>(order.order).refits[0].kept;
        }
        return fault ? fault->refusal : sim::CommandRefusal::none;
    };
    CHECK(check(own) == sim::CommandRefusal::none);
    for (std::size_t b = kDesignName; b < own.size(); ++b) {
        CAPTURE(b);
        sim::DesignRecordBytes other = own;
        other[b] = static_cast<std::uint8_t>(other[b] + 1);
        CHECK(check(other) == sim::CommandRefusal::bad_design);
    }
    sim::DesignRecordBytes umlaut = own, taken{};
    umlaut[1] = 0xFE;
    CHECK(check(umlaut, &taken) == sim::CommandRefusal::none);
    CHECK(taken == own);  // the ship gets the name as this computer has it
}

TEST_CASE("one door: the clicks of Classic do not come over a line, and long orders count more (#2647)",
          "[app][one-door]") {
    TwoTables t(test::make_galaxy_data("openmoo2-door-clicks"), 2, {1});
    first_is_done(*t.host);
    Asker ask(t.table);
    const app::Answer sat = ask(app::Request::Sit{});
    REQUIRE(sat.code == Code::ok);
    const std::uint16_t colony = his_colony(sat);
    const auto before = t.host->save;
    for (const std::uint8_t place : {std::uint8_t{0}, std::uint8_t{sim::kQueueSlots}}) {
        CAPTURE(int{place});
        sim::SetBuildQueue queue{.colony = colony};
        queue.items.fill(-1);
        queue.items[0] = place == 0 ? std::int16_t{-50} : std::int16_t{-1};
        queue.clicks = {{.kind = sim::ShipClick::Kind::made, .item = -50, .place = place}};
        CHECK(ask(order_of(queue)).code == Code::refused);
        CHECK(t.host->save == before);
    }
    // Ten KiB each: the turn holds far less than the 2000 short ones, and it can still be ended.
    int taken = 0;
    for (; taken < 2000 && ask(app::Request::Order{.text = std::string(10 * 1024, 'x')}).code != Code::refused;
         ++taken) {
    }
    CHECK(taken < 200);
    CHECK(ask(app::Request::Done{}).code == Code::ok);
}

TEST_CASE("one door: while somebody answers in a talk here, it is not his turn at his own computer (#2648)",
          "[app][one-door][hotseat]") {
    TwoTables t(test::make_galaxy_data("openmoo2-door-talk"), 2, {1});
    REQUIRE(app::take_seat(*t.host, 0, "one door").has_value());
    t.host->log.add({.turn = 1, .text = "A line of the person here"});
    Asker ask(t.table);
    const auto before = t.host->save;
    const auto lines = t.host->log.events().size();
    {
        const app::AnswersInTalk talk(*t.host, 1);
        REQUIRE(app::human_at_computer(*t.host) == std::uint16_t{1});
        CHECK(ask(app::Request::Sit{}).code == Code::not_now);
        CHECK(ask(order_of(sim::SetTaxRate{.percent = 30})).code == Code::not_now);
        CHECK(ask(app::Request::Keep{.own = {.log = {"1|2|His line"}}}).code == Code::not_now);
        CHECK(ask(app::Request::Done{.own = {.log = {"1|2|His line"}}}).code == Code::not_now);
        CHECK(t.table.stand().playing == std::uint8_t{0});  // the others hear whose turn it is
    }
    CHECK(t.host->save == before);
    CHECK(t.host->log.events().size() == lines);
    CHECK(app::human_at_computer(*t.host) == std::uint16_t{0});
    // After the talk everything goes its way.
    (void)app::finish_seat(*t.host);
    app::leave_computer(*t.host);
    CHECK(ask(app::Request::Sit{}).code == Code::ok);
}

TEST_CASE("one door: whoever has heard a counter-offer has to answer it, as in the scene at one computer (#2649)",
          "[app][one-door]") {
    enum class Next : std::uint8_t {
        proposal,
        talk,
        another_question,
        order,
        sits_again,
        done,
        only_notes,
        broken,
        refused_answer
    };
    for (const Next next : {Next::proposal, Next::talk, Next::another_question, Next::order, Next::sits_again,
                            Next::done, Next::only_notes, Next::broken, Next::refused_answer}) {
        CAPTURE(static_cast<int>(next));
        TwoTables t(test::make_galaxy_data("openmoo2-door-question"), 2, {1});
        first_is_done(*t.host);
        second_at_one_computer(*t.one);
        Asker ask(t.table);
        REQUIRE(ask(app::Request::Sit{}).code == Code::ok);
        // A proposal that the empire hears.
        std::optional<sim::ProposeTreaty> treaty;
        for (const std::uint8_t other : {std::uint8_t{2}, std::uint8_t{4}}) {
            for (const std::uint8_t kind : {std::uint8_t{7}, std::uint8_t{8}, std::uint8_t{1}, std::uint8_t{2}}) {
                const sim::ProposeTreaty tried{.other = other, .kind = kind};
                const auto would = save::preview_command(*t.host->save, *app::play_rules(*t.host),
                                                         {.player = 1, .order = tried}, "one door");
                treaty = !treaty && would && would->ok() ? std::optional{tried} : treaty;
            }
        }
        REQUIRE(treaty.has_value());
        const auto at_one = [&t](auto order) {
            const auto r = app::issue_command(*t.one, {.player = 1, .order = std::move(order)});
            INFO(r.message);
            CHECK(r.ok());
        };
        const app::Request::Preview question{.text = order_of(*treaty).text};
        REQUIRE(ask(question).code == Code::ok);
        at_one(*treaty);  // what NO leaves at one computer
        switch (next) {
            case Next::proposal:
                CHECK(ask(order_of(*treaty)).code == Code::ok);
                break;
            case Next::talk:
                CHECK(ask(order_of(sim::TalkScene{.other = treaty->other, .opens = true})).code == Code::ok);
                at_one(sim::TalkScene{.other = treaty->other, .opens = true});
                break;
            case Next::another_question:
                CHECK(
                    ask(app::Request::Preview{.text = order_of(sim::ProposeTreaty{.other = 4, .kind = 3}).text}).code !=
                    Code::not_now);
                break;
            case Next::order: {
                const app::Answer told = ask(order_of(sim::SetTaxRate{.percent = 30}));
                CHECK(told.code == Code::ok);
                CHECK_FALSE(told.copy.empty());
                at_one(sim::SetTaxRate{.percent = 30});
                break;
            }
            case Next::sits_again:
                CHECK(ask(app::Request::Sit{}).code == Code::ok);
                break;
            case Next::done:
                CHECK(ask(app::Request::Done{}).code == Code::ok);
                (void)app::finish_seat(*t.one);
                break;
            case Next::only_notes:  // what the screens note by themselves is no answer; then he gives it
                CHECK(ask(app::Request::Keep{}).code == Code::ok);
                CHECK(ask(order_of(*treaty)).code == Code::ok);
                break;
            case Next::refused_answer: {  // the same proposal in a form that is refused: that is no answer
                const sim::Command agreed{.player = 1, .order = *treaty, .consent = true};
                CHECK(ask(app::Request::Order{.text = sim::to_text(agreed)}).code == Code::refused);
                CHECK(ask(app::Request::Sit{}).code == Code::ok);
                break;
            }
            case Next::broken:  // his line is gone, and somebody here plays for him
                t.table.take_back(1);
                break;
        }
        CHECK(first_differences(bytes_of(*t.one->save), bytes_of(*t.host->save)) == "");
    }
}

TEST_CASE("one door: an exchange is one that the empire has offered (#2651)", "[app][one-door]") {
    TwoTables t(test::make_galaxy_data("openmoo2-door-exchange"), 2, {1});
    // Empire 2 knows some technologies that person 1 does not have, and the other way round.
    constexpr std::size_t kAppState = 0x117;
    constexpr std::uint8_t kKnown = 3;
    auto game = std::make_shared<save::SaveFile>(*t.host->save);
    for (std::size_t app = 20; app < 100; ++app) {
        game->players[app % 2 == 0 ? 1 : 2].raw[kAppState + app] = kKnown;
    }
    t.host->save = std::move(game);
    first_is_done(*t.host);
    Asker ask(t.table);
    REQUIRE(ask(app::Request::Sit{}).code == Code::ok);
    const auto swap = [](std::uint16_t take, std::uint16_t give) {
        return order_of(sim::ExchangeTech{.other = 2, .give = give, .take = take});
    };
    // Before he has talked with it, nothing has been offered.
    const auto before = t.host->save;
    CHECK(ask(swap(21, 20)).code == Code::refused);
    const app::Answer talk = ask(app::Request::Talk{.other = 2});
    REQUIRE(talk.talk.has_value());
    const auto lines = talk.talk->offers.exchange;
    REQUIRE_FALSE(lines.empty());
    // Technologies of the list for any other price than the one it names: refused, and nothing has changed. Three lines
    // are enough: a turn takes no more than 2000 orders.
    for (const auto& [take, give] :
         std::vector(lines.begin(), lines.begin() + std::min<std::ptrdiff_t>(3, std::ssize(lines)))) {
        for (std::uint16_t price = 0; price < 110; ++price) {
            if (std::ranges::find(lines, std::pair{take, price}) == lines.end()) {
                const app::Answer said = ask(swap(take, price));
                CHECK(said.code == Code::refused);
                CHECK(said.result.refusal == sim::CommandRefusal::not_possible);
            }
        }
    }
    CHECK(t.host->save == before);
    // A line of the list goes, also after the scene has been asked for again: his screen keeps the older list.
    REQUIRE(ask(app::Request::Talk{.other = 2}).talk.has_value());
    CHECK(ask(swap(lines[0].first, lines[0].second)).code == Code::ok);
    CHECK(t.host->save != before);
}

TEST_CASE("one door: a build screen starts its luck from a colony that he knows (#2654)", "[app][one-door]") {
    TwoTables t(test::make_galaxy_data("openmoo2-door-luck"), 2, {1});
    first_is_done(*t.host);
    Asker ask(t.table);
    const app::Answer sat = ask(app::Request::Sit{});
    REQUIRE(sat.code == Code::ok);
    const auto copy = app::copy_from_bytes(sat.copy);
    REQUIRE(copy.has_value());
    const app::ToldHim told;
    const auto taken = [&](std::uint16_t number) {
        sim::Command order{.player = 1, .order = sim::OpenBuildScreen{.seed_colony = number}};
        CHECK_FALSE(app::check_what_came(told, copy->game, order).has_value());  // it never stops an honest program
        return std::get<sim::OpenBuildScreen>(order.order).seed_colony;
    };
    const std::uint16_t his = his_colony(sat);
    CHECK(taken(his) == his);
    int unknown = 0;
    for (std::uint32_t number = 0; number < 65536; number += number < 300 ? 1 : 997) {
        const bool there = number < copy->game.colonies.size() && copy->game.colonies[number].used();
        if (!there) {
            ++unknown;
            CHECK(taken(static_cast<std::uint16_t>(number)) == 0);
        }
    }
    CHECK(unknown > 200);
}

TEST_CASE("one door: a new list of an exchange takes the place of the old one (#2651)", "[app][one-door]") {
    app::ToldHim told;
    told.exchange[2] = {{21, 20}, {23, 22}};
    told.exchange[3] = {{25, 24}};
    const auto may = [&told](std::uint8_t other, std::uint16_t take, std::uint16_t give) {
        sim::Command order{.player = 1, .order = sim::ExchangeTech{.other = other, .give = give, .take = take}};
        return !app::check_what_came(told, save::SaveFile{}, order).has_value();
    };
    CHECK((may(2, 21, 20) && may(2, 23, 22) && may(3, 25, 24)));
    const sim::Command gift{.player = 1, .order = sim::OfferGift{.other = 2, .kind = 2, .amount = 30}};
    app::note_exchange(told, gift, {});  // no new list: the old one stays
    CHECK(may(2, 21, 20));
    sim::CommandResult anew;
    anew.exchange_lines = std::vector<std::pair<std::uint16_t, std::uint16_t>>{{27, 26}, {23, 22}};
    app::note_exchange(told, gift, anew);
    CHECK_FALSE(may(2, 21, 20));
    CHECK((may(2, 27, 26) && may(2, 23, 22)));
    CHECK(may(3, 25, 24));  // that of another empire
    sim::CommandResult gone;
    gone.exchange_lines_gone = {23};
    app::note_exchange(told, gift, gone);
    CHECK_FALSE(may(2, 23, 22));
    CHECK(may(2, 27, 26));
}
