// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Music and sounds in place of the game's (#1883, Remake only, docs/design/own-sounds.md): one WAV file whose samples
// are read piece by piece while it plays, how loud it is, and the list of those that count. All of it runs in the
// program's own thread; the thread of the sound only gets finished samples.
#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/own_sound.hpp"
#include "openmoo2/formats/zip.hpp"

namespace openmoo2::audio {

// How loud a sound is: the mean strength of its louder parts, 0 = silence, 1 = as loud as can be. It is heard in parts
// of 50 ms from its beginning to its end; those far below the strongest one, pauses for example, do not count.
class LoudnessMeter {
public:
    LoudnessMeter(std::uint32_t rate, std::uint32_t channels);
    void add(std::span<const float> samples);  // channels interleaved, in pieces of any size
    [[nodiscard]] double value() const;

private:
    void end_part();
    std::size_t length_;  // samples of a part, of all channels
    std::size_t count_ = 0;
    double sum_ = 0.0;
    struct Part {
        double power = 0.0;
        std::size_t samples = 0;
    };
    std::vector<Part> parts_{};
};

// One file, open while somebody holds it.
class OwnSound {
public:
    [[nodiscard]] static Expected<std::shared_ptr<const OwnSound>, formats::SoundProblem> open(
        std::shared_ptr<const formats::ByteSource> file, bool music);

    [[nodiscard]] const formats::WavShape& shape() const noexcept { return shape_; }
    // The samples of `count` frames from `first` on, channels interleaved, times `gain`, behind those in `out`. False:
    // the file cannot be read any more, or the frames are not in it; then `out` is as before.
    [[nodiscard]] bool read(std::uint64_t first, std::size_t count, float gain, std::vector<float>& out) const;

    // Before it is played a sound is unpacked, when it is packed in an archive, and then measured from its beginning to
    // its end: so it is as loud at one start as at the next, and nobody can hide a loud place. Both in steps.
    enum class State : std::uint8_t { more, ready, damaged };
    [[nodiscard]] State state() const noexcept;
    // Works for about this time, at least a little.
    State prepare(std::chrono::microseconds time) const;
    // How loud it is (as LoudnessMeter says), once it is ready; else what is left is done now.
    [[nodiscard]] double loudness() const;
    // It was measured before: only the unpacking is left.
    void take_loudness(double known) const noexcept { loudness_ = known; }

private:
    OwnSound(std::shared_ptr<const formats::ByteSource> file, const formats::WavShape& shape);
    std::shared_ptr<const formats::ByteSource> file_;
    std::shared_ptr<const formats::EntrySource> packed_;  // the same, when it is packed
    formats::WavShape shape_;
    void work() const;  // one step
    mutable std::vector<std::uint8_t> bytes_{};
    mutable LoudnessMeter meter_;
    mutable std::uint64_t measured_ = 0;  // frames
    mutable std::vector<float> piece_{};
    mutable std::optional<double> loudness_{};
    mutable bool broken_ = false;
};

// The same for a whole sound of 8 bit samples in memory.
[[nodiscard]] double loudness_u8(std::span<const std::uint8_t> samples, std::uint32_t channels, std::uint32_t rate);

// What an own sound is multiplied with to be as loud as the one it replaces, whose loudness is `wanted` (0 = there is
// none). A quiet one is made at most twice as loud, for its noise grows with it.
[[nodiscard]] float gain_for(double own, double wanted) noexcept;

// The files that count, by track (audio::TrackId) and by entry of the effects.
struct OwnSounds {
    struct Opened {
        std::shared_ptr<const OwnSound> sound{};  // null = it cannot be used, and whoever made the list has told so
        bool held = false;                        // or only not now
        std::string state{};  // which state of the file it is: what is known of the same state holds for this one, too
    };
    struct Entry {
        std::string mark{};  // says which file it is: another mark = another sound
        std::function<Opened()> open{};
        bool packed = false;                 // has to be unpacked before it can be played
        std::function<void()> is_damaged{};  // tells that it was, once it is unpacked; may be empty
        // Takes a piece of music that is ready, so that it need not be unpacked again; may be empty.
        std::function<void(const std::shared_ptr<const OwnSound>&)> is_ready{};
    };
    std::map<std::uint16_t, Entry> music{};
    std::map<std::uint16_t, Entry> effects{};
    [[nodiscard]] bool same_files(const OwnSounds& other) const {
        const auto same = [](const auto& a, const auto& b) {
            return a.first == b.first && a.second.mark == b.second.mark;
        };
        return std::ranges::equal(music, other.music, same) && std::ranges::equal(effects, other.effects, same);
    }
    [[nodiscard]] const Entry* find(bool of_music, std::uint16_t number) const {
        const auto& all = of_music ? music : effects;
        const auto at = all.find(number);
        return at == all.end() ? nullptr : &at->second;
    }
};

}  // namespace openmoo2::audio
