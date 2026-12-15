// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The program writes a sidecar with every save and reads it on load (#124). Synthetic data only.
#include <catch2/catch_test_macros.hpp>
#include <filesystem>

#include "../save/synthetic_save.hpp"
#include "../ui/galaxy_fixture.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/save_with_sidecar.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

struct Fixture {
    app::Options options;
    fs::path save_path;
    save::SaveFile save;
};

Fixture make_fixture(const std::string& name) {
    Fixture f;
    const auto data = test::make_galaxy_data(name + "-data");
    f.save_path = data / "SAVE1.GAM";
    auto parsed = save::parse_save(test::synthetic_galaxy_save_bytes(), "s.gam");
    REQUIRE(parsed.has_value());
    parsed->header.header_u32_0 = save::kFormatVersion;
    parsed->header.colony_slot_high_water = 10;
    f.save = std::move(*parsed);
    f.options.load = f.save_path.string();
    f.options.data_dir = data.string();
    return f;
}

app::Session session_with_rules(save::SidecarMode mode) {
    app::Session session;
    auto rules = std::make_shared<content::GameRules>();
    rules->ruleset = "classic-1.31";
    rules->rules_hash = std::string(64, 'd');
    session.rules = std::move(rules);
    session.game_mode = mode;
    return session;
}

}  // namespace

TEST_CASE("app: a save the program writes gets a sidecar and loads in the same mode", "[app][sidecar]") {
    const Fixture f = make_fixture("openmoo2-app-sidecar");
    const app::Session writer = session_with_rules(save::SidecarMode::modern);
    REQUIRE(app::write_game_save(writer, f.save, f.save_path).empty());
    CHECK(fs::exists(save::sidecar_path(f.save_path)));

    app::Session reader;
    auto screen = app::open_galaxy_map(f.options, reader);
    REQUIRE(screen);
    CHECK(reader.game_mode == save::SidecarMode::modern);
    REQUIRE(reader.sidecar.has_value());
    CHECK(reader.sidecar->rules_hash == std::string(64, 'd'));
    CHECK(reader.sidecar->ruleset == "classic-1.31");
    CHECK(app::make_sidecar(reader).mode == save::SidecarMode::modern);
}

TEST_CASE("app: a save without a sidecar loads as Classic, a stale sidecar is ignored", "[app][sidecar]") {
    Fixture f = make_fixture("openmoo2-app-sidecar-classic");
    REQUIRE(save::write_original_save_file(f.save_path, f.save).has_value());
    app::Session plain;
    plain.game_mode = save::SidecarMode::modern;  // the command line says Modern; the save has no sidecar
    REQUIRE(app::open_galaxy_map(f.options, plain));
    CHECK(plain.game_mode == save::SidecarMode::classic);
    CHECK_FALSE(plain.sidecar.has_value());

    const app::Session writer = session_with_rules(save::SidecarMode::modern);
    REQUIRE(app::write_game_save(writer, f.save, f.save_path).empty());
    f.save.header.description = "changed";
    REQUIRE(save::write_original_save_file(f.save_path, f.save).has_value());
    app::Session stale;
    REQUIRE(app::open_galaxy_map(f.options, stale));
    CHECK(stale.game_mode == save::SidecarMode::classic);
    CHECK_FALSE(stale.sidecar.has_value());
}

TEST_CASE("app: writing without rule tables fails with a clear message", "[app][sidecar]") {
    const Fixture f = make_fixture("openmoo2-app-sidecar-norules");
    const app::Session none;
    const std::string err = app::write_game_save(none, f.save, f.save_path);
    CHECK(err.find("no rule tables") != std::string::npos);
    CHECK_FALSE(fs::exists(f.save_path));
}
