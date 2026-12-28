// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The samples and the loudness of an own sound (own_sound.hpp).
#include "openmoo2/audio/own_sound.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <exception>

#include "openmoo2/core/log.hpp"

namespace openmoo2::audio {
namespace {

constexpr float kSilenceU8 = 128.0F, kFullU8 = 128.0F, kFullS16 = 32768.0F;
constexpr std::uint64_t kUnpackStep = 64 * 1024;  // bytes, between two looks at the clock
constexpr std::uint32_t kPartsInSecond = 20;      // so 50 ms each
constexpr std::uint64_t kMeasureStep = 8192;      // frames, the same
constexpr double kQuieter = 0.1;                  // of the strongest part's power: what is below does not count
constexpr double kUsual = 0.12, kLoudest = 2.0;   // about as loud as the game's music; the most that is added
constexpr double kNothing = 1.0 / 4096.0;         // silence

float sample_u8(std::uint8_t byte) noexcept {
    return (static_cast<float>(byte) - kSilenceU8) / kFullU8;
}

}  // namespace

Expected<std::shared_ptr<const OwnSound>, formats::SoundProblem> OwnSound::open(
    std::shared_ptr<const formats::ByteSource> file, bool music) {
    const auto shape = formats::read_sound_shape(*file, music);
    if (!shape) {
        return Unexpected<formats::SoundProblem>{shape.error()};
    }
    return std::shared_ptr<const OwnSound>{new OwnSound(std::move(file), *shape, music)};
}

OwnSound::OwnSound(std::shared_ptr<const formats::ByteSource> file, const formats::SoundShape& shape, bool music)
    : file_(std::move(file)),
      packed_(std::dynamic_pointer_cast<const formats::EntrySource>(file_)),
      shape_(shape),
      music_(music),
      meter_(shape.rate, shape.channels) {}

OwnSound::State OwnSound::state() const noexcept {
    using Packed = formats::EntrySource::State;
    if (problem_ || (packed_ && packed_->state() == Packed::damaged)) {
        return State::damaged;
    }
    const bool there = loudness_ && at_ == wanted_ && (!packed_ || packed_->state() == Packed::whole);
    return there ? State::ready : State::more;
}

void OwnSound::work() const {
    if (packed_ && packed_->state() == formats::EntrySource::State::more) {
        packed_->unpack(kUnpackStep);
        return;
    }
    if (decodes()) {
        if (!loudness_) {
            measure_decoded();
            return;
        }
        if (wanted_ < at_) {
            begin_again();
        }
        if (frames_ahead() != 0 || decode_next()) {
            drop(std::min(wanted_ - at_, frames_ahead()));
        }
        return;
    }
    const std::uint64_t count = std::min(kMeasureStep, shape_.frames() - measured_);
    piece_.clear();
    if (!read(measured_, static_cast<std::size_t>(count), 1.0F, piece_)) {
        problem_ = formats::SoundProblem{.fault = formats::SoundFault::unreadable,
                                         .en = "the file cannot be read any more",
                                         .de = "die Datei lässt sich nicht mehr lesen"};
        return;
    }
    meter_.add(piece_);
    measured_ += count;
    if (measured_ == shape_.frames()) {
        loudness_ = meter_.value();
    }
}

OwnSound::State OwnSound::prepare(std::chrono::microseconds time) const {
    const auto until = std::chrono::steady_clock::now() + time;
    try {
        while (state() == State::more) {
            work();
            if (std::chrono::steady_clock::now() >= until) {
                break;
            }
        }
    } catch (const std::exception& e) {  // no memory for it
        OPENMOO2_LOG_WARN("audio", "an own sound cannot be made ready: {}", e.what());
        problem_ = formats::SoundProblem{.fault = formats::SoundFault::unreadable,
                                         .en = "there is no memory for it",
                                         .de = "der Speicher reicht dafür nicht"};
    }
    if (!problem_ && packed_ && packed_->state() == formats::EntrySource::State::damaged) {
        problem_ = formats::SoundProblem{.fault = formats::SoundFault::cut_off,
                                         .en = "damaged: it cannot be unpacked",
                                         .de = "beschädigt: Sie lässt sich nicht auspacken"};
    }
    return state();
}

double OwnSound::loudness() const {
    while (prepare(std::chrono::seconds{1}) == State::more) {
    }
    return loudness_.value_or(0.0);
}

bool OwnSound::read(std::uint64_t first, std::size_t count, float gain, std::vector<float>& out) const {
    if (first > shape_.frames() || count > shape_.frames() - first) {
        return false;
    }
    if (decodes()) {
        return read_decoded(first, count, gain, out);
    }
    bytes_.resize(count * shape_.frame_bytes());
    if (file_->read(shape_.data_at + first * shape_.frame_bytes(), bytes_)) {
        return false;
    }
    out.reserve(out.size() + count * shape_.channels);
    if (shape_.bits == 8) {
        for (const std::uint8_t b : bytes_) {
            out.push_back(sample_u8(b) * gain);
        }
        return true;
    }
    for (std::size_t i = 0; i + 1 < bytes_.size(); i += 2) {
        const auto sample = static_cast<std::int16_t>(static_cast<std::uint16_t>(bytes_[i] | (bytes_[i + 1] << 8)));
        out.push_back(static_cast<float>(sample) / kFullS16 * gain);
    }
    return true;
}

void OwnSound::measure_decoded() const {
    if (!decoder_) {
        decoder_ = formats::open_sound_decoder(file_, shape_, music_);
    }
    const std::size_t before = music_ ? 0 : ahead_.size();
    ahead_.resize(before);
    const auto got = decoder_->next(ahead_);
    if (!got) {
        problem_ = got.error();
    } else if (*got != 0) {
        meter_.add(std::span{ahead_}.subspan(before));
        return;
    } else {
        shape_.data_bytes = decoder_->frames() * shape_.frame_bytes();
        loudness_ = meter_.value();
    }
    decoder_.reset();
}

bool OwnSound::decode_next() const {
    if (!decoder_) {
        decoder_ = formats::open_sound_decoder(file_, shape_, music_);
    }
    const auto got = decoder_->next(ahead_);
    if (!got) {
        problem_ = got.error();
    } else if (*got == 0) {  // it was longer before
        problem_ = formats::SoundProblem{.fault = formats::SoundFault::cut_off,
                                         .en = "the file has changed while it was played",
                                         .de = "die Datei hat sich geändert, während sie gespielt wurde"};
    }
    return !problem_;
}

void OwnSound::begin_again() const {
    decoder_.reset();
    ahead_.clear();
    taken_ = 0;
    at_ = 0;
}

void OwnSound::drop(std::uint64_t frames) const {
    taken_ += static_cast<std::size_t>(frames) * shape_.channels;
    at_ += frames;
    if (taken_ * 2 >= ahead_.size()) {  // moved seldom, so each sample about once
        ahead_.erase(ahead_.begin(), ahead_.begin() + static_cast<std::ptrdiff_t>(taken_));
        taken_ = 0;
    }
}

void OwnSound::go_to(std::uint64_t frame) const noexcept {
    if (decodes() && music_) {
        wanted_ = shape_.frames() == 0 ? 0 : std::min(frame, shape_.frames());
    }
}

bool OwnSound::read_decoded(std::uint64_t first, std::size_t count, float gain, std::vector<float>& out) const {
    if (!loudness_ || problem_) {
        return false;
    }
    std::size_t from = static_cast<std::size_t>(first) * shape_.channels;  // of an effect, which lies there whole
    if (music_) {
        if (first < at_) {
            begin_again();
        }
        while (at_ + frames_ahead() < first + count) {
            if (!decode_next()) {
                return false;
            }
            drop(std::min(first - std::min(first, at_), frames_ahead()));
        }
        drop(first - at_);
        from = taken_;
    }
    out.reserve(out.size() + count * shape_.channels);
    for (const float sample : std::span{ahead_}.subspan(from, count * shape_.channels)) {
        out.push_back(sample * gain);
    }
    if (music_) {
        drop(count);
        wanted_ = at_;
    }
    return true;
}

LoudnessMeter::LoudnessMeter(std::uint32_t rate, std::uint32_t channels)
    : length_(std::max<std::size_t>(rate / kPartsInSecond, 1) * std::max(channels, 1U)) {}

void LoudnessMeter::add(std::span<const float> samples) {
    for (const float sample : samples) {
        sum_ += static_cast<double>(sample) * static_cast<double>(sample);
        if (++count_ == length_) {
            end_part();
        }
    }
}

void LoudnessMeter::end_part() {
    parts_.push_back({.power = sum_ / static_cast<double>(count_), .samples = count_});
    sum_ = 0.0;
    count_ = 0;
}

double LoudnessMeter::value() const {
    std::vector<Part> parts = parts_;
    if (count_ > 0) {  // the last one may be shorter
        parts.push_back({.power = sum_ / static_cast<double>(count_), .samples = count_});
    }
    if (parts.empty()) {
        return 0.0;
    }
    const double least = std::ranges::max(parts, {}, &Part::power).power * kQuieter;
    double sum = 0.0;
    std::size_t count = 0;
    for (const Part& p : parts) {
        if (p.power >= least) {
            sum += p.power * static_cast<double>(p.samples);
            count += p.samples;
        }
    }
    return std::sqrt(sum / static_cast<double>(count));
}

double loudness_u8(std::span<const std::uint8_t> samples, std::uint32_t channels, std::uint32_t rate) {
    LoudnessMeter meter(rate, channels);
    std::array<float, 1024> piece{};
    for (std::size_t at = 0; at < samples.size(); at += piece.size()) {
        const std::size_t n = std::min(piece.size(), samples.size() - at);
        std::ranges::transform(samples.subspan(at, n), piece.begin(), sample_u8);
        meter.add(std::span{piece}.first(n));
    }
    return meter.value();
}

float gain_for(double own, double wanted) noexcept {
    if (own < kNothing) {
        own = 1.0;  // silence stays silence; and if there is something loud in it all the same, it does no harm
    }
    return static_cast<float>(std::min((wanted < kNothing ? kUsual : wanted) / own, kLoudest));
}

}  // namespace openmoo2::audio
