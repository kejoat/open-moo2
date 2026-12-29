// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/platform/changed_parts.hpp"

#include <algorithm>
#include <cstring>

namespace openmoo2::platform {
namespace {

constexpr std::int32_t kStep = 64;  // columns that are compared at once

std::size_t bands_of(render::Size size) {
    return static_cast<std::size_t>((std::max(size.h, 0) + kBandRows - 1) / kBandRows);
}

}  // namespace

void BandPart::join(const BandPart& other) noexcept {
    if (other.empty()) {
        return;
    }
    *this = empty() ? other : BandPart{std::min(from, other.from), std::max(to, other.to)};
}

Bands whole_bands(render::Size size) {
    return Bands(bands_of(size), BandPart{0, size.w});
}

Bands take_changes(const render::Rgba32Image& from, render::Rgba32Image& to) {
    const render::Size size = from.size;
    if (to.size != size || to.bytes.size() != from.bytes.size()) {
        to = from;
        return whole_bands(size);
    }
    Bands out(bands_of(size));
    const std::size_t pitch = from.pitch();
    for (std::int32_t y = 0; y < size.h; ++y) {
        const std::uint8_t* const a = from.bytes.data() + (static_cast<std::size_t>(y) * pitch);
        std::uint8_t* const b = to.bytes.data() + (static_cast<std::size_t>(y) * pitch);
        const auto same = [&](std::int32_t left, std::int32_t right) {
            return std::memcmp(a + (static_cast<std::size_t>(left) * 4), b + (static_cast<std::size_t>(left) * 4),
                               static_cast<std::size_t>(right - left) * 4) == 0;
        };
        BandPart part{0, size.w};
        while (!part.empty() && same(part.from, std::min(part.from + kStep, part.to))) {
            part.from = std::min(part.from + kStep, part.to);
        }
        while (!part.empty() && same(std::max(part.to - kStep, part.from), part.to)) {
            part.to = std::max(part.to - kStep, part.from);
        }
        if (part.empty()) {
            continue;
        }
        std::memcpy(b + (static_cast<std::size_t>(part.from) * 4), a + (static_cast<std::size_t>(part.from) * 4),
                    static_cast<std::size_t>(part.to - part.from) * 4);
        out[static_cast<std::size_t>(y / kBandRows)].join(part);
    }
    return out;
}

void PartsToSend::all(render::Size size) {
    size_ = size;
    bands_ = whole_bands(size);
}

void PartsToSend::add(const Bands& changed) {
    for (std::size_t i = 0; i < std::min(changed.size(), bands_.size()); ++i) {
        bands_[i].join(changed[i]);
    }
}

bool PartsToSend::done() const noexcept {
    return std::ranges::all_of(bands_, [](const BandPart& b) { return b.empty(); });
}

// Bands below each other go together while they are about as wide.
std::optional<render::Rect> PartsToSend::next(std::size_t most) {
    const auto first = std::ranges::find_if(bands_, [](const BandPart& b) { return !b.empty(); });
    if (first == bands_.end()) {
        return std::nullopt;
    }
    BandPart part = *first;
    auto last = first + 1;
    const auto bytes = [](const BandPart& p, std::ptrdiff_t bands) {
        return static_cast<std::size_t>(p.to - p.from) * 4 * static_cast<std::size_t>(bands * kBandRows);
    };
    for (; last != bands_.end() && !last->empty(); ++last) {
        BandPart both = part;
        both.join(*last);
        const std::ptrdiff_t count = last - first;
        if (bytes(both, count + 1) > most || (both.to - both.from) * 2 > (part.to - part.from) * 3) {
            break;
        }
        part = both;
    }
    const auto top = static_cast<std::int32_t>(first - bands_.begin()) * kBandRows;
    const auto end = std::min(static_cast<std::int32_t>(last - bands_.begin()) * kBandRows, size_.h);
    std::fill(first, last, BandPart{});
    return render::Rect{part.from, top, part.to - part.from, end - top};
}

}  // namespace openmoo2::platform
