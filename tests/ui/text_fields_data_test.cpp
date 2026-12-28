// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Every sign a text field of the Remake takes has a picture in the fonts its places use (#1459); needs MOO2_LBX_DIR.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <string>

#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/note_screens.hpp"
#include "openmoo2/ui/text_edit.hpp"

using namespace openmoo2;

TEST_CASE("text fields: every sign that is taken can be drawn (needs MOO2_LBX_DIR)", "[ui][native][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const auto languages = content::DataFiles(content::from_utf8(dir)).languages();
    REQUIRE_FALSE(languages.empty());
    for (const DataLanguage data : languages) {  // the French copy has all five (#2147)
        INFO(data_language_word(data).code);
        content::DataFiles files{content::from_utf8(dir)};
        files.choose_language(data);
        ui::Assets assets(files);
        const auto fonts = assets.fonts();
        REQUIRE(fonts);
        REQUIRE(assets.language() == static_cast<unsigned>(data));
        const auto names = ui::name_signs(data);
        const auto own = ui::own_signs(data);
        // Saves 2, ruler and star 3, ships and races 4; the windows of the Remake 2.
        const auto drawn = [&](std::size_t font, const std::string& codes) {
            const render::FontFace& face = (*fonts)->faces[font];
            return !codes.empty() && std::ranges::all_of(codes, [&](char c) {
                const auto code = static_cast<unsigned char>(c);
                return face.advance[code] > 0 && (c == ' ' || !face.glyphs[code].empty());
            });
        };
        for (std::uint32_t c = 0x20; c < 0x3000; ++c) {
            CAPTURE(c);
            if (const std::string sign = ui::text_sign(c, names); !sign.empty()) {
                for (const std::size_t font : {2U, 3U, 4U}) {
                    CAPTURE(font);
                    CHECK(drawn(font, sign));
                }
            }
            if (const std::string sign = ui::text_sign(c, own); !sign.empty()) {
                CHECK(drawn(2, render::utf8_to_font_text(sign)));
            }
        }
        // The line that names the keys of the note editor stays between the pipes.
        for (const Language language : {Language::english, Language::german}) {
            const render::TextStyle style{.font = 2, .hspace = 1};
            const std::string words = render::utf8_to_font_text(ui::note_edit_hint(language));
            CHECK(render::text_width(**fonts, style, words) <= ui::kNotePanel.rect().w - 80);
        }
    }
}
