// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Two tables with the same people (#1722, #1971): at one all sit at one computer, at the other some of them sit
// elsewhere and have only their copy. Both play the same game, and it has to stay the same, byte for byte. The line
// between the computers is a call inside one program, or whatever a test puts there (TwoTables::Wiring). Made-up data.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <regex>
#include <set>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "../../src/app/src/battle_log.hpp"
#include "../../src/app/src/battle_questions.hpp"
#include "../../src/app/src/door_seat.hpp"
#include "../new_game_input.hpp"
#include "../ui/galaxy_fixture.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/build_lists.hpp"
#include "openmoo2/app/door.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/app/moved_settings.hpp"
#include "openmoo2/app/replay_player.hpp"
#include "openmoo2/app/rules_of_game.hpp"
#include "openmoo2/app/scouts.hpp"
#include "openmoo2/app/undo.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/core/build_lists.hpp"
#include "openmoo2/core/map_notes.hpp"
#include "openmoo2/core/message_log.hpp"
#include "openmoo2/core/scouts.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/save/races_screen.hpp"
#include "openmoo2/save/research_state.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/save/seats.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/council.hpp"
#include "openmoo2/sim/order_numbers.hpp"
#include "openmoo2/sim/research.hpp"
#include "openmoo2/sim/rule_options.hpp"
#include "openmoo2/sim/turn_windows.hpp"
#include "openmoo2/ui/audience_screen.hpp"
#include "openmoo2/ui/galaxy_map.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace two_tables {

inline constexpr std::uint32_t kSeed = 0x1722'0001;
inline constexpr std::size_t kContact = 0x584, kTreaty = 0x627;
inline constexpr int kShipKind = 0x11, kShipOwner = 0x63, kShipMode = 0x64, kShipStar = 0x65;

inline std::vector<std::string> recommended_rules() {
    return sim::preset_options(sim::rule_option_registry(), sim::RuleMode::remake, sim::RulePreset::recommended);
}

// Two or three humans and computer players, five together, who know each other; everybody is at war with the fourth.
inline save::SaveFile game_of(std::size_t humans) {
    constexpr std::array<sim::HumanSetup, 4> kSeats{{{5, 0}, {2, 3}, {7, 5}, {4, 1}}};
    REQUIRE(humans <= kSeats.size());
    sim::NewGameSettings settings;
    settings.players = 5;
    settings.galaxy_size = 0;
    settings.tech_level = 2;
    settings.difficulty = 3;
    settings.tactical_combat = true;
    auto built = save::build_new_game_save(
        test::make_input(settings, kSeed, test::plain_picks(), std::span{kSeats}.first(humans)), "one door");
    REQUIRE(built.has_value());
    for (std::size_t p = 0; p < 5; ++p) {
        auto& raw = built->players[p].raw;
        for (std::size_t other = 0; other < 5; ++other) {
            if (other != p) {
                raw[kContact + other] = 1;
                raw[kTreaty + other] = p == 3 || other == 3 ? 4 : 0;
            }
        }
    }
    return std::move(*built);
}

// Thirteen empires, two of them humans; nobody has met anybody.
inline save::SaveFile wide_game_of_two() {
    constexpr std::array<sim::HumanSetup, 2> kSeats{{{5, 0}, {2, 3}}};
    const sim::NewGameSettings settings{.difficulty = 3, .galaxy_size = 3, .players = 13, .tech_level = 1};
    auto built =
        save::build_new_game_save(test::make_input(settings, kSeed, test::plain_picks(), std::span{kSeats}), "wide");
    REQUIRE(built.has_value());
    return std::move(*built);
}

// The first person is out of the game, so that it goes on with the second one alone.
inline save::SaveFile with_one_person(save::SaveFile game) {
    constexpr std::size_t kEliminated = 0x24;
    game.players[0].raw[kEliminated] = 1;
    save::set_game_mode(game, save::GameMode::single);
    return game;
}

