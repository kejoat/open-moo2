// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated parity test of the new-game state (issue #182): for every save the original wrote right after a new game
// (OPENMOO2_NEWGAME_SAVES: a text file with one save path per line, MOO2_LBX_DIR: the player's data folder), the
// settings, the human's race, banner and ruler name are read from the save, the state is built from them and written
// to OPENMOO2_NEWGAME_OUT/<name>.mine.GAM. original/tools/newgame_state_cmp.py compares the pairs field by field.
// Neither the saves nor the data are in the repo.
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/galaxy_inputs.hpp"
#include "openmoo2/content/new_game_data.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/fleets.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/sim/advanced_start.hpp"
#include "openmoo2/ui/assets.hpp"

using namespace openmoo2;

namespace {

// The value of an environment variable, empty when it is not set.
std::string env_value(const char* name) {
#ifdef _WIN32
    char* buffer = nullptr;
    std::size_t length = 0;
    std::string value;
    if (_dupenv_s(&buffer, &length, name) == 0 && buffer != nullptr) {
        value = buffer;
        std::free(buffer);  // NOLINT(cppcoreguidelines-no-malloc,cppcoreguidelines-owning-memory)
    }
    return value;
#else
    const char* v = std::getenv(name);  // NOLINT(concurrency-mt-unsafe): read once in a test
    return v == nullptr ? std::string{} : std::string{v};
#endif
}

// Every table equals the original's byte for byte at every start level (issues #283 and #282). The owner mark of a star
// may also be the one the map writes when it is first drawn, with the empires the human is in contact with: the
// references taken from memory at the name prompt are later than the save of the set-up.
void compare_tables(const save::SaveFile& ref, const save::SaveFile& mine) {
    const auto same = [](const char* table, const auto& a, const auto& b, auto&& skipped) {
        REQUIRE(a.size() == b.size());
        std::size_t bad = 0;
        for (std::size_t i = 0; i < a.size(); ++i) {
            for (std::size_t k = 0; k < a[i].raw.size(); ++k) {
                const int want = a[i].raw[k];
                const int got = b[i].raw[k];
                if (want != got && !skipped(i, k) && bad++ < 5) {
                    FAIL_CHECK(table << " " << i << ", byte " << k << ": expected " << want << ", got " << got);
                }
            }
        }
        CHECK(bad == 0);
    };
    const auto none = [](std::size_t, std::size_t) { return false; };
    CHECK(mine.ship_count == ref.ship_count);
    same("colony", ref.colonies, mine.colonies, none);
    same("planet", ref.planets, mine.planets, none);
    same("ship", ref.ships, mine.ships, none);
    same("empire", ref.players, mine.players, none);
    same("star", ref.stars, mine.stars, [&](std::size_t i, std::size_t k) {
        const bool all_seeing = mine.players.at(0).raw[0x8BA] != 0;
        return k == 0x14 &&
               static_cast<int>(ref.stars[i].raw[k]) == (save::star_mark(mine, mine.stars[i], 0, all_seeing) & 0xFF);
    });
    CHECK(ref.star_gap == mine.star_gap);  // the leader table
}

}  // namespace

