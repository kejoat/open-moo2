// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Zip archives (stored and deflate) as far as the official patch archives need them, with our own inflate.
#include "openmoo2/formats/zip.hpp"

#include <algorithm>
#include <array>
#include <format>

#include "openmoo2/core/log.hpp"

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

// ---- inflate (canonical Huffman decoding after the well-known "puff" scheme) ---------------------------------------

constexpr int kMaxBits = 15;
constexpr int kMaxLitCodes = 286;
constexpr int kMaxDistCodes = 30;

struct Huffman {
    std::array<std::uint16_t, kMaxBits + 1> count{};  // codes of each length
    std::array<std::uint16_t, 288> symbol{};          // symbols ordered by code
};

// Inflates one deflate stream up to the declared size.
class Inflater {
public:
    Inflater(std::span<const std::uint8_t> in, std::uint64_t limit) : in_(in), limit_(limit) {}

    // Empty string on success, else the reason (with the input offset).
    std::string run() {
        for (;;) {
            const unsigned last = bits(1);
            const unsigned type = bits(2);
            if (!err_.empty()) {
                return err_;
            }
            if (type == 0) {
                stored();
            } else if (type == 1) {
                fixed();
            } else if (type == 2) {
                dynamic();
            } else {
                fail_at("block type 3 is reserved");
            }
            if (!err_.empty()) {
                return err_;
            }
            if (last != 0) {
                return {};
            }
        }
    }
    std::vector<std::uint8_t>& output() noexcept { return out_; }

private:
    void fail_at(std::string what) {
        if (err_.empty()) {
            err_ = std::format("{} (input byte {}, {} bytes written)", what, pos_, out_.size());
        }
    }

    unsigned bits(unsigned need) {
        std::uint32_t v = bitbuf_;
        while (bitcnt_ < need) {
            if (pos_ >= in_.size()) {
                fail_at("the compressed data ends too early");
                return 0;
            }
            v |= static_cast<std::uint32_t>(in_[pos_++]) << bitcnt_;
            bitcnt_ += 8;
        }
        bitbuf_ = v >> need;
        bitcnt_ -= need;
        return v & ((1U << need) - 1U);
    }

    void put(std::uint8_t b) {
        if (out_.size() >= limit_) {
            fail_at(std::format("the data is longer than the declared {} bytes", limit_));
            return;
        }
        out_.push_back(b);
    }

    // The three block kinds: stored, fixed codes, codes of their own.
    void stored() {
        bitbuf_ = 0;
        bitcnt_ = 0;
        if (in_.size() - std::min(pos_, in_.size()) < 4) {
            fail_at("stored block header is cut off");
            return;
        }
        const std::uint32_t len = le16(in_, pos_);
        const std::uint32_t nlen = le16(in_, pos_ + 2);
        pos_ += 4;
        if (len != (~nlen & 0xFFFFU)) {
            fail_at(std::format("stored block length {} does not match its complement", len));
            return;
        }
        if (in_.size() - pos_ < len) {
            fail_at(std::format("stored block of {} bytes is cut off", len));
            return;
        }
        if (out_.size() + len > limit_) {
            fail_at(std::format("the data is longer than the declared {} bytes", limit_));
            return;
        }
        out_.insert(out_.end(), in_.begin() + static_cast<std::ptrdiff_t>(pos_),
                    in_.begin() + static_cast<std::ptrdiff_t>(pos_ + len));
        pos_ += len;
    }

    // Returns 0 when complete, positive when incomplete (unused codes), negative when over-subscribed.
    static int build(Huffman& h, std::span<const std::uint16_t> lengths) {
        h.count.fill(0);
        for (const std::uint16_t l : lengths) {
            ++h.count[l];
        }
        if (h.count[0] == lengths.size()) {
            return 0;
        }
        int left = 1;
        for (int len = 1; len <= kMaxBits; ++len) {
            left <<= 1;
            left -= h.count[static_cast<std::size_t>(len)];
            if (left < 0) {
                return left;
            }
        }
        std::array<std::uint16_t, kMaxBits + 2> offs{};
        for (int len = 1; len < kMaxBits; ++len) {
            offs[static_cast<std::size_t>(len) + 1] = static_cast<std::uint16_t>(
                offs[static_cast<std::size_t>(len)] + h.count[static_cast<std::size_t>(len)]);
        }
        for (std::size_t s = 0; s < lengths.size(); ++s) {
            if (lengths[s] != 0) {
                h.symbol[offs[lengths[s]]++] = static_cast<std::uint16_t>(s);
            }
        }
        return left;
    }

