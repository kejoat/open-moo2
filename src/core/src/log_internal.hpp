// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Internals shared by log.cpp, scopes.cpp and the crash handler. Everything here that is marked "crash-safe" uses
// no heap and no blocking locks, so it can run inside a signal handler or an SEH filter (best effort).

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace openmoo2::log::internal {

// Unbuffered text sink used by the crash path (a raw file handle writer).
struct RawOut {
    void* context = nullptr;
    void (*function)(void* context, std::string_view text) noexcept = nullptr;
    void operator()(std::string_view text) const noexcept { function(context, text); }
};

// Decimal / "0x..." hex text of a number in a caller-provided buffer (crash-safe).
using NumberBuffer = std::array<char, 24>;
std::string_view to_dec(std::uint64_t value, NumberBuffer& buffer) noexcept;
std::string_view to_hex(std::uint64_t value, NumberBuffer& buffer) noexcept;

// OS thread id without thread_local caching (crash-safe).
std::uint64_t os_thread_id() noexcept;

// Writes the scope stacks of all registered threads, the calling thread first (crash-safe; other threads' stacks
// are read while they may still run, so their entries can be torn in rare cases).
void write_all_scopes(const RawOut& out) noexcept;

// Writes the ring buffer lines, oldest first, one per line (crash-safe: tries the lock briefly, then reads anyway).
// Returns the number of lines written.
std::size_t write_recent_lines(const RawOut& out) noexcept;

// Shortens the user's home folder to "~" in place and returns the new length. No heap after the first call.
std::size_t hide_home(char* text, std::size_t size) noexcept;

// Leaves of every full path in a text only its last part, in place, and returns the new length: "/srv/Jane Doe/x.gam"
// reads "x.gam". It knows no list of folders, so it needs no lock and no heap (crash-safe) and also hides a folder
// nobody has named. A path without quotes reaches to ": " or the end of the line: rather too much is taken than a part
// of a name left. `cut`: the text goes on behind its end, so a path that is still open there is dropped as a whole.
std::size_t only_names(char* text, std::size_t size, bool cut) noexcept;

}  // namespace openmoo2::log::internal
