// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Taking back orders (#302): every kind of order is sorted in, a step puts back the game byte for byte, the random
// generator with it, and whatever cannot be taken back ends the chain. The last case needs real saves (MOO2_SAVE_DIR).
#include "openmoo2/app/undo.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <format>
#include <set>
#include <string>
#include <variant>
#include <vector>

#include "../save/synthetic_save.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/races_screen.hpp"
#include "openmoo2/save/save.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

// The session's game as save bytes.
std::vector<std::uint8_t> bytes_of(const app::Session& s) {
    auto b = save::serialize_save(*s.save, "s.gam");
    REQUIRE(b.has_value());
    return {b->begin(), b->end()};
}

// The program's rule tables.
std::shared_ptr<const content::GameRules> load_rules() {
    auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    return std::make_shared<const content::GameRules>(std::move(*rules));
}

// Gives the session the synthetic galaxy save.
void synthetic(app::Session& s) {
    auto parsed = save::parse_save(test::loadable_galaxy_save_bytes(), "s.gam");
    REQUIRE(parsed.has_value());
    s.save = std::make_shared<const save::SaveFile>(std::move(*parsed));
    s.comforts = ComfortFeatures{};
}

// A change as an order makes it: a new save, a journal line, the order noted.
void change(app::Session& s, const sim::Command& command, std::uint32_t seed_step = 0) {
    auto next = std::make_shared<save::SaveFile>(*s.save);
    next->header.stardate_x10 += 1;
    next->header.rng_seed += seed_step;
    s.save = std::move(next);
    s.journal.push_back("line");
    s.undo.ordered(command, seed_step != 0);
}

// Orders used by the cases.
const sim::Command kTax{.player = 0, .order = sim::SetTaxRate{.percent = 10}};

}  // namespace

TEST_CASE("undo: the queue of a colony is not called a build list, which is something else (#1519)", "[app][undo]") {
    CHECK(app::undo_what_text(app::UndoWhat::build_list, false) == "build queue");
    CHECK(app::undo_what_text(app::UndoWhat::build_list, true) == "Bauliste");
}

TEST_CASE("undo: an answer in a campaign is not called a talk with another empire (#2368)", "[app][undo]") {
    CHECK(app::undo_end_text(app::UndoEnd::said, false) == "This cannot be taken back: you have given an answer.");
    CHECK(app::undo_end_text(app::UndoEnd::said, true) == "Das geht nicht mehr: Du hast eine Antwort gegeben.");
}

