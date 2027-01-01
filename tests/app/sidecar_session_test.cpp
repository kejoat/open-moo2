// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The program writes a sidecar with every Classic save and reads it on load (#124); Remake games use the Remake save
// format (#157). Synthetic data only.
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>

#include "../new_game_input.hpp"
#include "../save/synthetic_save.hpp"
#include "../ui/galaxy_fixture.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/replay_record.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/app/turn_record.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/core/rule_changes.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/save/remake_save.hpp"
#include "openmoo2/save/save_with_sidecar.hpp"
#include "openmoo2/save/wide_save.hpp"
#include "openmoo2/sim/remembered_rules.hpp"
#include "openmoo2/sim/turn_calculation.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

// The switches as a game taken over into the Remake has them, with the line of the original's way (#1818).
std::vector<std::string> taken_over(std::vector<std::string> options) {
    options.emplace_back(sim::kOriginalWays);
    return options;
}

// A save file on disk and the options that load it.
struct Fixture {
    app::Options options;
    fs::path save_path;
    save::SaveFile save;
};

Fixture make_fixture(const std::string& name) {
    Fixture f;
    const auto data = test::make_galaxy_data(name + "-data");
    f.save_path = data / "SAVE1.GAM";
    auto parsed = save::parse_save(test::loadable_galaxy_save_bytes(), "s.gam");
    REQUIRE(parsed.has_value());
    parsed->header.header_u32_0 = save::kFormatVersion;
    parsed->header.colony_slot_high_water = 10;
    f.save = std::move(*parsed);
    f.options.load = f.save_path.string();
    f.options.data_dir = data.string();
    return f;
}

// A session with a minimal rule set in the given mode.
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
    reader.game_mode = save::SidecarMode::classic;  // the command line says Classic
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
    // The state is the one written.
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

namespace {

// Made-up price tables of the invaders' ships.
sim::InvaderPrices cut_tables() {
    sim::InvaderPrices p;
    p.cost = {40, 50, 60, 70, 80, 0, 0, 0, 0};
    p.max_offense = {0, 3, 4, 5, 6, 0, 0, 0, 0};
    p.cut = true;
    return p;
}

}  // namespace

TEST_CASE("app: fix.invaders.tables_in_save writes the invaders' tables and loads them back, Classic and Remake (#223)",
          "[app][sidecar][fixes]") {
    for (const bool classic : {true, false}) {
        const Fixture f = make_fixture(classic ? "openmoo2-app-invaders-c" : "openmoo2-app-invaders-r");
        const auto mode = classic ? save::SidecarMode::classic : save::SidecarMode::modern;
        app::Session writer = session_with_rules(mode);
        save::Sidecar options;
        options.mode = mode;
        options.options = {"fix.invaders.tables_in_save"};
        writer.sidecar = options;
        writer.invader_prices = cut_tables();
        const fs::path path = app::game_save_path(writer, f.save_path.parent_path(), "SAVE1");
        REQUIRE(app::write_game_save(writer, f.save, path).empty());
        std::string original_bytes_after;
        if (classic) {  // the original's file is the same bytes whatever the option says
            app::Session off = session_with_rules(mode);
            const fs::path other = f.save_path.parent_path() / "SAVE2.GAM";
            REQUIRE(app::write_game_save(off, f.save, other).empty());
            std::ifstream a(path, std::ios::binary), b(other, std::ios::binary);
            const std::string sa((std::istreambuf_iterator<char>(a)), std::istreambuf_iterator<char>());
            const std::string sb((std::istreambuf_iterator<char>(b)), std::istreambuf_iterator<char>());
            CHECK(sa == sb);
        }

        app::Options load = f.options;
        load.load = path.string();
        app::Session reader;
        reader.game_mode = mode;
        reader.invader_prices = sim::InvaderPrices{};  // whatever the program held before the load
        const auto map = app::open_galaxy_map(load, reader);
        INFO((map ? std::string{} : map.error()));
        REQUIRE(map);
        REQUIRE(reader.invader_prices.has_value());
        CHECK(*reader.invader_prices == cut_tables());

        // Saved without tables (a game that never bought): the load goes back to the rule values.
        app::Session fresh = session_with_rules(mode);
        fresh.sidecar = options;
        REQUIRE(app::write_game_save(fresh, f.save, path).empty());
        app::Session again;
        again.game_mode = mode;
        again.invader_prices = cut_tables();
        REQUIRE(app::open_galaxy_map(load, again));
        CHECK_FALSE(again.invader_prices.has_value());
    }
}

TEST_CASE("app: without the option the invaders' tables are not saved and a load keeps the session's (Classic None)",
          "[app][sidecar][fixes]") {
    const Fixture f = make_fixture("openmoo2-app-invaders-off");
    app::Session writer = session_with_rules(save::SidecarMode::classic);
    writer.invader_prices = cut_tables();
    REQUIRE(app::write_game_save(writer, f.save, f.save_path).empty());
    const auto sc = save::read_sidecar_file(save::sidecar_path(f.save_path));
    REQUIRE(sc.has_value());
    REQUIRE(sc->has_value());
    CHECK((*sc)->invader_prices.empty());

    app::Session reader;
    reader.game_mode = save::SidecarMode::classic;
    reader.invader_prices = cut_tables();  // as in the original: the memory outlives the load
    REQUIRE(app::open_galaxy_map(f.options, reader));
    REQUIRE(reader.invader_prices.has_value());
    CHECK(*reader.invader_prices == cut_tables());
}

