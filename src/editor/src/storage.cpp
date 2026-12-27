// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Reading and writing the folder of a campaign (storage.hpp).
#include "openmoo2/editor/storage.hpp"

#include <algorithm>
#include <format>
#include <iterator>
#include <set>
#include <system_error>
#include <utility>

#include "openmoo2/core/folder_lock.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/read_file.hpp"
#include "openmoo2/core/safe_file.hpp"
#include "openmoo2/core/sha256.hpp"
#include "openmoo2/core/utf8.hpp"

namespace openmoo2::editor {
namespace {

namespace fs = std::filesystem;
using campaign::PackageFiles;
using campaign::Problem;

constexpr std::string_view kMain = "campaign.json";

// The names of the files that are not the same in both, the texts first: campaign.json names them.
std::vector<std::string> differing(const PackageFiles& a, const PackageFiles& b) {
    std::set<std::string> names;
    for (const auto& [x, y] : {std::pair{&a, &b}, std::pair{&b, &a}}) {
        for (const auto& [name, text] : x->files) {
            if (const std::string* other = y->find(name); other == nullptr || *other != text) {
                names.insert(name);
            }
        }
    }
    std::vector<std::string> out;
    std::ranges::copy_if(names, std::back_inserter(out), [](const std::string& n) { return n != kMain; });
    if (names.contains(std::string{kMain})) {
        out.emplace_back(kMain);
    }
    return out;
}

Words why(std::string_view name, FileProblem problem, std::size_t bytes) {
    const bool full = problem == FileProblem::write;
    return {.en = std::format("{}: {}", name, file_problem_text(problem, bytes)),
            .de = full ? std::format("{}: {} Bytes lassen sich nicht schreiben. Ist der Datenträger voll, oder ist der "
                                     "Ordner gesperrt?",
                                     name, bytes)
                       : std::format("{}: Die Datei lässt sich nicht ersetzen. Ist sie schreibgeschützt, oder hat ein "
                                     "anderes Programm sie offen?",
                                     name)};
}

// Whether the file holds what we know of it (nullptr = it is not there). Looked at right before it is replaced: what
// another program has written in this very moment is not written over.
std::optional<Words> as_known(const fs::path& folder, const std::string& name, const std::string* known) {
    const fs::path file = folder / path_from_text(name);
    std::error_code ec;
    if (fs::is_symlink(fs::symlink_status(file, ec))) {
        return Words{
            .en = std::format("{} is a link to another file; nothing is written there", name),
            .de = std::format("{} ist eine Verknüpfung zu einer anderen Datei; dort wird nichts geschrieben", name)};
    }
    const auto there = read_file_text(file, campaign::kMaxTextFile, kPatience);
    if (there ? known != nullptr && *there == *known
              : known == nullptr && there.error().why == ReadError::Why::missing) {
        return std::nullopt;
    }
    return why(name, FileProblem::held, 0);
}

// Writes the new content beside the file.
std::optional<Words> prepare(const fs::path& folder, const std::string& name, const std::string& text) {
    const fs::path file = folder / path_from_text(name);
    std::error_code ec;
    BeforeEachStep::now();
    fs::create_directories(file.parent_path(), ec);
    const auto problem = write_beside(file, bytes_of(text));
    return problem ? std::optional{why(name, *problem, text.size())} : std::nullopt;
}

// Puts what stands beside the file into its place, or takes the file away (`text` = nullptr).
std::optional<Words> put(const fs::path& folder, const std::string& name, const std::string* text,
                         const std::string* known) {
    const fs::path file = folder / path_from_text(name);
    BeforeEachStep::now();
    if (auto fault = as_known(folder, name, known)) {
        return fault;
    }
    if (text == nullptr) {
        std::error_code ec;
        fs::remove(file, ec);
        return fs::exists(file, ec) ? std::optional{why(name, FileProblem::replace, 0)} : std::nullopt;
    }
    const auto problem = take_place(file);
    return problem ? std::optional{why(name, *problem, text->size())} : std::nullopt;
}

// Notes what a file holds now.
void note(PackageFiles& files, const std::string& name, const std::string* text) {
    std::erase_if(files.files, [&](const auto& f) { return f.first == name; });
    if (text != nullptr) {
        files.files.emplace_back(name, *text);
        std::ranges::sort(files.files);
    }
}

}  // namespace

Expected<Storage::Opened, std::vector<Problem>> Storage::open(const fs::path& folder,
                                                              const std::optional<fs::path>& copies) {
    const auto refuse = [](std::string text) {
        std::vector<Problem> one;
        one.push_back({.file = std::string{kMain}, .text = std::move(text)});
        return Unexpected{std::move(one)};
    };
    if (copies && is_inside(*copies, folder)) {
        return refuse(std::format("the folder of the copies, {}, lies inside the campaign", log::path_str(*copies)));
    }
    Storage storage{folder, copies ? std::optional{Copies{*copies}} : std::nullopt};
    const FolderLock alone{folder};
    if (const Words fault = storage.finish_writing(); !fault.en.empty()) {
        return refuse(std::format("the last writing was interrupted and could not be finished: {}", fault.en));
    }
    auto files = campaign::read_folder(folder);
    if (!files) {
        return refuse(files.error());
    }
    auto document = Document::open(*files);
    if (!document) {
        return Unexpected{document.error()};
    }
    storage.known_ = std::move(*files);
    OPENMOO2_LOG_INFO("editor", "'{}' opened: {} files", log::path_str(folder), storage.known_.files.size());
    return Opened{.storage = std::move(storage), .document = std::move(*document)};
}

Words Storage::finish_writing() {
    const auto writing = copies_ ? copies_->unfinished() : std::nullopt;
    if (!writing) {
        return {};
    }
    // Each file must be what it was or what it was to become; else somebody has worked on it since.
    const auto there = campaign::read_folder(folder_);
    if (!there) {
        return {.en = there.error(), .de = there.error()};
    }
    std::set<std::string> names;
    for (const auto& [name, text] : there->files) {
        names.insert(name);
    }
    for (const auto& [name, hash] : writing->before) {
        names.insert(name);
    }
    const bool ours = std::ranges::all_of(names, [&](const std::string& name) {
        const std::string *now = there->find(name), *after = writing->after.find(name);
        const auto before = writing->before.find(name);
        const bool as_after = now != nullptr ? after != nullptr && *now == *after : after == nullptr;
        return as_after || (now != nullptr && before != writing->before.end() && sha256_hex(*now) == before->second);
    });
    if (ours) {
        known_ = *there;
        if (const Replaced done = replace_files(writing->after, differing(*there, writing->after)); done.fault) {
            return *done.fault;
        }
        OPENMOO2_LOG_INFO("editor", "an unfinished writing of '{}' is finished", log::path_str(folder_));
    } else if (const auto kept = copies_->keep(writing->after, CopyKind::outside, now()); !kept) {
        return {.en = kept.error(), .de = kept.error()};  // the note is the only place that has it
    }
    copies_->finished();
    return {};
}

std::vector<std::string> Storage::unsaved(const Document& document) const {
    return differing(known_, document.files());
}

Storage::Replaced Storage::replace_files(const PackageFiles& after, const std::vector<std::string>& names) {
    // First everything is written beside the old files. Only that needs room on the disk.
    const auto drop_all = [&] {
        for (const std::string& name : names) {
            drop_beside(folder_ / path_from_text(name));
        }
    };
    for (const std::string& name : names) {
        if (const std::string* text = after.find(name)) {
            if (auto fault = prepare(folder_, name, *text)) {
                drop_all();
                return {.fault = std::move(fault)};
            }
        }
    }
    // Then one after the other takes its place.
    const PackageFiles before = known_;
    for (std::size_t i = 0; i < names.size(); ++i) {
        const std::string* text = after.find(names[i]);
        Replaced out{.fault = put(folder_, names[i], text, before.find(names[i]))};
        if (!out.fault) {
            note(known_, names[i], text);
            continue;
        }
        drop_all();
        // Back to what was there, so the files still belong together.
        for (std::size_t k = 0; k < i; ++k) {
            const std::string *old = before.find(names[k]), *now = after.find(names[k]);
            auto worse = old != nullptr ? prepare(folder_, names[k], *old) : std::nullopt;
            worse = worse ? worse : put(folder_, names[k], old, now);
            if (worse) {
                OPENMOO2_LOG_ERROR("editor", "'{}' is half written: {}", log::path_str(folder_), worse->en);
                out.half = true;
                continue;
            }
            note(known_, names[k], old);
        }
        return out;
    }
    return {};
}

SaveResult Storage::save(const Document& document, const Moment& when) {
    const PackageFiles after = document.files();
    const FolderLock alone{folder_};
    std::error_code ec;
    if (const auto there = campaign::read_folder(folder_); !there && fs::exists(folder_ / kMain, ec)) {
        return {.state = SaveResult::State::failed,
                .why = {.en = there.error(),
                        .de = std::format("Die Dateien lassen sich gerade nicht lesen ({}).", there.error())}};
    } else if (!there ? !known_.files.empty() : !differing(known_, *there).empty()) {
        return {.state = SaveResult::State::changed,
                .why = {.en = "The files were changed by another program.",
                        .de = "Die Dateien wurden von einem anderen Programm geändert."}};
    }
    std::vector<std::string> names = differing(known_, after);
    if (names.empty()) {
        return {};
    }
    const auto failed = [](Words words) {
        OPENMOO2_LOG_WARN("editor", "not saved: {}", words.en);
        return SaveResult{.state = SaveResult::State::failed, .why = std::move(words)};
    };
    const auto no_copy = [](const std::string& reason) {
        return Words{
            .en = reason,
            .de = std::format("Es ließ sich keine Kopie anlegen ({}), darum wurde nichts geschrieben.", reason)};
    };
    if (copies_ && copied_day_ != when.date() && !known_.files.empty()) {
        if (const auto kept = copies_->keep(known_, CopyKind::day, when); !kept) {
            return failed(no_copy(kept.error()));
        }
        copied_day_ = when.date();
    }
    const bool several = copies_ && names.size() > 1;
    if (several) {
        Copies::Unfinished writing{.after = after};
        for (const auto& [name, text] : known_.files) {
            writing.before[name] = sha256_hex(text);
        }
        if (const std::string fault = copies_->begin(writing, when); !fault.empty()) {
            return failed(no_copy(fault));
        }
    }
    Replaced done = replace_files(after, names);
    if (several && !done.half) {
        copies_->finished();
    }
    if (done.fault) {
        return failed(std::move(*done.fault));
    }
    OPENMOO2_LOG_DEBUG("editor", "'{}' saved: {} files", log::path_str(folder_), names.size());
    return {.files = std::move(names)};
}

bool Storage::changed_outside() const {
    const auto there = campaign::read_folder(folder_);
    if (!there) {
        // Gone altogether: it is written anew, as after keep_mine().
        std::error_code ec;
        return !known_.files.empty() || fs::exists(folder_ / kMain, ec);
    }
    return !differing(known_, *there).empty();
}

ChangeResult Storage::take_outside(Document& document, const Moment& when) {
    auto there = campaign::read_folder(folder_);
    if (!there) {
        return Unexpected{there.error()};
    }
    // Is it a campaign at all? Asked before anything is kept or changed.
    if (const auto other = Document::open(*there); !other) {
        return Unexpected{campaign::sentences_of(other.error())};
    }
    if (copies_) {
        if (const auto kept = copies_->keep(document.files(), CopyKind::outside, when); !kept) {
            return Unexpected{kept.error()};
        }
    }
    if (auto done = document.take("the files changed by another program", *there); !done) {
        return done;
    }
    known_ = std::move(*there);
    return std::monostate{};
}

ChangeResult Storage::keep_mine(const Moment& when) {
    auto there = campaign::read_folder(folder_);
    std::error_code ec;
    if (!there) {
        if (fs::exists(fs::symlink_status(folder_ / kMain, ec))) {
            return Unexpected{there.error()};  // it is there and cannot be kept, so it is not written over
        }
        known_ = {};
        return std::monostate{};
    }
    if (!copies_) {
        return Unexpected<std::string>{"there is no folder for a copy of the other files"};
    }
    if (const auto kept = copies_->keep(*there, CopyKind::outside, when); !kept) {
        return Unexpected{kept.error()};
    }
    known_ = std::move(*there);
    return std::monostate{};
}

}  // namespace openmoo2::editor
