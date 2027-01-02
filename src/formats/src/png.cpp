// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Our own PNG reader (8-bit, not interlaced) and writer (stored blocks, or deflate with fixed codes).
#include "openmoo2/formats/png.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <utility>

#include "openmoo2/core/log.hpp"
#include "openmoo2/formats/inflate.hpp"

namespace openmoo2::formats {
namespace {

using Bytes = std::vector<std::uint8_t>;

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

// What the head and the lists of a file say; a pixel has `channels` bytes.
struct PngForm {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    int colour_type = -1;
    int depth = 8;  // bits in the file; a row that is given on has a byte for each value
    std::size_t channels = 0;
    Bytes plte{};
    Bytes trns{};
};

// Reads a file: `begin(form)` once its size is known to be within the limits and its data are unpacked, then
// `row(form, y, bytes)` for each row, which may refuse it with a text.
template <class Begin, class Row>
Expected<PngForm, std::string> read_png(std::span<const std::uint8_t> data, const Begin& begin, const Row& row);

// The colour of a pixel; false = its number is beyond the list of colours.
bool png_colour(const PngForm& form, const std::uint8_t* px, std::uint8_t* out) {
    if (form.colour_type == 0 || form.colour_type == 4) {
        out[0] = out[1] = out[2] = px[0];
    } else if (form.colour_type == 3) {
        if (static_cast<std::size_t>(px[0]) * 3 + 2 >= form.plte.size()) {
            return false;
        }
        std::copy_n(&form.plte[static_cast<std::size_t>(px[0]) * 3], 3, out);
    } else {
        std::copy_n(px, 3, out);
    }
    return true;
}

// How far a pixel covers: its own channel, or what the list of clear colours says (two bytes for each value there).
std::uint8_t png_cover(const PngForm& form, const std::uint8_t* px) {
    const Bytes& clear = form.trns;
    switch (form.colour_type) {
        case 4:
            return px[1];
        case 6:
            return px[3];
        case 3:
            return px[0] < clear.size() ? clear[px[0]] : std::uint8_t{255};
        case 0:
            return clear.size() == 2 && clear[0] == 0 && clear[1] == px[0] ? std::uint8_t{0} : std::uint8_t{255};
        default:
            return clear.size() == 6 && clear[0] == 0 && clear[1] == px[0] && clear[2] == 0 && clear[3] == px[1] &&
                           clear[4] == 0 && clear[5] == px[2]
                       ? std::uint8_t{0}
                       : std::uint8_t{255};
    }
}

std::string beyond_list(std::uint8_t index) {
    return std::format("palette index {} is beyond the PLTE chunk", index);
}

}  // namespace

Expected<Bytes, std::string> inflate_zlib(std::span<const std::uint8_t> data, std::size_t max_size) {
    if (data.size() < 2 || (data[0] & 0x0FU) != 8 || ((static_cast<unsigned>(data[0]) << 8) | data[1]) % 31 != 0 ||
        (data[1] & 0x20U) != 0) {
        return Unexpected<std::string>{"not a zlib stream (bad header)"};
    }
    auto out = inflate(data.subspan(2), max_size);
    if (!out) {
        return Unexpected<std::string>{"inflate: " + out.error()};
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

namespace {

template <class Begin, class Row>
Expected<PngForm, std::string> read_png(std::span<const std::uint8_t> data, const Begin& begin, const Row& row) {
    if (!has_signature(data)) {
        return Unexpected<std::string>{"not a PNG file (bad signature)"};
    }
    PngForm form;
    std::uint32_t& width = form.width;
    std::uint32_t& height = form.height;
    int& colour_type = form.colour_type;
    Bytes idat;
    Bytes& plte = form.plte;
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
            // Programs write a picture of few colours with 1, 2 or 4 bits for each dot.
            const bool few = (colour_type == 0 || colour_type == 3) && (body[8] == 1 || body[8] == 2 || body[8] == 4);
            form.depth = body[8];
            if ((body[8] != 8 && !few) || body[10] != 0 || body[11] != 0 || body[12] != 0) {
                return Unexpected<std::string>{
                    std::format("unsupported PNG: depth {}, compression {}, filter {}, interlace {} (need 8-bit, "
                                "non-interlaced)",
                                body[8], body[10], body[11], body[12])};
            }
            seen_ihdr = true;
        } else if (tag == "PLTE") {
            plte.assign(body, body + len);
        } else if (tag == "tRNS") {
            form.trns.assign(body, body + len);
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
    std::size_t& channels = form.channels;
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
    const auto depth = static_cast<std::size_t>(form.depth);
    const bool packed = depth < 8;
    const unsigned most = (1U << depth) - 1;                             // the largest value of a dot
    const unsigned scale = packed && colour_type == 0 ? 255 / most : 1;  // greys go up to 255, numbers stay
    if (packed && colour_type == 0 && form.trns.size() == 2) {
        form.trns[1] = static_cast<std::uint8_t>((form.trns[1] & most) * scale);
    }
    const std::size_t stride = (static_cast<std::size_t>(width) * channels * depth + 7) / 8;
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
    Bytes wide(packed ? width : 0, 0);  // the same row with a byte for each dot
    begin(form);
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
        for (std::size_t x = 0; x < wide.size(); ++x) {  // the first dot has the highest bits
            const unsigned shift = static_cast<unsigned>(8 - depth - x * depth % 8);
            wide[x] = static_cast<std::uint8_t>(((static_cast<unsigned>(cur[x * depth / 8]) >> shift) & most) * scale);
        }
        if (std::string why = row(form, y, packed ? wide : cur); !why.empty()) {
            return Unexpected<std::string>{std::move(why)};
        }
        std::swap(prev, cur);
    }
    OPENMOO2_LOG_TRACE("formats", "PNG decoded: {}x{}, colour type {}, {} bytes", width, height, colour_type,
                       data.size());
    return form;
}

}  // namespace

Expected<RgbImage, std::string> decode_png(std::span<const std::uint8_t> data) {
    RgbImage img;
    const auto form = read_png(
        data,
        [&img](const PngForm& f) {
            img.width = f.width;
            img.height = f.height;
            img.rgb.resize(static_cast<std::size_t>(f.width) * f.height * 3);
        },
        [&img](const PngForm& f, std::uint32_t y, const Bytes& row) {
            for (std::uint32_t x = 0; x < f.width; ++x) {
                const std::uint8_t* px = &row[x * f.channels];
                if (!png_colour(f, px, &img.rgb[(static_cast<std::size_t>(y) * f.width + x) * 3])) {
                    return beyond_list(px[0]);
                }
            }
            return std::string{};
        });
    if (!form) {
        return Unexpected<std::string>{form.error()};
    }
    return img;
}

Expected<RgbaImage, std::string> decode_png_rgba(std::span<const std::uint8_t> data) {
    RgbaImage img;
    const auto form = read_png(
        data,
        [&img](const PngForm& f) {
            img.width = f.width;
            img.height = f.height;
            img.rgba.resize(static_cast<std::size_t>(f.width) * f.height * 4);
        },
        [&img](const PngForm& f, std::uint32_t y, const Bytes& row) {
            for (std::uint32_t x = 0; x < f.width; ++x) {
                const std::uint8_t* px = &row[x * f.channels];
                std::uint8_t* out = &img.rgba[(static_cast<std::size_t>(y) * f.width + x) * 4];
                if (!png_colour(f, px, out)) {
                    return beyond_list(px[0]);
                }
                out[3] = png_cover(f, px);
            }
            return std::string{};
        });
    if (!form) {
        return Unexpected<std::string>{form.error()};
    }
    return img;
}

namespace {

// The bits of a deflate stream (RFC 1951), the lowest first; Huffman codes come with their highest bit first.
class DeflateBits {
public:
    explicit DeflateBits(Bytes& out) : out_(out) {}
    void bits(std::uint32_t value, int count) {
        held_ |= static_cast<std::uint64_t>(value) << many_;
        many_ += count;
        for (; many_ >= 8; many_ -= 8, held_ >>= 8) {
            out_.push_back(static_cast<std::uint8_t>(held_ & 0xFFU));
        }
    }
    void code(std::uint32_t value, int count) {
        std::uint32_t turned = 0;
        for (int i = 0; i < count; ++i) {
            turned |= ((value >> i) & 1U) << (count - 1 - i);
        }
        bits(turned, count);
    }
    // One of the 288 signs of the fixed table: a byte, the end, or a length.
    void sign(std::uint32_t s) {
        if (s < 144) {
            code(0x30 + s, 8);
        } else if (s < 256) {
            code(0x190 + (s - 144), 9);
        } else if (s < 280) {
            code(s - 256, 7);
        } else {
            code(0xC0 + (s - 280), 8);
        }
    }
    void finish() {
        if (many_ > 0) {
            bits(0, 8 - many_);
        }
    }

private:
    Bytes& out_;
    std::uint64_t held_ = 0;
    int many_ = 0;
};

// The last entry of a table of deflate that is not above `value`.
template <std::size_t N>
std::size_t step_of(const std::array<std::uint16_t, N>& from, std::size_t value) {
    return static_cast<std::size_t>(std::ranges::upper_bound(from, value) - from.begin()) - 1;
}

// Deflate in one block with the fixed codes: what stood in the last 32 KB already is only pointed at. The pictures of
// the game are full of equal dots and rows, so this simple search is enough.
void deflate_small(Bytes& out, const Bytes& raw) {
    constexpr std::array<std::uint16_t, 29> kLengths{3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
                                                     31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
    constexpr std::array<std::uint16_t, 30> kWays{1,    2,    3,    4,    5,    7,    9,    13,    17,    25,
                                                  33,   49,   65,   97,   129,  193,  257,  385,   513,   769,
                                                  1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
    constexpr std::size_t kLeast = 4, kMost = 258, kWindow = 32768;
    constexpr int kHashBits = 15;
    DeflateBits bits(out);
    bits.bits(1, 1);                                                // the last block
    bits.bits(1, 2);                                                // fixed codes
    std::vector<std::size_t> seen(std::size_t{1} << kHashBits, 0);  // the last place + 1 of four such bytes
    const auto slot = [&raw](std::size_t at) {
        const std::uint32_t four = raw[at] | (static_cast<std::uint32_t>(raw[at + 1]) << 8) |
                                   (static_cast<std::uint32_t>(raw[at + 2]) << 16) |
                                   (static_cast<std::uint32_t>(raw[at + 3]) << 24);
        return static_cast<std::size_t>((four * 2654435761U) >> (32 - kHashBits));
    };
    for (std::size_t at = 0; at < raw.size();) {
        std::size_t length = 0;
        std::size_t way = 0;
        if (at + kLeast <= raw.size()) {
            const std::size_t before = std::exchange(seen[slot(at)], at + 1);
            if (before != 0 && at + 1 - before <= kWindow) {
                way = at + 1 - before;
                const std::size_t most = std::min(kMost, raw.size() - at);
                while (length < most && raw[at + length] == raw[at + length - way]) {
                    ++length;
                }
            }
        }
        if (length < kLeast) {
            bits.sign(raw[at++]);
            continue;
        }
        const std::size_t l = step_of(kLengths, length);
        bits.sign(static_cast<std::uint32_t>(257 + l));
        bits.bits(static_cast<std::uint32_t>(length - kLengths[l]), l < 8 || l == 28 ? 0 : static_cast<int>(l / 4) - 1);
        const std::size_t w = step_of(kWays, way);
        bits.code(static_cast<std::uint32_t>(w), 5);
        bits.bits(static_cast<std::uint32_t>(way - kWays[w]), w < 4 ? 0 : static_cast<int>(w / 2) - 1);
        at += length;
    }
    bits.sign(256);
    bits.finish();
}

}  // namespace

Bytes encode_png_rgb(std::uint32_t width, std::uint32_t height, std::span<const std::uint8_t> rgb, PngPacking packing) {
    if (width == 0 || height == 0 || rgb.size() != static_cast<std::size_t>(width) * height * 3) {
        OPENMOO2_LOG_WARN("formats", "PNG not encoded: {} bytes are not a {}x{} RGB picture", rgb.size(), width,
                          height);
        return {};
    }
    Bytes raw;
    raw.reserve(rgb.size() + height);
    const bool small = packing == PngPacking::small;
    const std::size_t stride = static_cast<std::size_t>(width) * 3;
    for (std::uint32_t y = 0; y < height; ++y) {
        const auto row = rgb.subspan(y * stride, stride);
        if (small && y > 0) {  // filter "up": a row that equals the one above it is all 0
            const auto above = rgb.subspan((y - 1) * stride, stride);
            raw.push_back(2);
            for (std::size_t i = 0; i < stride; ++i) {
                raw.push_back(static_cast<std::uint8_t>(row[i] - above[i]));
            }
            continue;
        }
        raw.push_back(0);
        raw.insert(raw.end(), row.begin(), row.end());
    }
    Bytes z = {0x78, 0x01};
    if (small) {
        deflate_small(z, raw);
    }
    for (std::size_t off = 0; !small && (off < raw.size() || off == 0);) {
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
