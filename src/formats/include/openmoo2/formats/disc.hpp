// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Disc images as sources of the player's own game data (issue #32, ADR 0001): plain ISO (2048-byte sectors), raw
// MODE1/2352 and MODE2/2352 (XA form 1) BIN files with a cue sheet or without, CloneCD IMG (2352) with its CCD, Alcohol
// MDS/MDF (issue #63), and the ISO 9660 file system on the first data track. Adapted from the OpenA4 disc readers,
// reduced to what the importer needs: one data track, read only, no audio, no Joliet or Rock Ridge (the plain ISO names
// of the game disc hold every name the game uses).
//
// No game rules and no I/O beyond ByteSource. All reads are bounds checked and all errors are values (DiscError
// with the file, the sector or offset and the values involved), never exceptions or undefined behaviour, so the
// parsers can be fuzzed (tests/fuzz/disc_fuzz.cpp).
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "openmoo2/core/expected.hpp"

namespace openmoo2::formats {

inline constexpr std::uint32_t kUserSectorSize = 2048;  // user data of a data sector
inline constexpr std::uint32_t kRawSectorSize = 2352;   // one CD frame (sync + header + data + EDC/ECC)
inline constexpr std::uint32_t kSubchannelSize = 96;    // appended by some tools (2448-byte sectors)

// Stable identifiers (to_string); the tool prints them in its JSON error output.
enum class DiscErrorCode : std::uint8_t {
    io,                  // the file could not be opened or read
    unsupported_format,  // not a disc image type we read (NRG, CHD, a multi-session MDS, ...), MODE2 Form 2, FILE type
                         // ...
    bad_cue,             // cue sheet unreadable or without a usable data track
    not_a_volume,        // no ISO 9660 primary volume descriptor where one must be
    bad_sector,          // raw sector without sync pattern or with the wrong mode byte
    bad_filesystem,      // malformed ISO 9660 structure (directory records, extents, loops, limits)
    out_of_range,        // a read outside the image or the track
};
// Code and error of the disc image and archive readers.
[[nodiscard]] std::string_view to_string(DiscErrorCode code) noexcept;

struct DiscError {
    DiscErrorCode code = DiscErrorCode::io;
    std::string message{};  // complete text: image name, sector/offset and the values involved
};
template <class T>
using DiscResult = Expected<T, DiscError>;
using DiscStatus = std::optional<DiscError>;  // nullopt = success

// ---- byte sources ---------------------------------------------------------------------------------------------

// Random-access read-only bytes with 64-bit offsets. A read outside [0, size()) is an error, never a short read.
// Not thread-safe (the file source keeps one stream).
class ByteSource {
public:
    // Random access to the bytes of an image or archive; reads are all or nothing.
    ByteSource() = default;
    ByteSource(const ByteSource&) = delete;
    ByteSource& operator=(const ByteSource&) = delete;
    virtual ~ByteSource() = default;

    [[nodiscard]] virtual std::uint64_t size() const noexcept = 0;
    [[nodiscard]] virtual const std::string& name() const noexcept = 0;  // for messages (path or a test label)
    [[nodiscard]] virtual DiscStatus read(std::uint64_t offset, std::span<std::uint8_t> out) const = 0;
};

// Bytes already in memory.
class MemorySource final : public ByteSource {
public:
    MemorySource(std::string name, std::span<const std::uint8_t> bytes)
        : name_(std::move(name)), bytes_(bytes.begin(), bytes.end()) {}
    [[nodiscard]] std::uint64_t size() const noexcept override { return bytes_.size(); }
    [[nodiscard]] const std::string& name() const noexcept override { return name_; }
    [[nodiscard]] DiscStatus read(std::uint64_t offset, std::span<std::uint8_t> out) const override;

private:
    std::string name_;
    std::vector<std::uint8_t> bytes_;
};

// Bytes of a file on disk.
class FileSource final : public ByteSource {
public:
    // `error` (if not null) gets the reason when the file cannot be opened; then size() is 0 and every read fails.
    explicit FileSource(const std::filesystem::path& path, DiscStatus* error = nullptr);
    [[nodiscard]] std::uint64_t size() const noexcept override { return size_; }
    [[nodiscard]] const std::string& name() const noexcept override { return name_; }
    [[nodiscard]] DiscStatus read(std::uint64_t offset, std::span<std::uint8_t> out) const override;

private:
    std::string name_;
    std::uint64_t size_ = 0;
    mutable std::ifstream stream_;
};

// ---- the data track ---------------------------------------------------------------------------------------------

// Sector layout of a data track.
enum class SectorMode : std::uint8_t {
    cooked,     // MODE1/2048: user data only (plain ISO)
    mode1_raw,  // MODE1/2352: sync(12) header(4) data(2048) EDC/ECC(288)
    mode2_raw,  // MODE2/2352 (XA form 1): sync(12) header(4) subheader(8) data(2048) EDC/ECC(280)
};
[[nodiscard]] std::string_view to_string(SectorMode mode) noexcept;

// Where the data track lies in the image file.
struct DataTrack {
    SectorMode mode = SectorMode::cooked;
    std::uint32_t sector_size = kUserSectorSize;  // stride in the file: 2048, 2352 or 2448 (2352 + subchannel)
    std::uint64_t file_offset = 0;                // offset of sector 0 of the volume (INDEX 01 of the track)
    std::uint32_t sectors = 0;                    // sectors that lie completely inside the file
};

// A data track in a byte source. Sector n is the n-th sector of the volume (ISO 9660 extent addresses count from it).
class DiscImage {
public:
    // The user bytes of a data track, sector by sector.
    DiscImage(std::shared_ptr<const ByteSource> source, DataTrack track) : source_(std::move(source)), track_(track) {}

