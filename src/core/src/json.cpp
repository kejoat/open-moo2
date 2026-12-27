// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Strict JSON reader: recursive descent with limits (see json.hpp). Adapted from OpenA4.
#include "openmoo2/core/json.hpp"

#include <charconv>
#include <format>
#include <unordered_set>
#include <utility>

namespace openmoo2 {

const JsonValue* JsonValue::find(std::string_view key) const noexcept {
    for (const auto& [name, value] : members) {
        if (name == key) {
            return &value;
        }
    }
    return nullptr;
}

std::size_t utf8_length(std::string_view text) noexcept {
    std::size_t n = 0;
    for (const char c : text) {
        if ((static_cast<unsigned char>(c) & 0xC0U) != 0x80U) {
            ++n;
        }
    }
    return n;
}

namespace {

// Recursive descent over the text; the depth is limited.
class Parser {
public:
    explicit Parser(std::string_view text) : text_(text) {}

    JsonParseResult run() {
        JsonValue value;
        skip_ws();
        if (!parse_value(value, 0)) {
            return std::move(failed_);
        }
        skip_ws();
        if (pos_ != text_.size()) {
            fail("unexpected text after the JSON document", JsonFault::behind_the_end);
            return std::move(failed_);
        }
        return {.value = std::move(value), .error = {}};
    }

private:
    // The first error counts, with line and column of the place the parser stands at.
    bool fail(const std::string& message, JsonFault fault = JsonFault::none, std::uint32_t other_line = 0,
              std::string found = {}) {
        if (failed_.error.empty()) {
            std::size_t line = 1;
            std::size_t col = 1;
            for (std::size_t i = 0; i < pos_ && i < text_.size(); ++i) {
                if (text_[i] == '\n') {
                    ++line;
                    col = 1;
                } else if ((static_cast<unsigned char>(text_[i]) & 0xC0U) != 0x80U) {
                    ++col;
                }
            }
            failed_ = {.error = std::format("line {}, column {}: {}", line, col, message),
                       .error_line = static_cast<std::uint32_t>(line),
                       .fault = fault,
                       .column = static_cast<std::uint32_t>(col),
                       .other_line = other_line,
                       .found = std::move(found)};
        }
        return false;
    }

    // Whether the text goes on here with `word`.
    [[nodiscard]] bool here(std::string_view word) const { return text_.substr(pos_).starts_with(word); }

    // The sign at this place for a message; empty at the end and for one of more than a byte.
    [[nodiscard]] std::string sign() const {
        const bool plain = pos_ < text_.size() && text_[pos_] > 0x20 && text_[pos_] < 0x7F;
        return plain ? std::string{text_[pos_]} : std::string{};
    }

    // What somebody meant whose sign here begins neither a value nor a name.
    [[nodiscard]] JsonFault meant() const {
        const char c = text_[pos_];
        if (here("\xC2\xA0") || here("\xE2\x80\x8B")) {
            return JsonFault::odd_blank;
        }
        // The curly quotation marks, and those of French.
        const auto third = static_cast<unsigned char>(pos_ + 2 < text_.size() ? text_[pos_ + 2] : 0);
        if (c == '\'' || (here("\xE2\x80") && third >= 0x98U && third <= 0x9FU) || here("\xC2\xAB") ||
            here("\xC2\xBB")) {
            return JsonFault::wrong_quotes;
        }
        if (here("//") || here("/*") || c == '#') {
            return JsonFault::remark;
        }
        if (c == ',' || c == '}' || c == ']') {
            return JsonFault::value_missing;
        }
        const bool letter = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
        return letter ? JsonFault::no_quotes : JsonFault::none;
    }

    // Behind a value that ended in line `end`, inside of the bracket `open` of line `begun`, stands neither a comma nor
    // the end of the bracket.
    bool no_comma(const std::string& message, std::uint32_t end, char open, std::uint32_t begun) {
        if (pos_ >= text_.size()) {
            return fail(message, JsonFault::never_closed, begun, std::string{open});
        }
        const char c = text_[pos_];
        if (c == ']' || c == '}') {
            return fail(message, JsonFault::wrong_bracket, begun, sign());
        }
        if (const JsonFault other = meant(); other == JsonFault::remark || other == JsonFault::odd_blank) {
            return fail(message, other);
        }
        if (open == '[' && c == ':') {  // a name with its value: the list was not closed before it
            return fail(message, JsonFault::bracket_open, begun, "[");
        }
        return fail(message, line_ != end ? JsonFault::comma_missing : JsonFault::text_after_value, end, sign());
    }