    int decode(const Huffman& h) {
        int code = 0;
        int first = 0;
        int index = 0;
        for (int len = 1; len <= kMaxBits; ++len) {
            code |= static_cast<int>(bits(1));
            if (!err_.empty()) {
                return -1;
            }
            const int count = h.count[static_cast<std::size_t>(len)];
            if (code - count < first) {
                return h.symbol[static_cast<std::size_t>(index + (code - first))];
            }
            index += count;
            first += count;
            first <<= 1;
            code <<= 1;
        }
        fail_at("invalid Huffman code");
        return -1;
    }

    void codes(const Huffman& lit, const Huffman& dist) {
        static constexpr std::array<std::uint16_t, 29> kLenBase{3,  4,  5,  6,   7,   8,   9,   10,  11, 13,
                                                                15, 17, 19, 23,  27,  31,  35,  43,  51, 59,
                                                                67, 83, 99, 115, 131, 163, 195, 227, 258};
        static constexpr std::array<std::uint16_t, 29> kLenExtra{0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2,
                                                                 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
        static constexpr std::array<std::uint16_t, 30> kDistBase{
            1,   2,   3,   4,   5,   7,    9,    13,   17,   25,   33,   49,   65,    97,    129,
            193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
        static constexpr std::array<std::uint16_t, 30> kDistExtra{0, 0, 0, 0, 1, 1, 2, 2,  3,  3,  4,  4,  5,  5,  6,
                                                                  6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
        for (;;) {
            int sym = decode(lit);
            if (!err_.empty()) {
                return;
            }
            if (sym < 256) {
                put(static_cast<std::uint8_t>(sym));
                if (!err_.empty()) {
                    return;
                }
            } else if (sym == 256) {
                return;
            } else {
                sym -= 257;
                if (sym >= 29) {
                    fail_at("invalid length symbol");
                    return;
                }
                const auto s = static_cast<std::size_t>(sym);
                const unsigned len = kLenBase[s] + bits(kLenExtra[s]);
                const int ds = decode(dist);
                if (!err_.empty()) {
                    return;
                }
                if (ds >= kMaxDistCodes) {
                    fail_at("invalid distance symbol");
                    return;
                }
                const auto d = static_cast<std::size_t>(ds);
                const std::size_t distance = kDistBase[d] + bits(kDistExtra[d]);
                if (!err_.empty()) {
                    return;
                }
                if (distance > out_.size()) {
                    fail_at(std::format("a back reference reaches {} bytes back but only {} were written", distance,
                                        out_.size()));
                    return;
                }
                for (unsigned i = 0; i < len; ++i) {
                    put(out_[out_.size() - distance]);
                    if (!err_.empty()) {
                        return;
                    }
                }
            }
        }
    }

    void fixed() {
        std::array<std::uint16_t, 288> l{};
        for (std::size_t i = 0; i < 288; ++i) {
            l[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
        }
        Huffman lit;
        Huffman dist;
        build(lit, l);
        std::array<std::uint16_t, kMaxDistCodes> dl{};
        dl.fill(5);
        build(dist, dl);
        codes(lit, dist);
    }

    void dynamic() {
        static constexpr std::array<std::uint8_t, 19> kOrder{16, 17, 18, 0, 8,  7, 9,  6, 10, 5,
                                                             11, 4,  12, 3, 13, 2, 14, 1, 15};
        const unsigned nlen = bits(5) + 257;
        const unsigned ndist = bits(5) + 1;
        const unsigned ncode = bits(4) + 4;
        if (!err_.empty()) {
            return;
        }
        if (nlen > kMaxLitCodes || ndist > kMaxDistCodes) {
            fail_at(std::format("too many codes ({} literal/length, {} distance)", nlen, ndist));
            return;
        }
        std::array<std::uint16_t, 320> lengths{};
        for (unsigned i = 0; i < ncode; ++i) {
            lengths[kOrder[i]] = static_cast<std::uint16_t>(bits(3));
        }
        if (!err_.empty()) {
            return;
        }
        Huffman lencode;
        if (build(lencode, std::span<const std::uint16_t>(lengths.data(), 19)) != 0) {
            fail_at("the code length code is incomplete or over-subscribed");
            return;
        }
        lengths.fill(0);
        unsigned index = 0;
        while (index < nlen + ndist) {
            const int sym = decode(lencode);
            if (!err_.empty()) {
                return;
            }
            if (sym < 16) {
                lengths[index++] = static_cast<std::uint16_t>(sym);
                continue;
            }
            std::uint16_t value = 0;
            unsigned repeat = 0;
            if (sym == 16) {
                if (index == 0) {
                    fail_at("a repeat of the previous length comes first");
                    return;
                }
                value = lengths[index - 1];
                repeat = 3 + bits(2);
            } else if (sym == 17) {
                repeat = 3 + bits(3);
            } else {
                repeat = 11 + bits(7);
            }
            if (!err_.empty()) {
                return;
            }
            if (index + repeat > nlen + ndist) {
                fail_at("the code lengths overrun the table");
                return;
            }
            while (repeat-- != 0) {
                lengths[index++] = value;
            }
        }
        if (lengths[256] == 0) {
            fail_at("the block has no end-of-block code");
            return;
        }
        Huffman lit;
        Huffman dist;
        const int lerr = build(lit, std::span<const std::uint16_t>(lengths.data(), nlen));
        if (lerr < 0 || (lerr > 0 && nlen - lit.count[0] != 1)) {
            fail_at("the literal/length code is over-subscribed or incomplete");
            return;
        }
        const int derr = build(dist, std::span<const std::uint16_t>(lengths.data() + nlen, ndist));
        if (derr < 0 || (derr > 0 && ndist - dist.count[0] != 1)) {
            fail_at("the distance code is over-subscribed or incomplete");
            return;
        }
        codes(lit, dist);
    }

    std::span<const std::uint8_t> in_;
    std::uint64_t limit_;
    std::size_t pos_ = 0;
    std::uint32_t bitbuf_ = 0;
    unsigned bitcnt_ = 0;
    std::vector<std::uint8_t> out_{};
    std::string err_{};
};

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
    Inflater inf(input, expected);
    if (const std::string err = inf.run(); !err.empty()) {
        return fail(DiscErrorCode::bad_filesystem, std::format("{}: invalid deflate data: {}", where, err));
    }
    if (inf.output().size() != expected) {
        return fail(DiscErrorCode::bad_filesystem,
                    std::format("{}: the deflate data holds {} bytes, the archive declares {}", where,
                                inf.output().size(), expected));
    }
    return std::move(inf.output());
}

DiscResult<ZipArchive> ZipArchive::open(std::shared_ptr<const ByteSource> source) {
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
    if (total > kMaxZipEntries || cd_size > (16U << 20) || cd_offset + cd_size > source->size()) {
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
    std::size_t p = 0;
    for (std::uint32_t i = 0; i < total; ++i) {
        if (cd.size() - p < 46 || le32(cd, p) != 0x02014B50U) {
            return fail(DiscErrorCode::bad_filesystem,
                        std::format("{}: central directory entry {} at offset {} is damaged", name, i, cd_offset + p));
        }
        ZipEntry e;
        const std::uint32_t flags = le16(cd, p + 8);
        e.method = static_cast<std::uint16_t>(le16(cd, p + 10));
        e.crc32 = le32(cd, p + 16);
        e.compressed_size = le32(cd, p + 20);
        e.size = le32(cd, p + 24);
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
        if ((flags & 1U) != 0) {
            return fail(DiscErrorCode::unsupported_format, std::format("{}: entry '{}' is encrypted", name, e.name));
        }
        zip.entries_.push_back(std::move(e));
        p += 46 + nlen + xlen + clen;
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
    std::vector<std::uint8_t> raw(static_cast<std::size_t>(entry.compressed_size));
    if (auto err = source_->read(data_at, raw)) {
        return Unexpected<DiscError>{*err};
    }
    std::vector<std::uint8_t> out;
    if (entry.method == 0) {
        if (raw.size() != entry.size) {
            return fail(DiscErrorCode::bad_filesystem,
                        std::format("{}: stored size {} differs from the size {}", where, raw.size(), entry.size));
        }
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

}  // namespace openmoo2::formats
