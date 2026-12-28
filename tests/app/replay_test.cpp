// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Watching a recorded game again (#300): the recording, and a whole game played again byte for byte (needs the
// player's own data and saves: MOO2_LBX_DIR, MOO2_SAVE_DIR).
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "../save/synthetic_save.hpp"
#include "../test_tmp.hpp"
#include "../ui/galaxy_fixture.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/replay_player.hpp"
#include "openmoo2/app/replay_record.hpp"
#include "openmoo2/app/replay_screen.hpp"
#include "openmoo2/app/turn_events.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/links.hpp"
#include "openmoo2/save/remake_save.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/remembered_rules.hpp"
#include "openmoo2/sim/rng.hpp"
#include "openmoo2/sim/rule_options.hpp"
#include "openmoo2/ui/lettering.hpp"
#include "openmoo2/ui/map_layout.hpp"
#include "openmoo2/ui/replay_bar.hpp"
#include "openmoo2/ui/surface.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

// The program's rule tables.
std::shared_ptr<const content::GameRules> load_rules() {
    auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    return std::make_shared<const content::GameRules>(std::move(*rules));
}

// The rules a recording is played again with.
std::vector<std::string> recorded_rules(const app::Session& s) {
    return sim::read_saved_options(sim::rule_option_registry(), s.replay.record()->options);
}

// A recording with made-up content.
app::ReplayRecord sample_record() {
    app::ReplayRecord r;
    r.version = "1.2.3";
    r.rules_hash = "abc";
    r.language = 1;
    r.options = {"fix.one"};
    r.tables.planet_slots = 360;
    r.tables.star_slots = 72;
    r.tables.image_size = 16;
    r.start = app::replay_patch(app::ReplayBytes(16, 0), app::ReplayBytes(16, 7));
    r.entries.push_back({.kind = app::ReplayEntry::Kind::order, .stardate = 35000, .rng = 5, .data = {'a'}});
    const std::string jobs = "1 7 2 1 3 -1 0 0 -1 0 0";
    r.entries.push_back(
        {.kind = app::ReplayEntry::Kind::jobs, .stardate = 35000, .rng = 5, .data = {jobs.begin(), jobs.end()}});
    r.entries.push_back({.kind = app::ReplayEntry::Kind::turn,
                         .stardate = 35000,
                         .rng = 9,
                         .options = 0x1FFF,
                         .council_winner = -1,
                         .over = true,
                         .invader_prices = "x"});
    return r;
}

}  // namespace

TEST_CASE("replay: a patch turns one image into the other, a damaged one is refused", "[app][replay]") {
    app::ReplayBytes from(100, 1);
    app::ReplayBytes to = from;
    to[0] = 2;
    to[3] = 3;   // a short gap joins the runs
    to[99] = 4;  // the end
    const app::ReplayBytes patch = app::replay_patch(from, to);
    CHECK(patch.size() < 16);
    app::ReplayBytes image = from;
    REQUIRE(app::apply_replay_patch(image, patch));
    CHECK(image == to);
    CHECK(app::replay_patch(to, to).empty());
    app::ReplayBytes small(10, 0);
    CHECK_FALSE(app::apply_replay_patch(small, patch));
}

TEST_CASE("replay: a recording is read back as written, and a cut one is refused", "[app][replay]") {
    const app::ReplayRecord r = sample_record();
    Sha256Digest end{};
    end[0] = 42;
    const app::ReplayBytes bytes = app::encode_replay(r, end);
    auto read = app::parse_replay(bytes);
    REQUIRE(read.has_value());
    CHECK(read->end == end);
    CHECK(read->record.version == r.version);
    CHECK(read->record.options == r.options);
    CHECK(read->record.language == 1);
    CHECK(read->record.start == r.start);
    REQUIRE(read->record.entries.size() == 3);
    CHECK(read->record.entries[1].kind == app::ReplayEntry::Kind::jobs);
    CHECK(read->record.entries[1].data == r.entries[1].data);
    CHECK(read->record.entries[2].options == 0x1FFF);
    CHECK(read->record.entries[2].council_winner == -1);
    CHECK(read->record.entries[2].over);
    CHECK(read->record.entries[2].invader_prices == "x");
    for (std::size_t n = 0; n < bytes.size(); ++n) {
        CHECK_FALSE(app::parse_replay(std::span(bytes).first(n)).has_value());
    }
}

