// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Which text can be a script, and how words of a script are written into the log (#981, #1043). Rules and reasons:
// docs/design/scripting.md, section 4.
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <format>
#include <span>
#include <string>
#include <string_view>

#include "openmoo2/scripting/script_host.hpp"

namespace openmoo2::scripting {

namespace {

// Length of the UTF-8 character at `at`, 0 if the bytes there are none (overlong forms, surrogates, above U+10FFFF).
std::size_t utf8_length(std::string_view text, std::size_t at) {
    const auto byte = [&](std::size_t i) -> unsigned {
        return i < text.size() ? static_cast<unsigned char>(text[i]) : 0U;
    };
    const auto follows = [&](std::size_t i) { return (byte(i) & 0xC0U) == 0x80U; };
    const unsigned first = byte(at);
    if (first < 0x80U) {
        return 1;
    }
    if (first >= 0xC2U && first <= 0xDFU) {
        return follows(at + 1) ? 2 : 0;
    }
    if (first >= 0xE0U && first <= 0xEFU) {
        const unsigned second = byte(at + 1);
        const bool valid = !(first == 0xE0U && second < 0xA0U) && !(first == 0xEDU && second > 0x9FU);
        return valid && follows(at + 1) && follows(at + 2) ? 3 : 0;
    }
    if (first >= 0xF0U && first <= 0xF4U) {
        const unsigned second = byte(at + 1);
        const bool valid = !(first == 0xF0U && second < 0x90U) && !(first == 0xF4U && second > 0x8FU);
        return valid && follows(at + 1) && follows(at + 2) && follows(at + 3) ? 4 : 0;
    }
    return 0;
}

// The number of a character whose bytes utf8_length() has found to be right.
std::uint32_t code_point(std::string_view bytes) {
    constexpr std::array<std::uint32_t, 5> kFirstBits{0, 0x7F, 0x1F, 0x0F, 0x07};
    std::uint32_t code = static_cast<unsigned char>(bytes[0]) & kFirstBits.at(bytes.size());
    for (const char next : bytes.substr(1)) {
        code = code << 6U | (static_cast<unsigned char>(next) & 0x3FU);
    }
    return code;
}

// First and last number of a group of characters.
struct Group {
    std::uint32_t first = 0;
    std::uint32_t last = 0;
};
constexpr bool within(std::span<const Group> groups, std::uint32_t code) {
    return code >= groups.front().first &&
           std::ranges::any_of(groups, [code](Group group) { return code >= group.first && code <= group.last; });
}

// Characters that turn the direction of the writing: an editor shows such a line in another order than Lua reads it.
constexpr std::array<Group, 4> kTurning{{{0x061C, 0x061C}, {0x200E, 0x200F}, {0x202A, 0x202E}, {0x2066, 0x2069}}};

// Characters that end a line or cannot be seen: control characters, spaces without width, fillers of Hangul and Khitan,
// empty Braille, choices of variants, joiners of hieroglyphs, signs for notes and labels, and numbers that are no
// characters.
constexpr std::array<Group, 25> kInvisible{
    {{0x00, 0x1F},       {0x7F, 0x9F},       {0xAD, 0xAD},       {0x034F, 0x034F},   {0x115F, 0x1160},
     {0x17B4, 0x17B5},   {0x180B, 0x180F},   {0x200B, 0x200D},   {0x2028, 0x2029},   {0x2060, 0x2065},
     {0x206A, 0x206F},   {0x2800, 0x2800},   {0x3164, 0x3164},   {0xFDD0, 0xFDEF},   {0xFE00, 0xFE0F},
     {0xFEFF, 0xFEFF},   {0xFFA0, 0xFFA0},   {0xFFF0, 0xFFFB},   {0xFFFE, 0xFFFF},   {0x13430, 0x1343F},
     {0x16FE4, 0x16FE4}, {0x1BCA0, 0x1BCA3}, {0x1D159, 0x1D159}, {0x1D173, 0x1D17A}, {0xE0000, 0xE0FFF}}};

// Those of them that languages and emoji need: Persian, Sinhala and others join and part letters with them, Khmer and
// Thai part words, Mongolian, Japanese names and emoji choose a form. They belong behind a sign of such a writing.
constexpr std::array<Group, 4> kJoiners{{{0x180B, 0x180F}, {0x200B, 0x200D}, {0xFE00, 0xFE0F}, {0xE0100, 0xE01EF}}};
constexpr int kMaxJoiners = 2;  // in a row: an emoji with a chosen form that is joined to the next one

// Control characters and the two signs of Unicode that end a line or a paragraph: programs show them in different ways.
constexpr std::array<Group, 3> kControls{{{0x00, 0x1F}, {0x7F, 0x9F}, {0x2028, 0x2029}}};

// What a script text may hold of them, because Lua and every other program read it alike: tab, the line end 0x0A, and
// 0x0D directly in front of 0x0A.
bool plain_space(std::string_view text, std::size_t at) {
    return text[at] == '\t' || text[at] == '\n' || text.substr(at, 2) == "\r\n";
}

// Accents, points and tones that are stacked over or under the letter before them; piles of them cover other lines. All
// that Unicode 16 gives a place there, and those of Thai and Lao that have one without a number for it. (Most editors
// show other vowel signs that do not belong to the letter before them on a letter of their own.)
// clang-format off
constexpr std::array<Group, 121> kMarks{{
    {0x0300, 0x036F}, {0x0483, 0x0489}, {0x0591, 0x05BD}, {0x05BF, 0x05BF}, {0x05C1, 0x05C2}, {0x05C4, 0x05C5},
    {0x05C7, 0x05C7}, {0x0610, 0x061A}, {0x064B, 0x065F}, {0x0670, 0x0670}, {0x06D6, 0x06DC}, {0x06DF, 0x06E4},
    {0x06E7, 0x06E8}, {0x06EA, 0x06ED}, {0x0711, 0x0711}, {0x0730, 0x074A}, {0x07EB, 0x07F3}, {0x07FD, 0x07FD},
    {0x0816, 0x0819}, {0x081B, 0x0823}, {0x0825, 0x0827}, {0x0829, 0x082D}, {0x0859, 0x085B}, {0x0897, 0x089F},
    {0x08CA, 0x08E1}, {0x08E3, 0x08FF}, {0x0951, 0x0954}, {0x09FE, 0x09FE}, {0x0C55, 0x0C56}, {0x0E31, 0x0E31},
    {0x0E34, 0x0E3A}, {0x0E47, 0x0E4E}, {0x0EB1, 0x0EB1}, {0x0EB4, 0x0EBC}, {0x0EC8, 0x0ECE},
    {0x0F18, 0x0F19}, {0x0F35, 0x0F35}, {0x0F37, 0x0F37},
    {0x0F39, 0x0F39}, {0x0F71, 0x0F72}, {0x0F74, 0x0F74}, {0x0F7A, 0x0F7D}, {0x0F80, 0x0F80}, {0x0F82, 0x0F83},
    {0x0F86, 0x0F87}, {0x0FC6, 0x0FC6}, {0x108D, 0x108D}, {0x135D, 0x135F}, {0x17DD, 0x17DD}, {0x18A9, 0x18A9},
    {0x1939, 0x193B}, {0x1A17, 0x1A18}, {0x1A75, 0x1A7C}, {0x1A7F, 0x1A7F}, {0x1AB0, 0x1AFF}, {0x1B6B, 0x1B73},
    {0x1CD0, 0x1CD2}, {0x1CD4, 0x1CE0}, {0x1CE2, 0x1CE8}, {0x1CED, 0x1CED}, {0x1CF4, 0x1CF4}, {0x1CF8, 0x1CF9},
    {0x1DC0, 0x1DFF}, {0x20D0, 0x20FF}, {0x2CEF, 0x2CF1}, {0x2DE0, 0x2DFF}, {0x302A, 0x302F}, {0x3099, 0x309A},
    {0xA66F, 0xA672}, {0xA674, 0xA67D}, {0xA69E, 0xA69F}, {0xA6F0, 0xA6F1}, {0xA8E0, 0xA8F1}, {0xA92B, 0xA92D},
    {0xAAB0, 0xAAB0}, {0xAAB2, 0xAAB4}, {0xAAB7, 0xAAB8}, {0xAABE, 0xAABF}, {0xAAC1, 0xAAC1}, {0xFB1E, 0xFB1E},
    {0xFE20, 0xFE2F}, {0x101FD, 0x101FD}, {0x102E0, 0x102E0}, {0x10376, 0x1037A}, {0x10A0D, 0x10A0D},
    {0x10A0F, 0x10A0F}, {0x10A38, 0x10A3A}, {0x10AE5, 0x10AE6}, {0x10D24, 0x10D27}, {0x10D69, 0x10D6D},
    {0x10EAB, 0x10EAC}, {0x10EFD, 0x10EFF}, {0x10F46, 0x10F50}, {0x10F82, 0x10F85}, {0x11100, 0x11102},
    {0x11366, 0x1136C}, {0x11370, 0x11374}, {0x1145E, 0x1145E}, {0x16AF0, 0x16AF4}, {0x16B30, 0x16B36},
    {0x16FF0, 0x16FF1}, {0x1BC9E, 0x1BC9E}, {0x1D165, 0x1D169}, {0x1D16D, 0x1D172}, {0x1D17B, 0x1D182},
    {0x1D185, 0x1D18B}, {0x1D1AA, 0x1D1AD}, {0x1D242, 0x1D244}, {0x1E000, 0x1E006}, {0x1E008, 0x1E018},
    {0x1E01B, 0x1E021}, {0x1E023, 0x1E024}, {0x1E026, 0x1E02A}, {0x1E08F, 0x1E08F}, {0x1E130, 0x1E136},
    {0x1E2AE, 0x1E2AE}, {0x1E2EC, 0x1E2EF}, {0x1E4EC, 0x1E4EF}, {0x1E5EE, 0x1E5EF}, {0x1E8D0, 0x1E8D6},
    {0x1E944, 0x1E949}}};
// clang-format on
constexpr int kMaxMarks = 6;  // on one letter: languages need up to three or four, six do not reach the next line

// Characters that leave a gap. What stands behind too many of them in one line is out of sight.
constexpr std::array<Group, 9> kBlanks{{{0x09, 0x09},
                                        {0x20, 0x20},
                                        {0xA0, 0xA0},
                                        {0x1680, 0x1680},
                                        {0x2000, 0x200A},
                                        {0x202F, 0x202F},
                                        {0x205F, 0x205F},
                                        {0x3000, 0x3000},
                                        {0x13441, 0x13442}}};
constexpr std::size_t kLeastGap = 8;   // columns in a row; the shorter ones between words do not count
constexpr std::size_t kMaxGaps = 120;  // columns of all gaps of a line together, the one at its beginning too

// The columns that editors show for a blank, at most.
constexpr std::size_t columns(std::uint32_t blank) {
    return blank == '\t' ? 8 : blank == 0x3000U || blank == 0x13441U ? 2 : 1;
}

// Where the bracket stands that would be one sign of Lua together with the one at `at` without the characters between
// them that are not ASCII; npos if there is none. With one that is hardly seen, a line looks like the start or the end
// of a comment and is none. Two "[" begin a comment only behind "--", so nothing of the kind may stand there either;
// two "]" end one everywhere.
std::size_t parted_bracket(std::string_view text, std::size_t at) {
    const auto foreign = [text](std::size_t i) { return static_cast<unsigned char>(text[i]) >= 0x80U; };
    std::size_t first = at;
    bool strange = false;
    while (first > 0 && (text[first - 1] == '=' || foreign(first - 1))) {
        --first;
        strange = strange || foreign(first);
    }
    if (first == 0 || text[first - 1] != text[at]) {
        return std::string_view::npos;
    }
    --first;
    std::size_t behind = first;  // the end of the "--" that would belong to it
    while (text[at] == '[' && behind > 0 && foreign(behind - 1)) {
        --behind;
        strange = true;
    }
    return strange && (text[at] == ']' || text.substr(0, behind).ends_with("--")) ? first : std::string_view::npos;
}

// Single signs that look like "[[" or "]]".
constexpr std::array<Group, 2> kDoubleBrackets{{{0x27E6, 0x27E7}, {0x301A, 0x301B}}};

// Letters and digits that are written from right to left (Hebrew, Arabic and others), with the places that Unicode
// keeps for more of them. An editor turns the numbers and signs between two of them around.
constexpr std::array<Group, 5> kRightToLeft{
    {{0x0590, 0x08FF}, {0xFB1D, 0xFDFF}, {0xFE70, 0xFEFE}, {0x10800, 0x10FFF}, {0x1E800, 0x1EFFF}}};

// Follows the text of a script as Lua's scanner does, as far as comments and texts are concerned. For a text that Lua
// can compile it is exact; any other one never runs.
class Scanner {
public:
    enum class Part : std::uint8_t {
        blank,    // a blank or the end of a line between code
        code,     // everything that Lua runs, quotes and the start of a long text included
        comment,  // the start of a comment
        inside,   // in a comment or a text
        end,      // the sign that ends one
    };

