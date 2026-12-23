// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Our own Smacker 2 decoder (clean room): header, Huffman trees, palette records, audio and 4x4 video blocks.
#include "openmoo2/formats/smk.hpp"

#include <algorithm>
#include <cstring>
#include <format>

#include "gfx_internal.hpp"

namespace openmoo2::formats {
namespace {

using detail::u32_at;
using Span = std::span<const std::uint8_t>;
using Tree = SmkDecoder::Tree;

constexpr std::size_t kHeaderSize = 104;
constexpr std::size_t kMaxTreeDepth = 256;
constexpr std::size_t kMaxLeaves16 = 65536;
constexpr std::size_t kMaxLeaves8 = 256;

// Run lengths of the block type descriptor (index 0..63).
constexpr std::array<std::uint16_t, 64> kRunLength = [] {
    std::array<std::uint16_t, 64> t{};
    for (std::uint16_t i = 0; i < 59; ++i) {
        t[i] = static_cast<std::uint16_t>(i + 1);
    }
    t[59] = 128;
    t[60] = 256;
    t[61] = 512;
    t[62] = 1024;
    t[63] = 2048;
    return t;
}();

// Smacker widens its 6-bit colour values as v * 4 + v / 16 (0, 4, ... 60, 65, ... 255); that differs from the rounded
// scaling of the game's own palettes (expand_6bit).
constexpr std::uint8_t smk_colour(std::uint8_t v) noexcept {
    return static_cast<std::uint8_t>(((v & 0x3FU) << 2U) | ((v & 0x3FU) >> 4U));
}

// Every refusal of the decoder is made here.
SmkError make_error(SmkErrorCode code, std::string_view name, std::uint64_t offset, const std::string& detail) {
    OPENMOO2_LOG_DEBUG("formats", "{}: video {} at offset {}: {}", log::untrusted(name), to_string(code), offset,
                       detail);
    return {.code = code,
            .name = std::string{name},
            .offset = offset,
            .message = std::format("{}: offset {}: {}", name, offset, detail)};
}

// Bits are read starting at the least significant bit of each byte. Reading past the end gives zeros and sets
// `overrun`, so loops can finish and the caller reports the error once.
class BitReader {
public:
    explicit BitReader(Span data) noexcept : data_(data) {}
    [[nodiscard]] std::uint32_t bit() noexcept {
        const std::size_t byte = pos_ >> 3U;
        if (byte >= data_.size()) {
            overrun_ = true;
            return 0;
        }
        const std::uint32_t b = (data_[byte] >> (pos_ & 7U)) & 1U;
        ++pos_;
        return b;
    }
    [[nodiscard]] std::uint32_t bits(unsigned count) noexcept {
        std::uint32_t v = 0;
        for (unsigned i = 0; i < count; ++i) {
            v |= bit() << i;
        }
        return v;
    }
    [[nodiscard]] bool overrun() const noexcept { return overrun_; }
    [[nodiscard]] std::uint64_t bit_position() const noexcept { return pos_; }

private:
    Span data_;
    std::uint64_t pos_ = 0;
    bool overrun_ = false;
};

// The three recent values a 16-bit tree can refer to.
using Cache = std::array<std::uint32_t, 3>;

// Walks the tree with one bit per step (0 = first branch, 1 = second). With a cache the leaves marked as "recent
// value" slots return the remembered value, and every result that differs from slot 0 is pushed into the cache.
std::uint32_t decode_symbol(const Tree& tree, BitReader& br, Cache* cache) noexcept {
    if (tree.nodes.empty()) {
        return 0;
    }
    std::size_t at = 0;
    while (tree.nodes[at].child[0] >= 0) {
        at = static_cast<std::size_t>(tree.nodes[at].child[br.bit()]);
    }
    const auto& leaf = tree.nodes[at];
    if (cache == nullptr) {
        return leaf.value;
    }
    const std::uint32_t v = leaf.cache >= 0 ? (*cache)[static_cast<std::size_t>(leaf.cache)] : leaf.value;
    if (v != (*cache)[0]) {
        (*cache)[2] = (*cache)[1];
        (*cache)[1] = (*cache)[0];
        (*cache)[0] = v;
    }
    return v;
}

// Reads the packed form of a Huffman tree: node flag bit (1 = inner node, first the 0-branch subtree and then the
// 1-branch subtree; 0 = leaf followed by its value).
struct TreeReader {
    BitReader& br;
    Tree& tree;
    std::size_t max_leaves;
    const Tree* low = nullptr;  // 16-bit trees: leaf value = low tree symbol | high tree symbol << 8
    const Tree* high = nullptr;
    std::array<std::uint32_t, 3> escape{};
    std::size_t leaves = 0;
    const char* problem = nullptr;

