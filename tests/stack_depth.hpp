// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// How deep the current thread's stack has grown (Windows; issue #232). The stack is committed page by page and never
// given back, so this is the high-water mark of the thread so far. Elsewhere it returns 0 (Linux threads have 8 MiB).
#pragma once

#include <cstddef>

namespace openmoo2::test {

// Bytes of the thread's stack that were ever committed; `reserved` (if given) gets the size of the whole stack.
std::size_t stack_used(std::size_t* reserved = nullptr);

}  // namespace openmoo2::test
