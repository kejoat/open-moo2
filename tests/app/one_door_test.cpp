// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// One door for every change of a game (#1722, docs/design/one-door.md): people who sit at other computers, each with a
// session that holds only his copy, play the same game as people at one computer, byte for byte. Host and guests are
// sessions of one program; the line between them is a call that can lose what it carries. Made-up data.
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

#include "../../src/app/src/battle_questions.hpp"
#include "../../src/app/src/door_seat.hpp"
#include "../new_game_input.hpp"
#include "../ui/galaxy_fixture.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/build_lists.hpp"
#include "openmoo2/app/door.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/app/moved_settings.hpp"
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
#include "openmoo2/sim/order_numbers.hpp"
#include "openmoo2/sim/research.hpp"
#include "openmoo2/sim/rule_options.hpp"
#include "openmoo2/sim/turn_windows.hpp"
#include "openmoo2/ui/audience_screen.hpp"
#include "openmoo2/ui/galaxy_map.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

constexpr std::uint32_t kSeed = 0x1722'0001;
constexpr std::size_t kContact = 0x584, kTreaty = 0x627;
constexpr int kShipKind = 0x11, kShipOwner = 0x63, kShipMode = 0x64, kShipStar = 0x65;

std::vector<std::string> recommended_rules() {
    return sim::preset_options(sim::rule_option_registry(), sim::RuleMode::remake, sim::RulePreset::recommended);
}

