// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Own music and sounds that are FLAC (#2091, sound_decoder.hpp): the look at the head is our own, the samples come from
// libFLAC. The library gets the 34 bytes that say how the sound is packed and then the sound itself: pictures, notes
// and marks for jumps are stepped over here and never reach it. It is told of no way to jump and reads forward only.
#include <FLAC/stream_decoder.h>
extern "C" {
#include <protected/stream_decoder.h>  // the state, to end the work of the library
}

#include <algorithm>
#include <array>
#include <format>

#include "own_sound_internal.hpp"

namespace openmoo2::formats::detail {
namespace {

constexpr std::string_view kMark = "fLaC";
constexpr std::uint32_t kFormBytes = 34;  // STREAMINFO, always the first part
constexpr std::size_t kMostParts = 1000;  // each costs a look into the file
constexpr std::uint32_t kFewestBits = 8, kMostBits = 24;
constexpr std::uint8_t kLastPart = 0x80;  // in the first byte of a part

struct Head {
    SoundShape shape{};
    std::array<std::uint8_t, kFormBytes> form{};
};

std::uint64_t big_endian(std::span<const std::uint8_t> bytes) noexcept {
    std::uint64_t out = 0;
    for (const std::uint8_t b : bytes) {
        out = out << 8 | b;
    }
    return out;
}

Unexpected<SoundProblem> damaged(const ByteSource& file) {
    return refuse_sound(file, SoundFault::cut_off, "the file is damaged: parts are missing or do not fit together",
                        "die Datei ist beschädigt: Teile fehlen oder passen nicht zusammen");
}

// Where the mark of the format lies: at the beginning, or behind notes as MP3 files have them.
Expected<std::uint64_t, SoundProblem> find_mark(const ByteSource& file) {
    std::array<std::uint8_t, 10> head{};
    if (file.size() < head.size()) {
        return damaged(file);
    }
    if (const auto error = file.read(0, head)) {
        return unread_sound(file, *error);
    }
    std::uint64_t at = 0;
    if (begins(head, "ID3")) {
        for (const std::uint8_t b : std::span{head}.last(4)) {  // seven bits of the size in each
            at = at << 7 | (b & 0x7FU);
        }
        constexpr std::uint8_t kHasEnd = 0x10;
        at += head.size() + ((head[5] & kHasEnd) != 0 ? head.size() : std::size_t{0});
        if (at > kLatestSound) {
            return sound_too_late(file, at);
        }
    }
    std::array<std::uint8_t, kMark.size()> mark{};
    if (at + mark.size() > file.size() || file.read(at, mark) || !begins(mark, kMark)) {
        return refuse_sound(file, SoundFault::not_a_sound, "the content is no WAV, FLAC or OGG file",
                            "der Inhalt ist keine WAV-, FLAC- oder OGG-Datei");
    }
    return at;
}

// The head without the limits of the length.
Expected<Head, SoundProblem> read_head(const ByteSource& file) {
    const auto mark = find_mark(file);
    if (!mark) {
        return Unexpected<SoundProblem>{mark.error()};
    }
    Head out;
    std::uint64_t at = *mark + kMark.size();
    bool last = false;
    for (std::size_t n = 0; !last; ++n) {
        std::array<std::uint8_t, 4> part{};
        if (n == kMostParts || at > file.size() || file.size() - at < part.size()) {
            return damaged(file);
        }
        if (const auto error = file.read(at, part)) {
            return unread_sound(file, *error);
        }
        const std::uint64_t size = big_endian(std::span{part}.subspan(1));
        at += part.size();
        last = (part[0] & kLastPart) != 0;
        const bool form = (part[0] & ~kLastPart) == 0;
        if (form != (n == 0) || (form && size != kFormBytes) || size > file.size() - at) {
            return damaged(file);
        }
        if (form) {
            if (const auto error = file.read(at, out.form)) {
                return unread_sound(file, *error);
            }
        }
        at += size;
        if (at > kLatestSound) {
            return sound_too_late(file, at);
        }
    }
    const std::uint64_t packed = big_endian(std::span{out.form}.subspan(10, 8));
    SoundShape& s = out.shape;
    s.kind = SoundKind::flac;
    s.rate = static_cast<std::uint32_t>(packed >> 44);
    s.channels = static_cast<std::uint16_t>((packed >> 41 & 7) + 1);
    s.bits = static_cast<std::uint16_t>((packed >> 36 & 31) + 1);
    s.data_at = at;
    if (s.bits < kFewestBits || s.bits > kMostBits || s.channels > 2 || s.rate < kLowestSoundRate ||
        s.rate > kHighestSoundRate) {
        return refuse_sound(
            file, SoundFault::unsupported,
            std::format(
                "the file has another form ({} bit, {} channels, {} Hz); save it as FLAC with {} to {} bit, one "
                "or two channels, {} to {} Hz",
                s.bits, s.channels, s.rate, kFewestBits, kMostBits, kLowestSoundRate, kHighestSoundRate),
            std::format("die Datei hat eine andere Form ({} Bit, {} Kanäle, {} Hz); speichere sie als FLAC mit {} bis "
                        "{} Bit, einem oder zwei Kanälen, {} bis {} Hz",
                        s.bits, s.channels, s.rate, kFewestBits, kMostBits, kLowestSoundRate, kHighestSoundRate));
    }
    s.data_bytes = (packed & 0xF'FFFF'FFFFULL) * s.frame_bytes();
    return out;
}

// The samples through libFLAC. It calls the functions below; none of them lets an exception out, for C code cannot
// pass one on.
class FlacDecoder final : public SoundDecoder {
public:
    FlacDecoder(std::shared_ptr<const ByteSource> file, const SoundShape& shape, bool music)
        : SoundDecoder(std::move(file), shape, music) {}
    ~FlacDecoder() override {
        if (library_ != nullptr) {
            FLAC__stream_decoder_delete(library_);
        }
    }
    FlacDecoder(const FlacDecoder&) = delete;
    FlacDecoder& operator=(const FlacDecoder&) = delete;

protected:
    Expected<std::size_t, SoundProblem> decode(std::vector<float>& out) override {
        if (!problem_ && library_ == nullptr) {
            begin();
        }
        piece_frames_ = 0;
        while (!problem_ && piece_frames_ == 0) {
            const bool went_on = FLAC__stream_decoder_process_single(library_) != 0;
            const auto state = FLAC__stream_decoder_get_state(library_);
            if (problem_) {
                break;
            }
            if (state == FLAC__STREAM_DECODER_END_OF_STREAM) {
                // The library says nothing about a block that is only begun: the last whole one must end with the file.
                if (after_block_ == given()) {
                    return std::size_t{0};
                }
                problem_ = damaged(file()).error;
                break;
            }
            if (!went_on || state == FLAC__STREAM_DECODER_ABORTED) {  // no memory, or a state that cannot be
                problem_ = damaged(file()).error;
            }
        }
        if (problem_) {
            return Unexpected<SoundProblem>{*problem_};
        }
        static_cast<void>(FLAC__stream_decoder_get_decode_position(library_, &after_block_));
        out.insert(out.end(), piece_.begin(),
                   piece_.begin() + static_cast<std::ptrdiff_t>(piece_frames_ * shape().channels));
        return piece_frames_;
    }

private:
    // The head once more, for the file may have changed since; then the library.
    void begin() {
        const auto head = read_head(file());
        if (!head) {
            problem_ = head.error();
            return;
        }
        const SoundShape &now = head->shape, &then = shape();
        if (now.rate != then.rate || now.channels != then.channels || now.bits != then.bits ||
            now.data_at != then.data_at) {
            problem_ = damaged(file()).error;
            return;
        }
        std::ranges::copy(kMark, head_.begin());
        head_[kMark.size()] = kLastPart;
        head_[kMark.size() + 3] = static_cast<std::uint8_t>(kFormBytes);
        std::ranges::copy(head->form, head_.begin() + kMark.size() + 4);
        at_ = then.data_at;
        piece_.resize(std::size_t{FLAC__MAX_BLOCK_SIZE} * then.channels);
        library_ = FLAC__stream_decoder_new();
        if (library_ == nullptr ||
            FLAC__stream_decoder_init_stream(library_, read, nullptr, tell, nullptr, nullptr, write, nullptr, fail,
                                             this) != FLAC__STREAM_DECODER_INIT_STATUS_OK) {
            problem_ = SoundProblem{.fault = SoundFault::unreadable,
                                    .en = "there is no memory for reading it",
                                    .de = "zum Lesen fehlt Speicher"};
        }
    }

