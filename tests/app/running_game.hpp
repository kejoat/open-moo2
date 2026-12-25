// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A running game with folders of its own, for the tests of the saves. Synthetic data only.
#pragma once

#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <utility>

#include "../save/synthetic_save.hpp"
#include "../test_tmp.hpp"
#include "../ui/galaxy_fixture.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/save_with_sidecar.hpp"
#include "openmoo2/save/seats.hpp"
#include "openmoo2/save/turn_state.hpp"

// A namespace of its own: battle_play.hpp has a Game, too, and two of one name are one for the linker.
namespace openmoo2::test::saves {
namespace fs = std::filesystem;

// A program with its own temporary data and save folders.
struct Game {
    fs::path root;
    fs::path data;
    app::Options options;
    app::Session session;
};

// A synthetic save with its own seed and stardate.
inline save::SaveFile synthetic_game(std::uint32_t seed, std::uint16_t stardate) {
    auto parsed = save::parse_save(loadable_galaxy_save_bytes(seed), "s.gam");
    REQUIRE(parsed.has_value());
    parsed->header.header_u32_0 = save::kFormatVersion;
    parsed->header.description = "start";
    for (save::Colony& c : parsed->colonies) {
        c.owner = save::kColonyFreeOwner;
        c.raw[0] = save::kColonyFreeOwner;
    }
    parsed->header.colony_slot_high_water = 10;
    parsed->header.raw[save::kGameModeOffset] = 0;
    parsed->header.raw[0x102] = 2;  // difficulty
    parsed->header.stardate_x10 = stardate;
    parsed->header.raw[save::kStardateHighOffset] = 0;
    parsed->header.raw[save::kStardateHighOffset + 1] = 0;
    return std::move(*parsed);
}

// A running game (at stardate 3500.1 no auto-save is due) with a save folder that does not exist yet.
inline Game running_game(const std::string& name, save::SidecarMode mode, std::uint16_t stardate = 35001) {
    Game g;
    g.data = make_galaxy_data(name + "-data");
    g.root = unique_root(name) / "saves";
    fs::remove_all(g.root);
    const fs::path start = g.root.parent_path() / (name + "-start") / "START.GAM";
    fs::remove_all(start.parent_path());
    fs::create_directories(start.parent_path());
    REQUIRE(save::write_original_save_file(start, synthetic_game(7, stardate)).has_value());
    auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    g.session.rules = std::make_shared<content::GameRules>(std::move(*rules));
    g.session.game_mode = mode;
    g.session.program_mode = mode;
    g.session.save_dir = g.root;
    g.options.data_dir = g.data.string();
    g.options.load = start.string();
    const auto map = app::open_galaxy_map(g.options, g.session);
    INFO((map ? std::string{} : map.error()));
    REQUIRE(map.has_value());
    g.session.own_files->loaded_game.reset();  // as after a first order: leaving writes the game (nothing_played)
    return g;
}

inline std::string bytes_of(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

// Makes the running game another one: its first star stands elsewhere.
inline void become_another_game(app::Session& session) {
    auto other = std::make_shared<save::SaveFile>(*session.save);
    other->stars[0].x = static_cast<std::uint16_t>(other->stars[0].x + 1);
    session.save = other;
}

}  // namespace openmoo2::test::saves
