// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// ISO 9660 reader for the data track of a disc image: volume descriptor, directory tree and file ranges.
#include <algorithm>
#include <format>
#include <iterator>
#include <set>

#include "openmoo2/core/log.hpp"
#include "openmoo2/formats/disc.hpp"

namespace openmoo2::formats {
namespace {

constexpr std::uint32_t kPvdSector = 16;
constexpr std::uint32_t kMaxDirectoryBytes = 16U << 20;  // sanity limit against corrupt images
constexpr std::size_t kMaxDepth = 64;
constexpr std::size_t kMaxEntries = 100000;

// Every refusal of this file is made here.
Unexpected<DiscError> fail(DiscErrorCode code, std::string message) {
    OPENMOO2_LOG_DEBUG("formats", "ISO {}: {}", to_string(code), log::untrusted(message));
    return Unexpected<DiscError>{DiscError{code, std::move(message)}};
}

// Fixed-endian reads; callers check the size.
std::uint16_t le16(std::span<const std::uint8_t> d, std::size_t o) {
    return static_cast<std::uint16_t>(d[o] | (d[o + 1] << 8));
}
std::uint32_t le32(std::span<const std::uint8_t> d, std::size_t o) {
    return static_cast<std::uint32_t>(d[o]) | (static_cast<std::uint32_t>(d[o + 1]) << 8) |
           (static_cast<std::uint32_t>(d[o + 2]) << 16) | (static_cast<std::uint32_t>(d[o + 3]) << 24);
}
std::uint32_t be32(std::span<const std::uint8_t> d, std::size_t o) {
    return static_cast<std::uint32_t>(d[o + 3]) | (static_cast<std::uint32_t>(d[o + 2]) << 8) |
           (static_cast<std::uint32_t>(d[o + 1]) << 16) | (static_cast<std::uint32_t>(d[o]) << 24);
}

// One directory record.
struct Record {
    std::uint32_t lba = 0;
    std::uint32_t size = 0;
    bool directory = false;
    bool special = false;  // "." or ".."
    std::string name{};
};

// Both-endian 32-bit field: the two halves must agree.
DiscResult<std::uint32_t> both32(std::span<const std::uint8_t> d, std::size_t o, std::string_view where,
                                 std::string_view field) {
    const std::uint32_t l = le32(d, o);
    const std::uint32_t b = be32(d, o + 4);
    if (l != b) {
        return fail(DiscErrorCode::bad_filesystem,
                    std::format("{}: field {} at offset {:#x}: little-endian value {} differs from big-endian value {}",
                                where, field, o, l, b));
    }
    return l;
}

// `r` holds at least 34 bytes (checked by the caller).
DiscResult<Record> parse_record(std::span<const std::uint8_t> r, std::string_view where) {
    Record e;
    const std::size_t id_len = r[32];
    if (33 + id_len > r.size()) {
        return fail(DiscErrorCode::bad_filesystem,
                    std::format("{}: identifier length {} does not fit the record length {}", where, id_len, r.size()));
    }
    const auto lba = both32(r, 2, where, "extent location");
    if (!lba) {
        return Unexpected<DiscError>{lba.error()};
    }
    const auto size = both32(r, 10, where, "data length");
    if (!size) {
        return Unexpected<DiscError>{size.error()};
    }
    e.lba = *lba;
    e.size = *size;
    const unsigned flags = r[25];
    e.directory = (flags & 0x02U) != 0;
    if ((flags & 0x80U) != 0) {
        return fail(DiscErrorCode::bad_filesystem,
                    std::format("{}: multi-extent file (flags {:#04x}) is not supported", where, flags));
    }
    e.special = id_len == 1 && (r[33] == 0 || r[33] == 1);
    std::string name(reinterpret_cast<const char*>(r.data() + 33), id_len);
    if (!e.directory) {
        if (const auto semi = name.rfind(';'); semi != std::string::npos) {
            name.erase(semi);
        }
        if (!name.empty() && name.back() == '.') {
            name.pop_back();
        }
    }
    e.name = std::move(name);
    return e;
}

}  // namespace

DiscResult<Iso9660> Iso9660::open(DiscImage image) {
    const std::string where = std::format("{}: volume descriptor at sector {}", image.name(), kPvdSector);
    std::array<std::uint8_t, kUserSectorSize> pvd{};
    if (auto err = image.read_sector(kPvdSector, pvd)) {
        return Unexpected<DiscError>{*err};
    }
    if (pvd[0] != 1 || pvd[1] != 'C' || pvd[2] != 'D' || pvd[3] != '0' || pvd[4] != '0' || pvd[5] != '1' ||
        pvd[6] != 1) {
        return fail(DiscErrorCode::not_a_volume,
                    std::format("{}: not a primary volume descriptor (type {}, identifier bytes {:02x} {:02x} {:02x} "
                                "{:02x} {:02x}, version {}; expected 1, 'CD001', 1)",
                                where, pvd[0], pvd[1], pvd[2], pvd[3], pvd[4], pvd[5], pvd[6]));
    }
    Iso9660 fs(std::move(image));
    std::string id(reinterpret_cast<const char*>(pvd.data() + 40), 32);
    while (!id.empty() && (id.back() == ' ' || id.back() == '\0')) {
        id.pop_back();
    }
    fs.volume_id_ = std::move(id);
    const auto sectors = both32(pvd, 80, where, "volume space size");
    if (!sectors) {
        return Unexpected<DiscError>{sectors.error()};
    }
    fs.volume_sectors_ = *sectors;
    const std::uint32_t block = le16(pvd, 128);
    if (block != kUserSectorSize || le16(pvd, 130) != static_cast<std::uint16_t>((block >> 8) | (block << 8))) {
        return fail(DiscErrorCode::bad_filesystem,
                    std::format("{}: logical block size {} at offset 128 (only 2048 is supported)", where, block));
    }
    const std::span<const std::uint8_t> root(pvd.data() + 156, 34);
    if (root[0] != 34 || (root[25] & 0x02U) == 0) {
        return fail(DiscErrorCode::bad_filesystem,
                    std::format("{}: root directory record at offset 156 is invalid (length {}, flags {:#04x})", where,
                                root[0], root[25]));
    }
    const auto rec = parse_record(root, where + ", root record");
    if (!rec) {
        return Unexpected<DiscError>{rec.error()};
    }
    fs.root_ = {rec->lba, rec->size};
    OPENMOO2_LOG_DEBUG("formats", "ISO volume '{}': {} sectors", log::untrusted(fs.volume_id_), fs.volume_sectors_);
    return fs;
}

DiscResult<std::vector<std::uint8_t>> Iso9660::read_extent(Extent extent, std::string_view what) const {
    const std::uint64_t sectors = (static_cast<std::uint64_t>(extent.size) + kUserSectorSize - 1) / kUserSectorSize;
    if (static_cast<std::uint64_t>(extent.lba) + sectors > image_.track().sectors) {  // also bounds the allocation
        return fail(
            DiscErrorCode::out_of_range,
            std::format("{}: {} at sector {} with {} bytes ({} sectors) lies beyond the data track ({} sectors)",
                        image_.name(), what, extent.lba, extent.size, sectors, image_.track().sectors));
    }
    std::vector<std::uint8_t> out(extent.size);
    std::array<std::uint8_t, kUserSectorSize> sector{};
    for (std::size_t done = 0; done < out.size(); done += kUserSectorSize) {
        if (auto err = image_.read_sector(extent.lba + static_cast<std::uint32_t>(done / kUserSectorSize), sector)) {
            return Unexpected<DiscError>{*err};
        }
        std::copy_n(sector.begin(), std::min<std::size_t>(kUserSectorSize, out.size() - done),
                    out.begin() + static_cast<std::ptrdiff_t>(done));
    }
    return out;
}

DiscResult<std::vector<IsoFile>> Iso9660::list_files() const {
    struct Level {
        Extent extent;
        std::string prefix;
        std::size_t depth;
    };
    std::vector<IsoFile> files;
    std::set<std::uint32_t> visited;
    std::size_t entries = 0;
    std::vector<Level> stack{{root_, "", 0}};  // explicit stack: no deep recursion on hostile images
    while (!stack.empty()) {
        const Level level = stack.back();
        stack.pop_back();
        if (level.depth > kMaxDepth) {
            return fail(DiscErrorCode::bad_filesystem,
                        std::format("{}: directories nested deeper than {} levels at '{}'", image_.name(), kMaxDepth,
                                    level.prefix));
        }
        if (!visited.insert(level.extent.lba).second) {
            return fail(DiscErrorCode::bad_filesystem,
                        std::format("{}: directory '{}' at sector {} is reached twice (loop)", image_.name(),
                                    level.prefix, level.extent.lba));
        }
        if (level.extent.size > kMaxDirectoryBytes) {
            return fail(DiscErrorCode::bad_filesystem,
                        std::format("{}: directory '{}' at sector {} claims {} bytes (limit {})", image_.name(),
                                    level.prefix, level.extent.lba, level.extent.size, kMaxDirectoryBytes));
        }
        const auto data = read_extent(level.extent, "directory");
        if (!data) {
            return Unexpected<DiscError>{data.error()};
        }
        std::vector<IsoFile> here;
        std::vector<Level> subdirs;
        std::size_t pos = 0;
        while (pos < data->size()) {
            const std::size_t len = (*data)[pos];
            if (len == 0) {  // padding up to the next sector boundary
                pos = (pos / kUserSectorSize + 1) * kUserSectorSize;
                continue;
            }
            const std::string where = std::format("{}: directory '{}' at sector {}, record at offset {:#x}",
                                                  image_.name(), level.prefix, level.extent.lba, pos);
            if (len < 34 || pos + len > data->size() || (pos % kUserSectorSize) + len > kUserSectorSize) {
                return fail(DiscErrorCode::bad_filesystem,
                            std::format("{}: record length {} is invalid (minimum 34, must stay inside its sector)",
                                        where, len));
            }
            auto rec = parse_record(std::span<const std::uint8_t>(*data).subspan(pos, len), where);
            if (!rec) {
                return Unexpected<DiscError>{rec.error()};
            }
            pos += len;
            if (rec->special) {
                continue;
            }
            if (++entries > kMaxEntries) {
                return fail(DiscErrorCode::bad_filesystem,
                            std::format("{}: more than {} entries", image_.name(), kMaxEntries));
            }
            std::string path = level.prefix.empty() ? rec->name : level.prefix + "/" + rec->name;
            if (rec->directory) {
                subdirs.push_back({{rec->lba, rec->size}, std::move(path), level.depth + 1});
            } else {
                here.push_back({std::move(path), rec->lba, rec->size});
            }
        }
        files.insert(files.end(), std::make_move_iterator(here.begin()), std::make_move_iterator(here.end()));
        for (auto it = subdirs.rbegin(); it != subdirs.rend(); ++it) {
            stack.push_back(*it);  // reversed: the first sub directory is handled first
        }
    }
    OPENMOO2_LOG_DEBUG("formats", "ISO: {} files in {} directories, {} entries", files.size(), visited.size(), entries);
    return files;
}

DiscStatus Iso9660::read_file(const IsoFile& file, std::uint64_t offset, std::span<std::uint8_t> out) const {
    if (offset > file.size || out.size() > file.size - offset) {
        return DiscError{DiscErrorCode::out_of_range,
                         std::format("{}: range {}+{} lies outside file '{}' ({} bytes)", image_.name(), offset,
                                     out.size(), file.path, file.size)};
    }
    const std::uint64_t file_sectors = (std::uint64_t{file.size} + kUserSectorSize - 1) / kUserSectorSize;
    if (std::uint64_t{file.lba} + file_sectors > image_.track().sectors) {
        return DiscError{DiscErrorCode::out_of_range,
                         std::format("{}: file '{}' at sector {} ({} sectors) lies beyond the data track ({} sectors)",
                                     image_.name(), file.path, file.lba, file_sectors, image_.track().sectors)};
    }
    std::array<std::uint8_t, kUserSectorSize> sector{};
    std::size_t done = 0;
    while (done < out.size()) {
        const std::uint64_t pos = offset + done;
        const auto sec = static_cast<std::uint32_t>(file.lba + pos / kUserSectorSize);
        const auto in_sector = static_cast<std::size_t>(pos % kUserSectorSize);
        const std::size_t take = std::min<std::size_t>(kUserSectorSize - in_sector, out.size() - done);
        if (auto err = image_.read_sector(sec, sector)) {
            return err;
        }
        std::copy_n(sector.begin() + static_cast<std::ptrdiff_t>(in_sector), take,
                    out.begin() + static_cast<std::ptrdiff_t>(done));
        done += take;
    }
    return std::nullopt;
}

}  // namespace openmoo2::formats
