// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Files that are replaced whole or not at all (#992): the new content is written beside the old file under a temporary
// name, the program waits until the disk has it, and then it takes the old one's place in one step. So neither a full
// disk nor a crash nor a power failure costs the file of before. And the rule for every file of the player (#1113,
// docs/design/held-files.md): what is there and cannot be read is neither missing nor damaged, and nothing is written
// over it; over a content the writer does not know, only with a copy beside it.
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/core/read_file.hpp"

namespace openmoo2 {

// What went wrong; the file of before is untouched and no temporary file is left behind.
enum class FileProblem : std::uint8_t {
    write,    // the new content could not be written: no room, no right to write in the folder
    replace,  // it could not take the old file's place: write-protected, or another program has it open
    held,     // the file of before cannot be read, so nothing is written over it
    copy,     // no copy of the file of before could be kept
};

// Waits until the disk has everything written to the file. False = the disk said that it could not take it (full, a
// fault). A file system that cannot answer counts as true.
[[nodiscard]] bool flush_to_disk(const std::filesystem::path& file);
// The same for the names in a folder, after a rename or a new file. Windows keeps their order by itself: always true.
[[nodiscard]] bool flush_folder(const std::filesystem::path& folder);

// The two steps for files that belong together. The first leaves `<file>.tmp`, the second puts it in the place of
// `file`; `drop_beside` takes a finished one away again. Windows refuses the second while anybody has one of the two
// open, if only to read it (another run of the program, a virus scanner): it is tried again until `patience` is over,
// as for reading. Nobody waits for a write-protected file or a folder in its place.
[[nodiscard]] std::optional<FileProblem> write_beside(const std::filesystem::path& file,
                                                      std::span<const std::uint8_t> bytes);
[[nodiscard]] std::optional<FileProblem> take_place(const std::filesystem::path& file,
                                                    std::chrono::milliseconds patience = kPatience);
void drop_beside(const std::filesystem::path& file) noexcept;

// Both steps for one file.
[[nodiscard]] std::optional<FileProblem> replace_file(const std::filesystem::path& file,
                                                      std::span<const std::uint8_t> bytes,
                                                      std::chrono::milliseconds patience = kPatience);

// Makes a file under a name that nobody has, whole or not at all. FileProblem::held = the name is taken; whatever has
// it stays as it is.
[[nodiscard]] std::optional<FileProblem> make_file(const std::filesystem::path& file,
                                                   std::span<const std::uint8_t> bytes,
                                                   std::chrono::milliseconds patience = kPatience);

// Replaces a file with a temporary name of this very call, for a folder in which others write, too: what is called
// `<file>.tmp` there is theirs. One that a stop leaves behind stays. `ready` is asked right before each try to take the
// old one's place; false = it is left as it is, and that is FileProblem::held.
[[nodiscard]] std::optional<FileProblem> replace_file_when(const std::filesystem::path& file,
                                                           std::span<const std::uint8_t> bytes,
                                                           const std::function<bool()>& ready,
                                                           std::chrono::milliseconds patience = kPatience);

// Makes a file that is not there yet, whole or not at all. One that is there stays as it is, also when another program
// has made it in the same moment: that is no problem either, so read the file afterwards.
[[nodiscard]] std::optional<FileProblem> create_file(const std::filesystem::path& file,
                                                     std::span<const std::uint8_t> bytes,
                                                     std::chrono::milliseconds patience = kPatience);

// Gives a file another name in the same folder, and never over a file that has it. False = not done; `ec` empty: the
// name is taken. (On a disk without second names, outside of Windows, somebody can take it in the very same moment.)
[[nodiscard]] bool move_to_free_name(const std::filesystem::path& from, const std::filesystem::path& to,
                                     std::error_code& ec);

// Keeps `bytes`, what `file` holds now, beside it as `<name>-old<ending>`, then `-old-2` and so on. A copy that has
// these very bytes already is enough. The error text when none can be kept.
struct OldCopy {
    std::filesystem::path file{};
    bool made = false;  // by this call
};
[[nodiscard]] Expected<OldCopy, std::string> keep_old_copy(const std::filesystem::path& file,
                                                           std::span<const std::uint8_t> bytes);

// The same for a file that is too large to be read: it is given that name. The new name, or the error text.
[[nodiscard]] Expected<std::filesystem::path, std::string> set_aside(const std::filesystem::path& file);

// replace_file by the rule above. `known`: what the writer read there and understood; nullopt = nothing, e.g. a damaged
// file. When the file holds anything else now, a copy is kept first. `patience`: for reading and for replacing.
[[nodiscard]] std::optional<FileProblem> replace_known_file(const std::filesystem::path& file,
                                                            std::optional<std::span<const std::uint8_t>> known,
                                                            std::span<const std::uint8_t> bytes,
                                                            std::chrono::milliseconds patience = {});

// What a message says about a file of `bytes` bytes that was not written.
[[nodiscard]] std::string file_problem_text(FileProblem problem, std::size_t bytes);

// For tests only: as long as one lives, no more than `bytes` bytes fit on the disk, for everything this file writes.
class DiskFullAfter {
public:
    explicit DiskFullAfter(std::uint64_t bytes) noexcept;
    // The same for the files of this name only.
    DiskFullAfter(std::uint64_t bytes, std::filesystem::path only);
    ~DiskFullAfter();
    DiskFullAfter(const DiskFullAfter&) = delete;
    DiskFullAfter& operator=(const DiskFullAfter&) = delete;
    DiskFullAfter(DiskFullAfter&&) = delete;
    DiskFullAfter& operator=(DiskFullAfter&&) = delete;

private:
    std::filesystem::path only_{};
};

// One wait before a further try at a file another program holds; false = `until` is reached.
[[nodiscard]] bool wait_for_next_try(std::chrono::steady_clock::time_point until);

// For tests only: as long as one lives, every such wait (take_place, create_file, reading with patience, loading a save
// patiently) calls `next` instead; false = the patience is over. So a test counts tries and does not depend on a clock.
class InsteadOfWaiting {
public:
    using Until = std::chrono::steady_clock::time_point;
    explicit InsteadOfWaiting(std::function<bool()> next);
    // `next` also hears until when the program would have waited: whoever has no patience names a moment that is over.
    explicit InsteadOfWaiting(std::function<bool(Until)> next);
    ~InsteadOfWaiting();
    InsteadOfWaiting(const InsteadOfWaiting&) = delete;
    InsteadOfWaiting& operator=(const InsteadOfWaiting&) = delete;
    InsteadOfWaiting(InsteadOfWaiting&&) = delete;
    InsteadOfWaiting& operator=(InsteadOfWaiting&&) = delete;

private:
    std::function<bool(Until)> next_;
};

// For tests only: as long as one lives, `then` is called each time a file has got its new content, with its name. So a
// test can end the program between any two writes.
class AfterEachWrite {
public:
    explicit AfterEachWrite(std::function<void(const std::filesystem::path&)> then);
    ~AfterEachWrite();
    AfterEachWrite(const AfterEachWrite&) = delete;
    AfterEachWrite& operator=(const AfterEachWrite&) = delete;
    AfterEachWrite(AfterEachWrite&&) = delete;
    AfterEachWrite& operator=(AfterEachWrite&&) = delete;

private:
    std::function<void(const std::filesystem::path&)> then_;
};

// For tests only: as long as one lives, flush_to_disk and flush_folder ask `answer` instead of the disk. So a test
// knows what a power failure would cost, and can be a disk that takes nothing.
class InsteadOfFlush {
public:
    explicit InsteadOfFlush(std::function<bool(const std::filesystem::path&)> answer);
    ~InsteadOfFlush();
    InsteadOfFlush(const InsteadOfFlush&) = delete;
    InsteadOfFlush& operator=(const InsteadOfFlush&) = delete;
    InsteadOfFlush(InsteadOfFlush&&) = delete;
    InsteadOfFlush& operator=(InsteadOfFlush&&) = delete;

private:
    std::function<bool(const std::filesystem::path&)> answer_;
};

// The bytes of a text.
[[nodiscard]] std::span<const std::uint8_t> bytes_of(std::string_view text) noexcept;

}  // namespace openmoo2
