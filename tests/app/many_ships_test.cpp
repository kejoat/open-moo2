// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// One order for all 2000 ships of the largest game (#1382), the whole way a player goes: mark, order, take it back,
// order again, save, let the automatic save write, load, play on and watch the recording. The text of such an order is
// longer than a line of the journal (#1332), so it stands there in several. Without game data the order is given as the
// screens give it; with MOO2_LBX_DIR the fleet panel gives it.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "../../src/app/src/game_inputs.hpp"
#include "../new_game_input.hpp"
#include "../test_tmp.hpp"
#include "../ui/galaxy_fixture.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/replay_player.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/fleets.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/save/remake_save.hpp"
#include "openmoo2/save/save_with_sidecar.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/economy.hpp"
#include "openmoo2/sim/rule_options.hpp"
#include "openmoo2/ui/fleet_marks.hpp"
#include "openmoo2/ui/fleet_panel.hpp"
#include "openmoo2/ui/galaxy_map.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

constexpr int kShipKind = 0x11, kShipOwner = 0x63, kShipMode = 0x64, kShipStar = 0x65, kShipOfficer = 0x74;
constexpr int kTransport = 2, kStarPortals = 0x40;  // the mask of the empires with a portal there
constexpr std::uint16_t kStart = 35004;             // the automatic save is due before this turn ends

// Every ship of the game.
std::vector<std::uint16_t> all_ships() {
    std::vector<std::uint16_t> out;
    for (int s = 0; s < sim::kMostShipSlots; ++s) {
        out.push_back(static_cast<std::uint16_t>(s));
    }
    return out;
}

