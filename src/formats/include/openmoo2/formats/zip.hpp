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
#include "openmoo2/formats/inflate.hpp"

namespace openmoo2::formats {

inline constexpr std::uint64_t kMaxZipEntryBytes = 256ULL << 20;
inline constexpr std::size_t kMaxZipEntries = 20000;

// How much of an archive is believed before any memory is taken for it. Files of strangers get less (package layer).
struct ZipLimits {
    std::size_t entries = kMaxZipEntries;
    std::uint64_t directory_bytes = std::uint64_t{16} << 20;
    // A '\\' in a name is read as '/': Compress-Archive of Windows PowerShell 5.1 writes folders so (#2441).
    bool backslashes_are_slashes = false;
};

// One entry of the central directory.
struct ZipEntry {
    std::string name{};        // as stored ('/' separated; a trailing '/' marks a folder)
    std::uint16_t method = 0;  // 0 stored, 8 deflate
    std::uint32_t crc32 = 0;
    std::uint64_t compressed_size = 0;
    std::uint64_t size = 0;
    std::uint64_t header_offset = 0;  // local file header
    std::uint16_t flags = 0;          // bit 3: sizes and sum follow the data and may be missing in the local header
    [[nodiscard]] bool is_directory() const noexcept { return !name.empty() && name.back() == '/'; }
};

// An entry of an archive as a file of its own that is unpacked only as far as somebody has read, and stays in memory.
// The sum of the archive counts when all of it is there.
class EntrySource final : public ByteSource {
public:
    EntrySource(std::shared_ptr<const ByteSource> archive, ZipEntry entry, std::uint64_t data_at);
    ~EntrySource() override;
    [[nodiscard]] std::uint64_t size() const noexcept override { return entry_.size; }
    [[nodiscard]] const std::string& name() const noexcept override { return entry_.name; }
    [[nodiscard]] DiscStatus read(std::uint64_t offset, std::span<std::uint8_t> out) const override;

    enum class State : std::uint8_t { more, whole, damaged };
    // Unpacks at most about so many bytes further.
    State unpack(std::uint64_t bytes) const;
    [[nodiscard]] State state() const noexcept { return state_; }

private:
    State reach(std::uint64_t bytes) const;
    mutable std::shared_ptr<const ByteSource> archive_;  // until all of it is unpacked
    ZipEntry entry_;
    mutable std::uint64_t next_ = 0;  // the packed bytes that were not read yet: where, and how many
    mutable std::uint64_t left_ = 0;
    mutable std::vector<std::uint8_t> piece_{};
    mutable std::uint32_t sum_ = 0;
    mutable std::size_t summed_ = 0;
    mutable State state_ = State::more;
    std::unique_ptr<StepInflater> inflater_;
};

// A zip archive opened for reading.
class ZipArchive {
public:
    // Reads the end-of-central-directory record and the central directory.
    [[nodiscard]] static DiscResult<ZipArchive> open(std::shared_ptr<const ByteSource> source, ZipLimits limits = {});

    [[nodiscard]] const std::vector<ZipEntry>& entries() const noexcept { return entries_; }
    [[nodiscard]] const std::string& name() const noexcept { return source_->name(); }

    // The whole decompressed entry; checks size and CRC-32.
    [[nodiscard]] DiscResult<std::vector<std::uint8_t>> read(const ZipEntry& entry) const;

    // Where the bytes of an entry begin in the archive, packed or not; their sum is not looked at.
    [[nodiscard]] DiscResult<std::uint64_t> data_at(const ZipEntry& entry) const;

    // The entry as a file to look into: a stored one lies there as it is, a packed one is unpacked as far as it is
    // read.
    [[nodiscard]] DiscResult<std::shared_ptr<const ByteSource>> look_into(const ZipEntry& entry) const;

    // For archives of strangers, whose bytes may say two things: every local header must name the same entry as the
    // directory, no two entries may share a byte, and nothing may stand before the first or behind the end record.
    [[nodiscard]] DiscStatus check_layout() const;

private:
    explicit ZipArchive(std::shared_ptr<const ByteSource> source) : source_(std::move(source)) {}
    std::shared_ptr<const ByteSource> source_;
    std::vector<ZipEntry> entries_{};
    std::uint64_t directory_at_ = 0;        // the central directory
    std::uint64_t end_ = 0;                 // the first byte behind the end record
    bool backslashes_are_slashes_ = false;  // of the limits: the local headers hold the names as written
};

// An archive with stored entries only, in the order given (openmoo2-tool mod pack). No time in it: the same files give
// the same bytes. Empty when a name, a file or their sum is too large for the format.
struct ZipFile {
    std::string name{};
    std::span<const std::uint8_t> bytes{};
};
[[nodiscard]] std::vector<std::uint8_t> write_stored_zip(std::span<const ZipFile> files);

// Raw deflate stream (RFC 1951) to exactly `expected` bytes. Error text without a file name (`where` is prefixed).
[[nodiscard]] DiscResult<std::vector<std::uint8_t>> inflate_raw(std::span<const std::uint8_t> input,
                                                                std::uint64_t expected, std::string_view where);

// CRC-32 as zip uses it.
[[nodiscard]] std::uint32_t crc32_of(std::span<const std::uint8_t> data, std::uint32_t crc = 0) noexcept;

}  // namespace openmoo2::formats
