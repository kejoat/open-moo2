// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The end of the Windows session (sign-out, shutdown, restart): Windows tells every window and ends the program soon
// after the answer. SDL has no event for it, so the message is read here (#603).
#include <functional>
#include <memory>

namespace openmoo2::platform {

// Calls `ended` when the session really ends, inside the message itself: the program may be gone right after it. Not
// called when another program stops the shutdown. Does nothing on other systems and without a window.
class SessionEndWatch {
public:
    // `native_window`: a HWND of the calling thread, which must outlive this object.
    SessionEndWatch(void* native_window, std::function<void()> ended);
    SessionEndWatch(const SessionEndWatch&) = delete;
    SessionEndWatch& operator=(const SessionEndWatch&) = delete;
    SessionEndWatch(SessionEndWatch&&) = delete;
    SessionEndWatch& operator=(SessionEndWatch&&) = delete;
    ~SessionEndWatch();
    [[nodiscard]] bool watching() const noexcept { return window_ != nullptr; }

private:
    void* window_ = nullptr;
    std::unique_ptr<std::function<void()>> ended_;  // its address is known to Windows
};

}  // namespace openmoo2::platform
