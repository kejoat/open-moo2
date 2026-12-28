// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Own music and sounds that are OGG (#2123, sound_decoder.hpp). The pages of the file are read here, strictly from the
// first to the last: one stream, no gap, every check sum right. The packets in them go to the makers' reader behind its
// own door (vorbis_reader.h). Notes and pictures are stepped over and never reach it.
#include <algorithm>
#include <array>
#include <cmath>
#include <format>

#include "gfx_internal.hpp"
#include "own_sound_internal.hpp"
#include "vorbis_reader.h"

namespace openmoo2::formats::detail {
namespace {

constexpr std::string_view kPage = "OggS";
constexpr std::size_t kPageHead = 27;
constexpr std::uint8_t kGoesOn = 1, kFirst = 2, kLast = 4;  // what a page says about itself
constexpr std::size_t kFormBytes = 30;                      // the first packet
constexpr std::size_t kMostSetup = 64 * 1024;               // the third one; ordinary ones have 5 KB
constexpr std::size_t kMostPacket = 64 * 1024;              // of sound; ordinary ones have 1 KB
constexpr int kMostWithout = 16;                            // pages or packets in a row that bring nothing
constexpr std::uint16_t kBitsAsWav = 16;                    // an OGG file has none: what a WAV file of it would have

Unexpected<SoundProblem> damaged(const ByteSource& file) {
    return refuse_sound(file, SoundFault::cut_off, "the file is damaged: parts are missing or do not fit together",
                        "die Datei ist beschädigt: Teile fehlen oder passen nicht zusammen");
}
Unexpected<SoundProblem> ends_early(const ByteSource& file) {
    return refuse_sound(file, SoundFault::cut_off, "the file ends too early", "die Datei endet zu früh");
}
Unexpected<SoundProblem> several(const ByteSource& file) {
    return refuse_sound(file, SoundFault::unsupported,
                        "there is more than one piece in the file; save each one as a file of its own",
                        "in der Datei ist mehr als ein Stück; speichere jedes als eigene Datei");
}

// The check sum of a page; its own four bytes count as zeros.
std::uint32_t page_sum(std::span<const std::uint8_t> page) noexcept {
    static constexpr auto kTable = [] {
        std::array<std::uint32_t, 256> t{};
        for (std::uint32_t i = 0; i < t.size(); ++i) {
            std::uint32_t r = i << 24;
            for (int bit = 0; bit < 8; ++bit) {
                r = (r << 1) ^ ((r >> 31) != 0 ? 0x04C11DB7U : 0U);
            }
            t[i] = r;
        }
        return t;
    }();
    std::uint32_t sum = 0;
    for (std::size_t i = 0; i < page.size(); ++i) {
        const std::uint8_t b = i >= 22 && i < 26 ? std::uint8_t{0} : page[i];
        sum = (sum << 8) ^ kTable[(sum >> 24) ^ b];
    }
    return sum;
}

struct Packet {
    std::vector<std::uint8_t> bytes{};
    std::int64_t position = -1;  // of the page, when it is the last one that ends there
    bool last = false;           // of the stream
};

// The packets of a file with one stream, one after the other.
class Packets {
public:
    explicit Packets(const ByteSource& file) : file_(file) {}

    // False = there are no more, and the stream has ended as it should. `most`: bytes a packet may have.
    Expected<bool, SoundProblem> next(Packet& out, std::size_t most) {
        out.bytes.clear();
        int empty = 0;  // pages without anything on them: a few may be there, and no step reads thousands of them
        for (bool begun = false;;) {
            if (piece_ == pieces()) {
                if (ended_) {
                    std::array<std::uint8_t, kPage.size()> behind{};
                    if (begun) {
                        return damaged(file_);
                    }
                    if (at_ + behind.size() <= file_.size() && !file_.read(at_, behind) && begins(behind, kPage)) {
                        return several(file_);
                    }
                    return false;
                }
                if (auto problem = read_page(begun)) {
                    return std::move(*problem);
                }
                if (pieces() == 0 && ++empty > kMostWithout) {
                    return damaged(file_);
                }
                continue;
            }
            const std::size_t size = page_[kPageHead + piece_++];
            if (out.bytes.size() + size > most) {
                return most == kLatestSound ? sound_too_late(file_, at_) : damaged(file_);
            }
            const auto from = page_.begin() + static_cast<std::ptrdiff_t>(body_);
            out.bytes.insert(out.bytes.end(), from, from + static_cast<std::ptrdiff_t>(size));
            body_ += size;
            begun = true;
            if (size < 255) {  // a full piece means that the packet goes on
                const bool last_here = piece_ > last_end_;
                out.position = last_here ? position_ : -1;
                out.last = last_here && ended_;
                return true;
            }
        }
    }
    [[nodiscard]] std::uint64_t at() const noexcept { return at_; }  // behind the page that is read

private:
    [[nodiscard]] std::size_t pieces() const noexcept { return page_.empty() ? 0 : page_[kPageHead - 1]; }