    void skip_ws() {
        while (pos_ < text_.size() &&
               (text_[pos_] == ' ' || text_[pos_] == '\t' || text_[pos_] == '\n' || text_[pos_] == '\r')) {
            line_ += text_[pos_] == '\n' ? 1U : 0U;
            ++pos_;
        }
    }

    bool consume(std::string_view word) {
        if (text_.substr(pos_, word.size()) == word) {
            pos_ += word.size();
            return true;
        }
        return false;
    }

    bool parse_value(JsonValue& out, int depth) {
        if (depth > kMaxJsonDepth) {
            return fail(std::format("nesting deeper than {} levels", kMaxJsonDepth));
        }
        if (++values_ > kMaxJsonValues) {
            return fail(std::format("more than {} values", kMaxJsonValues));
        }
        if (pos_ >= text_.size()) {
            return fail("unexpected end of document", depth == 0 ? JsonFault::empty_file : JsonFault::never_closed);
        }
        out.line = line_;
        const char c = text_[pos_];
        switch (c) {
            case '{':
                return parse_object(out, depth);
            case '[':
                return parse_array(out, depth);
            case '"':
                out.type = JsonValue::Type::string;
                return parse_string(out.string);
            case 't':
                out.type = JsonValue::Type::boolean;
                out.boolean = true;
                return consume("true") || fail("invalid literal, expected 'true'", JsonFault::no_quotes);
            case 'f':
                out.type = JsonValue::Type::boolean;
                out.boolean = false;
                return consume("false") || fail("invalid literal, expected 'false'", JsonFault::no_quotes);
            case 'n':
                out.type = JsonValue::Type::null;
                return consume("null") || fail("invalid literal, expected 'null'", JsonFault::no_quotes);
            default:
                if (c == '-' || (c >= '0' && c <= '9')) {
                    return parse_number(out);
                }
                if (static_cast<unsigned char>(c) < 0x20U || static_cast<unsigned char>(c) >= 0x7FU) {
                    return fail(std::format("unexpected byte 0x{:02x}", static_cast<unsigned char>(c)), meant());
                }
                return fail(std::format("unexpected character '{}'", c), meant(), 0, sign());
        }
    }

    bool parse_object(JsonValue& out, int depth) {
        out.type = JsonValue::Type::object;
        ++pos_;
        skip_ws();
        if (pos_ < text_.size() && text_[pos_] == '}') {
            ++pos_;
            return true;
        }
        // Duplicate check: linear for small objects, a hash set from kLinearKeys members on (a linear check of
        // every key would make an object with many keys quadratic).
        constexpr std::size_t kLinearKeys = 16;
        std::unordered_set<std::string> seen;
        const std::uint32_t begun = out.line;
        while (true) {
            const std::uint32_t before = line_;  // of the comma
            skip_ws();
            if (pos_ >= text_.size()) {
                return fail("expected a quoted property name", JsonFault::never_closed, begun, "{");
            }
            if (text_[pos_] != '"') {
                if (text_[pos_] == '{') {  // the next entry of a list: this one was not closed
                    return fail("expected a quoted property name", JsonFault::bracket_open, begun, "{");
                }
                const bool behind_comma = text_[pos_] == '}' && !out.members.empty();
                return fail("expected a quoted property name", behind_comma ? JsonFault::comma_too_many : meant(),
                            before, sign());
            }
            std::string key;
            if (!parse_string(key)) {
                return false;
            }
            if (out.members.size() == kLinearKeys) {
                for (const JsonMember& m : out.members) {
                    seen.insert(m.key);
                }
            }
            const bool duplicate =
                out.members.size() < kLinearKeys ? out.find(key) != nullptr : !seen.insert(key).second;
            if (duplicate) {
                return fail(std::format("duplicate property {}", quoted_excerpt(key)), JsonFault::name_twice, 0,
                            quoted_excerpt(key));
            }
            skip_ws();
            if (pos_ >= text_.size() || text_[pos_] != ':') {
                return fail("expected ':'", JsonFault::colon_missing);
            }
            ++pos_;
            skip_ws();
            JsonValue member;
            if (!parse_value(member, depth + 1)) {
                return false;
            }
            out.members.push_back(JsonMember{std::move(key), std::move(member)});
            const std::uint32_t end = line_;
            skip_ws();
            if (pos_ < text_.size() && text_[pos_] == ',') {
                ++pos_;
                continue;
            }
            if (pos_ < text_.size() && text_[pos_] == '}') {
                ++pos_;
                return true;
            }
            return no_comma("expected ',' or '}'", end, '{', begun);
        }
    }

