// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Text drawing with a synthetic font (no game data): advance, colour slots, outline passes, clipping, string ends.
#include "openmoo2/render/text.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <string>
#include <string_view>

#include "../formats/gfx_builder.hpp"

using namespace openmoo2;

namespace {

// Font 0 of the formats test font. Glyph A (width 3, height 2): slot 0 at (0,0), slot 1 at (2,0), slot 0 at (2,1).
// Glyph B (width 2): slot 2 at (0,0), slot 0 at (3,1) (past its width: the game does not clip glyphs). Spacing 1.
render::FontSet test_fonts() {
    auto file = formats::parse_font_file(test::make_font_entry(), "test");
    REQUIRE(file);
    auto set = render::make_font_set(*file, "test");
    REQUIRE(set);
    return *set;
}

// A text style with made-up colours.
render::TextStyle style() {
    render::TextStyle t;
    t.colours = {10, 11, 12, 13, 14, 15, 16, 17};
    return t;
}

}  // namespace

TEST_CASE("text: width is the sum of glyph widths and spacing, the spacing can be replaced", "[render][text]") {
    const render::FontSet f = test_fonts();
    render::TextStyle t = style();
    CHECK(render::text_width(f, t, "A") == 4);
    CHECK(render::text_width(f, t, "AB") == 7);
    t.hspace = 0;
    CHECK(render::text_width(f, t, "AB") == 5);
    CHECK(render::text_width(f, t, "") == 0);
    // a NUL or code 21 ends the string; codes below 32 are skipped; glyphs of width 0 only add the spacing
    t.hspace = 1;
    CHECK(render::text_width(f, t, std::string_view("A\0B", 3)) == 4);
    CHECK(render::text_width(f, t,
                             std::string_view("A\x15"
                                              "B")) == 4);
    CHECK(render::text_width(f, t,
                             std::string_view("A\x05"
                                              "B")) == 7);
    CHECK(render::text_width(f, t, "Z") == 1);
}

TEST_CASE("text: glyph pixels take their colour slots and advance by width plus spacing", "[render][text]") {
    const render::FontSet f = test_fonts();
    render::Framebuffer8 fb({20, 6}, 99);
    render::draw_text(fb, f, style(), {2, 1}, "AB", nullptr);
    CHECK(fb.at({2, 1}) == 10);  // A slot 0
    CHECK(fb.at({4, 1}) == 11);  // A slot 1
    CHECK(fb.at({4, 2}) == 10);
    CHECK(fb.at({3, 1}) == 99);  // transparent
    CHECK(fb.at({6, 1}) == 12);  // B at 2 + 4: slot 2
    CHECK(fb.at({9, 2}) == 10);  // past B's width
    CHECK(fb.at({10, 2}) == 99);
}

TEST_CASE("text: outline passes are drawn first in the outline colour, the text on top", "[render][text]") {
    const render::FontSet f = test_fonts();
    render::TextStyle t = style();
    t.outline_style = 1;  // (+1,+1), (0,+1), (+1,0)
    t.outline_colour = 77;
    render::Framebuffer8 fb({10, 5}, 99);
    render::draw_text(fb, f, t, {1, 1}, "A", nullptr);
    CHECK(fb.at({1, 1}) == 10);  // the text's first pixel
    CHECK(fb.at({2, 1}) == 77);  // outline (+1,0) of the first pixel
    CHECK(fb.at({1, 2}) == 77);  // outline (0,+1)
    CHECK(fb.at({2, 2}) == 77);  // outline (+1,+1)
    CHECK(fb.at({3, 1}) == 11);  // a text pixel covers the outline
    CHECK(fb.at({0, 0}) == 99);
}

TEST_CASE("text: the clip rectangle cuts per pixel, the canvas bounds always apply", "[render][text]") {
    const render::FontSet f = test_fonts();
    render::Framebuffer8 fb({8, 4}, 99);
    const render::ClipRect clip{1, 0, 3, 1};
    render::draw_text(fb, f, style(), {0, 0}, "A", &clip);
    CHECK(fb.at({0, 0}) == 99);  // left of the clip
    CHECK(fb.at({2, 0}) == 11);
    CHECK(fb.at({2, 1}) == 10);
    render::draw_text(fb, f, style(), {-2, -1}, "A", nullptr);  // partly outside the canvas: no crash
    render::draw_text(fb, f, style(), {7, 3}, "AB", nullptr);
    CHECK(fb.at({0, 0}) == 10);  // slot 0 pixel (2,1) of the shifted copy
}

