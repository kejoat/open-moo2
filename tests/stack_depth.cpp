// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The measurement behind stack_depth.hpp.
#include "stack_depth.hpp"

#ifdef _WIN32
#include <windows.h>
#endif

namespace openmoo2::test {

std::size_t stack_used(std::size_t* reserved) {
    if (reserved != nullptr) {
        *reserved = 0;
    }
#ifdef _WIN32
    ULONG_PTR low = 0;
    ULONG_PTR high = 0;
    GetCurrentThreadStackLimits(&low, &high);
    if (reserved != nullptr) {
        *reserved = static_cast<std::size_t>(high - low);
    }
    ULONG_PTR at = low;
    while (at < high) {
        MEMORY_BASIC_INFORMATION info{};
        if (VirtualQuery(reinterpret_cast<void*>(at), &info, sizeof info) == 0) {
            break;
        }
        if (info.State == MEM_COMMIT && (info.Protect & PAGE_GUARD) == 0) {
            return static_cast<std::size_t>(high - at);
        }
        at += info.RegionSize;
    }
#endif
    return 0;
}

}  // namespace openmoo2::test