    // Bytes for the library: our head, then the file from the sound on. After a problem nothing: it would look through
    // all the rest for something it knows.
    static FLAC__StreamDecoderReadStatus read(const FLAC__StreamDecoder* /*library*/, FLAC__byte* out,
                                              std::size_t* count, void* self) noexcept {
        auto& me = *static_cast<FlacDecoder*>(self);
        try {
            const std::span<std::uint8_t> room{out, *count};
            *count = 0;
            if (me.problem_) {
                return FLAC__STREAM_DECODER_READ_STATUS_ABORT;
            }
            if (me.head_given_ < me.head_.size()) {
                const std::size_t n = std::min(room.size(), me.head_.size() - me.head_given_);
                std::ranges::copy(std::span{me.head_}.subspan(me.head_given_, n), room.begin());
                me.head_given_ += n;
                *count = n;
                return FLAC__STREAM_DECODER_READ_STATUS_CONTINUE;
            }
            const std::uint64_t left = me.file().size() - std::min(me.at_, me.file().size());
            const auto n = static_cast<std::size_t>(std::min<std::uint64_t>(left, room.size()));
            if (n == 0) {
                return FLAC__STREAM_DECODER_READ_STATUS_END_OF_STREAM;
            }
            if (const auto error = me.file().read(me.at_, room.first(n))) {
                me.problem_ = unread_sound(me.file(), *error).error;
                return FLAC__STREAM_DECODER_READ_STATUS_ABORT;
            }
            me.at_ += n;
            *count = n;
            return FLAC__STREAM_DECODER_READ_STATUS_CONTINUE;
        } catch (...) {  // no memory for a sentence
            *count = 0;
            me.problem_.emplace();
            return FLAC__STREAM_DECODER_READ_STATUS_ABORT;
        }
    }

