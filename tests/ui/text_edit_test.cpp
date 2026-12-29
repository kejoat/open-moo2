// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The text field of the Remake without a window (#1459): signs, cursor, marking, copy and paste, lines, and random
// input.
#include "openmoo2/ui/text_edit.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <random>

#include "openmoo2/core/utf8.hpp"
#include "openmoo2/render/text.hpp"

using namespace openmoo2;
using ui::TextEdit;
using ui::TextSigns;
using Did = ui::TextEdit::Did;

namespace {

// Six pixels a character, however many bytes it has.
std::int32_t six(std::string_view text) {
    std::int32_t n = 0;
    for (std::size_t i = 0; i < text.size(); i = ui::next_sign(text, i)) {
        n += 6;
    }
    return n;
}

// A field of at most `most` bytes with its text and a clipboard.
struct Field {
    std::string text{};
    std::string clipboard{};
    ui::TextTools tools{};
    ui::TextRule rule{};
    TextEdit edit{};

    explicit Field(std::string start = {}, std::size_t most = 40, bool lines = false, TextSigns signs = TextSigns::own)
        : text(std::move(start)) {
        tools.own = signs;
        tools.paste = [this] { return clipboard; };
        tools.copy = [this](const std::string& copied) { clipboard = copied; };
        rule = ui::own_text_rule(&tools, most, lines);
    }
    Field(const Field&) = delete;
    Field& operator=(const Field&) = delete;

    Did key(ui::Key k, bool shift = false, bool ctrl = false, char c = 0) {
        ui::InputEvent e;
        e.key = k;
        e.character = c;
        e.shift = shift;
        e.ctrl = ctrl;
        return edit.key(text, e, rule, &tools);
    }
    Did ctrl(char c) { return key(ui::Key::character, false, true, c); }
    void type(std::string_view letters) {
        for (const char c : letters) {
            key(c == ' ' ? ui::Key::space : ui::Key::character, false, false, c == ' ' ? '\0' : c);
        }
    }
    [[nodiscard]] std::string marked() const {
        const auto [from, to] = edit.marked(text);
        return text.substr(from, to - from);
    }
};

}  // namespace

TEST_CASE("text field: letters go in where the cursor stands", "[ui][text-edit]") {
    Field f("ac");
    f.key(ui::Key::left);
    f.type("b");
    CHECK(f.text == "abc");
    f.key(ui::Key::home);
    f.type("X");
    CHECK(f.text == "Xabc");
    f.key(ui::Key::end);
    f.type(" ?");
    CHECK(f.text == "Xabc ?");
    CHECK(f.key(ui::Key::right) == Did::moved);  // already at the end
    CHECK(f.key(ui::Key::del) == Did::moved);
    f.key(ui::Key::home);
    CHECK(f.key(ui::Key::del) == Did::changed);
    CHECK(f.key(ui::Key::backspace) == Did::moved);
    CHECK(f.text == "abc ?");
    CHECK(f.key(ui::Key::other, true, false, static_cast<char>(0xE4)) ==
          Did::changed);  // Shift and the key of the umlaut
    CHECK(f.text == "Äabc ?");
    f.key(ui::Key::right);
    f.key(ui::Key::left);
    f.key(ui::Key::backspace);  // a whole letter of two bytes
    CHECK(f.text == "abc ?");
    CHECK(f.key(ui::Key::escape) == Did::nothing);
    CHECK(f.key(ui::Key::enter) == Did::nothing);
    CHECK(f.key(ui::Key::tab) == Did::nothing);
    CHECK(f.key(ui::Key::other) == Did::nothing);  // a key without a name
}

TEST_CASE("text field: marking, by letter and by word", "[ui][text-edit]") {
    Field f("one two three");
    f.key(ui::Key::left, true, true);
    CHECK(f.marked() == "three");
    f.key(ui::Key::left, true, true);
    CHECK(f.marked() == "two three");
    f.key(ui::Key::right, true);
    CHECK(f.marked() == "wo three");
    f.key(ui::Key::left);  // to the left end of the marking
    CHECK(f.marked().empty());
    CHECK(f.edit.cursor(f.text) == 5);
    f.key(ui::Key::right, false, true);
    CHECK(f.edit.cursor(f.text) == 8);
    f.key(ui::Key::end, true);
    f.type("2");  // what is marked gives way
    CHECK(f.text == "one two 2");
    f.ctrl('a');
    CHECK(f.marked() == "one two 2");
    f.key(ui::Key::backspace);
    CHECK(f.text.empty());
}

