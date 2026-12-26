// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The LBX container: parsing, writing back byte for byte, layout check and a guess of an entry's kind.
#include "openmoo2/formats/lbx.hpp"

#include <algorithm>
#include <format>
#include <fstream>
#include <limits>

#include "openmoo2/core/log.hpp"
#include "openmoo2/core/utf8.hpp"

namespace openmoo2::formats {
namespace {

using Span = std::span<const std::uint8_t>;

// Bounds-checked little-endian reads: callers check the size first, the assert-like clamp keeps a bug from reading
// outside the span.
std::uint32_t read_le(Span data, std::size_t offset, std::size_t width) noexcept {
    if (offset > data.size() || width > data.size() - offset) {
        return 0;
    }
    std::uint32_t v = 0;
    for (std::size_t i = 0; i < width; ++i) {
        v |= static_cast<std::uint32_t>(data[offset + i]) << (8 * i);
    }
    return v;
}
std::uint16_t u16_at(Span d, std::size_t o) noexcept {
    return static_cast<std::uint16_t>(read_le(d, o, 2));
}
std::uint32_t u32_at(Span d, std::size_t o) noexcept {
    return read_le(d, o, 4);
}

// Appends a little-endian value.
void put_le(Bytes& out, std::uint64_t v, std::size_t width) {
    for (std::size_t i = 0; i < width; ++i) {
        out.push_back(static_cast<std::uint8_t>((v >> (8 * i)) & 0xFF));
    }
}

// Every refusal of this file is made here.
LbxError make_error(LbxErrorCode code, std::string_view file, std::uint64_t offset, std::string detail) {
    OPENMOO2_LOG_DEBUG("formats", "{}: LBX {} at offset {}: {}", log::untrusted(file), to_string(code), offset, detail);
    return {.code = code,
            .file = std::string{file},
            .offset = offset,
            .message = std::format("{}: offset {}: {}", file, offset, detail)};
}

bool starts_with(Span data, std::string_view tag, std::size_t at = 0) noexcept {
    return at <= data.size() && data.size() - at >= tag.size() &&
           std::equal(tag.begin(), tag.end(), data.begin() + static_cast<std::ptrdiff_t>(at),
                      [](char c, std::uint8_t b) { return static_cast<std::uint8_t>(c) == b; });
}

// Video signature, and a byte that a text table may hold.
bool is_smacker(Span data) noexcept {
    return starts_with(data, "SMK2") || starts_with(data, "SMK4");
}

bool printable_or_nul(std::uint8_t c) noexcept {
    return c == 0 || (c >= 32 && c < 127);
}

}  // namespace

std::string_view to_string(LbxErrorCode code) noexcept {
    switch (code) {
        case LbxErrorCode::too_short:
            return "too-short";
        case LbxErrorCode::bad_magic:
            return "bad-magic";
        case LbxErrorCode::video:
            return "video";
        case LbxErrorCode::truncated_video:
            return "truncated-video";
        case LbxErrorCode::table_truncated:
            return "table-truncated";
        case LbxErrorCode::first_offset_in_table:
            return "first-offset-in-table";
        case LbxErrorCode::offsets_out_of_order:
            return "offsets-out-of-order";
        case LbxErrorCode::offset_beyond_file:
            return "offset-beyond-file";
        case LbxErrorCode::too_large:
            return "too-large";
        case LbxErrorCode::io:
            return "io";
    }
    return "unknown";
}

std::string_view to_string(EntryType type) noexcept {
    switch (type) {
        case EntryType::empty:
            return "empty";
        case EntryType::wav:
            return "wav";
        case EntryType::xmidi:
            return "xmidi";
        case EntryType::midi:
            return "midi";
        case EntryType::eleblst2:
            return "eleblst2";
        case EntryType::voc:
            return "voc";
        case EntryType::image:
            return "image";
        case EntryType::image_anim:
            return "image-anim";
        case EntryType::text_table:
            return "text-table";
        case EntryType::record_table:
            return "record-table";
        case EntryType::palette_768:
            return "palette?";
        case EntryType::palette:
            return "palette";
        case EntryType::text:
            return "text";
        case EntryType::other:
            return "other";
    }
    return "other";
}

std::string_view file_extension(EntryType type) noexcept {
    switch (type) {
        case EntryType::wav:
            return "wav";
        case EntryType::xmidi:
            return "xmi";
        case EntryType::midi:
            return "mid";
        default:
            return "bin";
    }
}

EntryType guess_entry_type(Span e) noexcept {
    const std::size_t n = e.size();
    if (n == 0) {
        return EntryType::empty;
    }
    if (starts_with(e, "RIFF") && starts_with(e, "WAVE", 8)) {
        return EntryType::wav;
    }
    if (starts_with(e, "FORM") && (starts_with(e, "XDIR", 8) || starts_with(e, "XMID", 8))) {
        return EntryType::xmidi;
    }
    if (starts_with(e, "MThd")) {
        return EntryType::midi;
    }
    if (starts_with(e, "ELEBLST2")) {
        return EntryType::eleblst2;
    }
    if (starts_with(e, "Creative Voice File")) {
        return EntryType::voc;
    }
    // Image: u16 w, u16 h, u16 0, u16 frames, u16 ?, u16 flags, u32 frame offsets[frames + 1], the last = entry size.
    if (n >= 16) {
        const std::size_t w = u16_at(e, 0);
        const std::size_t h = u16_at(e, 2);
        const std::size_t z = u16_at(e, 4);
        const std::size_t frames = u16_at(e, 6);
        if (z == 0 && frames >= 1 && frames <= 1024 && w > 0 && w <= 4096 && h > 0 && h <= 4096 &&
            12 + 4 * (frames + 1) <= n) {
            const std::size_t table_end = 12 + 4 * (frames + 1);
            bool ok = u32_at(e, 12 + 4 * frames) == n && u32_at(e, 12) >= table_end;
            for (std::size_t i = 0; ok && i < frames; ++i) {
                ok = u32_at(e, 12 + 4 * i) <= u32_at(e, 12 + 4 * (i + 1));
            }
            if (ok) {
                return frames == 1 ? EntryType::image : EntryType::image_anim;
            }
        }
    }
    // Text or record table: u16 count, u16 record size, count * size bytes.
    if (n >= 4) {
        const std::size_t count = u16_at(e, 0);
        const std::size_t rec = u16_at(e, 2);
        if (count >= 1 && rec >= 1 && 4 + count * rec == n) {
            const auto payload = e.subspan(4);
            const auto printable = static_cast<std::size_t>(std::ranges::count_if(payload, printable_or_nul));
            return printable * 10 >= payload.size() * 9 ? EntryType::text_table : EntryType::record_table;
        }
    }
    if (n == 768) {
        return EntryType::palette_768;
    }
    if (n == 12544) {
        return EntryType::palette;
    }
    const auto texty = static_cast<std::size_t>(std::ranges::count_if(
        e, [](std::uint8_t c) { return c == 0 || c == 9 || c == 10 || c == 13 || (c >= 32 && c < 127); }));
    if (texty * 20 >= n * 19) {
        return EntryType::text;
    }
    return EntryType::other;
}

std::uint64_t LbxArchive::data_start() const noexcept {
    return kLbxHeaderSize + 4 * (static_cast<std::uint64_t>(entries.size()) + 1) + padding.size();
}

std::uint64_t LbxArchive::entry_offset(std::size_t i) const noexcept {
    std::uint64_t pos = data_start();
    for (std::size_t k = 0; k < i && k < entries.size(); ++k) {
        pos += entries[k].size();
    }
    return pos;
}

std::uint64_t LbxArchive::file_size() const noexcept {
    return entry_offset(entries.size()) + tail.size();
}

Expected<Bytes, LbxError> LbxArchive::serialize(std::string_view name) const {
    if (entries.size() > std::numeric_limits<std::uint16_t>::max()) {
        return Unexpected{make_error(LbxErrorCode::too_large, name, 0,
                                     std::format("{} entries, at most 65535 fit the 16-bit count", entries.size()))};
    }
    if (file_size() > std::numeric_limits<std::uint32_t>::max()) {
        return Unexpected{make_error(LbxErrorCode::too_large, name, 0,
                                     std::format("file of {} bytes does not fit 32-bit offsets", file_size()))};
    }
    Bytes out;
    out.reserve(static_cast<std::size_t>(file_size()));
    put_le(out, entries.size(), 2);
    put_le(out, kLbxMagic, 4);
    put_le(out, version, 2);
    std::uint64_t pos = data_start();
    put_le(out, pos, 4);
    for (const Bytes& e : entries) {
        pos += e.size();
        put_le(out, pos, 4);
    }
    out.insert(out.end(), padding.begin(), padding.end());
    for (const Bytes& e : entries) {
        out.insert(out.end(), e.begin(), e.end());
    }
    out.insert(out.end(), tail.begin(), tail.end());
    OPENMOO2_LOG_TRACE("formats", "{}: LBX written, {} entries, {} bytes", log::untrusted(name), entries.size(),
                       out.size());
    return out;
}

Expected<LbxFile, LbxError> parse_lbx_file(Span data, std::string_view name) {
    const std::uint64_t size = data.size();
    if (is_smacker(data)) {
        if (size < 16) {
            return Unexpected{make_error(LbxErrorCode::truncated_video, name, 0,
                                         std::format("Smacker header needs 16 bytes, file has {}", size))};
        }
        LbxFile file{.kind = LbxFileKind::video, .size = size};
        file.video = {.signature = std::string(data.begin(), data.begin() + 4),
                      .width = u32_at(data, 4),
                      .height = u32_at(data, 8),
                      .frames = u32_at(data, 12)};
        return file;
    }
    if (size < kLbxHeaderSize) {
        return Unexpected{make_error(LbxErrorCode::too_short, name, 0,
                                     std::format("{} bytes, too short for an LBX header ({})", size, kLbxHeaderSize))};
    }
    const std::size_t count = u16_at(data, 0);
    const std::uint32_t magic = u32_at(data, 2);
    if (magic != kLbxMagic) {
        return Unexpected{make_error(LbxErrorCode::bad_magic, name, 2,
                                     std::format("magic 0x{:08X}, expected 0x{:08X}", magic, kLbxMagic))};
    }
    const std::uint64_t table_end = kLbxHeaderSize + 4 * (static_cast<std::uint64_t>(count) + 1);
    if (table_end > size) {
        return Unexpected{make_error(
            LbxErrorCode::table_truncated, name, kLbxHeaderSize,
            std::format("offset table of {} entries ends at {}, file has {} bytes", count, table_end, size))};
    }
    std::vector<std::uint32_t> offsets(count + 1);
    for (std::size_t i = 0; i <= count; ++i) {
        offsets[i] = u32_at(data, kLbxHeaderSize + 4 * i);
    }
    if (offsets[0] < table_end) {
        return Unexpected{make_error(
            LbxErrorCode::first_offset_in_table, name, kLbxHeaderSize,
            std::format("first offset {} lies inside the offset table (ends at {})", offsets[0], table_end))};
    }
    for (std::size_t i = 0; i < count; ++i) {
        if (offsets[i + 1] < offsets[i]) {
            return Unexpected{make_error(LbxErrorCode::offsets_out_of_order, name, kLbxHeaderSize + 4 * (i + 1),
                                         std::format("offset table entry {} is {}, less than the previous {}", i + 1,
                                                     offsets[i + 1], offsets[i]))};
        }
    }
    if (offsets[count] > size) {
        return Unexpected{make_error(LbxErrorCode::offset_beyond_file, name, kLbxHeaderSize + 4 * count,
                                     std::format("last offset {} is beyond the file size {}", offsets[count], size))};
    }
    if (offsets[count] != size) {
        OPENMOO2_LOG_WARN("formats", "{}: last offset {} != file size {}, keeping {} trailing bytes",
                          log::untrusted(name), offsets[count], size, size - offsets[count]);
    }
    LbxFile file{.kind = LbxFileKind::archive, .size = size};
    LbxArchive& a = file.archive;
    a.version = u16_at(data, 6);
    a.padding.assign(data.begin() + static_cast<std::ptrdiff_t>(table_end),
                     data.begin() + static_cast<std::ptrdiff_t>(offsets[0]));
    a.entries.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        a.entries.emplace_back(data.begin() + offsets[i], data.begin() + offsets[i + 1]);
    }
    a.tail.assign(data.begin() + offsets[count], data.end());
    OPENMOO2_LOG_TRACE("formats", "{}: LBX archive, {} entries, {} bytes, version {}", log::untrusted(name), count,
                       size, a.version);
    return file;
}

