// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The text field of the Remake: what its keys and the mouse do, and which signs it takes. No drawing here.
#include "openmoo2/ui/text_edit.hpp"

#include <algorithm>
#include <array>
#include <span>

#include "openmoo2/core/utf8.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/text_input.hpp"

namespace openmoo2::ui {
namespace {

// The umlauts and the sharp s: the Remake's own windows draw them with every data.
constexpr std::array<std::uint32_t, 7> kUmlauts{0xC4, 0xE4, 0xD6, 0xF6, 0xDC, 0xFC, 0xDF};

// The data whose fonts draw what the field stores.
constexpr DataLanguage data_of(TextSigns signs) noexcept {
    switch (signs) {
        case TextSigns::german:
        case TextSigns::own_german:
            return DataLanguage::german;
        case TextSigns::french:
            return DataLanguage::french;
        case TextSigns::spanish:
            return DataLanguage::spanish;
        case TextSigns::italian:
            return DataLanguage::italian;
        case TextSigns::original:
        case TextSigns::game:
        case TextSigns::own:
            break;
    }
    return DataLanguage::english;
}

constexpr bool follows(char c) noexcept {
    return (static_cast<unsigned char>(c) & 0xC0U) == 0x80U;
}

// Curly quotes, dashes and special blanks as the sign on the keyboard that means the same.
std::uint32_t plain_sign(std::uint32_t c) noexcept {
    if ((c >= 0x2018 && c <= 0x201B) || c == 0x2032 || c == 0xB4 || c == 0x2039 || c == 0x203A) {
        return '\'';
    }
    if ((c >= 0x201C && c <= 0x201F) || c == 0x2033 || c == 0xAB || c == 0xBB) {
        return '"';
    }
    if ((c >= 0x2010 && c <= 0x2015) || c == 0x2212) {
        return '-';
    }
    if (c == 0xA0 || (c >= 0x2000 && c <= 0x200A) || c == 0x202F || c == 0x3000) {
        return ' ';
    }
    return c;
}

// The character at `i`, which moves on behind it; bytes that are no character are passed over one by one and give 0.
std::uint32_t take_character(std::string_view utf8, std::size_t& i) noexcept {
    const auto lead = static_cast<unsigned char>(utf8[i]);
    const std::size_t size = lead < 0x80 ? 1 : lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : lead >= 0xC2 ? 2 : 0;
    if (size == 0 || i + size > utf8.size() || !is_utf8(utf8.substr(i, size))) {
        ++i;
        return 0;
    }
    std::uint32_t c = size == 1 ? lead : lead & (0x7FU >> size);
    for (std::size_t k = 1; k < size; ++k) {
        c = (c << 6U) | (static_cast<unsigned char>(utf8[i + k]) & 0x3FU);
    }
    i += size;
    return c;
}

// The Latin-1 letter out of its base letter and an accent of its own, as some systems write it; else 0.
std::uint32_t with_accent(std::uint32_t base, std::uint32_t accent) noexcept {
    struct Letters {
        std::uint32_t accent;
        std::string_view bases;              // capitals; the small letter stands 0x20 further on
        std::array<std::uint32_t, 5> codes;  // one for each of them
    };
    constexpr std::array<Letters, 6> kAccents{{{0x300, "AEIOU", {0xC0, 0xC8, 0xCC, 0xD2, 0xD9}},
                                               {0x301, "AEIOU", {0xC1, 0xC9, 0xCD, 0xD3, 0xDA}},
                                               {0x302, "AEIOU", {0xC2, 0xCA, 0xCE, 0xD4, 0xDB}},
                                               {0x303, "ANO", {0xC3, 0xD1, 0xD5}},
                                               {0x308, "AEIOU", {0xC4, 0xCB, 0xCF, 0xD6, 0xDC}},
                                               {0x327, "C", {0xC7}}}};
    const auto row = std::ranges::find(kAccents, accent, &Letters::accent);
    const std::uint32_t small = base >= 'a' && base <= 'z' ? 0x20 : 0;
    if (row == kAccents.end() || base - small < 'A' || base - small > 'Z') {
        return 0;
    }
    const std::size_t at = row->bases.find(static_cast<char>(base - small));
    return at == std::string_view::npos ? 0 : row->codes.at(at) + small;
}

constexpr bool blank(char c) noexcept {
    return c == ' ' || c == '\n';
}

// The beginning of the word before `at`, and the beginning of the next one.
std::size_t word_before(std::string_view text, std::size_t at) noexcept {
    while (at > 0 && blank(text[at - 1])) {
        --at;
    }
    while (at > 0 && !blank(text[at - 1])) {
        --at;
    }
    return at;
}

std::size_t word_after(std::string_view text, std::size_t at) noexcept {
    while (at < text.size() && !blank(text[at])) {
        ++at;
    }
    while (at < text.size() && blank(text[at])) {
        ++at;
    }
    return at;
}

// What a key press writes, in the field's own signs. The program has asked text_sign() for characters of the keyboard,
// so an umlaut of a name comes as the sign that stands for it.
std::string written(const InputEvent& e, TextSigns signs) {
    if (e.ctrl || e.alt) {
        return {};
    }
    auto c = static_cast<std::uint32_t>(static_cast<unsigned char>(e.character));
    switch (e.key) {
        case Key::space:
            return " ";
        case Key::character:
            if (c <= ' ' || c > '}' || (c == '_' && !is_utf8_text(signs))) {
                return {};
            }
            return std::string(1, static_cast<char>(e.shift && c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c));
        case Key::other:  // the German keys of the umlauts and the sharp s, with their Latin-1 code
            if (!is_utf8_text(signs) || (c != 0xDF && c != 0xE4 && c != 0xF6 && c != 0xFC)) {
                return {};
            }
            c -= e.shift && c != 0xDF ? 0x20U : 0U;
            return text_sign(c, signs);
        default:
            return {};
    }
}

}  // namespace

TextSigns name_signs(DataLanguage data) noexcept {
    switch (data) {
        case DataLanguage::german:
            return TextSigns::german;
        case DataLanguage::french:
            return TextSigns::french;
        case DataLanguage::spanish:
            return TextSigns::spanish;
        case DataLanguage::italian:
            return TextSigns::italian;
        case DataLanguage::english:
        case DataLanguage::automatic:
            break;
    }
    return TextSigns::game;
}

TextSigns own_signs(DataLanguage data) noexcept {
    return data == DataLanguage::german ? TextSigns::own_german : TextSigns::own;
}

std::string text_sign(std::uint32_t character, TextSigns signs) {
    const std::uint32_t c = signs == TextSigns::original ? character : plain_sign(character);
    const std::span<const render::FontLetter> letters = render::font_letters(data_of(signs));
    if (!is_utf8_text(signs)) {
        const auto letter = std::ranges::find(letters, c, &render::FontLetter::latin1);
        if (letter != letters.end()) {
            return std::string(1, letter->sign);
        }
    }
    // With French, Spanish and Italian data an umlaut of a name becomes the plain letter below, as any other accent.
    const bool plain = !is_utf8_text(signs) && !letters.empty();
    if (!plain && std::ranges::find(kUmlauts, c) != kUmlauts.end()) {
        std::string out;
        if (is_utf8_text(signs)) {
            append_utf8(out, c);
        }
        return out;
    }
    if (const char base = signs == TextSigns::original ? '\0' : base_letter(c); base != '\0') {
        return std::string(1, base);  // a letter with an accent the fonts do not have everywhere (#1565)
    }
    const std::uint32_t last = signs == TextSigns::original ? 0x7E : 0x7D;
    if (c < ' ' || c > last || (c == '_' && !is_utf8_text(signs)) ||
        (c == '|' && !is_utf8_text(signs) && signs != TextSigns::original) ||
        (c == '&' && signs == TextSigns::spanish) ||  // its fonts draw an i there, which no word uses
        std::ranges::find(letters, static_cast<char>(c), &render::FontLetter::sign) != letters.end()) {
        return {};
    }
    return std::string(1, static_cast<char>(c));
}

std::string pasted_text(std::string_view utf8, TextSigns signs, bool lines) {
    utf8 = utf8.substr(0, std::min(utf8.size(), kPasteMax));
    std::string out;
    std::uint32_t base = 0;  // the character before, when it was the last thing written
    bool gap = false;        // a line break that is a blank here, written only between two signs
    for (std::size_t i = 0; i < utf8.size();) {
        const std::uint32_t c = take_character(utf8, i);
        if (const std::uint32_t letter = with_accent(base, c); letter != 0) {
            if (const std::string sign = text_sign(letter, signs); !sign.empty()) {
                out.pop_back();
                out += sign;
            }
            base = 0;
            continue;
        }
        base = 0;
        if (c == '\r' || c == '\n' || c == 0x2028 || c == 0x2029) {
            if (c == '\r' && i < utf8.size() && utf8[i] == '\n') {
                ++i;
            }
            if (lines) {
                out += '\n';
            } else {
                gap = !out.empty();
            }
            continue;
        }
        const std::string sign = c == '\t' ? " " : c == 0x2026 ? "..." : text_sign(c, signs);
        if (sign.empty()) {
            continue;
        }
        if (std::exchange(gap, false) && out.back() != ' ' && sign != " ") {
            out += ' ';
        }
        out += sign;
        base = c;
    }
    return out;
}

std::string copied_text(std::string_view stored, TextSigns signs) {
    if (is_utf8_text(signs)) {
        return std::string{stored};
    }
    return render::font_text_to_utf8(stored, data_of(signs));
}

TextRule own_text_rule(const TextTools* tools, std::size_t most, bool lines) {
    return {.signs = tools != nullptr ? tools->own : TextSigns::own,
            .room = [most](const std::string& text, std::size_t,
                           std::string_view sign) { return text.size() + sign.size() <= most; },
            .lines = lines};
}

TextRule title_rule(const TextTools* tools, std::size_t most) {
    TextRule out = own_text_rule(tools, most);
    out.room = [most](const std::string& text, std::size_t, std::string_view sign) {
        const auto letters = [](std::string_view s) {
            return static_cast<std::size_t>(std::ranges::count_if(s, [](char c) { return !follows(c); }));
        };
        return letters(text) + letters(sign) <= most;
    };
    return out;
}

std::size_t next_sign(std::string_view text, std::size_t at) noexcept {
    if (at >= text.size()) {
        return text.size();
    }
    ++at;
    while (at < text.size() && follows(text[at])) {
        ++at;
    }
    return at;
}

std::size_t previous_sign(std::string_view text, std::size_t at) noexcept {
    at = std::min(at, text.size());
    while (at > 0) {
        --at;
        if (!follows(text[at])) {
            break;
        }
    }
    return at;
}

std::size_t sign_at(std::string_view text, std::int32_t x, const TextWidth& width) {
    std::size_t at = 0;
    std::int32_t left = 0;
    while (at < text.size()) {
        const std::size_t next = next_sign(text, at);
        const std::int32_t right = width(text.substr(0, next));
        if (x < (left + right + 1) / 2) {
            break;
        }
        at = next;
        left = right;
    }
    return at;
}

LineView line_view(std::string_view text, std::size_t cursor, std::int32_t room, const TextWidth& width) {
    const auto fits = [&](std::string_view lead, std::size_t from, std::size_t to) {
        const std::int32_t behind = to == text.size() ? width("_") : 0;
        return width(std::string{lead}.append(text.substr(from, to - from))) + behind <= room;
    };
    LineView out{.from = 0, .to = text.size(), .lead = {}};
    if (fits({}, 0, text.size())) {
        return out;
    }
    // The sign the cursor stands under is seen, too.
    const std::size_t seen = next_sign(text, cursor);
    if (!fits({}, 0, seen)) {
        out.lead = "...";
        while (out.from < cursor) {
            out.from = next_sign(text, out.from);
            if (fits(out.lead, out.from, seen)) {
                break;
            }
        }
    }
    out.to = seen;
    while (out.to < text.size()) {
        const std::size_t next = next_sign(text, out.to);
        if (!fits(out.lead, out.from, next)) {
            break;
        }
        out.to = next;
    }
    return out;
}

std::vector<TextLine> text_lines(std::string_view text, std::int32_t room, const TextWidth& width) {
    std::vector<TextLine> out;
    std::size_t from = 0;
    for (;;) {
        std::size_t to = from;
        std::size_t gap = std::string_view::npos;  // the last blank the line may end at
        bool full = false;
        while (to < text.size() && text[to] != '\n') {
            const std::size_t next = next_sign(text, to);
            // A blank at the end of a line may stand out: it is not seen.
            if (text[to] != ' ' && to > from && width(text.substr(from, next - from)) > room) {
                full = true;
                break;
            }
            if (text[to] == ' ') {
                gap = to;
            }
            to = next;
        }
        if (!full) {
            out.push_back({from, to});
            if (to >= text.size()) {
                return out;
            }
            from = to + 1;  // behind the line break; at the end of the text this is an empty line
        } else if (gap != std::string_view::npos) {
            out.push_back({from, gap});
            from = gap + 1;
        } else {
            out.push_back({from, to});
            from = to;
        }
    }
}

std::size_t last_place(std::string_view text, const TextLine& line) noexcept {
    const bool cut = line.to < text.size() && text[line.to] != ' ' && text[line.to] != '\n';
    return cut ? std::max(line.from, previous_sign(text, line.to)) : line.to;
}

std::size_t line_of(const std::vector<TextLine>& lines, std::size_t cursor) noexcept {
    std::size_t out = 0;
    for (std::size_t i = 0; i < lines.size() && lines[i].from <= cursor; ++i) {
        out = i;
    }
    return out;
}

// ---- the field -------------------------------------------------------------------------------------------------

std::size_t TextEdit::cursor(std::string_view text) const noexcept {
    std::size_t at = std::min(cursor_, text.size());
    while (at > 0 && at < text.size() && follows(text[at])) {
        --at;  // the text was changed by somebody else
    }
    return at;
}

std::pair<std::size_t, std::size_t> TextEdit::marked(std::string_view text) const noexcept {
    const std::size_t at = cursor(text);
    std::size_t other = std::min(anchor_, text.size());
    while (other > 0 && other < text.size() && follows(text[other])) {
        --other;
    }
    return {std::min(at, other), std::max(at, other)};
}

void TextEdit::put(const std::string& text, std::size_t at, bool mark) {
    anchor_ = std::min(anchor_, text.size());  // "the end" would move with the text
    cursor_ = at;
    cursor_ = cursor(text);
    if (!mark) {
        anchor_ = cursor_;
    }
}

bool TextEdit::erase_marked(std::string& text) {
    const auto [from, to] = marked(text);
    if (from == to) {
        return false;
    }
    text.erase(from, to - from);
    put(text, from, false);
    return true;
}

bool TextEdit::insert(std::string& text, std::string_view signs, const TextRule& rule) {
    std::string next = text;
    const auto [from, to] = marked(text);
    next.erase(from, to - from);
    std::size_t at = from;
    for (std::size_t i = 0; i < signs.size();) {
        const std::size_t end = is_utf8_text(rule.signs) ? next_sign(signs, i) : i + 1;
        const std::string_view sign = signs.substr(i, end - i);
        if (rule.room && !rule.room(next, at, sign)) {
            break;
        }
        next.insert(at, sign);
        at += sign.size();
        i = end;
    }
    if (at == from) {
        return false;  // the marked part stays, too
    }
    text = std::move(next);
    put(text, at, false);
    return true;
}

TextEdit::Did TextEdit::key(std::string& text, const InputEvent& e, const TextRule& rule, const TextTools* tools) {
    if (e.type != InputEvent::Type::key_down) {
        return Did::nothing;
    }
    const auto changed = [](bool yes) { return yes ? Did::changed : Did::moved; };
    const std::size_t at = cursor(text);
    const std::pair<std::size_t, std::size_t> part = marked(text);
    const std::size_t from = part.first;
    const std::size_t to = part.second;
    const bool leaves_mark = from != to && !e.shift;
    const bool first = std::exchange(fresh_, false);
    switch (e.key) {
        case Key::left:
            put(text, e.ctrl ? word_before(text, at) : (leaves_mark ? from : previous_sign(text, at)), e.shift);
            return Did::moved;
        case Key::right:
            put(text, e.ctrl ? word_after(text, at) : (leaves_mark ? to : next_sign(text, at)), e.shift);
            return Did::moved;
        case Key::home:
            put(text, 0, e.shift);
            return Did::moved;
        case Key::end:
            put(text, text.size(), e.shift);
            return Did::moved;
        case Key::backspace: {
            if (erase_marked(text)) {
                return Did::changed;
            }
            const bool all = first || (e.ctrl && !is_utf8_text(rule.signs));
            const std::size_t begin = all ? 0 : (e.ctrl ? word_before(text, at) : previous_sign(text, at));
            const std::size_t end = all ? text.size() : at;
            text.erase(begin, end - begin);
            put(text, begin, false);
            return changed(begin != end);
        }
        case Key::del: {
            if (erase_marked(text)) {
                return Did::changed;
            }
            const std::size_t end = e.ctrl ? word_after(text, at) : next_sign(text, at);
            text.erase(at, end - at);
            put(text, at, false);
            return changed(end != at);
        }
        case Key::character:
            if (!e.ctrl || e.alt) {
                break;
            }
            if (e.character == 'a') {
                put(text, 0, false);
                put(text, text.size(), true);
            } else if ((e.character == 'c' || e.character == 'x') && from != to && tools != nullptr && tools->copy) {
                tools->copy(copied_text(std::string_view{text}.substr(from, to - from), rule.signs));
                return changed(e.character == 'x' && erase_marked(text));
            } else if (e.character == 'v' && tools != nullptr && tools->paste) {
                return changed(insert(text, pasted_text(tools->paste(), rule.signs, rule.lines), rule));
            }
            return Did::moved;
        case Key::enter:
            if (rule.lines && e.shift) {
                return changed(insert(text, "\n", rule));
            }
            fresh_ = first;
            return Did::nothing;
        case Key::space:
        case Key::other:
            break;
        default:
            fresh_ = first;
            return Did::nothing;
    }
    const std::string sign = written(e, rule.signs);
    if (sign.empty()) {
        fresh_ = first;
        return e.key == Key::other ? Did::nothing : Did::moved;
    }
    return changed(insert(text, sign, rule));
}

bool TextEdit::mouse(const InputEvent& e, const render::Rect& field, const std::string& text,
                     const std::function<std::size_t(render::Point)>& place) {
    switch (e.type) {
        case InputEvent::Type::mouse_down: {
            dragging_ = e.button == MouseButton::left && field.contains(e.pos);
            if (!dragging_) {
                return false;
            }
            fresh_ = false;
            if (e.by_mark) {  // no letter was pointed at: the end, as in a field that opens
                put(text, text.size(), false);
                return true;
            }
            put(text, place(e.pos), false);
            if (e.clicks % 2 == 0) {  // the word under the pointer
                std::size_t from = cursor(text);
                std::size_t to = from;
                while (from > 0 && !blank(text[from - 1])) {
                    --from;
                }
                while (to < text.size() && !blank(text[to])) {
                    ++to;
                }
                put(text, from, false);
                put(text, to, true);
                dragging_ = false;
            }
            return true;
        }
        case InputEvent::Type::mouse_move:
            if (dragging_) {
                put(text, place(e.pos), true);
            }
            return dragging_;
        case InputEvent::Type::mouse_up:
            return e.button == MouseButton::left && std::exchange(dragging_, false);
        default:
            return false;
    }
}

}  // namespace openmoo2::ui
