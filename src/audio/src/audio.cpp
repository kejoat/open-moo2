// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/audio/audio.hpp"

#include <algorithm>
#include <format>

#include "openmoo2/formats/sound.hpp"

namespace openmoo2::audio {

// The clip's length.
double PcmClip::seconds() const noexcept {
    const std::size_t fb = frame_bytes();
    if (fb == 0 || rate == 0) {
        return 0.0;
    }
    return static_cast<double>(data.size() / fb) / static_cast<double>(rate);
}

Expected<PcmClip, std::string> pcm_from_wav(std::span<const std::uint8_t> entry, std::string_view name) {
    const auto info = formats::parse_wav(entry, name);
    if (!info) {
        return Unexpected{info.error().message};
    }
    if (!info->pcm() || info->channels < 1 || info->channels > 2 || (info->bits != 8 && info->bits != 16) ||
        info->rate == 0) {
        return Unexpected{
            std::format("{}: cannot play format tag {}, {} channels, {} bits, {} Hz (PCM, 1-2 channels, 8 "
                        "or 16 bits needed)",
                        name, info->format_tag, info->channels, info->bits, info->rate)};
    }
    // Chunks start at byte 12, headers are 8 bytes, sizes are padded to even (as parse_wav walks them).
    std::size_t pos = 12;
    for (const formats::WavChunk& c : info->chunks) {
        if (c.tag == "data") {
            const std::size_t start = pos + 8;
            if (start > entry.size()) {
                break;
            }
            std::size_t len = std::min<std::size_t>(c.size, entry.size() - start);
            len -= len % (std::size_t{info->channels} * info->bits / 8);  // a part of a sample would refuse the whole
            return PcmClip{info->channels, info->rate, info->bits, entry.subspan(start, len)};
        }
        pos += 8 + c.size + (c.size & 1U);
    }
    return Unexpected{std::format("{}: no data chunk in the WAV entry", name)};
}

// The silent device only counts time.
bool NullAudioDevice::play(const PcmClip& clip, std::string& /*error*/) {
    playing_ = true;
    remaining_ = clip.seconds();
    ++started_;
    return true;
}

void NullAudioDevice::stop() {
    playing_ = false;
    remaining_ = 0.0;
}

void NullAudioDevice::advance(std::uint32_t elapsed_ms) {
    if (!playing_) {
        return;
    }
    remaining_ -= static_cast<double>(elapsed_ms) / 1000.0;
    if (remaining_ <= 0.0) {
        stop();
    }
}

}  // namespace openmoo2::audio