TEST_CASE("app: a save under a name of its own keeps the recording of the game (#300)", "[app][sidecar][replay]") {
    Fixture f = make_fixture("openmoo2-app-replay-save");
    app::Session session = session_with_rules(save::SidecarMode::modern);
    session.comforts = ComfortFeatures{};
    session.save = std::make_shared<const save::SaveFile>(f.save);
    session.replay.catch_up(session);
    session.replay.ordered(session, sim::Command{.player = 0, .order = sim::SetTaxRate{.percent = 20}});
    REQUIRE(session.replay.record() != nullptr);
    REQUIRE(session.replay.record()->entries.size() == 1);

    // Quick saves, automatic saves and slots carry a name and a slot number the running game does not have.
    const fs::path target = app::game_save_path(session, f.save_path.parent_path(), "SAVE4");
    for (const char* name : {"Quick save", "", "Sp\xE4t"}) {
        INFO(name);
        save::SaveFile copy = *session.save;
        copy.header.description = name;
        copy.header.save_counter = 3;
        REQUIRE(app::write_game_save(session, copy, target).empty());
        CHECK(session.replay.record()->entries.size() == 1);  // the running game's own recording stays as it is

        app::Session loaded = session_with_rules(save::SidecarMode::modern);
        loaded.comforts = ComfortFeatures{};
        f.options.load = target.string();
        const auto map = app::open_galaxy_map(f.options, loaded);
        INFO((map ? std::string{} : map.error()));
        REQUIRE(map);
        REQUIRE(loaded.replay.record() != nullptr);
        const auto& entries = loaded.replay.record()->entries;
        REQUIRE_FALSE(entries.empty());  // empty: a new recording was started
        CHECK(entries.front().kind == app::ReplayEntry::Kind::order);

        // Saved again without playing on: still the same recording.
        REQUIRE(app::write_game_save(loaded, *session.save, target).empty());
        app::Session again = session_with_rules(save::SidecarMode::modern);
        again.comforts = ComfortFeatures{};
        REQUIRE(app::open_galaxy_map(f.options, again));
        REQUIRE(again.replay.record() != nullptr);
        CHECK_FALSE(again.replay.record()->entries.empty());
    }
}

TEST_CASE("app: a save without a sidecar loads as Classic, a stale sidecar is ignored", "[app][sidecar]") {
    Fixture f = make_fixture("openmoo2-app-sidecar-classic");
    REQUIRE(save::write_original_save_file(f.save_path, f.save).has_value());
    app::Session plain;
    plain.game_mode = save::SidecarMode::classic;  // Classic run: an original save stays an original save
    REQUIRE(app::open_galaxy_map(f.options, plain));
    CHECK(plain.game_mode == save::SidecarMode::classic);
    CHECK_FALSE(plain.rules_choice_pending);
    CHECK_FALSE(plain.sidecar.has_value());

    const app::Session writer = session_with_rules(save::SidecarMode::classic);
    REQUIRE(app::write_game_save(writer, f.save, f.save_path).empty());
    f.save.header.description = "changed";
    REQUIRE(save::write_original_save_file(f.save_path, f.save).has_value());
    app::Session stale;
    stale.game_mode = save::SidecarMode::classic;
    REQUIRE(app::open_galaxy_map(f.options, stale));
    CHECK(stale.game_mode == save::SidecarMode::classic);
    CHECK_FALSE(stale.sidecar.has_value());
    CHECK(stale.rules_notice[0].empty());  // it held no bug fixes, so nothing is missing
}

TEST_CASE("app: the Remake says that the numbers of a game's mods are gone, Classic has none (#2535)",
          "[app][sidecar][mods]") {
    for (const auto mode : {save::SidecarMode::classic, save::SidecarMode::modern}) {
        for (const bool numbers : {false, true}) {
            INFO((mode == save::SidecarMode::classic ? "Classic" : "Remake") << ", numbers " << numbers);
            Fixture f = make_fixture("openmoo2-app-numbers-lost");
            save::Sidecar settings;
            settings.remake_version = "0.1.0";
            settings.rules_hash = std::string(64, 'c');
            settings.mode = save::SidecarMode::modern;
            settings.options = {"fix.popup.colony_ship_count"};
            if (numbers) {
                settings.rule_changes = RuleChangeLines{{"council.interval 0 0 20"}};
            }
            REQUIRE(save::write_save_with_sidecar(f.save_path, f.save, settings).empty());
            f.save.header.description = "changed";  // the original has saved the export since
            REQUIRE(save::write_original_save_file(f.save_path, f.save).has_value());
            app::Session s = session_with_rules(mode);
            s.game_mode = mode;
            s.program_mode = mode;
            REQUIRE(app::open_galaxy_map(f.options, s));
            const bool told = numbers && mode == save::SidecarMode::modern;
            CHECK_FALSE(s.rules_notice[0].empty());
            CHECK((s.rules_notice[0].find("The numbers its mods had changed are gone") != std::string::npos) == told);
            CHECK((s.rules_notice[1].find("Zahlen, die seine Mods geändert hatten") != std::string::npos) == told);
        }
    }
}

