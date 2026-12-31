// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Every language of a copy with several (#1565): its files can be read, and sentences and names come out whole. Needs
// the player's data; no text of them is written down here.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/new_game_data.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/game_format.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/build_screen.hpp"
#include "openmoo2/ui/leader_titles.hpp"
#include "openmoo2/ui/leaders_screen.hpp"
#include "openmoo2/ui/refit_popup.hpp"

using namespace openmoo2;

TEST_CASE("build screen: a long ship name uses the smallest letters with umlauts (needs MOO2_LBX_DIR)",
          "[ui][build][language][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const auto languages = content::DataFiles(dir).languages();
    REQUIRE_FALSE(languages.empty());
    const std::string name = render::utf8_to_font_text("üÄö" + std::string(29, 'W'));
    for (const DataLanguage language : languages) {
        INFO(data_language_word(language).code);
        content::DataFiles files(dir);
        files.choose_language(language);
        for (const bool classic : {false, true}) {
            CAPTURE(classic);
            ui::Assets assets(files, classic);
            assets.set_own_names({.things = {{124, name}}, .races = {}});
            sim::BuildScreenView view;
            view.ships = {{sim::kQueueColonyShip, false}};
            view.new_ships = {{.code = sim::kQueueColonyShip}};
            view.queue.fill(sim::kQueueEmpty);
            view.queue[0] = sim::kQueueColonyShip;
            const auto art = ui::load_build_screen_art(assets, {}, view);
            REQUIRE(art);
            const auto& texts = (*art)->texts;
            const auto& fonts = *(*art)->fonts;
            if (classic) {
                CHECK(texts.item_name(view, view.queue[0]) != name);
                CHECK(texts.queue_name(view, view.queue, 0) == texts.support.colony);
                CHECK(fonts.faces[0].advance[0xFC] == 8);
                continue;
            }
            const std::array names{texts.item_name(view, view.queue[0])};
            REQUIRE(names[0] == name);
            CHECK(texts.queue_name(view, view.queue, 0) == name);
            const auto list = ui::BuildLayout{}.ships(1);
            const auto style = ui::build_list_style(fonts, {.font = 4}, list, names, false);
            const auto fitted = render::squeezed_style(fonts, style, names[0], list.width);
            REQUIRE(fitted.font == 0);
            const auto& face = fonts.faces[fitted.font];
            CHECK_FALSE(face.glyphs[0xFC].empty());
            CHECK(std::abs(face.advance[0xFC] - face.advance['u']) <= 1);
        }
    }
}

