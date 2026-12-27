// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The read-only game end to end with synthetic data (no game data): save + data folder -> galaxy map screen, and the
// program run headless with --load/--data/--snap.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <utility>

#include "../formats/text_builder.hpp"
#include "../save/synthetic_save.hpp"
#include "../ui/galaxy_fixture.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/new_game_data.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/ui/surface.hpp"

using namespace openmoo2;

namespace {

// Options that open a synthetic save on the galaxy map.
app::Options galaxy_options(const std::string& name) {
    const auto data = test::make_galaxy_data(name + "-data");
    const auto save = data / "SAVE1.GAM";
    test::write_galaxy_file(save, test::loadable_galaxy_save_bytes());
    app::Options o;
    o.load = save.string();
    o.data_dir = data.string();
    // The tables of these sources: a program in a build folder elsewhere would find those of another checkout.
    o.rules_dir = (std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules").string();
    return o;
}

}  // namespace

TEST_CASE("session: a save opens as the galaxy map showing the whole galaxy", "[app][galaxy]") {
    const app::Options o = galaxy_options("openmoo2-session");
    app::Session session;
    auto screen = app::open_galaxy_map(o, session);
    REQUIRE(screen);
    CHECK((*screen)->name() == "galaxy-map");
    ui::Surface s;
    (*screen)->draw(s);
    // star 0 of the synthetic save: (40, 30), class 0, size 0, step 1 -> sprite 1 (5 wide, colour 101), centre (47, 41)
    CHECK(s.pixels().at({47, 41}) == 101);
    // the nebula (99, 132), kind 6, step 1: top-left (87, 109)
    CHECK(s.pixels().at({87, 109}) == 50 + 24 + 1);
}

TEST_CASE("session: a save of the original that was zoomed in starts with the whole galaxy (#1150)", "[app][galaxy]") {
    const app::Options o = galaxy_options("openmoo2-session-zoom");
    for (const auto mode : {save::SidecarMode::classic, save::SidecarMode::modern}) {
        CAPTURE(static_cast<int>(mode));
        app::Session session;
        session.game_mode = mode;
        session.program_mode = mode;
        REQUIRE(app::open_galaxy_map(o, session));
        const auto block = save::read_galaxy_block(*session.save, "loaded");
        REQUIRE(block);
        CHECK(block->whole_galaxy_scale == 15);
        CHECK(block->view_scale == 15);  // the file says 10
        CHECK(block->view_x == 0);
        CHECK(block->view_y == 0);
    }
}

TEST_CASE("session: the leaders of a loaded game have the titles of the data's language (#269)", "[app][galaxy]") {
    constexpr std::size_t kRecord = 59, kCount = 67, kTitle = 0x0F;
    const auto leader_file = [&](const std::string& title, char kind) {
        std::string records(kRecord * kCount, '\0');
        for (std::size_t r = 0; r < kCount; ++r) {
            records[r * kRecord] = 'N';
            records.replace(r * kRecord + kTitle, title.size(), title);
            records[r * kRecord + 0x23] = kind;
        }
        return test::make_lbx({test::make_table(kCount, kRecord, records)});
    };
    const app::Options o = galaxy_options("openmoo2-session-titles");
    const std::filesystem::path dir{o.data_dir};
    formats::Bytes game = test::loadable_galaxy_save_bytes();
    const std::size_t at = save::kStarGapOffset + 5 * kRecord;  // leader 5: an older, longer title and its name
    const std::string before = "OLD TITLE";
    game[at + kTitle + before.size()] = 0;
    game[at] = 'X';
    std::copy(before.begin(), before.end(), game.begin() + static_cast<std::ptrdiff_t>(at + kTitle));
    game[at + 0x23] = 7;
    test::write_galaxy_file(o.load, game);
    const auto title = [&](const app::Session& s) {
        const auto* p = reinterpret_cast<const char*>(  // NOLINT(cppcoreguidelines-pro-type-reinterpret-cast)
            s.save->star_gap.data() + 5 * kRecord);
        return std::string(p + kTitle);
    };
    {
        app::Session s;  // no leader file: the save's title stays
        REQUIRE(app::open_galaxy_map(o, s));
        CHECK(title(s) == before);
    }
    test::write_galaxy_file(dir / "HERODATA.LBX", leader_file("ENGLISH", 1));
    {
        app::Session s;
        REQUIRE(app::open_galaxy_map(o, s));
        CHECK(title(s) == "ENGLISH");
    }
    test::write_galaxy_file(dir / "ESTRGERM.LBX", test::make_lbx({test::make_table(1, 4, "x")}));
    std::filesystem::copy_file(dir / "HESTRNGS.LBX", dir / "HGSTRNGS.LBX");
    test::write_galaxy_file(dir / "HERODATG.LBX", leader_file("GERMAN", 0));
    app::Session s;
    s.data_language = DataLanguage::german;  // without a choice the language of the PC would decide between the two
    const auto map = app::open_galaxy_map(o, s);
    INFO((map ? std::string{} : map.error()));
    REQUIRE(map);
    CHECK(title(s) == "GERMAN");
    // Only the title changes, up to its end mark: the name, the byte behind the old title and the kind stay.
    CHECK(s.save->star_gap[5 * kRecord] == 'X');
    CHECK(s.save->star_gap[5 * kRecord + kTitle + 8] == 'E');
    CHECK(static_cast<int>(s.save->star_gap[5 * kRecord + 0x23]) == 7);
    // A new game takes the whole record of that file, the kind included; a language without its file is an error that
    // names it, not the English records in its place (#541).
    const auto german = content::load_leader_pool(*s.files, 1);
    const auto french = content::load_leader_pool(*s.files, 2);
    REQUIRE(german);
    REQUIRE_FALSE(french);
    CHECK(static_cast<int>((*german)[5][0x23]) == 0);
    CHECK(french.error().find("HERODATF.LBX") != std::string::npos);
}

TEST_CASE("session: errors name the save or the data folder", "[app][galaxy]") {
    app::Options o = galaxy_options("openmoo2-session-errors");
    app::Session s1;
    o.load += ".missing";
    auto missing = app::open_galaxy_map(o, s1);
    REQUIRE_FALSE(missing);
    CHECK(missing.error().find(".missing") != std::string::npos);

    app::Options o2 = galaxy_options("openmoo2-session-nodata");
    o2.data_dir = (std::filesystem::path(o2.data_dir) / "empty").string();
    std::filesystem::create_directories(o2.data_dir);
    app::Session s2;
    auto nodata = app::open_galaxy_map(o2, s2);
    REQUIRE_FALSE(nodata);
    CHECK(nodata.error().find("no *.LBX files") != std::string::npos);
}

TEST_CASE("program: headless run of a save writes the 640x480 screen", "[app][galaxy][platform]") {
    app::Options o = galaxy_options("openmoo2-run");
    o.headless = true;
    o.frames = 2;
    o.presentation = app::Presentation::modern;
    o.window_size = {1280, 960};
    o.snap = (std::filesystem::path(o.data_dir) / "shot.png").string();
    REQUIRE(app::run(o) == 0);
    std::ifstream in(o.snap, std::ios::binary);
    const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(in), {}};
    auto png = formats::decode_png(bytes);
    REQUIRE(png);
    CHECK(png->width == 640);
    CHECK(png->height == 480);
    // colour 101 of the synthetic palette (101 % 64, 202 % 64, 303 % 64) = (37, 10, 47), widened to 8 bits
    const std::size_t at = (41U * 640U + 47U) * 3U;
    CHECK(png->rgb[at] == formats::expand_6bit(37));
    CHECK(png->rgb[at + 1] == formats::expand_6bit(10));
    CHECK(png->rgb[at + 2] == formats::expand_6bit(47));
}