// A meeting of the council in this game after the others have voted; `people` of each empire, person 1 has the vote.
inline sim::CouncilState council_in(const save::SaveFile& game, const sim::CouncilRules& rules,
                                    const std::vector<int>& people) {
    const sim::TurnState state = [&game] {
        auto read = save::to_turn_state(game, "council");
        REQUIRE(read.has_value());
        return std::move(*read);
    }();
    sim::CouncilState meeting = state.council;
    meeting.players = state.players;
    meeting.num_players = state.num_players;
    REQUIRE(people.size() == static_cast<std::size_t>(meeting.num_players));
    for (std::size_t e = 0; e < people.size(); ++e) {
        meeting.players.w16(static_cast<int>(e), 0xA6, people[e]);
    }
    meeting.current = 1;
    meeting.stardate = 35500;
    meeting.rng.set_seed(0x5EC2E7);
    sim::Council(meeting, rules).open();
    return meeting;
}

inline const std::shared_ptr<const content::GameRules>& raw_tables() {
    static const auto kRules = [] {
        auto loaded = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
        REQUIRE(loaded.has_value());
        return std::make_shared<const content::GameRules>(std::move(*loaded));
    }();
    return kRules;
}

// A program: with a game, or without one that waits for a copy.
inline std::unique_ptr<app::Session> program(const fs::path& data, std::optional<save::SaveFile> game) {
    auto s = std::make_unique<app::Session>();
    s->rules = raw_tables();
    s->files = std::make_unique<content::DataFiles>(data);
    REQUIRE(s->files->error().empty());
    app::open_assets(*s);
    s->game_mode = save::SidecarMode::modern;
    s->program_mode = s->game_mode;
    s->save_name = "one door";
    app::apply_settings(*s, effective_comfort_settings({}, false));
    s->first_of_april = false;
    if (game) {
        s->sidecar = save::Sidecar{};
        s->sidecar->mode = s->game_mode;
        s->sidecar->options = recommended_rules();
        s->sidecar->moved_settings = kMovedSettings;
        s->save = std::make_shared<const save::SaveFile>(std::move(*game));
        s->in_game = true;
    }
    return s;
}

inline std::vector<std::uint8_t> bytes_of(const save::SaveFile& game) {
    auto out = save::serialize_save(game, "one door");
    REQUIRE(out.has_value());
    return std::move(*out);
}
inline sim::TurnState state_of(const save::SaveFile& game) {
    auto state = save::to_turn_state(game, "one door");
    REQUIRE(state.has_value());
    return std::move(*state);
}

// The first places in which two games differ, with the offset a 1.31 file has there.
inline std::string first_differences(const std::vector<std::uint8_t>& a, const std::vector<std::uint8_t>& b) {
    std::string out = a.size() == b.size() ? "" : "other sizes";
    int found = 0;
    for (std::size_t i = 0; i < std::min(a.size(), b.size()) && found < 8; ++i) {
        if (a[i] != b[i]) {
            ++found;
            out += std::format(" 0x{:X}: {} / {}", i, a[i], b[i]);
        }
    }
    return out;
}

