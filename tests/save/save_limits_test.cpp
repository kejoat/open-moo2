// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Games at the edge of what a save may hold (#637): the longest orders, long games and games of many people. A game
// that can be played can also be saved. Synthetic saves only.
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <format>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "../test_tmp.hpp"
#include "openmoo2/core/comfort_features.hpp"
#include "openmoo2/core/message_log.hpp"
#include "openmoo2/save/remake_save.hpp"
#include "openmoo2/save/save_with_sidecar.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/economy.hpp"
#include "synthetic_save.hpp"

using namespace openmoo2;
using namespace openmoo2::save;
namespace fs = std::filesystem;

namespace {

// A synthetic save the original's layout check accepts.
SaveFile a_game() {
    auto parsed = parse_save(test::synthetic_galaxy_save_bytes(5), "s.gam");
    REQUIRE(parsed.has_value());
    parsed->header.header_u32_0 = kFormatVersion;
    parsed->header.colony_slot_high_water = 10;
    parsed->header.description = "Synthetic, test";
    return std::move(*parsed);
}

// Settings a game is saved with.
Sidecar settings(SidecarMode mode) {
    Sidecar sc;
    sc.remake_version = "0.1.0";
    sc.mode = mode;
    sc.rules_hash = std::string(64, 'c');
    return sc;
}

// The journal line of an order, as the program writes it.
std::string journal_line(const sim::Command& command) {
    return std::format("{} {}", 35000, sim::to_text(command));
}

// The longest orders a player can give in one go.
std::vector<std::string> long_orders() {
    std::vector<std::uint16_t> ships;
    for (std::uint16_t s = 0; s < kShipSlots; ++s) {
        ships.push_back(s);
    }
    sim::DesignSpec design{.name = "Gr\xF6\xDFter - +.!? (1)", .hull = 5, .picture = 47, .shield = 5, .computer = 5};
    for (auto& w : design.weapons) {
        w = {.weapon = 45, .count = 99, .arc = 15, .mods = 0xFFFF, .ammo = 20};
    }
    design.specials.fill(38);
    sim::SetBuildQueue queue{.colony = 249};
    for (int k = 0; k < 7; ++k) {
        queue.items.at(static_cast<std::size_t>(k)) = -50;
        queue.refits.push_back({.ship = 499, .design = design});
    }
    // The same places with designs that were changed after the choice (#1258): new ships, and refits.
    sim::DesignRecordBytes bytes{};
    bytes.fill(0xFF);
    sim::SetBuildQueue kept_ships{.colony = 249, .items = queue.items};
    sim::SetBuildQueue kept_refits = kept_ships;
    for (std::uint8_t k = 0; k < 7; ++k) {
        kept_ships.kept.push_back({.item = k, .design = bytes});
        kept_refits.refits.push_back({.ship = 499, .design = std::nullopt, .kept = bytes});
    }
    return {journal_line({.player = 0, .order = sim::MoveShips{.ships = ships, .star = 71}}),
            journal_line({.player = 0, .order = sim::ScrapShips{.ships = ships}}),
            journal_line({.player = 0, .order = sim::StoreDesign{.slot = 4, .design = design}}),
            journal_line({.player = 0, .order = queue}),
            journal_line({.player = 0, .order = kept_ships}),
            journal_line({.player = 0, .order = kept_refits})};
}

}  // namespace

TEST_CASE("save limits: a game with the longest orders can be saved in both modes", "[save][remake-save][limits]") {
    const fs::path dir = test::unique_root("save-limits");
    fs::create_directories(dir);
    const SaveFile game = a_game();
    for (const std::string& line : long_orders()) {
        INFO(line.size() << " characters: " << line.substr(0, 60));
        Sidecar remake = settings(SidecarMode::modern);
        remake.journal = {line};
        CHECK(write_remake_game(dir / "a.omsave", game, remake, kOriginNewGame, "").empty());
        Sidecar classic = settings(SidecarMode::classic);
        classic.journal = {line};
        CHECK(write_save_with_sidecar(dir / "A.GAM", game, classic).empty());
        for (const char* name : {"a.omsave", "A.GAM"}) {
            const auto back = load_save_with_sidecar(dir / name);
            REQUIRE(back.has_value());
            REQUIRE(back->sidecar.has_value());
            CHECK(back->sidecar->journal == std::vector<std::string>{line});
        }
    }
}

