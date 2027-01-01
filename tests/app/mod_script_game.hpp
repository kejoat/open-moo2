// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A running game with scripts of mods for the tests of the program (#2801, #2804), without the player's data.
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <format>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "../../src/app/src/campaign_script.hpp"
#include "../../src/app/src/mod_scripts.hpp"
#include "../mods/mod_support.hpp"
#include "../new_game_input.hpp"
#include "../save/synthetic_save.hpp"
#include "../test_tmp.hpp"
#include "../ui/galaxy_fixture.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/mod_choice.hpp"
#include "openmoo2/app/rules_of_game.hpp"
#include "openmoo2/save/links.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/save/save_with_sidecar.hpp"
#include "openmoo2/save/turn_state.hpp"

namespace mod_script_game {

using namespace openmoo2;
namespace fs = std::filesystem;

inline constexpr int kTreasury = 0x32;

inline test::ModFiles scripted(const std::string& script, const std::string& id = "test.script", int start = 0) {
    test::ModFiles files = test::mod_files(
        id, "", std::format(R"("variables": [{{"id": "count", "type": "counter", "max": 1000, "start": {}}}])", start));
    std::erase_if(files, [](const auto& f) { return f.first == "rules/numbers.json"; });
    for (auto& [name, text] : files) {
        if (name == "text/en.json") {
            text = std::format(R"({{"title": "Title of {}", "hello": "Hello"}})", id);
        } else if (name == "text/de.json") {
            text = std::format(R"({{"title": "Titel von {}", "hello": "Hallo"}})", id);
        }
    }
    files.emplace_back("script/main.lua", script);
    return files;
}

// A new game of three empires from made-up names, whose turns can be played with the real rules, and a folder of mods.
struct Game {
    fs::path root;
    app::Options options;
    app::Session session;

    explicit Game(const std::string& name) {
        const fs::path data = test::make_galaxy_data(name + "-data");
        root = test::unique_root(name);
        fs::create_directories(root / "start");
        auto parsed = save::parse_save(test::loadable_galaxy_save_bytes(7), "s.gam");
        REQUIRE(parsed.has_value());
        parsed->header.header_u32_0 = save::kFormatVersion;
        for (save::Colony& c : parsed->colonies) {
            c.owner = save::kColonyFreeOwner;
            c.raw[0] = save::kColonyFreeOwner;
        }
        parsed->header.colony_slot_high_water = 10;
        parsed->header.raw[save::kGameModeOffset] = 0;
        parsed->header.stardate_x10 = 35000;
        parsed->header.raw[save::kStardateHighOffset] = 0;
        parsed->header.raw[save::kStardateHighOffset + 1] = 0;
        const fs::path start = root / "start" / "START.GAM";
        REQUIRE(save::write_original_save_file(start, *parsed).has_value());
        session.rules = std::make_shared<const content::GameRules>(test::shipped_rules());
        session.game_mode = session.program_mode.emplace(save::SidecarMode::modern);
        session.save_dir = root / "saves";
        options.data_dir = data.string();
        options.load = start.string();
        options.mods_dir = (root / "mods").string();
        const auto map = app::open_galaxy_map(options, session);
        INFO((map ? std::string{} : map.error()));
        REQUIRE(map.has_value());
        sim::NewGameSettings settings;
        settings.players = 3;
        settings.galaxy_size = 0;
        settings.tech_level = 1;
        auto built = save::build_new_game_save(test::make_input(settings, 1207, test::plain_picks()), "new");
        REQUIRE(built.has_value());
        session.save = std::make_shared<const save::SaveFile>(std::move(*built));
        session.sidecar = save::Sidecar{.mode = save::SidecarMode::modern};
    }

    // Puts the mod into the folder and switches it on, as the window does behind a yes.
    void add(const std::string& script, const std::string& id = "test.script") { add(scripted(script, id), id); }
    void add(const test::ModFiles& files, const std::string& id) {
        test::write_mod(root / "mods" / (id + ".ommod"), files);
        for (const app::ModFile& f : app::look_at_mods(options, session).files) {
            if (f.id() == id) {
                session.mods.push_back(id + ":" + f.digits());
                app::allow_script_mark(session, mods::script_mark(*f.read.mod), false);
            }
        }
    }
    // What a new game does with the switched-on mods.
    app::NewModScripts begin(bool alone = true) {
        CHECK(app::take_mods(options, session).empty());
        save::SaveFile game = *session.save;
        auto begun = app::begin_mod_scripts(session, game, alone);
        INFO((begun ? std::string{} : begun.error()));
        REQUIRE(begun.has_value());
        session.save = std::make_shared<const save::SaveFile>(std::move(game));
        session.mod_scripts = begun->scripts;
        session.pending_reports = begun->reports;
        return std::move(*begun);
    }
    void turn() {
        const std::string error = app::end_turn(session);
        INFO(error);
        REQUIRE(error.empty());
    }
    [[nodiscard]] std::int64_t count(std::size_t script = 0) const { return session.mod_scripts->at(script).values[0]; }
    [[nodiscard]] std::int64_t money() const {
        const auto state = save::to_turn_state(*session.save, "s");
        REQUIRE(state.has_value());
        return static_cast<std::int32_t>(state->players.u32(0, kTreasury));
    }
    // The bytes of the game, without the name a save was given and the number of its slot (docs/re/formats/save.md,
    // 0x43): a loaded game keeps both, the one that is played on has those of before.
    [[nodiscard]] save::Bytes bytes() const {
        save::SaveFile game = *session.save;
        game.header.description.clear();
        game.header.save_counter = 0;
        auto out = save::serialize_save(game, "state");
        REQUIRE(out.has_value());
        return *out;
    }
};

}  // namespace mod_script_game
