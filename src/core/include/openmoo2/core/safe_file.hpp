// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Files that are replaced whole or not at all (#992): the new content is written beside the old file under a temporary
// name, the program waits until the disk has it, and then it takes the old one's place in one step. So neither a full
// disk nor a crash nor a power failure costs the file of before.
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace openmoo2 {

// What went wrong; the file of before is untouched and no temporary file is left behind.
enum class FileProblem : std::uint8_t {
    write,    // the new content could not be written: no room, no right to write in the folder
    replace,  // it could not take the old file's place: write-protected, or another program has it open
};

// Waits until the disk has everything written to the file. False = the disk said that it could not take it (full, a
// fault). A file system that cannot answer counts as true.
[[nodiscard]] bool flush_to_disk(const std::filesystem::path& file);

// The two steps for files that belong together. The first leaves `<file>.tmp`, the second puts it in the place of
// `file`; `drop_beside` takes a finished one away again.
[[nodiscard]] std::optional<FileProblem> write_beside(const std::filesystem::path& file,
                                                      std::span<const std::uint8_t> bytes);
[[nodiscard]] std::optional<FileProblem> take_place(const std::filesystem::path& file);
void drop_beside(const std::filesystem::path& file) noexcept;

// Both steps for one file.
[[nodiscard]] std::optional<FileProblem> replace_file(const std::filesystem::path& file,
                                                      std::span<const std::uint8_t> bytes);

// What a message says about a file of `bytes` bytes that was not written.
[[nodiscard]] std::string file_problem_text(FileProblem problem, std::size_t bytes);

// For tests only: as long as one lives, no more than `bytes` bytes fit on the disk, for everything this file writes.
class DiskFullAfter {
public:
    explicit DiskFullAfter(std::uint64_t bytes) noexcept;
    ~DiskFullAfter();
    DiskFullAfter(const DiskFullAfter&) = delete;
    DiskFullAfter& operator=(const DiskFullAfter&) = delete;
    DiskFullAfter(DiskFullAfter&&) = delete;
    DiskFullAfter& operator=(DiskFullAfter&&) = delete;
};

// The bytes of a text.
[[nodiscard]] std::span<const std::uint8_t> bytes_of(std::string_view text) noexcept;

}  // namespace openmoo2