// What somebody does in a turn, from what he sees: a bit of everything, much of it refused. The same function plays
// at the copy; at one computer the orders come translated.
inline std::vector<sim::Command> orders_from(const app::Session& s, std::uint16_t me, std::uint32_t roll) {
    const sim::TurnState state = state_of(*s.save);
    std::vector<sim::Command> out;
    const auto add = [&](auto order) { out.push_back({.player = me, .order = std::move(order)}); };
    add(sim::SetTaxRate{.percent = static_cast<std::uint8_t>(10 * (roll % 4))});
    auto research = save::to_research_state(*s.save, "one door");
    REQUIRE(research.has_value());
    if (const auto choices = sim::Research(*research, app::play_rules(s)->research).human_choices(me);
        choices && !choices->empty()) {
        const auto& pick = (*choices)[roll % choices->size()];
        add(sim::ChooseResearch{.field = static_cast<std::uint8_t>(pick.field),
                                .app = static_cast<std::uint16_t>(pick.apps.front())});
    }
    int first = -1;
    for (int c = 0; c < state.num_colonies; ++c) {
        const auto colony = static_cast<std::uint16_t>(c);
        const bool his = state.colonies.i8(c, 0) == static_cast<int>(me);
        if (!his && (roll + static_cast<std::uint32_t>(c)) % 4 != 0) {
            continue;  // some that are not his: refused
        }
        for (const int item : {-50 - static_cast<int>(roll % 5), 1 + static_cast<int>(roll % 48), 7, -15, -2}) {
            sim::SetBuildQueue queue{.colony = colony};
            queue.items.fill(-1);
            queue.items[0] = static_cast<std::int16_t>(item);
            if (item != -2) {
                queue.items[1] = roll % 2 == 0 ? std::int16_t{-50} : std::int16_t{-2};
            }
            add(queue);
        }
        add(sim::BuyProduction{.colony = colony});
        add(sim::MoveColonists{
            .colony = colony, .pop = static_cast<std::uint8_t>(roll % 5), .job = static_cast<std::uint8_t>(roll % 3)});
        add(sim::SellBuilding{.colony = colony, .building = static_cast<std::uint8_t>(1 + roll % 48)});
        if (his && first >= 0) {
            add(sim::SendColonists{.from = static_cast<std::uint16_t>(first), .to = colony, .count = 1});
        }
        first = his && first < 0 ? c : first;
    }
    for (int i = 0; i < state.num_ships; ++i) {
        if (state.ships.i8(i, kShipOwner) != static_cast<int>(me) || state.ships.u8(i, kShipMode) > 2) {
            continue;
        }
        const auto ship = static_cast<std::uint16_t>(i);
        const auto mix = static_cast<std::uint32_t>(static_cast<int>(roll) * 7 + state.ships.u8(i, 1) +
                                                    state.ships.u8(i, kShipStar));
        for (std::uint32_t k = 0; k < 3; ++k) {
            const auto star = (mix + k * 5) % static_cast<std::uint32_t>(state.num_stars);
            add(sim::MoveShips{.ships = {ship}, .star = static_cast<std::uint8_t>(star)});
        }
        if (mix % 6 == 0) {
            add(sim::RenameShip{.ship = ship, .name = std::format("Name {}", mix % 90)});
        }
        if (mix % 11 == 0) {
            add(sim::ScrapShips{.ships = {ship}});
        }
        for (int p = 0; p < state.num_planets && state.ships.u8(i, kShipKind) != 0; ++p) {
            if (state.planets.u8(p, 2) == state.ships.u16(i, kShipStar)) {
                add(sim::FoundByShip{.ship = ship, .planet = static_cast<std::int16_t>(p)});
            }
        }
    }
    const auto star = static_cast<std::int16_t>(roll % static_cast<std::uint32_t>(state.num_stars));
    add(sim::RelocateShips{.from = -1, .to = star});
    for (int e = 0; e < state.num_players; ++e) {
        const auto other = static_cast<std::uint8_t>(e);
        add(sim::SetSpyMode{.other = other, .mode = static_cast<std::uint8_t>(roll % 3)});
        add(sim::SendSpies{.from = static_cast<std::uint8_t>(me), .to = other, .count = 1});
    }
    // Talks with one computer player.
    const auto talker = static_cast<std::uint8_t>(roll % 2 == 0 ? 4 : 3);
    if (roll % 3 == 0) {
        add(sim::TalkScene{.other = talker, .opens = true});
        add(sim::ProposeTreaty{.other = talker, .kind = static_cast<std::uint8_t>(roll % 2 == 0 ? 7 : 1)});
        add(sim::Demand{.other = talker, .kind = static_cast<std::uint8_t>(3 + roll % 6), .target = 1});
        add(sim::OfferGift{.other = talker, .kind = 4, .amount = 50});
    }
    if (roll % 13 == 0) {
        add(sim::DeclareWar{.other = talker});
    }
    return out;
}

// What stands in the build lists goes on standing there, a ship among it by its number.
inline std::vector<sim::Command> same_lists(const app::Session& s, std::uint16_t me) {
    const sim::TurnState state = state_of(*s.save);
    std::vector<sim::Command> out;
    for (int c = 0; c < state.num_colonies; ++c) {
        sim::SetBuildQueue same{.colony = static_cast<std::uint16_t>(c)};
        for (int k = 0; k < sim::kQueueSlots; ++k) {
            same.items[static_cast<std::size_t>(k)] = static_cast<std::int16_t>(state.colonies.i16(c, 0x115 + 2 * k));
        }
        if (state.colonies.i8(c, 0) == static_cast<int>(me)) {
            out.push_back({.player = me, .order = same});
        }
    }
    return out;
}

