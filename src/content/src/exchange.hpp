// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The files of an earlier import give their places to those of a new one, all or none (#584, #2544). At every moment
// one of the two games is complete, spread over at most two folders: a file is moved, never copied over another one,
// and nothing is removed before the exchange has ended. What lies where says in which state it is; the table is in
// docs/design/first-start.md. Whoever calls this holds the data folder (FolderLock).
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <set>
#include <string>

#include "openmoo2/content/importer.hpp"
#include "openmoo2/core/read_file.hpp"

namespace openmoo2::content {

// Renames; a file that another program holds for a moment (a virus scanner) gets some more tries.
void move_file(const std::filesystem::path& from, const std::filesystem::path& to,
               std::chrono::steady_clock::time_point until = std::chrono::steady_clock::now() + kPatience);
// The name a file has until it is complete, and writing one that way.
[[nodiscard]] std::filesystem::path with_part(std::filesystem::path target);
void write_atomically(const std::filesystem::path& target, const std::string& text);
// The file exists with this size and hash.
[[nodiscard]] bool file_is(const std::filesystem::path& p, std::uint64_t size, const std::string& sha);
// The archives a list names; names that would leave the folder are left out.
[[nodiscard]] std::set<std::string> listed_files(const Manifest& m);

// Before an import: whatever an earlier one has left is brought to its end. Throws when another program holds a file
// of it: then nothing may be written, for that file may be the last copy.
void settle_data(const std::filesystem::path& dir);

// The files `staged`, complete and checked, take the places of the old ones; `list` is the new list. Files that the new
// import does not have go, all of them only when the disk has the new game. Anything that fails turns the exchange
// round, and what then cannot go back does so with the next start or import. Returns how many old files went without a
// new one.
std::size_t exchange_data(const std::filesystem::path& dir, const std::string& list,
                          const std::set<std::string>& staged);

}  // namespace openmoo2::content