// opt.newgame.room_for_ships: a mark of its own, so that nobody reads the image with the original's tables (#1382).
TEST_CASE("replay: a recording of a game with more colony and ship slots keeps their numbers (#1382)",
          "[app][replay][limits]") {
    const std::string old = "RPL1", wide = "RPL2", room = "RPL3";
    app::ReplayRecord r = sample_record();
    const auto begin = [&r] {
        const app::ReplayBytes bytes = app::encode_replay(r, {});
        return std::string(bytes.begin(), bytes.begin() + 4);
    };
    CHECK(begin() == old);
    r.tables.wide = true;
    CHECK(begin() == wide);
    r.tables.colony_slots = 1070;
    r.tables.ship_slots = 2000;
    for (const bool thirteen : {false, true}) {
        INFO("13 empires " << thirteen);
        r.tables.wide = thirteen;
        CHECK(begin() == room);
        const auto read = app::parse_replay(app::encode_replay(r, {}));
        REQUIRE(read.has_value());
        CHECK(read->record.tables.colony_slots == 1070);
        CHECK(read->record.tables.ship_slots == 2000);
        CHECK(read->record.tables.wide == thirteen);
        CHECK(read->record.tables.star_slots == r.tables.star_slots);
        CHECK(read->record.tables.image_size == r.tables.image_size);
    }
    r.tables.ship_slots = 499;
    CHECK_FALSE(app::parse_replay(app::encode_replay(r, {})).has_value());
    r.tables.ship_slots = 2001;
    CHECK_FALSE(app::parse_replay(app::encode_replay(r, {})).has_value());
}

TEST_CASE("replay: a part of a recording can have tables of its own (#1789)", "[app][replay][limits]") {
    app::ReplayPart part{
        .version = "0.1.0 turns 1", .rules_hash = "abc", .language = 1, .invader_prices = "", .start = {0, 1, 7}};
    // As it was written before, with and without rules: the same bytes and nothing about tables.
    const app::ReplayBytes plain = app::encode_replay_part(part);
    REQUIRE(app::parse_replay_part(plain).has_value());
    CHECK_FALSE(app::parse_replay_part(plain)->options.has_value());
    CHECK_FALSE(app::parse_replay_part(plain)->tables.has_value());
    part.options = {"fix.ui.lone_repeat"};
    const app::ReplayBytes with_rules = app::encode_replay_part(part);
    REQUIRE(app::parse_replay_part(with_rules).has_value());
    CHECK_FALSE(app::parse_replay_part(with_rules)->tables.has_value());

    part.tables = app::ReplayTables{.planet_slots = 365,
                                    .star_slots = 73,
                                    .wide = true,
                                    .colony_slots = 360,
                                    .ship_slots = 2000,
                                    .image_size = 300000};
    const app::ReplayBytes bytes = app::encode_replay_part(part);
    CHECK(std::equal(with_rules.begin(), with_rules.end(), bytes.begin()));
    const auto read = app::parse_replay_part(bytes);
    REQUIRE(read.has_value());
    CHECK(read->tables == part.tables);
    CHECK(read->options == part.options);
    CHECK(app::encode_replay_part(*read) == bytes);
    for (std::size_t n = with_rules.size() + 1; n < bytes.size(); ++n) {
        CHECK_FALSE(app::parse_replay_part(std::span(bytes).first(n)).has_value());
    }
    // The last tables of a recording are those of the last part that has some.
    app::ReplayRecord r = sample_record();
    CHECK(app::last_tables(r) == r.tables);
    r.entries.push_back({.kind = app::ReplayEntry::Kind::program, .data = bytes});
    r.entries.push_back({.kind = app::ReplayEntry::Kind::program, .data = plain});
    CHECK(app::last_tables(r) == *part.tables);
    CHECK(app::parse_replay(app::encode_replay(r, {})).has_value());
    // Damage: smaller than the original's, larger than there can be, or without the game in them.
    const auto refused = [&part](const auto& change) {
        app::ReplayPart other = part;
        change(other);
        return !app::parse_replay_part(app::encode_replay_part(other)).has_value();
    };
    CHECK(refused([](app::ReplayPart& p) { p.tables->planet_slots = 359; }));
    CHECK(refused([](app::ReplayPart& p) { p.tables->star_slots = 71; }));
    CHECK(refused([](app::ReplayPart& p) { p.tables->star_slots = 256; }));
    CHECK(refused([](app::ReplayPart& p) { p.tables->colony_slots = 249; }));
    CHECK(refused([](app::ReplayPart& p) { p.tables->ship_slots = 2001; }));
    CHECK(refused([](app::ReplayPart& p) { p.tables->image_size = (4U << 20U) + 1; }));
    CHECK(refused([](app::ReplayPart& p) { p.start.clear(); }));
}