// The next window after a turn as the order that its screen gives when it is read; nullopt = all are through.
inline std::optional<sim::Command> next_reading(app::Session& s, std::uint16_t me, std::uint32_t roll) {
    using Kind = sim::ReadReport::Kind;
    const sim::TurnState state = state_of(*s.save);
    const auto order = [me](auto o) { return sim::Command{.player = me, .order = std::move(o)}; };
    constexpr std::int64_t kFirstDate = 35000;  // nothing has happened yet
    if (state.stardate == kFirstDate || ((state.reports_done >> me) & 1) != 0) {
        return std::nullopt;
    }
    if (sim::next_breakthrough(state, app::play_rules(s)->research, me)) {
        return order(sim::ReadReport{.kind = Kind::breakthrough});
    }
    if (const auto star = sim::next_arrival_report(state, me)) {
        return order(sim::ReadReport{.kind = Kind::arrival, .number = star->star});
    }
    if (const auto leader = sim::next_leader_level(state, me)) {
        return order(sim::ReadReport{.kind = Kind::leader, .number = *leader});
    }
    if (const auto deed = sim::next_spy_deed(state, me)) {
        return order(sim::ReadReport{.kind = Kind::spies, .number = deed->record});
    }
    if (const auto message = sim::next_empire_message(state, me)) {
        if (sim::is_proposal_message(message->message)) {
            return order(sim::AnswerEmpire{.empire = message->empire, .accept = roll % 2 == 0});
        }
        return order(sim::ReadReport{.kind = Kind::message,
                                     .number = message->empire,
                                     .wordings = ui::audience_wordings(*s.assets, message->message)});
    }
    if (const auto q = sim::next_colonise_question(state, me, app::play_rules(s)->small.fix_settlers_together)) {
        if (q->planet != sim::kNoColonisePlanet) {
            return order(sim::ColoniseShip{.ship = q->ship, .accept = true});
        }
        return order(sim::SettleStar{.star = q->star, .planet = -1});
    }
    return order(sim::ReadReport{.kind = Kind::all});
}

// Whom he attacks at a star: the enemy with warships there that has the lowest number. When it has a colony there, too,
// that colony, the first one by its orbit: the window sends him there (#2379). `game`: the game, or a copy with its
// numbers.
template <class State>
std::pair<int, int> first_enemy(const State& game, int empires, int star, int human) {
    int found = -1;
    for (int i = 0; i < game.num_ships; ++i) {
        const int owner = game.ships.u8(i, kShipOwner);
        if (owner != human && owner < empires && game.ships.u8(i, kShipMode) == 0 &&
            game.ships.u16(i, kShipStar) == star && game.ships.u8(i, kShipKind) == 0) {
            found = found < 0 ? owner : std::min(found, owner);
        }
    }
    constexpr int kOrbits = 0x4A;
    for (int k = 0; k < 5 && found >= 0; ++k) {
        const int planet = game.stars.i16(star, kOrbits + 2 * k);
        const int colony = planet >= 0 ? int{game.planets.i16(planet, 0)} : -1;
        if (colony >= 0 && game.colonies.i8(colony, 0) == found) {
            return {-1, colony};
        }
    }
    return {found, -1};
}

// Two tables with the same people: at one all sit at one computer, at the other some of them sit elsewhere.
class TwoTables {
public:
    // What the line does with a request: lose it on the way there, or its answer on the way back.
    enum class Loses : std::uint8_t { nothing, request, answer };
    using Trouble = std::function<Loses(std::uint32_t)>;

    // Gives a guest his door and the host's table his seat in another way than by a call.
    using Wiring = std::function<void(TwoTables&, std::uint16_t, app::Session&, const app::AskPerson&)>;

    TwoTables(const fs::path& folder, std::size_t humans, const std::set<std::uint16_t>& elsewhere, Trouble line = {},
              Wiring wires = {})
        : data(folder),
          one(program(folder, game_of(humans))),
          host(program(folder, game_of(humans))),
          trouble(std::move(line)),
          wiring(std::move(wires)) {
        for (const std::uint16_t e : elsewhere) {
            join(e);
        }
    }