TEST_CASE("undo: every order is sorted in, those that tell or answer something end the chain", "[app][undo]") {
    using app::UndoEnd;
    const auto end_of = [](auto order) { return app::undo_end_of({.player = 0, .order = std::move(order)}); };
    CHECK(end_of(sim::SetBuildQueue{}) == UndoEnd::nothing);
    CHECK(end_of(sim::BuyProduction{}) == UndoEnd::nothing);
    CHECK(end_of(sim::MoveColonists{}) == UndoEnd::nothing);
    CHECK(end_of(sim::SendColonists{}) == UndoEnd::nothing);
    CHECK(end_of(sim::ChooseResearch{}) == UndoEnd::nothing);
    CHECK(end_of(sim::MoveShips{}) == UndoEnd::nothing);
    CHECK(end_of(sim::RelocateShips{}) == UndoEnd::nothing);
    CHECK(end_of(sim::EngageStar{}) == UndoEnd::nothing);
    CHECK(end_of(sim::UnloadTransports{}) == UndoEnd::nothing);
    CHECK(end_of(sim::PortalAttack{}) == UndoEnd::nothing);
    CHECK(end_of(sim::SetTaxRate{}) == UndoEnd::nothing);
    CHECK(end_of(sim::ScrapFreighters{}) == UndoEnd::nothing);
    CHECK(end_of(sim::SellBuilding{}) == UndoEnd::nothing);
    CHECK(end_of(sim::StoreDesign{}) == UndoEnd::nothing);
    CHECK(end_of(sim::LeaderOrders{}) == UndoEnd::nothing);
    CHECK(end_of(sim::SetSpyMode{}) == UndoEnd::nothing);
    CHECK(end_of(sim::SendSpies{}) == UndoEnd::nothing);
    CHECK(end_of(sim::ToggleIgnore{}) == UndoEnd::nothing);
    CHECK(end_of(sim::ScrapShips{}) == UndoEnd::nothing);
    CHECK(end_of(sim::TreatConquered{}) == UndoEnd::nothing);
    CHECK(end_of(sim::RenameShip{}) == UndoEnd::nothing);
    CHECK(end_of(sim::ColoniseShip{}) == UndoEnd::settled);
    CHECK(end_of(sim::SettleStar{}) == UndoEnd::settled);
    CHECK(end_of(sim::FoundByShip{}) == UndoEnd::settled);
    CHECK(end_of(sim::NameStar{}) == UndoEnd::settled);
    CHECK(end_of(sim::ProposeTreaty{}) == UndoEnd::answered);
    CHECK(end_of(sim::BreakTreaty{}) == UndoEnd::answered);
    CHECK(end_of(sim::DeclareWar{}) == UndoEnd::answered);
    CHECK(end_of(sim::Surrender{}) == UndoEnd::answered);
    CHECK(end_of(sim::Demand{}) == UndoEnd::answered);
    CHECK(end_of(sim::OfferGift{}) == UndoEnd::answered);
    CHECK(end_of(sim::ExchangeTech{}) == UndoEnd::answered);
    CHECK(end_of(sim::AnswerEmpire{}) == UndoEnd::answered);
    CHECK(end_of(sim::TalkScene{}) == UndoEnd::answered);
    CHECK(end_of(sim::ReadReport{.kind = sim::ReadReport::Kind::message}) == UndoEnd::report);
    for (const auto kind :
         {sim::ReadReport::Kind::breakthrough, sim::ReadReport::Kind::arrival, sim::ReadReport::Kind::leader,
          sim::ReadReport::Kind::spies, sim::ReadReport::Kind::all, sim::ReadReport::Kind::no_room}) {
        CHECK(end_of(sim::ReadReport{.kind = kind}) == UndoEnd::nothing);
    }
    CHECK(end_of(sim::AnswerLeaderOffer{}) == UndoEnd::choice);
    CHECK(end_of(sim::ChoosePicksAgain{}) == UndoEnd::choice);
    CHECK(end_of(sim::OpenBuildScreen{}) == UndoEnd::choice);
    CHECK(end_of(sim::SeeColoniesList{}) == UndoEnd::choice);
    CHECK(end_of(sim::LeaveGame{}) == UndoEnd::choice);
    CHECK(end_of(sim::AnswerMod{}) == UndoEnd::choice);
    CHECK(app::undo_end_of({.player = 0, .order = sim::SetTaxRate{}, .consent = true}) == UndoEnd::answered);
    static_assert(std::variant_size_v<decltype(sim::Command::order)> == 41, "add the new order above");
}

