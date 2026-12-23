// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Smacker 2 ("SMK2") video decoder for the intro and ending clips (issue #57). Spec: docs/re/formats/smacker.md.
// Clean room, written from public format descriptions and checked against the player's own files; not derived from
// any other decoder. Decodes one frame at a time into an 8-bit indexed picture plus palette and unsigned 8-bit PCM.
// What our clips use is supported (8-bit audio, Huffman-packed or raw); the rest of the format is rejected with
// SmkErrorCode::unsupported (SMK4, ring frame, Y-interlace, Y-doubling, 16-bit audio, perceptual audio).
// Everything is bounds-checked; errors are values (Expected), never exceptions.
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/palette.hpp"

namespace openmoo2::formats {

// Stable identifiers (to_string); they appear in the JSON output of openmoo2-tool.
enum class SmkErrorCode : std::uint8_t {
    not_smk,      // too short or wrong signature
    truncated,    // a table or frame passes the end of the file
    unsupported,  // valid format feature that our clips do not use
    bad_header,   // a header value out of range
    bad_tree,     // the Huffman tree block is malformed
    bad_frame,    // frame data inconsistent (sizes, video data ends early)
    bad_palette,  // palette record malformed
    bad_audio,    // audio chunk malformed
    bad_index,    // frame number out of range
};
// What the video decoder refuses.
[[nodiscard]] std::string_view to_string(SmkErrorCode code) noexcept;

struct SmkError {
    SmkErrorCode code = SmkErrorCode::not_smk;
    std::string name{};
    std::uint64_t offset = 0;
    std::string message{};
};

inline constexpr std::size_t kSmkTracks = 7;
inline constexpr std::uint32_t kSmkMaxDimension = 4096;
inline constexpr std::uint32_t kSmkMaxAudioChunk = 1U << 20;  // unpacked bytes of one frame's chunk of one track

// One audio track of the header.
struct SmkTrack {
    bool present = false;
    bool compressed = false;  // Huffman DPCM (else raw PCM)
    bool stereo = false;
    std::uint32_t rate = 0;       // samples per second per channel
    std::uint32_t max_bytes = 0;  // header: largest unpacked chunk
    [[nodiscard]] std::uint32_t channels() const noexcept { return stereo ? 2U : 1U; }
};

// The video's header.
struct SmkInfo {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::uint32_t frames = 0;
    std::int32_t frame_rate_raw = 0;  // header value: > 0 milliseconds, < 0 hundredths of a millisecond
    std::uint32_t frame_micros = 0;   // duration of one frame in microseconds
    std::uint32_t flags = 0;          // header flags (always 0 in our files)
    std::uint32_t tree_bytes = 0;     // size of the Huffman tree block
    std::array<SmkTrack, kSmkTracks> tracks{};
    std::uint32_t palette_records = 0;  // frames that carry a palette record
    [[nodiscard]] std::uint64_t duration_micros() const noexcept { return std::uint64_t{frames} * frame_micros; }
};

// One decoded frame. `pixels` points into the decoder and is valid until the next decode_next()/rewind()/move.
struct SmkFrame {
    std::uint32_t index = 0;
    std::span<const std::uint8_t> pixels{};  // width * height palette indices, row-major
    Palette palette{};                       // palette in effect for this frame (8 bits per channel)
    bool palette_changed = false;
    std::array<std::vector<std::uint8_t>, kSmkTracks> audio{};  // unsigned 8-bit PCM, channels interleaved
};

// Decodes a clip frame by frame from bytes the caller keeps.
class SmkDecoder {
public:
    // `file` must outlive the decoder. Parses the header, the tables and the Huffman trees; frames are decoded later.
    [[nodiscard]] static Expected<SmkDecoder, SmkError> open(std::span<const std::uint8_t> file,
                                                             std::string_view name = "<smk>");

    [[nodiscard]] const SmkInfo& info() const noexcept { return info_; }
    [[nodiscard]] std::uint32_t next_index() const noexcept { return next_; }
    [[nodiscard]] bool done() const noexcept { return next_ >= info_.frames; }
    // True when the frame has a key-frame mark in the size table (informational).
    [[nodiscard]] bool is_key_frame(std::uint32_t index) const noexcept;

    // Decodes the next frame (error bad_index after the last one).
    [[nodiscard]] Expected<SmkFrame, SmkError> decode_next();
    // Back to frame 0 (clears the picture and the palette).
    void rewind();

    struct Tree {  // Huffman tree, public only so the .cpp helpers can name it
        struct Node {
            std::int32_t child[2] = {-1, -1};  // both -1: leaf
            std::uint32_t value = 0;
            std::int8_t cache = -1;  // 16-bit trees: leaf stands for "recent value" slot 0..2
        };
        std::vector<Node> nodes{};  // empty: absent tree, every decode gives 0 without reading bits
    };

private:
    SmkDecoder() = default;

    std::span<const std::uint8_t> file_{};
    std::string name_{};
    SmkInfo info_{};
    std::vector<std::uint32_t> frame_size_{};  // bytes, flag bits cleared
    std::vector<std::uint64_t> frame_offset_{};
    std::vector<std::uint8_t> frame_type_{};
    std::vector<bool> key_{};
    std::array<Tree, 4> trees_{};  // MMap, MClr, Full, Type
    std::vector<std::uint8_t> picture_{};
    Palette palette_{};
    std::uint32_t next_ = 0;
};

}  // namespace openmoo2::formats
