// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The limits of a packed sound while it is decoded (sound_decoder.hpp).
#include "openmoo2/formats/sound_decoder.hpp"

#include <format>

#include "own_sound_internal.hpp"

namespace openmoo2::formats {

Expected<std::size_t, SoundProblem> SoundDecoder::next(std::vector<float>& out) {
    const std::uint64_t said = shape_.frames();  // 0 = the head does not say
    if (said != 0 && frames_ == said) {
        return std::size_t{0};  // what stands behind the sound is nobody's business
    }
    const std::size_t before = out.size();
    auto got = decode(out);
    if (!got) {
        out.resize(before);
        return got;
    }
    if (*got == 0) {
        if (said != 0) {
            const auto seconds = [this](std::uint64_t n) { return static_cast<double>(n) / shape_.rate; };
            return detail::refuse_sound(
                *file_, SoundFault::cut_off,
                std::format("the file ends too early: {:.1f} seconds of {:.1f}", seconds(frames_), seconds(said)),
                std::format("die Datei endet zu früh: {:.1f} Sekunden von {:.1f}", seconds(frames_), seconds(said)));
        }
        if (auto wrong = detail::wrong_length(*file_, frames_, shape_.rate, music_)) {
            return std::move(*wrong);
        }
        return got;
    }
    frames_ += *got;
    if (said != 0 && frames_ > said) {
        out.resize(before);
        return detail::refuse_sound(*file_, SoundFault::cut_off,
                                    "the file is damaged: more sound comes than its head says",
                                    "die Datei ist beschädigt: es kommt mehr Ton, als ihr Kopf sagt");
    }
    if (frames_ > std::uint64_t{detail::longest_seconds(music_)} * shape_.rate) {
        out.resize(before);
        return std::move(*detail::wrong_length(*file_, frames_, shape_.rate, music_, false));
    }
    return got;
}

std::unique_ptr<SoundDecoder> open_sound_decoder(std::shared_ptr<const ByteSource> file, const SoundShape& shape,
                                                 bool music) {
    switch (shape.kind) {
        case SoundKind::flac:
            return detail::flac_decoder(std::move(file), shape, music);
        case SoundKind::ogg:
            return detail::ogg_decoder(std::move(file), shape, music);
        case SoundKind::wav:
            break;
    }
    return nullptr;
}

Expected<SoundShape, SoundProblem> check_whole_sound(const std::shared_ptr<const ByteSource>& file,
                                                     const SoundShape& shape, bool music) {
    const auto decoder = open_sound_decoder(file, shape, music);
    if (!decoder) {
        return shape;
    }
    std::vector<float> piece;
    for (;;) {
        piece.clear();
        const auto got = decoder->next(piece);
        if (!got) {
            return Unexpected<SoundProblem>{got.error()};
        }
        if (*got == 0) {
            break;
        }
    }
    SoundShape out = shape;
    out.data_bytes = decoder->frames() * shape.frame_bytes();
    return out;
}

}  // namespace openmoo2::formats