TEST_CASE("replay: a field larger than it can be is damage (found by fuzz_replay)", "[app][replay]") {
    app::ReplayRecord r = sample_record();
    r.entries.back().council_winner = 100;
    CHECK_FALSE(app::parse_replay(app::encode_replay(r, Sha256Digest{})).has_value());
    r = sample_record();
    r.entries[1].data = {'1', ' ', 'x'};  // no job values (#1028)
    CHECK_FALSE(app::parse_replay(app::encode_replay(r, Sha256Digest{})).has_value());
    r = sample_record();
    r.tables.planet_slots = 1U << 30U;
    CHECK_FALSE(app::parse_replay(app::encode_replay(r, Sha256Digest{})).has_value());
}

TEST_CASE("replay: the fields of a recording have a largest size (#942)", "[app][replay][limits]") {
    const auto reads = [](const app::ReplayRecord& r) {
        return app::parse_replay(app::encode_replay(r, Sha256Digest{})).has_value();
    };
    app::ReplayRecord r = sample_record();
    r.entries[0].data.assign(sim::kMostOrderText, 'a');
    CHECK(reads(r));
    r.entries[0].data.push_back('a');
    CHECK_FALSE(reads(r));
    // A patch is no order: it is as large as the game needs.
    r.entries[0].kind = app::ReplayEntry::Kind::change;
    CHECK(reads(r));
    r = sample_record();
    r.version.assign(257, '1');
    CHECK_FALSE(reads(r));
    r = sample_record();
    r.options.front().assign(257, 'x');
    CHECK_FALSE(reads(r));
    r = sample_record();
    r.tables.star_slots = static_cast<std::uint32_t>(save::kMaxGameStarSlots);
    r.tables.planet_slots = 5 * r.tables.star_slots;
    CHECK(reads(r));
    ++r.tables.star_slots;
    CHECK_FALSE(reads(r));
}

TEST_CASE("replay: changed recordings are read or refused (#942)", "[app][replay][limits]") {
    app::ReplayRecord r = sample_record();
    r.entries[0].data = {'b', 'u', 'y', ' ', '0', ' ', '2'};
    r.entries.push_back({.kind = app::ReplayEntry::Kind::change, .stardate = 35001, .rng = 9, .data = {3, 2, 8, 8}});
    const app::ReplayBytes good = app::encode_replay(r, Sha256Digest{});
    sim::Rng rng(0x942);
    const auto below = [&rng](std::size_t n) {
        return static_cast<std::size_t>(rng.rnd0(static_cast<std::uint32_t>(n)));
    };
    std::size_t read = 0;
    for (int round = 0; round < 20'000; ++round) {
        app::ReplayBytes bytes = good;
        for (std::size_t changes = 1 + below(3); changes > 0; --changes) {
            const auto at = static_cast<std::ptrdiff_t>(below(bytes.size()));
            const auto value = static_cast<std::uint8_t>(below(256));
            switch (below(4)) {
                case 0:
                    bytes.insert(bytes.begin() + at, value);
                    break;
                case 1:
                    bytes.erase(bytes.begin() + at);
                    break;
                default:
                    bytes[static_cast<std::size_t>(at)] = value;
                    break;
            }
        }
        if (const auto back = app::parse_replay(bytes)) {
            ++read;
            REQUIRE(back->record.tables.image_size <= std::uint32_t{4} << 20U);
            for (const app::ReplayEntry& e : back->record.entries) {
                if (e.kind == app::ReplayEntry::Kind::order) {
                    (void)sim::parse_command(std::string(e.data.begin(), e.data.end()));
                }
            }
        }
    }
    CHECK(read > 100);
}

