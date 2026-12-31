// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The text field of the Remake (#1459, docs/design/text-fields.md): cursor, marking, copy and paste, one or several
// lines. The screens keep their text and hand it over with every key; Classic types as the original and never comes
// here.
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "openmoo2/core/data_language.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/ui/input.hpp"

namespace openmoo2::ui {

// Which signs a field takes, by what its font can draw (#874).
enum class TextSigns : std::uint8_t {
    original,  // Classic: 0x20 to 0x7E without the underscore, as the original's fields
    game,      // a name of the game in the Remake: 0x20 to 0x7D without the underscore and `|`, which the font of
               // the ruler's and the stars' names does not have
    german,    // the same with German data: its fonts draw the umlauts in the place of seven signs, `[ ] { } # $ |`
    french,    // with French, Spanish and Italian data the same way: their fonts draw letters in the place of other
    spanish,   // signs (render::font_letters), so the letters are taken and those signs are not
    italian,
    own,         // a text of the Remake's own windows, UTF-8: 0x20 to 0x7D and the umlauts
    own_german,  // the same with German data: without those seven signs
};
[[nodiscard]] constexpr bool is_utf8_text(TextSigns signs) noexcept {
    return signs == TextSigns::own || signs == TextSigns::own_german;
}

// What the fields of the Remake take with data of this language: the one place that decides it
// (docs/design/data-language.md "Names in a game").
[[nodiscard]] TextSigns name_signs(DataLanguage data) noexcept;
[[nodiscard]] TextSigns own_signs(DataLanguage data) noexcept;

// A character of the keyboard as the field stores it, "" when it does not take it. Curly quotes and long dashes become
// the plain ones the fonts have (not in Classic).
[[nodiscard]] std::string text_sign(std::uint32_t character, TextSigns signs);
// Text out of another program as the field may take it: without signs it cannot draw, a line break is a blank unless
// the field has `lines`. Looks at the first kPasteMax bytes only, so nothing of any size can hold the program up.
inline constexpr std::size_t kPasteMax = 16384;
[[nodiscard]] std::string pasted_text(std::string_view utf8, TextSigns signs, bool lines);
// The way back: stored text as UTF-8 for other programs.
[[nodiscard]] std::string copied_text(std::string_view stored, TextSigns signs);

// What the program gives to the fields of the Remake; the screens of Classic get none.
struct TextTools {
    TextSigns names = TextSigns::game;  // of a name that goes into a save
    TextSigns own = TextSigns::own;     // of the Remake's own texts
    std::function<std::string()> paste{};
    std::function<void(const std::string& utf8)> copy{};
};

// The limits of one field.
struct TextRule {
    TextSigns signs = TextSigns::own;
    // Whether `sign` still fits into `text` at the byte `at`.
    std::function<bool(const std::string& text, std::size_t at, std::string_view sign)> room{};
    bool lines = false;  // Shift + Enter and pasted line breaks make a new line
};

// The rule of a text of the Remake's own windows with at most `most` bytes.
[[nodiscard]] TextRule own_text_rule(const TextTools* tools, std::size_t most, bool lines = false);
// The same for a title: `most` letters, however many bytes each of them takes (#2825).
[[nodiscard]] TextRule title_rule(const TextTools* tools, std::size_t most);

// Pixels a piece of stored text takes.
using TextWidth = std::function<std::int32_t(std::string_view)>;

// Cursor and marking of one field. Positions are bytes between whole characters; as made, the cursor stands at the end.
class TextEdit {
public:
    enum class Did : std::uint8_t {
        nothing,  // not a key of the field
        moved,    // the field's key, the text is the same
        changed,
    };
    TextEdit() = default;
    // `fresh`: Backspace as the first key empties the field, as in the original.
    explicit TextEdit(bool fresh) noexcept : fresh_(fresh) {}

    // Letters, Backspace, Delete, Left, Right, Home, End, each with Shift and Ctrl; Ctrl + A, C, X and V. Ctrl +
    // Backspace takes a word, of a name of the game all (#1398).
    Did key(std::string& text, const InputEvent& event, const TextRule& rule, const TextTools* tools);
    // Puts `signs` (already in the field's own signs) in the place of the marked part, as many as fit; the cursor then
    // stands behind them. False and nothing changed when none fits.
    bool insert(std::string& text, std::string_view signs, const TextRule& rule);
    // The left button in `field`: sets the cursor, marks while it is held, a double click marks the word. `place`: the
    // byte under a point. True when the event was the field's.
    bool mouse(const InputEvent& event, const render::Rect& field, const std::string& text,
               const std::function<std::size_t(render::Point)>& place);
    // Another screen opens over the field and gets the release of the button (Screen::other_opens).
    void end_drag() noexcept { dragging_ = false; }
    [[nodiscard]] bool dragging() const noexcept { return dragging_; }  // text is being marked with the mouse
    // The cursor goes to byte `at`; with `mark` the marking follows it.
    void put(const std::string& text, std::size_t at, bool mark);

    [[nodiscard]] std::size_t cursor(std::string_view text) const noexcept;
    // First and last byte of the marked part; equal when nothing is marked.
    [[nodiscard]] std::pair<std::size_t, std::size_t> marked(std::string_view text) const noexcept;

private:
    static constexpr std::size_t kEnd = std::string_view::npos;
    bool erase_marked(std::string& text);
    std::size_t cursor_ = kEnd;
    std::size_t anchor_ = kEnd;  // where the marking began
    bool fresh_ = false;
    bool dragging_ = false;
};

// The next place between two whole characters behind or before `at`.
[[nodiscard]] std::size_t next_sign(std::string_view text, std::size_t at) noexcept;
[[nodiscard]] std::size_t previous_sign(std::string_view text, std::size_t at) noexcept;
// The place between two characters that is nearest to `x` pixels from the left of the text.
[[nodiscard]] std::size_t sign_at(std::string_view text, std::int32_t x, const TextWidth& width);

// The part of a long line that is shown so that the cursor stays in sight. `lead` stands before it ("..." when its
// beginning is cut off); the cursor's own sign has room behind it.
struct LineView {
    std::size_t from = 0;
    std::size_t to = 0;
    std::string_view lead{};
};
[[nodiscard]] LineView line_view(std::string_view text, std::size_t cursor, std::int32_t room, const TextWidth& width);

// A text of several lines: the bytes of each line, without the blank or break at its end. Lines break at blanks, a
// longer word where the line is full; there is always at least one.
struct TextLine {
    std::size_t from = 0;
    std::size_t to = 0;
    friend bool operator==(const TextLine&, const TextLine&) = default;
};
[[nodiscard]] std::vector<TextLine> text_lines(std::string_view text, std::int32_t room, const TextWidth& width);
// The last place that still belongs to a line: before its last sign when the line is cut inside a word, because the end
// of such a line is the beginning of the next one.
[[nodiscard]] std::size_t last_place(std::string_view text, const TextLine& line) noexcept;
// The line the cursor stands in.
[[nodiscard]] std::size_t line_of(const std::vector<TextLine>& lines, std::size_t cursor) noexcept;

}  // namespace openmoo2::ui
