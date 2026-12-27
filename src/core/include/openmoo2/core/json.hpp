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

// The tree, or what is wrong: "line 3, column 5: expected ':'".
struct JsonParseResult {
    std::optional<JsonValue> value{};
    std::string error{};
    std::uint32_t error_line = 0;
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