TEST_CASE("languages: every one of the data has its texts, letters, credits and sentences (needs MOO2_LBX_DIR)",
          "[ui][language][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const auto languages = content::DataFiles(dir).languages();
    REQUIRE_FALSE(languages.empty());
    std::vector<std::string> help_fields;  // of the first language, as the next one
    std::size_t tech_count = 0;
    for (const DataLanguage language : languages) {
        INFO(data_language_word(language).code);
        content::DataFiles files(dir);
        files.choose_language(language);
        ui::Assets assets(files);
        REQUIRE(assets.language() == static_cast<unsigned>(language));
        REQUIRE(assets.fonts());
        // The German letters and the sharp s of our own texts have a picture in every size, also in the smallest font,
        // whose own picture there is a wide box (#2675); Classic keeps that one.
        ui::Assets original(files, true);
        REQUIRE(original.fonts());
        for (std::size_t f = 0; f < formats::kFontCount; ++f) {
            const render::FontFace& face = (*assets.fonts())->faces[f];
            for (const auto& [letter, base] :
                 {std::pair{0xC4, 'A'}, {0xD6, 'O'}, {0xDC, 'U'}, {0xE4, 'a'}, {0xF6, 'o'}, {0xFC, 'u'}}) {
                CAPTURE(f, letter);
                CHECK_FALSE(face.glyphs[static_cast<std::size_t>(letter)].empty());
                CHECK(std::abs(face.advance[static_cast<std::size_t>(letter)] -
                               face.advance[static_cast<std::size_t>(base)]) <= 1);
            }
            CHECK(face.advance[0xDF] > 0);
        }
        CHECK((*original.fonts())->faces[0].advance[0xFC] == 8);
        // The language's own letters have a picture in every size, too, and none is that of another letter (#2833).
        // Classic keeps the hole of the smallest Spanish font.
        const auto dots = [](const render::FontFace& face, char c) {
            std::vector<std::pair<int, int>> out;
            for (const render::GlyphPixel& p : face.glyphs[static_cast<std::uint8_t>(c)]) {
                out.emplace_back(p.x, p.y);
            }
            return out;
        };
        for (std::size_t f = 0; f < formats::kFontCount; ++f) {
            const render::FontFace& face = (*assets.fonts())->faces[f];
            for (const render::FontLetter& own : render::font_letters(language)) {
                CAPTURE(f, own.sign);
                CHECK_FALSE(dots(face, own.sign).empty());
                CHECK(dots(face, own.sign) != dots(face, 'O'));
            }
        }
        if (language == DataLanguage::spanish) {
            const render::FontFace& small = (*assets.fonts())->faces[0];
            CHECK(small.advance['}'] == small.advance['o']);
            CHECK(dots(small, '}').size() == dots(small, 'o').size() + 1);
            CHECK(dots(small, ']').size() == dots(small, 'e').size() + 1);
            CHECK(dots((*original.fonts())->faces[0], '}').empty());
        }
        // The choice of a refit's design names all six classes of hulls, the largest too (docs/re/build-screen.md).
        const auto refit = ui::load_refit_popup_art(assets, {});
        REQUIRE(refit.has_value());
        CHECK((*refit)->hull_names.size() == 6);
        CHECK(std::ranges::none_of((*refit)->hull_names, &std::string::empty));
        const auto h = assets.h_strings();
        const auto e = assets.e_strings();
        const auto tech = assets.tech_names();
        REQUIRE(h);
        REQUIRE(e);
        REQUIRE(tech);
        REQUIRE(assets.r_strings());
        CHECK((*tech)->size() > 550);
        CHECK(assets.help_text(0));
        CHECK(assets.main_text(0));

        // The question before a trip of a leader holds all three facts (#1589).
        ui::LeadersTexts texts;
        texts.e = *e;
        texts.h = *h;
        texts.language = assets.language();
        const std::string question =
            format_game_text(texts.h_string(0x118),
                             std::array<FormatArg, 3>{7, std::string_view{"Somebody"}, std::string_view{"Somewhere"}});
        CHECK(question.find("Somebody") != std::string::npos);
        CHECK(question.find('7') != std::string::npos);
        CHECK(question.find("Somewhere") != std::string::npos);

        // Every title has its word before it, and the women another one than the others where the language has one.
        const auto words = [&texts](std::size_t number) { return texts.h_string(number); };
        for (int leader = 0; leader < 67; ++leader) {
            CHECK(ui::leader_title_joiner(words, leader, "Tester", texts.language).starts_with(", "));
            CHECK(ui::leader_title_joiner(words, leader, "Artist", texts.language).starts_with(", "));
        }
        // (The French and Italian texts of a German edition are older ones: they have the usual word only.)
        if (language == DataLanguage::german || language == DataLanguage::spanish) {
            CHECK(ui::leader_title_joiner(words, 10, "T", texts.language) !=
                  ui::leader_title_joiner(words, 11, "T", texts.language));
        }

        // The credits are those of the language: German has two rows more (#1594).
        const auto credits = content::load_credit_rows(files);
        REQUIRE(credits);
        CHECK(credits->size() == (language == DataLanguage::german ? 59U : 57U));
        CHECK((content::credits_archive(files) == "CREDITS.LBX") == (language == DataLanguage::english));

        // Whatever number a window asks for is there in every language (#2504): all tables are as long as the whole
        // ones of the edition's own language, and hold a text where those do.
        CHECK((*h)->size() == 397);
        CHECK((*e)->size() == 812);
        CHECK((*assets.r_strings())->size() == 177);
        tech_count = tech_count == 0 ? (*tech)->size() : tech_count;
        CHECK((*tech)->size() == tech_count);
        const auto blank = [](std::string_view s) { return s.find_first_not_of(' ') == std::string_view::npos; };
        for (std::size_t n = 0; n < (*h)->size(); ++n) {
            CAPTURE(n);
            CHECK((!blank((*h)->strings[n]) || n == 0 || n == 390));
        }
        for (std::size_t n = 0; n < (*e)->size(); ++n) {
            CAPTURE(n);
            CHECK((!blank((*e)->strings[n]) || n == 0 || n == 12 || n == 127));
        }
        constexpr std::array<std::pair<std::string_view, std::size_t>, 6> kMessages{{{"JIMTEXT.LBX", 83},
                                                                                     {"JIMTEXT2.LBX", 80},
                                                                                     {"KENTEXT.LBX", 80},
                                                                                     {"KENTEXT1.LBX", 29},
                                                                                     {"BILLTEXT.LBX", 78},
                                                                                     {"BILLTEX2.LBX", 28}}};
        for (const auto& [archive, count] : kMessages) {
            for (std::size_t n = 0; n < count; ++n) {
                CAPTURE(archive, n);
                const auto message = assets.language_message(archive, n);
                REQUIRE(message.has_value());
                CHECK_FALSE(blank(*message));
            }
        }
        // The help pages stand at the same numbers: what no language changes, the links between them and which of them
        // have a picture, is alike. (Page 361 has another picture in Italian, and our own page 687 has none.)
        const auto help = assets.help_entry(0);
        REQUIRE(help);
        constexpr std::size_t kPage = 1403;
        REQUIRE(help->size() >= 4 + 705 * kPage);
        std::vector<std::string> fields;
        for (std::size_t n = 0; n < 705; ++n) {
            const auto field = help->subspan(4 + n * kPage + 80, 23);
            fields.emplace_back(field.begin(), field.end());
            CAPTURE(n);
            CHECK_FALSE(blank(assets.help_record(n)->title + assets.help_record(n)->text));
        }
        if (help_fields.empty()) {
            help_fields = fields;
        }
        for (std::size_t n = 0; n < fields.size(); ++n) {
            CAPTURE(n);
            CHECK((fields[n] == help_fields[n] || (language == DataLanguage::italian && (n == 361 || n == 687))));
        }

        // Names come out in letters: none of the signs that this language's fonts show as one is left (#1591).
        for (const std::string& name : **tech) {
            const std::string shown = render::font_text_to_utf8(name, language);
            CHECK(std::ranges::none_of(render::font_letters(language), [&shown](const render::FontLetter& letter) {
                return shown.find(letter.sign) != std::string::npos;
            }));
        }
    }
}