    // What the character at `at` belongs to. Called for every character, one after the other.
    Part next(std::string_view text, std::size_t at) {
        if (at < until_) {
            return part_;
        }
        until_ = at + 1;
        part_ = part(text, at);
        return part_;
    }

private:
    enum class State : std::uint8_t { code, line_comment, quoted, long_text };

    // Whether "[[", "[=[" ... begins at `at`; then the scanner is in it.
    bool open_long(std::string_view text, std::size_t at) {
        const std::size_t second =
            at < text.size() && text[at] == '[' ? text.find_first_not_of('=', at + 1) : text.npos;
        if (second == text.npos || text[second] != '[') {
            return false;
        }
        state_ = State::long_text;
        closing_ = "]" + std::string(second - at - 1, '=') + "]";
        until_ = second + 1;
        return true;
    }

    Part part(std::string_view text, std::size_t at) {
        const char c = text[at];
        switch (state_) {
            case State::code:
                if (text.substr(at, 2) == "--") {
                    if (!open_long(text, at + 2)) {
                        state_ = State::line_comment;
                        until_ = at + 2;
                    }
                    return Part::comment;
                }
                if (c == '"' || c == '\'') {
                    state_ = State::quoted;
                    closing_ = c;
                    return Part::code;
                }
                if (open_long(text, at)) {
                    return Part::code;
                }
                return c == ' ' || c == '\t' || c == '\r' || c == '\n' ? Part::blank : Part::code;
            case State::line_comment:
                if (c != '\n') {
                    return Part::inside;
                }
                state_ = State::code;
                return Part::blank;
            case State::quoted:
                if (c == '\\') {
                    until_ = at + 2;  // the next one ends nothing; lines go on only behind a "\"
                    return Part::inside;
                }
                break;
            case State::long_text:
                break;
        }
        if (!text.substr(at).starts_with(closing_)) {
            return Part::inside;
        }
        state_ = State::code;
        until_ = at + closing_.size();
        return Part::end;
    }

