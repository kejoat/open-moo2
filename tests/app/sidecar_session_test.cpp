// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The program writes a sidecar with every Classic save and reads it on load (#124); Remake games use the Remake save
// format (#157). Synthetic data only.
#include <catch2/catch_test_macros.hpp>
#include <filesystem>

#include "../save/synthetic_save.hpp"
#include "../ui/galaxy_fixture.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/remake_save.hpp"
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

TEST_CASE("app: a Classic game is written as original save + sidecar and loads as Classic", "[app][sidecar]") {
    const Fixture f = make_fixture("openmoo2-app-sidecar");
    app::Session writer = session_with_rules(save::SidecarMode::classic);
    save::Sidecar options;
    options.mode = save::SidecarMode::classic;
    options.options = {"fix.popup.colony_ship_count"};
    writer.sidecar = options;
    REQUIRE(app::write_game_save(writer, f.save, f.save_path).empty());
    CHECK(fs::exists(save::sidecar_path(f.save_path)));
    CHECK(save::read_save_file(f.save_path).has_value());  // the original's format

    app::Session reader;
    auto screen = app::open_galaxy_map(f.options, reader);
    REQUIRE(screen);
    CHECK(reader.game_mode == save::SidecarMode::classic);
    REQUIRE(reader.sidecar.has_value());
    CHECK(reader.sidecar->rules_hash == std::string(64, 'd'));
    CHECK(reader.sidecar->options == options.options);
    CHECK(reader.origin == save::kOriginOriginal131);
    CHECK(reader.origin_sha256.size() == 64);
}

TEST_CASE("app: a Remake game is written in the Remake format and loads as the same game (#157)", "[app][sidecar]") {
    const Fixture f = make_fixture("openmoo2-app-remake");
    app::Session writer = session_with_rules(save::SidecarMode::modern);
    save::Sidecar options;
    options.mode = save::SidecarMode::modern;
    options.options = {"opt.galaxy.no_nebulae"};
    writer.sidecar = options;
    writer.journal = {"35000 buy 0 2"};
    const fs::path path = app::game_save_path(writer, f.save_path.parent_path(), "SAVE1");
    CHECK(path.filename() == "SAVE1.omsave");
    REQUIRE(app::write_game_save(writer, f.save, path).empty());
    CHECK_FALSE(fs::exists(save::sidecar_path(path)));
    const auto file = save::read_remake_save_file(path);
    REQUIRE(file.has_value());
    CHECK(file->meta.origin == save::kOriginNewGame);
    CHECK(file->meta.rules_hash == std::string(64, 'd'));

    app::Options load = f.options;
    load.load = path.string();
    app::Session reader;
    reader.game_mode = save::SidecarMode::classic;  // the command line says Classic; the save is a Remake game
    const auto map = app::open_galaxy_map(load, reader);
    INFO((map ? std::string{} : map.error()));
    REQUIRE(map);
    CHECK(reader.game_mode == save::SidecarMode::modern);
    REQUIRE(reader.sidecar.has_value());
    CHECK(reader.sidecar->options == options.options);
    CHECK(reader.journal == writer.journal);
    CHECK(reader.origin == save::kOriginNewGame);
    REQUIRE(reader.save);
    // The state is the one written (the load's council-winner reset in the tail aside).
    CHECK(reader.save->header.colony_slot_high_water == f.save.header.colony_slot_high_water);
    CHECK(reader.save->header.rng_seed == f.save.header.rng_seed);
    CHECK(reader.save->ships.size() == f.save.ships.size());
    CHECK(reader.save->players[0].raw == f.save.players[0].raw);

    // Saving again keeps the origin of an imported game.
    reader.rules = writer.rules;
    reader.origin = std::string{save::kOriginOriginal131};
    reader.origin_sha256 = std::string(64, 'e');
    REQUIRE(app::write_game_save(reader, *reader.save, path).empty());
    const auto again = save::read_remake_save_file(path);
    REQUIRE(again.has_value());
    CHECK(again->meta.origin == save::kOriginOriginal131);
    CHECK(again->meta.origin_sha256 == std::string(64, 'e'));
    CHECK(again->journal == writer.journal);
}

TEST_CASE("app: a save without a sidecar loads as Classic, a stale sidecar is ignored", "[app][sidecar]") {
    Fixture f = make_fixture("openmoo2-app-sidecar-classic");
    REQUIRE(save::write_original_save_file(f.save_path, f.save).has_value());
    app::Session plain;
    plain.game_mode = save::SidecarMode::modern;  // the command line says Modern; the save has no sidecar
    REQUIRE(app::open_galaxy_map(f.options, plain));
    CHECK(plain.game_mode == save::SidecarMode::classic);
    CHECK_FALSE(plain.sidecar.has_value());

    const app::Session writer = session_with_rules(save::SidecarMode::classic);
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