// #92: star names at the map border skip the spacing of zero-width glyphs; the width function still counts it.
TEST_CASE("text: zero-width glyphs can advance by nothing", "[render][text]") {
    const render::FontSet f = test_fonts();
    render::TextStyle t = style();
    render::Framebuffer8 normal({20, 6}, 99);
    render::draw_text(normal, f, t, {2, 1}, "AZB", nullptr);
    CHECK(normal.at({7, 1}) == 12);  // B after A (4) and Z (0 + 1)
    t.zero_width_no_advance = true;
    render::Framebuffer8 skipped({20, 6}, 99);
    render::draw_text(skipped, f, t, {2, 1}, "AZB", nullptr);
    CHECK(skipped.at({6, 1}) == 12);
    CHECK(render::text_width(f, t, "AZB") == render::text_width(f, style(), "AZB"));
}

TEST_CASE("text: composed umlauts are the base letter plus two dots above it, existing glyphs stay", "[render][text]") {
    const render::FontSet plain = test_fonts();
    const render::FontSet f = render::with_composed_umlauts(plain);
    const auto& a = f.faces[0].glyphs['A'];
    const auto& a_umlaut = f.faces[0].glyphs[0xC4];  // A with a diaeresis
    REQUIRE(plain.faces[0].glyphs[0xC4].empty());
    CHECK(f.faces[0].advance[0xC4] == f.faces[0].advance['A']);
    REQUIRE(a_umlaut.size() == a.size() + 2);
    // The base pixels come first, unchanged; the two dots sit two rows above the glyph's top row, side by side.
    for (std::size_t i = 0; i < a.size(); ++i) {
        CHECK(a_umlaut[i].x == a[i].x);
        CHECK(a_umlaut[i].y == a[i].y);
    }
    const auto d1 = a_umlaut[a.size()];
    const auto d2 = a_umlaut[a.size() + 1];
    CHECK(d1.y == -2);
    CHECK(d2.y == -2);
    CHECK(d2.x > d1.x);
    // A letter without a base glyph in the font (here o, u) stays empty rather than inventing a shape.
    CHECK(f.faces[0].glyphs[0xF6].empty());
    // Drawing works through the normal text path.
    CHECK(render::text_width(f, style(), "\xC4") == render::text_width(f, style(), "A"));
}

TEST_CASE("text: the dots of an umlaut have the letter's main colour, not that of a soft corner", "[render][text]") {
    render::FontSet plain;
    plain.faces[0].advance['o'] = 3;
    plain.faces[0].glyphs['o'] = {
        {.x = 0, .y = 0, .slot = 0}, {.x = 1, .y = 0, .slot = 2}, {.x = 0, .y = 1, .slot = 2}};
    const render::FontSet f = render::with_composed_umlauts(plain);
    REQUIRE(f.faces[0].glyphs[0xF6].size() == 5);
    CHECK(f.faces[0].glyphs[0xF6][3].slot == 2);
    CHECK(f.faces[0].glyphs[0xF6][4].slot == 2);
}

