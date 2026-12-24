// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Only for tests: room.cpp's std::realloc becomes a function that can refuse (room_fuzz.cpp, refused_requests.cpp).
#include <cstdlib>
#include <functional>
#include <string>
void* review_realloc(void* block, std::size_t size);
namespace std {  // NOLINT(cert-dcl58-cpp): a test build redirects one call
using ::review_realloc;
}
#define realloc review_realloc
