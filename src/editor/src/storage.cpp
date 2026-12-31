// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Reading and writing the folder of a campaign (storage.hpp).
#include "openmoo2/editor/storage.hpp"

#include <algorithm>
#include <chrono>
#include <format>
#include <iterator>
#include <random>
#include <set>
#include <system_error>
#include <utility>

#include "file_words.hpp"
#include "openmoo2/campaign/script.hpp"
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

// Whether the file holds what we know of it (nullptr = it is not there). Looked at right before it is replaced: what
// another program has written in this very moment is not written over.
std::optional<Words> as_known(const fs::path& folder, const std::string& name, const std::string* known) {
    const fs::path file = folder / path_from_text(name);
    if (campaign::is_link(file) || (file.parent_path() != folder && campaign::is_link(file.parent_path()))) {
        return Words{std::format("{} is a link to another file; nothing is written there", name),
                     std::format("{} ist eine Verknüpfung zu einer anderen Datei; dort wird nichts geschrieben", name)};
    }
    const auto there = read_file_text(file, campaign::kMaxTextFile, kPatience);
    if (there ? known != nullptr && *there == *known
              : known == nullptr && there.error().why == ReadError::Why::missing) {
        return std::nullopt;
    }
    return there ? Words{std::format("{} was changed by another program just now; nothing is written over it", name),
                         std::format("{} wurde gerade von einem anderen Programm geändert; nichts wird überschrieben",
                                     name)}
                 : Words{std::format("{} is missing or cannot be read just now; nothing was written", name),
                         std::format("{} fehlt oder lässt sich gerade nicht lesen; es wurde nichts geschrieben", name)};
}

// Writes the new content beside the file.
std::optional<Words> prepare(const fs::path& folder, const std::string& name, const std::string& text) {
    const fs::path file = folder / path_from_text(name);
    std::error_code ec;
    BeforeEachStep::now();
    fs::create_directories(file.parent_path(), ec);
    const auto problem = write_beside(file, bytes_of(text));
    return problem ? std::optional{file_words(name, *problem, text.size())} : std::nullopt;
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
        return fs::exists(file, ec) ? std::optional{file_words(name, FileProblem::replace, 0)} : std::nullopt;
    }
    const auto problem = take_place(file);
    return problem ? std::optional{file_words(name, *problem, text->size())} : std::nullopt;
}

// Why the files of the folder are not read, in both languages: `en` was said just now, for the German words it is asked
// again. When it can be read by then, a sentence without the cause stands there.
Words not_read(const fs::path& folder, const std::string& en) {
    const auto again = campaign::read_parts(folder, true);
    return {en, again ? std::string{"Eine Datei der Kampagne war gerade nicht lesbar."} : again.error()};
}

// Whoever reads the folder to write over it, or to take what is there, does it alone: no other program at this computer
// writes meanwhile, also none of somebody else who is signed in, too (#2740). A folder that cannot be locked at all is
// used without: nobody could save there else, and right before a file is replaced it is looked at once more.
class Alone {
public:
    explicit Alone(const fs::path& folder, std::chrono::milliseconds patience = kMostWait)
        : lock_(folder, patience, FolderLock::Reach::computer) {}
    // Why nothing can be done now, empty = it can.
    [[nodiscard]] Words fault() const {
        return lock_.busy()
                   ? Words{"Another program is writing there just now.", "Dort schreibt gerade ein anderes Programm."}
                   : Words{};
    }

private:
    // Writing a campaign takes milliseconds, the page stands still meanwhile, and saving is tried again by itself.
    static constexpr std::chrono::milliseconds kMostWait{1000};
    FolderLock lock_;
};