TEST_CASE("text: own texts use the German fonts' letters, other fonts get a sharp s of two letters", "[render][text]") {
    render::FontSet plain;
    plain.faces[0].hspace = 1;
    plain.faces[0].advance['s'] = 3;
    plain.faces[0].glyphs['s'] = {{.x = 0, .y = 4, .slot = 1}};
    plain.faces[0].advance['o'] = 4;
    plain.faces[0].glyphs['o'] = {{.x = 1, .y = 4, .slot = 1}};
    plain.faces[0].advance['|'] = 5;
    plain.faces[0].glyphs['|'] = {{.x = 2, .y = 1, .slot = 3}};
    plain.faces[0].advance['}'] = 4;
    plain.faces[0].glyphs['}'] = {{.x = 3, .y = 2, .slot = 3}};

    const render::FontSet other = render::with_composed_umlauts(plain);
    CHECK(other.faces[0].advance[0xDF] == 7);  // 3 + 1 + 3: as wide as "ss"
    CHECK(render::text_width(other, style(), "\xDF") == render::text_width(other, style(), "ss"));
    REQUIRE(other.faces[0].glyphs[0xDF].size() == 2);
    CHECK(other.faces[0].glyphs[0xDF][1].x == 4);
    CHECK(other.faces[0].glyphs[0xF6].size() == 3);  // composed

    const render::FontSet german = render::with_composed_umlauts(plain, true);
    CHECK(german.faces[0].advance[0xDF] == 5);
    REQUIRE(german.faces[0].glyphs[0xDF].size() == 1);
    CHECK(german.faces[0].glyphs[0xDF][0].x == 2);
    REQUIRE(german.faces[0].glyphs[0xF6].size() == 1);  // the font's own letter, nothing composed
    CHECK(german.faces[0].glyphs[0xF6][0].x == 3);
    CHECK(german.faces[0].glyphs['|'].size() == 1);  // the game's own code stays
}

TEST_CASE("text: UTF-8 becomes font codes, the sharp s keeps its own code", "[render][text]") {
    CHECK(render::utf8_to_font_text("plain text") == "plain text");
    CHECK(render::utf8_to_font_text("\xC3\xA4\xC3\xB6\xC3\xBC\xC3\x84\xC3\x96\xC3\x9C") == "\xE4\xF6\xFC\xC4\xD6\xDC");
    CHECK(render::utf8_to_font_text("Gro\xC3\x9F") == "Gro\xDF");
    CHECK(render::utf8_to_font_text("a\xE2\x80\x93"
                                    "b") == "a-b");           // en dash
    CHECK(render::utf8_to_font_text("\xE2\x82\xAC") == "?");  // euro: no glyph
    CHECK(render::utf8_to_font_text("\xC3") == "?");          // truncated sequence
}

TEST_CASE("text: a text too wide loses blank width, then spacing, then font size", "[render][text]") {
    render::FontSet fonts;
    for (std::size_t f = 0; f < fonts.faces.size(); ++f) {
        fonts.faces[f].hspace = 2;
        fonts.faces[f].height = static_cast<std::int32_t>(4 + 2 * f);
        fonts.faces[f].advance[' '] = 3;
        fonts.faces[f].advance['A'] = static_cast<std::uint8_t>(4 + f);
        fonts.faces[f].glyphs['A'] = {{0, 0, 1}};
    }
    render::TextStyle style;
    style.font = 3;
    style.colours.fill(9);
    const std::string_view text = "A A";  // 7 + 3 + 7 + 3 * 2 = 23 in font 3
    CHECK(render::text_width(fonts, style, text) == 23);
    CHECK_FALSE(render::squeezed_style(fonts, style, text, 23).space_width);
    CHECK(render::squeezed_style(fonts, style, text, 22).space_width == 2);
    const render::TextStyle tight = render::squeezed_style(fonts, style, text, 18);
    CHECK(tight.font == 3);
    CHECK(tight.space_width == 1);
    CHECK(tight.hspace == 1);
    CHECK(render::text_width(fonts, tight, text) == 18);
    const render::TextStyle smaller = render::squeezed_style(fonts, style, text, 17);
    CHECK(smaller.font == 2);
    CHECK(smaller.space_width == 1);
    CHECK(smaller.hspace == 1);  // 6 + 1 + 6 + 3 = 16; with two pixels of spacing it would be 19
    CHECK(render::squeezed_style(fonts, style, text, 1).font == 0);
    render::Framebuffer8 fb({30, 10});
    render::draw_squeezed_text(fb, fonts, style, {0, 0}, text, 17);
    CHECK(fb.at({0, 1}) == 9);  // font 2 is two rows lower than font 3 is high: one row down
    CHECK(fb.at({9, 1}) == 9);
}

