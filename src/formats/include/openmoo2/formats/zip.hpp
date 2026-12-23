// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A minimal ZIP reader for the official patch archives (issue #63): the central directory, entries stored or
// deflated, CRC-32 checked. No zip64, no encryption, no multi-disk archives; those are reported as
// unsupported_format. Own inflate (RFC 1951) so that no compression library is needed.
//
// Like the disc readers: read only, bounds checked, errors are values (DiscError with the archive, the entry and the
// offsets involved), bounded memory (an entry is limited to kMaxZipEntryBytes, a decompressed stream may not exceed
// its declared size), fuzzed in tests/fuzz/zip_fuzz.cpp.
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "openmoo2/formats/disc.hpp"

namespace openmoo2::formats {

inline constexpr std::uint64_t kMaxZipEntryBytes = 256ULL << 20;
inline constexpr std::size_t kMaxZipEntries = 20000;

// One entry of the central directory.
struct ZipEntry {
    std::string name{};        // as stored ('/' separated; a trailing '/' marks a folder)
    std::uint16_t method = 0;  // 0 stored, 8 deflate
    std::uint32_t crc32 = 0;
    std::uint64_t compressed_size = 0;
    std::uint64_t size = 0;
    std::uint64_t header_offset = 0;  // local file header
    [[nodiscard]] bool is_directory() const noexcept { return !name.empty() && name.back() == '/'; }
};

// A zip archive opened for reading.
class ZipArchive {
public:
    // Reads the end-of-central-directory record and the central directory.
    [[nodiscard]] static DiscResult<ZipArchive> open(std::shared_ptr<const ByteSource> source);

    [[nodiscard]] const std::vector<ZipEntry>& entries() const noexcept { return entries_; }
    [[nodiscard]] const std::string& name() const noexcept { return source_->name(); }

    // The whole decompressed entry; checks size and CRC-32.
    [[nodiscard]] DiscResult<std::vector<std::uint8_t>> read(const ZipEntry& entry) const;

private:
    explicit ZipArchive(std::shared_ptr<const ByteSource> source) : source_(std::move(source)) {}
    std::shared_ptr<const ByteSource> source_;
    std::vector<ZipEntry> entries_{};
};

// Raw deflate stream (RFC 1951) to exactly `expected` bytes. Error text without a file name (`where` is prefixed).
[[nodiscard]] DiscResult<std::vector<std::uint8_t>> inflate_raw(std::span<const std::uint8_t> input,
                                                                std::uint64_t expected, std::string_view where);

// CRC-32 as zip uses it.
[[nodiscard]] std::uint32_t crc32_of(std::span<const std::uint8_t> data, std::uint32_t crc = 0) noexcept;

}  // namespace openmoo2::formats