TEST_CASE("undo: a step puts back the save, the journal, what waits and the last destination", "[app][undo]") {
    app::Session s;
    synthetic(s);
    s.journal = {"old"};
    s.last_destination = std::uint16_t{3};
    s.undo.observe(s);
    const auto first = s.save;
    const auto first_bytes = bytes_of(s);

    change(s, kTax);
    s.undo.observe(s);
    s.build_waits.push_back({.empire = 0, .colony = 2, .items = {5}});  // a list whose items all wait
    s.undo.observe(s);
    change(s, {.player = 0, .order = sim::MoveShips{}});
    s.last_destination = std::uint16_t{9};
    s.undo.observe(s);
    REQUIRE(s.undo.size() == 3);

    CHECK(s.undo.take_back(s) == app::UndoWhat::fleet);
    CHECK(s.last_destination == 3);
    CHECK(s.build_waits.size() == 1);
    CHECK(s.undo.take_back(s) == app::UndoWhat::waiting);
    CHECK(s.build_waits.empty());
    CHECK(s.undo.take_back(s) == app::UndoWhat::tax);
    CHECK(s.save == first);
    CHECK(bytes_of(s) == first_bytes);
    CHECK(s.journal == std::vector<std::string>{"old"});
    CHECK_FALSE(s.undo.take_back(s).has_value());
    CHECK(s.undo.end() == app::UndoEnd::nothing);
    s.undo.observe(s);  // what was taken back is no order of its own
    CHECK(s.undo.size() == 0);
}

TEST_CASE("undo: what cannot be taken back ends the chain", "[app][undo]") {
    app::Session s;
    synthetic(s);
    s.undo.observe(s);
    const auto two_orders = [&] {
        change(s, kTax);
        s.undo.observe(s);
        change(s, kTax);
        s.undo.observe(s);
        REQUIRE(s.undo.size() == 2);
    };

    two_orders();
    change(s, {.player = 0, .order = sim::FoundByShip{}});
    s.undo.observe(s);
    CHECK_FALSE(s.undo.take_back(s).has_value());
    CHECK(s.undo.end() == app::UndoEnd::settled);
    change(s, kTax);  // what is ordered afterwards can be taken back again, and no further
    s.undo.observe(s);
    CHECK(s.undo.take_back(s) == app::UndoWhat::tax);
    CHECK_FALSE(s.undo.take_back(s).has_value());
    CHECK(s.undo.end() == app::UndoEnd::settled);

    two_orders();
    change(s, {.player = 0, .order = sim::ScrapShips{}}, 7);  // something was drawn
    s.undo.observe(s);
    CHECK(s.undo.size() == 0);
    CHECK(s.undo.end() == app::UndoEnd::chance);

    two_orders();
    s.undo.end_chain(app::UndoEnd::turn);
    change(s, {.player = 0, .order = sim::SetBuildQueue{}});  // the program's order at the start of the turn
    s.undo.observe(s);
    CHECK(s.undo.size() == 0);
    const sim::Command heard{.player = 0, .order = sim::ReadReport{.kind = sim::ReadReport::Kind::message}};
    change(s, heard);  // reading the reports does not hide the turn's end
    s.undo.observe(s);
    CHECK(s.undo.end() == app::UndoEnd::turn);
    change(s, {.player = 0, .order = sim::ReadReport{.kind = sim::ReadReport::Kind::arrival}}, 7);  // nor does a draw
    s.undo.observe(s);
    CHECK(s.undo.end() == app::UndoEnd::turn);
    change(s, kTax);  // an order in the windows is lost with the message, and that is what the player reads (#1229)
    s.undo.observe(s);
    REQUIRE(s.undo.size() == 1);
    change(s, heard);
    s.undo.observe(s);
    CHECK(s.undo.size() == 0);
    CHECK(s.undo.end() == app::UndoEnd::report);

    two_orders();
    auto other = std::make_shared<save::SaveFile>(*s.save);  // a change that no order made
    other->header.stardate_x10 += 1;
    s.save = other;
    s.undo.observe(s);
    CHECK(s.undo.size() == 0);
    CHECK(s.undo.end() == app::UndoEnd::changed);

    two_orders();
    s.viewer = 1;  // another human at the same computer
    CHECK_FALSE(s.undo.take_back(s).has_value());
    CHECK(s.undo.end() == app::UndoEnd::nothing);

    two_orders();
    s.forget_game();
    CHECK(s.undo.size() == 0);
}

