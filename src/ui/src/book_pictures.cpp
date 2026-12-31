// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/book_pictures.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <format>
#include <iterator>
#include <utility>

#include "openmoo2/core/log.hpp"
#include "openmoo2/ui/turning_picture.hpp"

namespace openmoo2::ui {
namespace {

constexpr std::size_t kMostColours = formats::Palette::kColors - kTurningColours;

// A colour that is used, and by how many dots.
struct Shade {
    formats::Vga6 colour{};
    std::size_t dots = 0;
};
using ColourPart = std::uint8_t formats::Vga6::*;  // MSVC does not read it inside the angle brackets
constexpr std::array<ColourPart, 3> kParts{&formats::Vga6::r, &formats::Vga6::g, &formats::Vga6::b};

// How far a group of shades reaches in its widest part, and which that is.
std::pair<int, std::size_t> widest(std::span<const Shade> group) {
    std::pair<int, std::size_t> out{-1, 0};
    for (std::size_t p = 0; p < kParts.size(); ++p) {
        const auto [low, high] = std::ranges::minmax(group, {}, [&](const Shade& s) { return s.colour.*kParts.at(p); });
        out = std::max(out, {high.colour.*kParts.at(p) - low.colour.*kParts.at(p), p});
    }
    return out;
}

// At most kMostColours shades for all: the group that reaches farthest is parted where half of its dots lie, again and
// again; each group becomes its mean.
std::vector<formats::Vga6> fewer(std::vector<Shade> shades) {
    std::vector<std::span<Shade>> groups{std::span{shades}};
    while (groups.size() < kMostColours) {
        const auto far = std::ranges::max_element(groups, {}, [](std::span<const Shade> g) { return widest(g).first; });
        const auto [reach, part] = widest(*far);
        if (reach <= 0) {
            break;
        }
        const std::span<Shade> group = *far;
        std::ranges::sort(group, {}, [&](const Shade& s) { return s.colour.*kParts.at(part); });
        std::size_t dots = 0;
        for (const Shade& s : group) {
            dots += s.dots;
        }
        std::size_t at = 0;
        for (std::size_t before = 0; at + 1 < group.size() && (before + group[at].dots) * 2 <= dots; ++at) {
            before += group[at].dots;
        }
        at = std::clamp<std::size_t>(at, 1, group.size() - 1);
        *far = group.first(at);
        groups.push_back(group.subspan(at));
    }
    std::vector<formats::Vga6> out;
    for (const std::span<const Shade> group : groups) {
        std::array<std::size_t, 3> sum{};
        std::size_t dots = 0;
        for (const Shade& s : group) {
            dots += s.dots;
            for (std::size_t p = 0; p < 3; ++p) {
                sum.at(p) += s.dots * (s.colour.*kParts.at(p));
            }
        }
        const auto mean = [&](std::size_t p) { return static_cast<std::uint8_t>((sum.at(p) + dots / 2) / dots); };
        out.push_back({mean(0), mean(1), mean(2)});
    }
    return out;
}

constexpr std::size_t key_of(const formats::Vga6& c) noexcept {
    return (std::size_t{c.r} << 12U) | (std::size_t{c.g} << 6U) | std::size_t{c.b};
}

// The first frame of an entry with its palette part; nothing of it stays in memory.
Expected<Assets::Frames, std::string> one_picture(Assets& assets, std::string_view archive, std::size_t entry) {
    auto read = assets.frames_once(archive, entry);
    if (read && read->sprites.empty()) {
        return Unexpected<std::string>{std::format("{} entry {}: no picture", archive, entry)};
    }
    return read;
}

}  // namespace

BookPicture in_shared_colours(std::span<const ColouredPicture> pictures) {
    std::vector<std::size_t> dots(std::size_t{1} << 18U, 0);
    const auto colour_of = [](const ColouredPicture& p, std::int16_t value) {
        return p.colours.at(static_cast<std::size_t>(value) % p.colours.size());
    };
    for (const ColouredPicture& p : pictures) {
        for (const std::int16_t value : p.image.pixels) {
            if (value != PixelImage::kClear) {
                ++dots[key_of(colour_of(p, value))];
            }
        }
    }
    std::vector<Shade> shades;
    for (std::size_t key = 0; key < dots.size(); ++key) {
        if (dots[key] > 0) {
            const auto part = [key](unsigned by) { return static_cast<std::uint8_t>((key >> by) & 63U); };
            shades.push_back({{part(12), part(6), part(0)}, dots[key]});
        }
    }
    BookPicture out;
    out.palette.start = kTurningColours;
    if (!shades.empty()) {
        out.palette.colours = fewer(std::move(shades));
    }
    // The place of a colour that has been looked for is kept in the same table.
    std::ranges::fill(dots, out.palette.colours.size());
    for (const ColouredPicture& p : pictures) {
        PixelImage image(p.image.size);
        for (std::size_t i = 0; i < p.image.pixels.size(); ++i) {
            if (p.image.pixels[i] == PixelImage::kClear) {
                continue;
            }
            const formats::Vga6 wanted = colour_of(p, p.image.pixels[i]);
            std::size_t& place = dots[key_of(wanted)];
            if (place == out.palette.colours.size()) {
                const auto far = [&wanted](const formats::Vga6& c) {
                    const int r = c.r - wanted.r;
                    const int g = c.g - wanted.g;
                    const int b = c.b - wanted.b;
                    return r * r + g * g + b * b;
                };
                place = static_cast<std::size_t>(std::ranges::min_element(out.palette.colours, {}, far) -
                                                 out.palette.colours.begin());
            }
            image.pixels[i] = static_cast<std::int16_t>(kTurningColours + place);
        }
        out.parts.push_back({std::move(image), p.name});
    }
    return out;
}

Expected<std::shared_ptr<const BookPicture>, std::string> load_race_picture(Assets& assets, std::size_t race) {
    // As the race selection draws it: palette 9, the part of the frame, the part of the portrait.
    constexpr std::size_t kPalette = 9;
    constexpr std::size_t kFirstPortrait = 15;
    constexpr std::size_t kPortraits = 13;
    if (race >= kPortraits) {
        return Unexpected<std::string>{std::format("no portrait of race {}, there are {}", race, kPortraits)};
    }
    auto portrait = one_picture(assets, "RACESEL.LBX", kFirstPortrait + race);
    if (!portrait) {
        return Unexpected<std::string>{portrait.error()};
    }
    const auto base = assets.font_palette(kPalette);
    if (!base) {
        return Unexpected<std::string>{base.error()};
    }
    std::vector<const formats::PalettePart*> parts;
    const auto frame = assets.picture("RACEOPT.LBX", 0);
    if (frame && (*frame)->palette) {
        parts.push_back(&*(*frame)->palette);
    }
    if (portrait->palette) {
        parts.push_back(&*portrait->palette);
    }
    const std::array<ColouredPicture, 1> one{
        {{to_pixels(*portrait->sprites.front()), formats::compose_palette((*base)->colours, parts), {}}}};
    OPENMOO2_LOG_TRACE("ui", "encyclopedia: portrait of race {}", race);
    return std::shared_ptr<const BookPicture>{std::make_shared<BookPicture>(in_shared_colours(one))};
}

Expected<std::shared_ptr<const BookPicture>, std::string> load_planet_pictures(Assets& assets, BookShows what,
                                                                               std::span<const std::string> names) {
    // Six entries for every climate: a globe in the five sizes, then its colours.
    constexpr std::string_view kGlobes = "CMBTPLNT.LBX";
    constexpr std::size_t kEntries = 6;
    constexpr std::size_t kColours = 5;
    constexpr std::size_t kMiddle = 2;
    constexpr std::size_t kShown = 8;  // the climate whose globe stands for the sizes: one like the Earth
    std::vector<ColouredPicture> all;
    for (std::size_t n = 0; n < names.size(); ++n) {
        const std::size_t climate = what == BookShows::climates ? n : kShown;
        const std::size_t size = what == BookShows::climates ? kMiddle : n;
        auto globe = one_picture(assets, kGlobes, climate * kEntries + size);
        const auto colours = assets.picture(kGlobes, climate * kEntries + kColours);
        if (size >= kColours || !globe || !colours || !(*colours)->palette) {
            return Unexpected<std::string>{std::format("{}: no globe of climate {}, size {}", kGlobes, climate, size)};
        }
        const std::array<const formats::PalettePart*, 1> part{&*(*colours)->palette};
        all.push_back({to_pixels(*globe->sprites.front()), formats::compose_palette({}, part), names[n]});
    }
    OPENMOO2_LOG_TRACE("ui", "encyclopedia: {} globes", all.size());
    return std::shared_ptr<const BookPicture>{std::make_shared<BookPicture>(in_shared_colours(all))};
}

std::vector<std::size_t> even_rows(std::size_t count, std::size_t rows) {
    if (rows == 0) {
        return {};
    }
    std::vector<std::size_t> out(rows, count / rows);
    const std::size_t more = count % rows;
    const std::size_t from = (rows - more) % 2 == 0 ? (rows - more) / 2 : 0;
    for (std::size_t r = 0; r < more; ++r) {
        ++out[from + r];
    }
    return out;
}

}  // namespace openmoo2::ui
