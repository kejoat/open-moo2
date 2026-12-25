// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Text and file names as UTF-8 (#1044, #1045). Nothing here throws for what a file or a folder holds: Microsoft's
// library does when it turns a name into text or back, and a name out of somebody's file is not ours to trust.
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace openmoo2 {

// Adds one character; `c` is a code point below 0x110000.
void append_utf8(std::string& out, std::uint32_t c);

// Whether the bytes are UTF-8 as the standard has it: the shortest form, no halves of a pair.
[[nodiscard]] bool is_utf8(std::string_view bytes) noexcept;

// Bytes in the old Western encoding of Windows (code page 1252, "ANSI" in old editors) as UTF-8.
[[nodiscard]] std::string from_windows_1252(std::string_view bytes);

// The same text where it is UTF-8, else read as from_windows_1252.
[[nodiscard]] std::string to_valid_utf8(std::string_view bytes);

// A path out of a text. On Windows bytes that are no UTF-8 are read as from_windows_1252; elsewhere a name is bytes.
[[nodiscard]] std::filesystem::path path_from_text(std::string_view text);

// A path as text, with the separators it has. What Windows allows in a name and no text can hold (half of a pair)
// becomes the replacement sign.
[[nodiscard]] std::string path_to_text(const std::filesystem::path& path);

// The last part of a path that a folder's list gave, as text; nullopt for one that is no text (path_to_text): no list
// of ours can offer it, so it is passed over. The log names each such file once.
[[nodiscard]] std::optional<std::string> listed_name(const std::filesystem::path& path);

}  // namespace openmoo2
