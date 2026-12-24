// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The notice about older English texts comes once, when a game in English starts, wherever and in whatever language the
// data was imported (#633). Made-up copies and editions (older_copy_fixture.hpp).
#include "openmoo2/app/texts_notice.hpp"

#include <catch2/catch_test_macros.hpp>
#include <filesystem>

#include "../content/older_copy_fixture.hpp"
#include "openmoo2/content/importer.hpp"
#include "openmoo2/content/warnings.hpp"

namespace fs = std::filesystem;
namespace app = openmoo2::app;
namespace c = openmoo2::content;
namespace o = openmoo2::test::older;
using openmoo2::Language;

namespace {

// A data folder imported from the made-up 1.30 disc: German texts, English ones of 1.30.
fs::path imported(const std::string& name) {
    const fs::path root = o::scratch(name);
    o::make_folder(root / "game", o::cd_130());
    c::ImportOptions options;
    options.source = root / "game";
    options.data_dir = root / "data";
    options.scratch_dir = root / "scratch";
    (void)c::import_data(options, o::table());
    return root / "data";
}

// What the program does at its start: ask, show, then remember.
bool start_shows(const fs::path& data, bool classic, Language played) {
    if (!app::game_start_texts_notice(data, classic, played)) {
        return false;
    }
    CHECK(c::take_classic_texts_warning(data, c::UiLanguage::en).has_value());
    return true;
}

}  // namespace

TEST_CASE("texts notice: imported in German, it comes at the first start in English", "[app][import][classic]") {
    const fs::path data = imported("notice-german-first");
    CHECK_FALSE(c::take_classic_texts_warning(data, c::UiLanguage::de).has_value());  // the import screen
    CHECK_FALSE(start_shows(data, true, Language::german));
    CHECK_FALSE(start_shows(data, false, Language::english));  // the Remake says nothing
    CHECK(start_shows(data, true, Language::english));
    CHECK_FALSE(start_shows(data, true, Language::english));
}

TEST_CASE("texts notice: said by the import screen in English, never again at a start", "[app][import][classic]") {
    const fs::path data = imported("notice-screen-first");
    CHECK(c::take_classic_texts_warning(data, c::UiLanguage::en).has_value());
    CHECK_FALSE(start_shows(data, true, Language::english));
}

TEST_CASE("texts notice: the tool only reports it, the game still says it once", "[app][import][classic]") {
    const fs::path data = imported("notice-tool");
    CHECK(c::peek_classic_texts_warning(data, c::UiLanguage::en).has_value());
    CHECK(c::peek_classic_texts_warning(data, c::UiLanguage::en).has_value());
    CHECK(start_shows(data, true, Language::english));
    CHECK_FALSE(start_shows(data, true, Language::english));
    CHECK_FALSE(c::peek_classic_texts_warning(data, c::UiLanguage::en).has_value());
}

TEST_CASE("texts notice: a player who only plays in German never sees it", "[app][import][classic]") {
    const fs::path data = imported("notice-german-only");
    CHECK_FALSE(c::peek_classic_texts_warning(data, c::UiLanguage::de).has_value());
    CHECK_FALSE(c::take_classic_texts_warning(data, c::UiLanguage::de).has_value());
    for (int start = 0; start < 3; ++start) {
        CHECK_FALSE(start_shows(data, true, Language::german));
    }
    CHECK(app::game_start_texts_notice(data, true, Language::english).has_value());  // still pending
}