TEST_CASE("app: when the chosen rules of a game are missing the program says so, once (#992, #1181)",
          "[app][sidecar][classic]") {
    for (const auto mode : {save::SidecarMode::classic, save::SidecarMode::modern}) {
        for (const bool damaged : {false, true}) {
            INFO((mode == save::SidecarMode::classic ? "Classic" : "Remake") << ", damaged " << damaged);
            Fixture f = make_fixture("openmoo2-app-fixes-lost");
            app::Session writer = session_with_rules(save::SidecarMode::classic);
            writer.sidecar = save::Sidecar{};
            writer.sidecar->mode = save::SidecarMode::classic;
            writer.sidecar->options = {"fix.popup.colony_ship_count"};
            const auto load = [&f, mode](app::Session& s) {
                s.game_mode = mode;
                s.program_mode = mode;
                REQUIRE(app::open_galaxy_map(f.options, s));
            };
            REQUIRE(app::write_game_save(writer, f.save, f.save_path).empty());
            app::Session whole = session_with_rules(mode);
            load(whole);
            CHECK(app::rule_option_on(whole, "fix.popup.colony_ship_count"));
            // Nothing is missing. The Remake says that switches were added to the Classic game (#1819).
            CHECK(whole.rules_notice[0].empty() == (mode == save::SidecarMode::classic));

            if (damaged) {
                std::ofstream(save::sidecar_path(f.save_path), std::ios::binary | std::ios::trunc) << "rubbish";
            } else {  // another program has saved the game since
                f.save.header.description = "changed";
                REQUIRE(save::write_original_save_file(f.save_path, f.save).has_value());
            }
            app::Session s = session_with_rules(mode);
            load(s);
            CHECK_FALSE(app::rule_option_on(s, "fix.popup.colony_ship_count"));  // and the menu shows it off
            if (mode == save::SidecarMode::classic) {
                CHECK_FALSE(s.sidecar.has_value());
                CHECK_FALSE(s.rules_choice_pending);
                CHECK(s.rules_notice[0].starts_with(damaged ? "The file beside this save" : "The bug fixes chosen"));
                CHECK(s.rules_notice[0].find(damaged ? "is damaged" : "changed or replaced") != std::string::npos);
                CHECK(s.rules_notice[1].find("Korrekturen") != std::string::npos);
                CHECK(s.rules_notice[1].ends_with("nach den Regeln des Originals weiter."));
                // Saved again, everything fits: no sentence any more.
                REQUIRE(app::write_game_save(s, *s.save, f.save_path).empty());
                const auto again = save::load_save_with_sidecar(f.save_path);
                REQUIRE(again.has_value());
                CHECK_FALSE(again->settings_lost);
                app::Session next = session_with_rules(mode);
                load(next);
                CHECK(next.rules_notice[0].empty());
            } else {
                CHECK(s.rules_choice_pending);
                CHECK(s.rules_notice[0].find("rules you had chosen") != std::string::npos);
                CHECK(s.rules_notice[1].find("Regeln, die du") != std::string::npos);
            }
        }
    }
}

TEST_CASE("app: Classic says nothing about bug fixes nobody has chosen (#1181)", "[app][sidecar][classic]") {
    Fixture f = make_fixture("openmoo2-app-no-fixes");
    const auto notice = [&f] {
        app::Session s = session_with_rules(save::SidecarMode::classic);
        s.game_mode = s.program_mode.emplace(save::SidecarMode::classic);
        REQUIRE(app::open_galaxy_map(f.options, s));
        return s.rules_notice[0] + s.rules_notice[1];
    };
    // A save of the original, which has no companion file.
    REQUIRE(save::write_original_save_file(f.save_path, f.save).has_value());
    std::filesystem::remove(save::sidecar_path(f.save_path));
    CHECK(notice().empty());
    // A Classic game without bug fixes: whole, changed by another program since, and with a damaged companion file
    // whose rest still tells that none was chosen.
    app::Session writer = session_with_rules(save::SidecarMode::classic);
    writer.sidecar = save::Sidecar{};
    writer.sidecar->mode = save::SidecarMode::classic;
    REQUIRE(app::write_game_save(writer, f.save, f.save_path).empty());
    CHECK(notice().empty());
    std::ofstream(save::sidecar_path(f.save_path), std::ios::binary | std::ios::app) << "a line that is none\n";
    CHECK(save::load_save_with_sidecar(f.save_path)->sidecar.has_value() == false);
    CHECK(notice().empty());
    REQUIRE(app::write_game_save(writer, f.save, f.save_path).empty());
    f.save.header.description = "changed";
    REQUIRE(save::write_original_save_file(f.save_path, f.save).has_value());
    CHECK(save::load_save_with_sidecar(f.save_path)->match == save::SidecarMatch::stale);
    CHECK(notice().empty());
    // The same damage beside a game with a bug fix.
    writer.sidecar->options = {"fix.popup.colony_ship_count"};
    REQUIRE(app::write_game_save(writer, f.save, f.save_path).empty());
    std::ofstream(save::sidecar_path(f.save_path), std::ios::binary | std::ios::app) << "a line that is none\n";
    CHECK(notice().starts_with("The file beside this save"));
}