    bool parse_array(JsonValue& out, int depth) {
        out.type = JsonValue::Type::array;
        ++pos_;
        skip_ws();
        if (pos_ < text_.size() && text_[pos_] == ']') {
            ++pos_;
            return true;
        }
        const std::uint32_t begun = out.line;
        while (true) {
            const std::uint32_t before = line_;  // of the comma
            skip_ws();
            if (!out.items.empty() && here("]")) {
                return fail("unexpected character ']'", JsonFault::comma_too_many, before, "]");
            }
            JsonValue item;
            if (!parse_value(item, depth + 1)) {
                return false;
            }
            out.items.push_back(std::move(item));
            const std::uint32_t end = line_;
            skip_ws();
            if (pos_ < text_.size() && text_[pos_] == ',') {
                ++pos_;
                continue;
            }
            if (pos_ < text_.size() && text_[pos_] == ']') {
                ++pos_;
                return true;
            }
            return no_comma("expected ',' or ']'", end, '[', begun);
        }
    }

    // The four hex digits of an escape.
    bool parse_hex4(unsigned& code) {
        if (pos_ + 4 > text_.size()) {
            return fail("incomplete \\u escape", JsonFault::backslash);
        }
        code = 0;
        for (int i = 0; i < 4; ++i) {
            const char h = text_[pos_++];
            code <<= 4U;
            if (h >= '0' && h <= '9') {
                code |= static_cast<unsigned>(h - '0');
            } else if (h >= 'a' && h <= 'f') {
                code |= static_cast<unsigned>(h - 'a' + 10);
            } else if (h >= 'A' && h <= 'F') {
                code |= static_cast<unsigned>(h - 'A' + 10);
            } else {
                --pos_;
                return fail("invalid hex digit in \\u escape", JsonFault::backslash);
            }
        }
        return true;
    }

    // Appends one code point.
    static void append_utf8(std::string& out, unsigned cp) {
        if (cp < 0x80U) {
            out += static_cast<char>(cp);
        } else if (cp < 0x800U) {
            out += static_cast<char>(0xC0U | (cp >> 6U));
            out += static_cast<char>(0x80U | (cp & 0x3FU));
        } else if (cp < 0x10000U) {
            out += static_cast<char>(0xE0U | (cp >> 12U));
            out += static_cast<char>(0x80U | ((cp >> 6U) & 0x3FU));
            out += static_cast<char>(0x80U | (cp & 0x3FU));
        } else {
            out += static_cast<char>(0xF0U | (cp >> 18U));
            out += static_cast<char>(0x80U | ((cp >> 12U) & 0x3FU));
            out += static_cast<char>(0x80U | ((cp >> 6U) & 0x3FU));
            out += static_cast<char>(0x80U | (cp & 0x3FU));
        }
    }

    // Validates one multi-byte UTF-8 sequence starting at pos_ (lead byte >= 0x80) and copies it.
    bool copy_utf8(std::string& out) {
        const auto lead = static_cast<unsigned char>(text_[pos_]);
        std::size_t len = 0;
        unsigned cp = 0;
        if (lead >= 0xC2 && lead <= 0xDF) {
            len = 2;
            cp = lead & 0x1FU;
        } else if (lead >= 0xE0 && lead <= 0xEF) {
            len = 3;
            cp = lead & 0x0FU;
        } else if (lead >= 0xF0 && lead <= 0xF4) {
            len = 4;
            cp = lead & 0x07U;
        } else {
            return fail("invalid UTF-8 byte in string", JsonFault::not_utf8);
        }
        if (pos_ + len > text_.size()) {
            return fail("truncated UTF-8 sequence in string", JsonFault::not_utf8);
        }
        for (std::size_t i = 1; i < len; ++i) {
            const auto b = static_cast<unsigned char>(text_[pos_ + i]);
            if ((b & 0xC0U) != 0x80U) {
                return fail("invalid UTF-8 sequence in string", JsonFault::not_utf8);
            }
            cp = (cp << 6U) | (b & 0x3FU);
        }
        const unsigned minimum = len == 2 ? 0x80U : (len == 3 ? 0x800U : 0x10000U);
        if (cp < minimum || cp > 0x10FFFFU || (cp >= 0xD800U && cp <= 0xDFFFU)) {
            return fail("invalid UTF-8 sequence in string", JsonFault::not_utf8);
        }
        out.append(text_.substr(pos_, len));
        pos_ += len;
        return true;
    }

