// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The samples and the loudness of an own sound (own_sound.hpp).
#include "openmoo2/audio/own_sound.hpp"

#include <algorithm>
#include <cmath>
#include <random>

namespace openmoo2::audio {
namespace {

constexpr float kSilenceU8 = 128.0F, kFullU8 = 128.0F, kFullS16 = 32768.0F;
constexpr std::size_t kMostWindows = 300;         // of a sound that are looked at; more than the longest effect has
constexpr std::uint64_t kUnpackStep = 64 * 1024;  // bytes, between two looks at the clock
constexpr std::uint32_t kWindowsInSecond = 20;    // so 50 ms each
constexpr double kQuieter = 0.1;                  // of the strongest window's power: what is below does not count
constexpr double kUsual = 0.12, kLoudest = 2.0;   // about as loud as the game's music; the most that is added
constexpr double kNothing = 1.0 / 4096.0;         // silence

// By chance one of the first `count` numbers.
std::uint64_t any_of_first(std::uint64_t count) {
    static std::mt19937_64 numbers{std::random_device{}()};
    return count <= 1 ? 0 : std::uniform_int_distribution<std::uint64_t>{0, count - 1}(numbers);
}

float sample_u8(std::uint8_t byte) noexcept {
    return (static_cast<float>(byte) - kSilenceU8) / kFullU8;
}

}  // namespace

Expected<std::shared_ptr<const OwnSound>, formats::SoundProblem> OwnSound::open(
    std::shared_ptr<const formats::ByteSource> file, bool music) {
    const auto shape = formats::read_wav_shape(*file, music);
    if (!shape) {
        return Unexpected<formats::SoundProblem>{shape.error()};
    }
    return std::shared_ptr<const OwnSound>{new OwnSound(std::move(file), *shape)};
}

OwnSound::OwnSound(std::shared_ptr<const formats::ByteSource> file, const formats::WavShape& shape)
    : file_(std::move(file)), packed_(std::dynamic_pointer_cast<const formats::EntrySource>(file_)), shape_(shape) {}

OwnSound::State OwnSound::state() const noexcept {
    using Packed = formats::EntrySource::State;
    if (!packed_ || packed_->state() == Packed::whole) {
        return State::ready;
    }
    return packed_->state() == Packed::damaged ? State::damaged : State::more;
}

OwnSound::State OwnSound::prepare(std::chrono::microseconds time) const {
    const auto until = std::chrono::steady_clock::now() + time;
    while (state() == State::more) {
        packed_->unpack(kUnpackStep);
        if (std::chrono::steady_clock::now() >= until) {
            break;
        }
    }
    return state();
}

bool OwnSound::read(std::uint64_t first, std::size_t count, float gain, std::vector<float>& out) const {
    if (first > shape_.frames() || count > shape_.frames() - first) {
        return false;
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

double OwnSound::loudness() const {
    return audio::loudness(shape_.frames(), shape_.rate, [this](std::uint64_t first, std::size_t count) {
        std::vector<float> out;
        static_cast<void>(read(first, count, 1.0F, out));
        return out;
    });
}

double loudness(std::uint64_t frames, std::uint32_t rate,
                const std::function<std::vector<float>(std::uint64_t, std::size_t)>& read) {
    const std::uint64_t length = std::max<std::uint64_t>(rate / kWindowsInSecond, 1);
    const std::uint64_t all = (frames + length - 1) / length;
    const std::uint64_t looked_at = std::min<std::uint64_t>(all, kMostWindows);
    struct Window {
        double power = 0.0;
        std::size_t samples = 0;
    };
    std::vector<Window> windows;
    for (std::uint64_t n = 0; n < looked_at; ++n) {
        const std::uint64_t from = n * all / looked_at;
        const std::uint64_t first = (from + any_of_first((n + 1) * all / looked_at - from)) * length;
        const std::vector<float> window = read(first, static_cast<std::size_t>(std::min(length, frames - first)));
        double sum = 0.0;
        for (const float sample : window) {
            sum += static_cast<double>(sample) * static_cast<double>(sample);
        }
        if (!window.empty()) {
            windows.push_back({.power = sum / static_cast<double>(window.size()), .samples = window.size()});
        }
    }
    if (windows.empty()) {
        return 0.0;
    }
    const double least = std::ranges::max(windows, {}, &Window::power).power * kQuieter;
    double sum = 0.0;
    std::size_t count = 0;
    for (const Window& w : windows) {
        if (w.power >= least) {
            sum += w.power * static_cast<double>(w.samples);  // the last one may be shorter
            count += w.samples;
        }
    }
    return std::sqrt(sum / static_cast<double>(count));
}

double loudness_u8(std::span<const std::uint8_t> samples, std::uint32_t channels, std::uint32_t rate) {
    if (channels == 0) {
        return 0.0;
    }
    return loudness(samples.size() / channels, rate, [&](std::uint64_t first, std::size_t count) {
        std::vector<float> out;
        out.reserve(count * channels);
        for (const std::uint8_t b : samples.subspan(static_cast<std::size_t>(first) * channels, count * channels)) {
            out.push_back(sample_u8(b));
        }
        return out;
    });
}

float gain_for(double own, double wanted) noexcept {
    if (own < kNothing) {
        own = 1.0;  // silence stays silence; and if there is something loud in it all the same, it does no harm
    }
    return static_cast<float>(std::min((wanted < kNothing ? kUsual : wanted) / own, kLoudest));
}

}  // namespace openmoo2::audio