TEST_CASE("app: writing without rule tables fails with a clear message", "[app][sidecar]") {
    const Fixture f = make_fixture("openmoo2-app-sidecar-norules");
    const app::Session none;
    const std::string err = app::write_game_save(none, f.save, f.save_path);
    CHECK(err.find("no rule tables") != std::string::npos);
    CHECK_FALSE(fs::exists(f.save_path));
}

TEST_CASE("app: Remake mode imports an original save without a sidecar and offers the rule choice once (#203)",
          "[app][sidecar][import]") {
    Fixture f = make_fixture("openmoo2-app-import");
    REQUIRE(save::write_original_save_file(f.save_path, f.save).has_value());
    const auto before = save::read_save_file(f.save_path);
    REQUIRE(before.has_value());

    app::Session session;
    session.game_mode = save::SidecarMode::modern;
    const auto map = app::open_galaxy_map(f.options, session);
    INFO((map ? std::string{} : map.error()));
    REQUIRE(map);
    CHECK(session.game_mode == save::SidecarMode::modern);
    CHECK(session.rules_choice_pending);
    REQUIRE(session.sidecar.has_value());
    // The rules of the original, and what the Remake did before there was a switch for it (#1030).
    const auto registry = sim::rule_option_registry();
    const std::vector<std::string> always = sim::read_saved_options(registry, {});
    CHECK(session.sidecar->options == taken_over(always));
    CHECK(app::rule_option_on(session, "fix.ui.fleet_scroll_bar"));
    CHECK(session.origin == save::kOriginOriginal131);
    CHECK(session.origin_sha256.size() == 64);

    // The first save is a Remake file of its own; the original's file is never touched.
    session.rules = session_with_rules(save::SidecarMode::modern).rules;
    const fs::path target = app::game_save_path(session, f.save_path.parent_path(), "SAVE1");
    CHECK(target.extension() == ".omsave");
    REQUIRE(app::write_game_save(session, *session.save, target).empty());
    const auto written = save::read_remake_save_file(target);
    REQUIRE(written.has_value());
    CHECK(written->meta.origin == save::kOriginOriginal131);
    CHECK(written->meta.origin_sha256 == session.origin_sha256);
    CHECK(written->meta.options == sim::saved_options(registry, taken_over(always)));
    CHECK(save::read_save_file(f.save_path).has_value());

    // A Remake save over the original's file is refused.
    const std::string err = app::write_game_save(session, *session.save, f.save_path);
    CHECK(err.find("save of the original game") != std::string::npos);
    session.language = Language::german;
    CHECK(app::write_game_save(session, *session.save, f.save_path).find("Spielstand des Originals") !=
          std::string::npos);
    CHECK(save::read_save_file(f.save_path).has_value());
}

TEST_CASE("app: rules chosen for an imported save make the map behind the window be built again (#2276)",
          "[app][sidecar][import]") {
    app::Session session;
    const std::uint64_t before = session.revision;  // what the open map has seen
    REQUIRE(app::store_import_rules(session, {"fix.ui.hidden_ship_counts"}));
    CHECK(session.revision != before);
    const std::uint64_t built_again = session.revision;
    REQUIRE(app::store_import_rules(session, {"fix.ui.hidden_ship_counts"}));  // the same choice: nothing changes
    CHECK(session.revision == built_again);
}

TEST_CASE("app: the rules of an imported save are not remembered for new games (#241)", "[app][sidecar][import]") {
    app::Session session;
    int remembered = 0;
    session.remember_rules = [&remembered](bool, const std::vector<std::string>&) { ++remembered; };
    CHECK(app::store_import_rules(session, {"fix.popup.colony_ship_count"}));
    REQUIRE(session.sidecar.has_value());
    CHECK(session.sidecar->mode == save::SidecarMode::modern);
    CHECK(session.sidecar->options == std::vector<std::string>{"fix.popup.colony_ship_count"});
    CHECK(app::store_import_rules(session, {}));
    CHECK(session.sidecar->options.empty());
    CHECK_FALSE(app::store_import_rules(session, {"fix.no.such_option"}));
    CHECK(remembered == 0);
}

TEST_CASE("app: Remake mode keeps the sidecar of an original save and does not ask again (#203)",
          "[app][sidecar][import]") {
    const Fixture f = make_fixture("openmoo2-app-import-sidecar");
    app::Session writer = session_with_rules(save::SidecarMode::classic);
    save::Sidecar options;
    options.mode = save::SidecarMode::classic;
    options.options = {"fix.popup.colony_ship_count"};
    writer.sidecar = options;
    REQUIRE(app::write_game_save(writer, f.save, f.save_path).empty());

    app::Session session;  // Remake run
    REQUIRE(app::open_galaxy_map(f.options, session));
    CHECK(session.game_mode == save::SidecarMode::modern);
    CHECK(session.rules_choice_pending);  // switches were added to what the Classic game had (#1819)
    CHECK(session.rules_notice[0].find("comes from Classic") != std::string::npos);
    CHECK(session.rules_notice[1].find("aus Classic") != std::string::npos);
    REQUIRE(session.sidecar.has_value());
    // The fix that was chosen in Classic, and what the Remake always did (#1030).
    CHECK(session.sidecar->options ==
          taken_over(sim::read_saved_options(sim::rule_option_registry(), options.options)));
    CHECK(app::rule_option_on(session, "fix.popup.colony_ship_count"));
    CHECK(app::rule_option_on(session, "fix.ui.fleet_scroll_bar"));
}