Expected<LbxArchive, LbxError> parse_lbx_archive(Span data, std::string_view name) {
    auto file = parse_lbx_file(data, name);
    if (!file) {
        return Unexpected{file.error()};
    }
    if (file->kind == LbxFileKind::video) {
        return Unexpected{
            make_error(LbxErrorCode::video, name, 0,
                       std::format("starts with {}: a Smacker video, not an archive", file->video.signature))};
    }
    return std::move(file->archive);
}

Expected<LbxFile, LbxError> read_lbx_file(const std::filesystem::path& path) {
    const std::string name = path_to_generic_text(path);
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) {
        return Unexpected{make_error(LbxErrorCode::io, name, 0, "cannot open the file for reading")};
    }
    const std::streamoff end = in.tellg();
    if (end < 0) {
        return Unexpected{make_error(LbxErrorCode::io, name, 0, "cannot determine the file size")};
    }
    Bytes data(static_cast<std::size_t>(end));
    in.seekg(0);
    in.read(reinterpret_cast<char*>(data.data()), end);  // NOLINT(cppcoreguidelines-pro-type-reinterpret-cast)
    if (!in) {
        return Unexpected{make_error(LbxErrorCode::io, name, 0, std::format("read failed ({} bytes expected)", end))};
    }
    OPENMOO2_LOG_DEBUG("formats", "read {} ({} bytes)", log::path_str(path), data.size());
    return parse_lbx_file(data, name);
}

