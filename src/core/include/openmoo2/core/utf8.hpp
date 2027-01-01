// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Text and file names as UTF-8 (#1044, #1045). Nothing here throws for what a file or a folder holds: Microsoft's
// library does when it turns a name into text or back, and a name out of somebody's file is not ours to trust.
#include <cstddef>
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

// Bytes in another old encoding of Windows, by its number; nullopt when they are none in it, and on every other system.
[[nodiscard]] std::optional<std::string> from_code_page(std::string_view bytes, unsigned page);

// Bytes in the old encoding of this Windows, which is another one in Warsaw than in Vienna; from_windows_1252 where the
// system does not say.
[[nodiscard]] std::string from_old_encoding(std::string_view bytes);

// The same text where it is UTF-8, else read as from_old_encoding.
[[nodiscard]] std::string to_valid_utf8(std::string_view bytes);

// A text for a line or a box: as it is when it has at most `most` letters, else its beginning and its end with " ... "
// between them, together so many letters. The end counts, because the reason stands behind a long name. Only whole
// letters (code points); of bytes that are no UTF-8 each counts as one.
[[nodiscard]] std::string shortened(std::string_view text, std::size_t most);

// The title somebody else has written, for a sentence of the program: in quotation marks, one line, shortened() to
// `most` letters. Quotation marks inside of it become ', never two in a row, which would look like one of the
// program's: so it ends where the program ends it.
[[nodiscard]] std::string quoted_title(std::string_view title, std::size_t most);

// Whether the name of a file is text on this system. Elsewhere it is bytes, and any of them count.
#if defined(_WIN32)
inline constexpr bool kNamesAreText = true;
#else
inline constexpr bool kNamesAreText = false;
#endif

// A path out of a text. On Windows bytes that are no UTF-8 are read as from_old_encoding; elsewhere a name is bytes.
[[nodiscard]] std::filesystem::path path_from_text(std::string_view text);

// A path as text, with the separators it has. What Windows allows in a name and no text can hold (half of a pair)
// becomes the replacement sign.
[[nodiscard]] std::string path_to_text(const std::filesystem::path& path);
// The same with / on every system, for the names in the messages of the readers.
[[nodiscard]] std::string path_to_generic_text(const std::filesystem::path& path);

// The last part of a path that a folder's list gave, as text; nullopt for one that is no text (path_to_text): no list
// of ours can offer it, so it is passed over. The log names each such file once.
[[nodiscard]] std::optional<std::string> listed_name(const std::filesystem::path& path);

}  // namespace openmoo2