TEST_CASE("app: a Classic game goes on in the Remake with exactly its ticks and what the Remake always did (#1982)",
          "[app][sidecar][import]") {
    const Fixture f = make_fixture("openmoo2-app-import-classic-ticks");
    // Two lists of which a list of the Remake would say more: a part that was split off, and repairs "left out".
    for (const char* tick : {"fix.colony.base_needs_place", "fix.ui.repeat_cost_shown"}) {
        CAPTURE(tick);
        app::Session writer = session_with_rules(save::SidecarMode::classic);
        save::Sidecar options;
        options.mode = save::SidecarMode::classic;
        options.options = {tick};
        writer.sidecar = options;
        REQUIRE(app::write_game_save(writer, f.save, f.save_path).empty());

        app::Session session;  // Remake run
        REQUIRE(app::open_galaxy_map(f.options, session));
        CHECK(app::rule_option_on(session, tick));
        CHECK_FALSE(app::rule_option_on(session, "fix.colony.foreign_outpost_safe"));
        for (const sim::RuleOptionDef& d : sim::rule_option_registry()) {
            CAPTURE(d.id);
            CHECK(app::rule_option_on(session, d.id) == (d.remake_always || d.id == tick));
        }
    }
}

TEST_CASE("app: None in the Rules window of a Classic game stays none, also after saving and loading (#1819)",
          "[app][sidecar][import]") {
    const Fixture f = make_fixture("openmoo2-app-import-none");
    app::Session writer = session_with_rules(save::SidecarMode::classic);
    writer.sidecar = save::Sidecar{};
    writer.sidecar->mode = save::SidecarMode::classic;
    REQUIRE(app::write_game_save(writer, f.save, f.save_path).empty());

    app::Session session = session_with_rules(save::SidecarMode::modern);
    REQUIRE(app::open_galaxy_map(f.options, session));
    CHECK(session.rules_choice_pending);
    REQUIRE(app::store_import_rules(session, {}));
    CHECK(session.sidecar->options == taken_over({}));
    const fs::path target = app::game_save_path(session, f.save_path.parent_path(), "SAVE1");
    REQUIRE(app::write_game_save(session, *session.save, target).empty());
    app::Options again = f.options;
    again.load = target.string();
    app::Session next = session_with_rules(save::SidecarMode::modern);
    REQUIRE(app::open_galaxy_map(again, next));
    CHECK_FALSE(next.rules_choice_pending);
    CHECK_FALSE(app::rule_option_on(next, "fix.ui.fleet_scroll_bar"));
}

TEST_CASE("app: the recording of an imported game has the rules chosen for it (#1030)",
          "[app][sidecar][import][replay]") {
    Fixture f = make_fixture("openmoo2-app-import-replay");
    REQUIRE(save::write_original_save_file(f.save_path, f.save).has_value());
    const auto registry = sim::rule_option_registry();
    for (const std::vector<std::string>& chosen :
         {std::vector<std::string>{}, std::vector<std::string>{"fix.popup.colony_ship_count"}}) {
        app::Session session = session_with_rules(save::SidecarMode::modern);
        session.comforts = ComfortFeatures{};
        REQUIRE(app::open_galaxy_map(f.options, session));
        REQUIRE(session.replay.record() != nullptr);
        REQUIRE(app::store_import_rules(session, chosen));
        REQUIRE(session.replay.record() != nullptr);
        CHECK(session.replay.record()->options == sim::saved_options(registry, taken_over(chosen)));
    }
}

TEST_CASE("app: Classic refuses a save whose map is none of the original's four (#1822)", "[app][sidecar][classic]") {
    const Fixture f = make_fixture("openmoo2-app-classic-map");
    save::Bytes bytes = test::loadable_galaxy_save_bytes();
    const auto put16 = [&bytes](std::size_t at, int v) {
        bytes[at] = static_cast<std::uint8_t>(v & 0xFF);
        bytes[at + 1] = static_cast<std::uint8_t>(v >> 8);
    };
    put16(0x31BE4, 18);  // a medium galaxy with more stars of before: 910 x 720 at scale 18
    put16(0x31BE9, 910);
    put16(0x31BEB, 720);
    {
        std::ofstream out(f.save_path, std::ios::binary | std::ios::trunc);
        out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    }
    app::Session classic = session_with_rules(save::SidecarMode::classic);
    classic.program_mode = save::SidecarMode::classic;
    const auto refused = app::open_galaxy_map(f.options, classic);
    REQUIRE_FALSE(refused);
    CHECK(refused.error().find("four maps") != std::string::npos);
    // With rule tables of the player's own the map may be another one.
    app::Session own = session_with_rules(save::SidecarMode::classic);
    auto tables = std::make_shared<content::GameRules>();
    tables->ruleset = "classic-1.31";
    tables->rules_hash = std::string(64, 'd');
    tables->own = true;
    own.rules = std::move(tables);
    own.program_mode = save::SidecarMode::classic;
    const auto loaded = app::open_galaxy_map(f.options, own);
    INFO((loaded ? std::string{} : loaded.error()));
    CHECK(loaded);
    app::Session remake = session_with_rules(save::SidecarMode::modern);
    const auto map = app::open_galaxy_map(f.options, remake);
    INFO((map ? std::string{} : map.error()));
    CHECK(map);
}

