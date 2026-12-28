// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A small lossless packer for data that repeats itself (the old turns of a recorded game, docs/design/replay.md). It
// only replaces bytes that stood there before by the way back to them: about half the size, but faster than the
// checksum of a save, in both directions.
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace openmoo2 {

// The packed form of `data`; its size is not in it. Data that does not repeat gets up to 1/255 larger.
[[nodiscard]] std::vector<std::uint8_t> pack_bytes(std::span<const std::uint8_t> data);
// Appends the `size` bytes that were packed to `out`; false when the packed form is damaged (what stands behind
// the old content of `out` then means nothing). The caller limits `size`: one packed byte can stand for 255.
[[nodiscard]] bool unpack_bytes(std::span<const std::uint8_t> packed, std::size_t size, std::vector<std::uint8_t>& out);

}  // namespace openmoo2
