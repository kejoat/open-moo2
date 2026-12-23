// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Sound entries: the WAV header, the name list of a sound archive and where a music track lies.
#include "openmoo2/formats/sound.hpp"

#include <algorithm>
#include <format>

#include "gfx_internal.hpp"

namespace openmoo2::formats {

std::string_view to_string(SoundErrorCode code) noexcept {
    switch (code) {
        case SoundErrorCode::not_a_wav:
            return "not-a-wav";
        case SoundErrorCode::bad_index:
            return "bad-index";
    }
    return "unknown";
}

double WavInfo::seconds() const noexcept {
    const std::uint64_t frame = std::uint64_t{channels} * bits / 8;
    if (frame == 0 || rate == 0) {
        return 0.0;
    }
    return static_cast<double>(data_bytes) / (static_cast<double>(frame) * rate);
}

Expected<WavInfo, SoundError> parse_wav(std::span<const std::uint8_t> entry, std::string_view name) {
    using detail::u16_at;
    using detail::u32_at;
    const auto fail = [&](std::uint64_t offset, const std::string& detail) {
        OPENMOO2_LOG_DEBUG("formats", "{}: WAV refused at offset {}: {}", log::untrusted(name), offset, detail);
        return Unexpected{SoundError{.code = SoundErrorCode::not_a_wav,
                                     .name = std::string{name},
                                     .offset = offset,
                                     .message = std::format("{}: offset {}: {}", name, offset, detail)}};
    };
    const auto tag_at = [&](std::size_t at) {
        return std::string{reinterpret_cast<const char*>(entry.data() + at), 4};  // NOLINT
    };
    if (entry.size() < 12 || tag_at(0) != "RIFF" || tag_at(8) != "WAVE") {
        return fail(0, std::format("{} bytes, no RIFF/WAVE header", entry.size()));
    }
    // Walk the chunks; each step is bounded by the entry, the data chunk's size is only noted.
    WavInfo info;
    info.riff_size_ok = u32_at(entry, 4) == entry.size() - 8;
    bool have_fmt = false;
    bool have_data = false;
    std::uint64_t pos = 12;
    while (pos + 8 <= entry.size()) {
        const auto at = static_cast<std::size_t>(pos);
        const std::uint32_t size = u32_at(entry, at + 4);
        std::string tag = tag_at(at);
        if (tag == "fmt " && size >= 16 && at + 8 + 16 <= entry.size()) {
            info.format_tag = u16_at(entry, at + 8);
            info.channels = u16_at(entry, at + 10);
            info.rate = u32_at(entry, at + 12);
            info.bits = u16_at(entry, at + 22);
            have_fmt = true;
        }
        if (!have_data && tag == "data") {
            info.data_bytes = size;
            have_data = true;
        }
        info.chunks.push_back({.tag = std::move(tag), .size = size});
        pos += 8 + std::uint64_t{size} + (size & 1U);
    }
    if (!have_fmt) {
        return fail(12, "no usable fmt chunk");
    }
    OPENMOO2_LOG_TRACE("formats", "{}: WAV {} Hz, {} channels, {} bits, {} data bytes", log::untrusted(name), info.rate,
                       info.channels, info.bits, info.data_bytes);
    return info;
}

std::vector<std::string> sound_names(std::span<const std::uint8_t> entry0) {
    std::vector<std::string> names;
    for (std::size_t at = 0; at + kSoundNameSize <= entry0.size(); at += kSoundNameSize) {
        const auto slot = entry0.subspan(at, kSoundNameSize);
        if (slot[0] == 0) {
            break;
        }
        const auto end = std::ranges::find(slot, std::uint8_t{0});
        names.emplace_back(reinterpret_cast<const char*>(slot.data()),  // NOLINT
                           static_cast<std::size_t>(end - slot.begin()));
    }
    OPENMOO2_LOG_TRACE("formats", "sound name list: {} names in {} bytes", names.size(), entry0.size());
    return names;
}

Expected<MusicSource, SoundError> music_source(unsigned track) {
    if (track == 0 || track > kMaxMusicTrack) {
        return Unexpected{
            SoundError{.code = SoundErrorCode::bad_index,
                       .name = "<music>",
                       .offset = 0,
                       .message = std::format("music track {} requested, tracks are 1 to {}", track, kMaxMusicTrack)}};
    }
    if (track < kFirstHighTrack) {
        return MusicSource{.archive = "STREAM", .entry = track};
    }
    return MusicSource{.archive = "STREAMHD", .entry = track - 100};
}

}  // namespace openmoo2::formats