// A recording is a game from a file like any other: its turns run only on records whose numbers fit (#689, #942).
TEST_CASE("replay: a recorded game whose records name others that do not exist is not played",
          "[app][replay][limits]") {
    const fs::path data = test::make_galaxy_data("openmoo2-replay-links");
    auto parsed = save::parse_save(test::loadable_galaxy_save_bytes(), "s.gam");
    REQUIRE(parsed.has_value());
    for (save::Colony& c : parsed->colonies) {  // made-up bytes: no colony may keep one as its owner
        c.owner = save::kColonyFreeOwner;
        c.raw[0] = save::kColonyFreeOwner;
    }
    app::Session s;
    s.rules = load_rules();
    s.files = std::make_unique<content::DataFiles>(data);
    app::open_assets(s);
    s.comforts = ComfortFeatures{};
    s.game_mode = save::SidecarMode::modern;
    s.save = std::make_shared<const save::SaveFile>(*parsed);
    REQUIRE_FALSE(save::broken_link(*s.save).has_value());
    s.replay.load(s, {});
    REQUIRE(s.replay.recording());
    const app::ReplayRecord sound = *s.replay.record();
    const auto plays = app::ReplayPlayer::open(s, sound);
    INFO((plays ? std::string{} : plays.error()));
    REQUIRE(plays.has_value());

    parsed->planets[0].star = 250;
    parsed->planets[0].raw[2] = 250;
    REQUIRE(save::broken_link(*parsed).has_value());
    app::ReplayRecord broken = sound;
    const app::ReplayBytes image = app::replay_image(*parsed);
    broken.start = app::replay_patch(app::ReplayBytes(image.size(), 0), image);
    CHECK_FALSE(app::ReplayPlayer::open(s, broken).has_value());
}

TEST_CASE("replay: a damaged, cut or foreign recording never stops a game from loading", "[app][replay]") {
    auto parsed = save::parse_save(test::loadable_galaxy_save_bytes(), "s.gam");
    REQUIRE(parsed.has_value());
    app::Session s;
    s.rules = load_rules();
    s.save = std::make_shared<const save::SaveFile>(std::move(*parsed));
    s.comforts = ComfortFeatures{};
    s.game_mode = save::SidecarMode::modern;
    const app::ReplayBytes good = app::encode_replay(sample_record(), Sha256Digest{});
    app::ReplayBytes cut(good.begin(), good.begin() + static_cast<std::ptrdiff_t>(good.size() / 2));
    app::ReplayBytes foreign = good;
    foreign[0] = 'X';
    const app::ReplayBytes noise(4096, 0xFF);
    // `good` is a recording of another game: its end does not match this one.
    for (const app::ReplayBytes& bytes : {good, cut, foreign, noise, app::ReplayBytes{}}) {
        s.replay.load(s, bytes);
        REQUIRE(s.replay.recording());
        CHECK(s.replay.record()->entries.empty());  // a new one, from this game
    }
    // In the Remake save the section is bytes only: whatever stands there, the save is read.
    save::Sidecar settings;
    settings.mode = save::SidecarMode::modern;
    settings.replay = noise;
    settings.remake_version = "0.1.0";
    settings.rules_hash = std::string(64, 'a');
    auto game = save::parse_save(test::loadable_galaxy_save_bytes(3), "s.gam");  // as remake_save_log_test builds one
    REQUIRE(game.has_value());
    game->header.header_u32_0 = save::kFormatVersion;
    for (save::Colony& c : game->colonies) {
        c.owner = save::kColonyFreeOwner;
        c.raw[0] = save::kColonyFreeOwner;
    }
    game->header.colony_slot_high_water = 10;
    game->header.description = "Synthetic, test";
    auto remake = save::from_original_save(*game, settings, "new-game", "", "s.omsave");
    REQUIRE(remake.has_value());
    const auto file = save::serialize_remake_save(*remake, "s.omsave");
    INFO((file ? std::string{} : file.error().message));
    REQUIRE(file.has_value());
    const auto read = save::parse_remake_save(*file, "s.omsave");
    REQUIRE(read.has_value());
    CHECK(read->replay == noise);
    CHECK(save::to_original_save(*read, "s.omsave").has_value());
}

// An original save is imported, then the player chooses fixes: the recording must name them, or the game played again
// with other rules is told as different.
TEST_CASE("replay: the rules chosen after an import stand in the recording (#977)", "[app][replay]") {
    auto parsed = save::parse_save(test::loadable_galaxy_save_bytes(), "s.gam");
    REQUIRE(parsed.has_value());
    app::Session s;
    s.rules = load_rules();
    s.save = std::make_shared<const save::SaveFile>(std::move(*parsed));
    s.comforts = ComfortFeatures{};
    s.game_mode = save::SidecarMode::modern;
    s.replay.load(s, {});
    REQUIRE(s.replay.recording());
    CHECK(recorded_rules(s).empty());
    const std::vector<std::string> chosen{"fix.design.tech_of_player_zero"};
    REQUIRE(app::store_import_rules(s, chosen));
    REQUIRE(s.replay.recording());
    CHECK(recorded_rules(s) == chosen);
    CHECK(s.replay.record()->entries.empty());
    s.comforts = ComfortFeatures::none();  // the switch is off: still nothing is recorded
    REQUIRE(app::store_import_rules(s, {}));
    CHECK_FALSE(s.replay.recording());
}

