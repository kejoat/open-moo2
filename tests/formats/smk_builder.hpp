// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Builds tiny synthetic Smacker 2 files for the tests (no game data). Huffman trees are "caterpillars" (leaf i has
// the code 1^i 0, the last leaf 1^(k-1)); the point is exercising the decoder, not compression.
#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

namespace openmoo2::tests::smk {

// Bits in the order the decoder reads them: least significant first.
class BitWriter {
public:
    void bit(std::uint32_t b) {
        if (used_ % 8 == 0) {
            bytes_.push_back(0);
        }
        bytes_.back() = static_cast<std::uint8_t>(bytes_.back() | ((b & 1U) << (used_ % 8)));
        ++used_;
    }
    void bits(std::uint32_t v, unsigned n) {
        for (unsigned i = 0; i < n; ++i) {
            bit(v >> i);
        }
    }
    [[nodiscard]] const std::vector<std::uint8_t>& bytes() const { return bytes_; }
    [[nodiscard]] std::size_t bit_count() const { return used_; }

private:
    std::vector<std::uint8_t> bytes_;
    std::size_t used_ = 0;
};

// One Huffman tree of the file header, as the list of its leaves.
struct Tree {
    std::vector<std::uint32_t> leaves;  // empty: absent tree
    bool wide = false;                  // 16-bit leaves
    std::array<std::uint16_t, 3> escape{0xFFFF, 0xFFFE, 0xFFFD};