    // A program at another computer, new or anew after its end: nothing of an earlier one is left.
    void join(std::uint16_t e) {
        const auto person = static_cast<sim::PlayerId>(e);
        auto guest = program(data, std::nullopt);
        if (wiring) {
            wiring(*this, e, *guest, [this, e](const app::TurnQuestion& asked) { return answer(e, asked); });
            guests[e] = std::move(guest);
            return;
        }
        guest->door = std::make_shared<app::Door>(
            [this, person](const app::Request& r) -> std::optional<app::Answer> {
                const Loses what = trouble ? trouble(++sent) : Loses::nothing;
                if (what == Loses::request) {
                    return std::nullopt;
                }
                app::Answer answer = table.answer(person, r);
                if (!answer.copy.empty()) {
                    ++copies;
                    largest = std::max(largest, answer.copy.size());
                }
                return what == Loses::answer ? std::nullopt : std::optional{std::move(answer)};
            },
            person);
        guests[e] = std::move(guest);
        table.give_away(person, [this, e](const app::TurnQuestion& asked) { return answer(e, asked); });
    }

    // What the person says to a question of the turn: he attacks the first enemy he sees.
    std::pair<int, int> answer(std::uint16_t e, const app::TurnQuestion& asked) {
        const app::BattleQuestion& q = *asked.question;
        ++questions[static_cast<int>(q.kind)];
        CHECK(q.turn == nullptr);
        CHECK(q.tables == nullptr);
        CHECK(q.replay.seed == 0);
        const auto copy = app::copy_from_bytes(asked.copy);
        INFO((copy ? std::string{} : copy.error()));
        REQUIRE(copy.has_value());
        if (q.kind != app::BattleQuestion::Kind::target) {
            return std::pair{-1, -1};
        }
        const sim::TurnState seen = state_of(copy->game);
        return first_enemy(seen, seen.num_players, q.star, e);
    }

    void sit(std::uint16_t e) {
        INFO("empire " << e << " sits down");
        const auto map = app::take_seat(*one, e, "one door");
        INFO((map ? std::string{} : map.error()));
        REQUIRE(map.has_value());
        if (const auto guest = guests.find(e); guest != guests.end()) {
            const std::string error = far_one_sits(e);
            INFO(error);
            REQUIRE(error.empty());
            same_news(*guest->second);
        } else {
            const auto other = app::take_seat(*host, e, "one door");
            REQUIRE(other.has_value());
        }
        same("after sitting down");
    }

    // What waits for him is the same at both.
    void same_news(const app::Session& guest) {
        REQUIRE(guest.pending_news.size() == one->pending_news.size());
        for (std::size_t n = 0; n < guest.pending_news.size(); ++n) {
            CHECK(guest.pending_news[n].text == one->pending_news[n].text);
            CHECK(guest.pending_news[n].intro == one->pending_news[n].intro);
            CHECK(guest.pending_news[n].kind == one->pending_news[n].kind);
        }
        news += static_cast<int>(guest.pending_news.size());
        CHECK(guest.pending_reports == one->pending_reports);
        CHECK(guest.pending_summary == one->pending_summary);
        CHECK(guest.pending_invaders.has_value() == one->pending_invaders.has_value());
        CHECK(guest.new_ships_unread.command_points == one->new_ships_unread.command_points);
        CHECK(guest.new_ships_unread.command_used == one->new_ships_unread.command_used);
        CHECK(guest.new_ships_unread.leaving.size() == one->new_ships_unread.leaving.size());
        const auto words = [](const app::Session& s) {
            std::vector<std::string> out;
            for (const TurnEvent& event : s.log.events()) {
                out.push_back(event.text);
            }
            std::ranges::sort(out);
            return out;
        };
        CHECK(words(guest) == words(*one));
    }

    [[nodiscard]] app::Session& player(std::uint16_t e) {
        const auto guest = guests.find(e);
        return guest != guests.end() ? *guest->second : *host;
    }

