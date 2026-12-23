// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// LBX archives of Master of Orion II (spec: docs/re/formats/lbx.md; verified round trip on all archives of the 1.31 and
// 1.40b23 data). Layout, all little-endian:
//   u16 count | u32 magic 0x0000FEAD | u16 version | u32 offsets[count + 1] | padding up to offsets[0] | entries
// The entries lie back to back; offsets[count] is the file size. The padding is kept (it is not always zero), so a
// parsed archive serialises byte-identically. Files with the extension .LBX that start with the Smacker magic are
// videos, not archives: identified, never an error.
//
// No I/O in the parser (it works on a byte span); read_lbx_file() is the thin file helper. All reads are bounds
// checked and all errors are values (Expected), never exceptions or undefined behaviour.
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/expected.hpp"

namespace openmoo2::formats {

using Bytes = std::vector<std::uint8_t>;

inline constexpr std::uint32_t kLbxMagic = 0x0000FEAD;
inline constexpr std::size_t kLbxHeaderSize = 8;  // count, magic, version

// Stable identifiers (to_string); they appear in the JSON output of openmoo2-tool.
enum class LbxErrorCode : std::uint8_t {
    too_short,              // fewer bytes than the fixed header
    bad_magic,              // neither an LBX archive nor a known video
    video,                  // parse_lbx_archive() on a Smacker video
    truncated_video,        // Smacker magic but the header fields do not fit
    table_truncated,        // the offset table does not fit into the file
    first_offset_in_table,  // offsets[0] points into the offset table
    offsets_out_of_order,   // offsets[i + 1] < offsets[i]
    offset_beyond_file,     // offsets[count] > file size
    too_large,              // serialising: the data would not fit 32-bit offsets
    io,                     // the file could not be read
};
// What the LBX reader refuses.
[[nodiscard]] std::string_view to_string(LbxErrorCode code) noexcept;

struct LbxError {
    LbxErrorCode code = LbxErrorCode::io;
    std::string file{};        // name as given by the caller
    std::uint64_t offset = 0;  // byte offset in the file where the problem was found
    std::string message{};     // complete text: file, offset and the values involved
};

// What guess_entry_type() recognises (hypothesis from headers and sizes only, nothing is decoded).
enum class EntryType : std::uint8_t {
    empty,
    wav,
    xmidi,
    midi,
    eleblst2,
    voc,
    image,
    image_anim,
    text_table,
    record_table,
    palette_768,
    palette,
    text,
    other
};
// "empty", "wav", "xmidi", "midi", "eleblst2", "voc", "image", "image-anim", "text-table", "record-table",
// "palette?" (768 bytes, none in the files), "palette" (the 12,544-byte entries of the font archives), "text", "other"
// (the names of original/tools/lbx.py).
[[nodiscard]] std::string_view to_string(EntryType type) noexcept;
// File extension for extracted entries without the dot: wav, xmi, mid, else bin.
[[nodiscard]] std::string_view file_extension(EntryType type) noexcept;
[[nodiscard]] EntryType guess_entry_type(std::span<const std::uint8_t> entry) noexcept;

// An archive in memory, kept so that it can be written back byte for byte.
class LbxArchive {
public:
    std::uint16_t version = 0;  // u16 at offset 6 (0 in all known files)
    Bytes padding{};            // bytes between the offset table and the first entry
    std::vector<Bytes> entries{};
    Bytes tail{};  // bytes after offsets[count] (empty in all known files)

    [[nodiscard]] std::size_t count() const noexcept { return entries.size(); }
    // Offset of the first entry (= end of the padding).
    [[nodiscard]] std::uint64_t data_start() const noexcept;
    // Offset of entry i (i == count() gives the end of the last entry); i must be <= count().
    [[nodiscard]] std::uint64_t entry_offset(std::size_t i) const noexcept;
    // Size of the file serialize() writes.
    [[nodiscard]] std::uint64_t file_size() const noexcept;

    // Writes header, padding, entries and tail; the offsets are recomputed from the entry sizes. Fails with
    // too_large when an offset does not fit 32 bits or there are more than 65535 entries.
    [[nodiscard]] Expected<Bytes, LbxError> serialize(std::string_view name = "<memory>") const;
};

// Header of a Smacker video (the "video LBX": INTRO, *FIN, SIMTEX).
struct SmackerInfo {
    std::string signature{};  // "SMK2" or "SMK4"
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::uint32_t frames = 0;
};

// A file named .LBX is an archive or a video.
enum class LbxFileKind : std::uint8_t { archive, video };

struct LbxFile {
    LbxFileKind kind = LbxFileKind::archive;
    std::uint64_t size = 0;  // size of the parsed bytes
    LbxArchive archive{};    // kind == archive
    SmackerInfo video{};     // kind == video
};

// Archive or video; anything else is an error. `name` appears in the error messages.
[[nodiscard]] Expected<LbxFile, LbxError> parse_lbx_file(std::span<const std::uint8_t> data,
                                                         std::string_view name = "<memory>");
// Archives only: a video gives LbxErrorCode::video.
[[nodiscard]] Expected<LbxArchive, LbxError> parse_lbx_archive(std::span<const std::uint8_t> data,
                                                               std::string_view name = "<memory>");

// Thin file helper: reads the whole file and calls parse_lbx_file() (name = the path as given).
[[nodiscard]] Expected<LbxFile, LbxError> read_lbx_file(const std::filesystem::path& path);

// The same structural checks as parse_lbx_file() (header, offset table, last offset against the real file size) for
// a file on disk, but reading only the header and the table (at most about 260 KB), so a whole data folder is checked
// in a moment. A file that fails is damaged (cut off, not an archive), not merely a different version (issue #292).
[[nodiscard]] Expected<LbxFileKind, LbxError> check_lbx_layout(const std::filesystem::path& path);

}  // namespace openmoo2::formats