TEST_CASE("app: Classic refuses a save with the numbers of mods (#2328)", "[app][sidecar][classic]") {
    const Fixture f = make_fixture("openmoo2-app-classic-mods");
    REQUIRE(save::write_original_save_file(f.save_path, f.save).has_value());
    app::Session remake = session_with_rules(save::SidecarMode::modern);
    REQUIRE(app::open_galaxy_map(f.options, remake));
    REQUIRE(remake.sidecar);
    remake.sidecar->rule_changes = RuleChangeLines{{"council.interval 0 0 30"}};
    const fs::path target = app::game_save_path(remake, f.save_path.parent_path(), "SAVE1");
    REQUIRE(app::write_game_save(remake, *remake.save, target).empty());
    app::Options again = f.options;
    again.load = target.string();
    app::Session classic = session_with_rules(save::SidecarMode::classic);
    classic.program_mode = save::SidecarMode::classic;
    const auto refused = app::open_galaxy_map(again, classic);
    REQUIRE_FALSE(refused);
    CHECK(refused.error().find("Classic has no mods") != std::string::npos);
}

TEST_CASE("app: an original save of another size is refused with a clear message, in Classic too (#203, #993)",
          "[app][sidecar][import]") {
    Fixture f = make_fixture("openmoo2-app-import-size");
    const auto bytes = test::synthetic_save_bytes(1, save::kStandardSize + 64);
    {
        std::ofstream out(f.save_path, std::ios::binary);
        out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    }
    app::Session remake;
    const auto refused = app::open_galaxy_map(f.options, remake);
    REQUIRE_FALSE(refused);
    CHECK(refused.error().find("community 1.50") != std::string::npos);
    // Classic could play the game but never save it.
    app::Session classic;
    classic.game_mode = save::SidecarMode::classic;
    classic.language = Language::german;
    const auto loaded = app::open_galaxy_map(f.options, classic);
    REQUIRE_FALSE(loaded);
    CHECK(loaded.error().find("hat 208064 Bytes") != std::string::npos);
    CHECK(loaded.error().find("Community-Patch 1.50") != std::string::npos);
}

TEST_CASE("app: every original save that loads can be saved again, whatever its size (#993)", "[app][sidecar]") {
    const Fixture f = make_fixture("openmoo2-app-other-size");
    const auto whole = save::serialize_original_save(f.save, "s");
    REQUIRE(whole.has_value());
    // Cut in the reserved bytes at the end it lacks nothing; one byte less or one too many is another file.
    const std::vector<std::pair<std::size_t, bool>> sizes{{save::kStandardSize, true},
                                                          {save::kStandardSize - 1, true},
                                                          {save::kReservedOffset, true},
                                                          {save::kReservedOffset - 1, false},
                                                          {save::kStandardSize + 1, false}};
    for (const auto mode : {save::SidecarMode::classic, save::SidecarMode::modern}) {
        for (const auto& [size, loads] : sizes) {
            INFO(size << " bytes, Classic " << (mode == save::SidecarMode::classic));
            save::Bytes bytes = *whole;
            bytes.resize(size, 0);
            std::ofstream(f.save_path, std::ios::binary | std::ios::trunc)
                .write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
            app::Session s = session_with_rules(mode);
            s.program_mode = mode;
            const auto map = app::open_galaxy_map(f.options, s);
            CHECK(map.has_value() == loads);
            if (map) {
                const fs::path out =
                    f.save_path.parent_path() / (mode == save::SidecarMode::classic ? "O.GAM" : "O.omsave");
                CHECK(app::write_game_save(s, *s.save, out) == "");
            }
        }
    }
}