// Refits that are taken out of the list again stay in the order, with a design each (#1332).
TEST_CASE("save limits: an order longer than a line goes on in the next ones", "[save][remake-save][limits]") {
    sim::DesignRecordBytes bytes{};
    bytes.fill(0xFF);
    sim::SetBuildQueue queue{.colony = 249};
    for (std::uint16_t ship = 0; ship < 60; ++ship) {
        queue.refits.push_back({.ship = ship, .design = std::nullopt, .kept = bytes});
    }
    const std::string text = sim::to_text({.player = 0, .order = queue});
    REQUIRE(text.size() > 2 * kSidecarCommandMax);
    const std::vector<std::string> lines = journal_lines(35010, text);
    REQUIRE(lines.size() >= 3);
    // Joined again they are the order; every line begins with its date and none is too long.
    std::string joined;
    for (std::size_t k = 0; k < lines.size(); ++k) {
        CHECK(lines[k].size() <= kSidecarCommandMax);
        const std::string head = k == 0 ? "35010 " : "35010 + ";
        REQUIRE(lines[k].starts_with(head));
        joined += (k == 0 ? "" : " ") + lines[k].substr(head.size());
    }
    CHECK(joined == text);
    // Orders of a usual length stay one line, up to the last letter that fits.
    CHECK(journal_lines(35010, "tax 0 20") == std::vector<std::string>{"35010 tax 0 20"});
    const std::string full(kSidecarCommandMax - 6, 'x');
    CHECK(journal_lines(35010, full) == std::vector<std::string>{"35010 " + full});
    CHECK(journal_lines(35010, full + "y") == std::vector<std::string>{"35010 " + full, "35010 + y"});

    const fs::path dir = test::unique_root("save-limits-order");
    fs::create_directories(dir);
    const SaveFile game = a_game();
    Sidecar remake = settings(SidecarMode::modern);
    remake.journal = lines;
    CHECK(write_remake_game(dir / "a.omsave", game, remake, kOriginNewGame, "").empty());
    Sidecar classic = settings(SidecarMode::classic);
    classic.journal = lines;
    CHECK(write_save_with_sidecar(dir / "A.GAM", game, classic).empty());
    for (const char* name : {"a.omsave", "A.GAM"}) {
        const auto back = load_save_with_sidecar(dir / name);
        REQUIRE(back.has_value());
        REQUIRE(back->sidecar.has_value());
        CHECK(back->sidecar->journal == lines);
    }
}

// Every kind of order that lists ships, designs or officers, as long as it gets in the largest game (#1382): in the
// journal of both kinds of saves, also when the turn waits in the middle, and read back as the same order.
TEST_CASE("save limits: orders for all ships of the largest game fit both kinds of saves (#1382)",
          "[save][remake-save][limits]") {
    std::vector<std::uint16_t> ships;
    for (int s = 0; s < sim::kMostShipSlots; ++s) {
        ships.push_back(static_cast<std::uint16_t>(s));
    }
    sim::DesignRecordBytes bytes{};
    bytes.fill(0xFF);
    sim::SetBuildQueue queue{.colony = sim::kMostColonySlots - 1};
    for (const std::uint16_t ship : ships) {
        queue.refits.push_back({.ship = ship, .design = std::nullopt, .kept = bytes});
    }
    for (std::uint8_t k = 0; k < 7; ++k) {
        queue.items.at(k) = -50;
        queue.kept.push_back({.item = k, .design = bytes});
    }
    sim::LeaderOrders officers;
    for (std::uint8_t k = 0; k < sim::kLeaderSlotCount; ++k) {
        officers.steps.push_back({.action = sim::LeaderAction::assign,
                                  .leader = k,
                                  .target = static_cast<std::uint16_t>(sim::kMostShipSlots - 1)});
    }
    const std::vector<sim::Command> orders{
        {.player = 12, .order = sim::MoveShips{.ships = ships, .star = 253, .colonise_planet = 1269}},
        {.player = 12, .order = sim::ScrapShips{.ships = ships}},
        {.player = 12, .order = sim::UnloadTransports{.colony = sim::kMostColonySlots - 1, .ships = ships}},
        {.player = 12, .order = sim::PortalAttack{.ships = ships}},
        {.player = 12, .order = officers},
        {.player = 12, .order = queue}};
    const fs::path dir = test::unique_root("save-limits-ships");
    fs::create_directories(dir);
    const SaveFile game = a_game();
    for (const sim::Command& order : orders) {
        const std::string text = sim::to_text(order);
        INFO(text.size() << " characters: " << text.substr(0, 40));
        // Only the list of refits has no end; a recording holds what it left (replay_test.cpp).
        const bool refits = std::holds_alternative<sim::SetBuildQueue>(order.order);
        CHECK((text.size() > sim::kMostOrderText) == refits);
        const std::vector<std::string> lines = journal_lines(35010, text);
        std::string joined;
        for (const std::string& line : lines) {
            CHECK(line.size() <= kSidecarCommandMax);
            const std::string_view head = joined.empty() ? "35010 " : "35010 + ";
            REQUIRE(line.starts_with(head));
            joined += (joined.empty() ? "" : " ") + line.substr(head.size());
        }
        CHECK(joined == text);
        if (!refits) {
            const auto read = sim::parse_command(joined);
            INFO((read ? std::string{} : read.error()));
            REQUIRE(read.has_value());
            CHECK(*read == order);
        }
        Sidecar remake = settings(SidecarMode::modern);
        remake.journal = lines;
        Sidecar waiting = remake;
        waiting.turn = {"options 0", "told"};
        Sidecar classic = settings(SidecarMode::classic);
        classic.journal = lines;
        CHECK(write_remake_game(dir / "a.omsave", game, remake, kOriginNewGame, "").empty());
        CHECK(write_remake_game(dir / "b.omsave", game, waiting, kOriginNewGame, "").empty());
        CHECK(write_save_with_sidecar(dir / "A.GAM", game, classic).empty());
        for (const char* name : {"a.omsave", "b.omsave", "A.GAM"}) {
            const auto back = load_save_with_sidecar(dir / name);
            REQUIRE(back.has_value());
            REQUIRE(back->sidecar.has_value());
            CHECK(back->sidecar->journal == lines);
        }
    }
}

