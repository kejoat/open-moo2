// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// For the tests of saving (#2840): everything that lies among the copies of a campaign, and an author who has seen the
// question about two versions before he answers it.
#include <filesystem>
#include <optional>
#include <utility>
#include <vector>

#include "openmoo2/editor/copies.hpp"
#include "openmoo2/editor/storage.hpp"
#include "openmoo2/editor/work.hpp"

namespace openmoo2::test {

struct Copy {
    std::filesystem::path file{};
    editor::KeptVersion version{};
};
// The whole copies, the newest first; not the state.
inline std::vector<Copy> copies_in(const std::filesystem::path& folder) {
    std::vector<Copy> out;
    for (const std::filesystem::path& file : editor::Copies{folder}.files()) {
        if (auto version = editor::read_version(file); version && version->kind != editor::VersionKind::saved) {
            out.push_back({.file = file, .version = std::move(*version)});
        }
    }
    return out;
}
inline bool same_files(const campaign::PackageFiles& a, const campaign::PackageFiles& b) {
    return editor::hashes_of(a) == editor::hashes_of(b);
}

// What the box shows; none = there is nothing to choose.
inline std::optional<editor::Choice> asked(editor::Storage& storage, const editor::Document& document) {
    auto found = storage.question(document);
    return found ? std::move(*found) : std::nullopt;
}
inline editor::ChangeResult answer(editor::Storage& storage, editor::Document& document, bool take,
                                   const editor::Moment& when) {
    (void)storage.question(document);
    return take ? storage.take_outside(document, when) : storage.keep_mine(document);
}
inline editor::Words answer(editor::Work& work, bool take) {
    (void)work.question();
    return take ? work.take_outside() : work.keep_mine();
}

}  // namespace openmoo2::test
