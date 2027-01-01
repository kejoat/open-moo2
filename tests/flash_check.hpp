// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Looks for flashes in a row of pictures (#2408, #2438), counted as in the guideline WCAG 2.3.1: a flash is a rise and
// a fall (or the other way) of the relative luminance by a tenth or more, with the darker of the two below 0.8, or a
// change to and from a saturated red. More than three of them within a second, over more than a quarter of a view, is
// what it does not allow. A view is the guideline's 341 x 256 on 1024 x 768: a third of the picture's height, and four
// thirds of that wide, also in a wide picture; `worst_near` takes a smaller one, 10 degrees on a monitor of 40 inches
// in 21:9 at 60 cm. A second, stricter look: the picture as a whole may not be lighter or darker for a tenth of a
// second or less than it is before and after.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <utility>
#include <vector>

namespace openmoo2::test {

class FlashCheck {
public:
    static constexpr int kRows = 72;  // square cells; each counts for itself
    static constexpr int kMostFlashes = 3;
    static constexpr double kMostOfView = 0.25;  // of a view

    // `second`: so many of the units of time that add() counts in; without a time each picture is one of them.
    explicit FlashCheck(int second) : second_(second) {}

    // The next picture, `channels` bytes for each pixel, red first.
    void add(const std::uint8_t* pixels, int width, int height, int channels) {
        add(pixels, width, height, channels, pictures_);
    }

    // The same, seen from the time `now` on.
    void add(const std::uint8_t* pixels, int width, int height, int channels, std::int64_t now) {
        const int columns = std::max(kView * 4 / 3, ((width * kRows) + (height / 2)) / height);
        if (columns != columns_) {  // the first picture, or another size of the window
            columns_ = columns;
            cells_.assign(count(), {});
            last_.assign(count(), {});
            fresh_ = 0;
        }
        std::vector<Shade> shades(count());
        std::vector<int> parts(count(), 0);
        for (int y = 0; y < height; ++y) {
            const std::size_t row = static_cast<std::size_t>(y * kRows / height) * static_cast<std::size_t>(columns_);
            for (int x = 0; x < width; ++x, pixels += channels) {
                const std::size_t cell = row + static_cast<std::size_t>(x * columns_ / width);
                Shade& s = shades[cell];
                s.r += linear(pixels[0]);
                s.g += linear(pixels[1]);
                s.b += linear(pixels[2]);
                ++parts[cell];
            }
        }
        double whole = 0;
        bool other = false;
        std::vector<int> flashes(count(), 0);
        for (std::size_t i = 0; i < shades.size(); ++i) {
            const double n = std::max(parts[i], 1);
            const Shade s{shades[i].r / n, shades[i].g / n, shades[i].b / n};
            other = other || (fresh_ > 0 && (s.r != last_[i].r || s.g != last_[i].g || s.b != last_[i].b));
            whole += s.light() / static_cast<double>(shades.size());
            flashes[i] = cells_[i].add(s, now, second_);
            last_[i] = s;
        }
        look(flashes);
        // From the last picture back: the darkest and the lightest of those between this one and an older one.
        double darkest = 2;
        double lightest = -1;
        for (std::size_t back = 1; back < wholes_.size(); ++back) {
            const double between = wholes_[wholes_.size() - back].second;
            darkest = std::min(darkest, between);
            lightest = std::max(lightest, between);
            const double older = wholes_[wholes_.size() - back - 1].second;
            blink_ = std::max({blink_, darkest - std::max(older, whole), std::min(older, whole) - lightest});
        }
        moved_ += other ? 1 : 0;
        wholes_.emplace_back(now, whole);
        while (now - wholes_.front().first > second_ / 10) {
            wholes_.pop_front();
        }
        ++fresh_;
        ++pictures_;
    }

    // The largest part of a view that has flashed more than three times within a second; above kMostOfView is more than
    // the guideline allows.
    [[nodiscard]] double worst() const noexcept { return worst_; }
    // The same for the smaller view of a large monitor close by.
    [[nodiscard]] double worst_near() const noexcept { return near_; }
    // The most flashes in a second that more than a quarter of a view has made together.
    [[nodiscard]] int rate() const noexcept { return rate_; }
    // The same in the smaller view, and the most flashes in a second that any single place has made.
    [[nodiscard]] int rate_near() const noexcept { return rate_near_; }
    [[nodiscard]] int most() const noexcept { return most_; }
    // The largest part of the smaller view that has flashed more than twice within a second.
    [[nodiscard]] double third() const noexcept { return third_; }
    // When worst() was reached.
    [[nodiscard]] std::int64_t worst_at() const noexcept { return worst_at_; }
    // How much lighter or darker (of 1) the whole picture was for a tenth of a second or less than before and after.
    [[nodiscard]] double blink() const noexcept { return blink_; }
    [[nodiscard]] int pictures() const noexcept { return pictures_; }
    // How many pictures were another one than the one before.
    [[nodiscard]] int moved() const noexcept { return moved_; }

private:
    static constexpr int kView = kRows / 3;
    static constexpr int kNearView = 19;  // cells: 10 degrees are 10.5 cm of a picture 39.6 cm high