    std::optional<Unexpected<SoundProblem>> read_page(bool packet_begun) {
        const bool first = page_.empty();
        std::array<std::uint8_t, kPageHead> head{};
        if (at_ > file_.size() || file_.size() - at_ < head.size()) {
            return ends_early(file_);
        }
        if (const auto error = file_.read(at_, head)) {
            return unread_sound(file_, *error);
        }
        const std::uint8_t says = head[5];
        if (!begins(head, kPage) || head[4] != 0 || (says & ~(kGoesOn | kFirst | kLast)) != 0) {
            return damaged(file_);
        }
        const std::uint32_t stream = u32_at(head, 14), number = u32_at(head, 18);
        if (!first && ((says & kFirst) != 0 || stream != stream_)) {
            return several(file_);
        }
        if (first != ((says & kFirst) != 0) || packet_begun != ((says & kGoesOn) != 0) ||
            (!first && number != number_ + 1)) {
            return damaged(file_);
        }
        const std::size_t count = head[kPageHead - 1];
        std::array<std::uint8_t, 255> sizes{};
        if (file_.size() - at_ - head.size() < count) {
            return ends_early(file_);
        }
        if (const auto error = file_.read(at_ + head.size(), std::span{sizes}.first(count))) {
            return unread_sound(file_, *error);
        }
        std::size_t all = head.size() + count;
        last_end_ = 0;
        for (std::size_t i = 0; i < count; ++i) {
            all += sizes[i];
            last_end_ = sizes[i] < 255 ? i : last_end_;
        }
        if (file_.size() - at_ < all) {
            return ends_early(file_);
        }
        page_.resize(all);
        if (const auto error = file_.read(at_, page_)) {
            return unread_sound(file_, *error);
        }
        // The sizes must be those of a moment ago, for they say where the packets lie: the file may be changing.
        const std::span<const std::uint8_t> whole{page_};
        if (!std::ranges::equal(whole.first(head.size()), head) ||
            !std::ranges::equal(whole.subspan(head.size(), count), std::span{sizes}.first(count)) ||
            page_sum(page_) != u32_at(page_, 22)) {
            return damaged(file_);
        }
        at_ += all;
        stream_ = stream;
        number_ = number;
        position_ = static_cast<std::int64_t>(u32_at(head, 6) | std::uint64_t{u32_at(head, 10)} << 32);
        ended_ = (says & kLast) != 0;
        piece_ = 0;
        body_ = head.size() + count;
        return std::nullopt;
    }