TEST_CASE("app: a damaged game is refused with a sentence and the running game stays (#689, #714, #991)",
          "[app][sidecar]") {
    const Fixture f = make_fixture("openmoo2-app-broken-link");
    for (const auto mode : {save::SidecarMode::classic, save::SidecarMode::modern}) {
        app::Session session = session_with_rules(mode);
        session.program_mode = mode;
        app::Options load = f.options;
        load.load = (f.save_path.parent_path() / (mode == save::SidecarMode::classic ? "G.GAM" : "G.omsave")).string();
        REQUIRE(app::write_game_save(session, f.save, load.load).empty());
        REQUIRE(app::open_galaxy_map(load, session));
        const auto running = session.save;
        save::SaveFile damaged = f.save;
        damaged.planets[2].star = 250;
        REQUIRE(app::write_game_save(session, damaged, load.load).empty());
        session.language = Language::english;
        const auto english = app::open_galaxy_map(load, session);
        REQUIRE_FALSE(english);
        CHECK(english.error().find("planet 2 refers to star 250") != std::string::npos);
        session.language = Language::german;
        const auto german = app::open_galaxy_map(load, session);
        REQUIRE_FALSE(german);
        CHECK(german.error().find("Planet 2 verweist auf Stern 250") != std::string::npos);
        CHECK(session.save == running);
        // A number that counts more than its list holds: the record, the number and the limit.
        damaged = f.save;
        damaged.players[0].raw[0x40] = 26;
        REQUIRE(app::write_game_save(session, damaged, load.load).empty());
        const auto crowded = app::open_galaxy_map(load, session);
        REQUIRE_FALSE(crowded);
        CHECK(crowded.error().find("Reich 0 hat 26 Kolonisten unterwegs, möglich sind höchstens 25") !=
              std::string::npos);
        session.language = Language::english;
        const auto too_many = app::open_galaxy_map(load, session);
        REQUIRE_FALSE(too_many);
        CHECK(too_many.error().find("empire 0 has 26 colonists on their way, the most possible is 25") !=
              std::string::npos);
        CHECK(session.save == running);
        // A form of government that does not exist: the turn could not be ended (#2880).
        damaged = f.save;
        damaged.players[0].raw[0x89F] = 9;
        REQUIRE(app::write_game_save(session, damaged, load.load).empty());
        const auto ruled = app::open_galaxy_map(load, session);
        REQUIRE_FALSE(ruled);
        CHECK(ruled.error().find("empire 0 refers to government 9, which does not exist") != std::string::npos);
        session.language = Language::german;
        const auto regiert = app::open_galaxy_map(load, session);
        REQUIRE_FALSE(regiert);
        CHECK(regiert.error().find("Reich 0 verweist auf Regierungsform 9") != std::string::npos);
        CHECK(session.save == running);
        session.language = Language::english;
        // What may name nobody just as well is no reason to lose the game (#1386).
        constexpr std::size_t kLeader = 7 * 0x3B, kStatus = 0x39, kEmployer = 0x3A;
        damaged = f.save;
        damaged.star_gap[kLeader + kStatus] = 0;
        damaged.star_gap[kLeader + kEmployer] = 0xFF;
        damaged.star_gap[kLeader + 0x35] = damaged.star_gap[kLeader + 0x36] = 0xFF;
        damaged.players[0].raw[0x5A1] = 200;
        REQUIRE(app::write_game_save(session, damaged, load.load).empty());
        REQUIRE(app::open_galaxy_map(load, session));
        CHECK(session.save != running);
        CHECK(static_cast<int>(session.save->star_gap[kLeader + kStatus]) ==
              (mode == save::SidecarMode::classic ? 0 : 0xFF));
        CHECK(static_cast<int>(session.save->players[0].raw[0x5A1]) == 0xFF);
    }
}

namespace {

// A new game of three empires; empire 0 is the human.
save::SaveFile three_empires() {
    sim::NewGameSettings s;
    s.players = 3;
    s.galaxy_size = 0;
    s.tech_level = 1;
    s.difficulty = 1;
    auto built = save::build_new_game_save(test::make_input(s, 7, test::plain_picks()), "new");
    REQUIRE(built.has_value());
    return std::move(*built);
}
// The first colony of an empire.
std::size_t home_of(const save::SaveFile& game, int empire) {
    for (std::size_t c = 0; c < game.header.colony_slot_high_water; ++c) {
        if (game.colonies[c].owner == empire) {
            return c;
        }
    }
    throw std::logic_error("empire " + std::to_string(empire) + " has no colony");
}
// `people` colonists like the first one, those without a place marked as conquered.
void crowd(save::Colony& colony, std::size_t people) {
    colony.population = static_cast<std::uint8_t>(people);
    colony.raw[0x0A] = colony.population;
    for (std::size_t k = 1; k < people; ++k) {
        for (std::size_t b = 0; b < 4; ++b) {
            colony.raw[0x0C + 4 * k + b] = colony.raw[0x0C + b];
        }
        if (k < colony.pop_job.size()) {
            colony.pop_job[k] = colony.pop_job[0];
        } else if (k >= 42) {
            colony.raw[0x0D + 4 * k] |= 4;
        }
    }
}
// A session with the rules of the program.
app::Session full_session(save::SidecarMode mode) {
    app::Session session = session_with_rules(mode);
    const auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    session.rules = std::make_shared<content::GameRules>(*rules);
    session.program_mode = mode;
    if (mode == save::SidecarMode::modern) {
        session.comforts = ComfortFeatures{};  // among them the recording of the game
    }
    return session;
}

}  // namespace