    State state_ = State::code;
    Part part_ = Part::blank;
    std::size_t until_ = 0;  // the characters before it belong to `part_`
    std::string closing_;    // what ends the text or the long comment
};

// Letters from right to left are allowed where they cannot turn code around: in comments and texts with no code behind
// them in the same line. Looks at one line at a time.
class Direction {
public:
    // Why the character at `at` cannot stand there, empty if it can.
    std::string look(std::string_view text, std::size_t at, std::uint32_t code) {
        const Scanner::Part part = scanner_.next(text, at);
        if (code == '\n') {
            letter_ = turns_ = false;
            turned_ = brackets_ = text.npos;
            return {};
        }
        if (within(kRightToLeft, code) && turned_ == text.npos) {
            turned_ = at;
            if (part != Scanner::Part::inside) {
                return std::format("the script has a letter from right to left at byte {} that is in no comment", at);
            }
            // An editor takes the direction of a line from its first letter.
            if (turns_ && !letter_) {
                return std::format(
                    "the script has letters from right to left at byte {} behind numbers, texts or the end of a "
                    "comment; "
                    "{}",
                    at, kAdvice);
            }
        }
        letter_ = letter_ || (code >= 'a' && code <= 'z') || (code >= 'A' && code <= 'Z');
        turns_ = turns_ || part == Scanner::Part::end || (part == Scanner::Part::code && code >= '0' && code <= '9');
        if (part == Scanner::Part::inside && (code == '[' || code == ']')) {
            const std::size_t second = text.find_first_not_of('=', at + 1);
            // Such letters turn brackets around as well: an end looks like a start.
            brackets_ = second != text.npos && text[second] == text[at] ? at : brackets_;
        }
        if (turned_ == text.npos) {
            return {};
        }
        if (part == Scanner::Part::code || part == Scanner::Part::comment) {
            return std::format(
                "the script has letters from right to left at byte {} and code or a comment behind them; {}", turned_,
                kAdvice);
        }
        if (brackets_ != text.npos) {
            return std::format(
                "the script has letters from right to left at byte {} and two brackets at byte {} that look "
                "like the start or the end of a comment; put a space between the brackets",
                turned_, brackets_);
        }
        return {};
    }

private:
    static constexpr std::string_view kAdvice =
        "put a comment into a line of its own; in a text, write such letters as \\u{...}";
    Scanner scanner_;
    // Of the line until here:
    bool letter_ = false;                            // a letter from left to right
    bool turns_ = false;                             // a digit in code, or a text or long comment that ended
    std::size_t turned_ = std::string_view::npos;    // the first letter from right to left
    std::size_t brackets_ = std::string_view::npos;  // two brackets in a comment or a text that end nothing
};

// Looks at the characters one after the other. Why one of them cannot stand there, and its place in `at`; empty if all
// can.
std::string refused_character(std::string_view text, std::size_t& at) {
    std::size_t gap = 0;   // columns of blanks in a row until here
    std::size_t gaps = 0;  // columns of the wide gaps before it in this line
    int marks = 0;         // since the last letter
    int joiners = 0;       // since the last character that is seen
    bool carrier = false;  // whether that one is no ASCII and no blank, so that a joiner may follow
    bool empty = true;     // nothing but blanks in this line until here
    bool dashes = false;   // "--" stands directly before, or with nothing but thin blanks and marks between
    Direction direction;
    for (at = 0; at < text.size();) {
        if (text[at] == '\0') {
            return std::format("the script has a zero byte at {}", at);
        }
        const std::size_t length = utf8_length(text, at);
        if (length == 0) {
            return std::format("the script is not valid UTF-8 at byte {}; save the file as UTF-8", at);
        }
        const std::uint32_t code = code_point(text.substr(at, length));
        if (within(kTurning, code)) {
            return std::format("the script has a character that turns the writing at byte {} (U+{:04X}); leave it out",
                               at, code);
        }
        if (within(kControls, code) && !plain_space(text, at)) {
            return std::format("the script has a control character at byte {} (U+{:04X})", at, code);
        }
        const bool joiner = within(kJoiners, code);
        joiners = joiner ? joiners + 1 : 0;
        if (joiner ? !carrier || joiners > kMaxJoiners : within(kInvisible, code) && !plain_space(text, at)) {
            return std::format("the script has a character that nobody sees at byte {} (U+{:04X}); {}", at, code,
                               code == 0xFEFFU ? "save the file as UTF-8 without BOM" : "leave it out");
        }
        if (within(kMarks, code)) {
            if (++marks > kMaxMarks) {
                return std::format("the script has more than {} accents on one letter at byte {}", kMaxMarks, at);
            }
        } else if (!joiner) {
            marks = 0;
        }
        if (code == '[' || code == ']') {
            if (const std::size_t first = parted_bracket(text, at); first != std::string_view::npos) {
                return std::format(
                    "the script has two brackets at byte {} that look like the {} of a comment and are none; "
                    "put a space between them",
                    first, code == '[' ? "start" : "end");
            }
        }
        if (std::string why = direction.look(text, at, code); !why.empty()) {
            return why;
        }
        const bool blank = within(kBlanks, code);
        if (within(kDoubleBrackets, code) && (empty || dashes)) {
            return std::format(
                "the script has a sign at byte {} (U+{:04X}) that looks like two brackets; put a word before it", at,
                code);
        }
        dashes = code < 0x80U ? text.substr(0, at + 1).ends_with("--") : dashes && (blank || within(kMarks, code));
        empty = code == '\n' || (empty && blank);
        carrier = joiner || (code >= 0x80U && !blank);
        if (code == '\n') {
            gap = 0;
            gaps = 0;
        } else if (blank) {
            gap += columns(code);
        } else if (code != '\r') {
            gaps += gap >= kLeastGap ? gap : 0;
            gap = 0;
            if (gaps > kMaxGaps) {
                return std::format(
                    "the script has gaps of {} columns in the line before byte {}, at most {} are allowed", gaps, at,
                    kMaxGaps);
            }
        }
        at += length;
    }
    return {};
}

}  // namespace

std::string check_script_text(std::string_view text) {
    if (text.size() > kMaxScriptBytes) {
        return std::format("the script has {} bytes, at most {} are allowed", text.size(), kMaxScriptBytes);
    }
    if (text.starts_with('\x1b')) {
        return "the script is compiled code, only text is allowed";
    }
    std::size_t at = 0;
    const std::string why = refused_character(text, at);
    return why.empty() ? why : std::format("line {}: {}", 1 + std::ranges::count(text.substr(0, at), '\n'), why);
}

std::string clean_text(std::string_view text, std::size_t max_bytes) {
    std::string out;
    std::size_t at = 0;
    int marks = 0;  // since the last letter
    while (at < text.size() && at < max_bytes) {
        const std::size_t length = utf8_length(text, at);
        if (length == 0) {
            out += std::format("\\x{:02x}", static_cast<unsigned char>(text[at]));
            ++at;
            continue;
        }
        const std::uint32_t code = code_point(text.substr(at, length));
        marks = within(kMarks, code) ? marks + 1 : 0;
        if (!within(kInvisible, code) && !within(kTurning, code) && marks <= kMaxMarks) {
            out += text.substr(at, length);
        } else {
            out += code < 0x80U ? std::format("\\x{:02x}", code) : std::format("\\u{{{:x}}}", code);
        }
        at += length;
    }
    return at < text.size() ? out + std::format("...({} bytes)", text.size()) : out;
}

}  // namespace openmoo2::scripting
