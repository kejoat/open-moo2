// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Looks for flashes in a row of pictures (#2408), after the guideline WCAG 2.3.1: a flash is a rise and a fall (or the
// other way) of the relative luminance by a tenth or more, with the darker of the two below 0.8. More than three of
// them within a second, over more than a quarter of what the eye sees sharply at once, can harm people with
// photosensitive epilepsy. That view is a third of the picture's width and height each, as the guideline's 341 x 256 on
// 1024 x 768. A second, stricter look: the picture as a whole may not be lighter or darker for a tenth of a second or
// less than it is before and after.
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
    static constexpr int kColumns = 96;  // cells of the picture; each counts for itself
    static constexpr int kRows = 72;
    static constexpr int kMostFlashes = 3;

    explicit FlashCheck(int pictures_a_second) : second_(pictures_a_second), cells_(kColumns * kRows) {}

    // The next picture, `channels` bytes for each pixel, red first.
    void add(const std::uint8_t* pixels, int width, int height, int channels) {
        std::vector<double> light(cells_.size(), 0);
        std::vector<int> count(cells_.size(), 0);
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x, pixels += channels) {
                const std::size_t cell = at(x * kColumns / width, y * kRows / height);
                light[cell] +=
                    (0.2126 * linear(pixels[0])) + (0.7152 * linear(pixels[1])) + (0.0722 * linear(pixels[2]));
                ++count[cell];
            }
        }
        double whole = 0;
        bool other = false;
        std::vector<char> flashing(cells_.size(), 0);
        for (std::size_t i = 0; i < cells_.size(); ++i) {
            light[i] /= std::max(count[i], 1);
            other = other || (pictures_ > 0 && light[i] != last_[i]);
            whole += light[i] / static_cast<double>(cells_.size());
            flashing[i] = cells_[i].add(light[i], pictures_, second_) > kMostFlashes ? 1 : 0;
        }
        worst_ = std::max(worst_, most_seen_at_once(flashing));
        // From the last picture back: the darkest and the lightest of those between this one and an older one.
        double darkest = 2;
        double lightest = -1;
        for (std::size_t back = 1; back < wholes_.size(); ++back) {
            const double between = wholes_[wholes_.size() - back];
            darkest = std::min(darkest, between);
            lightest = std::max(lightest, between);
            const double older = wholes_[wholes_.size() - back - 1];
            blink_ = std::max({blink_, darkest - std::max(older, whole), std::min(older, whole) - lightest});
        }
        moved_ += other ? 1 : 0;
        last_ = std::move(light);
        wholes_.push_back(whole);
        if (wholes_.size() > static_cast<std::size_t>(second_ / 10) + 1) {
            wholes_.pop_front();
        }
        ++pictures_;
    }

    // The largest part of a view that has flashed more than three times within a second; above 0.25 is harmful.
    [[nodiscard]] double worst() const noexcept { return worst_; }
    // How much lighter or darker (of 1) the whole picture was for a tenth of a second or less than before and after.
    [[nodiscard]] double blink() const noexcept { return blink_; }
    [[nodiscard]] int pictures() const noexcept { return pictures_; }
    // How many pictures were another one than the one before.
    [[nodiscard]] int moved() const noexcept { return moved_; }

private:
    // One place of the picture: its last turning point, and when it went up or down by a tenth or more.
    struct Cell {
        double low = 2;
        double high = -1;
        int way = 0;  // the last change: 1 up, -1 down
        std::deque<int> turns{};

        int add(double now, int picture, int second) {
            low = way <= 0 ? std::min(low, now) : low;
            high = way >= 0 ? std::max(high, now) : high;
            if (way <= 0 && now - low >= 0.1 && low < 0.8) {
                way = 1;
                high = now;
                turns.push_back(picture);
            } else if (way >= 0 && high - now >= 0.1 && now < 0.8) {
                way = -1;
                low = now;
                turns.push_back(picture);
            }
            while (!turns.empty() && picture - turns.front() >= second) {
                turns.pop_front();
            }
            return static_cast<int>(turns.size() / 2);
        }
    };

    static std::size_t at(int column, int row) {
        return (static_cast<std::size_t>(row) * kColumns) + static_cast<std::size_t>(column);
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

    static double most_seen_at_once(const std::vector<char>& flashing) {
        constexpr int kWide = kColumns / 3;
        constexpr int kHigh = kRows / 3;
        // Sums over every rectangle from the corner on.
        std::vector<int> sum(static_cast<std::size_t>((kColumns + 1) * (kRows + 1)), 0);
        const auto of = [&](int x, int y) -> int& {
            return sum[(static_cast<std::size_t>(y) * (kColumns + 1)) + static_cast<std::size_t>(x)];
        };
        int most = 0;
        for (int y = 1; y <= kRows; ++y) {
            for (int x = 1; x <= kColumns; ++x) {
                of(x, y) = of(x - 1, y) + of(x, y - 1) - of(x - 1, y - 1) + flashing[at(x - 1, y - 1)];
                if (x >= kWide && y >= kHigh) {
                    most = std::max(most, of(x, y) - of(x - kWide, y) - of(x, y - kHigh) + of(x - kWide, y - kHigh));
                }
            }
        }
        return static_cast<double>(most) / (kWide * kHigh);
    }

    int second_;
    std::vector<Cell> cells_;
    std::vector<double> last_;
    int pictures_ = 0;
    int moved_ = 0;
    double worst_ = 0;
    double blink_ = 0;
    std::deque<double> wholes_;  // the light of the last pictures
};

}  // namespace openmoo2::test