// The files as they lie there, each looked at by itself. In a saving that was cut in two old and new ones lie beside
// each other: together they may be more than a campaign may have, and must be told apart all the same (#2788).
Expected<PackageFiles, Words> read_each(const fs::path& folder) {
    PackageFiles out;
    Words fault;
    const auto take = [&](const std::string& name) {
        auto text = read_file_text(folder / path_from_text(name), campaign::kMaxTextFile, kPatience);
        if (text) {
            out.files.emplace_back(name, std::move(*text));
        } else if (text.error().why != ReadError::Why::missing) {
            fault = {std::format("{} cannot be read just now", name),
                     std::format("{} lässt sich gerade nicht lesen", name)};
        }
    };
    // What is behind a link belongs to somebody else, as for the game.
    for (const char* name : {"campaign.json", "text", "script"}) {
        if (campaign::is_link(folder / name)) {
            return Unexpected{Words{std::format("{} is a link to another place", name),
                                    std::format("{} ist eine Verknüpfung zu einem anderen Ort", name)}};
        }
    }
    take(std::string{kMain});
    if (!campaign::is_link(folder / path_from_text(campaign::kScriptFile))) {
        take(std::string{campaign::kScriptFile});
    }
    std::error_code ec;
    for (auto it = fs::directory_iterator(folder / "text", ec); !ec && it != fs::directory_iterator();
         it.increment(ec)) {
        const std::string name = "text/" + listed_name(it->path()).value_or("");
        constexpr std::string_view kFolder = "text/", kEnding = ".json";
        if (name.ends_with(kEnding) &&
            campaign::text_file_name(
                std::string_view{name}.substr(kFolder.size(), name.size() - kFolder.size() - kEnding.size())) == name &&
            !campaign::is_link(it->path())) {
            take(name);
        }
    }
    if (ec && ec != std::errc::no_such_file_or_directory) {
        fault = {"the folder of the texts cannot be read just now",
                 "der Ordner der Texte lässt sich gerade nicht lesen"};
    }
    if (!fault.empty()) {
        return Unexpected{std::move(fault)};
    }
    std::ranges::sort(out.files);
    return out;
}
// The same as the game reads them; when it does not take them together, one by one.
Expected<PackageFiles, Words> read_there(const fs::path& folder) {
    auto parts = campaign::read_parts(folder);
    if (parts) {
        return std::move(*parts);
    }
    auto each = read_each(folder);
    return each ? std::move(each) : Expected<PackageFiles, Words>{Unexpected{not_read(folder, parts.error())}};
}

// A mark for a note, never the same twice.
std::string new_mark() {
    std::random_device chance;
    return std::format("{:08x}{:08x}{:08x}", chance(), chance(), chance());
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
    const auto refuse = [](std::string en, std::string de) {
        std::vector<Problem> one;
        one.push_back(cannot_open(std::move(en), std::move(de)));
        return Unexpected{std::move(one)};
    };
    if (copies && is_inside(*copies, folder)) {
        return refuse(std::format("the folder of the copies, {}, lies inside the campaign", log::path_str(*copies)),
                      std::format("Der Ordner der Kopien, {}, liegt in der Kampagne.", log::path_str(*copies)));
    }
    Storage storage{folder, copies ? std::optional{Copies{*copies}} : std::nullopt};
    const Alone alone{folder};
    if (Words fault = alone.fault(); !fault.empty()) {
        return refuse(std::move(fault.en), std::move(fault.de));
    }
    if (const Words fault = storage.finish_writing(); !fault.en.empty()) {
        return refuse(std::format("the last writing was interrupted and could not be finished: {}", fault.en),
                      std::format("Das letzte Speichern wurde unterbrochen und ließ sich nicht beenden: {}", fault.de));
    }
    // This very folder: read_folder() would look beside a name that is none.
    auto files = campaign::read_parts(folder);
    if (!files) {
        const Words fault = not_read(folder, files.error());
        return refuse(fault.en, std::format("Die Kampagne lässt sich nicht lesen ({}).", fault.de));
    }
    auto document = Document::open(*files);
    if (!document) {
        return Unexpected{document.error()};
    }
    storage.known_ = std::move(*files);
    OPENMOO2_LOG_INFO("editor", "'{}' opened: {} files", log::path_str(folder), storage.known_.files.size());
    return Opened{.storage = std::move(storage), .document = std::move(*document)};
}

// The files of a new campaign, for a folder that was made just now. What they are to be is what is known of them: when
// somebody else writes there in the same moment, the next saving sees it (#2755). A name that somebody else has taken
// first is not written over, and after a fault only files that still are our own go again (#2785).
Expected<Storage, Words> Storage::create(const fs::path& folder, const std::optional<fs::path>& copies,
                                         const PackageFiles& files) {
    Storage out{folder, copies ? std::optional{Copies{*copies}} : std::nullopt};
    const Alone alone{folder};
    if (Words fault = alone.fault(); !fault.empty()) {
        return Unexpected{std::move(fault)};
    }
    // campaign.json comes last: without it the folder is no campaign.
    std::vector<const std::pair<std::string, std::string>*> order;
    for (const auto& file : files.files) {
        order.push_back(&file);
    }
    std::ranges::stable_sort(order, {}, [](const auto* file) { return file->first == kMain; });
    const auto still_ours = [&](const auto& file) {
        const auto now = read_file_text(folder / path_from_text(file.first), file.second.size() + 1, kPatience);
        return now && *now == file.second;
    };
    for (std::size_t i = 0; i < order.size(); ++i) {
        const auto& [name, text] = *order[i];
        const fs::path file = folder / path_from_text(name);
        std::error_code ec;
        BeforeEachStep::now();
        fs::create_directories(file.parent_path(), ec);
        const auto problem = campaign::is_link(file.parent_path()) ? std::optional{FileProblem::write}
                                                                   : create_file(file, bytes_of(text));
        if (problem || !still_ours(*order[i])) {
            Words fault = problem ? file_words(name, *problem, text.size())
                                  : Words{std::format("{}: another program has written there just now", name),
                                          std::format("{}: Dort hat gerade ein anderes Programm geschrieben", name)};
            for (std::size_t k = 0; k < i; ++k) {
                if (still_ours(*order[k])) {
                    fs::remove(folder / path_from_text(order[k]->first), ec);
                }
            }
            return Unexpected{std::move(fault)};
        }
    }
    BeforeEachStep::now();
    out.known_ = files;
    return out;
}

