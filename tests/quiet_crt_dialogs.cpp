// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Windows debug builds: a failed assert, an STL debug check or abort() in a test must print to stderr and fail the
// test, never open a message box on the owner's desktop (tests run unattended, often while the owner works). The
// programs get the same settings from core's crash handler; the test executable does not install that handler.
#ifdef _WIN32
#include <crtdbg.h>
#include <windows.h>

#include <cstdlib>
#include <initializer_list>

namespace {

// Routes the C runtime's reports to stderr as soon as the program starts.
struct QuietCrtDialogs {
    QuietCrtDialogs() noexcept {
#ifdef _DEBUG  // the report functions are empty macros in release builds
        for (const int kind : {_CRT_WARN, _CRT_ERROR, _CRT_ASSERT}) {
            _CrtSetReportMode(kind, _CRTDBG_MODE_FILE | _CRTDBG_MODE_DEBUG);
            _CrtSetReportFile(kind, _CRTDBG_FILE_STDERR);
        }
#endif
        _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
        SetErrorMode(GetErrorMode() | SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    }
};

const QuietCrtDialogs g_quiet_crt_dialogs{};

}  // namespace
#endif
