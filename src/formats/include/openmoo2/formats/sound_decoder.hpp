// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The samples of a packed sound (FLAC and OGG, #2091, #2123, docs/design/own-sounds.md): from its beginning to its end,
// piece by piece, never by a jump inside the file. The head of a stranger's file may lie, so the limits are looked at
// again with every piece: what comes out is never longer than the head says, nor than the game takes.
#include <cstddef>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/own_sound.hpp"

namespace openmoo2::formats {

class SoundDecoder {
public:
    virtual ~SoundDecoder() = default;
    SoundDecoder(const SoundDecoder&) = delete;
    SoundDecoder& operator=(const SoundDecoder&) = delete;

    // The next piece, -1 to 1, channels interleaved, behind those in `out`; how many frames it has. 0 = the end, and
    // the sound was whole. After a problem nothing more comes, and `out` is as before.
    [[nodiscard]] Expected<std::size_t, SoundProblem> next(std::vector<float>& out);
    [[nodiscard]] std::uint64_t frames() const noexcept { return frames_; }  // that have come so far
    // Blocks that were begun so far, whole or not. After the first fault it is one more at most: the work of one step
    // is limited, whatever the file holds.
    [[nodiscard]] std::uint64_t begun() const noexcept { return begun_; }

protected:
    SoundDecoder(std::shared_ptr<const ByteSource> file, const SoundShape& shape, bool music)
        : file_(std::move(file)), shape_(shape), music_(music) {}
    // The same without the limits; 0 = the end of the file.
    [[nodiscard]] virtual Expected<std::size_t, SoundProblem> decode(std::vector<float>& out) = 0;
    [[nodiscard]] const ByteSource& file() const noexcept { return *file_; }
    [[nodiscard]] const SoundShape& shape() const noexcept { return shape_; }
    void count_begun() noexcept { ++begun_; }

private:
    std::shared_ptr<const ByteSource> file_;
    SoundShape shape_;
    bool music_;
    std::uint64_t frames_ = 0;
    std::uint64_t begun_ = 0;
};

// For a file whose head has given this shape; null for a WAV file, whose samples lie there as they are.
[[nodiscard]] std::unique_ptr<SoundDecoder> open_sound_decoder(std::shared_ptr<const ByteSource> file,
                                                               const SoundShape& shape, bool music);

// Goes through a packed sound to its end and gives its true length, for `mod check`; a WAV file is as its head says.
[[nodiscard]] Expected<SoundShape, SoundProblem> check_whole_sound(const std::shared_ptr<const ByteSource>& file,
                                                                   const SoundShape& shape, bool music);

}  // namespace openmoo2::formats
