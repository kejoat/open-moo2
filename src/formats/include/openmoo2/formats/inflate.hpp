// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Inflates deflate data (RFC 1951): the one decompressor of the zip and the PNG reader. The data may come from
// anywhere: no read outside of it, no more output than asked for, and a time that depends on the size alone. Errors are
// values.
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "openmoo2/core/expected.hpp"

namespace openmoo2::formats {

// Every block costs time, also one that holds nothing. No packer makes blocks of less than about 127 bytes on average,
// but some put an empty one behind a piece: so many blocks are free, then each needs so many bytes of output.
inline constexpr std::size_t kFreeInflateBlocks = 1024;
inline constexpr std::size_t kLeastInflateBlockBytes = 100;

// The data up to the end of the stream; what follows it is not looked at. More than `limit` bytes are an error, which
// says why and at which byte.
[[nodiscard]] Expected<std::vector<std::uint8_t>, std::string> inflate(std::span<const std::uint8_t> data,
                                                                       std::uint64_t limit);

// The same bit by bit, for data that would take too long at once or that is only looked into. `more` gives the next
// piece of the packed data, empty = there is no more of it or it cannot be read.
class StepInflater {
public:
    using More = std::function<std::span<const std::uint8_t>()>;
    StepInflater(More more, std::uint64_t limit);
    ~StepInflater();
    StepInflater(const StepInflater&) = delete;
    StepInflater& operator=(const StepInflater&) = delete;

    // Works until there are `bytes` of output (at most 64 KiB more), the stream has ended or it is damaged; or until so
    // many blocks are done that it is time to look at the clock: ask again. False = damaged, see error().
    [[nodiscard]] bool reach(std::uint64_t bytes);
    [[nodiscard]] bool ended() const noexcept;
    [[nodiscard]] const std::vector<std::uint8_t>& output() const noexcept;
    [[nodiscard]] const std::string& error() const noexcept;

private:
    std::unique_ptr<class Inflater> work_;
};

}  // namespace openmoo2::formats
