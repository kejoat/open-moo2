// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Our own PNG reader (8-bit, not interlaced) and writer (stored blocks), with the inflate they need.
#include "openmoo2/formats/png.hpp"

#include <algorithm>
#include <array>
#include <format>

#include "openmoo2/core/log.hpp"

namespace openmoo2::formats {
namespace {

using Bytes = std::vector<std::uint8_t>;

// ---- inflate (after the structure of zlib's puff.c: canonical Huffman decoding bit by bit) -------------------------

// Bits from the least significant end; `overrun` is set past the end.
struct BitReader {
    std::span<const std::uint8_t> data;
    std::size_t pos = 0;
    std::uint32_t bits = 0;
    int count = 0;
    bool overrun = false;

    std::uint32_t get(int n) {
        std::uint32_t value = bits;
        while (count < n) {
            if (pos >= data.size()) {
                overrun = true;
                return 0;
            }
            value |= static_cast<std::uint32_t>(data[pos++]) << count;
            count += 8;
        }
        bits = value >> n;
        count -= n;
        return value & ((1U << n) - 1U);
    }
};

// A canonical Huffman code: codes per length and the symbols in code order.
struct Huffman {
    std::array<std::uint16_t, 16> count{};
    std::array<std::uint16_t, 288> symbol{};
};

// False for an over-subscribed code; incomplete codes are allowed only for the single-code distance case (puff).
bool build(Huffman& h, std::span<const std::uint8_t> lengths) {
    h.count.fill(0);
    for (const std::uint8_t len : lengths) {
        ++h.count[len];
    }
    if (h.count[0] == lengths.size()) {
        return true;
    }
    int left = 1;
    for (std::size_t len = 1; len <= 15; ++len) {
        left <<= 1;
        left -= h.count[len];
        if (left < 0) {
            return false;
        }
    }
    std::array<std::uint16_t, 16> offs{};
    for (std::size_t len = 1; len < 15; ++len) {
        offs[len + 1] = static_cast<std::uint16_t>(offs[len] + h.count[len]);
    }
    for (std::size_t sym = 0; sym < lengths.size(); ++sym) {
        if (lengths[sym] != 0) {
            h.symbol[offs[lengths[sym]]++] = static_cast<std::uint16_t>(sym);
        }
    }
    return true;
}

// The next symbol, -1 on bad input.
int decode_symbol(BitReader& in, const Huffman& h) {
    int code = 0;
    int first = 0;
    int index = 0;
    for (std::size_t len = 1; len <= 15; ++len) {
        code |= static_cast<int>(in.get(1));
        if (in.overrun) {
            return -1;
        }
        const int count = h.count[len];
        if (code - count < first) {
            return h.symbol[static_cast<std::size_t>(index + (code - first))];
        }
        index += count;
        first += count;
        first <<= 1;
        code <<= 1;
    }
    return -1;
}

// Lengths and distances of the back references (the deflate tables).
constexpr std::array<std::uint16_t, 29> kLenBase = {3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
                                                    31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
constexpr std::array<std::uint8_t, 29> kLenExtra = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2,
                                                    2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
constexpr std::array<std::uint16_t, 30> kDistBase = {1,    2,    3,    4,    5,    7,    9,    13,    17,    25,
                                                     33,   49,   65,   97,   129,  193,  257,  385,   513,   769,
                                                     1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
constexpr std::array<std::uint8_t, 30> kDistExtra = {0, 0, 0, 0, 1, 1, 2, 2,  3,  3,  4,  4,  5,  5,  6,
                                                     6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

// One compressed block, then the whole stream; an empty text means success, `max_size` bounds the output.
std::string codes(BitReader& in, Bytes& out, std::size_t max_size, const Huffman& lit, const Huffman& dist) {
    for (;;) {
        const int sym = decode_symbol(in, lit);
        if (sym < 0) {
            return "invalid literal/length code";
        }
        if (sym < 256) {
            if (out.size() >= max_size) {
                return "output larger than allowed";
            }
            out.push_back(static_cast<std::uint8_t>(sym));
        } else if (sym == 256) {
            return {};
        } else {
            const std::size_t li = static_cast<std::size_t>(sym - 257);
            if (li >= kLenBase.size()) {
                return "invalid length symbol";
            }
            const std::size_t len = kLenBase[li] + in.get(kLenExtra[li]);
            const int ds = decode_symbol(in, dist);
            if (ds < 0 || static_cast<std::size_t>(ds) >= kDistBase.size()) {
                return "invalid distance code";
            }
            const std::size_t d =
                kDistBase[static_cast<std::size_t>(ds)] + in.get(kDistExtra[static_cast<std::size_t>(ds)]);
            if (in.overrun) {
                return "data ends inside a block";
            }
            if (d > out.size()) {
                return std::format("distance {} is beyond the {} bytes written", d, out.size());
            }
            if (out.size() + len > max_size) {
                return "output larger than allowed";
            }
            for (std::size_t i = 0; i < len; ++i) {
                out.push_back(out[out.size() - d]);
            }
        }
    }
}

// The two codes of a block.
struct BlockCodes {
    Huffman lit;
    Huffman dist;
};
// The fixed ones, always the same, so they are built once.
const BlockCodes& fixed_codes() {
    static const BlockCodes fixed = [] {
        BlockCodes c;
        std::array<std::uint8_t, 288> l{};
        std::fill(l.begin(), l.begin() + 144, std::uint8_t{8});
        std::fill(l.begin() + 144, l.begin() + 256, std::uint8_t{9});
        std::fill(l.begin() + 256, l.begin() + 280, std::uint8_t{7});
        std::fill(l.begin() + 280, l.end(), std::uint8_t{8});
        build(c.lit, l);
        std::array<std::uint8_t, 30> d{};
        d.fill(5);
        build(c.dist, d);
        return c;
    }();
    return fixed;
}

// Every block costs time, also one that holds nothing. No encoder makes blocks of less than about 127 bytes on average,
// but some end a row with an empty one: so many blocks are free, then each needs so many bytes of output.
constexpr std::size_t kFreeBlocks = 1024;
constexpr std::size_t kLeastBlockBytes = 100;

std::string inflate_raw(BitReader& in, Bytes& out, std::size_t max_size) {
    bool last = false;
    for (std::size_t blocks = 0; !last; ++blocks) {
        if (blocks > kFreeBlocks + (out.size() / kLeastBlockBytes)) {
            return std::format("{} blocks for {} bytes, no encoder writes that", blocks, out.size());
        }
        last = in.get(1) != 0;
        const std::uint32_t type = in.get(2);
        if (in.overrun) {
            return "data ends before the end of the stream";
        }
        if (type == 0) {
            in.bits = 0;
            in.count = 0;
            if (in.pos + 4 > in.data.size()) {
                return "truncated stored block header";
            }
            const std::size_t len = in.data[in.pos] | (static_cast<std::size_t>(in.data[in.pos + 1]) << 8);
            const std::size_t nlen = in.data[in.pos + 2] | (static_cast<std::size_t>(in.data[in.pos + 3]) << 8);
            in.pos += 4;
            if ((len ^ 0xFFFFU) != nlen) {
                return "stored block length check failed";
            }
            if (in.pos + len > in.data.size()) {
                return "truncated stored block";
            }
            if (out.size() + len > max_size) {
                return "output larger than allowed";
            }
            out.insert(out.end(), in.data.begin() + static_cast<std::ptrdiff_t>(in.pos),
                       in.data.begin() + static_cast<std::ptrdiff_t>(in.pos + len));
            in.pos += len;
        } else if (type == 1 || type == 2) {
            BlockCodes own;
            if (type == 2) {
                Huffman& lit = own.lit;
                Huffman& dist = own.dist;
                const std::size_t nlen = in.get(5) + 257;
                const std::size_t ndist = in.get(5) + 1;
                const std::size_t ncode = in.get(4) + 4;
                if (nlen > 286 || ndist > 30) {
                    return "too many length or distance codes";
                }
                static constexpr std::array<std::uint8_t, 19> order = {16, 17, 18, 0, 8,  7, 9,  6, 10, 5,
                                                                       11, 4,  12, 3, 13, 2, 14, 1, 15};
                std::array<std::uint8_t, 19> cl{};
                for (std::size_t i = 0; i < ncode; ++i) {
                    cl[order[i]] = static_cast<std::uint8_t>(in.get(3));
                }
                Huffman lencode;
                if (!build(lencode, cl)) {
                    return "over-subscribed code length code";
                }
                std::array<std::uint8_t, 316> lengths{};
                std::size_t idx = 0;
                while (idx < nlen + ndist) {
                    const int sym = decode_symbol(in, lencode);
                    if (sym < 0) {
                        return "invalid code length symbol";
                    }
                    if (sym < 16) {
                        lengths[idx++] = static_cast<std::uint8_t>(sym);
                        continue;
                    }
                    std::uint8_t prev = 0;
                    std::size_t rep = 0;
                    if (sym == 16) {
                        if (idx == 0) {
                            return "repeat without a previous length";
                        }
                        prev = lengths[idx - 1];
                        rep = 3 + in.get(2);
                    } else if (sym == 17) {
                        rep = 3 + in.get(3);
                    } else {
                        rep = 11 + in.get(7);
                    }
                    if (idx + rep > nlen + ndist) {
                        return "code length repeat past the table";
                    }
                    while (rep-- > 0) {
                        lengths[idx++] = prev;
                    }
                }
                if (in.overrun) {
                    return "data ends inside the code tables";
                }
                if (!build(lit, std::span<const std::uint8_t>(lengths.data(), nlen)) ||
                    !build(dist, std::span<const std::uint8_t>(lengths.data() + nlen, ndist))) {
                    return "over-subscribed literal or distance code";
                }
            }
            const BlockCodes& used = type == 1 ? fixed_codes() : own;
            if (const std::string e = codes(in, out, max_size, used.lit, used.dist); !e.empty()) {
                return e;
            }
        } else {
            return "invalid block type 3";
        }
    }
    return {};
}

// ---- PNG ----------------------------------------------------------------------------------------------------------

// Big-endian values, the CRC of a chunk and the Paeth predictor.
std::uint32_t be32(const std::uint8_t* p) {
    return (static_cast<std::uint32_t>(p[0]) << 24) | (static_cast<std::uint32_t>(p[1]) << 16) |
           (static_cast<std::uint32_t>(p[2]) << 8) | p[3];
}

std::uint32_t crc32_of(std::span<const std::uint8_t> data) {
    static const std::array<std::uint32_t, 256> table = [] {
        std::array<std::uint32_t, 256> t{};
        for (std::uint32_t n = 0; n < 256; ++n) {
            std::uint32_t c = n;
            for (int k = 0; k < 8; ++k) {
                c = (c & 1U) != 0 ? 0xEDB88320U ^ (c >> 1) : c >> 1;
            }
            t[n] = c;
        }
        return t;
    }();
    std::uint32_t c = 0xFFFFFFFFU;
    for (const std::uint8_t b : data) {
        c = table[(c ^ b) & 0xFFU] ^ (c >> 8);
    }
    return c ^ 0xFFFFFFFFU;
}

void put_be32(Bytes& out, std::uint32_t v) {
    for (int shift = 24; shift >= 0; shift -= 8) {
        out.push_back(static_cast<std::uint8_t>((v >> shift) & 0xFFU));
    }
}

void add_chunk(Bytes& png, const char (&tag)[5], const Bytes& data) {
    put_be32(png, static_cast<std::uint32_t>(data.size()));
    Bytes body(tag, tag + 4);
    body.insert(body.end(), data.begin(), data.end());
    png.insert(png.end(), body.begin(), body.end());
    put_be32(png, crc32_of(body));
}

bool has_signature(std::span<const std::uint8_t> data) {
    static constexpr std::array<std::uint8_t, 8> sig = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    return data.size() >= 8 && std::equal(sig.begin(), sig.end(), data.begin());
}

int paeth(int a, int b, int c) {
    const int p = a + b - c;
    const int pa = std::abs(p - a);
    const int pb = std::abs(p - b);
    const int pc = std::abs(p - c);
    return pa <= pb && pa <= pc ? a : (pb <= pc ? b : c);
}

}  // namespace

Expected<Bytes, std::string> inflate_zlib(std::span<const std::uint8_t> data, std::size_t max_size) {
    if (data.size() < 2 || (data[0] & 0x0FU) != 8 || ((static_cast<unsigned>(data[0]) << 8) | data[1]) % 31 != 0 ||
        (data[1] & 0x20U) != 0) {
        return Unexpected<std::string>{"not a zlib stream (bad header)"};
    }
    BitReader in{data.subspan(2)};
    Bytes out;
    if (const std::string e = inflate_raw(in, out, max_size); !e.empty()) {
        return Unexpected<std::string>{"inflate: " + e};
    }
    return out;
}

// The first chunk is always the header.
Expected<PngSize, std::string> png_size(std::span<const std::uint8_t> data) {
    if (!has_signature(data)) {
        return Unexpected<std::string>{"not a PNG file (bad signature)"};
    }
    if (data.size() < kPngHeadBytes || std::string(data.begin() + 12, data.begin() + 16) != "IHDR") {
        return Unexpected<std::string>{"PNG without IHDR at its start"};
    }
    const PngSize size{be32(&data[16]), be32(&data[20])};
    if (size.width == 0 || size.height == 0 || size.width > kMaxPngSide || size.height > kMaxPngSide) {
        return Unexpected<std::string>{
            std::format("PNG size {}x{} is outside 1..{}", size.width, size.height, kMaxPngSide)};
    }
    return size;
}

Expected<RgbImage, std::string> decode_png(std::span<const std::uint8_t> data) {
    if (!has_signature(data)) {
        return Unexpected<std::string>{"not a PNG file (bad signature)"};
    }
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    int colour_type = -1;
    Bytes idat;
    Bytes plte;
    // Walk the chunks (each CRC checked), then inflate, then undo the row filters.
    std::size_t pos = 8;
    bool seen_ihdr = false;
    bool seen_iend = false;
    while (pos + 12 <= data.size() && !seen_iend) {
        const std::uint32_t len = be32(&data[pos]);
        if (len > data.size() || pos + 12 + len > data.size()) {
            return Unexpected<std::string>{std::format("PNG chunk at {} is truncated (length {})", pos, len)};
        }
        const std::string tag(reinterpret_cast<const char*>(&data[pos + 4]), 4);
        const std::uint8_t* body = &data[pos + 8];
        if (be32(body + len) != crc32_of(data.subspan(pos + 4, 4 + len))) {
            return Unexpected<std::string>{std::format("PNG chunk '{}' at {} has a wrong CRC", tag, pos)};
        }
        if (tag == "IHDR") {
            if (len != 13 || seen_ihdr) {
                return Unexpected<std::string>{seen_ihdr ? "PNG with two IHDR chunks" : "bad IHDR length"};
            }
            width = be32(body);
            height = be32(body + 4);
            colour_type = body[9];
            if (body[8] != 8 || body[10] != 0 || body[11] != 0 || body[12] != 0) {
                return Unexpected<std::string>{
                    std::format("unsupported PNG: depth {}, compression {}, filter {}, interlace {} (need 8-bit, "
                                "non-interlaced)",
                                body[8], body[10], body[11], body[12])};
            }
            seen_ihdr = true;
        } else if (tag == "PLTE") {
            plte.assign(body, body + len);
        } else if (tag == "IDAT") {
            idat.insert(idat.end(), body, body + len);
        } else if (tag == "IEND") {
            seen_iend = true;
        }
        pos += 12 + len;
    }
    if (!seen_ihdr || idat.empty()) {
        return Unexpected<std::string>{"PNG without IHDR or image data"};
    }
    if (width == 0 || height == 0 || width > kMaxPngSide || height > kMaxPngSide) {
        return Unexpected<std::string>{std::format("PNG size {}x{} is outside 1..{}", width, height, kMaxPngSide)};
    }
    std::size_t channels = 0;
    switch (colour_type) {
        case 0:
            channels = 1;
            break;
        case 2:
            channels = 3;
            break;
        case 3:
            channels = 1;
            break;
        case 4:
            channels = 2;
            break;
        case 6:
            channels = 4;
            break;
        default:
            return Unexpected<std::string>{std::format("unsupported PNG colour type {}", colour_type)};
    }
    if (colour_type == 3 && (plte.empty() || plte.size() % 3 != 0)) {
        return Unexpected<std::string>{"palette PNG without a valid PLTE chunk"};
    }
    const std::size_t stride = static_cast<std::size_t>(width) * channels;
    const std::size_t expect = (stride + 1) * height;
    auto raw = inflate_zlib(idat, expect);
    if (!raw) {
        return Unexpected<std::string>{raw.error()};
    }
    if (raw->size() != expect) {
        return Unexpected<std::string>{std::format("PNG image data is {} bytes, expected {}", raw->size(), expect)};
    }
    Bytes prev(stride, 0);
    Bytes cur(stride, 0);
    RgbImage img;
    img.width = width;
    img.height = height;
    img.rgb.resize(static_cast<std::size_t>(width) * height * 3);
    for (std::uint32_t y = 0; y < height; ++y) {
        const std::uint8_t* line = &(*raw)[y * (stride + 1)];
        const int filter = line[0];
        for (std::size_t i = 0; i < stride; ++i) {
            const int a = i >= channels ? cur[i - channels] : 0;
            const int b = prev[i];
            const int c = i >= channels ? prev[i - channels] : 0;
            int v = line[1 + i];
            switch (filter) {
                case 0:
                    break;
                case 1:
                    v += a;
                    break;
                case 2:
                    v += b;
                    break;
                case 3:
                    v += (a + b) / 2;
                    break;
                case 4:
                    v += paeth(a, b, c);
                    break;
                default:
                    return Unexpected<std::string>{std::format("PNG row {} has filter type {}", y, filter)};
            }
            cur[i] = static_cast<std::uint8_t>(v);
        }
        for (std::uint32_t x = 0; x < width; ++x) {
            std::uint8_t* out = &img.rgb[(static_cast<std::size_t>(y) * width + x) * 3];
            const std::uint8_t* px = &cur[x * channels];
            if (colour_type == 0 || colour_type == 4) {
                out[0] = out[1] = out[2] = px[0];
            } else if (colour_type == 3) {
                if (static_cast<std::size_t>(px[0]) * 3 + 2 >= plte.size()) {
                    return Unexpected<std::string>{std::format("palette index {} is beyond the PLTE chunk", px[0])};
                }
                std::copy_n(&plte[static_cast<std::size_t>(px[0]) * 3], 3, out);
            } else {
                std::copy_n(px, 3, out);
            }
        }
        std::swap(prev, cur);
    }
    OPENMOO2_LOG_TRACE("formats", "PNG decoded: {}x{}, colour type {}, {} bytes", width, height, colour_type,
                       data.size());
    return img;
}

Bytes encode_png_rgb(std::uint32_t width, std::uint32_t height, std::span<const std::uint8_t> rgb) {
    if (width == 0 || height == 0 || rgb.size() != static_cast<std::size_t>(width) * height * 3) {
        OPENMOO2_LOG_WARN("formats", "PNG not encoded: {} bytes are not a {}x{} RGB picture", rgb.size(), width,
                          height);
        return {};
    }
    Bytes raw;
    raw.reserve(rgb.size() + height);
    for (std::uint32_t y = 0; y < height; ++y) {
        raw.push_back(0);
        const auto row = rgb.subspan(static_cast<std::size_t>(y) * width * 3, static_cast<std::size_t>(width) * 3);
        raw.insert(raw.end(), row.begin(), row.end());
    }
    Bytes z = {0x78, 0x01};
    for (std::size_t off = 0; off < raw.size() || off == 0;) {
        const std::size_t n = std::min<std::size_t>(65535, raw.size() - off);
        const bool last = off + n >= raw.size();
        z.push_back(last ? 1 : 0);
        z.push_back(static_cast<std::uint8_t>(n & 0xFFU));
        z.push_back(static_cast<std::uint8_t>(n >> 8));
        z.push_back(static_cast<std::uint8_t>(~n & 0xFFU));
        z.push_back(static_cast<std::uint8_t>((~n >> 8) & 0xFFU));
        z.insert(z.end(), raw.begin() + static_cast<std::ptrdiff_t>(off),
                 raw.begin() + static_cast<std::ptrdiff_t>(off + n));
        off += n;
        if (last) {
            break;
        }
    }
    std::uint32_t a = 1;
    std::uint32_t b = 0;
    for (const std::uint8_t v : raw) {
        a = (a + v) % 65521U;
        b = (b + a) % 65521U;
    }
    put_be32(z, (b << 16) | a);
    Bytes png = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    Bytes ihdr;
    put_be32(ihdr, width);
    put_be32(ihdr, height);
    ihdr.insert(ihdr.end(), {8, 2, 0, 0, 0});
    add_chunk(png, "IHDR", ihdr);
    add_chunk(png, "IDAT", z);
    add_chunk(png, "IEND", {});
    OPENMOO2_LOG_TRACE("formats", "PNG encoded: {}x{}, {} bytes", width, height, png.size());
    return png;
}

}  // namespace openmoo2::formats
