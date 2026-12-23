// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Builders of synthetic disc images for the tests (no game data): an ISO 9660 volume with a few files and
// directories, and the raw MODE1/2352 and MODE2/2352 wrappers around its sectors.
#pragma once

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>

namespace openmoo2::test {

// One file of the made-up volume.
struct DiscFile {
    std::string path;  // "NAME.EXT" or "DIR/NAME.EXT" (upper case, 8.3 style)
    std::vector<std::uint8_t> data;
};

namespace disc_detail {

// A number in both byte orders, as ISO 9660 stores it.
inline void put_both32(std::vector<std::uint8_t>& v, std::size_t at, std::uint32_t x) {
    for (std::size_t i = 0; i < 4; ++i) {
        v[at + i] = static_cast<std::uint8_t>(x >> (8 * i));
        v[at + 4 + i] = static_cast<std::uint8_t>(x >> (8 * (3 - i)));
    }
}

// One ISO 9660 directory record.
inline std::vector<std::uint8_t> record(const std::string& id, std::uint32_t lba, std::uint32_t size, bool dir) {
    std::size_t len = 33 + id.size();
    len += len % 2;
    std::vector<std::uint8_t> r(len, 0);
    r[0] = static_cast<std::uint8_t>(len);
    put_both32(r, 2, lba);
    put_both32(r, 10, size);
    r[18] = 96;  // 1996
    r[19] = 12;
    r[20] = 13;
    r[25] = dir ? 2 : 0;
    r[28] = 1;  // volume sequence number, both-endian
    r[31] = 1;
    r[32] = static_cast<std::uint8_t>(id.size());
    std::copy(id.begin(), id.end(), r.begin() + 33);
    return r;
}

}  // namespace disc_detail

// A plain ISO image (2048-byte sectors). Directories hold at most one sector of records (enough for the tests).
inline std::vector<std::uint8_t> build_iso(const std::vector<DiscFile>& files,
                                           const std::string& volume_id = "MOO2TEST") {
    using namespace disc_detail;
    // Directories in creation order; index 0 is the root.
    std::vector<std::string> dirs{""};
    for (const DiscFile& f : files) {
        for (std::size_t slash = f.path.find('/'); slash != std::string::npos; slash = f.path.find('/', slash + 1)) {
            const std::string d = f.path.substr(0, slash);  // every ancestor directory
            if (std::find(dirs.begin(), dirs.end(), d) == dirs.end()) {
                dirs.push_back(d);
            }
        }
    }
    const std::uint32_t first_dir_sector = 18;
    const auto dir_sector = [&](const std::string& d) {
        return first_dir_sector + static_cast<std::uint32_t>(std::find(dirs.begin(), dirs.end(), d) - dirs.begin());
    };
    std::uint32_t next = first_dir_sector + static_cast<std::uint32_t>(dirs.size());
    std::map<std::string, std::uint32_t> file_sector;
    for (const DiscFile& f : files) {
        file_sector[f.path] = next;
        next += static_cast<std::uint32_t>((f.data.size() + 2047) / 2048);
    }
    std::vector<std::uint8_t> iso(static_cast<std::size_t>(next) * 2048, 0);

    // Primary volume descriptor.
    std::uint8_t* pvd = iso.data() + 16 * 2048;
    pvd[0] = 1;
    std::copy_n("CD001", 5, pvd + 1);
    pvd[6] = 1;
    std::fill_n(pvd + 40, 32, static_cast<std::uint8_t>(' '));
    std::copy(volume_id.begin(), volume_id.end(), pvd + 40);
    std::vector<std::uint8_t> tmp(8);
    put_both32(tmp, 0, next);
    std::copy(tmp.begin(), tmp.end(), pvd + 80);
    pvd[128] = 0x00;  // block size 2048, both-endian 16 bit
    pvd[129] = 0x08;
    pvd[130] = 0x08;
    pvd[131] = 0x00;
    const auto root_rec = record(std::string(1, '\0'), dir_sector(""), 2048, true);
    std::copy(root_rec.begin(), root_rec.end(), pvd + 156);
    iso[17 * 2048] = 255;  // terminator
    std::copy_n("CD001", 5, iso.begin() + 17 * 2048 + 1);
    iso[17 * 2048 + 6] = 1;

    for (const std::string& d : dirs) {
        std::vector<std::uint8_t> sector;
        const auto add = [&](const std::vector<std::uint8_t>& r) { sector.insert(sector.end(), r.begin(), r.end()); };
        add(record(std::string(1, '\0'), dir_sector(d), 2048, true));
        add(record(std::string(1, '\x01'), dir_sector(d), 2048, true));
        for (const std::string& sub : dirs) {
            const std::size_t slash = sub.rfind('/');
            const std::string parent = sub.empty() ? "?" : (slash == std::string::npos ? "" : sub.substr(0, slash));
            if (!sub.empty() && parent == d) {
                add(record(slash == std::string::npos ? sub : sub.substr(slash + 1), dir_sector(sub), 2048, true));
            }
        }
        for (const DiscFile& f : files) {
            const std::size_t slash = f.path.rfind('/');
            const std::string parent = slash == std::string::npos ? "" : f.path.substr(0, slash);
            if (parent == d) {
                add(record((slash == std::string::npos ? f.path : f.path.substr(slash + 1)) + ";1", file_sector[f.path],
                           static_cast<std::uint32_t>(f.data.size()), false));
            }
        }
        std::copy(sector.begin(), sector.end(), iso.begin() + static_cast<std::ptrdiff_t>(dir_sector(d)) * 2048);
    }
    for (const DiscFile& f : files) {
        std::copy(f.data.begin(), f.data.end(), iso.begin() + static_cast<std::ptrdiff_t>(file_sector[f.path]) * 2048);
    }
    return iso;
}

// Wraps 2048-byte sectors into raw frames: MODE1/2352 (mode 1) or MODE2/2352 form 1 (mode 2). `pregap` empty frames
// (sync, header, zero data) are put in front, as an image that stores the 2 second pregap.
inline std::vector<std::uint8_t> to_raw(const std::vector<std::uint8_t>& iso, int mode, std::size_t pregap = 0,
                                        std::size_t sector_size = 2352) {
    const std::size_t sectors = iso.size() / 2048;
    std::vector<std::uint8_t> out;
    for (std::size_t n = 0; n < sectors + pregap; ++n) {
        std::vector<std::uint8_t> frame(sector_size, 0);
        std::fill(frame.begin() + 1, frame.begin() + 11, static_cast<std::uint8_t>(0xFF));
        frame[15] = static_cast<std::uint8_t>(mode);
        std::size_t data_at = 16;
        if (mode == 2) {
            frame[18] = 0x08;  // submode: data, form 1
            frame[22] = 0x08;
            data_at = 24;
        }
        if (n >= pregap) {
            std::copy_n(iso.begin() + static_cast<std::ptrdiff_t>((n - pregap) * 2048), 2048,
                        frame.begin() + static_cast<std::ptrdiff_t>(data_at));
        }
        out.insert(out.end(), frame.begin(), frame.end());
    }
    return out;
}

// One track block of a synthetic MDS descriptor.
struct MdsBlock {
    std::uint8_t mode;  // 0xA9 audio, 0xAA mode 1, 0xAB mode 2
    std::uint8_t point;
    std::uint16_t sector_size;
    std::uint64_t start_offset;
    std::uint32_t length;
};

// An Alcohol 120% descriptor (version 1.x, one session) with the given track blocks: header 0x58, session block at
// 0x58, track blocks of 80 bytes, then the extra blocks (pregap, length).
inline std::vector<std::uint8_t> build_mds(const std::vector<MdsBlock>& blocks) {
    const std::size_t tracks_at = 0x58 + 24;
    const std::size_t extra_at = tracks_at + blocks.size() * 80;
    std::vector<std::uint8_t> d(extra_at + blocks.size() * 8, 0);
    const std::string sig = "MEDIA DESCRIPTOR";
    std::copy(sig.begin(), sig.end(), d.begin());
    d[0x10] = 1;
    d[0x11] = 3;
    d[0x14] = 1;
    const auto put = [&](std::size_t at, std::uint64_t v, int n) {
        for (int i = 0; i < n; ++i) {
            d[at + static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(v >> (8 * i));
        }
    };
    put(0x50, 0x58, 4);
    d[0x58 + 10] = static_cast<std::uint8_t>(blocks.size());
    put(0x58 + 20, tracks_at, 4);
    for (std::size_t i = 0; i < blocks.size(); ++i) {
        const std::size_t o = tracks_at + i * 80;
        d[o] = blocks[i].mode;
        d[o + 4] = blocks[i].point;
        put(o + 12, extra_at + i * 8, 4);
        put(o + 16, blocks[i].sector_size, 2);
        put(o + 40, blocks[i].start_offset, 8);
        put(extra_at + i * 8 + 4, blocks[i].length, 4);
    }
    return d;
}

// Write a binary or text file, creating its folder; bytes of a string.
inline void write_bytes(const std::filesystem::path& p, const std::vector<std::uint8_t>& data) {
    std::filesystem::create_directories(p.parent_path());
    std::ofstream out(p, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
}

inline void write_text(const std::filesystem::path& p, const std::string& text) {
    std::filesystem::create_directories(p.parent_path());
    std::ofstream out(p, std::ios::binary | std::ios::trunc);
    out << text;
}

inline std::vector<std::uint8_t> bytes_of(const std::string& s) {
    return {s.begin(), s.end()};
}

}  // namespace openmoo2::test
