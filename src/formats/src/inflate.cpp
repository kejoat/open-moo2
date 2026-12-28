// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Deflate data to bytes.
#include "openmoo2/formats/inflate.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <limits>
#include <utility>

namespace openmoo2::formats {
namespace {

// Canonical Huffman decoding after the well-known "puff" scheme.
constexpr int kMaxBits = 15;
constexpr int kMaxLitCodes = 286;
constexpr int kMaxDistCodes = 30;

struct Huffman {
    std::array<std::uint16_t, kMaxBits + 1> count{};  // codes of each length
    std::array<std::uint16_t, 288> symbol{};          // symbols ordered by code
};

}  // namespace

// Inflates one deflate stream up to the declared size. It can stop between two symbols and go on later.
class Inflater {
public:
    Inflater(std::span<const std::uint8_t> in, std::uint64_t limit) : in_(in), limit_(limit) {}
    Inflater(StepInflater::More more, std::uint64_t limit) : more_(std::move(more)), limit_(limit) {}

    // To the end, or until there are so many bytes. False with error() when the data is damaged.
    // At most so many blocks: a stream can hold a great many that are empty.
    bool run(std::uint64_t enough = std::numeric_limits<std::uint64_t>::max(),
             std::size_t blocks = std::numeric_limits<std::size_t>::max()) {
        enough_ = enough;
        const std::size_t before = blocks_;
        while (!bad_ && !ended_ && (inside_ || (out_.size() < enough_ && blocks_ - before < blocks))) {
            if (inside_) {
                codes();
                if (inside_) {
                    break;  // enough for now, in the middle of a block
                }
            } else {
                block();
            }
            ended_ = !bad_ && !inside_ && last_;
        }
        return !bad_;
    }
    [[nodiscard]] bool ended() const noexcept { return ended_; }
    std::vector<std::uint8_t>& output() noexcept { return out_; }
    [[nodiscard]] const std::string& error() const noexcept { return err_; }

private:
    void fail_at(std::string what) {
        if (!bad_) {
            bad_ = true;
            err_ = std::format("{} (input byte {}, {} bytes written)", what, before_ + pos_, out_.size());
        }
    }