TEST_CASE("undo: the program's own changes join the step before, and Classic keeps no steps", "[app][undo]") {
    app::Session s;
    synthetic(s);
    s.undo.observe(s);
    const auto first = bytes_of(s);
    change(s, kTax);
    s.undo.observe(s);
    change(s, {.player = 0, .order = sim::SetBuildQueue{}});  // trade goods for an empty list on leaving a colony
    s.undo.absorb(s);
    s.undo.observe(s);
    REQUIRE(s.undo.size() == 1);
    CHECK(s.undo.take_back(s) == app::UndoWhat::tax);
    CHECK(bytes_of(s) == first);

    s.comforts = ComfortFeatures::none();
    s.undo.observe(s);
    change(s, kTax);
    s.undo.observe(s);
    CHECK(s.undo.size() == 0);
}

TEST_CASE("undo: an order that changes nothing is no step, whatever it is (#1919)", "[app][undo]") {
    app::Session s;
    synthetic(s);
    s.undo.observe(s);
    const auto first = bytes_of(s);
    // An order that leaves the game as it was: a new save with the same in it, and its journal line.
    const auto look = [&s](const sim::Command& command) {
        s.save = std::make_shared<const save::SaveFile>(*s.save);
        s.journal.push_back("same");
        s.undo.ordered(command, false);
        s.undo.observe(s);
    };
    look(kTax);
    CHECK(s.undo.size() == 0);
    CHECK_FALSE(s.undo.take_back(s).has_value());
    CHECK(s.undo.end() == app::UndoEnd::nothing);

    change(s, kTax);
    s.undo.observe(s);
    for (const sim::Command& command : {kTax, sim::Command{.player = 0, .order = sim::SetBuildQueue{}},
                                        sim::Command{.player = 0, .order = sim::ChooseResearch{}},
                                        sim::Command{.player = 0, .order = sim::MoveColonists{}},
                                        sim::Command{.player = 0, .order = sim::LeaderOrders{}},
                                        sim::Command{.player = 0, .order = sim::RelocateShips{}}}) {
        look(command);
    }
    REQUIRE(s.undo.size() == 1);
    CHECK(s.undo.take_back(s) == app::UndoWhat::tax);
    CHECK(bytes_of(s) == first);
    CHECK(s.journal == std::vector<std::string>{"same"});  // the order given before the step stays given
}

TEST_CASE("undo: a purchase that ordered its refit first is called a purchase (#1919)", "[app][undo]") {
    app::Session s;
    synthetic(s);
    s.undo.observe(s);
    const auto first = bytes_of(s);
    change(s, {.player = 0, .order = sim::SetBuildQueue{}});  // YES gives both orders at once
    change(s, {.player = 0, .order = sim::BuyProduction{}});
    s.undo.observe(s);
    REQUIRE(s.undo.size() == 1);
    CHECK(s.undo.take_back(s) == app::UndoWhat::purchase);
    CHECK(bytes_of(s) == first);
}

TEST_CASE("undo: beyond the orders that are kept the message says so (#1919)", "[app][undo]") {
    app::Session s;
    synthetic(s);
    s.undo.end_chain(app::UndoEnd::turn);
    s.undo.observe(s);
    for (std::size_t k = 0; k <= app::kUndoSteps; ++k) {
        change(s, kTax);
        s.undo.observe(s);
    }
    REQUIRE(s.undo.size() == app::kUndoSteps);
    while (s.undo.size() > 0) {
        REQUIRE(s.undo.take_back(s).has_value());
    }
    CHECK_FALSE(s.undo.take_back(s).has_value());
    REQUIRE(s.undo.end() == app::UndoEnd::limit);
    const std::string number = std::to_string(app::kUndoSteps);
    for (const bool german : {false, true}) {
        CHECK(app::undo_end_text(s.undo.end(), german).find(number) != std::string_view::npos);
    }
    s.undo.end_chain(app::UndoEnd::turn);
    CHECK(s.undo.end() == app::UndoEnd::turn);
}