    const ByteSource& file_;
    std::uint64_t at_ = 0;              // of the next page
    std::vector<std::uint8_t> page_{};  // the one that is read, whole
    std::size_t piece_ = 0;             // of it: the next one, and where that begins
    std::size_t body_ = 0;
    std::size_t last_end_ = 0;  // the last piece that ends a packet
    std::uint32_t stream_ = 0, number_ = 0;
    std::int64_t position_ = -1;
    bool ended_ = false;
};

// What other programs put into a file of this kind.
std::string_view kind_of(std::span<const std::uint8_t> packet) {
    constexpr std::array<std::pair<std::string_view, std::string_view>, 6> kKinds{{{"OpusHead", "Opus"},
                                                                                   {"Speex   ", "Speex"},
                                                                                   {"\x7F"
                                                                                    "FLAC",
                                                                                    "FLAC"},
                                                                                   {"\x80theora", "video"},
                                                                                   {"\x01video", "video"},
                                                                                   {"fishead", "video"}}};
    for (const auto& [mark, name] : kKinds) {
        if (begins(packet, mark)) {
            return name;
        }
    }
    return {};
}

// The first packet: what the sound is.
Expected<SoundShape, SoundProblem> read_form(const ByteSource& file, std::span<const std::uint8_t> packet) {
    if (!begins(packet, "\x01vorbis")) {
        const std::string_view kind = kind_of(packet);
        const std::string inside = kind.empty() ? std::string{} : std::format(" ({})", kind);
        return refuse_sound(file, SoundFault::other_kind,
                            std::format("an OGG file with something else in it than Vorbis{}; save the sound as OGG "
                                        "Vorbis, FLAC or WAV",
                                        inside),
                            std::format("eine OGG-Datei, in der etwas anderes als Vorbis ist{}; speichere den Ton als "
                                        "OGG Vorbis, FLAC oder WAV",
                                        inside));
    }
    if (packet.size() != kFormBytes || u32_at(packet, 7) != 0) {
        return damaged(file);
    }
    SoundShape out{.kind = SoundKind::ogg, .rate = u32_at(packet, 12), .channels = packet[11], .bits = kBitsAsWav};
    if (out.channels < 1 || out.channels > 2 || out.rate < kLowestSoundRate || out.rate > kHighestSoundRate) {
        return refuse_sound(
            file, SoundFault::unsupported,
            std::format("the file has another form ({} channels, {} Hz); save it with one or two channels, {} to {} Hz",
                        out.channels, out.rate, kLowestSoundRate, kHighestSoundRate),
            std::format("die Datei hat eine andere Form ({} Kanäle, {} Hz); speichere sie mit einem oder zwei Kanälen, "
                        "{} bis {} Hz",
                        out.channels, out.rate, kLowestSoundRate, kHighestSoundRate));
    }
    return out;
}

// The three packets before the sound; the second one, the notes, is left out.
struct Head {
    SoundShape shape{};
    std::vector<std::uint8_t> form{}, setup{};
};
Expected<Head, SoundProblem> read_head(const ByteSource& file, Packets& packets) {
    Head out;
    Packet packet;
    for (int n = 0; n < 3; ++n) {
        const auto there =
            packets.next(packet, n == 1 ? std::size_t{kLatestSound} : kMostSetup);  // notes hold pictures
        if (!there) {
            return Unexpected<SoundProblem>{there.error()};
        }
        if (!*there || packet.last) {
            return ends_early(file);
        }
        if (n == 0) {
            const auto shape = read_form(file, packet.bytes);
            if (!shape) {
                return Unexpected<SoundProblem>{shape.error()};
            }
            out.shape = *shape;
            out.form = packet.bytes;
        } else if (!begins(packet.bytes, n == 1 ? "\x03vorbis" : "\x05vorbis")) {
            return damaged(file);
        }
        if (packets.at() > kLatestSound) {
            return sound_too_late(file, packets.at());
        }
    }
    out.setup = std::move(packet.bytes);
    out.shape.data_at = packets.at();
    return out;
}

// The samples through the makers' reader.
class OggDecoder final : public SoundDecoder {
public:
    OggDecoder(std::shared_ptr<const ByteSource> file, const SoundShape& shape, bool music)
        : SoundDecoder(std::move(file), shape, music), packets_(this->file()) {}

protected:
    Expected<std::size_t, SoundProblem> decode(std::vector<float>& out) override {
        if (!problem_ && !reader_) {
            begin();
        }
        for (int without = 0; !problem_; ++without) {
            if (without == kMostWithout) {
                problem_ = damaged(file()).error;
                break;
            }
            const auto there = packets_.next(packet_, kMostPacket);
            if (!there) {
                problem_ = there.error();
                break;
            }
            if (!*there) {
                return std::size_t{0};
            }
            if (packet_.bytes.empty()) {
                continue;  // allowed, and nothing is in it
            }
            count_begun();
            if (openmoo2_vorbis_packet(reader_.get(), packet_.bytes.data(), packet_.bytes.size(), packet_.position,
                                       packet_.last ? 1 : 0) != OPENMOO2_VORBIS_OK) {
                problem_ = damaged(file()).error;
                break;
            }
            const float* const* samples = nullptr;
            const std::size_t frames = openmoo2_vorbis_samples(reader_.get(), &samples);
            const std::size_t channels = shape().channels, before = out.size();
            out.resize(before + frames * channels);
            for (std::size_t c = 0; c < channels; ++c) {
                for (std::size_t n = 0; n < frames; ++n) {
                    const float sample = samples[c][n];  // may go a little beyond full, or be no number at all
                    out[before + n * channels + c] = std::isnan(sample) ? 0.0F : std::clamp(sample, -1.0F, 1.0F);
                }
            }
            if (frames != 0) {
                return frames;
            }
        }
        return Unexpected<SoundProblem>{*problem_};
    }

private:
    // The head once more, for the file may have changed since; then the reader with its tables.
    void begin() {
        const auto head = read_head(file(), packets_);
        if (!head) {
            problem_ = head.error();
            return;
        }
        if (head->shape.rate != shape().rate || head->shape.channels != shape().channels) {
            problem_ = damaged(file()).error;
            return;
        }
        reader_.reset(openmoo2_vorbis_new());
        const int answer = reader_ ? openmoo2_vorbis_begin(reader_.get(), head->form.data(), head->form.size(),
                                                           head->setup.data(), head->setup.size())
                                   : OPENMOO2_VORBIS_TOO_LARGE;
        if (answer == OPENMOO2_VORBIS_TOO_LARGE) {
            problem_ = refuse_sound(file(), SoundFault::unsupported,
                                    "the file asks for more memory than music needs; save the sound anew",
                                    "die Datei verlangt mehr Speicher, als Musik braucht; speichere den Ton neu")
                           .error;
        } else if (answer != OPENMOO2_VORBIS_OK) {
            problem_ = damaged(file()).error;
        }
    }

    struct Delete {
        void operator()(openmoo2_vorbis* r) const noexcept { openmoo2_vorbis_delete(r); }
    };
    Packets packets_;
    Packet packet_{};
    std::unique_ptr<openmoo2_vorbis, Delete> reader_{};
    std::optional<SoundProblem> problem_{};
};

}  // namespace

Expected<SoundShape, SoundProblem> read_ogg_shape(const ByteSource& file) {
    Packets packets(file);
    const auto head = read_head(file, packets);
    if (!head) {
        return Unexpected<SoundProblem>{head.error()};
    }
    return head->shape;
}

std::unique_ptr<SoundDecoder> ogg_decoder(std::shared_ptr<const ByteSource> file, const SoundShape& shape, bool music) {
    return std::make_unique<OggDecoder>(std::move(file), shape, music);
}

}  // namespace openmoo2::formats::detail