    // How many bytes the library has got; it has not used the last ones of them yet.
    [[nodiscard]] FLAC__uint64 given() const noexcept { return head_given_ + (at_ - shape().data_at); }
    // Whether the block has the channels of the file, looked at before it is worked out. `behind_sync`: so many of the
    // given bytes were used, the two marks of the block are the last ones.
    [[nodiscard]] bool fits(FLAC__uint64 behind_sync) const noexcept {
        constexpr unsigned kLeftSide = 8, kMidSide = 10;  // how two channels can be packed together
        std::array<std::uint8_t, 2> form{};
        try {
            if (behind_sync < head_.size() ||
                file().read(shape().data_at + (behind_sync - head_.size()), form).has_value()) {
                return true;  // the file ends here, which the library sees itself
            }
        } catch (...) {
            return false;
        }
        const unsigned channels = form[1] >> 4U;
        return channels + 1 == shape().channels ||
               (shape().channels == 2 && channels >= kLeftSide && channels <= kMidSide);
    }
    // The library asks this whenever it begins a block. After a fault it would go on with what it still holds, so here
    // its work ends.
    static FLAC__StreamDecoderTellStatus tell(const FLAC__StreamDecoder* library, FLAC__uint64* bytes,
                                              void* self) noexcept {
        auto& me = *static_cast<FlacDecoder*>(self);
        if (library->protected_->state == FLAC__STREAM_DECODER_READ_FRAME) {
            me.count_begun();
            if (!me.problem_ && !me.fits(me.given() - FLAC__stream_decoder_get_input_bytes_unconsumed(library))) {
                fail(library, FLAC__STREAM_DECODER_ERROR_STATUS_BAD_HEADER, self);
            }
            if (me.problem_) {
                library->protected_->state = FLAC__STREAM_DECODER_ABORTED;
            }
        }
        *bytes = me.given();
        return FLAC__STREAM_DECODER_TELL_STATUS_OK;
    }

