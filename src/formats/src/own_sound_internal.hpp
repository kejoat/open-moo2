// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What the readers of all kinds of sound share: the sentences about a file that cannot be used, and the limits.
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include "openmoo2/formats/own_sound.hpp"
#include "openmoo2/formats/sound_decoder.hpp"

namespace openmoo2::formats::detail {

// The file is refused, with a line in the log.
[[nodiscard]] Unexpected<SoundProblem> refuse_sound(const ByteSource& file, SoundFault fault, std::string en,
                                                    std::string de);
[[nodiscard]] Unexpected<SoundProblem> unread_sound(const ByteSource& file, const DiscError& why);
[[nodiscard]] Unexpected<SoundProblem> sound_too_late(const ByteSource& file, std::uint64_t at);
// Too long or too short for its place. `whole` = false: the reader has stopped at `frames`, and more may come.
[[nodiscard]] std::optional<Unexpected<SoundProblem>> wrong_length(const ByteSource& file, std::uint64_t frames,
                                                                   std::uint32_t rate, bool music, bool whole = true);
[[nodiscard]] constexpr std::uint32_t longest_seconds(bool music) noexcept {
    return music ? kLongestMusicSeconds : kLongestEffectSeconds;
}

[[nodiscard]] bool begins(std::span<const std::uint8_t> bytes, std::string_view tag);

// flac_sound.cpp
[[nodiscard]] Expected<SoundShape, SoundProblem> read_flac_shape(const ByteSource& file, bool music);
[[nodiscard]] std::unique_ptr<SoundDecoder> flac_decoder(std::shared_ptr<const ByteSource> file,
                                                         const SoundShape& shape, bool music);

// ogg_sound.cpp; how long it is, only its end tells
[[nodiscard]] Expected<SoundShape, SoundProblem> read_ogg_shape(const ByteSource& file);
[[nodiscard]] std::unique_ptr<SoundDecoder> ogg_decoder(std::shared_ptr<const ByteSource> file, const SoundShape& shape,
                                                        bool music);

}  // namespace openmoo2::formats::detail