// Two or three humans and computer players, five together, who know each other; everybody is at war with the fourth.
save::SaveFile game_of(std::size_t humans) {
    constexpr std::array<sim::HumanSetup, 3> kSeats{{{5, 0}, {2, 3}, {7, 5}}};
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

const std::shared_ptr<const content::GameRules>& raw_tables() {
    static const auto kRules = [] {
        auto loaded = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
        REQUIRE(loaded.has_value());
        return std::make_shared<const content::GameRules>(std::move(*loaded));
    }();
    return kRules;
}

// A program: with a game, or without one that waits for a copy.
std::unique_ptr<app::Session> program(const fs::path& data, std::optional<save::SaveFile> game) {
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

std::vector<std::uint8_t> bytes_of(const save::SaveFile& game) {
    auto out = save::serialize_save(game, "one door");
    REQUIRE(out.has_value());
    return std::move(*out);
}
sim::TurnState state_of(const save::SaveFile& game) {
    auto state = save::to_turn_state(game, "one door");
    REQUIRE(state.has_value());
    return std::move(*state);
}

// The first places in which two games differ, with the offset a 1.31 file has there.
std::string first_differences(const std::vector<std::uint8_t>& a, const std::vector<std::uint8_t>& b) {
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
std::vector<sim::Command> orders_from(const app::Session& s, std::uint16_t me, std::uint32_t roll) {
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
std::vector<sim::Command> same_lists(const app::Session& s, std::uint16_t me) {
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
std::optional<sim::Command> next_reading(app::Session& s, std::uint16_t me, std::uint32_t roll) {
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

// The enemy with warships at a star, the one with the lowest number: whom he attacks. From the game or from a copy.
std::pair<int, int> first_enemy(const sim::RecordTable& ships, int count, int empires, int star, int human) {
    int found = -1;
    for (int i = 0; i < count; ++i) {
        const int owner = ships.u8(i, kShipOwner);
        if (owner != human && owner < empires && ships.u8(i, kShipMode) == 0 && ships.u16(i, kShipStar) == star &&
            ships.u8(i, kShipKind) == 0) {
            found = found < 0 ? owner : std::min(found, owner);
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

    TwoTables(const fs::path& folder, std::size_t humans, const std::set<std::uint16_t>& elsewhere, Trouble line = {})
        : data(folder),
          one(program(folder, game_of(humans))),
          host(program(folder, game_of(humans))),
          trouble(std::move(line)) {
        for (const std::uint16_t e : elsewhere) {
            join(e);
        }
    }

    // A program at another computer, new or anew after its end: nothing of an earlier one is left.
    void join(std::uint16_t e) {
        const auto person = static_cast<sim::PlayerId>(e);
        auto guest = program(data, std::nullopt);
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
        table.give_away(person, [this, e](const app::TurnQuestion& asked) {
            const app::BattleQuestion& q = *asked.question;
            ++questions[static_cast<int>(q.kind)];
            CHECK(q.turn == nullptr);
            CHECK(q.tables == nullptr);
            CHECK(q.replay.seed == 0);
            const auto copy = app::copy_from_bytes(asked.copy);
            REQUIRE(copy.has_value());
            if (q.kind != app::BattleQuestion::Kind::target) {
                return std::pair{-1, -1};
            }
            const sim::TurnState seen = state_of(copy->game);
            return first_enemy(seen.ships, seen.num_ships, seen.num_players, q.star, e);
        });
    }

    void sit(std::uint16_t e) {
        INFO("empire " << e << " sits down");
        const auto map = app::take_seat(*one, e, "one door");
        INFO((map ? std::string{} : map.error()));
        REQUIRE(map.has_value());
        if (const auto guest = guests.find(e); guest != guests.end()) {
            const std::string error = app::sit_down_far(*guest->second);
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

    void end_turn() {
        sim::TurnHooks hooks;
        hooks.battle_target = [this](sim::TurnState& ts, sim::EconomyState& st, int star, int human) {
            ++targets;
            return first_enemy(st.ships, st.num_ships, ts.num_players, star, human);
        };
        const std::string error = app::end_turn(*one, hooks);
        INFO(error);
        REQUIRE(error.empty());
        const std::string other = app::end_turn(*host, table.hooks(hooks));
        INFO(other);
        REQUIRE(other.empty());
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
void news_to_come(TwoTables& t, int turn) {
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
fs::path data_with_stories(const std::string& name) {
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

}  // namespace

namespace {

// Whole turns at both tables with everything in them. `every_order`: the games are compared after each order as well,
// not only when somebody sits down, ends his turn or the turn has run.
void same_game(const std::string& folder, std::size_t humans, const std::set<std::uint16_t>& elsewhere, int most,
               bool every_order) {
    TwoTables t(data_with_stories(folder), humans, elsewhere);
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
    // Every game at one computer is as it was: nothing of the door is in it.
    CHECK(t.one->person_numbers.empty());
    CHECK(app::make_sidecar(*t.one).person_numbers.empty());
    CHECK_FALSE(app::make_sidecar(*t.host).person_numbers.empty());
}

}  // namespace

TEST_CASE("one door: a person at another computer plays the game of one computer, byte for byte (#1722)",
          "[app][one-door][hotseat]") {
    same_game("openmoo2-one-door", 2, {1}, 12, true);
}

TEST_CASE("one door: the same when the first person sits elsewhere (#1722)", "[app][one-door][hotseat]") {
    same_game("openmoo2-one-door-first", 2, {0}, 16, false);
}

TEST_CASE("one door: the same with three people who all sit elsewhere (#1722)", "[app][one-door][hotseat]") {
    same_game("openmoo2-one-door-three", 3, {0, 1, 2}, 12, false);
}

TEST_CASE("one door: a line that loses requests and answers changes nothing (#1722)", "[app][one-door][hotseat]") {
    const fs::path data = test::make_galaxy_data("openmoo2-one-door-line");
    using Loses = TwoTables::Loses;
    // Every third request is lost, every fourth answer.
    TwoTables t(data, 2, {1}, [](std::uint32_t n) {
        return n % 3 == 0 ? Loses::request : n % 4 == 0 ? Loses::answer : Loses::nothing;
    });
    for (int turn = 0; turn < 6; ++turn) {
        INFO("turn " << turn);
        t.turn(turn);
    }
    CHECK(t.done > 50);
}

TEST_CASE("one door: whoever loses the line comes back to the same place (#1722)", "[app][one-door][hotseat]") {
    const fs::path data = test::make_galaxy_data("openmoo2-one-door-back");
    using Loses = TwoTables::Loses;
    bool cut = false;
    Loses how = Loses::request;
    TwoTables t(data, 2, {1}, [&](std::uint32_t) { return cut ? how : Loses::nothing; });
    for (int turn = 0; turn < 6; ++turn) {
        INFO("turn " << turn);
        t.sit(0);
        t.play_seat(0, static_cast<std::uint32_t>(turn * 5));
        t.end_seat(0);
        t.sit(1);
        t.play_seat(1, static_cast<std::uint32_t>(turn * 5 + 3));
        // The line is cut at an order: once before it arrives, once before its answer comes back.
        const sim::Command order{.player = 1, .order = sim::SetTaxRate{.percent = 50}};
        how = turn % 2 == 0 ? Loses::request : Loses::answer;
        cut = true;
        CHECK_FALSE(app::issue_command(t.player(1), order).ok());
        CHECK_FALSE(app::issue_command(t.player(1), order).ok());
        cut = false;
        CHECK_FALSE(app::issue_command(t.player(1), order).ok());  // nothing goes through until he has sat down anew
        if (turn % 3 == 0) {
            t.join(1);  // his program was closed
        }
        if (how == Loses::answer) {
            REQUIRE(app::issue_command(*t.one, order).ok());  // it was carried out, once
        }
        REQUIRE(app::sit_down_far(t.player(1)).empty());
        t.same("after he came back");
        const auto tax = static_cast<std::uint8_t>(10 * (turn % 3));
        (void)t.give(1, {.player = 1, .order = sim::SetTaxRate{.percent = tax}});
        t.end_seat(1);
        t.end_turn();
    }
}

TEST_CASE("one door: orders are taken back at both computers (#1722)", "[app][one-door][undo]") {
    const fs::path data = test::make_galaxy_data("openmoo2-one-door-undo");
    TwoTables t(data, 2, {1});
    t.sit(0);
    t.end_seat(0);
    t.sit(1);
    app::Session& guest = t.player(1);
    while (const auto reading = next_reading(guest, 1, 1)) {
        REQUIRE(t.give(1, *reading).ok());
    }
    guest.undo.observe(guest);
    std::vector<std::vector<std::uint8_t>> copies{bytes_of(*guest.save)};
    std::vector<std::vector<std::uint8_t>> games{bytes_of(*t.host->save)};
    for (const sim::Command& order : orders_from(guest, 1, 7)) {
        if (app::undo_end_of(order) != app::UndoEnd::nothing || !app::issue_command(guest, order).ok()) {
            continue;
        }
        guest.undo.observe(guest);
        if (guest.undo.size() == copies.size()) {
            copies.push_back(bytes_of(*guest.save));
            games.push_back(bytes_of(*t.host->save));
        }
    }
    REQUIRE(copies.size() > 5);
    while (guest.undo.size() > 0) {
        copies.pop_back();
        games.pop_back();
        REQUIRE(guest.undo.take_back(guest).has_value());
        CHECK(bytes_of(*guest.save) == copies.back());
        CHECK(bytes_of(*t.host->save) == games.back());
    }
    CHECK(copies.size() == 1);
    // What was drawn or told stays: nothing goes back behind it, whatever a changed program asks for.
    const std::uint32_t before = guest.door->number();
    REQUIRE(app::issue_command(guest, {.player = 1, .order = sim::TalkScene{.other = 2, .opens = true}}).ok());
    const auto game = t.host->save;
    CHECK(guest.door->back(guest, before) == nullptr);
    CHECK(t.host->save == game);
}

TEST_CASE("one door: nobody orders for others, at the wrong time or what is no order (#1722)", "[app][one-door]") {
    const fs::path data = test::make_galaxy_data("openmoo2-one-door-others");
    TwoTables t(data, 2, {1});
    using Code = app::Answer::Code;
    std::uint32_t n = 0;
    const auto ask = [&](auto what) { return t.table.answer(1, {.number = ++n, .what = std::move(what)}); };
    const auto order = [](const std::string& text) { return app::Request::Order{.text = text}; };
    // Before he sits there, and while the other one does.
    CHECK(ask(order("tax 1 20")).code == Code::not_now);
    REQUIRE(app::take_seat(*t.host, 0, "one door").has_value());
    const auto at_table = t.host->save;
    CHECK(ask(app::Request::Sit{}).code == Code::not_now);
    CHECK(ask(app::Request::Done{}).code == Code::not_now);
    CHECK(t.host->save == at_table);
    (void)app::finish_seat(*t.host);
    app::leave_computer(*t.host);
    REQUIRE(ask(app::Request::Sit{}).code == Code::ok);

    // Whose order it is, the connection says.
    constexpr std::size_t kTax = 0x31;
    REQUIRE(ask(order("tax 0 30")).code == Code::ok);
    CHECK(t.host->save->players[1].raw[kTax] == 30);
    CHECK(t.host->save->players[0].raw[kTax] != 30);
    const auto sitting = t.host->save;
    // Nor can he say what the other one agreed to.
    const sim::Command agreed{.player = 1, .order = sim::ProposeTreaty{.other = 0, .kind = 7}, .consent = true};
    CHECK(ask(order(sim::to_text(agreed))).code == Code::refused);
    for (const std::string& nonsense :
         {std::string{}, std::string{"tax"}, std::string{"tax 1 999"}, std::string(20000, 'x'),
          std::string{"move 1 5 -1 65535"}, std::string{"build-queue 1 249 0 -1 -1 -1 -1 -1 -1 -1"},
          std::string{"build-queue 1 0 0 -32768 -1 -1 -1 -1 -1 -1"}, std::string{"found 1 499 359"}}) {
        INFO(nonsense.substr(0, 40));
        CHECK(ask(order(nonsense)).code != Code::ok);
    }
    CHECK(ask(app::Request::Talk{.other = 1}).code != Code::ok);
    CHECK(ask(app::Request::Talk{.other = 200}).code != Code::ok);
    REQUIRE(ask(app::Request::Talk{.other = 2}).talk.has_value());
    // Nor does he hear of the luck: only the counter-offer to a treaty is told before the order.
    CHECK(ask(app::Request::Preview{.text = "scrap 1 0"}).code != Code::ok);
    using Kind = app::ScreenMark::Kind;
    for (const Kind kind : {Kind::colony_opened, Kind::colonists_back, Kind::colony_calculated, Kind::notice_read,
                            Kind::home_star, static_cast<Kind>(77)}) {
        CHECK(ask(app::Request::Mark{.mark = {.kind = kind, .number = 249}}).code == Code::not_understood);
    }
    CHECK(ask(app::Request::Back{.to = 0}).code != Code::ok);
    CHECK(t.host->save == sitting);
    // A number out of the row is nothing.
    CHECK(t.table.answer(1, {.number = n + 5, .what = order("tax 1 0")}).code == Code::out_of_step);
    CHECK(t.table.answer(0, {.number = 1, .what = app::Request::Sit{}}).code == Code::not_now);
    CHECK(t.host->save == sitting);
}

// What the copy refuses is refused with its answer, and an answer never has the words of the computer that decides.
TEST_CASE("one door: a refusal tells nothing (#1722)", "[app][one-door]") {
    const fs::path data = test::make_galaxy_data("openmoo2-one-door-refusal");
    TwoTables t(data, 2, {1});
    // He has not met the last empire, so he does not know its colonies.
    for (app::Session* s : {t.one.get(), t.host.get()}) {
        auto next = std::make_shared<save::SaveFile>(*s->save);
        next->players[1].raw[kContact + 4] = next->players[4].raw[kContact + 1] = 0;
        s->save = std::move(next);
    }
    t.sit(0);
    t.end_seat(0);
    t.sit(1);
    app::Session& guest = t.player(1);
    const auto known = static_cast<std::uint16_t>(t.host->person_numbers.at(1).colonies.size());
    REQUIRE(known < t.host->save->header.colony_slot_high_water);  // there are some he does not know
    std::set<std::string> answers;
    for (std::uint16_t c = known; c < 250; ++c) {
        const auto r = app::issue_command(guest, {.player = 1, .order = sim::BuyProduction{.colony = c}});
        CHECK_FALSE(r.ok());
        answers.insert(std::regex_replace(r.message, std::regex{"[0-9]+"}, "n"));
    }
    CHECK(answers.size() == 1);  // the same for the number of a colony of the game and for one that is none
    // The state of the luck is in no answer, neither in the copy nor behind a reply.
    REQUIRE(app::issue_command(guest, {.player = 1, .order = sim::TalkScene{.other = 2, .opens = true}}).ok());
    const std::uint32_t before = t.host->save->header.rng_seed;
    const auto gift =
        app::issue_command(guest, {.player = 1, .order = sim::OfferGift{.other = 2, .kind = 4, .amount = 10}});
    const auto copy = bytes_of(*guest.save);
    for (const std::uint32_t secret : {before, t.host->save->header.rng_seed}) {
        CHECK(gift.reply_wording != secret);
        CHECK(gift.offer_wording != secret);
        const std::array<std::uint8_t, 4> raw{
            static_cast<std::uint8_t>(secret), static_cast<std::uint8_t>(secret >> 8U),
            static_cast<std::uint8_t>(secret >> 16U), static_cast<std::uint8_t>(secret >> 24U)};
        CHECK(std::ranges::search(copy, raw).empty());
    }
}

TEST_CASE("one door: the marks of the screens reach the game (#1722)", "[app][one-door]") {
    const fs::path data = test::make_galaxy_data("openmoo2-one-door-marks");
    TwoTables t(data, 2, {1});
    t.sit(0);
    t.end_seat(0);
    t.sit(1);
    app::Session& guest = t.player(1);
    const save::PersonNumbers& numbers = t.host->person_numbers.at(1);
    std::uint16_t his = save::kNoRecord;
    for (std::uint16_t c = 0; c < guest.save->colonies.size(); ++c) {
        his = guest.save->colonies[c].owner == 1 && his == save::kNoRecord ? c : his;
    }
    REQUIRE(his != save::kNoRecord);
    const std::uint16_t of_game = save::colony_of_game(numbers, *t.host->save, his).value_or(save::kNoRecord);
    const std::size_t star = guest.save->planets[guest.save->colonies[his].planet].star;
    CHECK(app::colony_of_star(guest, star) == his);
    CHECK(app::colony_of_star(*t.one, star) == of_game);
    t.same("after a click on a star");
    const auto& mine = guest.save->players[1].raw;
    const std::size_t home = guest.save->planets[static_cast<std::size_t>(mine[0x29] | (mine[0x2A] << 8))].star;
    CHECK(app::name_home_star(*t.one, "Our star"));
    guest.door->mark(guest, {.kind = app::ScreenMark::Kind::home_star, .name = "Our star"});
    CHECK(guest.save->stars[home].name == "Our star");
    t.same("after the name of the home star");
    for (const std::string& odd : {std::string{}, std::string{"\x01"}, std::string{"\xE4"}, std::string(15, 'a')}) {
        guest.door->mark(guest, {.kind = app::ScreenMark::Kind::home_star, .name = odd});
        CHECK(guest.save->stars[home].name == "Our star");  // the rule of an order that renames
    }
    t.same("after names that are none");
    app::note_summary_shown(*t.one);
    app::note_summary_shown(guest);
    t.same("after the summary");
}

// What his program orders by itself, and what stands beside the game, for a person at another computer.
TEST_CASE("one door: exploring ships and waiting build items (#1722)", "[app][one-door][hotseat]") {
    const fs::path data = test::make_galaxy_data("openmoo2-one-door-scouts");
    TwoTables t(data, 2, {1});
    // He has been at no star but his own, so there is something to explore.
    constexpr std::size_t kExplored = 0x33, kColonies = 0x38;
    for (app::Session* s : {t.one.get(), t.host.get()}) {
        auto next = std::make_shared<save::SaveFile>(*s->save);
        for (save::Star& star : next->stars) {
            star.raw[kExplored] &= static_cast<std::uint8_t>(0xFDU | (star.raw[kColonies] & 2U));
        }
        s->save = std::move(next);
    }
    t.sit(0);
    t.end_seat(0);
    t.sit(1);
    app::Session& guest = t.player(1);
    const save::PersonNumbers& numbers = t.host->person_numbers.at(1);
    const auto ship = std::ranges::find_if(
        guest.save->ships, [](const save::Ship& s) { return s.owner == 1 && s.mode == 0 && s.raw[kShipKind] == 0; });
    REQUIRE(ship != guest.save->ships.end());
    const auto his = static_cast<std::uint16_t>(ship - guest.save->ships.begin());
    REQUIRE(app::toggle_scouts(*t.one, {save::ship_of_game(numbers, his).value()}).started == 1);
    CHECK(app::toggle_scouts(guest, {his}).started == 1);
    const auto colony = std::ranges::find(guest.save->colonies, std::uint8_t{1}, &save::Colony::owner);
    REQUIRE(colony != guest.save->colonies.end());
    const auto place = static_cast<std::uint16_t>(colony - guest.save->colonies.begin());
    std::vector<std::int16_t> items;
    for (std::int16_t building = 1; building < 40; ++building) {
        items.push_back(building);
    }
    items = tidy_build_items(items);  // as the window with the lists gives them
    const auto here = app::put_on_colony(*t.one, save::colony_of_game(numbers, *t.host->save, place).value(), items);
    CHECK(app::put_on_colony(guest, place, items).waiting == here.waiting);
    CHECK(here.waiting > 0);
    t.same("after the orders");
    t.end_seat(1);
    int orders = 0;
    for (int turn = 0; turn < 8; ++turn) {
        INFO("turn " << turn);
        CHECK(t.host->scouts == t.one->scouts);  // in the save of the game, with its numbers
        CHECK(t.host->build_waits == t.one->build_waits);
        t.end_turn();
        const auto before = t.host->journal.size();
        t.sit(0);
        t.end_seat(0);
        const auto first = t.host->journal.size();
        t.sit(1);  // his program gives the orders of the new turn
        orders += static_cast<int>(t.host->journal.size() - first);
        CHECK(first >= before);
        t.end_seat(1);
    }
    CHECK(orders > 0);
}

// The numbers go into the save of the game, and whoever comes back after loading finds the same ones.
TEST_CASE("one door: the numbers of a person are saved with the game (#1722)", "[app][one-door][save]") {
    const fs::path data = test::make_galaxy_data("openmoo2-one-door-saved");
    TwoTables t(data, 2, {1});
    for (int turn = 0; turn < 8 && !t.over(); ++turn) {
        t.turn(turn);
    }
    const save::Sidecar beside = app::make_sidecar(*t.host);
    REQUIRE_FALSE(beside.person_numbers.empty());
    const auto bytes = app::copy_to_bytes(*t.host->save, beside);  // any game goes through the format of the Remake
    REQUIRE(bytes.has_value());
    const auto read = app::copy_from_bytes(*bytes);
    REQUIRE(read.has_value());
    CHECK(read->beside.person_numbers == beside.person_numbers);
    CHECK(read->beside.options == beside.options);
    const auto before = t.host->person_numbers;
    t.host->sidecar->person_numbers = read->beside.person_numbers;
    app::restore_person_numbers(*t.host);
    CHECK(t.host->person_numbers == before);
    // A game in which nobody ever sat elsewhere has no such line, and its file no such section.
    const auto alone = app::copy_to_bytes(*t.one->save, app::make_sidecar(*t.one));
    REQUIRE(alone.has_value());
    const std::string tag{"nums"};
    CHECK(std::ranges::search(*alone, tag).empty());
    CHECK_FALSE(std::ranges::search(*bytes, tag).empty());
}

// ---- a program that was changed, or is no OpenMOO2 at all ----

namespace {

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
void first_is_done(app::Session& host) {
    REQUIRE(app::take_seat(host, 0, "one door").has_value());
    (void)app::finish_seat(host);
    app::leave_computer(host);
}

app::Request::Order order_of(auto order) {
    return {.text = sim::to_text(sim::Command{.player = 1, .order = std::move(order)})};
}

}  // namespace

TEST_CASE("one door: a preview tells the counter-offer and nothing else (#1722)", "[app][one-door]") {
    const fs::path data = test::make_galaxy_data("openmoo2-one-door-preview");
    TwoTables t(data, 2, {1});
    first_is_done(*t.host);
    Asker ask(t.table);
    REQUIRE(ask(app::Request::Sit{}).code == app::Answer::Code::ok);
    int plain = 0;
    for (std::uint8_t other = 2; other < 5; ++other) {
        for (std::uint8_t kind = 0; kind < 12; ++kind) {
            const sim::Command treaty{.player = 1, .order = sim::ProposeTreaty{.other = other, .kind = kind}};
            const auto would = save::preview_command(*t.host->save, *app::play_rules(*t.host), treaty, "one door");
            REQUIRE(would.has_value());
            const app::Answer told = ask(app::Request::Preview{.text = sim::to_text(treaty)});
            CAPTURE(int{other}, int{kind}, would->answer, would->reply, would->offer_kind);
            CHECK(told.result.ok() == would->ok());
            CHECK(told.result.answer == 0);
            CHECK(told.result.reply == 0);
            CHECK(told.result.reply_wording == 0);
            CHECK((told.result.message.empty() || !told.result.ok()));  // a refusal has the words of his copy
            CHECK_FALSE(told.drew);
            CHECK(told.copy.empty());
            CHECK(told.result.offer_kind == would->offer_kind);
            CHECK(told.result.offer_bc == (would->offer_kind != 0 ? would->offer_bc : 0));
            plain += would->ok() && would->offer_kind == 0 && (would->answer != 0 || would->reply != 0) ? 1 : 0;
        }
    }
    CHECK(plain > 0);  // there was something to hide
    // Why an order was refused that his copy cannot judge: always the same.
    std::set<sim::CommandRefusal> why;
    for (std::uint8_t kind = 0; kind < 12; ++kind) {
        for (const std::uint16_t what : std::array<std::uint16_t, 4>{0, 1, 40, 200}) {
            const auto demand = ask(order_of(sim::Demand{.other = 2, .kind = kind, .target = what}));
            const auto gift = ask(
                order_of(sim::OfferGift{.other = 2, .kind = kind, .amount = static_cast<std::uint16_t>(60000 + what)}));
            for (const app::Answer& a : {demand, gift}) {
                if (a.code == app::Answer::Code::refused) {
                    why.insert(a.result.refusal);
                    CHECK(a.result.message.empty());
                }
            }
        }
    }
    CHECK(why == std::set{sim::CommandRefusal::not_possible});
}

TEST_CASE("one door: whatever somebody sends to be kept, the game can be saved (#1722)", "[app][one-door][save]") {
    const fs::path data = test::make_galaxy_data("openmoo2-one-door-flood");
    TwoTables t(data, 2, {1});
    first_is_done(*t.host);
    Asker ask(t.table);
    const app::Answer sat = ask(app::Request::Sit{});
    REQUIRE(sat.code == app::Answer::Code::ok);
    const auto copy = app::copy_from_bytes(sat.copy);
    REQUIRE(copy.has_value());
    const auto number_of = [](const auto& list, std::uint8_t owner) {
        return static_cast<std::uint16_t>(
            std::ranges::find_if(list, [owner](const auto& r) { return r.owner == owner; }) - list.begin());
    };
    const std::uint16_t mine = number_of(copy->game.colonies, 1), ship = number_of(copy->game.ships, 1);
    REQUIRE((mine < copy->game.colonies.size() && ship < copy->game.ships.size()));
    const std::string wait = format_build_wait({.empire = 1, .colony = mine, .items = {7, 8}});
    const std::string scout = format_scout({.empire = 1, .ship = ship, .name = 4000000000U});
    const auto savable = [&t] {
        const auto bytes = app::copy_to_bytes(*t.host->save, app::make_sidecar(*t.host));
        INFO((bytes ? std::string{} : bytes.error()));
        CHECK(bytes.has_value());
    };
    // The same line again and again, more than any game has: nothing is taken.
    app::OwnLines flood{.waits = std::vector(100000, wait), .scouts = std::vector(100000, scout)};
    CHECK(ask(app::Request::Keep{.own = flood}).code == app::Answer::Code::not_understood);
    CHECK(t.host->build_waits.empty());
    CHECK(t.host->scouts.empty());
    savable();
    CHECK(ask(app::Request::Done{.own = flood}).code == app::Answer::Code::not_understood);
    CHECK(app::human_at_computer(*t.host) == std::uint16_t{1});  // his turn goes on
    // As many as are looked at: one for a colony and one for a ship, and none for what is not his.
    MapNotes notes;
    notes.set({.star = 1, .text = "here"});
    notes.set({.star = 900, .text = "nowhere"});
    app::OwnLines own{.log = std::vector(8000, std::string{"3 "} + std::string{event_kind_key(EventKind{})} +
                                                   " none 0 " + std::string(240, 'x')),
                      .notes = notes.to_lines(),
                      .waits = std::vector(4000, wait),
                      .scouts = std::vector(4000, scout)};
    for (std::uint16_t c = 0; c < 250; ++c) {
        if (copy->game.colonies[c].owner != 1) {
            own.waits.push_back(format_build_wait({.empire = 1, .colony = c, .items = {7}}));
        }
    }
    for (std::uint16_t s = 0; s < 500; ++s) {
        if (copy->game.ships[s].owner != 1) {
            own.scouts.push_back(format_scout({.empire = 1, .ship = s, .name = 1}));
        }
    }
    CHECK(ask(app::Request::Keep{.own = own}).code == app::Answer::Code::ok);
    CHECK(t.host->build_waits.size() == 1);
    CHECK(t.host->scouts.size() == 1);
    CHECK(t.host->log.size() == kLogLimitMax);
    REQUIRE(t.host->notes.size() > 1);
    CHECK(t.host->notes[1].to_lines().size() == 1);
    savable();
    CHECK(ask(app::Request::Done{.own = own}).code == app::Answer::Code::ok);
    savable();
}

TEST_CASE("one door: a program that asks without end does not fill the memory (#1722)", "[app][one-door]") {
    const fs::path data = test::make_galaxy_data("openmoo2-one-door-memory");
    TwoTables t(data, 2, {1});
    first_is_done(*t.host);
    Asker ask(t.table);
    REQUIRE(ask(app::Request::Sit{}).code == app::Answer::Code::ok);
    // Every game that somebody still holds.
    std::vector<std::weak_ptr<const save::SaveFile>> games;
    const auto held = [&games] {
        return static_cast<std::size_t>(std::ranges::count_if(games, [](const auto& g) { return !g.expired(); }));
    };
    using Kind = app::ScreenMark::Kind;
    for (std::uint32_t n = 0; n < 400; ++n) {
        REQUIRE(
            ask(app::Request::Mark{.mark = {.kind = Kind::info_page, .value = static_cast<std::uint8_t>(n % 2 + 1)}})
                .code == app::Answer::Code::ok);
        games.emplace_back(t.host->save);
    }
    CHECK(held() <= 3);  // a look at a screen is no state to go back to
    games.clear();
    constexpr std::size_t kPlan = 2000;  // orders in a turn (docs/design/network-steps.md)
    std::size_t given = 0;
    for (; given < 500; ++given) {
        const auto percent = static_cast<std::uint8_t>(given % 2 * 10);
        REQUIRE(ask(order_of(sim::SetTaxRate{.percent = percent})).code == app::Answer::Code::ok);
        games.emplace_back(t.host->save);
    }
    CHECK(held() <= 2 * app::kUndoSteps + 2);
    // More orders than anybody gives are refused, and he can still end his turn. Sitting down again counts no anew.
    for (; given < kPlan; ++given) {
        (void)ask(app::Request::Order{.text = "tax"});
    }
    REQUIRE(ask(app::Request::Sit{}).code == app::Answer::Code::ok);
    const auto before = t.host->save;
    CHECK(ask(order_of(sim::SetTaxRate{.percent = 50})).code == app::Answer::Code::refused);
    CHECK(t.host->save == before);
    for (int n = 0; n < 10000; ++n) {
        (void)ask(app::Request::Back{.to = 0});
    }
    CHECK(ask(app::Request::Talk{.other = 2}).code == app::Answer::Code::refused);
    CHECK(ask(app::Request::Done{}).code == app::Answer::Code::ok);
}

// ---- the other computer was started anew ----

TEST_CASE("one door: whoever asked too early and comes back with a new program gets in (#1722)", "[app][one-door]") {
    const fs::path data = test::make_galaxy_data("openmoo2-one-door-early");
    TwoTables t(data, 2, {1});
    REQUIRE(app::take_seat(*t.host, 0, "one door").has_value());
    CHECK_FALSE(app::sit_down_far(t.player(1)).empty());
    (void)app::finish_seat(*t.host);
    app::leave_computer(*t.host);
    auto fresh = program(data, std::nullopt);  // the line of the first program ends with it
    fresh->door = std::make_shared<app::Door>(
        [&t](const app::Request& r) { return std::optional{t.table.answer(1, r)}; }, sim::PlayerId{1});
    CHECK(app::sit_down_far(*fresh).empty());
}

TEST_CASE("one door: a program that stays open gets in again when the other computer was started anew (#1722)",
          "[app][one-door][hotseat]") {
    const fs::path data = test::make_galaxy_data("openmoo2-one-door-restart");
    const auto host = program(data, game_of(2));
    auto table = std::make_unique<app::HostTable>(*host);
    table->give_away(1);
    const auto guest = program(data, std::nullopt);
    const app::Line line = [&table](const app::Request& r) { return std::optional{table->answer(1, r)}; };
    guest->door = std::make_shared<app::Door>(line, sim::PlayerId{1});
    const auto tax = [&guest](std::uint8_t percent) {
        return app::issue_command(*guest, {.player = 1, .order = sim::SetTaxRate{.percent = percent}}).ok();
    };
    // The program that decides ends and comes back with this state of the game.
    const auto restart = [&](const std::shared_ptr<const save::SaveFile>& game) {
        table.reset();
        app::leave_computer(*host);
        host->save = game;
        host->scouts.clear();
        host->person_numbers.clear();
        table = std::make_unique<app::HostTable>(*host);
        table->give_away(1);
    };
    first_is_done(*host);
    REQUIRE(app::sit_down_far(*guest).empty());
    const auto start = host->save;
    for (int n = 0; n < 5; ++n) {
        REQUIRE(tax(static_cast<std::uint8_t>(10 * (n % 2 + 1))));
    }
    const auto ship = std::ranges::find_if(
        guest->save->ships, [](const save::Ship& s) { return s.owner == 1 && s.mode == 0 && s.raw[kShipKind] == 0; });
    REQUIRE(ship != guest->save->ships.end());
    guest->scouts = {{.empire = 1, .ship = static_cast<std::uint16_t>(ship - guest->save->ships.begin()), .name = 1}};
    // An order is what he notices it by: it is not carried out, and he sits down again.
    restart(start);
    CHECK_FALSE(tax(30));
    CHECK_FALSE(tax(30));
    CHECK(host->save == start);
    REQUIRE(app::sit_down_far(*guest).empty());
    CHECK(guest->scouts.empty());  // the older state of the game has none
    CHECK(tax(30));
    CHECK(tax(40));
    // The same when sitting down is the first thing he asks for, and when his seat was taken back for a while.
    restart(host->save);
    REQUIRE(app::sit_down_far(*guest).empty());
    CHECK(tax(20));
    table->take_back(1);
    CHECK_FALSE(tax(30));
    table->give_away(1);
    REQUIRE(app::sit_down_far(*guest).empty());
    CHECK(tax(30));
    constexpr std::size_t kTax = 0x31;
    CHECK(host->save->players[1].raw[kTax] == 30);
    // Whoever only lost the line keeps what his program remembers.
    guest->scouts = {{.empire = 1, .ship = 0, .name = 1}};
    REQUIRE(app::sit_down_far(*guest).empty());
    CHECK(guest->scouts.size() == 1);
}

TEST_CASE("one door: whoever comes back in the middle of his turn does not begin it again (#1722)",
          "[app][one-door][hotseat]") {
    TwoTables t(data_with_stories("openmoo2-one-door-again"), 2, {1});
    t.sit(0);
    t.end_seat(0);
    t.sit(1);
    app::Session& guest = t.player(1);
    const save::PersonNumbers& numbers = t.host->person_numbers.at(1);
    const auto colony = std::ranges::find(guest.save->colonies, std::uint8_t{1}, &save::Colony::owner);
    REQUIRE(colony != guest.save->colonies.end());
    const auto place = static_cast<std::uint16_t>(colony - guest.save->colonies.begin());
    const std::uint16_t of_game = save::colony_of_game(numbers, *t.host->save, place).value();
    std::vector<std::int16_t> items;
    for (std::int16_t building = 1; building < 40; ++building) {
        items.push_back(building);
    }
    items = tidy_build_items(items);
    sim::SetBuildQueue full{.colony = place};  // with ships, so that also what he can build has to wait
    full.items.fill(-50);
    REQUIRE(t.give(1, {.player = 1, .order = full}).ok());
    REQUIRE(app::put_on_colony(*t.one, of_game, items).waiting > 0);
    REQUIRE(app::put_on_colony(guest, place, items).waiting > 0);
    t.end_seat(1);
    news_to_come(t, 1);
    t.end_turn();
    t.sit(0);
    t.end_seat(0);
    t.sit(1);
    REQUIRE_FALSE(guest.pending_news.empty());
    // He makes room in the list and loses the line: the waiting items come with the next turn, as at one computer.
    sim::SetBuildQueue shorter{.colony = place};
    shorter.items.fill(-1);
    shorter.items[0] = -50;
    REQUIRE(t.give(1, {.player = 1, .order = shorter}).ok());
    REQUIRE(app::sit_down_far(guest).empty());
    t.same("after he came back");
    CHECK(guest.build_waits.size() == 1);
    // As long as he has not read the reports they come again, afterwards no more.
    CHECK_FALSE(guest.pending_news.empty());
    t.play_seat(1, 7);
    REQUIRE(t.unread == 0);
    REQUIRE(t.give(1, {.player = 1, .order = sim::ReadReport{.kind = sim::ReadReport::Kind::all}}).ok());
    REQUIRE(save::reports_done(*t.host->save, 1));
    guest.pending_news.clear();
    guest.pending_reports.clear();
    REQUIRE(app::sit_down_far(guest).empty());
    CHECK(guest.pending_news.empty());
    CHECK(guest.pending_reports.empty());
    CHECK_FALSE(guest.pending_summary);
    t.same("after he came back again");
    t.end_seat(1);
}

// ---- what goes with a question of the turn ----

TEST_CASE("one door: a question of the turn has only what its window shows (#1722)", "[app][one-door]") {
    const fs::path data = test::make_galaxy_data("openmoo2-one-door-questions");
    TwoTables t(data, 2, {1});
    using Kind = app::BattleQuestion::Kind;
    std::vector<app::BattleQuestion> asked;
    t.table.give_away(1, [&asked](const app::TurnQuestion& q) {
        asked.push_back(*q.question);
        return std::pair{-1, -1};
    });
    first_is_done(*t.host);
    Asker ask(t.table);
    REQUIRE(ask(app::Request::Sit{}).code == app::Answer::Code::ok);
    REQUIRE(ask(app::Request::Done{}).code == app::Answer::Code::ok);

    sim::TurnState turn = state_of(*t.host->save);
    auto tables = save::to_economy_state(*t.host->save, "one door");
    REQUIRE(tables.has_value());
    int colony = -1;
    for (int c = 0; c < turn.num_colonies; ++c) {
        colony = turn.colonies.i8(c, 0) == 1 ? c : colony;
    }
    REQUIRE(colony >= 0);
    const sim::TurnHooks hooks = t.table.hooks({});
    sim::InvasionResult fight{.seed = 77, .screen_seed = 78, .techs = {3, 4, 5, 6}, .tech_count = 4, .planet = 0};
    fight.attacker[0] = 2;  // empire 2 attacks empire 1
    fight.defender[0] = 1;
    hooks.invasion_shown(turn, *tables, colony, 2, true, fight);
    REQUIRE(asked.size() == 1);
    CHECK(asked[0].kind == Kind::invasion);
    CHECK(asked[0].won);
    CHECK(asked[0].replay.attacker == fight.attacker);
    CHECK(asked[0].replay.defender == fight.defender);
    CHECK(asked[0].replay.techs == std::array<int, 4>{});  // nothing tells him what the other one has learned
    CHECK(asked[0].replay.tech_count == 0);
    CHECK(asked[0].replay.seed == 0);
    CHECK(asked[0].replay.screen_seed == 0);
    CHECK(asked[0].techs.empty());

    // The box after a bombing lists what was destroyed; how many hits the fleet had stands in no line.
    sim::BombRecord record{};
    for (std::size_t b = 0; b < record.size(); ++b) {
        record[b] = static_cast<std::uint8_t>(b + 1);
    }
    record[5] = 0;  // no biological weapon: the count of its dead is not shown either
    sim::set_bombed_colony(record, colony);
    asked.clear();
    hooks.colony_bombed(turn, *tables, colony, 2, record);
    REQUIRE(asked.size() == 1);
    CHECK(asked[0].kind == Kind::bombed);
    for (const std::size_t shown :
         {std::size_t{0}, std::size_t{8}, std::size_t{0xD}, std::size_t{0xE}, std::size_t{0x3E}, std::size_t{0x42}}) {
        CHECK(asked[0].record[shown] == record[shown]);
    }
    for (const std::size_t hidden : {std::size_t{2}, std::size_t{3}, std::size_t{4}, std::size_t{6}, std::size_t{7},
                                     std::size_t{0x3F}, std::size_t{0x40}, std::size_t{0x41}}) {
        CAPTURE(hidden);
        CHECK(asked[0].record[hidden] == 0);
    }
    record[5] = 9;
    asked.clear();
    hooks.colony_bombed(turn, *tables, colony, 2, record);
    REQUIRE(asked.size() == 1);
    CHECK(asked[0].record[5] == 1);
    CHECK(asked[0].record[0x3F] == record[0x3F]);
}

// ---- the last person of a game ----

TEST_CASE("one door: no turn runs on a copy, also for the last person of the game (#1722)", "[app][one-door]") {
    const fs::path data = test::make_galaxy_data("openmoo2-one-door-last");
    save::SaveFile game = game_of(2);
    constexpr std::size_t kEliminated = 0x24;
    game.players[0].raw[kEliminated] = 1;
    save::set_game_mode(game, save::GameMode::single);
    const auto host = program(data, std::move(game));
    REQUIRE(save::living_seats(*host->save).size() == 1);
    host->viewer = 1;  // the game goes on with him alone
    app::HostTable table(*host);
    table.give_away(1);
    const auto guest = program(data, std::nullopt);
    guest->door = std::make_shared<app::Door>(
        [&table](const app::Request& r) { return std::optional{table.answer(1, r)}; }, sim::PlayerId{1});
    auto map = app::take_far_seat(*guest, "one door");
    INFO((map ? std::string{} : map.error()));
    REQUIRE(map.has_value());
    CHECK_FALSE(app::hotseat_game(*guest));
    const auto date = [](const app::Session& s) { return save::full_stardate(*s.save); };
    const std::uint32_t before = date(*host);
    const auto copy = guest->save;
    CHECK_FALSE(app::end_turn(*guest, {}).empty());
    CHECK(guest->save == copy);
    auto* shown = dynamic_cast<ui::GalaxyMapScreen*>(map->get());
    REQUIRE(shown != nullptr);
    (void)shown->press_turn();
    CHECK(date(*guest) == before);
    CHECK(date(*host) == before);                       // the other computer runs it when it wants to
    CHECK(save::living_seats(*host->save).at(0).done);  // and he is through
}

// Every place of the program that puts another game into the session: a new one has to go through the door, or say here
// why only the computer that decides gets there.
TEST_CASE("one door: no other place changes the game (#1722)", "[app][one-door]") {
    const std::map<std::string, int> known{
        {"app.cpp", 5},              // loading (3), issue_command(), end_turn()
        {"campaign_editor.cpp", 1},  // a goal of a test of the editor: a campaign has no other computer
        {"door_far.cpp", 2},         // the copy arrives
        {"home_star.cpp", 1},
        {"hotseat.cpp", 7},          // looking whether a map can be shown, sitting down, the end of a seat
        {"last_save.cpp", 2},        // the end of the program: a save is written, and there is none at another computer
        {"new_game.cpp", 1},         // another game
        {"running_rules.cpp", 1},    // refused at another computer
        {"running_session.hpp", 1},  // a load or a new game that failed: the game of before comes back
        {"settings_effects.cpp", 2},
        {"turn_reports.cpp", 2},
        {"turn_run.cpp", 2},  // the turn, only here
        {"undo.cpp", 2},
    };
    std::map<std::string, int> found;
    const std::regex change{R"((\bs|\bsession_?)(\.|->)save = |exchange\((session|s)\.save)"};
    for (const auto& file : fs::directory_iterator(fs::path(OPENMOO2_SOURCE_DIR) / "src" / "app" / "src")) {
        std::ifstream in(file.path());
        for (std::string line; std::getline(in, line);) {
            if (std::regex_search(line, change)) {
                ++found[file.path().filename().string()];
            }
        }
    }
    for (const auto& [name, places] : found) {
        INFO(name << ": " << places << " places");
        CHECK((known.contains(name) && known.at(name) == places));
    }
    CHECK(found.size() == known.size());
}
