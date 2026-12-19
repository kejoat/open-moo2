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
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/sim/advanced_start.hpp"
#include "openmoo2/ui/assets.hpp"

using namespace openmoo2;

namespace {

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

// The design slots of every empire against the recorded ones (issue #256). With Tactical Combat off they are equal byte
// for byte. With it on the original draws pictures, names and weapon arcs at a generator position that is not known, so
// only the fixed parts are compared: hull, kind, shield, drive, range, computer and armour. The hidden technologies of
// an advanced start are random too, so those games are left out.
void compare_designs(const save::SaveFile& ref, const save::SaveFile& mine) {
    constexpr std::size_t kDesigns = 0x326;
    constexpr std::size_t kRecord = 99;
    if (ref.header.raw[0x107] == 2) {
        return;
    }
    const bool tactical = ref.header.raw[0x106] == 0;
    for (std::size_t p = 0; p < ref.header.raw[0x103]; ++p) {
        for (std::size_t slot = 0; slot < 6; ++slot) {
            const std::size_t from = tactical ? 0x10 : 0;
            const std::size_t to = tactical ? 0x17 : kRecord;
            for (std::size_t b = from; b < to; ++b) {
                INFO("empire " << p << ", design " << slot << ", byte " << b);
                CHECK(static_cast<int>(mine.players.at(p).raw[kDesigns + slot * kRecord + b]) ==
                      static_cast<int>(ref.players.at(p).raw[kDesigns + slot * kRecord + b]));
            }
        }
    }
}

// An advanced start equals the original's tables byte for byte (issue #283) but for fields the remake leaves out on
// purpose or cannot know (docs/re/new-game-state.md): star names, the start attitudes of the empires and, at stars the
// human does not own, the owner mark the map writes.
void compare_advanced_start(const save::SaveFile& ref, const save::SaveFile& mine) {
    if (ref.header.raw[0x107] != 2) {
        return;
    }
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
    same("empire", ref.players, mine.players, [](std::size_t, std::size_t k) { return k >= 0x617 && k < 0x627; });
    same("star", ref.stars, mine.stars, [&](std::size_t i, std::size_t k) {
        return k < 0x0F || (k == 0x14 && ref.stars[i].raw[k] != 0 && mine.stars[i].raw[k] != 0);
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
        in.ruler_names = ng->ruler_names;
        for (std::size_t r = 0; r < sim::kRaceCount; ++r) {
            auto n = (*estr)->at(645 + r);
            in.race_names.push_back(n ? std::string{*n} : std::string{});
        }
        for (const std::size_t k : {542U, 543U, 544U, 545U, 546U, 547U}) {
            in.hull_names.push_back(k < (*tech)->size() ? (**tech)[k] : std::string{});
        }
        in.colony_ship_name = (*tech)->size() > 124 ? (**tech)[124] : std::string{};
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
        const auto built = save::build_new_game_save(in, path);
        REQUIRE(built.has_value());
        const auto bytes = save::serialize_save(*built, path);
        REQUIRE(bytes.has_value());
        compare_designs(*ref, *built);
        compare_advanced_start(*ref, *built);
        const std::filesystem::path out =
            std::filesystem::path(out_dir) / (std::filesystem::path(path).stem().string() + ".mine.GAM");
        std::ofstream o(out, std::ios::binary);
        o.write(reinterpret_cast<const char*>(bytes->data()), static_cast<std::streamsize>(bytes->size()));
        std::cout << "wrote " << out.string() << " (" << bytes->size() << " bytes)\n";
    }
}
