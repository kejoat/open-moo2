// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Small strict JSON reader (RFC 8259) for files of strangers (campaigns, later mods): a value tree with the line of
// every value. Duplicate keys and invalid UTF-8 are errors; depth and number of values are limited. Whole numbers only:
// a number with a fraction or an exponent keeps its own type, so the caller can refuse it with its text (no floats).
// Adapted from OpenA4. The writer: json_write.hpp.
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace openmoo2 {

struct JsonMember;

// One value; only the member that belongs to `type` is filled.
struct JsonValue {
    enum class Type : std::uint8_t { null, boolean, integer, number, string, array, object };

    Type type = Type::null;
    bool boolean = false;
    std::uint32_t line = 0;          // where the value begins, 1-based
    std::int64_t integer = 0;        // Type::integer
    std::string string{};            // Type::string; Type::number: the text of the number
    std::vector<JsonValue> items{};  // Type::array
    // No {} here: it would need the complete JsonMember.
    std::vector<JsonMember> members;  // Type::object, in file order

    [[nodiscard]] bool is_string() const noexcept { return type == Type::string; }
    [[nodiscard]] bool is_object() const noexcept { return type == Type::object; }
    [[nodiscard]] bool is_array() const noexcept { return type == Type::array; }
    [[nodiscard]] bool is_bool() const noexcept { return type == Type::boolean; }
    [[nodiscard]] bool is_integer() const noexcept { return type == Type::integer; }
    // Member of an object or nullptr.
    [[nodiscard]] const JsonValue* find(std::string_view key) const noexcept;
};

struct JsonMember {
    std::string key;
    JsonValue value;
};

// The slips of somebody who writes such a file by hand; json_words.hpp says them. `none`: only `error` has the words.
enum class JsonFault : std::uint8_t {
    none,
    empty_file,
    utf16,             // saved as "Unicode"
    not_utf8,          // saved as "ANSI"
    comma_missing,     // behind the value that ends in line `other_line`
    comma_too_many,    // in line `other_line`, with nothing behind it
    value_missing,     // `found` stands where a value belongs
    text_after_value,  // `found` stands behind a value, in its line
    wrong_bracket,     // `found` closes something else than the bracket of line `other_line`
    bracket_open,      // something new begins, and the bracket `found` of line `other_line` is still open
    never_closed,      // the file ends, and the bracket `found` of line `other_line` is open
    behind_the_end,    // something stands behind the last bracket
    colon_missing,     // behind a name
    wrong_quotes,      // ' or a curly quotation mark
    no_quotes,         // a word without quotation marks
    remark,            // "//", "/*" or "#"
    odd_blank,         // a blank of a web page that is none here
    text_not_closed,   // the line ends inside of a text
    tab_in_text,
    backslash,   // one that begins no sign
    name_twice,  // `found`
};

// The tree, or what is wrong: "line 3, column 5: expected ':'".
struct JsonParseResult {
    std::optional<JsonValue> value{};
    std::string error{};
    std::uint32_t error_line = 0;
    JsonFault fault = JsonFault::none;
    std::uint32_t column = 0;
    std::uint32_t other_line = 0;  // 0 = none belongs to the fault
    std::string found{};
};

inline constexpr int kMaxJsonDepth = 64;
// Values of any type in one document: a value costs more than 100 bytes in memory.
inline constexpr std::size_t kMaxJsonValues = 200'000;

[[nodiscard]] JsonParseResult parse_json(std::string_view text);

// Compact JSON text of a value, cut after about `max_chars` bytes with "..." (for error messages).
[[nodiscard]] std::string json_excerpt(const JsonValue& value, std::size_t max_chars = 60);

// Number of characters (code points) of valid UTF-8 text.
[[nodiscard]] std::size_t utf8_length(std::string_view text) noexcept;

}  // namespace openmoo2