// What another program was stopped at while saving is finished first, or kept among the copies, before this one reads
// the files or writes over them. For this one that is a change from outside: what it knows stays what it knew (#2753).
Words Storage::finish_for_others() {
    const auto writing = copies_ ? copies_->unfinished() : std::nullopt;
    if (!writing || (!own_note_.empty() && writing->mark == own_note_)) {
        return {};
    }
    PackageFiles known = known_;
    Words fault = finish_writing();
    known_ = std::move(known);
    return fault;
}

Expected<fs::path, Words> Storage::keep_version(const Document& document, const Moment& when) {
    if (!copies_) {
        return Unexpected{Words{"There is no folder for copies.", "Es gibt keinen Ordner für Kopien."}};
    }
    const Alone alone{folder_, FolderLock::kWait};  // the program ends: nobody will try it again
    if (Words fault = alone.fault(); !fault.empty()) {
        return Unexpected{std::move(fault)};
    }
    return copies_->keep(document.files(), CopyKind::outside, when);
}

Words Storage::finish_writing() {
    const auto writing = copies_ ? copies_->unfinished() : std::nullopt;
    if (!writing) {
        return {};
    }
    // Each file must be what it was or what it was to become; else somebody has worked on it since, also
    // by taking away one that was there.
    const auto there = read_each(folder_);
    if (!there) {
        return there.error();
    }
    std::set<std::string> names;
    for (const auto& [name, text] : there->files) {
        names.insert(name);
    }
    for (const auto& [name, hash] : writing->before) {
        names.insert(name);
    }
    const bool ours = writing->whole && std::ranges::all_of(names, [&](const std::string& name) {
                          const std::string *now = there->find(name), *after = writing->after.find(name);
                          const auto before = writing->before.find(name);
                          const bool as_after = now != nullptr ? after != nullptr && *now == *after : after == nullptr;
                          return as_after || (now != nullptr && before != writing->before.end() &&
                                              sha256_hex(*now) == before->second);
                      });
    if (ours) {
        known_ = *there;
        if (const Replaced done = replace_files(writing->after, differing(*there, writing->after)); done.fault) {
            return *done.fault;
        }
        OPENMOO2_LOG_INFO("editor", "an unfinished writing of '{}' is finished", log::path_str(folder_));
    } else if (const auto kept = copies_->keep(writing->after, CopyKind::outside, now()); !kept) {
        return kept.error();  // the note is the only place that has it
    } else {
        // Both stay, and the author is told: which of them is right only he can say.
        OPENMOO2_LOG_WARN("editor", "an unfinished writing of '{}' lies in '{}': {}", log::path_str(folder_),
                          log::path_str(*kept), writing->whole ? "changed since" : "its note was damaged");
        told_ = {
            "The last saving was interrupted and could not be finished. What was to be saved lies among the copies; "
            "look whether the texts of the campaign are the ones you want.",
            "Das letzte Speichern wurde unterbrochen und ließ sich nicht beenden. Was gespeichert werden sollte, "
            "liegt bei den Kopien; sieh nach, ob die Texte der Kampagne die richtigen sind."};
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
    const Alone alone{folder_};
    if (Words fault = alone.fault(); !fault.empty()) {
        return {.state = SaveResult::State::failed, .why = std::move(fault)};
    }
    if (Words fault = finish_for_others(); !fault.empty()) {
        return {.state = SaveResult::State::failed, .why = std::move(fault)};
    }
    if (const auto there = read_there(folder_); !there) {
        Words fault = there.error();
        fault.de = std::format("Die Dateien lassen sich gerade nicht lesen ({}).", fault.de);
        return {.state = SaveResult::State::failed, .why = std::move(fault)};
    } else if (!differing(known_, *there).empty()) {
        return {.state = SaveResult::State::changed,
                .why = {"The files were changed by another program.",
                        "Die Dateien wurden von einem anderen Programm geändert."}};
    }
    std::vector<std::string> names = differing(known_, after);
    if (names.empty()) {
        return {};
    }
    const auto failed = [](Words words) {
        OPENMOO2_LOG_WARN("editor", "not saved: {}", words.en);
        return SaveResult{.state = SaveResult::State::failed, .why = std::move(words)};
    };
    const auto no_copy = [](const Words& reason) {
        return Words{std::format("No copy could be kept ({}), so nothing was written.", reason.en),
                     std::format("Es ließ sich keine Kopie anlegen ({}), darum wurde nichts geschrieben.", reason.de)};
    };
    if (copies_ && copied_day_ != when.date() && !known_.files.empty()) {
        if (const auto kept = copies_->keep(complete(known_), CopyKind::day, when); !kept) {
            return failed(no_copy(kept.error()));
        }
        copied_day_ = when.date();
    }
    // A note that could not be taken away would lead back to its own state, so each writing has a new one until it is
    // gone.
    const bool several = copies_ && (names.size() > 1 || copies_->unfinished());
    if (several) {
        Copies::Unfinished writing{.after = after, .mark = new_mark()};
        for (const auto& [name, text] : known_.files) {
            writing.before[name] = sha256_hex(text);
        }
        if (const Words fault = copies_->begin(writing, when); !fault.empty()) {
            return failed(no_copy(fault));
        }
        own_note_ = writing.mark;
    }
    Replaced done = replace_files(after, names);
    if (several && !done.half) {
        copies_->finished();
    }
    if (done.half) {
        done.fault->en += ". Some files are new already, some are old; saving again brings them together";
        done.fault->de += " Einige Dateien sind schon neu, andere noch alt; erneutes Speichern bringt sie zusammen.";
    }
    if (done.fault) {
        return failed(std::move(*done.fault));
    }
    OPENMOO2_LOG_DEBUG("editor", "'{}' saved: {} files", log::path_str(folder_), names.size());
    return {.files = std::move(names)};
}

bool Storage::changed_outside() const {
    const auto there = campaign::read_parts(folder_);
    return !there || !differing(known_, *there).empty();
}

PackageFiles Storage::complete(PackageFiles files) const {
    if (files.find(kMain) == nullptr) {
        note(files, std::string{kMain}, &main_);
    }
    return files;
}

ChangeResult Storage::take_outside(Document& document, const Moment& when) {
    const Alone alone{folder_};
    if (Words fault = alone.fault(); !fault.empty()) {
        return Unexpected{std::move(fault)};
    }
    if (Words fault = finish_for_others(); !fault.empty()) {
        return Unexpected{std::move(fault)};
    }
    auto there = campaign::read_parts(folder_);
    if (!there) {
        return Unexpected{not_read(folder_, there.error())};
    }
    // Is it a campaign at all? Asked before anything is kept or changed.
    if (const auto other = Document::open(*there); !other) {
        return Unexpected<Words>{{campaign::sentences_of(other.error()), campaign::sentences_of(other.error(), true)}};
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
    const Alone alone{folder_};
    if (Words fault = alone.fault(); !fault.empty()) {
        return Unexpected{std::move(fault)};
    }
    if (Words fault = finish_for_others(); !fault.empty()) {
        return Unexpected{std::move(fault)};
    }
    auto there = read_there(folder_);
    if (!there) {
        return Unexpected{there.error()};  // it is there and cannot be kept, so it is not written over
    }
    if (const std::string* main = known_.find(kMain)) {
        main_ = *main;
    }
    // What another program has written needs a copy; what it has only taken away does not.
    const bool theirs = std::ranges::any_of(there->files, [&](const auto& f) {
        const std::string* mine = known_.find(f.first);
        return mine == nullptr || *mine != f.second;
    });
    if (theirs && !copies_) {
        return Unexpected<Words>{{"There is no folder for a copy of the other files.",
                                  "Es gibt keinen Ordner für eine Kopie der anderen Dateien."}};
    }
    if (theirs) {
        if (const auto kept = copies_->keep(complete(*there), CopyKind::outside, when); !kept) {
            return Unexpected{kept.error()};
        }
    }
    known_ = std::move(*there);
    return std::monostate{};
}

}  // namespace openmoo2::editor
