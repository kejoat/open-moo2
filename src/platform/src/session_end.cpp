// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The end of the Windows session (session_end.hpp): a second procedure in front of the window's own.
#include "openmoo2/platform/session_end.hpp"

#include <exception>
#include <utility>

#include "openmoo2/core/log.hpp"

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
// commctrl.h needs windows.h first.
#include <commctrl.h>
#endif

namespace openmoo2::platform {

#if defined(_WIN32)
namespace {

constexpr UINT_PTR kWatchId = 1;

// Every message goes on to the window's own procedure.
LRESULT CALLBACK watch_proc(HWND window, UINT message, WPARAM w, LPARAM l, UINT_PTR /*id*/, DWORD_PTR data) {
    if (message == WM_ENDSESSION && w != FALSE) {
        OPENMOO2_LOG_INFO("platform", "the Windows session ends");
        const auto& ended = *reinterpret_cast<const std::function<void()>*>(data);  // NOLINT
        try {
            if (ended) {
                ended();
            }
        } catch (const std::exception& e) {  // must not go through the system's own code
            OPENMOO2_LOG_ERROR("platform", "the end of the session: {}", e.what());
        }
    }
    return DefSubclassProc(window, message, w, l);
}

}  // namespace

SessionEndWatch::SessionEndWatch(void* native_window, std::function<void()> ended)
    : ended_(std::make_unique<std::function<void()>>(std::move(ended))) {
    auto* window = static_cast<HWND>(native_window);
    if (window == nullptr) {
        return;
    }
    if (SetWindowSubclass(window, watch_proc, kWatchId, reinterpret_cast<DWORD_PTR>(ended_.get())) ==
        FALSE) {  // NOLINT
        OPENMOO2_LOG_WARN("platform", "the end of the Windows session is not watched (error {})", GetLastError());
        return;
    }
    window_ = native_window;
}

SessionEndWatch::~SessionEndWatch() {
    if (window_ != nullptr) {
        RemoveWindowSubclass(static_cast<HWND>(window_), watch_proc, kWatchId);
    }
}
#else
SessionEndWatch::SessionEndWatch(void* /*native_window*/, std::function<void()> ended)
    : ended_(std::make_unique<std::function<void()>>(std::move(ended))) {}

SessionEndWatch::~SessionEndWatch() = default;
#endif

}  // namespace openmoo2::platform