    [[nodiscard]] std::size_t index_of(std::uint32_t value) const {
        const auto it = std::ranges::find(leaves, value);
        return static_cast<std::size_t>(it - leaves.begin());
    }
    void code(BitWriter& bw, std::uint32_t value) const {
        const std::size_t i = index_of(value);
        if (leaves.size() <= 1) {
            return;
        }
        for (std::size_t k = 0; k < i; ++k) {
            bw.bit(1);
        }
        if (i + 1 < leaves.size()) {
            bw.bit(0);
        }
    }
    void emit(BitWriter& bw, bool bad_closing_bit = false) const {
        if (leaves.empty()) {
            bw.bit(0);
            return;
        }
        bw.bit(1);
        Tree low{.leaves = {}};
        Tree high{.leaves = {}};
        if (wide) {
            for (const std::uint32_t v : leaves) {
                if (std::ranges::find(low.leaves, v & 0xFFU) == low.leaves.end()) {
                    low.leaves.push_back(v & 0xFFU);
                }
                if (std::ranges::find(high.leaves, v >> 8U) == high.leaves.end()) {
                    high.leaves.push_back(v >> 8U);
                }
            }
            low.emit(bw);
            high.emit(bw);
            for (const std::uint16_t e : escape) {
                bw.bits(e, 16);
            }
        }
        const auto leaf = [&](std::uint32_t v) {
            bw.bit(0);
            if (wide) {
                low.code(bw, v & 0xFFU);
                high.code(bw, v >> 8U);
            } else {
                bw.bits(v, 8);
            }
        };
        for (std::size_t i = 0; i + 1 < leaves.size(); ++i) {
            bw.bit(1);
            leaf(leaves[i]);
        }
        leaf(leaves.back());
        bw.bit(bad_closing_bit ? 1 : 0);
    }
};

// The four trees every file declares, with a one-leaf default each.
struct Trees {
    Tree mmap{.leaves = {0}, .wide = true};
    Tree mclr{.leaves = {0}, .wide = true};
    Tree full{.leaves = {0}, .wide = true};
    Tree type{.leaves = {0}, .wide = true};
};

// The packed tree block of the header; `bad_closing_bit` damages it on purpose.
inline std::vector<std::uint8_t> tree_block(const Trees& t, bool bad_closing_bit = false) {
    BitWriter bw;
    for (const Tree* tree : {&t.mmap, &t.mclr, &t.full, &t.type}) {
        tree->emit(bw, bad_closing_bit);
    }
    std::vector<std::uint8_t> bytes = bw.bytes();
    while (bytes.size() % 4 != 0) {
        bytes.push_back(0);
    }
    return bytes;
}

// Type descriptor: block type 0 mono, 1 full, 2 void, 3 solid; run length index (0 = one block); extra byte.
constexpr std::uint32_t descriptor(std::uint32_t type, std::uint32_t run_index, std::uint32_t extra = 0) {
    return type | (run_index << 2U) | (extra << 8U);
}

// Audio chunk of one frame (length field included). Compressed 8-bit: samples are channel-interleaved.
inline std::vector<std::uint8_t> audio_chunk(bool stereo, const std::vector<std::uint8_t>& samples,
                                             bool wide_flag = false) {
    const std::size_t nt = stereo ? 2 : 1;
    BitWriter bw;
    bw.bit(1);
    bw.bit(stereo ? 1 : 0);
    bw.bit(wide_flag ? 1 : 0);
    std::vector<Tree> trees(nt);
    std::array<std::uint32_t, 2> prev{};
    std::vector<std::uint32_t> deltas(samples.size());
    for (std::size_t i = 0; i < samples.size(); ++i) {
        const std::size_t c = i % nt;
        if (i < nt) {
            prev[c] = samples[i];
            deltas[i] = 0;
            continue;
        }
        deltas[i] = (samples[i] - prev[c]) & 0xFFU;
        prev[c] = samples[i];
        if (std::ranges::find(trees[c].leaves, deltas[i]) == trees[c].leaves.end()) {
            trees[c].leaves.push_back(deltas[i]);
        }
    }
    for (auto& t : trees) {
        if (t.leaves.empty()) {
            t.leaves.push_back(0);
        }
        t.emit(bw);
    }
    for (std::size_t c = nt; c-- > 0;) {
        bw.bits(c < samples.size() ? samples[c] : 0U, 8);
    }
    for (std::size_t i = nt; i < samples.size(); ++i) {
        trees[i % nt].code(bw, deltas[i]);
    }
    std::vector<std::uint8_t> out(8);
    const auto put32 = [&](std::size_t at, std::uint32_t v) {
        for (std::size_t k = 0; k < 4; ++k) {
            out[at + k] = static_cast<std::uint8_t>(v >> (8 * k));
        }
    };
    out.insert(out.end(), bw.bytes().begin(), bw.bytes().end());
    put32(0, static_cast<std::uint32_t>(out.size()));
    put32(4, static_cast<std::uint32_t>(samples.size()));
    return out;
}

// One frame: optional palette record and audio chunks; the rest of the frame is the video data.
struct FrameSpec {
    std::vector<std::uint8_t> palette{};             // record without the length byte; empty = no palette record
    std::vector<std::vector<std::uint8_t>> audio{};  // chunks including their length field, tracks 0..
    std::vector<std::uint8_t> video{};
};

// The header fields and the frames of a whole file.
struct FileSpec {
    std::uint32_t width = 8;
    std::uint32_t height = 8;
    std::int32_t rate = -7692;
    std::uint32_t flags = 0;
    std::array<std::uint32_t, 7> audio_rate{};  // header words (flags and rate), 0 = no track
    Trees trees{};
    std::vector<FrameSpec> frames{};
    char signature[5] = {'S', 'M', 'K', '2', 0};
};

// Serialises a file as the player expects it.
inline std::vector<std::uint8_t> build(const FileSpec& f) {
    std::vector<std::uint8_t> out;
    const auto put32 = [&](std::uint32_t v) {
        for (std::size_t k = 0; k < 4; ++k) {
            out.push_back(static_cast<std::uint8_t>(v >> (8 * k)));
        }
    };
    const std::vector<std::uint8_t> tb = tree_block(f.trees);
    std::vector<std::vector<std::uint8_t>> chunks;
    std::vector<std::uint8_t> types;
    for (const FrameSpec& fr : f.frames) {
        std::vector<std::uint8_t> c;
        std::uint8_t type = 0;
        if (!fr.palette.empty()) {
            std::vector<std::uint8_t> rec{0};
            rec.insert(rec.end(), fr.palette.begin(), fr.palette.end());
            while (rec.size() % 4 != 0) {
                rec.push_back(0);
            }
            rec[0] = static_cast<std::uint8_t>(rec.size() / 4);
            c.insert(c.end(), rec.begin(), rec.end());
            type |= 1U;
        }
        for (std::size_t t = 0; t < fr.audio.size(); ++t) {
            if (!fr.audio[t].empty()) {
                c.insert(c.end(), fr.audio[t].begin(), fr.audio[t].end());
                type = static_cast<std::uint8_t>(type | (2U << t));
            }
        }
        c.insert(c.end(), fr.video.begin(), fr.video.end());
        while (c.size() % 4 != 0) {
            c.push_back(0);
        }
        chunks.push_back(std::move(c));
        types.push_back(type);
    }
    out.insert(out.end(), f.signature, f.signature + 4);
    put32(f.width);
    put32(f.height);
    put32(static_cast<std::uint32_t>(f.frames.size()));
    put32(static_cast<std::uint32_t>(f.rate));
    put32(f.flags);
    for (int i = 0; i < 7; ++i) {
        put32(i == 0 ? 65536U : 0U);  // largest unpacked audio buffer
    }
    put32(static_cast<std::uint32_t>(tb.size()));
    for (int i = 0; i < 4; ++i) {
        put32(0);
    }
    for (const std::uint32_t r : f.audio_rate) {
        put32(r);
    }
    put32(0);
    for (const auto& c : chunks) {
        put32(static_cast<std::uint32_t>(c.size()));
    }
    out.insert(out.end(), types.begin(), types.end());
    out.insert(out.end(), tb.begin(), tb.end());
    for (const auto& c : chunks) {
        out.insert(out.end(), c.begin(), c.end());
    }
    return out;
}

constexpr std::uint32_t kAudioHeader8Mono = 0xC0000000U | 11025U;  // present, compressed
constexpr std::uint32_t kAudioHeader8Stereo = 0xD0000000U | 22050U;

}  // namespace openmoo2::tests::smk
