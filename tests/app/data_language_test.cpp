// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The language of the remake's own windows follows the game data until the player chose one (issue #235);
// synthetic folders, no game data.
#include <catch2/catch_test_macros.hpp>
#include <fstream>

#include "../test_tmp.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/ui/access.hpp"

using namespace openmoo2;

namespace {

// The language the program takes when only this text archive exists.
Language language_with(const char* archive, bool chosen, Language before) {
    const auto dir = test::unique_root(std::string{"data-language-"} + archive);
    std::filesystem::create_directories(dir);
    std::ofstream(dir / archive) << "x";
    app::Session session;
    session.files = std::make_unique<content::DataFiles>(dir);
    session.language = before;
    session.language_chosen = chosen;
    app::open_assets(session);
    CHECK(ui::access_language() == session.language);  // the colour signs' words as well (#522)
    return session.language;
}

}  // namespace

TEST_CASE("app: without a choice the own windows speak the language of the data", "[app][settings]") {
    CHECK(language_with("ESTRGERM.LBX", false, Language::english) == Language::german);
    CHECK(language_with("ESTRINGS.LBX", false, Language::german) == Language::english);
    CHECK(language_with("ESTRFREN.LBX", false, Language::english) == Language::english);  // no French texts yet
    // A choice in the settings file, on the settings screen or with --language always wins.
    CHECK(language_with("ESTRGERM.LBX", true, Language::english) == Language::english);
    CHECK(language_with("ESTRINGS.LBX", true, Language::german) == Language::german);
}
