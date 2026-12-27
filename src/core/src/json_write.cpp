// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The writer of JSON (json_write.hpp). It goes as deep as the tree does, which the reader limits (kMaxJsonDepth).
#include "openmoo2/core/json_write.hpp"

#include <algorithm>
#include <cstdint>
#include <format>

namespace openmoo2 {
namespace {

// Signs above ASCII that nobody sees or that turn the direction of a line: hard blank, soft hyphen, marks of width
// zero.
bool is_unseen(std::uint32_t c) noexcept {
    return c == 0xA0 || c == 0xAD || (c >= 0x200B && c <= 0x200F) || (c >= 0x2028 && c <= 0x202E) ||
           (c >= 0x2060 && c <= 0x206F) || c == 0xFEFF;
}

// The sign of two or three bytes at `at`; code 0 = another byte, which is written as it is.
struct Sign {
    std::uint32_t code = 0;
    std::size_t bytes = 1;
};
Sign sign_at(std::string_view text, std::size_t at) noexcept {
    const auto byte = [&](std::size_t i) { return std::uint32_t{static_cast<unsigned char>(text[at + i])}; };
    if (byte(0) >= 0xC0 && byte(0) < 0xE0 && at + 1 < text.size()) {
        return {.code = ((byte(0) & 0x1FU) << 6U) | (byte(1) & 0x3FU), .bytes = 2};
    }
    if (byte(0) >= 0xE0 && byte(0) < 0xF0 && at + 2 < text.size()) {
        return {.code = ((byte(0) & 0x0FU) << 12U) | ((byte(1) & 0x3FU) << 6U) | (byte(2) & 0x3FU), .bytes = 3};
    }
    return {};
}

// A value without parts.
std::string simple(const JsonValue& v) {
    switch (v.type) {
        case JsonValue::Type::boolean:
            return v.boolean ? "true" : "false";
        case JsonValue::Type::integer:
            return std::to_string(v.integer);
        case JsonValue::Type::number:
            return v.string;
        case JsonValue::Type::string:
            return json_string(v.string);
        case JsonValue::Type::null:
        case JsonValue::Type::array:
        case JsonValue::Type::object:
            break;
    }
    return "null";
}

// Appends the value as one line; false = it has more than `room` letters, and `out` holds a part of it.
bool one_line(const JsonValue& v, std::string& out, std::size_t& room) {
    const auto put = [&](std::string_view text) {
        const std::size_t letters = utf8_length(text);
        if (letters > room) {
            return false;
        }
        room -= letters;
        out += text;
        return true;
    };
    if (v.is_array()) {
        for (std::size_t i = 0; i < v.items.size(); ++i) {
            if (!put(i == 0 ? "[" : ", ") || !one_line(v.items[i], out, room)) {
                return false;
            }
        }
        return put(v.items.empty() ? "[]" : "]");
    }
    if (v.is_object()) {
        for (std::size_t i = 0; i < v.members.size(); ++i) {
            if (!put(i == 0 ? "{ " : ", ") || !put(json_string(v.members[i].key)) || !put(": ") ||
                !one_line(v.members[i].value, out, room)) {
                return false;
            }
        }
        return put(v.members.empty() ? "{}" : " }");
    }
    return put(simple(v));
}

// Appends the value; `column` = the letters its line has already. One more is kept for the comma behind it.
void write(const JsonValue& v, std::string& out, std::size_t indent, std::size_t column, bool outermost) {
    const bool parts = (v.is_array() && !v.items.empty()) || (v.is_object() && !v.members.empty());
    if (!parts) {
        out += v.is_array() ? "[]" : v.is_object() ? "{}" : simple(v);
        return;
    }
    if (!outermost && column + 1 < kJsonColumns) {
        std::string line;
        std::size_t room = kJsonColumns - column - 1;
        if (one_line(v, line, room)) {
            out += line;
            return;
        }
    }
    constexpr std::size_t kStep = 2;
    const std::size_t inside = indent + kStep;
    const std::size_t count = v.is_array() ? v.items.size() : v.members.size();
    out += v.is_array() ? '[' : '{';
    for (std::size_t i = 0; i < count; ++i) {
        out += i == 0 ? "\n" : ",\n";
        out.append(inside, ' ');
        if (v.is_array()) {
            write(v.items[i], out, inside, inside, false);
        } else {
            const std::string key = json_string(v.members[i].key) + ": ";
            out += key;
            write(v.members[i].value, out, inside, inside + utf8_length(key), false);
        }
    }
    out += '\n';
    out.append(indent, ' ');
    out += v.is_array() ? ']' : '}';
}

// Appends the value with a line for each of its parts.
void write_lines(const JsonValue& v, std::string& out) {
    if (v.is_array()) {
        out += '[';
        for (std::size_t i = 0; i < v.items.size(); ++i) {
            out += i == 0 ? "\n" : ",\n";
            write_lines(v.items[i], out);
        }
        out += ']';
    } else if (v.is_object()) {
        out += '{';
        for (std::size_t i = 0; i < v.members.size(); ++i) {
            out += i == 0 ? "\n" : ",\n";
            out += json_string(v.members[i].key);
            out += ':';
            write_lines(v.members[i].value, out);
        }
        out += '}';
    } else {
        out += simple(v);
    }
}

}  // namespace

std::string json_string(std::string_view text) {
    std::string out = "\"";
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        const auto byte = static_cast<unsigned char>(c);
        if (byte >= 0x80) {
            const Sign sign = sign_at(text, i);
            if (is_unseen(sign.code)) {
                out += std::format("\\u{:04x}", sign.code);
            } else {
                out += text.substr(i, sign.bytes);
            }
            i += sign.bytes - 1;
            continue;
        }
        switch (c) {
            case '"':
                out += "\\\"";
                break;
            case '\\':
                out += "\\\\";
                break;
            case '\n':
                out += "\\n";
                break;
            case '\r':
                out += "\\r";
                break;
            case '\t':
                out += "\\t";
                break;
            default:
                if (byte < 0x20 || byte == 0x7F) {
                    out += std::format("\\u{:04x}", byte);
                } else {
                    out += c;
                }
        }
    }
    return out + '"';
}

std::string write_json(const JsonValue& value) {
    std::string out;
    write(value, out, 0, 0, true);
    return out + '\n';
}

std::string write_json_lines(const JsonValue& value) {
    std::string out;
    write_lines(value, out);
    return out;
}

bool same_json(const JsonValue& a, const JsonValue& b) {
    if (a.type != b.type) {
        return false;
    }
    switch (a.type) {
        case JsonValue::Type::null:
            return true;
        case JsonValue::Type::boolean:
            return a.boolean == b.boolean;
        case JsonValue::Type::integer:
            return a.integer == b.integer;
        case JsonValue::Type::number:
        case JsonValue::Type::string:
            return a.string == b.string;
        case JsonValue::Type::array:
            return std::ranges::equal(a.items, b.items, same_json);
        case JsonValue::Type::object:
            return std::ranges::equal(a.members, b.members, [](const JsonMember& x, const JsonMember& y) {
                return x.key == y.key && same_json(x.value, y.value);
            });
    }
    return false;
}

}  // namespace openmoo2