TEST_CASE("replay: nothing is recorded with the switch off or in Classic", "[app][replay]") {
    app::Session s;
    s.comforts = ComfortFeatures::none();
    s.replay.catch_up(s);
    CHECK_FALSE(s.replay.recording());
    CHECK(s.replay.encode(s, save::SaveFile{}).empty());
}

TEST_CASE("replay: with the switch off a recording that the save brought goes on, unseen (#989)", "[app][replay]") {
    auto parsed = save::parse_save(test::loadable_galaxy_save_bytes(), "s.gam");
    REQUIRE(parsed.has_value());
    app::Session s;
    s.rules = load_rules();
    s.save = std::make_shared<const save::SaveFile>(std::move(*parsed));
    s.comforts = ComfortFeatures{};
    s.game_mode = save::SidecarMode::modern;
    s.replay.load(s, {});
    REQUIRE(s.replay.recording());
    const app::ReplayBytes brought = s.replay.encode(s, *s.save);
    REQUIRE_FALSE(brought.empty());

    s.comforts = ComfortFeatures::none();  // the same game in the Classic program
    s.replay.load(s, brought);
    REQUIRE(s.replay.recording());
    CHECK(s.replay.encode(s, *s.save) == brought);
    // Something happens in the game: the recording has it, and its end is the game as it is now.
    save::SaveFile next = *s.save;
    next.header.rng_seed += 1;
    next.players[0].treasury_bc += 5;
    s.save = std::make_shared<const save::SaveFile>(std::move(next));
    s.replay.catch_up(s);
    const auto kept = app::parse_replay(s.replay.encode(s, *s.save));
    REQUIRE(kept.has_value());
    CHECK(kept->record.entries.size() == 1);
    CHECK(kept->end == app::replay_digest(app::replay_image(*s.save)));
    // The job values as well (#1028): without them it could not be played again.
    s.replay.jobs(s, {}, false, {});
    const auto with_jobs = app::parse_replay(s.replay.encode(s, *s.save));
    REQUIRE(with_jobs.has_value());
    REQUIRE(with_jobs->record.entries.size() == 2);
    CHECK(with_jobs->record.entries.back().kind == app::ReplayEntry::Kind::jobs);
    // One that cannot be used begins no other.
    for (const app::ReplayBytes& bytes : {app::ReplayBytes{}, app::ReplayBytes(100, 0xFF)}) {
        s.replay.load(s, bytes);
        CHECK_FALSE(s.replay.recording());
    }
}

TEST_CASE("replay: an order longer than a recording takes is recorded as what it left (#1332)", "[app][replay]") {
    auto parsed = save::parse_save(test::loadable_galaxy_save_bytes(), "s.gam");
    REQUIRE(parsed.has_value());
    app::Session s;
    s.rules = load_rules();
    s.save = std::make_shared<const save::SaveFile>(std::move(*parsed));
    s.comforts = ComfortFeatures{};
    s.game_mode = save::SidecarMode::modern;
    s.replay.load(s, {});
    REQUIRE(s.replay.recording());
    sim::SetBuildQueue queue;
    for (std::uint16_t ship = 0; ship < 100; ++ship) {
        sim::DesignRecordBytes bytes{};
        queue.refits.push_back({.ship = ship, .design = std::nullopt, .kept = bytes});
    }
    const sim::Command order{.player = 0, .order = queue};
    REQUIRE(sim::to_text(order).size() > sim::kMostOrderText);
    // The game goes on as after an order: the save is another one, then the recorder hears of the order.
    save::SaveFile next = *s.save;
    next.players[0].treasury_bc += 5;
    s.save = std::make_shared<const save::SaveFile>(std::move(next));
    s.replay.ordered(s, order);
    const auto kept = app::parse_replay(s.replay.encode(s, *s.save));
    REQUIRE(kept.has_value());  // an order of that length would be called damage
    REQUIRE(kept->record.entries.size() == 1);
    CHECK(kept->record.entries.front().kind != app::ReplayEntry::Kind::order);
    CHECK(kept->end == app::replay_digest(app::replay_image(*s.save)));
}