TEST_CASE("save limits: a very long game can be saved, its journal loses the oldest orders",
          "[save][remake-save][limits]") {
    const fs::path dir = test::unique_root("save-limits-long");
    fs::create_directories(dir);
    Sidecar sc = settings(SidecarMode::modern);
    for (int k = 0; k < 60000; ++k) {
        sc.journal.push_back(std::format("{} move 0 12 -1 {}", 35000 + k, k % 500));
    }
    CHECK(write_remake_game(dir / "a.omsave", a_game(), sc, kOriginNewGame, "").empty());
    const auto back = load_save_with_sidecar(dir / "a.omsave");
    REQUIRE(back.has_value());
    const std::vector<std::string>& kept = back->sidecar->journal;
    REQUIRE(kept.size() > 1000);
    CHECK(kept.back() == sc.journal.back());
    CHECK(kept.front() == sc.journal[sc.journal.size() - kept.size()]);
}

TEST_CASE("save limits: the full message logs of all people at one computer fit", "[save][remake-save][limits]") {
    const fs::path dir = test::unique_root("save-limits-logs");
    fs::create_directories(dir);
    Sidecar sc = settings(SidecarMode::modern);
    for (std::size_t e = 0; e < kWidePlayerSlots; ++e) {
        sc.message_log.push_back(std::format("@{}", e));
        for (int k = 0; k < kLogKeepMax; ++k) {
            sc.message_log.push_back(event_to_line(
                {.turn = 35000 + k, .place = EventPlace::star, .number = 11, .text = std::string(kEventTextMax, 'x')}));
        }
    }
    CHECK(write_remake_game(dir / "a.omsave", a_game(), sc, kOriginNewGame, "").empty());
    const auto back = load_save_with_sidecar(dir / "a.omsave");
    REQUIRE(back.has_value());
    CHECK(back->sidecar->message_log == sc.message_log);
}

TEST_CASE("save limits: settings that cannot be written leave the Classic save of before alone", "[save][limits]") {
    const fs::path dir = test::unique_root("save-limits-before");
    fs::create_directories(dir);
    SaveFile game = a_game();
    REQUIRE(write_save_with_sidecar(dir / "A.GAM", game, settings(SidecarMode::classic)).empty());
    game.header.description = "Another, test";
    Sidecar bad = settings(SidecarMode::classic);
    bad.journal = {"a line\twith a tab"};
    CHECK_FALSE(write_save_with_sidecar(dir / "A.GAM", game, bad).empty());
    const auto back = load_save_with_sidecar(dir / "A.GAM");
    REQUIRE(back.has_value());
    CHECK(back->save.header.description == "Synthetic, test");
    CHECK(back->match == SidecarMatch::ok);
}