    // The next block: a stored one whole, of the others the codes.
    void block() {
        if (blocks_ > kFreeInflateBlocks + (out_.size() / kLeastInflateBlockBytes)) {
            fail_at(std::format("{} blocks, no packer makes so many", blocks_));
            return;
        }
        ++blocks_;
        last_ = bits(1) != 0;
        const unsigned type = bits(2);
        if (bad_) {
            return;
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
    }

    // Whether there is a further byte of input; gets the next piece of it.
    bool has_byte() {
        if (pos_ < in_.size()) {
            return true;
        }
        if (!more_) {
            return false;
        }
        before_ += in_.size();
        in_ = more_();
        pos_ = 0;
        return !in_.empty();
    }

    unsigned bits(unsigned need) {
        std::uint32_t v = bitbuf_;
        while (bitcnt_ < need) {
            if (!has_byte()) {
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
        std::array<std::uint32_t, 4> head{};
        for (std::uint32_t& byte : head) {
            if (!has_byte()) {
                fail_at("stored block header is cut off");
                return;
            }
            byte = in_[pos_++];
        }
        const std::uint32_t len = head[0] | (head[1] << 8);
        const std::uint32_t nlen = head[2] | (head[3] << 8);
        if (len != (~nlen & 0xFFFFU)) {
            fail_at(std::format("stored block length {} does not match its complement", len));
            return;
        }
        if (out_.size() + len > limit_) {
            fail_at(std::format("the data is longer than the declared {} bytes", limit_));
            return;
        }
        for (std::size_t left = len; left > 0;) {
            if (!has_byte()) {
                fail_at(std::format("stored block of {} bytes is cut off", len));
                return;
            }
            const std::size_t n = std::min(left, in_.size() - pos_);
            out_.insert(out_.end(), in_.begin() + static_cast<std::ptrdiff_t>(pos_),
                        in_.begin() + static_cast<std::ptrdiff_t>(pos_ + n));
            pos_ += n;
            left -= n;
        }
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
            if (bad_) {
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

    // The symbols of the block with the codes lit_ and dist_.
    void codes() {
        inside_ = true;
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
        while (out_.size() < enough_) {
            int sym = decode(lit_);
            if (bad_) {
                return;
            }
            if (sym < 256) {
                put(static_cast<std::uint8_t>(sym));
                if (bad_) {
                    return;
                }
            } else if (sym == 256) {
                inside_ = false;
                return;
            } else {
                sym -= 257;
                if (sym >= 29) {
                    fail_at("invalid length symbol");
                    return;
                }
                const auto s = static_cast<std::size_t>(sym);
                const unsigned len = kLenBase[s] + bits(kLenExtra[s]);
                const int ds = decode(dist_);
                if (bad_) {
                    return;
                }
                if (ds >= kMaxDistCodes) {
                    fail_at("invalid distance symbol");
                    return;
                }
                const auto d = static_cast<std::size_t>(ds);
                const std::size_t distance = kDistBase[d] + bits(kDistExtra[d]);
                if (bad_) {
                    return;
                }
                if (distance > out_.size()) {
                    fail_at(std::format("a back reference reaches {} bytes back but only {} were written", distance,
                                        out_.size()));
                    return;
                }
                for (unsigned i = 0; i < len; ++i) {
                    put(out_[out_.size() - distance]);
                    if (bad_) {
                        return;
                    }
                }
            }
        }
    }

    // The fixed codes are always the same, so they are built once.
    void fixed() {
        struct Codes {
            Huffman lit;
            Huffman dist;
        };
        static const Codes both = [] {
            Codes c;
            std::array<std::uint16_t, 288> l{};
            for (std::size_t i = 0; i < 288; ++i) {
                l[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
            }
            build(c.lit, l);
            std::array<std::uint16_t, kMaxDistCodes> dl{};
            dl.fill(5);
            build(c.dist, dl);
            return c;
        }();
        lit_ = both.lit;
        dist_ = both.dist;
        codes();
    }

    void dynamic() {
        static constexpr std::array<std::uint8_t, 19> kOrder{16, 17, 18, 0, 8,  7, 9,  6, 10, 5,
                                                             11, 4,  12, 3, 13, 2, 14, 1, 15};
        const unsigned nlen = bits(5) + 257;
        const unsigned ndist = bits(5) + 1;
        const unsigned ncode = bits(4) + 4;
        if (bad_) {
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
        if (bad_) {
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
            if (bad_) {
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
            if (bad_) {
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
        Huffman& lit = lit_;
        Huffman& dist = dist_;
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
        codes();
    }

    StepInflater::More more_{};
    std::span<const std::uint8_t> in_{};  // the piece at hand
    std::uint64_t before_ = 0;            // bytes of the pieces before it
    std::uint64_t limit_;
    std::uint64_t enough_ = 0;
    std::size_t pos_ = 0;
    std::size_t blocks_ = 0;
    bool last_ = false;    // the block at hand is the last one
    bool inside_ = false;  // between two symbols of a block
    bool ended_ = false;
    Huffman lit_{};
    Huffman dist_{};
    std::uint32_t bitbuf_ = 0;
    unsigned bitcnt_ = 0;
    std::vector<std::uint8_t> out_{};
    bool bad_ = false;
    std::string err_{};
};

StepInflater::StepInflater(More more, std::uint64_t limit)
    : work_(std::make_unique<Inflater>(std::move(more), limit)) {}
StepInflater::~StepInflater() = default;
bool StepInflater::reach(std::uint64_t bytes) {
    constexpr std::size_t kBlocksInStep = 256;
    return work_->run(bytes, kBlocksInStep);
}
bool StepInflater::ended() const noexcept {
    return work_->ended();
}
const std::vector<std::uint8_t>& StepInflater::output() const noexcept {
    return work_->output();
}
const std::string& StepInflater::error() const noexcept {
    return work_->error();
}

Expected<std::vector<std::uint8_t>, std::string> inflate(std::span<const std::uint8_t> data, std::uint64_t limit) {
    Inflater inflater(data, limit);
    if (!inflater.run()) {
        return Unexpected<std::string>{inflater.error()};
    }
    return std::move(inflater.output());
}

}  // namespace openmoo2::formats
