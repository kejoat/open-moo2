// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What the names, numbers and texts in a package may look like. All of them come from strangers.
#include <array>
#include <compare>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace openmoo2::package {

inline constexpr std::size_t kLongestId = 80;

// "name.of-package": small letters, digits, - and at least one dot, none at an end and no two together.
[[nodiscard]] bool is_package_id(std::string_view id) noexcept;
// "en" or "pt-BR".
[[nodiscard]] bool is_language(std::string_view s) noexcept;
// The key of a text: small letters, digits, _ and dots.
[[nodiscard]] bool is_text_key(std::string_view s) noexcept;
// 64 small hexadecimal digits.
[[nodiscard]] bool is_sha256(std::string_view s) noexcept;

// "1.2.0", compared number by number.
struct PackageVersion {
    std::array<int, 3> numbers{};
    [[nodiscard]] static std::optional<PackageVersion> read(std::string_view text);
    [[nodiscard]] std::string text() const;
    // Whether who asks for `wanted` can use this one: the same first number, and not older.
    [[nodiscard]] bool serves(const PackageVersion& wanted) const noexcept {
        return numbers[0] == wanted.numbers[0] && numbers >= wanted.numbers;
    }
    friend auto operator<=>(const PackageVersion&, const PackageVersion&) = default;
};

// A sign that cannot be seen, turns the direction of the text or ends a line ("U+202E"), nothing when there is none: a
// title with one could look like another title. With `lines` the line break \n is allowed.
[[nodiscard]] std::optional<std::string> hidden_sign(std::string_view text, bool lines = false);

}  // namespace openmoo2::package
