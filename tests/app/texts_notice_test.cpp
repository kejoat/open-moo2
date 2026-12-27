// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The notice about older English texts comes once, when a game in English starts, wherever and in whatever language the
// data was imported (#633). Made-up copies and editions (older_copy_fixture.hpp).
#include "openmoo2/app/texts_notice.hpp"

#include <catch2/catch_test_macros.hpp>
#include <filesystem>

#include "../content/older_copy_fixture.hpp"
#include "openmoo2/content/data_language.hpp"
#include "openmoo2/content/importer.hpp"
#include "openmoo2/content/warnings.hpp"
#include "openmoo2/core/config_file.hpp"

namespace fs = std::filesystem;
namespace app = openmoo2::app;
namespace c = openmoo2::content;
namespace o = openmoo2::test::older;
using openmoo2::DataLanguage;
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
bool start_shows(const fs::path& data, bool classic, DataLanguage played) {
    if (!app::game_start_texts_notice(data, classic, played, Language::english)) {
        return false;
    }
    CHECK(c::take_classic_texts_warning(data, c::UiLanguage::en).has_value());
    return true;
}

}  // namespace

TEST_CASE("texts notice: imported in German, it comes at the first start in English", "[app][import][classic]") {
    const fs::path data = imported("notice-german-first");
    CHECK_FALSE(c::take_classic_texts_warning(data, c::UiLanguage::de).has_value());  // the import screen
    CHECK_FALSE(start_shows(data, true, DataLanguage::german));
    CHECK_FALSE(start_shows(data, false, DataLanguage::english));  // the Remake says nothing
    CHECK(start_shows(data, true, DataLanguage::english));
    CHECK_FALSE(start_shows(data, true, DataLanguage::english));
}

TEST_CASE("texts notice: said by the import screen in English, never again at a start", "[app][import][classic]") {
    const fs::path data = imported("notice-screen-first");
    CHECK(c::take_classic_texts_warning(data, c::UiLanguage::en).has_value());
    CHECK_FALSE(start_shows(data, true, DataLanguage::english));
}

TEST_CASE("texts notice: the tool only reports it, the game still says it once", "[app][import][classic]") {
    const fs::path data = imported("notice-tool");
    CHECK(c::peek_classic_texts_warning(data, c::UiLanguage::en).has_value());
    CHECK(c::peek_classic_texts_warning(data, c::UiLanguage::en).has_value());
    CHECK(start_shows(data, true, DataLanguage::english));
    CHECK_FALSE(start_shows(data, true, DataLanguage::english));
    CHECK_FALSE(c::peek_classic_texts_warning(data, c::UiLanguage::en).has_value());
}

TEST_CASE("texts notice: a player who only plays in German never sees it", "[app][import][classic]") {
    const fs::path data = imported("notice-german-only");
    CHECK_FALSE(c::peek_classic_texts_warning(data, c::UiLanguage::de).has_value());
    CHECK_FALSE(c::take_classic_texts_warning(data, c::UiLanguage::de).has_value());
    for (int start = 0; start < 3; ++start) {
        CHECK_FALSE(start_shows(data, true, DataLanguage::german));
    }
    CHECK(app::game_start_texts_notice(data, true, DataLanguage::english, Language::english).has_value());  // pending
}

TEST_CASE("texts notice: a game in another language than English never needs it (#1565)", "[app][import][classic]") {
    const fs::path data = imported("notice-french");
    for (const DataLanguage played :
         {DataLanguage::german, DataLanguage::french, DataLanguage::spanish, DataLanguage::italian}) {
        CHECK_FALSE(start_shows(data, true, played));
        CHECK_FALSE(c::take_classic_texts_warning(data, c::UiLanguage::en, played).has_value());
    }
    CHECK(start_shows(data, true, DataLanguage::english));  // nothing was marked as shown
}

TEST_CASE("texts notice: who gets another language without having chosen is told once (#1588)",
          "[app][classic][language]") {
    const fs::path root = o::scratch("notice-changed");
    const auto folder = [&root](const std::string& name, std::initializer_list<DataLanguage> languages,
                                const std::string& starts_in) {
        for (const DataLanguage language : languages) {
            const c::LanguageFiles& f = c::language_files(language);
            for (const std::string_view file :
                 {f.e_strings, f.fonts, f.h_strings, f.others[0], f.others[1], f.others[2]}) {
                o::write_file(root / name / file, "x");
            }
        }
        o::write_file(root / name / "LANGUAGE.INI", starts_in);
        return c::DataFiles(root / name);
    };
    const auto notice = [](const c::DataFiles& files, bool classic = false, Language words = Language::english) {
        return app::changed_texts_notice(files, DataLanguage::automatic, classic, words).value_or("");
    };
    const auto all = {DataLanguage::english, DataLanguage::german, DataLanguage::french, DataLanguage::spanish,
                      DataLanguage::italian};
    const c::DataFiles french = folder("french", all, "2");
    const std::string text = notice(french);
    CHECK(text.find("now in French instead of German") != std::string::npos);
    CHECK(text.find("original") != std::string::npos);
    CHECK(text.find("F10") != std::string::npos);
    CHECK(notice(french, true).find("--import-screen") != std::string::npos);  // Classic has no page of ours
    CHECK(notice(french, false, Language::german).find("Französisch statt auf Deutsch") != std::string::npos);
    // English data with German files added by hand.
    CHECK(notice(folder("added", {DataLanguage::english, DataLanguage::german}, "0")).find("in English instead") !=
          std::string::npos);
    // A German edition, English data alone, and whoever has chosen: nothing.
    CHECK(notice(folder("german", all, "1")).empty());
    CHECK(notice(folder("english", {DataLanguage::english}, "0")).empty());
    c::DataFiles chosen = folder("chosen", all, "2");
    chosen.choose_language(DataLanguage::spanish);
    CHECK_FALSE(app::changed_texts_notice(chosen, DataLanguage::spanish, false, Language::english));
}

TEST_CASE("texts notice: a settings file from before the choice does not know of it, a new player's does (#1588)",
          "[app][settings][language]") {
    CHECK_FALSE(openmoo2::parse_comfort_settings("music_volume = 30\n").settings.data_language_told);
    CHECK(openmoo2::default_comfort_settings().data_language_told);
    openmoo2::ComfortSettings told = openmoo2::silent_file_config().comfort;
    told.data_language_told = true;
    CHECK(openmoo2::parse_comfort_settings(openmoo2::format_comfort_settings(told)).settings.data_language_told);
}
