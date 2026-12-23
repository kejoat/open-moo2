// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Sounds of the LBX archives. Spec: docs/re/formats/lbx-sound.md (verified); Python reference
// original/tools/lbxtext.py. SOUND.LBX entry 0 is the name list, entries 1-68 are complete WAV files (PCM, 8 bit
// unsigned); music tracks are WAV entries of STREAM.LBX (tracks below 101) and STREAMHD.LBX (track - 100). No audio is
// decoded or played here: the entry already is a WAV file, parse_wav() reads its header and chunk list.
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "openmoo2/core/expected.hpp"

namespace openmoo2::formats {

// Stable identifiers (to_string); they appear in the JSON output of openmoo2-tool.
enum class SoundErrorCode : std::uint8_t {
    not_a_wav,  // no RIFF/WAVE header, or no fmt chunk
    bad_index,  // music track number out of range
};
// What the sound readers refuse.
[[nodiscard]] std::string_view to_string(SoundErrorCode code) noexcept;

struct SoundError {
    SoundErrorCode code = SoundErrorCode::not_a_wav;
    std::string name{};
    std::uint64_t offset = 0;
    std::string message{};
};

// Chunks and format of a WAV entry.
struct WavChunk {
    std::string tag{};  // four characters, e.g. "fmt ", "data", "LIST"
    std::uint32_t size = 0;
};

struct WavInfo {
    std::uint16_t format_tag = 0;  // 1 = PCM
    std::uint16_t channels = 0;
    std::uint32_t rate = 0;
    std::uint16_t bits = 0;
    std::uint32_t data_bytes = 0;  // size of the first "data" chunk as stored (0 without one)
    std::vector<WavChunk> chunks{};
    bool riff_size_ok = false;  // the RIFF length equals the entry size minus 8

    [[nodiscard]] bool pcm() const noexcept { return format_tag == 1; }
    // Playing time; 0 for a format without frames or a zero rate.
    [[nodiscard]] double seconds() const noexcept;
};

// The chunk list is walked like the Python reference: 8-byte chunk headers, sizes padded to even, stopping when a
// header no longer fits (a chunk size that passes the entry end ends the walk after being listed).
[[nodiscard]] Expected<WavInfo, SoundError> parse_wav(std::span<const std::uint8_t> entry,
                                                      std::string_view name = "<entry>");

// SOUND.LBX entry 0: 20-byte NUL padded names; name i belongs to WAV entry i + 1. The list ends at the first empty
// slot; later bytes are stale leftovers.
inline constexpr std::size_t kSoundNameSize = 20;
// Names in entry 0 of a sound archive, up to the first empty one.
[[nodiscard]] std::vector<std::string> sound_names(std::span<const std::uint8_t> entry0);

// Where a music track number lives.
struct MusicSource {
    std::string_view archive;  // "STREAM" or "STREAMHD" (without extension)
    std::size_t entry = 0;
};
inline constexpr unsigned kFirstHighTrack = 101;
inline constexpr unsigned kMaxMusicTrack = 200;
// Tracks 1-100: STREAM entry = track; 101-200: STREAMHD entry = track - 100. Track 0 and above 200 are errors (entry 0
// of both archives is a placeholder line, not audio).
[[nodiscard]] Expected<MusicSource, SoundError> music_source(unsigned track);

}  // namespace openmoo2::formats
