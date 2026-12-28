// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The pages of an OGG file for the tests: taken apart, changed and put together again with right check sums (RFC 3533).
#include <algorithm>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace openmoo2::test {

using OggPage = std::vector<std::uint8_t>;

inline void put_u32_at(std::vector<std::uint8_t>& out, std::size_t at, std::uint32_t value) {
    for (std::size_t i = 0; i < 4; ++i) {
        out[at + i] = static_cast<std::uint8_t>(value >> (8 * i));
    }
}
inline void put_text_at(std::vector<std::uint8_t>& out, std::size_t at, std::string_view text) {
    std::ranges::transform(text, out.begin() + static_cast<std::ptrdiff_t>(at),
                           [](char c) { return static_cast<std::uint8_t>(c); });
}

// Works out the check sum of a page anew.
inline void sum_page(std::span<std::uint8_t> page) {
    std::fill_n(page.begin() + 22, 4, std::uint8_t{0});
    std::uint32_t sum = 0;
    for (const std::uint8_t b : page) {
        sum ^= std::uint32_t{b} << 24;
        for (int i = 0; i < 8; ++i) {
            sum = (sum << 1) ^ ((sum >> 31) != 0 ? 0x04C11DB7U : 0U);
        }
    }
    for (std::size_t i = 0; i < 4; ++i) {
        page[22 + i] = static_cast<std::uint8_t>(sum >> (8 * i));
    }
}

// How long the page is that begins here; 0 = there is no whole one.
inline std::size_t page_size(std::span<const std::uint8_t> bytes) {
    if (bytes.size() < 27 || bytes[0] != 'O' || bytes[1] != 'g' || bytes[2] != 'g' || bytes[3] != 'S' ||
        bytes.size() < std::size_t{27} + bytes[26]) {
        return 0;
    }
    std::size_t size = std::size_t{27} + bytes[26];
    for (std::size_t i = 0; i < bytes[26]; ++i) {
        size += bytes[27 + i];
    }
    return size <= bytes.size() ? size : 0;
}

inline std::vector<OggPage> ogg_pages(std::span<const std::uint8_t> file) {
    std::vector<OggPage> out;
    for (std::size_t n = page_size(file); n != 0; n = page_size(file)) {
        out.emplace_back(file.begin(), file.begin() + static_cast<std::ptrdiff_t>(n));
        file = file.subspan(n);
    }
    return out;
}
// What the pages carry, put together.
inline std::vector<std::vector<std::uint8_t>> ogg_packets(const std::vector<OggPage>& pages) {
    std::vector<std::vector<std::uint8_t>> out(1);
    for (const OggPage& p : pages) {
        auto at = p.begin() + 27 + p[26];
        for (std::size_t i = 0; i < p[26]; ++i) {
            const std::uint8_t size = p[27 + i];
            out.back().insert(out.back().end(), at, at + size);
            at += size;
            if (size < 255) {
                out.emplace_back();
            }
        }
    }
    out.pop_back();
    return out;
}
inline std::vector<std::uint8_t> ogg_of(std::vector<OggPage> pages) {
    std::vector<std::uint8_t> out;
    for (OggPage& p : pages) {
        sum_page(p);
        out.insert(out.end(), p.begin(), p.end());
    }
    return out;
}
inline void number_page(OggPage& page, std::uint32_t number) {
    put_u32_at(page, 18, number);
}

// The file with other notes, on as many pages as they need; its own are the second page.
inline std::vector<std::uint8_t> ogg_with_notes(std::span<const std::uint8_t> file,
                                                std::span<const std::uint8_t> notes) {
    std::vector<OggPage> pages = ogg_pages(file), out{pages[0]};
    bool more = true;
    for (std::size_t at = 0; more;) {
        OggPage p(pages[1].begin(), pages[1].begin() + 26);
        p[5] = at == 0 ? 0 : 1;  // goes on from the page before
        const std::size_t left = notes.size() - at;
        const std::size_t here = std::min<std::size_t>(left, std::size_t{255} * 255);
        more = here == std::size_t{255} * 255;
        const std::size_t pieces = more ? 255 : here / 255 + 1;
        p.push_back(static_cast<std::uint8_t>(pieces));
        for (std::size_t i = 0; i < pieces; ++i) {
            p.push_back(static_cast<std::uint8_t>(more || i + 1 < pieces ? 255 : here % 255));
        }
        const auto from = notes.begin() + static_cast<std::ptrdiff_t>(at);
        p.insert(p.end(), from, from + static_cast<std::ptrdiff_t>(here));
        at += here;
        out.push_back(std::move(p));
    }
    out.insert(out.end(), pages.begin() + 2, pages.end());
    for (std::size_t n = 0; n < out.size(); ++n) {
        number_page(out[n], static_cast<std::uint32_t>(n));
    }
    return ogg_of(std::move(out));
}

}  // namespace openmoo2::test
