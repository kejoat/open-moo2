// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Watching a recorded game again (#300): the recording, and a whole game played again byte for byte (needs the
// player's own data and saves: MOO2_LBX_DIR, MOO2_SAVE_DIR).
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "openmoo2/app/app.hpp"
#include "openmoo2/app/replay_player.hpp"
#include "openmoo2/app/replay_record.hpp"
#include "openmoo2/app/replay_screen.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

std::shared_ptr<const content::GameRules> load_rules() {
    auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    return std::make_shared<const content::GameRules>(std::move(*rules));
}

app::ReplayRecord sample_record() {
    app::ReplayRecord r;
    r.version = "1.2.3";
    r.rules_hash = "abc";
    r.language = 1;
    r.options = {"fix.one"};
    r.planet_slots = 360;
    r.star_slots = 72;
    r.image_size = 16;
    r.start = app::replay_patch(app::ReplayBytes(16, 0), app::ReplayBytes(16, 7));
    r.entries.push_back({.kind = app::ReplayEntry::Kind::order, .stardate = 35000, .rng = 5, .data = {'a'}});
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
    REQUIRE(read->record.entries.size() == 2);
    CHECK(read->record.entries[1].options == 0x1FFF);
    CHECK(read->record.entries[1].council_winner == -1);
    CHECK(read->record.entries[1].over);
    CHECK(read->record.entries[1].invader_prices == "x");
    for (std::size_t n = 0; n < bytes.size(); ++n) {
        CHECK_FALSE(app::parse_replay(std::span(bytes).first(n)).has_value());
    }
}

TEST_CASE("replay: nothing is recorded with the switch off or in Classic", "[app][replay]") {
    app::Session s;
    s.comforts = ComfortFeatures::none();
    s.replay.catch_up(s);
    CHECK_FALSE(s.replay.recording());
    CHECK(s.replay.encode(s).empty());
}

TEST_CASE("replay: a played game is played again byte for byte (needs MOO2_SAVE_DIR)", "[app][replay][data]") {
    const std::string saves = content::environment_variable("MOO2_SAVE_DIR");
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    if (saves.empty() || data.empty()) {
        SKIP("MOO2_SAVE_DIR or MOO2_LBX_DIR is not set");
    }
    const auto rules = load_rules();
    const fs::path work = fs::temp_directory_path() / "openmoo2-replay-test";
    fs::create_directories(work);
    int played = 0;
    int number = 0;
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
        std::vector<std::string> states;  // the game after every turn
        const auto state = [&] {
            const app::ReplayBytes image = app::replay_image(*s.save);
            return to_hex(app::replay_digest(image));
        };
        states.push_back(state());
        bool ran = true;
        for (std::uint8_t turn = 0; turn < 4 && ran; ++turn) {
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
        app::ReplayRecord old = *s.replay.record();
        old.version = "0.0.0";
        CHECK_FALSE(app::ReplayPlayer::open(s, old).has_value());
        old = *s.replay.record();
        old.rules_hash += "x";
        CHECK_FALSE(app::ReplayPlayer::open(s, old).has_value());

        // The recording goes into the Remake save and continues after loading it.
        const app::ReplayBytes bytes = s.replay.encode(s);
        app::ReplayRecorder again;
        again.load(s, bytes);
        CHECK(again.record()->entries.size() == s.replay.record()->entries.size());
    }
    fs::remove_all(work);
    CHECK(played >= 2);
}
