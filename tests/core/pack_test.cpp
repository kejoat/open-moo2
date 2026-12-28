// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The packer (core/pack.hpp): whatever goes in comes out again, data that repeats gets small, and damaged packed data
// is refused without a crash.
#include "openmoo2/core/pack.hpp"

#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <span>
#include <vector>

using namespace openmoo2;

namespace {

using Bytes = std::vector<std::uint8_t>;

// Numbers by lot, always the same ones.
struct Lot {
    std::uint32_t state = 1;
    std::uint32_t next(std::uint32_t below) {
        state = state * 1103515245U + 12345U;
        return (state >> 8U) % below;
    }
};

Bytes noise(std::size_t size, std::uint32_t seed) {
    Lot lot{seed};
    Bytes out(size);
    for (std::uint8_t& b : out) {
        b = static_cast<std::uint8_t>(lot.next(256));
    }
    return out;
}

// Packs and unpacks behind bytes that stand there already.
bool comes_back(const Bytes& data) {
    Bytes out{9, 8, 7};
    if (!unpack_bytes(pack_bytes(data), data.size(), out)) {
        return false;
    }
    Bytes wanted{9, 8, 7};
    wanted.insert(wanted.end(), data.begin(), data.end());
    return out == wanted;
}

}  // namespace

TEST_CASE("pack: every data comes back as it was", "[core][pack]") {
    for (std::size_t size = 0; size < 600; ++size) {  // over all the ends of a half byte and of its further bytes
        INFO("size " << size);
        CHECK(comes_back(noise(size, 3)));
        CHECK(comes_back(Bytes(size, 0)));
        Bytes between = noise(size, 5);  // plain bytes, a repeat of `size`, plain bytes
        const Bytes again = between;
        between.insert(between.end(), {1, 2, 3});
        between.insert(between.end(), again.begin(), again.end());
        between.push_back(77);
        CHECK(comes_back(between));
    }
    // Repeats from just within and just beyond the farthest way back.
    for (const std::size_t apart : {std::size_t{65534}, std::size_t{65535}, std::size_t{65536}, std::size_t{70000}}) {
        INFO("apart " << apart);
        Bytes data = noise(50, 7);
        const Bytes first = data;
        const Bytes middle = noise(apart - first.size(), 11);
        data.insert(data.end(), middle.begin(), middle.end());
        data.insert(data.end(), first.begin(), first.end());
        CHECK(comes_back(data));
    }
    for (std::uint32_t seed = 1; seed <= 20; ++seed) {  // many short repeats with other bytes in between
        Lot lot{seed};
        Bytes data = noise(200, seed);
        while (data.size() < 100'000) {
            const std::size_t from = lot.next(static_cast<std::uint32_t>(data.size() - 60));
            const std::size_t length = lot.next(60);
            for (std::size_t k = 0; k < length; ++k) {
                data.push_back(data[from + k]);
            }
            data.push_back(static_cast<std::uint8_t>(lot.next(256)));
        }
        INFO("seed " << seed);
        CHECK(comes_back(data));
        CHECK(pack_bytes(data).size() < data.size() / 2);
    }
}

TEST_CASE("pack: what repeats gets small, what does not hardly grows", "[core][pack]") {
    CHECK(pack_bytes(Bytes(1U << 20U, 0)).size() < 5000);
    CHECK(pack_bytes(noise(100'000, 2)).size() < 100'000 + 100'000 / 255 + 16);
    CHECK(pack_bytes({}).size() == 1);
}

TEST_CASE("pack: damaged data is refused", "[core][pack]") {
    Bytes data = noise(300, 4);
    data.insert(data.end(), 500, 0);
    data.insert(data.end(), data.begin(), data.begin() + 200);
    const Bytes good = pack_bytes(data);
    Bytes out;
    REQUIRE(unpack_bytes(good, data.size(), out));
    for (std::size_t n = 0; n < good.size(); ++n) {
        INFO("cut to " << n);
        out.clear();
        CHECK_FALSE(unpack_bytes(std::span(good).first(n), data.size(), out));
    }
    for (const std::size_t size : {std::size_t{0}, data.size() - 1, data.size() + 1}) {
        out.clear();
        CHECK_FALSE(unpack_bytes(good, size, out));
        CHECK(out.size() <= size);
    }
    // A repeat of what is not there, also before the bytes that stood in the vector already.
    for (const Bytes& bad : {Bytes{0x00, 1, 0, 0x00}, Bytes{0x10, 5, 0, 0, 0x00}, Bytes{0x10, 5, 2, 0, 0x00}}) {
        out = {1, 2, 3};
        CHECK_FALSE(unpack_bytes(bad, 5, out));
        CHECK(out[2] == 3);
    }
    // A size no such data can have asks for no memory.
    out.clear();
    CHECK_FALSE(unpack_bytes(good, std::size_t{1} << 40U, out));
    CHECK(out.empty());
    // Anything at all: refused or not, it never gives more than it may.
    for (std::uint32_t seed = 1; seed <= 3000; ++seed) {
        Bytes bad = seed % 2 == 0 ? noise(seed % 97, seed) : good;
        if (seed % 2 != 0) {
            Lot lot{seed};
            for (int k = 0; k < 3; ++k) {
                bad[lot.next(static_cast<std::uint32_t>(bad.size()))] = static_cast<std::uint8_t>(lot.next(256));
            }
        }
        out.clear();
        (void)unpack_bytes(bad, 1000, out);
        CHECK(out.size() <= 1000);
    }
}