TEST_CASE("text: a name of the data becomes UTF-8, with the German fonts' own letters", "[render][text]") {
    CHECK(render::font_text_to_utf8("M\xFCller \xC4\xD6\xDC\xDF", DataLanguage::english) == "Müller ÄÖÜß");
    CHECK(render::font_text_to_utf8("G#nt[r ]{$}|", DataLanguage::german) == "Güntär ÄÖÜöß");
    CHECK(render::font_text_to_utf8("G#nt[r ]{$}|", DataLanguage::english) ==
          "G#nt[r ]{$}|");  // the English fonts show symbols
    CHECK(render::font_text_to_utf8("a\x07\x80\xC3", DataLanguage::english) == "a ??");
    CHECK(render::font_text_to_utf8("Wind\bm#hle", DataLanguage::german) == "Windmühle");  // may be parted here (#2643)
    const std::string once = render::font_text_to_utf8("B\xE4r", DataLanguage::german);
    CHECK(render::font_text_to_utf8(once, DataLanguage::german) == once);
}

TEST_CASE("text: French, Spanish and Italian letters come back from the signs of their fonts (#1565)",
          "[render][text]") {
    CHECK(render::font_text_to_utf8("d#g$ts & re<u =tre syst>me", DataLanguage::french) ==
          "dégâts à reçu être système");
    CHECK(render::font_text_to_utf8("Andro[de bo]te contr{le co|t o}", DataLanguage::french) ==
          "Androïde boîte contrôle coût où");
    CHECK(render::font_text_to_utf8("$Qu] m<s da|os n`mero energ{a bot}n#", DataLanguage::spanish) ==
          "¿Qué más daños número energía botón¡");
    CHECK(render::font_text_to_utf8("unit& perch# > cos{ pu| pi}", DataLanguage::italian) ==
          "unità perché è così può più");
    const std::string once = render::font_text_to_utf8("$Qu]", DataLanguage::spanish);
    CHECK(render::font_text_to_utf8(once, DataLanguage::spanish) == once);
}

// Classic: what the original has on such a code stays, and nothing comes where only names of the Remake have one.
TEST_CASE("text: in Classic our own signs take free codes only (#2149)", "[render][text]") {
    render::FontSet original, english;
    constexpr std::uint8_t kFree = 0xCB, kTaken = 0xCA, kEmptyButWide = 0xCC, kOlder = 0xA4;
    for (std::size_t f = 0; f < original.faces.size(); ++f) {
        for (const char sign : std::string_view{"#$&"}) {
            english.faces[f].glyphs[static_cast<std::uint8_t>(sign)] = {{1, 1, 2}};
            english.faces[f].advance[static_cast<std::uint8_t>(sign)] = 4;
        }
        original.faces[f].glyphs[kTaken] = {{0, 0, 1}, {1, 0, 1}};
        original.faces[f].advance[kTaken] = 7;
        original.faces[f].advance[kEmptyButWide] = 5;  // a blank of the original
    }
    const render::FontSet classic = render::with_own_signs(original, english, true);
    const render::FontSet remake = render::with_own_signs(original, english);
    for (std::size_t f = 0; f < original.faces.size(); ++f) {
        INFO("font " << f);
        CHECK(classic.faces[f].advance[kTaken] == 7);
        CHECK(classic.faces[f].glyphs[kTaken].size() == 2);
        CHECK(classic.faces[f].advance[kEmptyButWide] == 5);
        CHECK(classic.faces[f].glyphs[kEmptyButWide].empty());
        CHECK(classic.faces[f].advance[kOlder] == 0);
        CHECK(classic.faces[f].advance[kFree] == 4);
        CHECK(classic.faces[f].glyphs[kFree].size() == 1);
        for (const std::uint8_t code : {kFree, kTaken, kEmptyButWide, kOlder}) {
            CHECK(remake.faces[f].advance[code] == 4);
        }
    }
}

TEST_CASE("text: a text of the data loses the codes that only we use (#2447)", "[render][text]") {
    CHECK(render::without_own_codes("a\xA4"
                                    "b \xCB\xFE$c{|}\x08\xE4") == "ab $c{|}\x08\xE4");  // letters and signs stay
}