TEST_CASE("new game state: built from the settings of recorded new games (needs OPENMOO2_NEWGAME_SAVES, MOO2_LBX_DIR)",
          "[newgame][data]") {
    const std::string list_path = env_value("OPENMOO2_NEWGAME_SAVES");
    const std::string dir = env_value("MOO2_LBX_DIR");
    const std::string out_dir = env_value("OPENMOO2_NEWGAME_OUT");
    if (list_path.empty() || dir.empty() || out_dir.empty()) {
        SKIP("OPENMOO2_NEWGAME_SAVES / MOO2_LBX_DIR / OPENMOO2_NEWGAME_OUT not set");
    }
    const auto rules = content::load_game_rules(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    content::DataFiles data{std::filesystem::path(dir)};
    const auto inputs = content::load_galaxy_inputs(data);
    REQUIRE(inputs.has_value());
    const auto ng = content::load_new_game_data(data);
    REQUIRE(ng.has_value());
    const auto pool = content::load_leader_pool(data, ui::Assets{data}.language());
    REQUIRE(pool.has_value());
    const auto ship_names = content::load_ship_names(data);
    REQUIRE(ship_names.has_value());
    ui::Assets assets(data);
    const auto estr = assets.e_strings();
    REQUIRE(estr.has_value());
    const auto tech = assets.tech_names();
    REQUIRE(tech.has_value());
    std::filesystem::create_directories(out_dir);

    std::ifstream list(list_path);
    REQUIRE(list);
    int compared = 0;
    std::string path;
    while (std::getline(list, path)) {
        if (path.empty()) {
            continue;
        }
        INFO("save " << path);
        const auto ref = save::read_save_file(path);
        REQUIRE(ref.has_value());
        const auto& hdr = ref->header.raw;
        const auto& p0 = ref->players.at(0).raw;
        sim::NewGameSettings s;
        s.antarans = hdr[0x101] != 0;
        s.difficulty = hdr[0x102];
        s.players = hdr[0x103];
        s.galaxy_size = hdr[0x104];
        s.galaxy_age = hdr[0x105];
        s.tactical_combat = hdr[0x106] == 0;
        s.tech_level = hdr[0x107];
        s.random_events = hdr[0x30] != 0;
        std::uint32_t seed = 0;
        for (std::size_t k = 0; k < 4; ++k) {
            seed |= static_cast<std::uint32_t>(hdr[0x108 + k]) << (8 * k);
        }
        const std::uint8_t race = p0[0x25];
        const std::uint8_t banner = p0[0x26];

        save::NewGameStateInput in;
        in.settings = s;
        in.seed = seed;
        in.start = sim::new_game_start(rules->new_game, s, race, banner, seed, ng->picks);
        const sim::GalaxySettings gs = sim::new_game_galaxy_settings(s, in.start, rules->leaders, seed);
        const auto galaxy = sim::generate_galaxy(rules->galaxy, *inputs, gs);
        REQUIRE(galaxy.has_value());
        in.galaxy = *galaxy;
        in.human_ruler = ref->players.at(0).leader;
        in.star_names = inputs->star_names;
        in.home_star_names = ng->home_star_names;
        in.guarded_star_name = content::kGuardedStarName;
        in.ruler_names = ng->ruler_names;
        for (std::size_t r = 0; r < sim::kRaceCount; ++r) {
            auto n = (*estr)->at(645 + r);
            in.race_names.push_back(n ? std::string{*n} : std::string{});
        }
        for (const std::size_t k : {542U, 543U, 544U, 545U, 546U, 547U}) {
            in.hull_names.push_back(k < (*tech)->size() ? (**tech)[k] : std::string{});
        }
        const auto support = assets.support_ship_names();
        REQUIRE(support.has_value());
        in.colony_ship_name = support->colony;
        const auto scout = assets.language_message("KENTEXT1.LBX", 4);
        REQUIRE(scout.has_value());
        in.scout_name = *scout;
        in.ship_names = *ship_names;
        const std::array<std::size_t, save::kMonsterKinds> monster_index{659, 173, 246, 272, 281, 324};
        for (std::size_t k = 0; k < save::kMonsterKinds; ++k) {
            auto n = (*estr)->at(monster_index[k]);
            in.monster_names[k] = n ? std::string{*n} : std::string{};
        }
        in.leader_pool = *pool;
        in.new_game = &rules->new_game;
        in.research = &rules->research;
        in.design = &rules->design;
        in.economy = &rules->economy;
        in.leaders = &rules->leaders;
        in.ai = &rules->ai;
        in.movement = &rules->movement;
        in.turn_small = &rules->turn_small;
        in.diplomacy = &rules->diplomacy;
        std::uint32_t setup_end = 0;
        const auto built = save::build_new_game_save(in, path, &setup_end);
        REQUIRE(built.has_value());
        // A save made on the first map holds the galaxy seed (#946); the automatic save of the set-up is written just
        // before that and holds the state behind the last draw. (Saves put together from memory dumps hold neither.)
        const bool from_map = ref->header.rng_seed == seed;
        const bool from_setup = ref->header.rng_seed == setup_end;
        std::cout << (from_map ? "generator as on the first map"
                               : (from_setup ? "generator as after the set-up" : "generator of a dump"))
                  << "\n";
        CHECK(built->header.rng_seed == seed);
        const auto bytes = save::serialize_save(*built, path);
        REQUIRE(bytes.has_value());
        compare_tables(*ref, *built);
        const std::filesystem::path out =
            std::filesystem::path(out_dir) / (std::filesystem::path(path).stem().string() + ".mine.GAM");
        std::ofstream o(out, std::ios::binary);
        o.write(reinterpret_cast<const char*>(bytes->data()), static_cast<std::streamsize>(bytes->size()));
        std::cout << "wrote " << out.string() << " (" << bytes->size() << " bytes)\n";
        ++compared;
    }
    CHECK(compared > 0);  // an empty list is no comparison (#1167)
}