TEST_CASE("program: a broken save ends with exit code 1 before any window opens", "[app][galaxy]") {
    app::Options o = galaxy_options("openmoo2-run-bad");
    o.headless = true;
    o.frames = 1;
    o.load += ".missing";
    CHECK(app::run(o) == 1);
}

TEST_CASE("session: data of no known edition opens with a warning, not a refusal", "[app][galaxy][edition]") {
    // The check writes from its own thread while the map opens: room for all lines of both (#467).
    log::Config config;
    config.read_env = false;
    config.recent_capacity = 4096;
    REQUIRE(log::init(config));
    const app::Options o = galaxy_options("openmoo2-session-edition");
    app::Session session;
    REQUIRE(app::open_galaxy_map(o, session));
    session.finish_edition_check(true);
    bool warned = false;
    for (const std::string& line : log::recent_lines()) {
        warned = warned || line.find("does not match a known edition") != std::string::npos ||
                 line.find("cannot tell the edition") != std::string::npos;
    }
    CHECK(warned);
}

TEST_CASE("session: Classic starts no game with more than 8 empires and says why (#585)", "[app][newgame][wide]") {
    const app::NewGameChoices human{0, "Ruler", 0, std::nullopt};
    for (const auto& [language, words] : {std::pair<Language, std::string>{Language::english, "Classic has 8 empires"},
                                          {Language::german, "Classic hat h"}}) {
        app::Session session;
        session.language = language;
        session.game_mode = save::SidecarMode::classic;
        sim::NewGameSettings settings;
        settings.players = 9;
        const auto refused = app::start_new_game({}, session, settings, human);
        REQUIRE_FALSE(refused);
        CHECK(refused.error().starts_with(words));
        CHECK(session.data_notice.starts_with(words));  // the window over the screen
        // 8 empires get past this check: only the data is missing here.
        settings.players = 8;
        session.data_notice.clear();
        const auto eight = app::start_new_game({}, session, settings, human);
        REQUIRE_FALSE(eight);
        CHECK(eight.error().find("the data folder") != std::string::npos);
        CHECK(session.data_notice.empty());
    }
}