TEST_CASE("text: our own signs keep their picture in fonts that show letters there (#1565)", "[render][text]") {
    render::FontSet french;
    render::FontSet english;
    for (std::size_t f = 0; f < french.faces.size(); ++f) {
        for (const char sign : std::string_view{"#$&<=>[]`{|}"}) {
            const auto code = static_cast<std::uint8_t>(sign);
            french.faces[f].glyphs[code] = {{0, 0, 1}};
            french.faces[f].advance[code] = 9;
            english.faces[f].glyphs[code] = {{1, 1, 2}};
            english.faces[f].advance[code] = 4;
        }
    }
    const render::FontSet fonts = render::with_own_signs(french, english);
    CHECK(render::utf8_to_font_text("a < b = c") == "a < b = c");  // English and German data
    render::use_own_signs(true);
    const std::string own = render::utf8_to_font_text("#$&<=>[]`{|} ä");
    render::use_own_signs(false);
    REQUIRE(own.size() == 14);
    for (std::size_t k = 0; k < 12; ++k) {
        const auto code = static_cast<std::uint8_t>(own[k]);
        CHECK(fonts.faces[2].advance[code] == 4);
        CHECK(fonts.faces[2].glyphs[code].size() == 1);
    }
    CHECK(fonts.faces[2].advance['<'] == 9);  // the letter of the data stays
    CHECK(render::font_text_to_utf8(own, DataLanguage::french) == "#$&<=>[]`{|} ä");
    // The codes of these signs in games of before 2026-12-29 (#2149): still drawn and read.
    const std::string_view older = "\xA3\xA4\xA6\xBC\xBD\xBE\xDB\xDD\xFE\xFD", signs = "#$&<=>[]|}";
    CHECK(render::font_text_to_utf8(older, DataLanguage::french) == signs);
    CHECK(render::turned_name(older, DataLanguage::french, DataLanguage::english) == signs);
    CHECK(render::font_text_to_utf8(render::turned_name(older, DataLanguage::french, DataLanguage::italian),
                                    DataLanguage::italian) == signs);
    CHECK(render::name_for_original(older, DataLanguage::french) == signs);
    for (const char code : older) {
        CHECK(fonts.faces[2].advance[static_cast<std::uint8_t>(code)] == 4);
        CHECK(fonts.faces[2].glyphs[static_cast<std::uint8_t>(code)].size() == 1);
    }
}

TEST_CASE("text: a name goes to the fonts of every other language and back without a loss (#2149)", "[render][text]") {
    constexpr std::array kAll{DataLanguage::english, DataLanguage::german, DataLanguage::french, DataLanguage::spanish,
                              DataLanguage::italian};
    for (const DataLanguage from : kAll) {
        std::string codes;
        for (char c = ' '; c < '~'; ++c) {
            codes += from == DataLanguage::spanish && c == '&' ? 'x' : c;  // the one sign its fields do not take
        }
        const std::string words = render::font_text_to_utf8(codes, from);
        for (const DataLanguage to : kAll) {
            INFO("from " << data_language_word(from).code << " to " << data_language_word(to).code);
            const std::string there = render::turned_name(codes, from, to);
            CHECK(there.size() == codes.size());
            CHECK(render::font_text_to_utf8(there, to) == words);
            CHECK(render::turned_name(there, to, from) == codes);
            // Over a third language, too.
            for (const DataLanguage third : kAll) {
                CHECK(render::turned_name(there, to, third) == render::turned_name(codes, from, third));
            }
            // The original gets only what its fonts have.
            const std::string given = render::name_for_original(there, to);
            CHECK(given.size() == there.size());
            CHECK(std::ranges::all_of(given, [](unsigned char c) { return c >= ' ' && c <= '~'; }));
            CHECK((from != to || given == codes));
        }
    }
    CHECK(render::turned_name("M#ll", DataLanguage::german, DataLanguage::english) == "M\xFCll");
    CHECK(render::turned_name("M\xFCll", DataLanguage::english, DataLanguage::german) == "M#ll");
    CHECK(render::name_for_original("M\xFCll", DataLanguage::english) == "Mull");
    CHECK(render::name_for_original("M\xFCll", DataLanguage::german) == "M#ll");
    CHECK(render::name_for_original(render::turned_name("B]te #1$", DataLanguage::french, DataLanguage::english),
                                    DataLanguage::english) == "Bite e1a");
    CHECK(render::name_for_original(render::turned_name("$Q#", DataLanguage::spanish, DataLanguage::english),
                                    DataLanguage::english) == "?Q!");
}