    [[nodiscard]] const std::string& name() const noexcept { return source_->name(); }
    [[nodiscard]] const DataTrack& track() const noexcept { return track_; }

    // The 2048 user bytes of sector `sector`. Raw sectors are checked: sync pattern, header mode byte, and for
    // MODE2 that it is a Form 1 sector. Out of range or malformed sectors are errors naming sector and offset.
    [[nodiscard]] DiscStatus read_sector(std::uint32_t sector, std::span<std::uint8_t, kUserSectorSize> out) const;

private:
    std::shared_ptr<const ByteSource> source_;
    DataTrack track_;
};

// Finds the layout of an image without a cue sheet by looking for the ISO 9660 primary volume descriptor in sector
// 16 for each known stride and header size. Error if none fits (the message lists what was tried).
[[nodiscard]] DiscResult<DiscImage> sniff_disc_image(std::shared_ptr<const ByteSource> source);

// Parsed cue sheet: the first data track.
struct CueTrack {
    std::string file{};  // file name as written (the caller drops the directory part)
    SectorMode mode = SectorMode::cooked;
    std::uint32_t sector_size = kUserSectorSize;
    std::uint64_t index01_frames = 0;  // INDEX 01 as minutes*4500 + seconds*75 + frames
};
// Cue sheet text. Supports FILE ... BINARY, TRACK nn MODE1/2048 | MODE1/2352 | MODE2/2352 | AUDIO, INDEX nn mm:ss:ff;
// REM, TITLE, PERFORMER, FLAGS, CATALOG, ISRC, PREGAP are ignored. `where` names the sheet in errors.
[[nodiscard]] DiscResult<CueTrack> parse_cue(std::string_view text, std::string_view where);

// The first data track of an Alcohol 120% media descriptor (.mds, version 1.x, one session; the data is in the .mdf).
struct MdsTrack {
    SectorMode mode = SectorMode::cooked;
    std::uint32_t sector_size = kUserSectorSize;  // 2048, 2352 or 2448 as stored in the .mdf
    std::uint64_t file_offset = 0;                // offset of the track's first sector in the .mdf
    std::uint32_t sectors = 0;                    // track length as the descriptor states it
};
// Bytes of a .mds file; audio tracks and lead-in entries are skipped. `where` names the file in errors. All reads
// are bounds checked (fuzzed in tests/fuzz/disc_fuzz.cpp).
[[nodiscard]] DiscResult<MdsTrack> parse_mds(std::span<const std::uint8_t> bytes, std::string_view where);

// Dispatches on the extension (case-insensitive): .iso; .cue; .bin (sibling .cue with the same stem if there is one,
// else the layout is sniffed); .img or .ccd (CloneCD: the 2352-byte .img, sniffed); .mds or .mdf (Alcohol 120%: the
// .mds describes the track, the sibling .mdf holds it; an .mdf without a descriptor is sniffed). Anything else (.nrg,
// .chd ...) is unsupported_format.
[[nodiscard]] DiscResult<DiscImage> open_disc_image(const std::filesystem::path& path);

// ---- ISO 9660 ---------------------------------------------------------------------------------------------------

// A file of the volume.
struct IsoFile {
    std::string path{};      // '/'-separated from the root, as stored (usually upper case), without ";1" suffix
    std::uint32_t lba = 0;   // first sector of the extent (counted from the start of the volume)
    std::uint32_t size = 0;  // bytes
};

// Read-only ISO 9660 level 1/2 file system (no Joliet, no Rock Ridge, no multi-extent files).
class Iso9660 {
public:
    // Reads and checks the primary volume descriptor (sector 16) and the root directory record.
    [[nodiscard]] static DiscResult<Iso9660> open(DiscImage image);

    // Name and size of the volume, and the image under it.
    [[nodiscard]] const std::string& volume_id() const noexcept { return volume_id_; }
    [[nodiscard]] std::uint32_t volume_sectors() const noexcept { return volume_sectors_; }
    [[nodiscard]] const DiscImage& image() const noexcept { return image_; }

    // Every file of the volume: the files of a directory first, then its sub directories, in on-disc order.
    // Bounded: at most 64 levels, 100000 entries and no directory visited twice (loops are an error).
    [[nodiscard]] DiscResult<std::vector<IsoFile>> list_files() const;

    // Bytes [offset, offset + out.size()) of the file. A range or extent outside the file/volume is an error.
    [[nodiscard]] DiscStatus read_file(const IsoFile& file, std::uint64_t offset, std::span<std::uint8_t> out) const;

private:
    // A run of sectors on the volume.
    struct Extent {
        std::uint32_t lba = 0;
        std::uint32_t size = 0;
    };
    explicit Iso9660(DiscImage image) : image_(std::move(image)) {}
    [[nodiscard]] DiscResult<std::vector<std::uint8_t>> read_extent(Extent extent, std::string_view what) const;

    DiscImage image_;
    std::string volume_id_{};
    std::uint32_t volume_sectors_ = 0;
    Extent root_{};
};

}  // namespace openmoo2::formats