// What a step holds, in the largest game there can be: its save (the records, without the few bytes behind them).
TEST_CASE("undo: the kept steps of the largest game stay below 300 MB (#1919)", "[app][undo]") {
    constexpr std::size_t kStarsMost = save::kMaxGameStarSlots;
    constexpr std::size_t step = sim::kMostColonySlots * sizeof(save::Colony) +
                                 sim::kMostShipSlots * sizeof(save::Ship) +
                                 save::kWidePlayerSlots * sizeof(save::Player) + kStarsMost * sizeof(save::Star) +
                                 kStarsMost * 5 * sizeof(save::Planet) + std::size_t{100'000};
    constexpr std::size_t kOriginal =
        save::kColonySlots * sizeof(save::Colony) + save::kShipSlots * sizeof(save::Ship) +
        save::kPlayerSlots * sizeof(save::Player) + save::kStarSlots * sizeof(save::Star) +
        save::kPlanetSlots * sizeof(save::Planet) + std::size_t{70'000};
    WARN("one step: " << kOriginal << " bytes in the original's sizes, " << step << " in the largest game");
    CHECK(step * app::kUndoSteps <= std::size_t{300} * 1024 * 1024);
}

TEST_CASE("undo: what the program did after an order is done again when the order goes back", "[app][undo]") {
    app::Session s;
    synthetic(s);
    s.undo.observe(s);
    const auto first = bytes_of(s);
    const auto program = [](app::Session& on) { change(on, {.player = 0, .order = sim::SetBuildQueue{}}); };
    for (int k = 0; k < 2; ++k) {
        change(s, kTax);
        s.undo.observe(s);
    }
    program(s);  // trade goods for an empty list
    s.undo.absorb(s, program);
    s.undo.observe(s);
    REQUIRE(s.undo.size() == 2);

    // Both orders go back, the program's change stays, with its journal line, and is no step of its own.
    app::Session only;
    synthetic(only);
    program(only);
    CHECK(s.undo.take_back(s) == app::UndoWhat::tax);
    CHECK(s.journal.size() == 2);
    s.undo.observe(s);
    REQUIRE(s.undo.size() == 1);
    CHECK(s.undo.take_back(s) == app::UndoWhat::tax);
    CHECK(s.journal.size() == 1);
    CHECK(bytes_of(s) == bytes_of(only));
    CHECK(bytes_of(s) != first);
    s.undo.observe(s);
    CHECK_FALSE(s.undo.take_back(s).has_value());
}

TEST_CASE("undo: a research choice taken back is known until the turn ends (#1229)", "[app][undo]") {
    app::Session s;
    synthetic(s);
    s.undo.observe(s);
    CHECK_FALSE(s.undo.research_back());
    change(s, kTax);
    s.undo.observe(s);
    (void)s.undo.take_back(s);
    CHECK_FALSE(s.undo.research_back());
    change(s, {.player = 0, .order = sim::ChooseResearch{}});
    s.undo.observe(s);
    CHECK(s.undo.take_back(s) == app::UndoWhat::research);
    CHECK(s.undo.research_back());
    CHECK_FALSE(s.undo.conquered_back());
    change(s, {.player = 0, .order = sim::TreatConquered{}});  // the same for conquered people (#2255)
    s.undo.observe(s);
    CHECK(s.undo.take_back(s) == app::UndoWhat::conquered);
    CHECK(s.undo.conquered_back());
    s.undo.end_chain(app::UndoEnd::settled);
    CHECK(s.undo.research_back());
    CHECK(s.undo.conquered_back());
    s.undo.end_chain(app::UndoEnd::turn);
    CHECK_FALSE(s.undo.research_back());
    CHECK_FALSE(s.undo.conquered_back());
}

// Without fix.economy.job_memory the next calculation begins with the values of the colony calculated last: after an
// order was taken back they are those from before it, not those of a load.
TEST_CASE("undo: the remembered job values come back too (#1164)", "[app][undo]") {
    const auto values = [](int colony) {
        sim::JobMemory memory;
        memory.on = true;
        memory.sets[0].colony = colony;
        return memory;
    };
    app::Session s;
    synthetic(s);
    s.undo.observe(s);
    change(s, kTax);
    s.remembered_jobs = {.of = s.save, .memory = values(1)};
    s.undo.observe(s);
    s.remembered_jobs.memory = values(2);  // a screen calculated a colony, after its mark
    s.undo.observe(s);
    change(s, kTax);
    s.remembered_jobs = {.of = s.save, .memory = values(3)};
    s.undo.observe(s);
    REQUIRE(s.undo.size() == 2);
    REQUIRE(s.undo.take_back(s).has_value());
    CHECK(s.remembered_jobs.of == s.save);
    CHECK(s.remembered_jobs.memory == values(2));
    REQUIRE(s.undo.take_back(s).has_value());
    CHECK(s.remembered_jobs.of == nullptr);  // there were none: those of a load
}

TEST_CASE("undo: sent spies come back with it, and the journal's line sends them again (#935)", "[app][undo][replay]") {
    save::Bytes b = test::loadable_galaxy_save_bytes();
    const auto player = [](std::size_t p) { return save::kPlayerOffset + p * save::kPlayerSize; };
    b[save::kDifficultyOffset] = 1;
    b[0x25B] = b[0x25C] = 0;  // no colonies
    b[save::kPlayerCountOffset] = 2;
    b[save::kPlayerCountOffset + 1] = 0;
    std::fill_n(b.begin() + save::kPlayerOffset, save::kPlayerSlots * save::kPlayerSize, std::uint8_t{0});
    for (const std::size_t p : {std::size_t{0}, std::size_t{1}}) {
        b[player(p) + save::kPlayerContactOffset + (1 - p)] = 1;
    }
    b[player(0) + save::kPlayerSpiesOffset] = 12;
    b[player(0) + save::kPlayerSpiesOffset + 1] = 3 | 1 << 6;  // three on sabotage
    auto parsed = save::parse_save(b, "s.gam");
    REQUIRE(parsed.has_value());
    app::Session s;
    s.rules = load_rules();
    s.save = std::make_shared<const save::SaveFile>(std::move(*parsed));
    s.comforts = ComfortFeatures{};
    s.undo.observe(s);
    const auto start = s.save;
    const auto before = bytes_of(s);
    const auto spies = [&s] {
        const auto& raw = s.save->players[0].raw;
        return std::pair{int{raw[save::kPlayerSpiesOffset]}, int{raw[save::kPlayerSpiesOffset + 1]}};
    };

    const auto result = app::issue_command(s, {.player = 0, .order = sim::SendSpies{.from = 0, .to = 1, .count = 10}});
    INFO(result.message);
    REQUIRE(result.ok());
    s.undo.observe(s);
    CHECK(spies() == std::pair{2, 13 | 1 << 6});
    const auto after = bytes_of(s);
    REQUIRE(s.journal.size() == 1);
    const std::string line = s.journal.front();
    CHECK(line.ends_with(" spies 0 0 1 10"));
    CHECK(s.undo.take_back(s) == app::UndoWhat::spies_sent);
    CHECK(bytes_of(s) == before);
    CHECK(s.journal.empty());

    // The line on the same game, as a replay reads it.
    const auto again = sim::parse_command(std::string_view{line}.substr(line.find(' ') + 1));
    REQUIRE(again.has_value());
    CHECK(s.save == start);
    REQUIRE(app::issue_command(s, *again).ok());
    CHECK(bytes_of(s) == after);
    CHECK_FALSE(app::issue_command(s, *again).ok());  // ten are not at home any more
    CHECK(bytes_of(s) == after);
}

TEST_CASE("undo: real orders on real games come back byte for byte (needs MOO2_SAVE_DIR)", "[app][undo][data]") {
    const std::string dir = content::environment_variable("MOO2_SAVE_DIR");
    if (dir.empty()) {
        SKIP("MOO2_SAVE_DIR is not set");
    }
    const auto rules = load_rules();
    std::set<std::string> done;  // the kinds of order that were applied and taken back
    std::set<std::string> ended;
    int repeated = 0;  // orders that changed nothing
    int number = 0;
    for (const fs::directory_entry& entry : fs::directory_iterator(content::from_utf8(dir))) {
        if (number++ % 8 != 0) {
            continue;  // every eighth save: each try reads the whole game
        }
        auto read = save::read_save_file(entry.path());
        if (!read || read->player_count == 0) {
            continue;
        }
        app::Session s;
        s.rules = rules;
        s.save = std::make_shared<const save::SaveFile>(std::move(*read));
        s.save_name = content::to_utf8(entry.path());
        s.comforts = ComfortFeatures{};
        const std::uint8_t me = 0;
        s.viewer = me;
        INFO(s.save_name);
        const auto try_order = [&](sim::Command command) {
            command.player = static_cast<sim::PlayerId>(me);
            s.undo.reset();
            s.undo.observe(s);
            const auto before = s.save;
            const std::size_t journal = s.journal.size();
            if (!app::issue_command(s, command).ok()) {
                return false;  // refused: the game is untouched
            }
            app::Session untouched;
            untouched.save = before;  // immutable, so its bytes can be taken after the order
            const auto bytes = bytes_of(untouched);
            s.undo.observe(s);
            const std::string text = sim::to_text(command);
            const std::string kind = text.substr(0, text.find(' '));
            if (s.undo.size() == 0) {
                ended.insert(kind);
                s.save = before;
                s.journal.resize(journal);
                return true;
            }
            done.insert(kind);
            REQUIRE(s.undo.take_back(s).has_value());
            CHECK(s.journal.size() == journal);
            CHECK(bytes_of(s) == bytes);
            CHECK(s.save->header.rng_seed == before->header.rng_seed);
            return true;
        };
        {  // a visit of the leaders screen after an order stays when the order goes back
            const auto start = s.save;
            const sim::Command visit{.player = me, .order = sim::LeaderOrders{}};
            REQUIRE(app::issue_command(s, visit).ok());
            const auto visited = bytes_of(s);
            s.save = start;
            s.journal.clear();
            s.undo.reset();
            s.undo.observe(s);
            if (app::issue_command(s, {.player = me, .order = sim::SetTaxRate{.percent = 20}}).ok()) {
                s.undo.observe(s);
                REQUIRE(app::issue_command(s, visit).ok());
                s.undo.absorb(s, [visit](app::Session& on) { (void)app::issue_command(on, visit); });
                REQUIRE(s.undo.take_back(s).has_value());
                CHECK(bytes_of(s) == visited);
            }
            s.save = start;
            s.journal.clear();
        }
        {  // orders that change nothing, the first ones after a load among them (#1919)
            const auto start = s.save;
            s.undo.reset();
            s.undo.observe(s);
            const auto same = [&](auto order) {
                INFO(sim::to_text({.player = me, .order = order}));
                if (app::issue_command(s, {.player = me, .order = order}).ok()) {
                    ++repeated;
                    s.undo.observe(s);
                    CHECK(s.undo.size() == 0);
                }
            };
            const auto& player = s.save->players[me];
            same(sim::SetTaxRate{.percent = player.raw[0x31]});
            same(sim::SetTaxRate{.percent = player.raw[0x31]});
            for (std::uint16_t c = 0, looked = 0; c < s.save->colonies.size() && looked < 5; ++c) {
                const save::Colony& colony = s.save->colonies[c];
                if (!colony.used() || colony.owner != me) {
                    continue;
                }
                ++looked;
                sim::SetBuildQueue queue{.colony = c, .items = {}, .autobuild = colony.raw[0x129] != 0};
                std::ranges::copy(std::span{colony.queue}.first(queue.items.size()), queue.items.begin());
                same(queue);
            }
            s.save = start;
            s.journal.clear();
            s.undo.reset();
        }
        const save::SaveFile& game = *s.save;
        for (std::uint8_t percent = 0; percent <= 50; percent += 10) {
            try_order({.order = sim::SetTaxRate{.percent = percent}});
        }
        try_order({.order = sim::ScrapFreighters{.count = 1}});
        for (std::uint8_t field = 0; field < 83 && done.count("research") == 0; ++field) {
            bool found = false;
            for (std::uint16_t a = 1; a < 213 && !found; ++a) {
                if (app::undo_end_of({.order = sim::ChooseResearch{}}) != app::UndoEnd::nothing) {
                    break;
                }
                found = try_order({.order = sim::ChooseResearch{.field = field, .app = a}});
            }
            if (found) {
                break;
            }
        }
        std::vector<std::uint16_t> colonies;
        for (std::uint16_t c = 0; c < game.colonies.size(); ++c) {
            if (game.colonies[c].used() && game.colonies[c].owner == me) {
                colonies.push_back(c);
            }
        }
        for (const std::uint16_t c : colonies) {
            std::array<std::int16_t, sim::kQueueSlots> queue{};
            queue.fill(sim::kQueueEmpty);
            queue[0] = sim::kQueueTradeGoods;
            try_order({.order = sim::SetBuildQueue{.colony = c, .items = queue, .autobuild = false}});
            try_order({.order = sim::BuyProduction{.colony = c}});
            for (std::uint8_t job = 0; job < 3; ++job) {
                try_order({.order = sim::MoveColonists{.colony = c, .pop = 0, .job = job}});
            }
            for (const std::uint16_t to : colonies) {
                if (to != c && try_order({.order = sim::SendColonists{.from = c, .pop = 0, .to = to}})) {
                    break;
                }
            }
            for (std::uint8_t b = 1; b <= 48; ++b) {
                if (try_order({.order = sim::SellBuilding{.colony = c, .building = b}})) {
                    break;
                }
            }
        }
        int ships = 0;
        for (std::uint16_t ship = 0; ship < game.ships.size() && ships < 6; ++ship) {
            if (!game.ships[ship].used() || game.ships[ship].owner != me) {
                continue;
            }
            ++ships;
            for (std::uint16_t star = 0; star < game.stars.size(); ++star) {
                if (try_order({.order = sim::MoveShips{.ships = {ship}, .star = static_cast<std::uint8_t>(star)}})) {
                    break;
                }
            }
            try_order({.order = sim::RenameShip{.ship = ship, .name = "Undo"}});
            try_order({.order = sim::ScrapShips{.ships = {ship}}});
        }
        for (std::uint16_t star = 0; static_cast<std::size_t>(star) + 1 < game.stars.size(); ++star) {
            if (try_order({.order = sim::RelocateShips{.from = static_cast<std::int16_t>(star),
                                                       .to = static_cast<std::int16_t>(star + 1)}})) {
                break;
            }
        }
        for (std::uint8_t other = 1; other < 8; ++other) {
            try_order({.order = sim::ToggleIgnore{.other = other}});
            try_order({.order = sim::SetSpyMode{.other = other, .mode = 1}});
            try_order({.order = sim::SendSpies{.from = 0, .to = other, .count = 1}});
            try_order({.order = sim::DeclareWar{.other = other}});
        }
    }
    std::string kinds;
    for (const std::string& k : done) {
        kinds += k + ' ';
    }
    std::string ends;
    for (const std::string& k : ended) {
        ends += k + ' ';
    }
    WARN(std::format("taken back: {}| ended the chain: {}", kinds, ends));
    CHECK(done.size() >= 10);
    CHECK(repeated > 0);
}
