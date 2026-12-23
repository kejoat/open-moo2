// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The C library's qsort of the original (shell sort below 16 elements, else a 3-way partition with a median-of-3 /
// ninther pivot), so that equal keys end in the same order. Same algorithm as the galaxy generator's copy, for any
// element type (the offer lists sort pairs of technology and value).
#include <algorithm>
#include <functional>
#include <utility>
#include <vector>

namespace openmoo2::sim {

// The order the original's C library sort leaves, also for equal keys (a port of its steps).
template <class T>
void watcom_sort(std::vector<T>& items, const std::function<int(const T&, const T&)>& cmp, bool pivot_in_place) {
    const auto at = [&items](int i) -> T& { return items[static_cast<std::size_t>(i)]; };
    const auto med3 = [&](int a, int b, int c) {
        if (cmp(at(a), at(b)) > 0) {
            if (cmp(at(a), at(c)) <= 0) {
                return a;
            }
            return cmp(at(b), at(c)) > 0 ? b : c;
        }
        if (cmp(at(a), at(c)) >= 0) {
            return a;
        }
        return cmp(at(b), at(c)) > 0 ? c : b;
    };
    const auto vecswap = [&](int a, int b, int k) {
        for (int i = 0; i < k; ++i) {
            std::swap(at(a + i), at(b + i));
        }
    };
    std::function<void(int, int)> sort = [&](int lo, int n) {
        while (n > 1) {
            if (n < 16) {
                for (const int gap : {3, 1}) {
                    for (int p1 = lo + gap; p1 < lo + n; p1 += gap) {
                        int p2 = p1;
                        while (p2 > lo && cmp(at(p2 - gap), at(p2)) > 0) {
                            std::swap(at(p2), at(p2 - gap));
                            p2 -= gap;
                        }
                    }
                }
                return;
            }
            int mid = lo + (n >> 1);
            if (n > 29) {
                int p1 = lo;
                int p2 = lo + n - 1;
                if (n > 42) {
                    const int s = n >> 3;
                    p1 = med3(p1, p1 + s, p1 + 2 * s);
                    mid = med3(mid - s, mid, mid + s);
                    p2 = med3(p2 - 2 * s, p2 - s, p2);
                }
                mid = med3(p1, mid, p2);
            }
            T held{};
            if (pivot_in_place) {
                std::swap(at(lo), at(mid));
            } else {
                held = at(mid);
            }
            const auto pv = [&]() -> const T& { return pivot_in_place ? at(lo) : held; };
            int pa = lo;
            int pb = lo;
            int pc = lo + n - 1;
            int pd = lo + n - 1;
            for (;;) {
                while (pb <= pc) {
                    const int c = cmp(at(pb), pv());
                    if (c > 0) {
                        break;
                    }
                    if (c == 0) {
                        std::swap(at(pa), at(pb));
                        ++pa;
                    }
                    ++pb;
                }
                while (pb <= pc) {
                    const int c = cmp(at(pc), pv());
                    if (c < 0) {
                        break;
                    }
                    if (c == 0) {
                        std::swap(at(pc), at(pd));
                        --pd;
                    }
                    --pc;
                }
                if (pb > pc) {
                    break;
                }
                std::swap(at(pb), at(pc));
                ++pb;
                --pc;
            }
            const int pn = lo + n;
            int s = std::min(pa - lo, pb - pa);
            vecswap(lo, pb - s, s);
            s = std::min(pd - pc, pn - pd - 1);
            vecswap(pb, pn - s, s);
            const int r = pb - pa;
            s = pd - pc;
            if (r > 1) {
                sort(lo, r);
            }
            lo = pn - s;
            n = s;
        }
    };
    sort(0, static_cast<int>(items.size()));
}

}  // namespace openmoo2::sim
