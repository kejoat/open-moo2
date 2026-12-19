// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The switches of the settings page in the running program (#259). Synthetic data.
#include <catch2/catch_test_macros.hpp>
#include <filesystem>

#include "../save/synthetic_save.hpp"
#include "../ui/galaxy_fixture.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/player_marks.hpp"
#include "openmoo2/ui/galaxy_map.hpp"

using namespace openmoo2;

namespace {

struct Game {
    app::Options options;
    app::Session session;
};

void setup(Game& g, const std::string& name) {
    const auto data = test::make_galaxy_data(name);
    auto parsed = save::parse_save(test::synthetic_galaxy_save_bytes(), "s.gam");
    REQUIRE(parsed.has_value());
    parsed->header.header_u32_0 = save::kFormatVersion;
    parsed->header.colony_slot_high_water = 10;
    for (save::Colony& c : parsed->colonies) {
        c.owner = save::kColonyFreeOwner;
        c.raw[0] = save::kColonyFreeOwner;
    }
    for (save::Star& s : parsed->stars) {
        for (std::size_t e = 0; e < 8; ++e) {
            s.raw[save::kStarLastColonyOffset + e] = 0xFF;
        }
    }
    const auto file = data / "SAVE1.GAM";
    REQUIRE(save::write_original_save_file(file, *parsed).has_value());
    g.options.load = file.string();
    g.options.data_dir = data.string();
    auto rules = content::load_game_rules(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    g.session.rules = std::make_shared<content::GameRules>(std::move(*rules));
    g.session.game_mode = save::SidecarMode::classic;
}

}  // namespace

TEST_CASE("settings: the running game's map follows the switch for relocation lines", "[app][settings-switches]") {
    Game g;
    setup(g, "openmoo2-switch-lines");
    auto screen = app::open_galaxy_map(g.options, g.session);
    REQUIRE(screen.has_value());
    auto* map = dynamic_cast<ui::GalaxyMapScreen*>(screen->get());
    REQUIRE(map != nullptr);
    // The fixture's words are pseudo-random: a star's target counts only when it is a star of the game.
    for (std::size_t s = 0; s < map->view().stars.size(); ++s) {
        const auto& raw = g.session.save->stars[s].raw;
        const int word = raw[0x54] | (raw[0x55] << 8);
        const int target = map->view().stars[s].relocation_to;
        CHECK(target == (word < 36 ? word : 0xFFFF));
    }
}