    // Over a line: lets the time pass until his program knows that he may sit down, as every program waits for it.
    std::function<void(std::uint16_t)> until_his_turn{};
    // Returns the error, "" when he sits. His word can still be the one from before the turn: "not now", he asks again.
    std::string far_one_sits(std::uint16_t e) {
        std::string error = app::sit_down_far(player(e));
        for (int n = 0; n < 100 && !error.empty() && until_his_turn; ++n) {
            until_his_turn(e);
            error = app::sit_down_far(player(e));
        }
        return error;
    }

    // One order, made from what he sees at his own computer, at both tables.
    sim::CommandResult give(std::uint16_t e, const sim::Command& command) {
        const bool elsewhere = guests.contains(e);
        std::optional<sim::Command> translated = command;
        if (elsewhere) {
            translated = sim::with_numbers(command, save::to_game_numbers(host->person_numbers.at(e), *host->save));
        }
        const sim::CommandResult there = app::issue_command(player(e), command);
        INFO("order " << sim::to_text(command) << (translated ? " = " + sim::to_text(*translated) : " unknown") << ": "
                      << there.message);
        if (!translated) {
            CHECK_FALSE(there.ok());
            return there;
        }
        const sim::CommandResult here = app::issue_command(*one, *translated);
        INFO("at one computer: " << sim::to_string(here.refusal) << " " << here.message);
        ++(here.ok() ? done : refused);
        kinds.insert({translated->order.index(), here.ok()});
        CHECK(there.ok() == here.ok());
        if (here.ok()) {
            CHECK(there.answer == here.answer);
            CHECK(there.bc == here.bc);
        }
        if (every_order) {
            same("after an order");
        }
        return there;
    }

    void play_seat(std::uint16_t e, std::uint32_t roll) {
        for (int n = 0; n < 60; ++n) {
            const auto reading = next_reading(player(e), e, roll + static_cast<std::uint32_t>(n));
            if (!reading) {
                break;
            }
            if (give(e, *reading).ok()) {
                continue;
            }
            // Refused at both: a ship that cannot settle here is told to wait, and who asks for something gets a no.
            sim::Command no = *reading;
            if (auto* settle = std::get_if<sim::ColoniseShip>(&no.order)) {
                settle->accept = false;
            } else if (auto* reply = std::get_if<sim::AnswerEmpire>(&no.order)) {
                reply->accept = false;
            }
            if (no == *reading || !give(e, no).ok()) {
                ++unread;
                unread_order = sim::to_text(*reading);
                break;
            }
        }
        for (const sim::Command& order : orders_from(player(e), e, roll)) {
            (void)give(e, order);
        }
        for (const sim::Command& order : same_lists(player(e), e)) {
            (void)give(e, order);
        }
    }

    void end_seat(std::uint16_t e) {
        const bool last = app::finish_seat(*one);
        CHECK(app::finish_seat(player(e)) == last);
        app::leave_computer(*one);
        if (!guests.contains(e)) {
            app::leave_computer(*host);
        }
        same("after the end of a seat");
    }

    // At one computer, calculate the same fights as the host.
    void calculate_guest_battles(sim::TurnHooks& reference) const {
        reference.force_strategic = [this](const sim::BattleFight& f) {
            return guests.contains(static_cast<std::uint16_t>(f.attacker)) ||
                   guests.contains(static_cast<std::uint16_t>(f.defender));
        };
    }

    void end_turn() {
        sim::TurnHooks hooks;
        hooks.battle_target = [this](sim::TurnState& ts, sim::EconomyState& st, int star, int human) {
            ++targets;
            return first_enemy(st, ts.num_players, star, human);
        };
        sim::TurnHooks reference = hooks;
        calculate_guest_battles(reference);
        if (host->guests) {  // over a line the host keeps the report of a guest's battle; here its window would do that
            reference.battle_summary = [this](sim::TurnState&, sim::EconomyState& st, const sim::CombatSummary& s) {
                app::log_computed_battle(*one, st, s);
            };
        }
        const std::string error = app::end_turn(*one, reference);
        INFO(error);
        REQUIRE(error.empty());
        if (host_turn) {
            host_turn();
        } else {
            const std::string other = app::end_turn(*host, table.hooks(hooks));
            INFO(other);
            REQUIRE(other.empty());
        }
        for (app::Session* s : {one.get(), host.get()}) {
            s->pending_effects.clear();
            s->data_notice.clear();
        }
        same("after the turn");
    }