TEST_CASE("app: a game with a 43rd colonist goes on without him, and the player is told (#1183)", "[app][sidecar]") {
    const Fixture f = make_fixture("openmoo2-app-crowded");
    enum class Kind : std::uint8_t { original, imported, remake, wide };
    for (const Kind kind : {Kind::original, Kind::imported, Kind::remake, Kind::wide}) {
        const auto mode = kind == Kind::original ? save::SidecarMode::classic : save::SidecarMode::modern;
        const bool original = kind == Kind::original || kind == Kind::imported;  // the file
        CAPTURE(static_cast<int>(kind));
        save::SaveFile game = three_empires();
        if (kind == Kind::wide) {
            auto wide = save::widen_save(game, "wide");
            REQUIRE(wide.has_value());
            game = std::move(*wide);
        }
        const std::size_t own = home_of(game, 0), other = home_of(game, 1);
        crowd(game.colonies[own], kind == Kind::wide ? 50 : 43);
        crowd(game.colonies[other], 43);
        app::Session session = full_session(mode);
        app::Options load = f.options;
        load.load = (f.save_path.parent_path() / (original ? "C.GAM" : "C.omsave")).string();
        if (kind == Kind::imported) {  // the original's save alone, opened in the Remake
            REQUIRE(save::write_save_file(load.load, game).has_value());
        } else {
            REQUIRE(app::write_game_save(session, game, load.load).empty());
        }
        const auto map = app::open_galaxy_map(load, session);
        INFO((map ? std::string{} : map.error()));
        REQUIRE(map);
        for (const std::size_t c : {own, other}) {
            const save::Colony& now = session.save->colonies[c];
            CHECK(now.population == 42);
            CHECK(now.growth_acc_race[0] == 0);
            CHECK(now.food + now.industry + now.research > 0);  // worked out anew
        }
        // The Remake tells the player about his own colony, once; Classic has it in the log.
        if (mode == save::SidecarMode::classic) {
            CHECK(session.surplus_gone.empty());
        } else {
            REQUIRE(session.surplus_gone.size() == 1);
            CHECK(session.surplus_gone[0].colony == own);
            CHECK(app::surplus_text(session).find("only 42 have stayed: ") != std::string::npos);
        }
        CHECK(app::surplus_text(session).empty());
        // The recording of the game goes on from the mended game.
        if (session.replay.recording()) {
            app::ReplayBytes image(session.replay.record()->tables.image_size, 0);
            REQUIRE(app::apply_replay_patch(image, session.replay.record()->start));
            CHECK(image[save::kColonyOffset + own * game.colonies[own].raw.size() + 0x0A] == 42);
        } else {
            CHECK(mode == save::SidecarMode::classic);
        }
        // What the program writes now is a sound game.
        load.load = (f.save_path.parent_path() / (mode == save::SidecarMode::classic ? "D.GAM" : "D.omsave")).string();
        REQUIRE(app::write_game_save(session, *session.save, load.load).empty());
        REQUIRE(app::open_galaxy_map(load, session));
        CHECK(session.surplus_gone.empty());
        CHECK(session.save->colonies[own].population == 42);
    }
}

TEST_CASE("app: a game saved in the middle of a turn, and a colony of an offered star, load again (#1183, #1184)",
          "[app][sidecar]") {
    const Fixture f = make_fixture("openmoo2-app-mended");
    save::SaveFile game = three_empires();
    const std::size_t given = home_of(game, 2);
    crowd(game.colonies[given], 45);
    game.colonies[given].owner = 8 + 1;  // "offered to empire 1"
    for (const auto mode : {save::SidecarMode::classic, save::SidecarMode::modern}) {
        app::Session session = full_session(mode);
        app::Options load = f.options;
        if (mode == save::SidecarMode::classic) {
            load.load = (f.save_path.parent_path() / "M.GAM").string();
            REQUIRE(app::write_game_save(session, game, load.load).empty());
        } else {  // the turn waited for an answer
            app::TurnRecord turn;
            turn.steps.push_back({.kind = app::TurnStep::Kind::answer, .question = 1, .answer = {1, -1}});
            turn.saved_check = std::string(64, 'a');
            save::Sidecar settings;
            settings.mode = save::SidecarMode::modern;
            settings.turn = app::format_turn_record(turn);
            settings.turn_calculation = 8;
            load.load = (f.save_path.parent_path() / "M.omsave").string();
            REQUIRE(save::write_remake_game(load.load, game, settings, save::kOriginNewGame, "").empty());
        }
        const auto screen = app::open_galaxy_map(load, session);
        INFO((screen ? std::string{} : screen.error()));
        REQUIRE(screen);
        CHECK(session.save->colonies[given].owner == 1);
        CHECK(session.save->colonies[given].population == 42);
        CHECK(session.surplus_gone.empty());  // another empire's colony: only the log knows
        if (mode == save::SidecarMode::modern) {
            // The invaders are counted when no turn waits (#1766): until then every save says so.
            CHECK(session.recount_owed == 8U);
            CHECK(app::make_sidecar(session).turn_calculation == 8);
            app::Options again = load;
            again.load = (f.save_path.parent_path() / "N.omsave").string();
            save::Sidecar through = app::make_sidecar(session);
            through.turn.clear();
            REQUIRE(save::write_remake_game(again.load, *session.save, through, save::kOriginNewGame, "").empty());
            REQUIRE(app::open_galaxy_map(again, session));
            CHECK_FALSE(session.recount_owed.has_value());
            CHECK(app::make_sidecar(session).turn_calculation == sim::kTurnCalculation);
        }
    }
}