    bool parse_string(std::string& out) {
        ++pos_;  // opening quote
        while (true) {
            if (pos_ >= text_.size()) {
                return fail("unterminated string", JsonFault::text_not_closed);
            }
            const char c = text_[pos_];
            if (c == '"') {
                ++pos_;
                return true;
            }
            if (static_cast<unsigned char>(c) < 0x20U) {
                const JsonFault fault = c == '\n' || c == '\r' ? JsonFault::text_not_closed
                                        : c == '\t'            ? JsonFault::tab_in_text
                                                               : JsonFault::none;
                return fail("control character in string (must be escaped)", fault);
            }
            if (c == '\\') {
                ++pos_;
                if (pos_ >= text_.size()) {
                    return fail("unterminated string", JsonFault::text_not_closed);
                }
                const char e = text_[pos_++];
                switch (e) {
                    case '"':
                        out += '"';
                        break;
                    case '\\':
                        out += '\\';
                        break;
                    case '/':
                        out += '/';
                        break;
                    case 'b':
                        out += '\b';
                        break;
                    case 'f':
                        out += '\f';
                        break;
                    case 'n':
                        out += '\n';
                        break;
                    case 'r':
                        out += '\r';
                        break;
                    case 't':
                        out += '\t';
                        break;
                    case 'u': {
                        unsigned cp = 0;
                        if (!parse_hex4(cp)) {
                            return false;
                        }
                        if (cp >= 0xD800U && cp <= 0xDBFFU) {
                            unsigned low = 0;
                            if (!consume("\\u") || !parse_hex4(low) || low < 0xDC00U || low > 0xDFFFU) {
                                return fail("invalid UTF-16 surrogate pair in \\u escape");
                            }
                            cp = 0x10000U + ((cp - 0xD800U) << 10U) + (low - 0xDC00U);
                        } else if (cp >= 0xDC00U && cp <= 0xDFFFU) {
                            return fail("lone UTF-16 surrogate in \\u escape");
                        }
                        append_utf8(out, cp);
                        break;
                    }
                    default:
                        --pos_;
                        if (static_cast<unsigned char>(e) < 0x20U || static_cast<unsigned char>(e) >= 0x7FU) {
                            return fail(std::format("invalid escape: backslash and byte 0x{:02x}",
                                                    static_cast<unsigned char>(e)),
                                        JsonFault::backslash);
                        }
                        return fail(std::format("invalid escape '\\{}'", e), JsonFault::backslash);
                }
                continue;
            }
            if (static_cast<unsigned char>(c) >= 0x80U) {
                if (!copy_utf8(out)) {
                    return false;
                }
                continue;
            }
            out += c;
            ++pos_;
        }
    }