TEST_CASE("text field: Ctrl takes a word of a text, and a whole name", "[ui][text-edit]") {
    Field f("one two  three");
    f.key(ui::Key::backspace, false, true);
    CHECK(f.text == "one two  ");
    f.key(ui::Key::backspace, false, true);
    CHECK(f.text == "one ");
    f.key(ui::Key::home);
    f.key(ui::Key::del, false, true);
    CHECK(f.text.empty());
    f.text = "Old Name";
    f.edit = TextEdit{};
    f.rule.signs = TextSigns::game;
    f.key(ui::Key::left);
    f.key(ui::Key::backspace, false, true);  // as #1398 has it
    CHECK(f.text.empty());
}

TEST_CASE("text field: a fresh one is emptied by Backspace as the first key only", "[ui][text-edit]") {
    Field f("Name");
    f.edit = TextEdit{true};
    f.key(ui::Key::backspace);
    CHECK(f.text.empty());
    f.type("ab");
    f.key(ui::Key::backspace);
    CHECK(f.text == "a");
    f.text = "Name";
    f.edit = TextEdit{true};
    f.key(ui::Key::left);
    f.key(ui::Key::backspace);
    CHECK(f.text == "Nae");
}

TEST_CASE("text field: copy, cut and paste", "[ui][text-edit]") {
    Field f("one two");
    f.clipboard = "before";
    f.ctrl('c');  // nothing is marked: the player's copied text stays
    CHECK(f.clipboard == "before");
    f.key(ui::Key::left, true, true);
    CHECK(f.ctrl('c') == Did::moved);
    CHECK(f.clipboard == "two");
    CHECK(f.ctrl('x') == Did::changed);
    CHECK(f.text == "one ");
    f.key(ui::Key::home);
    f.ctrl('v');
    CHECK(f.text == "twoone ");
    CHECK(f.edit.cursor(f.text) == 3);
    // Nothing usable: also the marked part stays.
    f.ctrl('a');
    f.clipboard = "\xE4\xBD\xA0";
    CHECK(f.ctrl('v') == Did::moved);
    CHECK(f.text == "twoone ");
    CHECK(f.marked() == "twoone ");
    // As much as fits.
    f.clipboard = std::string(100, 'x');
    f.ctrl('v');
    CHECK(f.text == std::string(40, 'x'));
    CHECK(f.ctrl('z') == Did::moved);  // no letter
    CHECK(f.text.size() == 40);
    // Without tools (a test, a screen outside the program) the keys do nothing.
    ui::InputEvent v;
    v.key = ui::Key::character;
    v.character = 'v';
    v.ctrl = true;
    CHECK(f.edit.key(f.text, v, f.rule, nullptr) == Did::moved);
}