TEST_CASE("text: fonts draw the plain letter for one of another language (#2149)", "[render][text]") {
    render::FontSet plain;
    for (render::FontFace& face : plain.faces) {
        face.glyphs['e'] = {{0, 2, 1}};
        face.advance['e'] = 5;
        face.glyphs['?'] = {{0, 0, 1}, {0, 1, 1}};
        face.advance['?'] = 4;
        face.glyphs[0xEA] = {{3, 3, 1}};
        face.advance[0xEA] = 7;
    }
    const render::FontSet fonts = render::with_plain_letters(plain);
    const auto code = [](std::string_view name, DataLanguage from) {
        return static_cast<std::uint8_t>(render::turned_name(name, from, DataLanguage::english).at(0));
    };
    CHECK(fonts.faces[1].advance[code("#", DataLanguage::french)] == 5);
    CHECK(fonts.faces[1].glyphs[code("#", DataLanguage::french)].size() == 1);
    CHECK(fonts.faces[1].advance[code("$", DataLanguage::spanish)] == 4);
    CHECK(fonts.faces[1].advance[0xEA] == 7);  // a picture that is there stays
}

TEST_CASE("text: letters that a Spanish font lacks or shows as another one come from the plain ones (#2833)",
          "[render][text]") {
    render::FontSet original;
    for (render::FontFace& face : original.faces) {
        for (const render::FontLetter& own : render::font_letters(DataLanguage::spanish)) {
            face.glyphs[static_cast<std::uint8_t>(own.sign)] = {{0, 4, 3}};
            face.advance[static_cast<std::uint8_t>(own.sign)] = 7;
        }
        for (const char c : std::string_view{"oeEO"}) {
            const auto code = static_cast<std::uint8_t>(c);
            const auto top = static_cast<std::int16_t>(c == 'E' || c == 'O' ? 0 : 1);
            face.glyphs[code] = {{0, top, 1}, {2, top, 1}, {1, 4, c == 'O' ? std::uint8_t{5} : std::uint8_t{1}}};
            face.advance[code] = 3;
        }
    }
    constexpr auto kSmallO = static_cast<std::uint8_t>('}'), kSmallE = static_cast<std::uint8_t>(']'),
                   kLargeE = static_cast<std::uint8_t>('[');
    original.faces[0].glyphs[kSmallO].clear();
    original.faces[0].advance[kSmallO] = 1;
    for (const std::size_t f : {std::size_t{0}, std::size_t{1}}) {
        original.faces[f].glyphs[kLargeE] = original.faces[f].glyphs['O'];
    }
    const auto same = [](const render::FontFace& a, std::uint8_t one, const render::FontFace& b, std::uint8_t two) {
        return a.advance[one] == b.advance[two] &&
               std::ranges::equal(a.glyphs[one], b.glyphs[two],
                                  [](const render::GlyphPixel& p, const render::GlyphPixel& q) {
                                      return p.x == q.x && p.y == q.y && p.slot == q.slot;
                                  });
    };
    const render::FontSet spanish = render::with_whole_letters(original, DataLanguage::spanish);
    for (const auto& [code, plain] : {std::pair{kSmallO, 'o'}, {kSmallE, 'e'}}) {
        CAPTURE(plain);
        const auto& glyph = spanish.faces[0].glyphs[code];
        CHECK(spanish.faces[0].advance[code] == 3);
        REQUIRE(glyph.size() == 4);  // the plain letter and the accent over its right end
        CHECK(glyph.back().x == 2);
        CHECK(glyph.back().y == 0);
        CHECK(glyph.back().slot == 1);
    }
    CHECK(same(spanish.faces[0], kLargeE, original.faces[0], 'E'));
    CHECK(same(spanish.faces[1], kLargeE, original.faces[1], 'E'));
    // Every other picture stays, and so does every one of another language.
    const render::FontSet french = render::with_whole_letters(original, DataLanguage::french);
    for (std::size_t f = 0; f < original.faces.size(); ++f) {
        for (unsigned code = 0x20; code < 0xFF; ++code) {
            const auto c = static_cast<std::uint8_t>(code);
            const bool repaired = (f == 0 && (c == kSmallO || c == kSmallE)) || (f < 2 && c == kLargeE);
            CAPTURE(f, code);
            CHECK(same(spanish.faces[f], c, original.faces[f], c) == !repaired);
            CHECK(same(french.faces[f], c, original.faces[f], c));
        }
    }
}

