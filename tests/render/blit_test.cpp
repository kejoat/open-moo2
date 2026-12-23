// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Copying a picture into the framebuffer with clipping.
#include <catch2/catch_test_macros.hpp>

#include "openmoo2/render/framebuffer.hpp"

using namespace openmoo2::render;

TEST_CASE("blit copies and clips", "[render][framebuffer]") {
    Framebuffer8 dst({6, 4}, 0);
    Framebuffer8 src({4, 4}, 7);
    dst.blit(src, {1, 1});
    CHECK(dst.at({0, 0}) == 0);
    CHECK(dst.at({1, 1}) == 7);
    CHECK(dst.at({4, 3}) == 7);
    CHECK(dst.at({5, 3}) == 0);
    // Partly and fully outside: no crash, no change outside.
    Framebuffer8 dst2({6, 4}, 0);
    dst2.blit(src, {-2, -3});
    CHECK(dst2.at({1, 0}) == 7);
    CHECK(dst2.at({2, 0}) == 0);
    dst2.blit(src, {100, 100});
    dst2.blit(src, {-100, -100});
    CHECK(dst2.at({5, 3}) == 0);
}