TEST_CASE("text field: which signs are taken", "[ui][text-edit]") {
    // The same sign in the fonts of the English and of the German data.
    CHECK(ui::text_sign('?', TextSigns::german) == "?");
    CHECK(ui::text_sign('"', TextSigns::game) == "\"");
    CHECK(ui::text_sign('[', TextSigns::game) == "[");
    for (const char c : std::string_view{"[]{}#$|"}) {  // the German fonts draw a letter there
        CHECK(ui::text_sign(static_cast<std::uint32_t>(c), TextSigns::german).empty());
        CHECK(ui::text_sign(static_cast<std::uint32_t>(c), TextSigns::own_german).empty());
        CHECK(ui::text_sign(static_cast<std::uint32_t>(c), TextSigns::original).size() == 1);
    }
    // Every language: a letter its fonts have is the sign that shows it, and that sign itself is not taken; so what is
    // typed, seen, copied and found is one text (#2147).
    for (const DataLanguage data :
         {DataLanguage::german, DataLanguage::french, DataLanguage::spanish, DataLanguage::italian}) {
        CAPTURE(static_cast<int>(data));
        const TextSigns names = ui::name_signs(data);
        for (std::uint32_t c = 0x20; c < 0x100; ++c) {
            CAPTURE(c);
            const std::string sign = ui::text_sign(c, names);
            const auto letter = std::ranges::find(render::font_letters(data), c, &render::FontLetter::latin1);
            if (letter != render::font_letters(data).end()) {
                CHECK(sign == std::string(1, letter->sign));
                CHECK(ui::copied_text(sign, names) == render::font_text_to_utf8(sign, data));
                CHECK(ui::pasted_text(ui::copied_text(sign, names), names, false) == sign);
            } else if (c < 0x7F && !sign.empty()) {
                CHECK(ui::copied_text(sign, names) == std::string(1, static_cast<char>(c)));
            }
        }
    }
    CHECK(ui::pasted_text("A&B d\xC3\xA9j\xC3\xA0", TextSigns::french, false) == "AB d#j&");
    CHECK(ui::text_sign('&', TextSigns::spanish).empty());  // these fonts draw an i there
    for (const TextSigns names : {TextSigns::french, TextSigns::spanish, TextSigns::italian}) {
        CHECK(ui::pasted_text("Sigüenza Äß", names, false) == "Siguenza A");  // no umlauts: the plain letters
    }
    CHECK(ui::name_signs(DataLanguage::english) == TextSigns::game);
    CHECK(ui::own_signs(DataLanguage::french) == TextSigns::own);
    CHECK(ui::own_signs(DataLanguage::german) == TextSigns::own_german);
    CHECK(ui::text_sign(0xFC, TextSigns::german) == "#");
    CHECK(ui::text_sign(0xFC, TextSigns::own_german) == "ü");
    CHECK(ui::text_sign(0xFC, TextSigns::game).empty());
    // An accent the fonts do not have everywhere: its plain letter, so that a search finds the word (#1565).
    CHECK(ui::text_sign(0xE9, TextSigns::own) == "e");
    CHECK(ui::text_sign(0xC9, TextSigns::game) == "E");
    CHECK(ui::text_sign(0xF1, TextSigns::german) == "n");
    CHECK(ui::text_sign(0xE9, TextSigns::original).empty());
    CHECK(ui::text_sign(0xD7, TextSigns::own).empty());
    CHECK(ui::text_sign('~', TextSigns::own).empty());
    CHECK(ui::text_sign(0x201E, TextSigns::own) == "\"");  // a curly quote
    CHECK(ui::text_sign(0x2019, TextSigns::game) == "'");
    CHECK(ui::text_sign(0x2019, TextSigns::original).empty());
    CHECK(ui::text_sign(0x2014, TextSigns::own) == "-");
}