TEST_CASE("message log: only the player's own number cuts what a save brought (#989)", "[app][log]") {
    app::Session s;
    s.comforts = ComfortFeatures{};
    s.comforts.log_keep = 300;
    CHECK(app::message_limit(s, 1500) == 300);
    CHECK(app::message_limit(s, 10) == 300);
    s.comforts = ComfortFeatures::none();
    CHECK(app::message_limit(s, 1500) == 1500);
    CHECK(app::message_limit(s, 10) == static_cast<std::size_t>(kLogKeepDefault));
}

TEST_CASE("replay: a played game is played again byte for byte (needs MOO2_SAVE_DIR)", "[app][replay][data]") {
    const std::string saves = content::environment_variable("MOO2_SAVE_DIR");
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    if (saves.empty() || data.empty()) {
        SKIP("MOO2_SAVE_DIR or MOO2_LBX_DIR is not set");
    }
    const auto rules = load_rules();
    const fs::path work = test::unique_root("openmoo2-replay-test");  // two runs at the same time (#1167)
    fs::create_directories(work);
    int played = 0;
    int with_jobs = 0;
    int number = 0;
    int imported = 0;
    for (const fs::directory_entry& entry : fs::directory_iterator(content::from_utf8(saves))) {
        if (number++ % 20 != 0) {
            continue;
        }
        const fs::path copy = work / entry.path().filename();
        fs::copy_file(entry.path(), copy, fs::copy_options::overwrite_existing);
        app::Options options;
        options.load = content::to_utf8(copy);
        options.data_dir = data;
        app::Session s;
        s.rules = rules;
        s.program_mode = save::SidecarMode::modern;
        s.comforts = ComfortFeatures{};
        auto map = app::open_galaxy_map(options, s);
        if (!map || s.game_mode != save::SidecarMode::modern || !s.replay.recording()) {
            continue;  // no save, or a game that opens as Classic
        }
        INFO(options.load);
        // Every second one gets repairs in the window after the import (#977), the others the preset "None": played
        // again with other rules it is another game.
        const std::vector<std::string> chosen =
            imported++ % 2 == 0 ? std::vector<std::string>{"fix.design.tech_of_player_zero", "fix.economy.job_memory",
                                                           "fix.research.ai_quirks", "fix.turn.economy_step_first"}
                                : std::vector<std::string>{};
        REQUIRE(app::store_import_rules(s, chosen));
        std::vector<std::string> recorded = chosen;
        recorded.emplace_back(sim::kOriginalWays);  // a game taken over says which way it goes (#1818)
        CHECK(recorded_rules(s) == recorded);
        std::vector<std::string> states;  // the game after every turn
        const auto state = [&] {
            const app::ReplayBytes image = app::replay_image(*s.save);
            return to_hex(app::replay_digest(image));
        };
        states.push_back(state());
        bool ran = true;
        // Two own colonies: the player looks at their build screens, which changes the remembered job values without an
        // order, and sells a building in the first one (#1028).
        std::vector<std::uint16_t> own;
        for (std::size_t c = 0; c < s.save->colonies.size() && own.size() < 2; ++c) {
            if (s.save->colonies[c].owner == s.viewer && s.save->colonies[c].population > 1) {
                own.push_back(static_cast<std::uint16_t>(c));
            }
        }
        for (std::uint8_t turn = 0; turn < 4 && ran; ++turn) {
            for (const std::uint16_t colony : own) {
                (void)app::open_build_screen(s, colony);
            }
            for (std::uint8_t building = 1; building < 48 && !own.empty(); ++building) {
                if (app::issue_command(s, {.player = static_cast<sim::PlayerId>(s.viewer),
                                           .order = sim::SellBuilding{.colony = own.front(), .building = building}})
                        .ok()) {
                    break;
                }
            }
            (void)app::issue_command(s, {.player = static_cast<sim::PlayerId>(s.viewer),
                                         .order = sim::SetTaxRate{.percent = static_cast<std::uint8_t>(10 * turn)}});
            ran = app::end_turn(s).empty();
            if (ran) {
                states.push_back(state());
            }
        }
        if (states.size() < 2) {
            continue;
        }
        ++played;
        const auto& steps = s.replay.record()->entries;
        with_jobs += std::ranges::count(steps, app::ReplayEntry::Kind::jobs, &app::ReplayEntry::kind) > 0 ? 1 : 0;
        const app::ReplayBytes final_image = app::replay_image(*s.save);
        const auto before = s.save;
        auto player = app::ReplayPlayer::open(s);
        REQUIRE(player.has_value());
        app::ReplayPlayer& p = **player;
        CHECK(p.turns() == states.size());
        for (std::size_t turn = 1; turn < states.size(); ++turn) {
            CHECK(p.next_turn());
            CHECK(p.problem().empty());
        }
        while (p.step()) {
        }
        CHECK(p.at_end());
        CHECK(app::replay_image(*p.session().save) == final_image);
        CHECK(p.go_to(1));
        CHECK(p.turn() == 1);
        CHECK(p.go_to(states.size() - 1));
        CHECK(p.problem().empty());
        CHECK(s.save == before);  // watching changes nothing in the running game
        CHECK(app::replay_image(*s.save) == final_image);

        // The screen: its bar stands at the bottom of every canvas and its buttons are hit there.
        auto screen = app::ReplayScreen::open(s);
        REQUIRE(screen.has_value());
        const render::Rect low = (*screen)->button(app::ReplayButton::forward);
        CHECK((*screen)->button(app::ReplayButton::play).y == 451);
        for (const render::Size canvas : {render::Size{640, 480}, {960, 540}, {840, 525}, {1280, 720}}) {
            (*screen)->set_canvas(canvas);
            const render::Rect now = (*screen)->button(app::ReplayButton::forward);
            CHECK(now.y == low.y + canvas.h - 480);
            // The bar covers nothing of the map but its bar of buttons and the TURN button (#1894).
            const auto places = ui::ReplayBarPlaces::for_map(ui::MapLayout::for_canvas(canvas));
            const render::ClipRect window = ui::MapLayout::for_canvas(canvas).area();
            ui::Surface alone;
            ui::Surface with_bar;
            alone.set_size(canvas);
            with_bar.set_size(canvas);
            REQUIRE((*screen)->map() != nullptr);
            (*screen)->map()->draw(alone);
            (*screen)->draw(with_bar);
            int covered = 0;
            int in_bar = 0;
            for (std::int32_t y = 0; y < canvas.h; ++y) {
                for (std::int32_t x = 0; x < canvas.w; ++x) {
                    const render::Point at{x, y};
                    const bool sky = x >= window.x1 && x <= window.x2 && y >= window.y1 && y <= window.y2;  // it moves
                    if (!sky && alone.pixels().at(at) != with_bar.pixels().at(at)) {
                        ++(places.bar.contains(at) || places.turn.contains(at) ? in_bar : covered);
                    }
                }
            }
            CHECK(covered == 0);
            CHECK(in_bar > 1000);
            // Every word fits its button, in both languages.
            for (const Language language : {Language::english, Language::german}) {
                (*screen)->player().session().language = language;
                for (std::size_t i = 0; i < app::kReplayButtons; ++i) {
                    const auto button = static_cast<app::ReplayButton>(i);
                    const std::string word = ui::upper_utf8((*screen)->label(button));
                    const std::int32_t room = (*screen)->button(button).w - 10;
                    INFO(word << " in " << room);
                    CHECK(ui::can_letter(word));
                    CHECK(ui::fitted_word(word, ui::kMetalLetters, room).size.w <= room);
                }
            }
            (*screen)->player().go_to(0);
            for (const auto type : {ui::InputEvent::Type::mouse_down, ui::InputEvent::Type::mouse_up}) {
                ui::InputEvent e;
                e.type = type;
                e.pos = {now.x + now.w / 2, now.y + now.h / 2};
                (void)(*screen)->handle(e);
            }
            CHECK((*screen)->player().turn() == 1);
        }

        // A difference is told with the turn and the value.
        app::ReplayRecord wrong = *s.replay.record();
        for (app::ReplayEntry& e : wrong.entries) {
            if (e.kind == app::ReplayEntry::Kind::turn) {
                e.rng += 1;
                e.after[0] = static_cast<std::uint8_t>(e.after[0] ^ 1U);
                break;
            }
        }
        auto differs = app::ReplayPlayer::open(s, wrong);
        REQUIRE(differs.has_value());
        CHECK_FALSE((*differs)->go_to(2));
        CHECK_FALSE((*differs)->problem().empty());
        // A recording of an older program does not say which switches it did not have; it is played with what that
        // program did, and comes out the same (#1030).
        app::ReplayRecord old = *s.replay.record();
        // The line of the original's way says how this game calculates, not what a program knew: it stays (#1820).
        std::erase_if(old.options, [](const std::string& o) { return o.starts_with('-') && o != sim::kOriginalWays; });
        CHECK(old.options.size() < s.replay.record()->options.size());
        auto older = app::ReplayPlayer::open(s, old);
        REQUIRE(older.has_value());
        CHECK((*older)->go_to(states.size() - 1));
        CHECK((*older)->problem().empty());
        CHECK(app::rule_option_on((*older)->session(), "fix.ui.lone_repeat"));
        CHECK_FALSE(app::rule_option_on(p.session(), "fix.ui.lone_repeat"));
        old = *s.replay.record();
        old.version = "0.0.0";
        CHECK_FALSE(app::ReplayPlayer::open(s, old).has_value());
        old = *s.replay.record();
        old.rules_hash += "x";
        CHECK_FALSE(app::ReplayPlayer::open(s, old).has_value());

        // The recording goes into the Remake save and continues after loading it.
        const app::ReplayBytes bytes = s.replay.encode(s, *s.save);
        app::ReplayRecorder again;
        again.load(s, bytes);
        CHECK(again.record()->entries.size() == s.replay.record()->entries.size());
    }
    fs::remove_all(work);
    CHECK(played >= 2);
    CHECK(imported >= 2);
    CHECK(with_jobs >= 2);
}

