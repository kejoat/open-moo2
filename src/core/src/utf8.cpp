// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Text and file names as UTF-8 (utf8.hpp).
#include "openmoo2/core/utf8.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <format>
#include <mutex>
#include <set>
#include <utility>

#include "openmoo2/core/log.hpp"

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace openmoo2 {
namespace {

// The next character of a text and how many bytes it has; 0 bytes = these are no UTF-8.
struct Next {
    std::uint32_t c = 0;
    std::size_t bytes = 0;
};
Next next_of(std::string_view s) noexcept {
    const auto lead = static_cast<unsigned char>(s[0]);
    if (lead < 0x80) {
        return {lead, 1};
    }
    const std::size_t more = lead >= 0xF0 ? 3 : lead >= 0xE0 ? 2 : 1;
    if (lead < 0xC2 || lead > 0xF4 || s.size() <= more) {
        return {};
    }
    std::uint32_t c = lead & (0x3FU >> more);
    for (std::size_t k = 1; k <= more; ++k) {
        const auto b = static_cast<unsigned char>(s[k]);
        if ((b & 0xC0U) != 0x80U) {
            return {};
        }
        c = (c << 6) | (b & 0x3FU);
    }
    constexpr std::array<std::uint32_t, 4> kLeast{0, 0x80, 0x800, 0x10000};
    const bool half = c >= 0xD800 && c <= 0xDFFF;
    return c < kLeast.at(more) || half || c > 0x10FFFF ? Next{} : Next{c, more + 1};
}

// A path as text, and whether it is one.
struct PathText {
    std::string text{};
    bool whole = true;
};
PathText text_of(const std::filesystem::path& path) {
    PathText out;
#if defined(_WIN32)
    const std::wstring& name = path.native();
    out.text.reserve(name.size());
    for (std::size_t i = 0; i < name.size(); ++i) {
        std::uint32_t c = static_cast<std::uint16_t>(name[i]);
        if (c >= 0xD800 && c <= 0xDFFF) {  // half of a pair: the other half follows, or this is no text
            const std::uint32_t low = i + 1 < name.size() ? static_cast<std::uint16_t>(name[i + 1]) : 0U;
            if (c <= 0xDBFF && low >= 0xDC00 && low <= 0xDFFF) {
                c = 0x10000 + ((c - 0xD800) << 10) + (low - 0xDC00);
                ++i;
            } else {
                constexpr std::uint32_t kNoCharacter = 0xFFFD;
                c = kNoCharacter;
                out.whole = false;
            }
        }
        append_utf8(out.text, c);
    }
#else
    out.text = path.native();  // a name is bytes there, and has to open the same file again
#endif
    return out;
}

}  // namespace

void append_utf8(std::string& out, std::uint32_t c) {
    if (c < 0x80) {
        out += static_cast<char>(c);
        return;
    }
    const int more = c < 0x800 ? 1 : c < 0x10000 ? 2 : 3;
    constexpr std::array<std::uint32_t, 4> kLead{0, 0xC0, 0xE0, 0xF0};
    out += static_cast<char>(kLead.at(static_cast<std::size_t>(more)) | (c >> (6 * more)));
    for (int k = more - 1; k >= 0; --k) {
        out += static_cast<char>(0x80U | ((c >> (6 * k)) & 0x3FU));
    }
}

bool is_utf8(std::string_view bytes) noexcept {
    while (!bytes.empty()) {
        const Next next = next_of(bytes);
        if (next.bytes == 0) {
            return false;
        }
        bytes.remove_prefix(next.bytes);
    }
    return true;
}

std::string from_windows_1252(std::string_view bytes) {
    // 0x80 to 0x9F; the five numbers without a sign of their own stay what they are, as in Windows.
    constexpr std::array<std::uint16_t, 32> kSigns{0x20AC, 0x81,   0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021,
                                                   0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0x8D,   0x017D, 0x8F,
                                                   0x90,   0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,
                                                   0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x9D,   0x017E, 0x0178};
    std::string out;
    out.reserve(bytes.size() + bytes.size() / 8);
    for (const char byte : bytes) {
        const auto b = static_cast<unsigned char>(byte);
        append_utf8(out, b >= 0x80 && b < 0xA0 ? kSigns.at(b - 0x80U) : b);
    }
    return out;
}

std::optional<std::string> from_code_page([[maybe_unused]] std::string_view bytes, [[maybe_unused]] unsigned page) {
#if defined(_WIN32)
    if (bytes.empty()) {
        return std::string{};
    }
    constexpr std::size_t kMost = 64U * 1024 * 1024;
    if (bytes.size() > kMost) {
        return std::nullopt;
    }
    const int size = static_cast<int>(bytes.size());
    std::wstring wide(bytes.size(), L'\0');  // never more characters than bytes
    const int length = ::MultiByteToWideChar(page, MB_ERR_INVALID_CHARS, bytes.data(), size, wide.data(), size);
    if (length <= 0) {
        return std::nullopt;
    }
    wide.resize(static_cast<std::size_t>(length));
    return path_to_text(std::filesystem::path{std::move(wide)});
#else
    return std::nullopt;
#endif
}

std::string from_old_encoding(std::string_view bytes) {
    constexpr unsigned kWestern = 1252;
#if defined(_WIN32)
    // Not GetACP(): the program itself runs with UTF-8 (its manifest).
    static const unsigned page = [] {
        DWORD number = 0;
        const int got =
            ::GetLocaleInfoEx(LOCALE_NAME_SYSTEM_DEFAULT, LOCALE_IDEFAULTANSICODEPAGE | LOCALE_RETURN_NUMBER,
                              reinterpret_cast<wchar_t*>(&number),  // NOLINT(*-reinterpret-cast)
                              sizeof(number) / sizeof(wchar_t));
        return got > 0 && number != 0 ? static_cast<unsigned>(number) : kWestern;
    }();
#else
    constexpr unsigned page = kWestern;
#endif
    if (page != kWestern) {
        if (auto text = from_code_page(bytes, page); text && is_utf8(*text)) {
            return std::move(*text);
        }
    }
    return from_windows_1252(bytes);
}

std::string to_valid_utf8(std::string_view bytes) {
    return is_utf8(bytes) ? std::string{bytes} : from_old_encoding(bytes);
}

std::filesystem::path path_from_text(std::string_view text) {
#if defined(_WIN32)
    const std::string valid = to_valid_utf8(text);
    std::wstring out;
    out.reserve(valid.size());
    for (std::string_view rest = valid; !rest.empty();) {
        const Next next = next_of(rest);
        rest.remove_prefix(next.bytes);
        if (next.c < 0x10000) {
            out += static_cast<wchar_t>(next.c);
        } else {
            out += static_cast<wchar_t>(0xD800 + ((next.c - 0x10000) >> 10));
            out += static_cast<wchar_t>(0xDC00 + ((next.c - 0x10000) & 0x3FFU));
        }
    }
    return std::filesystem::path{std::move(out)};
#else
    return std::filesystem::path{std::string{text}};
#endif
}

std::string path_to_text(const std::filesystem::path& path) {
    return text_of(path).text;
}

std::string path_to_generic_text(const std::filesystem::path& path) {
    std::string text = path_to_text(path);
#if defined(_WIN32)
    std::ranges::replace(text, '\\', '/');
#endif
    return text;
}

std::optional<std::string> listed_name(const std::filesystem::path& path) {
    PathText name = text_of(path.filename());
    if (name.whole) {
        return std::move(name.text);
    }
    static std::mutex mutex;
    static std::set<std::filesystem::path> told;
    constexpr std::size_t kMostTold = 100;
    const std::scoped_lock lock{mutex};
    if (told.size() < kMostTold && told.insert(path).second) {
        OPENMOO2_LOG_WARN("core", "'{}' is passed over: its name holds a sign that is no text", log::path_str(path));
    }
    return std::nullopt;
}

std::string shortened(std::string_view text, std::size_t most) {
    // The end of the letter at `at`; a byte that begins none counts as one.
    const auto behind = [text](std::size_t at) {
        return at + std::max<std::size_t>(next_of(text.substr(at)).bytes, 1);
    };
    // The start of the letter that ends at `end`.
    const auto before = [text](std::size_t end) {
        for (std::size_t n = 1; n <= 4 && n <= end; ++n) {
            if (next_of(text.substr(end - n)).bytes == n) {
                return end - n;
            }
        }
        return end - 1;
    };
    const std::size_t last_part = most / 3;
    std::size_t head = 0;
    std::size_t at = 0;
    for (std::size_t letters = 0; letters < most && at < text.size(); ++letters) {
        at = behind(at);
        head = letters < most - last_part ? at : head;
    }
    if (at >= text.size()) {
        return std::string{text};
    }
    std::size_t tail = text.size();
    for (std::size_t k = 0; k < last_part; ++k) {
        tail = before(tail);
    }
    return std::format("{} ... {}", text.substr(0, head), text.substr(std::max(tail, head)));
}

std::string quoted_title(std::string_view title, std::size_t most) {
    std::string out = shortened(title, most);
    std::ranges::replace_if(out, [](char c) { return c == '\n' || c == '\r' || c == '\t'; }, ' ');
    // The straight one, and every sign that is read as one: double quotes of all languages, angle quotes, a double
    // prime.
    for (const std::string_view mark :
         {"\"", "\u201c", "\u201d", "\u201e", "\u201f", "\u00ab", "\u00bb", "\u2033", "\u2036", "\u275d", "\u275e",
          "\u301d", "\u301e", "\u301f", "\uff02",
          // and the single ones, of which two look like a double one
          "`", "\u00b4", "\u2018", "\u2019", "\u201a", "\u201b", "\u2032", "\u2035", "\u2039", "\u203a", "\uff07"}) {
        for (std::size_t at = out.find(mark); at != std::string::npos; at = out.find(mark, at + 1)) {
            out.replace(at, mark.size(), "'");
        }
    }
    const auto twice = std::ranges::unique(out, [](char a, char b) { return a == '\'' && b == '\''; });
    out.erase(twice.begin(), twice.end());
    return '"' + out + '"';
}

}  // namespace openmoo2