TEST_CASE("text field: pasted text is cleaned", "[ui][text-edit]") {
    const auto own = [](std::string_view text) { return ui::pasted_text(text, TextSigns::own, false); };
    CHECK(own("„Who?“ – it’s … me") == "\"Who?\" - it's ... me");
    CHECK(own("a\r\nb\n\nc\n") == "a b c");
    CHECK(own("\n\ta") == " a");
    CHECK(own("a\tb\x01\x7F") == "a b");
    CHECK(own("u\xCC\x88"
              "ber U\xCC\x88") == "über Ü");  // the dots as a character of their own
    CHECK(own("x\xCC\x88") == "x");
    CHECK(own("e\xCC\x81 n\xCC\x83") == "e n");
    // Accents of their own: the letter the fonts have, as when it is typed.
    CHECK(ui::pasted_text("e\xCC\x81 e\xCC\x80 e\xCC\x82 i\xCC\x88 c\xCC\xA7 a\xCC\x80", TextSigns::french, false) ==
          ui::pasted_text("é è ê ï ç à", TextSigns::french, false));
    CHECK(ui::pasted_text("e\xCC\x81", TextSigns::french, false) == "#");
    CHECK(ui::pasted_text("n\xCC\x83 A\xCC\x81 U\xCC\x81", TextSigns::spanish, false) ==
          ui::pasted_text("ñ Á Ú", TextSigns::spanish, false));
    CHECK(ui::pasted_text("o\xCC\x80", TextSigns::italian, false) == "|");
    CHECK(ui::pasted_text("u\xCC\x88 E\xCC\x81", TextSigns::game, false) == "u E");
    CHECK(own("\xFF\xC3") == "");  // no UTF-8
    CHECK(own("caf\xC3\xA9 \xF0\x9F\x98\x80!") == "cafe !");
    CHECK(ui::pasted_text("a\r\nb\rc\n", TextSigns::own, true) == "a\nb\nc\n");
    CHECK(ui::pasted_text("Müßig [1]", TextSigns::german, false) == "M#|ig 1");
    CHECK(ui::pasted_text("u\xCC\x88", TextSigns::german, false) == "#");
    CHECK(ui::pasted_text(std::string(1'000'000, 'a'), TextSigns::own, false).size() == ui::kPasteMax);
    // And back for other programs.
    CHECK(ui::copied_text("M#|ig", TextSigns::german) == "Müßig");
    CHECK(ui::copied_text("[1]", TextSigns::game) == "[1]");
    CHECK(ui::copied_text("ä\nb", TextSigns::own) == "ä\nb");
}

TEST_CASE("text field: the mouse sets the cursor, marks, and takes a word with a double click", "[ui][text-edit]") {
    Field f("one two three");
    const render::Rect field{100, 50, 200, 16};
    const auto send = [&](ui::InputEvent::Type type, std::int32_t x, int clicks = 1) {
        ui::InputEvent e;
        e.type = type;
        e.pos = {x, 55};
        e.clicks = clicks;
        return f.edit.mouse(e, field, f.text, [&](render::Point at) { return ui::sign_at(f.text, at.x - 100, six); });
    };
    using Type = ui::InputEvent::Type;
    CHECK(send(Type::mouse_down, 100 + 3 * 6 + 1));
    CHECK(f.edit.cursor(f.text) == 3);
    CHECK(send(Type::mouse_move, 100 + 7 * 6 + 1));
    CHECK(f.marked() == " two");
    CHECK(send(Type::mouse_move, 900));  // beside the field the marking goes on
    CHECK(f.marked() == " two three");
    CHECK(send(Type::mouse_up, 900));
    CHECK_FALSE(send(Type::mouse_move, 110));
    CHECK_FALSE(send(Type::mouse_up, 110));
    CHECK(f.marked() == " two three");
    CHECK(send(Type::mouse_down, 100 + 5 * 6, 2));
    CHECK(f.marked() == "two");
    CHECK_FALSE(send(Type::mouse_down, 20));
}

TEST_CASE("text field: a long line shows the part with the cursor", "[ui][text-edit]") {
    const std::string text = "abcdefghijklmnopqrstuvwxyz";
    const auto seen = [&](std::size_t cursor) {
        const ui::LineView v = ui::line_view(text, cursor, 60, six);  // ten letters
        INFO("cursor " << cursor);
        CHECK(v.from <= cursor);
        CHECK(cursor <= v.to);
        const std::string shown = std::string{v.lead} + text.substr(v.from, v.to - v.from);
        CHECK(six(shown) + (v.to == text.size() ? 6 : 0) <= 60);
        return shown;
    };
    CHECK(seen(text.size()) == "...uvwxyz");
    CHECK(seen(0) == "abcdefghij");
    for (std::size_t k = 0; k <= text.size(); ++k) {
        seen(k);
    }
    CHECK(ui::line_view("abc", 1, 60, six).to == 3);
}