    bool parse_number(JsonValue& out) {
        const std::size_t start = pos_;
        bool integral = true;
        if (text_[pos_] == '-') {
            ++pos_;
        }
        if (pos_ >= text_.size() || text_[pos_] < '0' || text_[pos_] > '9') {
            return fail("invalid number");
        }
        if (text_[pos_] == '0') {
            ++pos_;
        } else {
            while (pos_ < text_.size() && text_[pos_] >= '0' && text_[pos_] <= '9') {
                ++pos_;
            }
        }
        if (pos_ < text_.size() && text_[pos_] == '.') {
            integral = false;
            ++pos_;
            if (pos_ >= text_.size() || text_[pos_] < '0' || text_[pos_] > '9') {
                return fail("invalid number: digits expected after '.'");
            }
            while (pos_ < text_.size() && text_[pos_] >= '0' && text_[pos_] <= '9') {
                ++pos_;
            }
        }
        if (pos_ < text_.size() && (text_[pos_] == 'e' || text_[pos_] == 'E')) {
            integral = false;
            ++pos_;
            if (pos_ < text_.size() && (text_[pos_] == '+' || text_[pos_] == '-')) {
                ++pos_;
            }
            if (pos_ >= text_.size() || text_[pos_] < '0' || text_[pos_] > '9') {
                return fail("invalid number: digits expected in the exponent");
            }
            while (pos_ < text_.size() && text_[pos_] >= '0' && text_[pos_] <= '9') {
                ++pos_;
            }
        }
        const std::string_view token = text_.substr(start, pos_ - start);
        if (integral && token.size() <= 18) {  // always fits int64
            out.type = JsonValue::Type::integer;
            (void)std::from_chars(token.data(), token.data() + token.size(), out.integer);
        } else {
            out.type = JsonValue::Type::number;
            out.string = token;  // whole: who writes the file again must not cut it
        }
        return true;
    }

    // A key for an error message: quoted, control characters escaped, cut after 64 characters.
    static std::string quoted_excerpt(const std::string& key) {
        JsonValue v;
        v.type = JsonValue::Type::string;
        v.string = key;
        return json_excerpt(v, 66);
    }

    std::string_view text_;
    std::size_t pos_ = 0;
    std::size_t values_ = 0;
    std::uint32_t line_ = 1;
    JsonParseResult failed_{};
};

// A string as JSON writes it.
std::string quoted(std::string_view text) {
    std::string out = "\"";
    for (const char c : text) {
        if (c == '"' || c == '\\') {
            out += '\\';
            out += c;
        } else if (static_cast<unsigned char>(c) < 0x20U || c == 0x7F) {
            out += std::format("\\u{:04x}", static_cast<unsigned char>(c));
        } else {
            out += c;
        }
    }
    return out + '"';
}

// Appends the text of a value until `out` is longer than the limit.
void dump(const JsonValue& v, std::string& out, std::size_t limit) {
    if (out.size() >= limit) {
        return;
    }
    switch (v.type) {
        case JsonValue::Type::null:
            out += "null";
            break;
        case JsonValue::Type::boolean:
            out += v.boolean ? "true" : "false";
            break;
        case JsonValue::Type::integer:
            out += std::to_string(v.integer);
            break;
        case JsonValue::Type::number:
            out += v.string;
            break;
        case JsonValue::Type::string:
            out += quoted(v.string);
            break;
        case JsonValue::Type::array:
            out += '[';
            for (std::size_t i = 0; i < v.items.size() && out.size() < limit; ++i) {
                if (i != 0) {
                    out += ',';
                }
                dump(v.items[i], out, limit);
            }
            out += ']';
            break;
        case JsonValue::Type::object:
            out += '{';
            for (std::size_t i = 0; i < v.members.size() && out.size() < limit; ++i) {
                if (i != 0) {
                    out += ',';
                }
                out += quoted(v.members[i].key);
                out += ':';
                dump(v.members[i].value, out, limit);
            }
            out += '}';
            break;
    }
}

}  // namespace

JsonParseResult parse_json(std::string_view text) {
    // Some Windows editors write a mark in front that nobody sees, or save the whole file in another way.
    constexpr std::string_view kByteOrderMark = "\xEF\xBB\xBF";
    if (text.starts_with("\xFF\xFE") || text.starts_with("\xFE\xFF")) {
        return {.error = "the file is saved as UTF-16 (\"Unicode\"); save it as UTF-8",
                .error_line = 1,
                .fault = JsonFault::utf16};
    }
    if (text.starts_with(kByteOrderMark)) {
        text.remove_prefix(kByteOrderMark.size());
    }
    return Parser(text).run();
}

std::string json_excerpt(const JsonValue& value, std::size_t max_chars) {
    std::string out;
    dump(value, out, max_chars);
    if (out.size() > max_chars) {
        // Do not cut inside a UTF-8 sequence.
        std::size_t cut = max_chars;
        while (cut > 0 && (static_cast<unsigned char>(out[cut]) & 0xC0U) == 0x80U) {
            --cut;
        }
        out.resize(cut);
        out += "...";
    }
    return out;
}

}  // namespace openmoo2
