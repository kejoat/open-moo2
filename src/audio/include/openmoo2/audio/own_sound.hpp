// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Music and sounds in place of the game's (#1883, Remake only, docs/design/own-sounds.md): one WAV file whose samples
// are read piece by piece while it plays, how loud it is, and the list of those that count. All of it runs in the
// program's own thread; the thread of the sound only gets finished samples.
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/own_sound.hpp"
#include "openmoo2/formats/zip.hpp"

namespace openmoo2::audio {

// One file, open while somebody holds it.
class OwnSound {
public:
    [[nodiscard]] static Expected<std::shared_ptr<const OwnSound>, formats::SoundProblem> open(
        std::shared_ptr<const formats::ByteSource> file, bool music);

    [[nodiscard]] const formats::WavShape& shape() const noexcept { return shape_; }
    // The samples of `count` frames from `first` on, channels interleaved, times `gain`, behind those in `out`. False:
    // the file cannot be read any more, or the frames are not in it; then `out` is as before.
    [[nodiscard]] bool read(std::uint64_t first, std::size_t count, float gain, std::vector<float>& out) const;
    [[nodiscard]] double loudness() const;  // as audio::loudness

    // One that is packed in an archive is unpacked bit by bit before it is played. Any other one is ready at once.
    enum class State : std::uint8_t { more, ready, damaged };
    [[nodiscard]] State state() const noexcept;
    // Unpacks for about this time, at least a little.
    State prepare(std::chrono::microseconds time) const;

private:
    OwnSound(std::shared_ptr<const formats::ByteSource> file, const formats::WavShape& shape);
    std::shared_ptr<const formats::ByteSource> file_;
    std::shared_ptr<const formats::EntrySource> packed_;  // the same, when it is packed
    formats::WavShape shape_;
    mutable std::vector<std::uint8_t> bytes_{};
};

// How loud a sound is: the mean strength of its louder parts, 0 = silence, 1 = as loud as can be. Every effect is
// looked at whole, a long piece in 300 places. Which ones is left to chance, so nobody can put silence just there.
// `read` gives so many frames from a place on, channels interleaved.
[[nodiscard]] double loudness(std::uint64_t frames, std::uint32_t rate,
                              const std::function<std::vector<float>(std::uint64_t first, std::size_t count)>& read);
// The same for 8 bit samples in memory.
[[nodiscard]] double loudness_u8(std::span<const std::uint8_t> samples, std::uint32_t channels, std::uint32_t rate);

// What an own sound is multiplied with to be as loud as the one it replaces, whose loudness is `wanted` (0 = there is
// none). A quiet one is made at most twice as loud, for its noise grows with it.
[[nodiscard]] float gain_for(double own, double wanted) noexcept;

// The files that count, by track (audio::TrackId) and by entry of the effects.
struct OwnSounds {
    struct Opened {
        std::shared_ptr<const OwnSound> sound{};  // null = it cannot be used, and whoever made the list has told so
        bool held = false;                        // or only not now
    };
    struct Entry {
        std::string mark{};  // says which file it is: another mark = another sound
        std::function<Opened()> open{};
        bool packed = false;                 // has to be unpacked before it can be played
        std::function<void()> is_damaged{};  // tells that it was, once it is unpacked; may be empty
    };
    std::map<std::uint16_t, Entry> music{};
    std::map<std::uint16_t, Entry> effects{};
    [[nodiscard]] const Entry* find(bool of_music, std::uint16_t number) const {
        const auto& all = of_music ? music : effects;
        const auto at = all.find(number);
        return at == all.end() ? nullptr : &at->second;
    }
};

}  // namespace openmoo2::audio
