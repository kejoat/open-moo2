// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Text and file names as UTF-8 (#1044, #1045): nothing throws, whatever the bytes are.
#include "openmoo2/core/utf8.hpp"

#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <string>
#include <string_view>

using namespace openmoo2;
using namespace std::string_view_literals;

TEST_CASE("utf-8: a stranger's title stays between its quotation marks (#2801)", "[core][utf8]") {
    CHECK(quoted_title("Stars", 40) == "\"Stars\"");
    CHECK(quoted_title("Stars\" is good. \"Stars", 40) == "\"Stars' is good. 'Stars\"");
    CHECK(quoted_title("\u201eA\u201c \u00abB\u00bb\nC", 40) == "\"'A' 'B' C\"");
    CHECK(quoted_title(std::string(50, 'x'), 20) == "\"" + std::string(14, 'x') + " ... " + std::string(6, 'x') + "\"");
    CHECK(quoted_title("\u00c4pfel", 40) == "\"\u00c4pfel\"");
    // Two single ones look like a double one, whatever they are written with.
    CHECK(quoted_title("A\"\" b ''C", 40) == "\"A' b 'C\"");
    CHECK(quoted_title("A\u2019\u2019 b \u2018'`\u201aC\u2039\u203a", 40) == "\"A' b 'C'\"");
    CHECK(quoted_title("Rock 'n' roll", 40) == "\"Rock 'n' roll\"");
}

TEST_CASE("utf-8: what is and what is not (#1045)", "[core][utf8]") {
    // One character at each end of every length.
    for (const std::uint32_t c : {0x0U, 0x7FU, 0x80U, 0x7FFU, 0x800U, 0xD7FFU, 0xE000U, 0xFFFFU, 0x10000U, 0x10FFFFU}) {
        std::string one;
        append_utf8(one, c);
        INFO("code point " << c);
        CHECK(is_utf8(one));
        CHECK_FALSE((one.size() > 1 && is_utf8(std::string_view{one}.substr(0, one.size() - 1))));  // cut off
        CHECK_FALSE((one.size() > 1 && is_utf8(std::string_view{one}.substr(1))));
    }
    CHECK(is_utf8(""));
    CHECK(is_utf8("M\xC3\xBCller \xE2\x82\xAC \xF0\x9F\x9A\x80"));
    for (const std::string_view bad :
         {"M\xFCller"sv, "\x80"sv, "\xC0\x80"sv, "\xC1\xBF"sv, "\xE0\x9F\xBF"sv, "\xED\xA0\x80"sv, "\xF0\x8F\xBF\xBF"sv,
          "\xF4\x90\x80\x80"sv, "\xF5\x80\x80\x80"sv, "\xFF"sv, "a\xC3"sv, "\xE2\x82"sv, "\xC3z"sv}) {
        CHECK_FALSE(is_utf8(bad));
    }
}

TEST_CASE("utf-8: the old encoding of Windows (#1045)", "[core][utf8]") {
    CHECK(from_windows_1252("M\xFCller, 5 \x80") == "M\xC3\xBCller, 5 \xE2\x82\xAC");
    CHECK(from_windows_1252("\x9F\xA0\xFF\x81") == "\xC5\xB8\xC2\xA0\xC3\xBF\xC2\x81");
    std::string all;
    for (int b = 0; b < 256; ++b) {
        all += static_cast<char>(b);
    }
    CHECK(is_utf8(from_windows_1252(all)));
    CHECK(to_valid_utf8("M\xC3\xBCller") == "M\xC3\xBCller");
    CHECK(is_utf8(to_valid_utf8("M\xFCller")));
    CHECK(is_utf8(from_old_encoding(all)));
    // Other encodings: only Windows knows them. The same bytes are other letters there.
#if defined(_WIN32)
    CHECK(from_code_page("\xA3\xF3"
                         "d\x9F",
                         1250) == "\xC5\x81\xC3\xB3\x64\xC5\xBA");
    CHECK(from_code_page("\xC8\xE3\xF0\xFB", 1251) == "\xD0\x98\xD0\xB3\xD1\x80\xD1\x8B");
    CHECK(from_code_page("M\xFCller \x80", 1252) == from_windows_1252("M\xFCller \x80"));
    CHECK(from_code_page("", 1250) == "");
    CHECK_FALSE(from_code_page("x\x81", 932).has_value());  // half a character
    CHECK_FALSE(from_code_page("x", 12345).has_value());    // no encoding
#else
    CHECK_FALSE(from_code_page("x", 1250).has_value());
    CHECK(to_valid_utf8("M\xFCller") == "M\xC3\xBCller");
#endif
}

