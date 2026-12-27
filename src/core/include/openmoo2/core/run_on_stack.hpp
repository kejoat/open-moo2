// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Work on a stack of a stated size (#159): what goes deep because a stranger wrote it must not depend on how much room
// the thread it is called from has left. On macOS a thread nobody states a size for has 512 KB, on Windows 1 MB.
#include <cstddef>
#include <functional>
#include <string>

namespace openmoo2 {

// Runs `work` on a thread of its own with `stack` bytes and waits for it. What `work` throws is thrown here. Returns
// why there was no such thread; then nothing has run. Empty = it has run.
[[nodiscard]] std::string run_on_stack(std::size_t stack, const std::function<void()>& work);

}  // namespace openmoo2