TEST_CASE("text field: lines break at blanks and at line breaks", "[ui][text-edit]") {
    using Lines = std::vector<ui::TextLine>;
    CHECK(ui::text_lines("", 60, six) == Lines{{0, 0}});
    CHECK(ui::text_lines("one two three", 48, six) == Lines{{0, 7}, {8, 13}});
    CHECK(ui::text_lines("a\n\nb\n", 60, six) == Lines{{0, 1}, {2, 2}, {3, 4}, {5, 5}});
    CHECK(ui::text_lines("abcdefgh", 24, six) == Lines{{0, 4}, {4, 8}});
    CHECK(ui::text_lines("abcdefgh", 0, six).size() == 8);  // no room at all: a letter in each
    const auto lines = ui::text_lines("one two three", 48, six);
    CHECK(ui::line_of(lines, 7) == 0);  // behind the last letter of the first line
    CHECK(ui::line_of(lines, 8) == 1);
    Field f("a", 40, true);
    CHECK(f.key(ui::Key::enter) == Did::nothing);
    CHECK(f.key(ui::Key::enter, true) == Did::changed);
    f.type("b");
    CHECK(f.text == "a\nb");
    Field single("a");
    CHECK(single.key(ui::Key::enter, true) == Did::nothing);
}

// Random keys, clicks and pasted bytes: the text stays UTF-8 that the font can draw, within its limit, the cursor
// between two characters and in the shown part.
TEST_CASE("text field: random input never breaks the text", "[ui][text-edit]") {
    std::mt19937 random(1459);  // NOLINT(cert-msc32-c,cert-msc51-cpp): the same input at every run
    const auto below = [&random](std::uint32_t n) { return static_cast<std::uint32_t>(random() % n); };
    constexpr std::array kKeys{ui::Key::left,      ui::Key::right, ui::Key::home,  ui::Key::end, ui::Key::del,
                               ui::Key::backspace, ui::Key::space, ui::Key::enter, ui::Key::tab, ui::Key::other};
    constexpr std::array kPieces{"ä", "ß", "a", " ", "\n", "\xCC\x88", "\xC3", "\x80", "\xF0\x9F\x98\x80",
                                 "[", "“", "…"};
    for (const TextSigns signs : {TextSigns::own, TextSigns::own_german, TextSigns::game, TextSigns::german,
                                  TextSigns::french, TextSigns::spanish, TextSigns::italian}) {
        for (const bool lines : {false, true}) {
            Field f("", 37, lines, signs);
            for (int step = 0; step < 20000; ++step) {
                const std::uint32_t what = below(10);
                if (what < 4) {
                    f.key(ui::Key::character, below(2) == 0, below(6) == 0, static_cast<char>(below(256)));
                } else if (what < 8) {
                    f.key(kKeys[below(static_cast<std::uint32_t>(kKeys.size()))], below(2) == 0, below(3) == 0,
                          static_cast<char>(below(256)));
                } else if (what == 8) {
                    f.clipboard.clear();
                    for (std::uint32_t n = below(12); n > 0; --n) {
                        f.clipboard += below(3) == 0
                                           ? std::string(1, static_cast<char>(below(256)))
                                           : std::string{kPieces[below(static_cast<std::uint32_t>(kPieces.size()))]};
                    }
                    f.ctrl('v');
                } else {
                    f.edit.put(f.text, below(50), below(2) == 0);
                }
                const std::size_t cursor = f.edit.cursor(f.text);
                const auto [from, to] = f.edit.marked(f.text);
                const ui::LineView view = ui::line_view(f.text, cursor, 60, six);
                const auto rows = ui::text_lines(f.text, 60, six);
                const bool good = f.text.size() <= 37 && is_utf8(f.text) && from <= to && to <= f.text.size() &&
                                  is_utf8(std::string_view{f.text}.substr(0, cursor)) &&
                                  is_utf8(std::string_view{f.text}.substr(from, to - from)) && view.from <= cursor &&
                                  cursor <= view.to && rows.back().to == f.text.size() &&
                                  (lines || f.text.find('\n') == std::string::npos) &&
                                  f.text.find_first_of(std::string{"\t\r\x7F\x01~"}) == std::string::npos;
                if (!good) {
                    INFO("step " << step << ", signs " << static_cast<int>(signs) << ", text '" << f.text << "'");
                    REQUIRE(good);
                }
            }
        }
    }
}
