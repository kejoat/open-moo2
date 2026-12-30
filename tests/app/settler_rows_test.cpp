// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The lines about colonists on their way speak the language of the messages above them, that of the game data, whatever
// the program speaks (#2494): in the window after a turn and on the information screen. Made-up data; the test over
// the player's own data needs MOO2_LBX_DIR.
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "openmoo2/app/turn_reports.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/save/seats.hpp"
#include "openmoo2/ui/info_screen.hpp"
#include "openmoo2/ui/turn_summary_screen.hpp"
#include "two_tables.hpp"

namespace {

// A game whose first empire has two colonists on their way to planet 0, there in two turns.
save::SaveFile game_with_settlers() {
    constexpr int kCount = 0x40, kList = 0x42;
    save::SaveFile game = two_tables::game_of(2);
    sim::TurnState state = two_tables::state_of(game);
    state.players.w16(0, kCount, 2);
    for (int k = 0; k < 2; ++k) {
        state.players.w32(0, kList + 4 * k, 2U << 20);  // planet 0 in bits 8 to 15, the turns above them
    }
    const auto error = save::apply_turn_state(game, state);
    REQUIRE_FALSE(error);
    return game;
}

// Whether a line about the two colonists is in this language.
bool speaks(const std::string& line, Language language) {
    return line.starts_with(language == Language::german ? "2 Kolonisten erreichen " : "2 colonists reach ");
}

}  // namespace

TEST_CASE("settlers' lines: the language of the game data, not that of the program (#2494)", "[app][messages]") {
    const fs::path data = test::make_galaxy_data("openmoo2-settler-rows");
    // The two files by which the program knows German data.
    test::write_galaxy_file(data / "ESTRGERM.LBX", test::make_lbx({test::make_table(1, 4, "x")}));
    fs::copy_file(data / "HESTRNGS.LBX", data / "HGSTRNGS.LBX", fs::copy_options::overwrite_existing);
    for (const DataLanguage texts : {DataLanguage::english, DataLanguage::german}) {
        const auto s = two_tables::program(data, game_with_settlers());
        s->data_language = texts;
        s->files = app::open_data_files(*s, data);
        app::open_assets(*s);
        s->viewer = 0;
        s->comforts.settlers = true;
        REQUIRE(s->assets->language() == static_cast<unsigned>(texts));
        for (const Language program : {Language::english, Language::german}) {
            CAPTURE(static_cast<int>(texts), static_cast<int>(program));
            s->language = program;
            const auto rows = app::settler_rows(*s, two_tables::state_of(*s->save));
            REQUIRE(rows.size() == 1);
            CAPTURE(rows[0].text);
            CHECK(speaks(rows[0].text, texts == DataLanguage::german ? Language::german : Language::english));
        }
        s->comforts.settlers = false;  // as always in Classic
        CHECK(app::settler_rows(*s, two_tables::state_of(*s->save)).empty());
    }
}

TEST_CASE("settlers' lines: both windows in the language of the player's data (#2494, needs MOO2_LBX_DIR)",
          "[app][messages][data]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    if (data.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const auto s = two_tables::program(content::from_utf8(data), game_with_settlers());
    s->viewer = 0;
    s->comforts.settlers = true;
    const Language texts = s->assets->language() == 1 ? Language::german : Language::english;
    for (const Language program : {Language::english, Language::german}) {
        CAPTURE(static_cast<int>(texts), static_cast<int>(program));
        s->language = program;
        const auto info = app::open_info_screen(*s, static_cast<int>(ui::InfoPage::summary));
        INFO((info ? std::string{} : info.error()));
        REQUIRE(info);
        const auto& lines = dynamic_cast<const ui::InfoScreen&>(**info).art().summary.messages;
        REQUIRE_FALSE(lines.empty());
        CAPTURE(lines.back().text);
        CHECK(speaks(lines.back().text, texts));
        s->pending_summary = true;
        const ui::Transition window = app::next_turn_summary(*s);
        REQUIRE(window.kind == ui::Transition::Kind::push);
        const auto& rows = dynamic_cast<const ui::TurnSummaryScreen&>(*window.next).rows();
        REQUIRE_FALSE(rows.empty());
        CAPTURE(rows.back());
        CHECK(speaks(rows.back(), texts));
    }
}
