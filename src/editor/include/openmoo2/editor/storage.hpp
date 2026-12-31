// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The folder of the campaign that is edited (docs/design/campaign-editor-steps.md section 3.4, #1498). Everything is
// written beside the old file and takes its place in one step (core/safe_file.hpp), several files together through a
// note in the folder of the copies, so a full disk or a killed program leaves the campaign as it was or as it is to be.
// What another program has written meanwhile is never written over without a copy and the author's word.
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "openmoo2/campaign/package.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/editor/copies.hpp"
#include "openmoo2/editor/document.hpp"

namespace openmoo2::editor {

struct SaveResult {
    enum class State : std::uint8_t {
        saved,    // the folder holds the document; `files` = those that were written or taken away
        changed,  // another program has changed the folder: nothing was written (take_outside, keep_mine)
        failed,   // nothing was written, `why` says the reason
    };
    State state = State::saved;
    std::vector<std::string> files{};
    Words why{};
};

class Storage {
public:
    struct Opened;
    // Opens the campaign of a folder. `copies` = the folder for its older states, outside of the campaign; without one
    // no copies are made (the tool, which changes the layout only). A writing that was cut in two is finished first.
    [[nodiscard]] static Expected<Opened, std::vector<campaign::Problem>> open(
        const std::filesystem::path& folder, const std::optional<std::filesystem::path>& copies);

    // The files of a new campaign, for a folder that was made just now and is empty. After a fault nothing of them is
    // left.
    [[nodiscard]] static Expected<Storage, Words> create(const std::filesystem::path& folder,
                                                         const std::optional<std::filesystem::path>& copies,
                                                         const campaign::PackageFiles& files);

    // The files in which the folder differs from the document, as far as this program knows; none = all is saved.
    [[nodiscard]] std::vector<std::string> unsaved(const Document& document) const;
    // Writes what differs. Before the first writing of a day a copy of what is there is kept.
    [[nodiscard]] SaveResult save(const Document& document, const Moment& when);

    // Whether another program has changed the folder since it was read or written; also when it cannot be read.
    [[nodiscard]] bool changed_outside() const;
    // TAKE IT: the document becomes what the folder holds, as one step to undo; what it was goes to the copies.
    [[nodiscard]] ChangeResult take_outside(Document& document, const Moment& when);
    // KEEP MINE: what the folder holds goes to the copies, and the next save() writes over it.
    [[nodiscard]] ChangeResult keep_mine(const Moment& when);

    // The document goes to the copies as it is: the program ends, and the folder has a version of somebody else.
    [[nodiscard]] Expected<std::filesystem::path, Words> keep_version(const Document& document, const Moment& when);

    // What the author has to know of an interrupted saving, once; empty = nothing.
    [[nodiscard]] Words take_note() { return std::exchange(told_, {}); }

    [[nodiscard]] Copies* copies() noexcept { return copies_ ? &*copies_ : nullptr; }
    [[nodiscard]] const std::filesystem::path& folder() const noexcept { return folder_; }

private:
    Storage(std::filesystem::path folder, std::optional<Copies> copies)
        : folder_(std::move(folder)), copies_(std::move(copies)) {}
    // Finishes a writing that a stop has cut in two, when nobody else has touched the files since.
    // Why it could not be, empty = there is none any more.
    [[nodiscard]] Words finish_writing();
    [[nodiscard]] Words finish_for_others();
    // Makes the folder hold `after`; after a fault it holds what it had before.
    struct Replaced {
        std::optional<Words> fault{};
        bool half = false;  // a second fault: some files are new, some old
    };
    [[nodiscard]] Replaced replace_files(const campaign::PackageFiles& after, const std::vector<std::string>& names);

    std::filesystem::path folder_;
    std::optional<Copies> copies_;
    // The files with the last campaign.json that was here when it is missing: a copy is a whole campaign.
    [[nodiscard]] campaign::PackageFiles complete(campaign::PackageFiles files) const;

    campaign::PackageFiles known_{};  // what the folder holds, always as it is after the last thing done there
    std::string main_{};              // the campaign.json that keep_mine() did not find any more
    std::string copied_day_{};        // the day of work that has its copy
    std::string own_note_{};          // the mark of the last note this program has made
    Words told_{};
};

struct Storage::Opened {
    Storage storage;
    Document document;
};

}  // namespace openmoo2::editor