// A game of nine empires in which the player has all 2000 ships, copies of one that he began with, at his home; the
// home has a portal.
save::SaveFile full_game(int kind) {
    auto in = test::make_input(9, 1, 1, 0x1382'2000);
    in.room_for_ships = true;
    auto game = save::build_new_game_save(in, "many ships");
    REQUIRE(game.has_value());
    REQUIRE(game->ships.size() == static_cast<std::size_t>(sim::kMostShipSlots));
    auto state = save::to_turn_state(*game, "many ships");
    REQUIRE(state.has_value());
    sim::RecordTable& ships = state->ships;
    int first = -1;
    for (int s = 0; s < state->num_ships && first < 0; ++s) {
        if (ships.u8(s, kShipOwner) == 0 && ships.u8(s, kShipMode) == 0 && ships.u8(s, kShipKind) == 0) {
            first = s;
        }
    }
    REQUIRE(first >= 0);
    const std::vector<std::uint8_t> record(ships.record(first).begin(), ships.record(first).end());
    for (int s = 0; s < ships.count(); ++s) {
        for (std::size_t at = 0; at < record.size(); ++at) {
            ships.w8(s, static_cast<int>(at), record[at]);
        }
        ships.w8(s, kShipKind, kind);
        ships.w16(s, kShipOfficer, 0xFFFF);
    }
    state->num_ships = ships.count();
    state->stars.add_to_mask(ships.u16(0, kShipStar), kStarPortals, 1);
    REQUIRE_FALSE(save::apply_turn_state(*game, *state, "many ships").has_value());
    game->header.stardate_x10 = kStart;
    return std::move(*game);
}

// The program with such a game open, in folders of its own.
struct Player {
    fs::path root;
    app::Options options;
    app::Session s;
    std::unique_ptr<ui::Screen> map;

    Player(const std::string& name, const std::string& data, int kind) : root(test::unique_root(name)) {
        fs::remove_all(root);
        fs::create_directories(root / "start");
        auto loaded = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
        REQUIRE(loaded.has_value());
        save::Sidecar beside;
        beside.remake_version = "0.1.0";
        beside.mode = save::SidecarMode::modern;
        beside.rules_hash = loaded->rules_hash;
        beside.options =
            sim::preset_options(sim::rule_option_registry(), sim::RuleMode::remake, sim::RulePreset::recommended);
        const fs::path start = root / "start" / "START.omsave";
        const std::string error =
            save::write_remake_game(start, full_game(kind), beside, std::string{save::kOriginNewGame}, "");
        INFO(error);
        REQUIRE(error.empty());
        s.rules = std::make_shared<const content::GameRules>(std::move(*loaded));
        s.game_mode = save::SidecarMode::modern;
        s.program_mode = save::SidecarMode::modern;
        s.comforts = ComfortFeatures{};
        s.save_dir = root / "saves";
        s.options.auto_save = true;
        options.data_dir = data;
        options.load = content::to_utf8(start);
        auto opened = app::open_galaxy_map(options, s);
        INFO((opened ? std::string{} : opened.error()));
        REQUIRE(opened.has_value());
        map = std::move(*opened);
        REQUIRE(s.save->ships.size() == static_cast<std::size_t>(sim::kMostShipSlots));
        REQUIRE(s.replay.recording());
        s.undo.observe(s);
    }

    // The game without what differs from file to file: its name, the counter and the battle switches written with it.
    [[nodiscard]] save::Bytes game() const {
        save::SaveFile now = *s.save;
        now.header.description.clear();
        now.header.save_counter = 0;
        std::fill_n(now.header.raw.begin() + save::kBattleSwitchOffset, kBattleSwitchFields.size(), std::uint8_t{0});
        auto bytes = save::serialize_save(now, "many ships");
        REQUIRE(bytes.has_value());
        return std::move(*bytes);
    }
    [[nodiscard]] fs::path slot(std::size_t number) const {
        const auto lists = app::list_saves(s);
        REQUIRE_FALSE(lists.empty());
        const app::SaveSlot& found = lists.front().slots.at(number - 1);
        INFO(found.problem);
        REQUIRE(found.state == app::SlotState::ready);
        return found.file;
    }
    void load(std::size_t number) {
        auto loaded = app::load_game(options, s, slot(number));
        INFO((loaded ? std::string{} : loaded.error()));
        REQUIRE(loaded.has_value());
        map = std::move(loaded->map);
    }
    void end_turn() {
        const std::string error = app::end_turn(s);
        INFO(error);
        REQUIRE(error.empty());
    }
};

// The recording plays from its start to its end without a difference.
void check_recording(const app::Session& s) {
    REQUIRE(s.replay.record() != nullptr);
    auto player = app::ReplayPlayer::open(s);
    INFO((player ? std::string{} : player.error()));
    REQUIRE(player.has_value());
    while ((*player)->step()) {
    }
    INFO((*player)->problem());
    CHECK((*player)->problem().empty());
    CHECK((*player)->at_end());
}

// The order in all its places; `give` lets the player give it, `turn`: he also plays on after it.
void whole_way(Player& p, app::UndoWhat what, const std::function<void(Player&)>& give, bool turn) {
    const save::Bytes before = p.game();
    const std::size_t lines = p.s.journal.size();
    give(p);
    const save::Bytes ordered = p.game();
    REQUIRE(ordered != before);
    CHECK(p.s.undo.take_back(p.s) == what);
    CHECK(p.game() == before);
    CHECK(p.s.journal.size() == lines);
    give(p);
    CHECK(p.game() == ordered);

    // More than one line of the journal, none longer than a line may be; the recording has it as one order.
    const std::vector<std::string> journal = p.s.journal;
    CHECK(journal.size() > lines + 1);
    CHECK(std::ranges::all_of(journal, [](const std::string& l) { return l.size() <= save::kSidecarCommandMax; }));
    const auto& entries = p.s.replay.record()->entries;
    CHECK(std::ranges::any_of(entries, [](const app::ReplayEntry& e) {
        return e.kind == app::ReplayEntry::Kind::order && e.data.size() > save::kSidecarCommandMax;
    }));

    const std::string error = app::save_to_slot(p.s, 1, "all ships");
    INFO(error);
    REQUIRE(error.empty());
    save::Bytes played;
    if (turn) {
        p.end_turn();
        played = p.game();
        check_recording(p.s);
        // The automatic save stands before the turn, with the order.
        p.load(10);
        CHECK(p.game() == ordered);
        CHECK(p.s.journal == journal);
    }
    p.load(1);
    CHECK(p.game() == ordered);
    CHECK(p.s.journal == journal);
    check_recording(p.s);
    if (turn) {
        p.end_turn();
        CHECK(p.game() == played);
        CHECK(app::save_to_slot(p.s, 2, "a turn later").empty());
        p.load(2);
        CHECK(p.game() == played);
    }
    fs::remove_all(p.root);
}

// An order that the rules take.
std::function<void(Player&)> giving(const sim::Command& command) {
    return [command](Player& p) {
        const sim::CommandResult result = app::issue_command(p.s, command);
        INFO(result.message);
        REQUIRE(result.ok());
        p.s.undo.observe(p.s);
    };
}

// The nearest star all ships can fly to.
std::uint8_t goal_of(const app::Session& s) {
    auto state = save::to_turn_state(*s.save, "many ships");
    REQUIRE(state.has_value());
    REQUIRE(app::fill_nebulae(s, *state).empty());
    int best = -1, turns = 0;
    for (int star = 0; star < state->num_stars; ++star) {
        if (star == state->ships.u16(0, kShipStar)) {
            continue;
        }
        const auto plan = sim::plan_move(*state, *play_rules(s), 0, {0}, static_cast<std::uint8_t>(star));
        if (plan && plan->ok && (best < 0 || plan->eta < turns)) {
            best = star;
            turns = plan->eta;
        }
    }
    REQUIRE(best >= 0);
    return static_cast<std::uint8_t>(best);
}

}  // namespace