TEST_CASE("utf-8: a path out of any text (#1045)", "[core][utf8]") {
    CHECK(path_from_text("a/M\xC3\xBCller \xF0\x9F\x9A\x80") ==
          std::filesystem::path{std::u8string{u8"a/M\u00FCller \U0001F680"}});
    CHECK(path_from_text("").empty());
#if defined(_WIN32)
    CHECK(path_from_text("M\xFCller") == path_from_text(from_old_encoding("M\xFCller")));
#endif
    for (const std::string_view odd : {"\xED\xA0\x80"sv, "\xFF\xFE"sv, "x\xC3"sv}) {
        CHECK_NOTHROW(path_from_text(odd));
        CHECK_FALSE(path_from_text(odd).empty());
    }
}

TEST_CASE("utf-8: every name of a file becomes text (#1044)", "[core][utf8]") {
    const std::string name = "a M\xC3\xBCller \xF0\x9F\x9A\x80.txt";
    CHECK(path_to_text(path_from_text(name)) == name);
    CHECK(listed_name(std::filesystem::path{"folder"} / path_from_text(name)) == name);
#if defined(_WIN32)
    // Half of a pair: Windows takes it as a name, no text can hold it.
    for (const std::wstring_view odd : {L"name-\xD800.txt", L"\xDC00", L"\xDE80\xD83D", L"end\xD83D"}) {
        const std::filesystem::path path{std::wstring{odd}};
        CHECK(is_utf8(path_to_text(path)));
        CHECK(path_to_text(path).find("\xEF\xBF\xBD") != std::string::npos);
        CHECK_FALSE(listed_name(path).has_value());
    }
#else
    // A name is bytes there: the text opens the same file again.
    CHECK(path_to_text("M\xFCller") == "M\xFCller");
    CHECK(listed_name("M\xFCller") == "M\xFCller");
#endif
}

TEST_CASE("utf-8: a long text keeps its beginning and its end, in whole letters (#1115)", "[core][utf8]") {
    CHECK(shortened("", 0).empty());
    CHECK(shortened("abcdef", 6) == "abcdef");
    CHECK(shortened("abcdefg", 6) == "abcd ... fg");
    CHECK(shortened("abcdefg", 0) == " ... ");
    // Letters count, not bytes: six of two, three and four bytes each.
    const std::string umlauts = "\xC3\xBC\xC3\xBC\xC3\xBC\xC3\xBC\xC3\xBC\xC3\xBC";
    CHECK(shortened(umlauts, 6) == umlauts);
    CHECK(shortened(umlauts + "x", 6) == "\xC3\xBC\xC3\xBC\xC3\xBC\xC3\xBC ... \xC3\xBCx");
    CHECK(shortened("a\xF0\x9F\x9A\x80\xE2\x82\xAC\xF0\x9F\x9A\x80", 3) == "a\xF0\x9F\x9A\x80 ... \xF0\x9F\x9A\x80");
    for (std::size_t most = 0; most < 40; ++most) {
        std::string text;
        for (int k = 0; k < 10; ++k) {
            text += "a\xC3\xBC\xE2\x82\xAC\xF0\x9F\x9A\x80";
        }
        INFO(most);
        CHECK(is_utf8(shortened(text, most)));
        CHECK(shortened(text, most).size() <= most * 4 + 5);
        // Bytes that are no letters: each counts as one, and nothing is read beyond the text.
        for (const std::string_view odd : {"\x80"sv, "\xC3"sv, "\xF0\x9F\x9A"sv, "\xFF"sv}) {
            std::string bytes;
            for (int k = 0; k < 41; ++k) {
                bytes += odd;
            }
            CHECK(shortened(bytes, most).size() == most + 5);
        }
    }
}
