// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Find by name (#298) in a running game: only what the player knows is found. Synthetic data.
#include "openmoo2/app/find_notes.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>

#include "../save/synthetic_save.hpp"
#include "../test_tmp.hpp"
#include "../ui/galaxy_fixture.hpp"
#include "openmoo2/app/turn_events.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/planets_list.hpp"
#include "openmoo2/save/save_with_sidecar.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

struct Game {
    app::Options options;
    app::Session session;
};

void setup(Game& g, const std::string& name, save::SidecarMode mode) {
    const auto data = test::make_galaxy_data(name + "-data");
    auto parsed = save::parse_save(test::synthetic_galaxy_save_bytes(), "s.gam");
    REQUIRE(parsed.has_value());
    parsed->header.header_u32_0 = save::kFormatVersion;
    for (save::Colony& c : parsed->colonies) {
        c.owner = save::kColonyFreeOwner;
        c.raw[0] = save::kColonyFreeOwner;
    }
    parsed->header.colony_slot_high_water = 10;
    // Nobody has explored the stars of the second half, and no empire sees everything.
    for (std::size_t i = parsed->stars.size() / 2; i < parsed->stars.size(); ++i) {
        parsed->stars[i].raw[save::kStarExploredOffset] = 0;
    }
    for (save::Player& p : parsed->players) {
        p.raw[save::kPlayerAllSeeingOffset] = 0;
        p.raw[save::kPlayerGalacticLoreOffset] = 0;
    }
    const fs::path file = data / "SAVE1.GAM";
    REQUIRE(save::write_original_save_file(file, *parsed).has_value());
    fs::remove_all(data / "saves");
    fs::create_directories(data / "saves");
    g.options.load = file.string();
    g.options.data_dir = data.string();
    g.options.auto_save_dir = (data / "saves").string();
    auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    g.session.rules = std::make_shared<content::GameRules>(std::move(*rules));
    g.session.game_mode = mode;
    g.session.program_mode = mode;
    g.session.comforts = mode == save::SidecarMode::classic ? ComfortFeatures::none() : ComfortFeatures{};
    REQUIRE(app::open_galaxy_map(g.options, g.session));
}

}  // namespace

TEST_CASE("app: the find window holds the stars whose names the player knows, no others", "[app][find]") {
    Game g;
    setup(g, "openmoo2-find", save::SidecarMode::modern);
    const auto view = app::session_galaxy_view(g.session);
    REQUIRE(view);
    std::vector<std::int32_t> known;
    for (std::size_t i = 0; i < view->stars.size(); ++i) {
        if (view->stars[i].explored || view->stars[i].name_tone != sim::NameTone::hidden) {
            known.push_back(static_cast<std::int32_t>(i));
        }
    }
    std::vector<std::int32_t> found;
    for (const ui::FindEntry& e : app::find_entries(g.session)) {
        if (e.kind == ui::FindKind::star) {
            found.push_back(e.number);
            CHECK(e.name == view->stars[static_cast<std::size_t>(e.number)].name);
        }
        CHECK(app::event_place_known(g.session, *view, {.place = e.place, .number = e.number}));
    }
    CHECK(found == known);
    CHECK(known.size() < view->stars.size());  // unexplored stars without a known name are left out
}