// Not part of a normal run (hidden tag): how large the recording of a long game gets and what it costs, for the numbers
// in docs/design/replay.md. MOO2_LBX_DIR, OPENMOO2_REPLAY_PERF_SAVE (a game on a large map); turns:
// OPENMOO2_REPLAY_PERF_TURNS (150).
TEST_CASE("replay: size and time of a long game", "[.replay-perf]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    const std::string save = content::environment_variable("OPENMOO2_REPLAY_PERF_SAVE");
    if (data.empty() || save.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_REPLAY_PERF_SAVE is not set");
    }
    const std::string turns_text = content::environment_variable("OPENMOO2_REPLAY_PERF_TURNS");
    const int turns = turns_text.empty() ? 150 : std::stoi(turns_text);
    app::Options options;
    options.load = save;
    options.data_dir = data;
    app::Session s;
    s.rules = load_rules();
    s.program_mode = save::SidecarMode::modern;
    s.comforts = ComfortFeatures{};
    REQUIRE(app::open_galaxy_map(options, s));
    REQUIRE(s.replay.recording());
    const auto ms = [](auto&& work) {
        const auto from = std::chrono::steady_clock::now();
        work();
        return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count();
    };
    int played = 0;
    double turn_ms = 0;
    std::size_t patch_total = 0;  // what the turns would cost if each were kept as it was (a turn with battles is)
    std::size_t patch_most = 0;
    app::ReplayBytes before = app::replay_image(*s.save);
    for (; played < turns && !s.game_end; ++played) {
        std::string error;
        turn_ms += ms([&] { error = app::end_turn(s); });
        if (!error.empty()) {
            break;
        }
        s.pending_reports.clear();
        s.pending_news.clear();
        const app::ReplayBytes after = app::replay_image(*s.save);
        const std::size_t patch = app::replay_patch(before, after).size();
        patch_total += patch;
        patch_most = std::max(patch_most, patch);
        before = after;
    }
    REQUIRE(played > 0);
    app::ReplayBytes record;
    const double encode_ms = ms([&] {
                                 for (int i = 0; i < 10; ++i) {
                                     record = s.replay.encode(s, *s.save);
                                 }
                             }) /
                             10;
    app::ReplayRecorder again;
    const double load_ms = ms([&] {
                               for (int i = 0; i < 10; ++i) {
                                   again.load(s, record);
                               }
                           }) /
                           10;
    std::unique_ptr<app::ReplayPlayer> player;
    const double open_ms = ms([&] { player = std::move(*app::ReplayPlayer::open(s)); });
    const double all_ms = ms([&] { REQUIRE(player->go_to(player->turns() - 1)); });
    const double back_ms = ms([&] { REQUIRE(player->go_to(player->turns() - 11)); });
    WARN("stars " << s.save->stars.size() << ", turns " << played << ", entries " << s.replay.record()->entries.size()
                  << ", image " << before.size() << " bytes, recording " << record.size() << " bytes, encode "
                  << encode_ms << " ms, load " << load_ms << " ms, turn " << turn_ms / played << " ms, open " << open_ms
                  << " ms, play all " << all_ms << " ms, back 10 turns " << back_ms << " ms; patch per turn mean "
                  << patch_total / static_cast<std::size_t>(played) << " most " << patch_most);
}