TEST_CASE("text: every letter of a language's own goes there and back (#1839)", "[render][text]") {
    const auto utf8 = [](std::uint8_t c) {
        return std::string{static_cast<char>(0xC0U | (c >> 6U)), static_cast<char>(0x80U | (c & 0x3FU))};
    };
    for (const DataLanguage language :
         {DataLanguage::german, DataLanguage::french, DataLanguage::spanish, DataLanguage::italian}) {
        render::use_data_letters(language);
        for (const render::FontLetter& letter : render::font_letters(language)) {
            INFO("language " << static_cast<int>(language) << ", letter " << static_cast<int>(letter.latin1));
            const std::string codes = render::utf8_to_font_text(utf8(letter.latin1));
            CHECK(codes != "?");
            CHECK(render::font_text_to_utf8(codes, language) == utf8(letter.latin1));
        }
    }
    // Other data's fonts have no such letter: the plain one, never a question mark.
    render::use_data_letters(DataLanguage::english);
    CHECK(render::utf8_to_font_text("\xC3\xA9t\xC3\xA9 \xC3\x87\xC3\xA0 \xC3\xB1") == "ete Ca n");
    CHECK(render::utf8_to_font_text("\xE2\x82\xAC") == "?");
}

TEST_CASE("text: a value gets its place in a text of ours with the signs of any data (#2674)", "[render][text]") {
    for (const bool own : {false, true}) {  // true: French, Spanish and Italian data, where { and } are letters
        CAPTURE(own);
        render::use_own_signs(own);
        const std::string price = render::font_text_with("Umr\xC3\xBCsten kostet {} Produktion", {"62"});
        const std::string two = render::font_text_with("{} = {}", {"a{}|", "#b"});
        const std::string spare = render::font_text_with("no place", {"5"});
        const std::string open = render::font_text_with("one {} two {}", {"1"});
        const std::string rest = render::utf8_to_font_text(" two {}");
        const std::string equal = render::utf8_to_font_text(" = ");
        render::use_own_signs(false);
        CHECK(price == "Umr\xFCsten kostet 62 Produktion");
        CHECK(two == "a{}|" + equal + "#b");  // a value stays as it is, also when it looks like a place
        CHECK(spare == "no place");
        CHECK(open == "one 1" + rest);
    }
}

// The smallest font of the game has a meaningless picture on every code from 0x80 on.
TEST_CASE("text: in the Remake the letters come also where a font has a meaningless picture (#2675)",
          "[render][text]") {
    constexpr std::string_view kUmlauts = "\xC4\xD6\xDC\xE4\xF6\xFC\xDF";
    render::FontSet original;
    auto& small = original.faces[0];
    for (const char c : std::string_view{"AOUaousen"}) {
        small.glyphs[static_cast<std::uint8_t>(c)] = {{0, 2, 1}};
        small.advance[static_cast<std::uint8_t>(c)] = 3;
    }
    for (unsigned code = 0x80; code < 0xFF; ++code) {
        small.glyphs[code] = {{7, 7, 5}};
        small.advance[code] = 8;
    }
    const auto junk = [](const render::FontSet& fonts, char c) {
        const auto code = static_cast<std::uint8_t>(c);
        return fonts.faces[0].advance[code] == 8 || fonts.faces[0].glyphs[code].empty() ||
               fonts.faces[0].glyphs[code].front().x == 7;
    };
    const render::FontSet classic = render::with_composed_umlauts(original);
    const render::FontSet remake =
        render::with_plain_letters(render::with_composed_umlauts(render::with_free_letter_codes(original)));
    for (const char c : kUmlauts) {
        CAPTURE(static_cast<unsigned>(static_cast<std::uint8_t>(c)));
        CHECK(junk(classic, c));  // every picture of the original stays
        CHECK_FALSE(junk(remake, c));
    }
    CHECK_FALSE(junk(remake, '\xE9'));          // a letter in a name from other data: the plain one
    CHECK(remake.faces[0].advance[0x80] == 8);  // no letter stands there
    CHECK(remake.faces[0].advance[0xFC] == remake.faces[0].advance['u']);
}