    void same(const char* when) const {
        const auto a = bytes_of(*one->save);
        const auto b = bytes_of(*host->save);
        if (a != b) {
            FAIL("THE GAMES PART " << when << ":" << first_differences(a, b));
        }
    }

    // Everybody has his turn, then the turn runs.
    void turn(int n) {
        for (const save::Seat& seat : save::living_seats(*one->save)) {
            sit(seat.empire);
            play_seat(seat.empire, static_cast<std::uint32_t>(n * 5 + seat.empire * 3));
            end_seat(seat.empire);
        }
        end_turn();
    }
    [[nodiscard]] bool over() const { return one->game_end || save::living_seats(*one->save).size() < 2; }

    fs::path data;
    std::unique_ptr<app::Session> one, host;
    app::HostTable table{*host};
    std::map<std::uint16_t, std::unique_ptr<app::Session>> guests{};
    Trouble trouble{};
    Wiring wiring{};
    std::function<void()> host_turn{};  // runs the turn at `host` in another way
    bool every_order = true;
    std::uint32_t sent = 0;
    int done = 0, refused = 0, targets = 0, copies = 0, news = 0;
    int unread = 0;
    std::string unread_order{};
    std::size_t largest = 0;
    std::map<int, int> questions{};
    std::set<std::pair<std::size_t, bool>> kinds{};
};

// An event with news in the next turn, at both tables: one of the whole galaxy, a plague at a colony of a computer
// player and pirates at its star.
inline void news_to_come(TwoTables& t, int turn) {
    const sim::TurnState before = state_of(*t.one->save);
    int colony = -1;
    for (int c = 0; c < before.num_colonies && colony < 0; ++c) {
        colony = before.colonies.i8(c, 0) >= 3 ? c : -1;
    }
    constexpr int kFlux = 9, kPirates = 14, kPlague = 16;
    const int slot = colony < 0 || turn % 3 == 0 ? kFlux : turn % 3 == 1 ? kPlague : kPirates;
    const int star = colony < 0 ? 0xFFFF : int{before.planets.u8(before.colonies.i16(colony, 2), 2)};
    for (app::Session* s : {t.one.get(), t.host.get()}) {
        auto next = std::make_shared<save::SaveFile>(*s->save);
        sim::TurnState state = state_of(*next);
        state.events.w8(slot, 0, slot == kFlux ? 0xFF : state.colonies.u8(colony, 0));
        state.events.w8(slot, 1, sim::ev_new);
        state.events.w8(slot, 2, 0);
        state.events.w16(slot, 3, slot == kFlux ? 0xFFFF : slot == kPlague ? colony : star);
        state.events.w16(slot, 5, 500);
        state.events.w16(slot, 7, 500);
        REQUIRE_FALSE(save::apply_turn_state(*next, state, "one door").has_value());
        s->save = std::move(next);
    }
}

// Made-up data whose stories name what their kind sets.
inline fs::path data_with_stories(const std::string& name) {
    const fs::path dir = test::make_galaxy_data(name);
    std::vector<formats::Bytes> entries;
    for (int k = 0; k < 160; ++k) {
        const int kind = k / 4 - 2;
        std::string text = std::format("story {}", k);
        if (kind == 2 || kind == 16 || kind == 17) {
            text += ": \x80";
        } else if (kind == 14 || kind == 15 || kind == 24 || kind == 25) {
            text += ": \x8B";
        } else if (kind == 29) {
            text += ": \x85";
        }
        entries.push_back(test::make_table(1, 200, text));
    }
    test::write_galaxy_file(dir / "EVENTMSE.LBX", test::make_lbx(entries));
    return dir;
}

// Made-up data with pictures for the program's boxes and for the list of the players, so they open as with real ones. A
// program lists the files of its data once, when it starts: they have to lie there by then.
inline fs::path data_with_boxes(const std::string& name) {
    fs::path dir = data_with_stories(name);
    const auto part = test::square_picture(1, 3);
    const auto spot = test::RleFrame(0).run(0, {3}).done();
    test::write_galaxy_file(dir / "TEXTBOX.LBX",
                            test::make_lbx({part, part, part, test::make_picture(1, 1, {spot, spot})}));
    test::write_galaxy_file(dir / "MULTIGM.LBX", test::make_lbx(std::vector<formats::Bytes>(200, part)));
    std::vector<formats::Bytes> fonts(16, test::make_palette_entry());
    fonts[0] = test::make_galaxy_font_entry();
    test::write_galaxy_file(dir / "FONTS.LBX", test::make_lbx(fonts));
    return dir;
}

