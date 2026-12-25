// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Finds the round windows of a painted hall, and their text file.
#include "openmoo2/render/picture_windows.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <format>
#include <numbers>

#include "openmoo2/core/log.hpp"

namespace openmoo2::render {
namespace {

// Size of a window beside the width of the picture, and how well an ellipse has to fit.
constexpr double kSmallestPart = 0.015, kLargestPart = 0.3;
constexpr double kLeastFilled = 0.93, kMostFilled = 1.07;
constexpr double kLeastInside = 0.96;  // of its pixels lie in the ellipse; of a rectangle 0.93

// Which pixels of a picture belong to something.
struct Mask {
    std::int32_t w = 0;
    std::int32_t h = 0;
    std::vector<std::uint8_t> on;

    [[nodiscard]] std::size_t at(std::int32_t x, std::int32_t y) const {
        return (static_cast<std::size_t>(y) * static_cast<std::size_t>(w)) + static_cast<std::size_t>(x);
    }
};

// The dark grey pixels.
Mask dark_pixels(const formats::RgbImage& picture, const WindowSearch& search) {
    Mask out{static_cast<std::int32_t>(picture.width), static_cast<std::int32_t>(picture.height), {}};
    out.on.resize(picture.rgb.size() / 3);
    for (std::size_t i = 0; i < out.on.size(); ++i) {
        const auto [low, high] = std::minmax({picture.rgb[i * 3], picture.rgb[(i * 3) + 1], picture.rgb[(i * 3) + 2]});
        out.on[i] = low > search.darkest && high < search.lightest && high - low < search.grey ? 1 : 0;
    }
    return out;
}

// Only pixels whose neighbours up to `reach` away in the row and the column belong to it too: thin joints to a dark
// shadow beside a window break.
Mask shrunk(const Mask& in, std::int32_t reach) {
    const auto pass = [&](const Mask& from, bool rows) {
        Mask out{from.w, from.h, std::vector<std::uint8_t>(from.on.size(), 0)};
        const std::int32_t lines = rows ? from.h : from.w;
        const std::int32_t length = rows ? from.w : from.h;
        for (std::int32_t line = 0; line < lines; ++line) {
            std::int32_t run = 0;  // set pixels in a row up to `p`
            for (std::int32_t p = 0; p < length; ++p) {
                run = from.on[rows ? from.at(p, line) : from.at(line, p)] != 0 ? run + 1 : 0;
                if (run > 2 * reach) {
                    out.on[rows ? out.at(p - reach, line) : out.at(line, p - reach)] = 1;
                }
            }
        }
        return out;
    };
    return pass(pass(in, true), false);
}

// The ellipse with the same middle and spread as a patch of pixels.
struct Patch {
    double n = 0;
    double x = 0;
    double y = 0;
    double xx = 0;
    double xy = 0;
    double yy = 0;
    double inside = 0;  // the part of its pixels that lie in the ellipse
};

// The patch of set pixels around `start`, which it clears; `pixels` is only its memory.
Patch take_patch(Mask& mask, std::size_t start, std::vector<std::size_t>& pixels) {
    const auto w = static_cast<std::size_t>(mask.w);
    double n = 0;
    double sx = 0;
    double sy = 0;
    double sxx = 0;
    double sxy = 0;
    double syy = 0;
    pixels.assign(1, start);
    mask.on[start] = 0;
    for (std::size_t next = 0; next < pixels.size(); ++next) {
        const std::size_t i = pixels[next];
        const auto x = static_cast<double>(i % w);
        const auto y = static_cast<double>(i / w);
        n += 1;
        sx += x;
        sy += y;
        sxx += x * x;
        sxy += x * y;
        syy += y * y;
        const auto look = [&](bool inside, std::size_t j) {
            if (inside && mask.on[j] != 0) {
                mask.on[j] = 0;
                pixels.push_back(j);
            }
        };
        look(i % w > 0, i - 1);
        look(i % w + 1 < w, i + 1);
        look(i >= w, i - w);
        look(i + w < mask.on.size(), i + w);
    }
    Patch p{.n = n, .x = sx / n, .y = sy / n};
    p.xx = sxx / n - p.x * p.x;
    p.xy = sxy / n - p.x * p.y;
    p.yy = syy / n - p.y * p.y;
    // The ellipse's edge is at twice the spread, half a pixel further for the pixels on it.
    const double det = p.xx * p.yy - p.xy * p.xy;
    double inside = 0;
    for (const std::size_t i : pixels) {
        const double x = static_cast<double>(i % w) - p.x;
        const double y = static_cast<double>(i / w) - p.y;
        inside += (x * x * p.yy) - (2 * x * y * p.xy) + (y * y * p.xx) <= 4.08 * det ? 1 : 0;
    }
    p.inside = inside / n;
    return p;
}

// A patch that is an ellipse as a window; `reach` = what shrunk() took from its edge.
bool as_window(const Patch& p, std::int32_t reach, std::int32_t picture_width, PictureWindow& out) {
    const double det = p.xx * p.yy - p.xy * p.xy;
    if (p.xx <= 0 || p.yy <= 0 || det <= 0) {
        return false;
    }
    // An even ellipse reaches twice its spread to each side and has the area 4 pi sqrt(det).
    const double filled = p.n / (4 * std::numbers::pi * std::sqrt(det));
    const double w = (4 * std::sqrt(p.xx)) + (2 * reach);
    const double h = (4 * std::sqrt(p.yy)) + (2 * reach);
    if (filled < kLeastFilled || filled > kMostFilled || p.inside < kLeastInside ||
        std::min(w, h) < kSmallestPart * picture_width || std::max(w, h) > kLargestPart * picture_width) {
        return false;
    }
    out = {.x = static_cast<std::int32_t>(std::lround(p.x)),
           .y = static_cast<std::int32_t>(std::lround(p.y)),
           .w = static_cast<std::int32_t>(std::lround(w)),
           .h = static_cast<std::int32_t>(std::lround(h)),
           .lean = static_cast<std::int32_t>(std::lround(1000 * p.xy / std::sqrt(p.xx * p.yy)))};
    return std::abs(out.lean) <= kLargestWindowLean;
}

// Left and right in turn, each side from outside to inside.
std::vector<PictureWindow> in_seat_order(std::vector<PictureWindow> windows, std::int32_t picture_width) {
    std::ranges::sort(windows, {}, &PictureWindow::x);
    std::vector<PictureWindow> out;
    std::size_t left = 0;
    std::size_t right = windows.size();
    bool to_left = true;
    while (left < right) {
        const bool has_left = windows[left].x * 2 < picture_width;
        const bool has_right = windows[right - 1].x * 2 >= picture_width;
        out.push_back((to_left && has_left) || !has_right ? windows[left++] : windows[--right]);
        to_left = !to_left;
    }
    return out;
}

}  // namespace

std::vector<PictureWindow> find_picture_windows(const formats::RgbImage& picture, const WindowSearch& search) {
    std::vector<PictureWindow> out;
    if (picture.width == 0 || picture.height == 0 ||
        picture.rgb.size() != static_cast<std::size_t>(picture.width) * picture.height * 3) {
        return out;
    }
    const auto width = static_cast<std::int32_t>(picture.width);
    const std::int32_t reach = std::max(1, width / 900);
    Mask mask = shrunk(dark_pixels(picture, search), reach);
    std::vector<std::size_t> pixels;
    std::size_t patches = 0;
    for (std::size_t i = 0; i < mask.on.size(); ++i) {
        if (mask.on[i] == 0) {
            continue;
        }
        const Patch patch = take_patch(mask, i, pixels);
        PictureWindow window;
        ++patches;
        if (as_window(patch, reach, width, window)) {
            out.push_back(window);
        }
    }
    // The largest ones, should there be too many.
    if (out.size() > kMostPictureWindows) {
        std::ranges::stable_sort(out, std::ranges::greater{}, [](const PictureWindow& w) { return w.w * w.h; });
        out.resize(kMostPictureWindows);
    }
    OPENMOO2_LOG_DEBUG("render", "picture {}x{}: {} dark patches, {} of them windows", picture.width, picture.height,
                       patches, out.size());
    return in_seat_order(std::move(out), width);
}

std::string write_hall_places(Size picture, const HallPlaces& places) {
    std::string out =
        "# The round windows of a painted hall, made by 'openmoo2-tool picture windows'.\n"
        "# picture <width> <height>: the size of the picture the numbers belong to\n"
        "# candidates <columns>: how much further apart the two candidates stand, 0 = as in the original's hall\n"
        "# window <x> <y> <width> <height> <lean>: middle and size in pixels; lean in thousandths, 0 = upright\n"
        "# The seats are taken in the order of the lines: most votes first.\n";
    out += std::format("picture {} {}\ncandidates {}\n", picture.w, picture.h, places.apart);
    for (const PictureWindow& w : places.windows) {
        out += std::format("window {} {} {} {} {}\n", w.x, w.y, w.w, w.h, w.lean);
    }
    return out;
}

Expected<HallPlaces, std::string> parse_hall_places(std::string_view text, Size picture) {
    if (text.size() > kLargestWindowFile) {
        return Unexpected{std::format("the file has {} bytes, at most {} are read", text.size(), kLargestWindowFile)};
    }
    if (text.starts_with("\xFF\xFE") || text.starts_with("\xFE\xFF")) {
        return Unexpected<std::string>{"the file is UTF-16; save it as UTF-8"};
    }
    if (text.starts_with("\xEF\xBB\xBF")) {  // the mark some programs write before UTF-8
        text.remove_prefix(3);
    }
    HallPlaces out;
    bool sized = false;
    for (int number = 1; !text.empty(); ++number) {
        const std::size_t end = std::min(text.find('\n'), text.size());
        std::string_view line = text.substr(0, end);
        text.remove_prefix(std::min(end + 1, text.size()));
        // The words of the line; more than any line has are not looked at.
        std::array<std::string_view, 7> words;
        std::size_t count = 0;
        while (count < words.size()) {
            const std::size_t from = line.find_first_not_of(" \t\r");
            if (from == std::string_view::npos || (count == 0 && line[from] == '#')) {
                break;
            }
            line.remove_prefix(from);
            const std::size_t size = std::min(line.find_first_of(" \t\r"), line.size());
            words[count++] = line.substr(0, size);
            line.remove_prefix(size);
        }
        if (count == 0) {
            continue;
        }
        const std::size_t wanted = words[0] == "picture"      ? 2
                                   : words[0] == "candidates" ? 1
                                   : words[0] == "window"     ? 5
                                                              : 0;
        if (wanted == 0 || count != wanted + 1) {
            return Unexpected{
                std::format("line {}: expected 'picture W H', 'candidates N' or 'window X Y W H LEAN'", number)};
        }
        std::array<std::int32_t, 5> v{};
        for (std::size_t i = 0; i < wanted; ++i) {
            const std::string_view word = words[i + 1];
            const auto [stop, error] = std::from_chars(word.data(), word.data() + word.size(), v[i]);
            if (error != std::errc{} || stop != word.data() + word.size()) {
                return Unexpected{std::format("line {}: number {} is not a whole number", number, i + 1)};
            }
        }
        if (wanted == 2) {
            if (sized || v[0] != picture.w || v[1] != picture.h) {
                return Unexpected{std::format("line {}: the file belongs to a picture of {}x{}, this one has {}x{}",
                                              number, v[0], v[1], picture.w, picture.h)};
            }
            sized = true;
            continue;
        }
        if (wanted == 1) {
            if (v[0] < 0 || v[0] > kMostApart) {
                return Unexpected{std::format("line {}: candidates {} is outside 0..{}", number, v[0], kMostApart)};
            }
            out.apart = v[0];
            continue;
        }
        const PictureWindow w{.x = v[0], .y = v[1], .w = v[2], .h = v[3], .lean = v[4]};
        const bool fits = w.x >= 0 && w.y >= 0 && w.x < picture.w && w.y < picture.h && w.w >= kSmallestPictureWindow &&
                          w.h >= kSmallestPictureWindow && w.w <= picture.w / kLargestWindowPart &&
                          w.h <= picture.h / kLargestWindowPart && w.lean >= -kLargestWindowLean &&
                          w.lean <= kLargestWindowLean;
        if (!sized || !fits || out.windows.size() == kMostPictureWindows) {
            return Unexpected{
                std::format("line {}: window {} at {},{} with size {}x{} and lean {} {}", number,
                            out.windows.size() + 1, w.x, w.y, w.w, w.h, w.lean,
                            !sized  ? "stands before the line 'picture'"
                            : !fits ? std::format("does not fit into the picture of {}x{}", picture.w, picture.h)
                                    : std::format("is one too many, at most {}", kMostPictureWindows))};
        }
        out.windows.push_back(w);
    }
    return out;
}

}  // namespace openmoo2::render
