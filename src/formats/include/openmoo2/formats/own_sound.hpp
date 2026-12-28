// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Music and sounds of a mod or of the player in place of the game's (#1883, Remake only, docs/design/own-sounds.md):
// our own neutral name for every one of them, and the reader of a stranger's WAV file. The reader looks at the heads
// alone and says where the samples lie, so a long piece never has to be in memory whole.
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/disc.hpp"

namespace openmoo2::formats {

// One piece of music or one effect that a file can take the place of: music/<name>.wav or sounds/<name>.wav.
struct SoundPlace {
    std::string_view name{};
    bool music = false;
    std::uint16_t number = 0;  // the track as audio::TrackId counts, or the entry of SOUND.LBX
    std::string_view en{}, de{};
};
// All of them, the music first, in the order of the page for authors (docs/modding/sounds.md).
[[nodiscard]] std::span<const SoundPlace> sound_places() noexcept;
// By its name (small letters), or by its number; null = there is none.
[[nodiscard]] const SoundPlace* sound_place(bool music, std::string_view name) noexcept;
[[nodiscard]] const SoundPlace* sound_place_of_number(bool music, std::uint16_t number) noexcept;
// "music/battle-1.wav": how the file is called in a mod.
[[nodiscard]] std::string sound_file_name(const SoundPlace& place);

// Why a file cannot take the place of a sound.
enum class SoundFault : std::uint8_t {
    unreadable,    // not now: another program may have it
    unknown_name,  // no sound has this name
    other_kind,    // OGG, FLAC, MP3 ...: a kind of sound this version cannot read
    not_a_wav,     // the content is no WAV file
    unsupported,   // a WAV file of another form: 24 bit, 96 kHz, six channels, packed
    cut_off,       // it ends too early, or says two things
    too_short,
    too_long,
};
struct SoundProblem {
    SoundFault fault = SoundFault::unreadable;
    std::string en{}, de{};  // a sentence without its end, with the values
};

// What the game takes.
inline constexpr std::uint32_t kLowestSoundRate = 8000, kHighestSoundRate = 48000;
inline constexpr std::uint32_t kLongestEffectSeconds = 15, kLongestMusicSeconds = 600;
inline constexpr std::uint64_t kLatestSound = std::uint64_t{1} << 20;  // so many bytes may stand before it
inline constexpr std::uint32_t kShortestMusicSeconds = 1;              // a loop of a few samples would only be work

// The samples of a WAV file: PCM, 8 bit unsigned or 16 bit signed, one or two channels.
struct WavShape {
    std::uint32_t rate = 0;
    std::uint16_t channels = 0;
    std::uint16_t bits = 0;
    std::uint64_t data_at = 0;     // where they begin in the file
    std::uint64_t data_bytes = 0;  // whole frames
    [[nodiscard]] std::uint32_t frame_bytes() const noexcept { return std::uint32_t{channels} * bits / 8; }
    [[nodiscard]] std::uint64_t frames() const noexcept { return frame_bytes() == 0 ? 0 : data_bytes / frame_bytes(); }
    [[nodiscard]] double seconds() const noexcept {
        return rate == 0 ? 0.0 : static_cast<double>(frames()) / static_cast<double>(rate);
    }
};
// Reads only the heads of the parts of the file. What is not whole and without contradiction is refused.
[[nodiscard]] Expected<WavShape, SoundProblem> read_wav_shape(const ByteSource& file, bool music);

// A part of a file as a source of its own: a sound that lies unpacked in an archive.
class PartSource final : public ByteSource {
public:
    PartSource(std::shared_ptr<const ByteSource> whole, std::uint64_t at, std::uint64_t size)
        : whole_(std::move(whole)), at_(at), size_(size) {}
    [[nodiscard]] std::uint64_t size() const noexcept override { return size_; }
    [[nodiscard]] const std::string& name() const noexcept override { return whole_->name(); }
    [[nodiscard]] DiscStatus read(std::uint64_t offset, std::span<std::uint8_t> out) const override;

private:
    std::shared_ptr<const ByteSource> whole_;
    std::uint64_t at_, size_;
};

}  // namespace openmoo2::formats