// The same with the metal box and the button of the room of a network game, whose pictures are cut to size.
inline fs::path data_with_room(const std::string& name) {
    fs::path dir = data_with_boxes(name);
    const auto plate = [](std::uint16_t w, std::uint16_t h) {
        test::RleFrame face(0);
        for (int y = 0; y < h; ++y) {
            face.run(0, std::vector<std::uint8_t>(w, 3));
            face.down(1);
        }
        return test::make_picture(w, h, {face.done(), face.done()});
    };
    std::vector<formats::Bytes> parts(200, test::square_picture(1, 3));
    parts[11] = plate(408, 245);
    parts[13] = plate(152, 26);
    test::write_galaxy_file(dir / "MULTIGM.LBX", test::make_lbx(parts));
    return dir;
}

// The recording of a game plays from its start to its end and gives that game. To be asked after an order or a turn:
// the mark that somebody has ended his turn is recorded only with the next of them.
inline void plays_again(const app::Session& s) {
    REQUIRE(s.replay.record() != nullptr);
    const auto player = app::ReplayPlayer::open(s);
    INFO((player ? std::string{} : player.error()));
    REQUIRE(player.has_value());
    while ((*player)->step()) {
    }
    INFO((*player)->problem());
    CHECK((*player)->problem().empty());
    CHECK((*player)->at_end());
    CHECK(first_differences(bytes_of(*(*player)->session().save), bytes_of(*s.save)).empty());
}

// Whole turns at both tables with everything in them. `every_order`: the games are compared after each order as well,
// not only when somebody sits down, ends his turn or the turn has run.
inline void same_game(const std::string& folder, std::size_t humans, const std::set<std::uint16_t>& elsewhere, int most,
                      bool every_order, const TwoTables::Wiring& wiring = {}) {
    TwoTables t(data_with_stories(folder), humans, elsewhere, {}, wiring);
    t.every_order = every_order;
    int turns = 0;
    for (; turns < most && !t.over(); ++turns) {
        INFO("turn " << turns);
        if (turns % 2 == 1) {
            news_to_come(t, turns / 2);
        }
        t.turn(turns);
    }
    INFO(turns << " turns, " << t.done << " orders carried out, " << t.refused << " refused, " << t.targets
               << " targets, " << t.news << " news, " << t.kinds.size() << " kinds, " << t.copies
               << " copies, the largest " << t.largest << " bytes; unread " << t.unread << " " << t.unread_order);
    CHECK(t.unread == 0);
    CHECK(turns == most);
    CHECK(t.done > 150);
    CHECK(t.refused > 100);
    CHECK(t.targets > 0);
    CHECK(t.news > 0);
    CHECK(t.kinds.size() > 20);
    plays_again(*t.one);
    plays_again(*t.host);  // with people at other computers as well
    // Every game at one computer is as it was: nothing of the door is in it.
    CHECK(t.one->person_numbers.empty());
    CHECK(app::make_sidecar(*t.one).person_numbers.empty());
    CHECK_FALSE(app::make_sidecar(*t.host).person_numbers.empty());
}

// Asks as the program of empire 1, with the right numbers.
class Asker {
public:
    explicit Asker(app::HostTable& table) : table_(table) {}
    app::Answer operator()(decltype(app::Request::what) what) {
        return table_.answer(1, {.number = ++number_, .what = std::move(what)});
    }

private:
    app::HostTable& table_;
    std::uint32_t number_ = 0;
};

// The first person is through, so that the second may sit down.
inline void first_is_done(app::Session& host) {
    REQUIRE(app::take_seat(host, 0, "one door").has_value());
    (void)app::finish_seat(host);
    app::leave_computer(host);
}

inline app::Request::Order order_of(auto order) {
    return {.text = sim::to_text(sim::Command{.player = 1, .order = std::move(order)})};
}

}  // namespace two_tables