TEST_CASE("many ships: 2000 ships sent off at once are saved, loaded and watched again (#1382)",
          "[app][saves][replay][limits]") {
    const fs::path data = test::make_galaxy_data("openmoo2-many-ships-data");
    Player p("openmoo2-many-ships-move", content::to_utf8(data), 0);
    const sim::MoveShips move{.ships = all_ships(), .star = goal_of(p.s)};
    whole_way(p, app::UndoWhat::fleet, giving({.player = 0, .order = move}), true);
}

TEST_CASE("many ships: every other order for 2000 ships is saved, loaded and watched again (#1382)",
          "[app][saves][replay][limits]") {
    const fs::path data = test::make_galaxy_data("openmoo2-many-ships-data");
    SECTION("scrapped") {
        Player p("openmoo2-many-ships-scrap", content::to_utf8(data), 0);
        const sim::ScrapShips scrap{.ships = all_ships()};
        whole_way(p, app::undo_what_of({.player = 0, .order = scrap}), giving({.player = 0, .order = scrap}), false);
    }
    SECTION("transports unloaded") {
        Player p("openmoo2-many-ships-unload", content::to_utf8(data), kTransport);
        std::uint16_t home = 0;
        while (home < p.s.save->colonies.size() && p.s.save->colonies[home].owner != 0) {
            ++home;
        }
        const sim::UnloadTransports unload{.colony = home, .ships = all_ships()};
        whole_way(p, app::undo_what_of({.player = 0, .order = unload}), giving({.player = 0, .order = unload}), false);
    }
    SECTION("through the portal") {
        Player p("openmoo2-many-ships-portal", content::to_utf8(data), 0);
        const sim::PortalAttack attack{.ships = all_ships()};
        whole_way(p, app::undo_what_of({.player = 0, .order = attack}), giving({.player = 0, .order = attack}), false);
    }
}

TEST_CASE("many ships: the fleet panel marks and sends 2000 ships (#1382)", "[app][saves][replay][limits][data]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    if (data.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    Player p("openmoo2-many-ships-panel", data, 0);
    const std::size_t goal = goal_of(p.s);
    whole_way(
        p, app::UndoWhat::fleet,
        [goal](Player& who) {
            auto* map = dynamic_cast<ui::GalaxyMapScreen*>(who.map.get());
            REQUIRE(map != nullptr);
            const auto icon = save::fleet_of_slot(*who.s.save, map->view(), 0);
            REQUIRE(icon.has_value());
            const ui::Transition opened = map->open_fleet(*icon);
            auto* panel = dynamic_cast<ui::FleetPanel*>(opened.next.get());
            REQUIRE(panel != nullptr);
            REQUIRE(panel->mark(ui::FleetMark::all));
            CHECK(panel->marked_slots().size() == static_cast<std::size_t>(sim::kMostShipSlots));
            (void)panel->send_to(goal);
            who.s.undo.observe(who.s);
        },
        true);
}
