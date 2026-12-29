// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Zip archives (stored and deflate) as far as the official patch archives need them (inflate: inflate.cpp).
#include "openmoo2/formats/zip.hpp"

#include <algorithm>
#include <array>
#include <format>

#include "openmoo2/core/log.hpp"
#include "openmoo2/formats/inflate.hpp"
#include "openmoo2/formats/own_sound.hpp"

namespace openmoo2::formats {
namespace {

// Every refusal of this file is made here.
Unexpected<DiscError> fail(DiscErrorCode code, std::string message) {
    OPENMOO2_LOG_DEBUG("formats", "zip {}: {}", to_string(code), log::untrusted(message));
    return Unexpected<DiscError>{DiscError{code, std::move(message)}};
}

// CRC-32 table, and little-endian reads (callers check the size).
constexpr std::array<std::uint32_t, 256> make_crc_table() {
    std::array<std::uint32_t, 256> t{};
    for (std::uint32_t i = 0; i < 256; ++i) {
        std::uint32_t c = i;
        for (int k = 0; k < 8; ++k) {
            c = (c & 1U) != 0 ? 0xEDB88320U ^ (c >> 1) : c >> 1;
        }
        t[i] = c;
    }
    return t;
}
constexpr auto kCrcTable = make_crc_table();

std::uint32_t le16(std::span<const std::uint8_t> b, std::size_t at) {
    return static_cast<std::uint32_t>(b[at]) | (static_cast<std::uint32_t>(b[at + 1]) << 8);
}
std::uint32_t le32(std::span<const std::uint8_t> b, std::size_t at) {
    return le16(b, at) | (le16(b, at + 2) << 16);
}

// Packed data may have so many bytes more than twice the file's size.
constexpr std::uint64_t kPackedMore = 64 * 1024;
// Packed data are read from the disk in pieces of this size.
constexpr std::uint64_t kPiece = 64 * 1024;
// Stands for a size that did not fit into 32 bits (zip64); such an entry is refused when it is read.
constexpr std::uint64_t kZip64Size = 0xFFFFFFFFU;

}  // namespace

std::uint32_t crc32_of(std::span<const std::uint8_t> data, std::uint32_t crc) noexcept {
    std::uint32_t c = ~crc;
    for (const std::uint8_t b : data) {
        c = kCrcTable[(c ^ b) & 0xFFU] ^ (c >> 8);
    }
    return ~c;
}

DiscResult<std::vector<std::uint8_t>> inflate_raw(std::span<const std::uint8_t> input, std::uint64_t expected,
                                                  std::string_view where) {
    if (expected > kMaxZipEntryBytes) {
        return fail(
            DiscErrorCode::unsupported_format,
            std::format("{}: the declared size {} exceeds the limit of {} bytes", where, expected, kMaxZipEntryBytes));
    }
    auto out = inflate(input, expected);
    if (!out) {
        return fail(DiscErrorCode::bad_filesystem, std::format("{}: invalid deflate data: {}", where, out.error()));
    }
    if (out->size() != expected) {
        return fail(
            DiscErrorCode::bad_filesystem,
            std::format("{}: the deflate data holds {} bytes, the archive declares {}", where, out->size(), expected));
    }
    return std::move(*out);
}

DiscResult<ZipArchive> ZipArchive::open(std::shared_ptr<const ByteSource> source, ZipLimits limits) {
    const std::string& name = source->name();
    constexpr std::uint64_t kEocd = 22;
    if (source->size() < kEocd) {
        return fail(DiscErrorCode::not_a_volume,
                    std::format("{}: {} bytes is too short for a zip archive", name, source->size()));
    }
    // The end record sits in the last 22 + 65535 bytes (a comment may follow it).
    const std::uint64_t tail_len = std::min<std::uint64_t>(source->size(), kEocd + 65535);
    const std::uint64_t tail_at = source->size() - tail_len;
    std::vector<std::uint8_t> tail(static_cast<std::size_t>(tail_len));
    if (auto err = source->read(tail_at, tail)) {
        return Unexpected<DiscError>{*err};
    }
    // Search backwards, then the central directory gives the entries.
    std::size_t at = tail.size() - kEocd;
    for (;; --at) {
        if (le32(tail, at) == 0x06054B50U) {
            break;
        }
        if (at == 0) {
            return fail(DiscErrorCode::not_a_volume, std::format("{}: no zip end-of-directory record in the last {} "
                                                                 "bytes; not a zip archive",
                                                                 name, tail_len));
        }
    }
    const std::uint32_t disk = le16(tail, at + 4);
    const std::uint32_t total = le16(tail, at + 10);
    const std::uint64_t cd_size = le32(tail, at + 12);
    const std::uint64_t cd_offset = le32(tail, at + 16);
    if (disk != 0 || le16(tail, at + 6) != 0 || le16(tail, at + 8) != total) {
        return fail(DiscErrorCode::unsupported_format,
                    std::format("{}: multi-disk zip archives are not supported", name));
    }
    if (total == 0xFFFFU || cd_size == 0xFFFFFFFFU || cd_offset == 0xFFFFFFFFU) {
        return fail(DiscErrorCode::unsupported_format, std::format("{}: zip64 archives are not supported", name));
    }
    if (total > limits.entries || cd_size > limits.directory_bytes || cd_offset + cd_size > source->size()) {
        return fail(DiscErrorCode::bad_filesystem,
                    std::format("{}: the central directory ({} entries, {} bytes at offset {}) does not fit the "
                                "archive of {} bytes",
                                name, total, cd_size, cd_offset, source->size()));
    }
    std::vector<std::uint8_t> cd(static_cast<std::size_t>(cd_size));
    if (auto err = source->read(cd_offset, cd)) {
        return Unexpected<DiscError>{*err};
    }
    ZipArchive zip(source);
    zip.backslashes_are_slashes_ = limits.backslashes_are_slashes;
    zip.directory_at_ = cd_offset;
    zip.end_ = tail_at + at + kEocd;
    std::uint64_t packed = 0;  // bytes of all entries together
    std::size_t p = 0;
    for (std::uint32_t i = 0; i < total; ++i) {
        if (cd.size() - p < 46 || le32(cd, p) != 0x02014B50U) {
            return fail(DiscErrorCode::bad_filesystem,
                        std::format("{}: central directory entry {} at offset {} is damaged", name, i, cd_offset + p));
        }
        ZipEntry e;
        const std::uint32_t flags = le16(cd, p + 8);
        e.flags = static_cast<std::uint16_t>(flags);
        e.method = static_cast<std::uint16_t>(le16(cd, p + 10));
        e.crc32 = le32(cd, p + 16);
        e.compressed_size = le32(cd, p + 20);
        e.size = le32(cd, p + 24);
        packed += e.compressed_size == kZip64Size ? 0 : e.compressed_size;
        const std::size_t nlen = le16(cd, p + 28);
        const std::size_t xlen = le16(cd, p + 30);
        const std::size_t clen = le16(cd, p + 32);
        e.header_offset = le32(cd, p + 42);
        if (cd.size() - p - 46 < nlen + xlen + clen) {
            return fail(DiscErrorCode::bad_filesystem,
                        std::format("{}: central directory entry {} at offset {} runs past the directory", name, i,
                                    cd_offset + p));
        }
        e.name.assign(reinterpret_cast<const char*>(cd.data() + p + 46), nlen);
        if (limits.backslashes_are_slashes) {
            std::ranges::replace(e.name, '\\', '/');
        }
        if ((flags & 1U) != 0) {
            return fail(DiscErrorCode::unsupported_format, std::format("{}: entry '{}' is encrypted", name, e.name));
        }
        zip.entries_.push_back(std::move(e));
        p += 46 + nlen + xlen + clen;
    }
    if (packed > source->size()) {
        return fail(DiscErrorCode::bad_filesystem,
                    std::format("{}: the packed data of its {} entries would be {} bytes, the archive has {}", name,
                                total, packed, source->size()));
    }
    OPENMOO2_LOG_DEBUG("formats", "zip {}: {} entries, {} bytes", log::untrusted(name), zip.entries_.size(),
                       source->size());
    return zip;
}

DiscResult<std::vector<std::uint8_t>> ZipArchive::read(const ZipEntry& entry) const {
    const std::string where = std::format("{}: entry '{}'", name(), entry.name);
    if (entry.method != 0 && entry.method != 8) {
        return fail(DiscErrorCode::unsupported_format,
                    std::format("{}: compression method {} is not supported (0 stored and 8 deflate are)", where,
                                entry.method));
    }
    if (entry.size > kMaxZipEntryBytes) {
        return fail(DiscErrorCode::unsupported_format,
                    std::format("{}: size {} exceeds the limit of {} bytes", where, entry.size, kMaxZipEntryBytes));
    }
    std::array<std::uint8_t, 30> head{};
    if (auto err = source_->read(entry.header_offset, head)) {
        return Unexpected<DiscError>{*err};
    }
    if (le32(head, 0) != 0x04034B50U) {
        return fail(DiscErrorCode::bad_filesystem,
                    std::format("{}: no local file header at offset {}", where, entry.header_offset));
    }
    const std::uint64_t data_at = entry.header_offset + 30 + le16(head, 26) + le16(head, 28);
    if (data_at > source_->size() || entry.compressed_size > source_->size() - data_at) {
        return fail(DiscErrorCode::out_of_range,
                    std::format("{}: the data ({} bytes at offset {}) lies outside the archive of {} bytes", where,
                                entry.compressed_size, data_at, source_->size()));
    }
    // Packed data are as long as their file when it is only stored, and else never much larger; what is not so, is not
    // even read.
    if (entry.method == 0 && entry.compressed_size != entry.size) {
        return fail(DiscErrorCode::bad_filesystem, std::format("{}: stored size {} differs from the size {}", where,
                                                               entry.compressed_size, entry.size));
    }
    if (entry.method == 8 && entry.compressed_size > (2 * entry.size) + kPackedMore) {
        return fail(DiscErrorCode::bad_filesystem, std::format("{}: {} packed bytes for a file of {} bytes", where,
                                                               entry.compressed_size, entry.size));
    }
    std::vector<std::uint8_t> raw(static_cast<std::size_t>(entry.compressed_size));
    if (auto err = source_->read(data_at, raw)) {
        return Unexpected<DiscError>{*err};
    }
    std::vector<std::uint8_t> out;
    if (entry.method == 0) {
        out = std::move(raw);
    } else {
        auto inflated = inflate_raw(raw, entry.size, where);
        if (!inflated) {
            return inflated;
        }
        out = std::move(*inflated);
    }
    if (const std::uint32_t crc = crc32_of(out); crc != entry.crc32) {
        return fail(DiscErrorCode::bad_filesystem,
                    std::format("{}: CRC-32 is {:08x}, the archive says {:08x}", where, crc, entry.crc32));
    }
    return out;
}

DiscResult<std::uint64_t> ZipArchive::data_at(const ZipEntry& entry) const {
    std::array<std::uint8_t, 30> head{};
    if (auto err = source_->read(entry.header_offset, head)) {
        return Unexpected<DiscError>{*err};
    }
    const std::uint64_t data_at = entry.header_offset + 30 + le16(head, 26) + le16(head, 28);
    const bool fits = entry.method == 0   ? entry.compressed_size == entry.size
                      : entry.method == 8 ? entry.compressed_size <= (2 * entry.size) + kPackedMore
                                          : false;
    if (!fits || entry.size > kMaxZipEntryBytes || le32(head, 0) != 0x04034B50U || data_at > source_->size() ||
        entry.compressed_size > source_->size() - data_at) {
        return fail(DiscErrorCode::bad_filesystem,
                    std::format("{}: the data of entry '{}' are not where they should be", name(), entry.name));
    }
    return data_at;
}

DiscResult<std::shared_ptr<const ByteSource>> ZipArchive::look_into(const ZipEntry& entry) const {
    const auto at = data_at(entry);
    if (!at) {
        return Unexpected<DiscError>{at.error()};
    }
    if (entry.method == 0) {
        return std::shared_ptr<const ByteSource>{std::make_shared<PartSource>(source_, *at, entry.size)};
    }
    return std::shared_ptr<const ByteSource>{std::make_shared<EntrySource>(source_, entry, *at)};
}

EntrySource::EntrySource(std::shared_ptr<const ByteSource> archive, ZipEntry entry, std::uint64_t data_at)
    : archive_(std::move(archive)), entry_(std::move(entry)), next_(data_at), left_(entry_.compressed_size) {
    inflater_ = std::make_unique<StepInflater>(
        [this]() -> std::span<const std::uint8_t> {
            piece_.resize(static_cast<std::size_t>(std::min(left_, kPiece)));
            if (piece_.empty() || archive_->read(next_, piece_)) {
                return {};
            }
            next_ += piece_.size();
            left_ -= piece_.size();
            return piece_;
        },
        entry_.size);
}
EntrySource::~EntrySource() = default;

EntrySource::State EntrySource::reach(std::uint64_t bytes) const {
    if (state_ != State::more) {
        return state_;
    }
    if (!inflater_->reach(std::min(bytes, entry_.size + 1))) {  // one more: then the end of the stream is seen, too
        OPENMOO2_LOG_DEBUG("formats", "entry '{}': {}", log::untrusted(entry_.name), inflater_->error());
        archive_.reset();
        return state_ = State::damaged;
    }
    const std::span<const std::uint8_t> out{inflater_->output()};
    sum_ = crc32_of(out.subspan(summed_), sum_);
    summed_ = out.size();
    if (inflater_->ended()) {
        state_ = out.size() == entry_.size && sum_ == entry_.crc32 ? State::whole : State::damaged;
        archive_.reset();  // the player may delete or replace the file now
    }
    return state_;
}

EntrySource::State EntrySource::unpack(std::uint64_t bytes) const {
    return reach(inflater_->output().size() + bytes);
}

DiscStatus EntrySource::read(std::uint64_t offset, std::span<std::uint8_t> out) const {
    if (offset > entry_.size || out.size() > entry_.size - offset) {
        return fail(DiscErrorCode::out_of_range, std::format("entry '{}': {} bytes at {} are outside of its {}",
                                                             entry_.name, out.size(), offset, entry_.size))
            .error;
    }
    while (reach(offset + out.size()) == State::more && inflater_->output().size() < offset + out.size()) {
    }
    if (state_ == State::damaged || inflater_->output().size() < offset + out.size()) {
        return fail(DiscErrorCode::bad_filesystem, std::format("entry '{}' is damaged", entry_.name)).error;
    }
    std::ranges::copy(std::span{inflater_->output()}.subspan(static_cast<std::size_t>(offset), out.size()),
                      out.begin());
    return std::nullopt;
}

DiscStatus ZipArchive::check_layout() const {
    const auto bad = [this](std::string_view what) {
        return DiscStatus{fail(DiscErrorCode::bad_filesystem, std::format("{}: {}", name(), what)).error};
    };
    if (end_ != source_->size()) {
        return bad(std::format("{} bytes stand behind the end of the archive", source_->size() - end_));
    }
    std::vector<const ZipEntry*> order;
    order.reserve(entries_.size());
    for (const ZipEntry& e : entries_) {
        order.push_back(&e);
    }
    std::ranges::sort(order, {}, &ZipEntry::header_offset);
    constexpr std::uint32_t kSizesFollow = 8;
    std::uint64_t free_from = 0;  // the end of the entry before
    for (const ZipEntry* e : order) {
        if (order.front() == e && e->header_offset != 0) {
            return bad(std::format("{} bytes stand before the first entry", e->header_offset));
        }
        if (e->header_offset < free_from) {
            return bad(std::format("entry '{}' shares its place with another one", e->name));
        }
        std::array<std::uint8_t, 30> head{};
        if (auto err = source_->read(e->header_offset, head)) {
            return err;
        }
        const std::size_t name_length = le16(head, 26);
        std::vector<std::uint8_t> own(name_length == e->name.size() ? name_length : 0);
        if (auto err = source_->read(e->header_offset + head.size(), own)) {
            return err;
        }
        const bool follow = (le16(head, 6) & kSizesFollow) != 0;
        const auto says = [&](std::size_t at, std::uint64_t value) {
            return le32(head, at) == value || (follow && le32(head, at) == 0);
        };
        const bool same_name = std::ranges::equal(own, e->name, [this](std::uint8_t a, char b) {
            return a == static_cast<std::uint8_t>(b) || (backslashes_are_slashes_ && a == '\\' && b == '/');
        });
        if (le32(head, 0) != 0x04034B50U || !same_name || le16(head, 6) != e->flags || le16(head, 8) != e->method ||
            !says(14, e->crc32) || !says(18, e->compressed_size) || !says(22, e->size)) {
            return bad(std::format("entry '{}' is described in two different ways", e->name));
        }
        free_from = e->header_offset + head.size() + name_length + le16(head, 28) + e->compressed_size;
    }
    if (free_from > directory_at_) {
        return bad("the last entry runs into the directory");
    }
    return std::nullopt;
}

std::vector<std::uint8_t> write_stored_zip(std::span<const ZipFile> files) {
    constexpr std::uint64_t kMostName = 0xFFFF, kMostBytes = 0x7FFFFFFF, kHeaders = 128;
    std::uint64_t size = 0;
    for (const ZipFile& f : files) {
        size += f.bytes.size() + (2 * f.name.size()) + kHeaders;
        if (f.name.empty() || f.name.size() > kMostName || size > kMostBytes) {
            return {};
        }
    }
    if (files.size() >= kMostName) {
        return {};
    }
    std::vector<std::uint8_t> out, directory;
    const auto put = [](std::vector<std::uint8_t>& to, std::uint64_t value, int bytes) {
        for (int k = 0; k < bytes; ++k) {
            to.push_back(static_cast<std::uint8_t>(value >> (8 * k)));
        }
    };
    // What both headers have: version, flags, method, date (the first day the format knows), sum, sizes, name.
    const auto common = [&put](std::vector<std::uint8_t>& to, const ZipFile& f, std::uint32_t crc) {
        constexpr std::uint32_t kVersion = 20, kFirstDay = 0x00210000;
        put(to, kVersion, 2);
        put(to, 0, 4);
        put(to, kFirstDay, 4);
        put(to, crc, 4);
        put(to, f.bytes.size(), 4);
        put(to, f.bytes.size(), 4);
        put(to, f.name.size(), 2);
        put(to, 0, 2);
    };
    for (const ZipFile& f : files) {
        const std::uint32_t crc = crc32_of(f.bytes);
        put(directory, 0x02014B50U, 4);
        put(directory, 20, 2);
        common(directory, f, crc);
        put(directory, 0, 8);  // comment, disk, attributes
        put(directory, 0, 2);
        put(directory, out.size(), 4);
        directory.insert(directory.end(), f.name.begin(), f.name.end());
        put(out, 0x04034B50U, 4);
        common(out, f, crc);
        out.insert(out.end(), f.name.begin(), f.name.end());
        out.insert(out.end(), f.bytes.begin(), f.bytes.end());
    }
    const std::uint64_t directory_at = out.size();
    out.insert(out.end(), directory.begin(), directory.end());
    put(out, 0x06054B50U, 4);
    put(out, 0, 4);
    put(out, files.size(), 2);
    put(out, files.size(), 2);
    put(out, directory.size(), 4);
    put(out, directory_at, 4);
    put(out, 0, 2);
    return out;
}

}  // namespace openmoo2::formats
