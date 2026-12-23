// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The original's C library qsort, reproduced so that equal keys end in the same order as in the original (the sort is
// not stable): a shell sort with the gaps 3 and 1 below 16 elements, else a three-way partition with a median-of-3
// (n > 29) or median-of-9 (n > 42) pivot, the smaller part sorted first. The pivot is swapped to the front, but for
// records of 4 bytes the library keeps a copy of it and leaves the record in place. Verified for the fleet icon order
// (docs/re/galaxy-map.md "Icon order") and used for the planets list (docs/re/planets-list.md).
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <tuple>
#include <utility>
#include <vector>

namespace openmoo2::sim {

// The record size changes the order of equal keys.
enum class QsortRecord : std::uint8_t { other, four_bytes };

// Sorts `v` in place. `cmp(a, b)` returns a number above 0 when `a` has to move behind `b`, 0 when they are equal.
template <typename T, typename Compare>
void watcom_qsort(std::vector<T>& v, Compare cmp, QsortRecord record = QsortRecord::other) {
    const auto less_cmp = [&](std::size_t a, std::size_t b) { return cmp(v[a], v[b]); };
    const auto swap_ranges = [&](std::size_t a, std::size_t b, std::size_t len) {
        for (std::size_t k = 0; k < len; ++k) {
            std::swap(v[a + k], v[b + k]);
        }
    };
    const auto median = [&](std::size_t a, std::size_t b, std::size_t c) {
        if (less_cmp(a, b) > 0) {
            if (less_cmp(a, c) > 0) {
                return less_cmp(b, c) > 0 ? b : c;
            }
            return a;
        }
        if (less_cmp(a, c) >= 0) {
            return a;
        }
        return less_cmp(b, c) > 0 ? c : b;
    };
    const auto shell = [&](std::size_t base, std::size_t n) {
        const std::size_t end = base + n;
        for (std::size_t gap = 3; gap > 0; gap = gap == 3 ? 1 : 0) {
            for (std::size_t p = base + gap; p < end; p += gap) {
                std::size_t e = p;
                while (e > base && less_cmp(e - gap, e) > 0) {
                    std::swap(v[e], v[e - gap]);
                    e -= gap;
                }
            }
        }
    };

    std::vector<std::pair<std::size_t, std::size_t>> stack;
    std::size_t base = 0;
    std::size_t n = v.size();
    for (;;) {
        if (n > 1) {
            if (n < 16) {
                shell(base, n);
            } else {
                std::size_t mid = base + (n >> 1);
                if (n > 29) {
                    std::size_t first = base;
                    std::size_t last = base + n - 1;
                    if (n > 42) {
                        const std::size_t step = n >> 3;
                        first = median(base, base + step, base + 2 * step);
                        mid = median(mid - step, mid, mid + step);
                        last = median(last - 2 * step, last - step, last);
                    }
                    mid = median(first, mid, last);
                }
                if (record == QsortRecord::other) {
                    std::swap(v[base], v[mid]);
                    mid = base;
                }
                const T held = v[mid];
                const auto pivot = [&]() -> const T& { return record == QsortRecord::other ? v[mid] : held; };
                std::size_t left = base;
                std::size_t left_equal = base;
                // Indices can run one past the ends, so the right side uses signed ones.
                auto j = static_cast<std::ptrdiff_t>(base + n - 1);
                auto right_equal = j;
                const auto L = [&] { return static_cast<std::ptrdiff_t>(left); };
                for (;;) {
                    while (L() <= j) {
                        const int r = cmp(v[left], pivot());
                        if (r > 0) {
                            break;
                        }
                        if (r == 0) {
                            std::swap(v[left], v[left_equal]);
                            ++left_equal;
                        }
                        ++left;
                    }
                    while (L() <= j) {
                        const int r = cmp(v[static_cast<std::size_t>(j)], pivot());
                        if (r < 0) {
                            break;
                        }
                        if (r == 0) {
                            std::swap(v[static_cast<std::size_t>(j)], v[static_cast<std::size_t>(right_equal)]);
                            --right_equal;
                        }
                        --j;
                    }
                    if (L() > j) {
                        break;
                    }
                    std::swap(v[left], v[static_cast<std::size_t>(j)]);
                    ++left;
                    --j;
                }
                const std::size_t end = base + n;
                const std::size_t left_run = std::min(left_equal - base, left - left_equal);
                swap_ranges(base, left - left_run, left_run);
                const auto right_len = static_cast<std::size_t>(right_equal - j);
                const auto after_equal = static_cast<std::size_t>(static_cast<std::ptrdiff_t>(end) - right_equal - 1);
                const std::size_t k = std::min(right_len, after_equal);
                swap_ranges(left, end - k, k);
                const std::size_t left_size = left - left_equal;
                const std::size_t right_base = end - right_len;
                if (right_len >= left_size) {
                    stack.emplace_back(right_base, right_len);
                    n = left_size;
                } else if (left_size <= 1) {
                    n = 0;
                } else {
                    stack.emplace_back(base, left_size);
                    base = right_base;
                    n = right_len;
                }
                continue;
            }
        }
        if (stack.empty()) {
            return;
        }
        std::tie(base, n) = stack.back();
        stack.pop_back();
    }
}

}  // namespace openmoo2::sim