    std::int32_t node(std::size_t depth) {
        if (br.overrun() || problem != nullptr) {
            return -1;
        }
        if (depth > kMaxTreeDepth) {
            problem = "tree deeper than 256 levels";
            return -1;
        }
        const auto index = static_cast<std::int32_t>(tree.nodes.size());
        tree.nodes.emplace_back();
        if (br.bit() != 0) {
            const std::int32_t first = node(depth + 1);
            const std::int32_t second = node(depth + 1);
            tree.nodes[static_cast<std::size_t>(index)].child[0] = first;
            tree.nodes[static_cast<std::size_t>(index)].child[1] = second;
            if (first < 0 || second < 0) {
                return -1;
            }
            return index;
        }
        if (++leaves > max_leaves) {
            problem = "too many leaves";
            return -1;
        }
        auto& leaf = tree.nodes[static_cast<std::size_t>(index)];
        if (low == nullptr) {
            leaf.value = br.bits(8);
        } else {
            std::uint32_t v = decode_symbol(*low, br, nullptr);
            v |= decode_symbol(*high, br, nullptr) << 8U;
            const auto hit = std::ranges::find(escape, v);
            if (hit != escape.end()) {
                leaf.cache = static_cast<std::int8_t>(hit - escape.begin());
            } else {
                leaf.value = v;
            }
        }
        return index;
    }
};

// One serialized tree: presence bit, the tree, one closing 0 bit. Returns an error text or empty.
std::string read_tree(BitReader& br, Tree& tree, bool wide) {
    tree.nodes.clear();
    if (br.bit() == 0) {
        return br.overrun() ? "tree data ends" : "";
    }
    Tree low;
    Tree high;
    TreeReader reader{.br = br, .tree = tree, .max_leaves = wide ? kMaxLeaves16 : kMaxLeaves8};
    if (wide) {
        if (auto e = read_tree(br, low, false); !e.empty()) {
            return "low byte tree: " + e;
        }
        if (auto e = read_tree(br, high, false); !e.empty()) {
            return "high byte tree: " + e;
        }
        for (auto& v : reader.escape) {
            v = br.bits(16);
        }
        reader.low = &low;
        reader.high = &high;
    }
    if (reader.node(0) < 0) {
        tree.nodes.clear();
        return br.overrun() ? "tree data ends" : (reader.problem != nullptr ? reader.problem : "malformed tree");
    }
    if (br.bit() != 0) {
        tree.nodes.clear();
        return br.overrun() ? "tree data ends" : "closing bit of the tree is not 0";
    }
    return {};
}

// Frame duration in microseconds from the header's frame rate field.
std::uint32_t frame_micros_of(std::int32_t raw) noexcept {
    if (raw > 0) {
        return static_cast<std::uint32_t>(raw) * 1000U;
    }
    if (raw < 0) {
        return static_cast<std::uint32_t>(-static_cast<std::int64_t>(raw)) * 10U;
    }
    return 100000U;
}

// Huffman DPCM audio of one frame (8-bit only). `payload` follows the chunk's length field.
Expected<std::vector<std::uint8_t>, SmkError> decode_audio(Span payload, const SmkTrack& track, std::string_view name,
                                                           std::uint64_t at) {
    const auto fail = [&](const std::string& detail) {
        return Unexpected{make_error(SmkErrorCode::bad_audio, name, at, detail)};
    };
    if (!track.compressed) {
        if (payload.size() > kSmkMaxAudioChunk) {
            return fail(std::format("raw audio chunk of {} bytes", payload.size()));
        }
        return std::vector<std::uint8_t>(payload.begin(), payload.end());
    }
    if (payload.size() < 4) {
        return fail("audio chunk has no unpacked size");
    }
    const std::uint32_t unpacked = u32_at(payload, 0);
    if (unpacked > kSmkMaxAudioChunk) {
        return fail(std::format("unpacked size {} above the limit {}", unpacked, kSmkMaxAudioChunk));
    }
    BitReader br(payload.subspan(4));
    const bool present = br.bit() != 0;
    const bool stereo = br.bit() != 0;
    const bool wide = br.bit() != 0;
    if (!present) {
        return std::vector<std::uint8_t>{};
    }
    if (wide) {
        return Unexpected{make_error(SmkErrorCode::unsupported, name, at, "16-bit audio is not supported")};
    }
    if (stereo != track.stereo) {
        return fail("stereo flag of the chunk differs from the header");
    }
    const std::size_t channels = stereo ? 2 : 1;
    std::array<Tree, 2> trees;
    for (std::size_t c = 0; c < channels; ++c) {
        if (auto e = read_tree(br, trees[c], false); !e.empty()) {
            return fail(std::format("audio tree {}: {}", c, e));
        }
    }
    // The stream stores the base of the last channel first.
    std::array<std::uint32_t, 2> value{};
    for (std::size_t c = channels; c-- > 0;) {
        value[c] = br.bits(8);
    }
    std::vector<std::uint8_t> out;
    out.reserve(unpacked);
    for (std::size_t i = 0; i < unpacked && i < channels; ++i) {
        out.push_back(static_cast<std::uint8_t>(value[i]));
    }
    while (out.size() < unpacked && !br.overrun()) {
        const std::size_t c = out.size() % channels;
        value[c] = (value[c] + decode_symbol(trees[c], br, nullptr)) & 0xFFU;
        out.push_back(static_cast<std::uint8_t>(value[c]));
    }
    if (br.overrun()) {
        return fail(std::format("audio data ends after {} of {} bytes", out.size(), unpacked));
    }
    return out;
}

}  // namespace

std::string_view to_string(SmkErrorCode code) noexcept {
    switch (code) {
        case SmkErrorCode::not_smk:
            return "not-smk";
        case SmkErrorCode::truncated:
            return "truncated";
        case SmkErrorCode::unsupported:
            return "unsupported";
        case SmkErrorCode::bad_header:
            return "bad-header";
        case SmkErrorCode::bad_tree:
            return "bad-tree";
        case SmkErrorCode::bad_frame:
            return "bad-frame";
        case SmkErrorCode::bad_palette:
            return "bad-palette";
        case SmkErrorCode::bad_audio:
            return "bad-audio";
        case SmkErrorCode::bad_index:
            return "bad-index";
    }
    return "unknown";
}

Expected<SmkDecoder, SmkError> SmkDecoder::open(Span file, std::string_view name) {
    using detail::u32_at;
    const auto fail = [&](SmkErrorCode code, std::uint64_t offset, const std::string& detail) {
        return Unexpected{make_error(code, name, offset, detail)};
    };
    if (file.size() < kHeaderSize) {
        return fail(SmkErrorCode::not_smk, 0, std::format("{} bytes, shorter than the 104-byte header", file.size()));
    }
    if (std::memcmp(file.data(), "SMK2", 4) != 0) {
        if (std::memcmp(file.data(), "SMK4", 4) == 0) {
            return fail(SmkErrorCode::unsupported, 0, "SMK4 files are not supported (only SMK2)");
        }
        return fail(SmkErrorCode::not_smk, 0, "signature is not SMK2");
    }
    SmkDecoder d;
    d.file_ = file;
    d.name_ = std::string{name};
    SmkInfo& info = d.info_;
    // Header values and limits.
    info.width = u32_at(file, 4);
    info.height = u32_at(file, 8);
    info.frames = u32_at(file, 12);
    info.frame_rate_raw = static_cast<std::int32_t>(u32_at(file, 16));
    info.frame_micros = frame_micros_of(info.frame_rate_raw);
    info.flags = u32_at(file, 20);
    info.tree_bytes = u32_at(file, 52);
    if (info.width < 4 || info.height < 4 || info.width > kSmkMaxDimension || info.height > kSmkMaxDimension ||
        info.width % 4 != 0 || info.height % 4 != 0) {
        return fail(SmkErrorCode::bad_header, 4,
                    std::format("picture {}x{}: need multiples of 4 between 4 and {}", info.width, info.height,
                                kSmkMaxDimension));
    }
    if (info.frames == 0) {
        return fail(SmkErrorCode::bad_header, 12, "no frames");
    }
    if (info.flags != 0) {
        return fail(SmkErrorCode::unsupported, 20,
                    std::format("flags 0x{:X}: ring frame, Y-interlace and Y-doubling are not supported", info.flags));
    }
    for (std::size_t t = 0; t < kSmkTracks; ++t) {
        auto& track = info.tracks[t];
        const std::uint32_t rate = u32_at(file, 72 + 4 * t);
        track.max_bytes = u32_at(file, 24 + 4 * t);
        track.present = (rate & 0x40000000U) != 0;
        if (!track.present) {
            continue;
        }
        track.compressed = (rate & 0x80000000U) != 0;
        track.stereo = (rate & 0x10000000U) != 0;
        track.rate = rate & 0xFFFFFFU;
        if ((rate & 0x20000000U) != 0) {
            return fail(SmkErrorCode::unsupported, 72 + 4 * t, std::format("audio track {}: 16-bit audio", t));
        }
        if ((rate & 0x0C000000U) != 0) {
            return fail(SmkErrorCode::unsupported, 72 + 4 * t,
                        std::format("audio track {}: perceptual (Bink-style) audio", t));
        }
        if (track.rate == 0) {
            return fail(SmkErrorCode::bad_header, 72 + 4 * t, std::format("audio track {}: sample rate 0", t));
        }
    }
    // Tables: frame sizes, frame types, tree block, then the frames.
    const std::uint64_t tables = kHeaderSize + std::uint64_t{info.frames} * 5;
    if (tables + info.tree_bytes > file.size()) {
        return fail(SmkErrorCode::truncated, kHeaderSize,
                    std::format("{} frames and {} tree bytes need {} bytes, the file has {}", info.frames,
                                info.tree_bytes, tables + info.tree_bytes, file.size()));
    }
    d.frame_size_.resize(info.frames);
    d.frame_offset_.resize(info.frames);
    d.key_.resize(info.frames);
    d.frame_type_.assign(file.begin() + static_cast<std::ptrdiff_t>(kHeaderSize + 4 * std::uint64_t{info.frames}),
                         file.begin() + static_cast<std::ptrdiff_t>(tables));
    std::uint64_t pos = tables + info.tree_bytes;
    for (std::uint32_t i = 0; i < info.frames; ++i) {
        const std::uint32_t raw = u32_at(file, kHeaderSize + 4 * std::size_t{i});
        d.key_[i] = (raw & 1U) != 0;
        d.frame_size_[i] = raw & ~3U;
        d.frame_offset_[i] = pos;
        pos += d.frame_size_[i];
        if (pos > file.size()) {
            return fail(SmkErrorCode::truncated, d.frame_offset_[i],
                        std::format("frame {} of {} bytes passes the end of the file ({} bytes)", i, d.frame_size_[i],
                                    file.size()));
        }
        if ((d.frame_type_[i] & 1U) != 0) {
            ++info.palette_records;
        }
    }
    BitReader br(file.subspan(static_cast<std::size_t>(tables), info.tree_bytes));
    static constexpr std::array<const char*, 4> kTreeNames{"MMap", "MClr", "Full", "Type"};
    for (std::size_t t = 0; t < d.trees_.size(); ++t) {
        if (auto e = read_tree(br, d.trees_[t], true); !e.empty()) {
            return fail(SmkErrorCode::bad_tree, tables + br.bit_position() / 8,
                        std::format("{} tree: {}", kTreeNames[t], e));
        }
    }
    d.picture_.assign(std::size_t{info.width} * info.height, 0);
    OPENMOO2_LOG_DEBUG("formats",
                       "{}: video {}x{}, {} frames of {} us, {} palette records, audio tracks {}{}{}{}{}{}{}",
                       log::untrusted(name), info.width, info.height, info.frames, info.frame_micros,
                       info.palette_records, info.tracks[0].present ? 1 : 0, info.tracks[1].present ? 1 : 0,
                       info.tracks[2].present ? 1 : 0, info.tracks[3].present ? 1 : 0, info.tracks[4].present ? 1 : 0,
                       info.tracks[5].present ? 1 : 0, info.tracks[6].present ? 1 : 0);
    return d;
}

bool SmkDecoder::is_key_frame(std::uint32_t index) const noexcept {
    return index < key_.size() && key_[index];
}

void SmkDecoder::rewind() {
    OPENMOO2_LOG_TRACE("formats", "{}: video rewound at frame {}", log::untrusted(name_), next_);
    next_ = 0;
    std::ranges::fill(picture_, std::uint8_t{0});
    palette_ = Palette{};
}

Expected<SmkFrame, SmkError> SmkDecoder::decode_next() {
    if (next_ >= info_.frames) {
        return Unexpected{make_error(SmkErrorCode::bad_index, name_, 0,
                                     std::format("frame {} requested, the clip has {}", next_, info_.frames))};
    }
    const std::uint32_t index = next_;
    const std::uint64_t base = frame_offset_[index];
    const Span chunk = file_.subspan(static_cast<std::size_t>(base), frame_size_[index]);
    const auto fail = [&](SmkErrorCode code, std::uint64_t at, const std::string& detail) {
        return Unexpected{make_error(code, name_, base + at, std::format("frame {}: {}", index, detail))};
    };
    SmkFrame frame;
    frame.index = index;
    std::size_t p = 0;

    // 1. palette record
    Palette palette = palette_;
    if ((frame_type_[index] & 1U) != 0) {
        const std::size_t length = chunk.empty() ? 0 : std::size_t{chunk[0]} * 4;
        if (length == 0 || length > chunk.size()) {
            return fail(SmkErrorCode::bad_palette, 0,
                        std::format("palette record of {} bytes in a frame of {} bytes", length, chunk.size()));
        }
        std::size_t q = 1;
        std::size_t entry = 0;
        while (entry < Palette::kColors && q < length) {
            const std::uint8_t b = chunk[q];
            if ((b & 0x80U) != 0) {  // keep (b & 0x7F) + 1 entries
                const std::size_t count = (b & 0x7FU) + 1U;
                if (entry + count > Palette::kColors) {
                    return fail(SmkErrorCode::bad_palette, q, std::format("copy of {} entries from {}", count, entry));
                }
                entry += count;
                q += 1;
            } else if ((b & 0x40U) != 0) {  // copy (b & 0x3F) + 1 entries from the old palette, from index s
                const std::size_t count = (b & 0x3FU) + 1U;
                if (q + 2 > length) {
                    return fail(SmkErrorCode::bad_palette, q, "palette record ends inside a copy block");
                }
                const std::size_t src = chunk[q + 1];
                if (entry + count > Palette::kColors || src + count > Palette::kColors) {
                    return fail(SmkErrorCode::bad_palette, q,
                                std::format("copy of {} entries from {} to {}", count, src, entry));
                }
                for (std::size_t k = 0; k < count; ++k) {
                    palette.colors[entry + k] = palette_.colors[src + k];
                }
                entry += count;
                q += 2;
            } else {  // new colour: red, green, blue as 6-bit values
                if (q + 3 > length) {
                    return fail(SmkErrorCode::bad_palette, q, "palette record ends inside a colour");
                }
                palette.colors[entry++] = {smk_colour(chunk[q]), smk_colour(chunk[q + 1]), smk_colour(chunk[q + 2])};
                q += 3;
            }
        }
        p = length;
        frame.palette_changed = true;
    }

    // 2. audio chunks
    for (std::size_t t = 0; t < kSmkTracks; ++t) {
        if (((frame_type_[index] >> (t + 1)) & 1U) == 0) {
            continue;
        }
        if (p + 4 > chunk.size()) {
            return fail(SmkErrorCode::bad_audio, p, std::format("track {}: no room for the chunk length", t));
        }
        const std::uint32_t length = u32_at(chunk, p);
        if (length < 4 || length > chunk.size() - p) {
            return fail(SmkErrorCode::bad_audio, p,
                        std::format("track {}: chunk length {} in {} remaining bytes", t, length, chunk.size() - p));
        }
        if (info_.tracks[t].present) {
            auto pcm = decode_audio(chunk.subspan(p + 4, length - 4), info_.tracks[t], name_, base + p);
            if (!pcm) {
                SmkError e = pcm.error();
                e.message = std::format("frame {}: track {}: {}", index, t, e.message);
                return Unexpected{std::move(e)};
            }
            frame.audio[t] = std::move(*pcm);
        }
        p += length;
    }

    // 3. video: 4x4 blocks left to right, top to bottom; the picture of the previous frame stays underneath.
    BitReader br(chunk.subspan(p));
    std::array<Cache, 4> caches{};  // the recent-value slots start empty in every frame
    constexpr std::size_t kMMap = 0;
    constexpr std::size_t kMClr = 1;
    constexpr std::size_t kFull = 2;
    constexpr std::size_t kType = 3;
    const std::size_t width = info_.width;
    const std::size_t per_row = width / 4;
    const std::size_t blocks = per_row * (info_.height / 4);
    std::size_t block = 0;
    while (block < blocks && !br.overrun()) {
        const std::uint32_t descriptor = decode_symbol(trees_[kType], br, &caches[kType]);
        const std::uint32_t type = descriptor & 3U;
        const std::uint32_t run = kRunLength[(descriptor >> 2U) & 63U];
        const auto fill = static_cast<std::uint8_t>(descriptor >> 8U);
        for (std::uint32_t r = 0; r < run && block < blocks && !br.overrun(); ++r, ++block) {
            std::uint8_t* out = picture_.data() + (block / per_row) * 4 * width + (block % per_row) * 4;
            if (type == 0) {  // two colours and a pixel map (bit 0 = top left, row by row)
                const std::uint32_t colours = decode_symbol(trees_[kMClr], br, &caches[kMClr]);
                std::uint32_t map = decode_symbol(trees_[kMMap], br, &caches[kMMap]);
                const std::array<std::uint8_t, 2> pick{static_cast<std::uint8_t>(colours & 0xFFU),
                                                       static_cast<std::uint8_t>(colours >> 8U)};
                for (std::size_t y = 0; y < 4; ++y) {
                    for (std::size_t x = 0; x < 4; ++x, map >>= 1U) {
                        out[y * width + x] = pick[map & 1U];
                    }
                }
            } else if (type == 1) {  // 16 pixels, two per symbol; the right half of a row is stored first
                for (std::size_t y = 0; y < 4; ++y) {
                    const std::uint32_t right = decode_symbol(trees_[kFull], br, &caches[kFull]);
                    const std::uint32_t left = decode_symbol(trees_[kFull], br, &caches[kFull]);
                    out[y * width + 0] = static_cast<std::uint8_t>(left);
                    out[y * width + 1] = static_cast<std::uint8_t>(left >> 8U);
                    out[y * width + 2] = static_cast<std::uint8_t>(right);
                    out[y * width + 3] = static_cast<std::uint8_t>(right >> 8U);
                }
            } else if (type == 3) {  // one colour
                for (std::size_t y = 0; y < 4; ++y) {
                    std::fill_n(out + y * width, 4, fill);
                }
            }  // type 2: void, keep the previous picture
        }
    }
    if (br.overrun()) {
        return fail(SmkErrorCode::bad_frame, p,
                    std::format("video data of {} bytes ends in block {} of {}", chunk.size() - p, block, blocks));
    }
    palette_ = palette;
    frame.palette = palette;
    frame.pixels = picture_;
    ++next_;
    return frame;
}

}  // namespace openmoo2::formats
