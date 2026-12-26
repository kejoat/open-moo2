// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Names, versions and signs in the packages of strangers (names.hpp), and their problems as sentences (problem.hpp).
#include "openmoo2/package/names.hpp"

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <format>

#include "openmoo2/package/problem.hpp"

namespace openmoo2::package {
namespace {

constexpr std::size_t kLongestKey = 120, kMostDigits = 6;

bool small(char c) noexcept {
    return c >= 'a' && c <= 'z';
}
bool digit(char c) noexcept {
    return c >= '0' && c <= '9';
}
// No dot at an end and no two together.
bool dots_fit(std::string_view s) noexcept {
    return !s.empty() && s.front() != '.' && s.back() != '.' && s.find("..") == std::string_view::npos;
}

struct Range {
    std::uint32_t first, last;
};
// Signs without a picture of their own, or that change how the others are read. The control signs come first.
constexpr std::array<Range, 20> kHidden{
    {{0x00, 0x1F},     {0x7F, 0x9F},     {0xAD, 0xAD},       {0x34F, 0x34F},     {0x61C, 0x61C},
     {0x115F, 0x1160}, {0x17B4, 0x17B5}, {0x180B, 0x180F},   {0x200B, 0x200F},   {0x2028, 0x202E},
     {0x2060, 0x206F}, {0x3164, 0x3164}, {0xE000, 0xF8FF},   {0xFE00, 0xFE0F},   {0xFEFF, 0xFEFF},
     {0xFFA0, 0xFFA0}, {0xFFF0, 0xFFFF}, {0x1D173, 0x1D17A}, {0xE0000, 0xE0FFF}, {0xF0000, 0x10FFFF}}};

// The next sign of valid UTF-8 (the JSON reader takes nothing else); a stray byte counts as itself.
std::uint32_t next_sign(std::string_view text, std::size_t& at) noexcept {
    const auto byte = [&](std::size_t i) { return std::uint32_t{static_cast<unsigned char>(text[i])}; };
    const std::uint32_t lead = byte(at++);
    const std::size_t more = lead >= 0xF0 ? 3 : lead >= 0xE0 ? 2 : lead >= 0xC0 ? 1 : 0;
    std::uint32_t sign = more == 0 ? lead : lead & (0x3FU >> more);
    for (std::size_t k = 0; k < more && at < text.size(); ++k) {
        sign = (sign << 6) | (byte(at++) & 0x3FU);
    }
    return sign;
}

}  // namespace

bool is_package_id(std::string_view id) noexcept {
    return id.size() <= kLongestId && dots_fit(id) && id.find('.') != std::string_view::npos &&
           std::ranges::all_of(id, [](char c) { return small(c) || digit(c) || c == '-' || c == '.'; });
}

bool is_language(std::string_view s) noexcept {
    const auto capital = [](char c) { return c >= 'A' && c <= 'Z'; };
    return (s.size() == 2 && small(s[0]) && small(s[1])) ||
           (s.size() == 5 && small(s[0]) && small(s[1]) && s[2] == '-' && capital(s[3]) && capital(s[4]));
}

bool is_text_key(std::string_view s) noexcept {
    return s.size() <= kLongestKey && dots_fit(s) &&
           std::ranges::all_of(s, [](char c) { return small(c) || digit(c) || c == '_' || c == '.'; });
}

bool is_sha256(std::string_view s) noexcept {
    return s.size() == 64 && std::ranges::all_of(s, [](char c) { return digit(c) || (c >= 'a' && c <= 'f'); });
}

std::optional<PackageVersion> PackageVersion::read(std::string_view text) {
    PackageVersion out;
    for (std::size_t i = 0; i < out.numbers.size(); ++i) {
        const bool last = i + 1 == out.numbers.size();
        const std::size_t end = last ? text.size() : text.find('.');
        if (end == std::string_view::npos || end == 0 || end > kMostDigits ||
            !std::ranges::all_of(text.substr(0, end), digit)) {
            return std::nullopt;
        }
        (void)std::from_chars(text.data(), text.data() + end, out.numbers[i]);
        text.remove_prefix(std::min(end + 1, text.size()));
    }
    return out;
}

std::string PackageVersion::text() const {
    return std::format("{}.{}.{}", numbers[0], numbers[1], numbers[2]);
}

std::optional<std::string> hidden_sign(std::string_view text, bool lines) {
    for (std::size_t at = 0; at < text.size();) {
        const std::uint32_t sign = next_sign(text, at);
        if (lines && sign == '\n') {
            continue;
        }
        if (std::ranges::any_of(kHidden, [&](const Range& r) { return sign >= r.first && sign <= r.last; })) {
            return std::format("U+{:04X}", sign);
        }
    }
    return std::nullopt;
}

std::string Problem::sentence(Language language) const {
    const bool german = language == Language::german;
    std::string out = file;
    if (line != 0) {
        out += std::format("{}{} {}", out.empty() ? "" : ", ", german ? "Zeile" : "line", line);
    }
    return out + (out.empty() ? "" : ": ") + text.in(language);
}

void tell(std::vector<Problem>& problems, Problem problem) {
    const auto same = static_cast<std::size_t>(std::ranges::count(problems, problem.warning, &Problem::warning));
    if (same < kMostProblems) {
        problems.push_back(std::move(problem));
    }
}

bool has_mistake(const std::vector<Problem>& problems) noexcept {
    return std::ranges::any_of(problems, [](const Problem& p) { return !p.warning; });
}

}  // namespace openmoo2::package
