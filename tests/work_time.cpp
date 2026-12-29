// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "work_time.hpp"

#if defined(_WIN32)
#include <windows.h>
#else
#include <ctime>
#endif

namespace openmoo2::test {

double worked_seconds() {
#if defined(_WIN32)
    FILETIME begun{}, ended{}, system{}, own{};
    if (GetProcessTimes(GetCurrentProcess(), &begun, &ended, &system, &own) == 0) {
        return 0.0;
    }
    const auto seconds = [](const FILETIME& t) {  // in steps of 100 nanoseconds
        return (static_cast<double>(t.dwHighDateTime) * 4294967296.0 + static_cast<double>(t.dwLowDateTime)) * 1e-7;
    };
    return seconds(system) + seconds(own);
#else
    timespec now{};
    if (clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &now) != 0) {
        return 0.0;
    }
    return static_cast<double>(now.tv_sec) + static_cast<double>(now.tv_nsec) * 1e-9;
#endif
}

}  // namespace openmoo2::test