    // The light of a cell in the three colours, as the eye adds it up (linear).
    struct Shade {
        double r = 0;
        double g = 0;
        double b = 0;
        [[nodiscard]] double light() const noexcept { return (0.2126 * r) + (0.7152 * g) + (0.0722 * b); }
        // The guideline's measure for red: how far it stands out, and whether it is saturated.
        [[nodiscard]] double redness() const noexcept { return std::max(0.0, r - g - b) * 320; }
        [[nodiscard]] bool saturated() const noexcept { return r > 0 && r >= 0.8 * (r + g + b); }
    };

    // The turning points of one value of a cell.
    struct Turns {
        double low = 1e9;
        double high = -1e9;
        bool low_counts = false;
        bool high_counts = false;
        int way = 0;  // the last change: 1 up, -1 down
        std::deque<std::int64_t> times{};

        // `counts`: this value may be the end of a flash that matters (dark enough, or a saturated red).
        void add(double value, bool counts, bool both, double step, std::int64_t now) {
            if (way <= 0 && value < low) {
                low = value;
                low_counts = counts;
            }
            if (way >= 0 && value > high) {
                high = value;
                high_counts = counts;
            }
            if (way <= 0 && value - low >= step && (low_counts || (both && counts))) {
                way = 1;
                high = value;
                high_counts = counts;
                times.push_back(now);
            } else if (way >= 0 && high - value >= step && (counts || (both && high_counts))) {
                way = -1;
                low = value;
                low_counts = counts;
                times.push_back(now);
            }
        }
        [[nodiscard]] int flashes(std::int64_t now, int second) {
            while (!times.empty() && now - times.front() >= second) {
                times.pop_front();
            }
            return static_cast<int>(times.size() / 2);
        }
    };

    // One place of the picture.
    struct Cell {
        Turns light{};
        Turns red{};
        int add(const Shade& s, std::int64_t now, int second) {
            const double value = s.light();
            light.add(value, value < 0.8, false, 0.1, now);
            red.add(s.redness(), s.saturated(), true, 20, now);
            return std::max(light.flashes(now, second), red.flashes(now, second));
        }
    };

    [[nodiscard]] std::size_t count() const noexcept {
        return static_cast<std::size_t>(columns_) * static_cast<std::size_t>(kRows);
    }

    static double linear(std::uint8_t value) {
        static const std::array<double, 256> kTable = [] {
            std::array<double, 256> out{};
            for (std::size_t i = 0; i < out.size(); ++i) {
                const double c = static_cast<double>(i) / 255;
                out[i] = c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
            }
            return out;
        }();
        return kTable[value];
    }

    // What the cells' flashes of the last second mean for the two views.
    void look(const std::vector<int>& flashes) {
        const double wide = most_seen_at_once(flashes, kMostFlashes + 1, kView * 4 / 3, kView);
        if (wide > worst_) {
            worst_ = wide;
            worst_at_ = pictures_;
        }
        near_ = std::max(near_, most_seen_at_once(flashes, kMostFlashes + 1, kNearView, kNearView));
        while (most_seen_at_once(flashes, rate_ + 1, kView * 4 / 3, kView) > kMostOfView) {
            ++rate_;
        }
        while (most_seen_at_once(flashes, rate_near_ + 1, kNearView, kNearView) > kMostOfView) {
            ++rate_near_;
        }
        third_ = std::max(third_, most_seen_at_once(flashes, kMostFlashes, kNearView, kNearView));
        most_ = std::max(most_, *std::ranges::max_element(flashes));
    }

    // The largest part of a view of wide x high cells that has flashed `least` times or more.
    [[nodiscard]] double most_seen_at_once(const std::vector<int>& flashes, int least, int wide, int high) const {
        if (std::ranges::none_of(flashes, [least](int n) { return n >= least; })) {
            return 0;
        }
        // Sums over every rectangle from the corner on.
        std::vector<int> sum(static_cast<std::size_t>(columns_ + 1) * static_cast<std::size_t>(kRows + 1), 0);
        const auto of = [&](int x, int y) -> int& {
            return sum[(static_cast<std::size_t>(y) * static_cast<std::size_t>(columns_ + 1)) +
                       static_cast<std::size_t>(x)];
        };
        int most = 0;
        std::size_t cell = 0;
        for (int y = 1; y <= kRows; ++y) {
            for (int x = 1; x <= columns_; ++x, ++cell) {
                of(x, y) = of(x - 1, y) + of(x, y - 1) - of(x - 1, y - 1) + (flashes[cell] >= least ? 1 : 0);
                if (x >= wide && y >= high) {
                    most = std::max(most, of(x, y) - of(x - wide, y) - of(x, y - high) + of(x - wide, y - high));
                }
            }
        }
        return static_cast<double>(most) / (wide * high);
    }

    int second_;
    int columns_ = 0;
    std::vector<Cell> cells_;
    std::vector<Shade> last_;
    int pictures_ = 0;
    int fresh_ = 0;  // pictures of this size
    int moved_ = 0;
    int rate_ = 0;
    int rate_near_ = 0;
    int most_ = 0;
    double third_ = 0;
    double worst_ = 0;
    double near_ = 0;
    std::int64_t worst_at_ = 0;
    double blink_ = 0;
    std::deque<std::pair<std::int64_t, double>> wholes_;  // when, and the light of the last pictures as a whole
};

}  // namespace openmoo2::test
