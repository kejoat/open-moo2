// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Music and sounds in place of the game's (#1883, #2091, Remake only, docs/design/own-sounds.md): one file whose
// samples are read piece by piece while it plays, how loud it is, and the list of those that count. All of it runs in
// the program's own thread; the thread of the sound only gets finished samples.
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
#include "openmoo2/formats/sound_decoder.hpp"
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

// One file, open while somebody holds it. The samples of a WAV file lie there as they are; those of a FLAC or OGG
// file are decoded, always from the beginning towards the end. An effect then stays in memory; a piece of music is
// decoded again while it plays, and each time it begins anew.
class OwnSound {
public:
    [[nodiscard]] static Expected<std::shared_ptr<const OwnSound>, formats::SoundProblem> open(
        std::shared_ptr<const formats::ByteSource> file, bool music);

    // Of a file that is decoded the length counts once it is ready.
    [[nodiscard]] const formats::SoundShape& shape() const noexcept { return shape_; }
    // The samples of `count` frames from `first` on, channels interleaved, times `gain`, behind those in `out`. False:
    // the file cannot be read any more, or the frames are not in it, or it is decoded and not ready; then `out` is as
    // before. Of such music best one piece behind the other, or from the beginning; go_to first for any other place.
    [[nodiscard]] bool read(std::uint64_t first, std::size_t count, float gain, std::vector<float>& out) const;

    // Before it is played a sound is unpacked, when it is packed in an archive, and then measured from its beginning to
    // its end: so it is as loud at one start as at the next, and nobody can hide a loud place. Both in steps. For a
    // file that is decoded this is also the look whether it is whole, and how long it is.
    enum class State : std::uint8_t { more, ready, damaged };
    [[nodiscard]] State state() const noexcept;
    // Works for about this time, at least a little.
    State prepare(std::chrono::microseconds time) const;
    // The next `read` begins at this frame: music is decoded up to there, which prepare() does.
    void go_to(std::uint64_t frame) const noexcept;
    // How loud it is (as LoudnessMeter says), once it is ready; else what is left is done now.
    [[nodiscard]] double loudness() const;
    // It was measured before: only the unpacking is left. An effect that is packed in itself is decoded all the same,
    // for it stays in memory.
    struct Measured {
        double loudness = 0.0;
        std::uint64_t bytes = 0;  // of its samples (SoundShape::data_bytes)
    };
    [[nodiscard]] Measured measured() const { return {.loudness = loudness(), .bytes = shape_.data_bytes}; }
    void take_measured(const Measured& known) const noexcept {
        if (!decodes()) {
            loudness_ = known.loudness;
        } else if (music_) {
            loudness_ = known.loudness;
            shape_.data_bytes = known.bytes;
        }
    }
    // Why it is damaged; null = it is not.
    [[nodiscard]] const formats::SoundProblem* problem() const noexcept { return problem_ ? &*problem_ : nullptr; }

private:
    OwnSound(std::shared_ptr<const formats::ByteSource> file, const formats::SoundShape& shape, bool music);
    std::shared_ptr<const formats::ByteSource> file_;
    std::shared_ptr<const formats::EntrySource> packed_;  // the same, when it is packed in an archive
    mutable formats::SoundShape shape_;
    bool music_;
    void work() const;  // one step
    mutable std::vector<std::uint8_t> bytes_{};
    mutable LoudnessMeter meter_;
    mutable std::uint64_t measured_ = 0;  // frames
    mutable std::vector<float> piece_{};
    mutable std::optional<double> loudness_{};
    mutable std::optional<formats::SoundProblem> problem_{};

    // Of a sound that has to be decoded.
    [[nodiscard]] bool decodes() const noexcept { return shape_.kind != formats::SoundKind::wav; }
    [[nodiscard]] bool read_decoded(std::uint64_t first, std::size_t count, float gain, std::vector<float>& out) const;
    void measure_decoded() const;  // a piece of it
    bool decode_next() const;      // a piece behind those in ahead_; false = there is a problem
    void begin_again() const;
    void drop(std::uint64_t frames) const;  // from the front of ahead_
    [[nodiscard]] std::uint64_t frames_ahead() const noexcept { return (ahead_.size() - taken_) / shape_.channels; }
    mutable std::unique_ptr<formats::SoundDecoder> decoder_{};
    mutable std::vector<float> ahead_{};  // decoded and not yet read; an effect lies here whole
    mutable std::size_t taken_ = 0;       // samples at its front that were read
    mutable std::uint64_t at_ = 0;        // the frame at the front
    mutable std::uint64_t wanted_ = 0;    // where the next `read` begins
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
        bool packed = false;  // has to be unpacked or decoded before it can be played
        // Tells that it cannot be used, which only came out then; may be empty.
        std::function<void(const formats::SoundProblem&)> is_damaged{};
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