namespace {

// The bytes a Smacker film has by its own header: the 104 of the header, five per frame (size and kind), the trees and
// the frames (docs/re/formats/smacker.md). `head` may end before the table of the sizes does: then what is certain.
std::uint64_t film_size(Span head) noexcept {
    constexpr std::size_t kFilmHeader = 104, kFrames = 12, kTrees = 52;
    if (head.size() < kFilmHeader) {
        return kFilmHeader;
    }
    const std::uint64_t frames = u32_at(head, kFrames);
    std::uint64_t need = kFilmHeader + 5 * frames + u32_at(head, kTrees);
    if (kFilmHeader + 4 * frames <= head.size()) {
        for (std::size_t i = 0; i < frames; ++i) {
            need += u32_at(head, kFilmHeader + 4 * i) & ~3U;  // the low two bits are marks
        }
    }
    return need;
}

}  // namespace

Expected<LbxFileKind, LbxError> check_lbx_layout(const std::filesystem::path& path) {
    const std::string name = path_to_generic_text(path);
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) {
        return Unexpected{make_error(LbxErrorCode::io, name, 0, "cannot open the file for reading")};
    }
    const std::streamoff end = in.tellg();
    if (end < 0) {
        return Unexpected{make_error(LbxErrorCode::io, name, 0, "cannot determine the file size")};
    }
    const auto size = static_cast<std::uint64_t>(end);
    // Header plus the largest offset table a 16-bit count can have.
    constexpr std::uint64_t kMostNeeded = kLbxHeaderSize + 4 * (65535 + 1);
    Bytes head(static_cast<std::size_t>(std::min(size, kMostNeeded)));
    in.seekg(0);
    in.read(reinterpret_cast<char*>(head.data()),  // NOLINT(cppcoreguidelines-pro-type-reinterpret-cast)
            static_cast<std::streamsize>(head.size()));
    if (!in) {
        return Unexpected{
            make_error(LbxErrorCode::io, name, 0, std::format("read failed ({} bytes expected)", head.size()))};
    }
    if (is_smacker(head)) {
        if (size < 16) {
            return Unexpected{make_error(LbxErrorCode::truncated_video, name, 0,
                                         std::format("Smacker header needs 16 bytes, file has {}", size))};
        }
        if (const std::uint64_t need = film_size(head); need > size) {
            return Unexpected{make_error(LbxErrorCode::offset_beyond_file, name, size,
                                         std::format("the film needs {} bytes, the file has {}", need, size))};
        }
        return LbxFileKind::video;
    }
    if (size < kLbxHeaderSize) {
        return Unexpected{make_error(LbxErrorCode::too_short, name, 0,
                                     std::format("{} bytes, too short for an LBX header ({})", size, kLbxHeaderSize))};
    }
    const std::size_t count = u16_at(head, 0);
    const std::uint32_t magic = u32_at(head, 2);
    if (magic != kLbxMagic) {
        return Unexpected{make_error(LbxErrorCode::bad_magic, name, 2,
                                     std::format("magic 0x{:08X}, expected 0x{:08X}", magic, kLbxMagic))};
    }
    const std::uint64_t table_end = kLbxHeaderSize + 4 * (static_cast<std::uint64_t>(count) + 1);
    if (table_end > size) {
        return Unexpected{make_error(
            LbxErrorCode::table_truncated, name, kLbxHeaderSize,
            std::format("offset table of {} entries ends at {}, file has {} bytes", count, table_end, size))};
    }
    std::uint32_t previous = u32_at(head, kLbxHeaderSize);
    if (previous < table_end) {
        return Unexpected{
            make_error(LbxErrorCode::first_offset_in_table, name, kLbxHeaderSize,
                       std::format("first offset {} lies inside the offset table (ends at {})", previous, table_end))};
    }
    for (std::size_t i = 1; i <= count; ++i) {
        const std::uint32_t now = u32_at(head, kLbxHeaderSize + 4 * i);
        if (now < previous) {
            return Unexpected{
                make_error(LbxErrorCode::offsets_out_of_order, name, kLbxHeaderSize + 4 * i,
                           std::format("offset table entry {} is {}, less than the previous {}", i, now, previous))};
        }
        previous = now;
    }
    if (previous > size) {
        return Unexpected{make_error(LbxErrorCode::offset_beyond_file, name, kLbxHeaderSize + 4 * count,
                                     std::format("last offset {} is beyond the file size {}", previous, size))};
    }
    OPENMOO2_LOG_TRACE("formats", "{}: layout ok, {} entries, {} bytes", log::untrusted(name), count, size);
    return LbxFileKind::archive;
}

}  // namespace openmoo2::formats
