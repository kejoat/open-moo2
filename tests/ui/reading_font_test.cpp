// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The font for long texts (#1726, docs/design/reading-font.md): letters that look alike differ in every size, every
// letter of the languages is there, and its lines stand on whole rows. The pictures come from the build, no game data.
#include "openmoo2/ui/reading_font.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <string>
#include <string_view>

#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/surface.hpp"

using namespace openmoo2;
using namespace openmoo2::ui;

namespace {

// How much two letters differ when they are laid over each other as they stand in a line: the sum of the covers.
std::int32_t difference(const ReadingLetter& a, const ReadingLetter& b) {
    const auto at = [](const ReadingLetter& l, std::int32_t x, std::int32_t up) {
        const std::int32_t u = x - l.left, v = l.top - up;
        return u < 0 || v < 0 || u >= l.size.w || v >= l.size.h ? 0 : l.cover(u, v);
    };
    std::int32_t out = 0;
    for (std::int32_t up = -8; up < 32; ++up) {
        for (std::int32_t x = -4; x < 32; ++x) {
            out += std::abs(at(a, x, up) - at(b, x, up));
        }
    }
    return out;
}

}  // namespace

TEST_CASE("reading font: I, l, 1 and | cannot be mistaken in any size", "[ui][reading]") {
    for (const std::int32_t height : kReadingHeights) {
        const ReadingFont font(height);
        constexpr std::array<char32_t, 4> kAlike{U'I', U'l', U'1', U'|'};
        for (std::size_t i = 0; i < kAlike.size(); ++i) {
            for (std::size_t k = i + 1; k < kAlike.size(); ++k) {
                INFO("size " << height << ", letters " << i << " and " << k);
                // As much as two whole letters' pixels of a stroke as high as a small x.
                CHECK(difference(font.letter(kAlike[i]), font.letter(kAlike[k])) >= height * kReadingFull);
            }
        }
        // The second forms: bars make the capital wider than its stroke, a tail the small letter.
        CHECK(font.letter(U'I').size.w >= 4);
        CHECK(font.letter(U'l').size.w >= 3);
        CHECK(difference(font.letter(U'0'), font.letter(U'O')) >= height * kReadingFull / 2);
    }
}

TEST_CASE("reading font: every letter of the languages has a picture", "[ui][reading]") {
    // Latin with its marks, Greek and Cyrillic, and the signs of a text.
    constexpr std::u32string_view kLetters =
        U"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789 .,:;!?-+/()[]{}<>='\"&%#$@*_|\\^~`"
        U"ÄÖÜäöüßẞàâæçéèêëîïôœùûüÿÀÂÆÇÉÈÊËÎÏÔŒÙÛŸáíóúñÁÍÓÚÑ¿¡ìòÌÒãõÃÕåøÅØðþÐÞ"
        U"ąćęłńśźżĄĆĘŁŃŚŹŻčďěňřšťůžČĎĚŇŘŠŤŮŽľĺŕőűŐŰăâîșțĂȘȚğışĞİŞ"
        U"абвгдеёжзийклмнопрстуфхцчшщъыьэюяАБВГДЕЁЖЗИЙКЛМНОПРСТУФХЦЧШЩЪЫЬЭЮЯіїєґІЇЄҐ"
        U"αβγδεζηθικλμνξοπρστυφχψωςάέήίόύώΑΒΓΔΕΖΗΘΙΚΛΜΝΞΟΠΡΣΤΥΦΧΨΩ"
        U"–—‘’‚“”„…•€«»‹›§°·";
    for (const std::int32_t height : kReadingHeights) {
        const ReadingFont font(height);
        for (const char32_t letter : kLetters) {
            INFO("size " << height << ", letter " << static_cast<std::uint32_t>(letter));
            CHECK(font.has(letter));
            CHECK(font.letter(letter).advance > 0);
            CHECK((letter == U' ' || !font.letter(letter).dots.empty()));
        }
    }
    CHECK_FALSE(ReadingFont(7).has(U'漢'));
}

TEST_CASE("reading font: letters stand on whole rows, larger ones are larger", "[ui][reading]") {
    std::int32_t before = 0;
    for (const std::int32_t height : kReadingHeights) {
        const ReadingFont font(height);
        CHECK(font.height() == height);
        INFO("size " << height);
        for (const char32_t letter : {U'x', U'z', U'v'}) {
            CHECK(font.letter(letter).top == height);
            CHECK(font.letter(letter).size.h == height);
        }
        for (const char32_t letter : {U'H', U'E', U'T'}) {
            CHECK(font.letter(letter).top == font.capitals());
            CHECK(font.letter(letter).size.h == font.capitals());
        }
        CHECK(font.capitals() > height);
        CHECK(font.base() > font.capitals());
        const std::int32_t width = font.width("The neighbours claim the gate.");
        CHECK(width > before);
        before = width;
        // The first letter of a line stands where the line begins, no letter leaves its line.
        for (char32_t letter = U'!'; letter <= U'~'; ++letter) {
            const ReadingLetter l = font.letter(letter);
            CHECK((l.left >= -1 && l.top <= font.base() && l.size.h - l.top <= font.pitch() - font.base()));
        }
    }
    CHECK(ReadingFont(1).height() == kReadingHeights.front());
    CHECK(ReadingFont(99).height() == kReadingHeights.back());
}

TEST_CASE("reading font: broken and unknown signs show as a question mark", "[ui][reading]") {
    const ReadingFont font(8);
    const std::int32_t mark = font.width("?");
    CHECK(font.width("\xE6\xBC\xA2") == mark);  // a Chinese letter
    CHECK(font.width("\xFF") == mark);
    CHECK(font.width("\xC3") == mark);
    CHECK(font.width("a\xF0\x9F\x9A\x80z") == font.width("a?z"));  // beyond the first plane
    CHECK(font.width("") == 0);
}

TEST_CASE("reading font: a line is written in its colour and stays on the canvas", "[ui][reading]") {
    Surface surface;
    formats::Vga6Palette greys{};
    for (std::size_t i = 0; i < 64; ++i) {
        const auto v = static_cast<std::uint8_t>(i);
        greys.at(i + 1) = {v, v, v};
    }
    surface.set_palette(greys);
    surface.fill(1);
    NativePainter painter(surface, greys, nullptr);
    ReadingInk ink(painter, ReadingFont(7), {60, 60, 60});
    CHECK(ink.line({10, 10}, "Hill") == ReadingFont(7).width("Hill"));
    const auto pixels = surface.pixels().pixels();
    CHECK(*std::ranges::max_element(pixels) >= 55);
    CHECK(std::ranges::count_if(pixels, [](std::uint8_t p) { return p > 40; }) > 20);
    // Over every edge: nothing happens but what can be seen.
    ink.line({-20, -5}, "Hill");
    ink.line({630, 475}, "Hill");
    CHECK(ink.lines({10, 40}, "one two three four five six", 60, 2) > 2);
}
