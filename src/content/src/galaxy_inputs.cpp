// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The galaxy generator's inputs from the player's data: star names, label fonts and nebula masks.
#include "openmoo2/content/galaxy_inputs.hpp"

#include <cstring>
#include <utility>

#include "openmoo2/core/log.hpp"

namespace openmoo2::content {
namespace {

// Little-endian 16-bit value; the caller has checked the size.
std::uint16_t le16(std::span<const std::uint8_t> b, std::size_t off) {
    return static_cast<std::uint16_t>(b[off] | (b[off + 1] << 8));
}

}  // namespace

// A table of fixed-size records (count and record size in the first four bytes).
Expected<std::vector<std::string>, std::string> load_star_names(DataFiles& data) {
    const auto names = data.entry("STARNAME.LBX", 1);
    if (!names) {
        return Unexpected{names.error()};
    }
    if (names->size() < 4) {
        return Unexpected{"STARNAME.LBX entry 1 is too short (" + std::to_string(names->size()) + " bytes)"};
    }
    const std::size_t count = le16(*names, 0);
    const std::size_t size = le16(*names, 2);
    if (size == 0 || 4 + count * size > names->size()) {
        return Unexpected{"STARNAME.LBX entry 1: " + std::to_string(count) + " records of " + std::to_string(size) +
                          " bytes do not fit into " + std::to_string(names->size()) + " bytes"};
    }
    std::vector<std::string> out;
    out.reserve(count);
    for (std::size_t k = 0; k < count; ++k) {
        const auto* p = reinterpret_cast<const char*>(names->data() + 4 + k * size);
        out.emplace_back(p, strnlen(p, size));
    }
    return out;
}

Expected<sim::GalaxyInputs, std::string> load_galaxy_inputs(DataFiles& data) {
    sim::GalaxyInputs in;
    auto names = load_star_names(data);
    if (!names) {
        return Unexpected{names.error()};
    }
    in.star_names = std::move(*names);

    // label fonts: advance widths and spacing of six fonts. The English file is right for every language: star names
    // use only letters and the space, whose widths are equal in all language font files (docs/re/galaxy-generator.md).
    const auto font = data.entry("FONTS.LBX", 0);
    if (!font) {
        return Unexpected{font.error()};
    }
    constexpr std::size_t kSpacing = 0x40 + 1340;
    constexpr std::size_t kWidths = 0x40 + 1372;
    if (font->size() < kWidths + 256 * in.fonts.size()) {
        return Unexpected{"FONTS.LBX entry 0 is too short for the label fonts (" + std::to_string(font->size()) +
                          " bytes)"};
    }
    for (std::size_t f = 0; f < in.fonts.size(); ++f) {
        in.fonts[f].spacing = static_cast<std::int16_t>(le16(*font, kSpacing + 2 * f));
        std::memcpy(in.fonts[f].advance.data(), font->data() + kWidths + 256 * f, 256);
    }

    // nebula pictures: the size of the first, the raw smallest picture of each kind
    const auto first = data.entry("STARBG.LBX", 6);
    if (!first) {
        return Unexpected{first.error()};
    }
    if (first->size() < 4) {
        return Unexpected{std::string("STARBG.LBX entry 6 is too short")};
    }
    in.nebula_width = le16(*first, 0);
    in.nebula_height = le16(*first, 2);
    for (std::size_t k = 0; k < in.nebula_masks.size(); ++k) {
        const auto e = data.entry("STARBG.LBX", 9 + 4 * k);
        if (!e) {
            return Unexpected{e.error()};
        }
        in.nebula_masks[k].assign(e->begin(), e->end());
    }
    OPENMOO2_LOG_DEBUG("content", "galaxy inputs: {} star names, nebula {}x{}", in.star_names.size(), in.nebula_width,
                       in.nebula_height);
    return in;
}

}  // namespace openmoo2::content