    // A block of samples from the library.
    static FLAC__StreamDecoderWriteStatus write(const FLAC__StreamDecoder* /*library*/, const FLAC__Frame* frame,
                                                const FLAC__int32* const* samples, void* self) noexcept {
        auto& me = *static_cast<FlacDecoder*>(self);
        const FLAC__FrameHeader& h = frame->header;
        const std::size_t channels = me.shape().channels;
        if (me.problem_) {
            return FLAC__STREAM_DECODER_WRITE_STATUS_ABORT;
        }
        if (h.channels != channels || h.bits_per_sample != me.shape().bits || h.sample_rate != me.shape().rate ||
            (me.piece_frames_ + h.blocksize) * channels > me.piece_.size()) {
            fail(nullptr, FLAC__STREAM_DECODER_ERROR_STATUS_BAD_HEADER, self);
            return FLAC__STREAM_DECODER_WRITE_STATUS_ABORT;
        }
        const float full = static_cast<float>(1U << (h.bits_per_sample - 1));
        for (std::size_t c = 0; c < channels; ++c) {
            const std::span<const FLAC__int32> from{samples[c], h.blocksize};
            std::size_t to = me.piece_frames_ * channels + c;
            for (const FLAC__int32 sample : from) {
                me.piece_[to] = static_cast<float>(sample) / full;
                to += channels;
            }
        }
        me.piece_frames_ += h.blocksize;
        return FLAC__STREAM_DECODER_WRITE_STATUS_CONTINUE;
    }

    // The library has found a fault. It would go on with silence in its place; a damaged file is not played at all.
    static void fail(const FLAC__StreamDecoder* /*library*/, FLAC__StreamDecoderErrorStatus /*status*/,
                     void* self) noexcept {
        auto& me = *static_cast<FlacDecoder*>(self);
        if (me.problem_) {
            return;
        }
        try {
            me.problem_ = damaged(me.file()).error;
        } catch (...) {
            me.problem_.emplace();
        }
    }

    FLAC__StreamDecoder* library_ = nullptr;
    std::array<std::uint8_t, kMark.size() + 4 + kFormBytes> head_{};
    std::size_t head_given_ = 0;
    std::uint64_t at_ = 0;        // of the file: what the library gets next
    std::vector<float> piece_{};  // room for the largest block there is
    std::size_t piece_frames_ = 0;
    FLAC__uint64 after_block_ = kMark.size() + 4 + kFormBytes;  // of the given bytes: used when the last one came out
    std::optional<SoundProblem> problem_{};
};

}  // namespace

Expected<SoundShape, SoundProblem> read_flac_shape(const ByteSource& file, bool music) {
    const auto head = read_head(file);
    if (!head) {
        return Unexpected<SoundProblem>{head.error()};
    }
    if (head->shape.frames() != 0) {  // else the end of the file tells
        if (auto wrong = wrong_length(file, head->shape.frames(), head->shape.rate, music)) {
            return std::move(*wrong);
        }
    }
    return head->shape;
}

std::unique_ptr<SoundDecoder> flac_decoder(std::shared_ptr<const ByteSource> file, const SoundShape& shape,
                                           bool music) {
    return std::make_unique<FlacDecoder>(std::move(file), shape, music);
}

}  // namespace openmoo2::formats::detail
