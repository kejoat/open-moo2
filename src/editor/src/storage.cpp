// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Saving and reading the folder of a campaign (storage.hpp).
#include "openmoo2/editor/storage.hpp"

#include <algorithm>
#include <chrono>
#include <format>
#include <iterator>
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
#include "openmoo2/core/version.hpp"

namespace openmoo2::editor {
namespace {

namespace fs = std::filesystem;
using campaign::PackageFiles;
using campaign::Problem;
using State = SaveResult::State;

constexpr std::string_view kMain = "campaign.json", kWork = "work", kCopies = "copies";
// A file of somebody else may be larger than the game takes it: it is kept all the same.
constexpr std::uint64_t kMostOfOne = std::uint64_t{16} << 20, kMostOfAll = std::uint64_t{64} << 20;

std::string sum_of(const Hashes& sums, const std::string& name) {
    const auto found = sums.find(name);
    return found == sums.end() ? std::string{} : found->second;  // empty = there is no such file
}

// The names of the files that are not the same in both, the texts first: campaign.json names them.
std::vector<std::string> differing(const Hashes& a, const Hashes& b) {
    std::set<std::string> names;
    for (const Hashes* sums : {&a, &b}) {
        for (const auto& [name, sum] : *sums) {
            if (sum_of(a, name) != sum_of(b, name)) {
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

// Whoever reads the folder to write over it, or to take what is there, does it alone: no other program at this computer
// writes meanwhile, also none of somebody else who is signed in, too (#2740). A folder that cannot be locked at all is
// used without: nobody could save there else, and what is replaced is compared right before.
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

// The files of a campaign as they lie there, whatever the game thinks of them: 31 languages, a file that is too large
// for it, none at all. Only what cannot be read, or is behind a link, is a fault: it could not be kept either.
Expected<PackageFiles, Words> read_each(const fs::path& folder) {
    // What is behind a link belongs to somebody else, as for the game.
    for (const char* name : {"campaign.json", "text", "script", "script/main.lua"}) {
        if (campaign::is_link(folder / name)) {
            return Unexpected{Words{std::format("{} is a link to another place", name),
                                    std::format("{} ist eine Verknüpfung zu einem anderen Ort", name)}};
        }
    }
    std::vector<std::string> names{std::string{kMain}, std::string{campaign::kScriptFile}};
    std::error_code ec;
    for (auto it = fs::directory_iterator(folder / "text", ec); !ec && it != fs::directory_iterator();
         it.increment(ec)) {
        constexpr std::string_view kEnding = ".json";
        const std::string name = listed_name(it->path()).value_or("");
        if (name.ends_with(kEnding) && !campaign::is_link(it->path())) {
            const auto language = std::string_view{name}.substr(0, name.size() - kEnding.size());
            if (std::string file = campaign::text_file_name(language); !file.empty()) {
                names.push_back(std::move(file));
            }
        }
    }
    if (ec && ec != std::errc::no_such_file_or_directory) {
        return Unexpected{Words{"the folder of the texts cannot be read just now",
                                "der Ordner der Texte lässt sich gerade nicht lesen"}};
    }
    PackageFiles out;
    std::uint64_t all = 0;
    for (const std::string& name : names) {
        auto text = read_file_text(folder / path_from_text(name), kMostOfOne, kPatience);
        if (!text && text.error().why == ReadError::Why::missing) {
            continue;
        }
        if (!text) {
            return Unexpected{Words{std::format("{}: {}", name, text.error().text()),
                                    std::format("{}: {}", name, text.error().text_de())}};
        }
        all += text->size();
        if (all > kMostOfAll) {
            return Unexpected{Words{"its files are too large together", "ihre Dateien sind zusammen zu groß"}};
        }
        out.files.emplace_back(name, std::move(*text));
    }
    std::ranges::sort(out.files);
    return out;
}

// A name in the folder that nobody has yet: "saved-damaged.omcampaign", then "saved-damaged-2.omcampaign".
fs::path free_name(const fs::path& folder, const std::string& stem, const std::string& ending) {
    std::error_code ec;
    fs::path out = folder / (stem + ending);
    for (int n = 2; fs::exists(fs::symlink_status(out, ec)); ++n) {
        out = folder / std::format("{}-{}{}", stem, n, ending);
    }
    return out;
}

// Why the state cannot be used; not for one that is missing.
Words unread_words(Unread why) {
    switch (why) {
        case Unread::newer:
            return {"A newer version of the program has saved this campaign last.",
                    "Diese Kampagne hat zuletzt eine neuere Version des Programms gespeichert."};
        case Unread::damaged:
            return {"The file with the last saving of this campaign is damaged.",
                    "Die Datei mit dem letzten Speichern dieser Kampagne ist beschädigt."};
        case Unread::held:
        case Unread::missing:
            break;
    }
    return {"The file with the last saving of this campaign cannot be read just now. Has another program opened it?",
            "Die Datei mit dem letzten Speichern dieser Kampagne lässt sich gerade nicht lesen. Hat ein anderes "
            "Programm sie offen?"};
}

Words older_note_words(const std::string& where) {
    return {
        std::format("An older version of the program was interrupted while it saved this campaign. What it wanted to "
                    "save lies in {}. Look whether the texts of the campaign are the ones you want.",
                    where),
        std::format("Eine ältere Version des Programms wurde unterbrochen, als sie diese Kampagne speicherte. Was sie "
                    "speichern wollte, liegt in {}. Sieh nach, ob die Texte der Kampagne die richtigen sind.",
                    where)};
}
// What a program before 0.169 noted of a saving that was cut off; it is whole when its campaign.json is there.
fs::path older_note(const Copies& copies) {
    const fs::path note = copies.folder() / "unfinished";
    std::error_code ec;
    return fs::is_regular_file(note / "copy.json", ec) && fs::is_regular_file(note / kMain, ec) ? note : fs::path{};
}

// The state and the copies of a campaign, when its path is one of the editor's; none = any other campaign.
std::optional<Copies> copies_of(const fs::path& path) {
    std::error_code ec;
    fs::path work = fs::absolute(path, ec).lexically_normal();
    if (work.filename().empty() || work.filename() == fs::path{kMain}) {
        work = work.parent_path();
    }
    const fs::path campaigns = work.parent_path().parent_path();
    // The folder itself, however somebody spells it.
    return !ec && fs::equivalent(work.parent_path(), work_folder(campaigns), ec) && !ec
               ? std::optional{Copies{copies_folder(campaigns) / work.filename()}}
               : std::nullopt;
}

}  // namespace

fs::path work_folder(const fs::path& campaigns) {
    return campaigns / kWork;
}
fs::path copies_folder(const fs::path& campaigns) {
    return campaigns / kCopies;
}

// ---- what lies on the disk ----

// Reads both. A state that is damaged is no hindrance: it gets another name, and the folder counts.
Expected<Storage::Disk, Words> Storage::look(bool aside_too) {
    Disk out;
    if (copies_) {
        state_mark_ = state_mark();
        if (auto state = read_version(copies_->state())) {
            out.state = std::move(*state);
            out.state_sums = hashes_of(out.state->files);
        } else if (state.error() == Unread::damaged && aside_too) {
            const fs::path aside = free_name(copies_->folder(), "saved-damaged", ".omcampaign");
            std::error_code ec;
            BeforeEachStep::now();
            if (!move_to_free_name(copies_->state(), aside, ec)) {
                return Unexpected{unread_words(Unread::damaged)};
            }
            state_lost_ = true;
            OPENMOO2_LOG_WARN("editor", "the state of '{}' was damaged: '{}'", log::path_str(folder_),
                              log::path_str(aside));
            tell({std::format("The file with the last saving was damaged; it is called {} now. The campaign is as "
                              "its folder has it. Look whether your last changes are there.",
                              path_to_text(aside.filename())),
                  std::format("Die Datei mit dem letzten Speichern war beschädigt; sie heißt jetzt {}. Die Kampagne "
                              "ist so, wie ihr Ordner sie hat. Sieh nach, ob deine letzten Änderungen da sind.",
                              path_to_text(aside.filename()))});
        } else if (state.error() != Unread::missing && state.error() != Unread::damaged) {
            return Unexpected{unread_words(state.error())};
        }
    }
    auto folder = read_each(folder_);
    if (!folder) {
        return Unexpected{folder.error()};
    }
    out.folder = std::move(*folder);
    out.folder_sums = seen_ = hashes_of(out.folder);
    if (out.state && !out.state->done) {
        bool all = true, some_old = false, some_new = false;
        Hashes names = out.state->before;
        names.insert(out.folder_sums.begin(), out.folder_sums.end());
        names.insert(out.state_sums.begin(), out.state_sums.end());
        for (const auto& [name, sum] : names) {
            const std::string now = sum_of(out.folder_sums, name), after = sum_of(out.state_sums, name),
                              before = sum_of(out.state->before, name);
            all = all && (now == before || now == after);
            some_old = some_old || (now == before && before != after);
            some_new = some_new || (now == after && before != after);
        }
        out.going_on = all;
        out.half = !all && some_old && some_new;
    }
    if (copies_ && aside_too) {
        set_note_aside(out);
    }
    return out;
}

Storage::StateMark Storage::state_mark() const {
    std::error_code ec, none;
    const fs::path state = copies_ ? copies_->state() : fs::path{};
    const auto time = fs::last_write_time(state, ec);
    const auto size = fs::file_size(state, none);
    return ec || none ? StateMark{} : StateMark{time, size};
}

// What an older program noted is a copy like any other for this one: nobody can say for sure what became of the folder
// since. It gets a name under which that program does not find it either.
void Storage::set_note_aside(const Disk& disk) {
    const fs::path note = older_note(*copies_);
    if (note.empty()) {
        return;
    }
    const auto meant = read_each(note);
    fs::path aside = free_name(copies_->folder(), "unfinished-" + now().date(), "");
    std::error_code ec;
    BeforeEachStep::now();
    fs::rename(note, aside, ec);
    if (ec) {
        OPENMOO2_LOG_WARN("editor", "'{}' keeps its name: {}", log::path_str(note), ec.message());
        aside = note;
    }
    if (!meant || hashes_of(*meant) != disk.folder_sums) {
        tell(older_note_words(shown(aside)));
    }
}

// Where a copy lies, as the author finds it in his folder of campaigns.
std::string Storage::shown(const fs::path& copy) const {
    return std::format("{}/{}/{}", kCopies, path_to_text(copies_->folder().filename()), path_to_text(copy.filename()));
}

void Storage::tell(const Words& more) {
    const std::string gap = told_.empty() ? "" : " ";
    told_ = {told_.en + gap + more.en, told_.de + gap + more.de};
}

std::vector<Storage::Version> Storage::foreign(const Disk& disk, const Hashes& mine) const {
    std::vector<Version> out;
    if (const Hashes& folder = disk.folder_sums;
        !disk.going_on && folder != mine && folder != known_ && folder != left_) {
        out.push_back({&disk.folder, &folder});
    }
    if (const Hashes& state = disk.state_sums;
        disk.state && state != mine && state != known_ && (out.empty() || state != *out.front().sums)) {
        out.push_back({&disk.state->files, &state});
    }
    return out;
}

// ---- opening ----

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
    // The tool works on folders of its own: one the editor saves would be another version for the editor afterwards.
    if (const auto of_editor = copies ? std::nullopt : copies_of(folder); of_editor) {
        std::error_code ec;
        if (fs::exists(of_editor->state(), ec)) {
            return refuse(
                "the campaign editor saves this campaign, and always in this layout; nothing is written there",
                "Diese Kampagne speichert der Kampagnen-Editor, und immer in dieser Form; dort wird nichts "
                "geschrieben.");
        }
    }
    Storage storage{folder, copies ? std::optional{Copies{*copies}} : std::nullopt};
    const Alone alone{folder};
    if (Words fault = alone.fault(); !fault.empty()) {
        return refuse(std::move(fault.en), std::move(fault.de));
    }
    // Nothing gets another name before it is sure that the campaign opens: else nobody would be told of it.
    auto disk = storage.look(false);
    if (!disk) {
        return refuse(disk.error().en, std::format("Die Kampagne lässt sich nicht lesen ({}).", disk.error().de));
    }
    // As the game reads the folder: with the names of files that only look like a part of the campaign.
    auto files = campaign::read_parts(folder);
    if (!disk->state && !files) {
        const auto again = campaign::read_parts(folder, true);
        return refuse(files.error(),
                      std::format("Die Kampagne lässt sich nicht lesen ({}).", again ? files.error() : again.error()));
    }
    PackageFiles mine = disk->state ? disk->state->files : *files;
    if (files) {
        mine.passed_over = files->passed_over;
    }
    auto document = Document::open(mine);
    if (!document) {
        return Unexpected{document.error()};
    }
    if (Words fault = copies ? too_many_stations(*document) : Words{}; !fault.empty()) {
        return refuse(std::move(fault.en), std::move(fault.de));
    }
    if (disk = storage.look(); !disk) {
        return refuse(disk.error().en, std::format("Die Kampagne lässt sich nicht lesen ({}).", disk.error().de));
    }
    storage.known_ = storage.left_ = hashes_of(mine);
    const bool same = !disk->state || (disk->state->done && disk->state_sums == disk->folder_sums);
    const State state = storage.state_lost_                              ? State::kept
                        : same                                           ? State::saved
                        : storage.foreign(*disk, storage.known_).empty() ? State::kept
                                                                         : State::changed;
    OPENMOO2_LOG_INFO("editor", "'{}' opened: {} files{}", log::path_str(folder), mine.files.size(),
                      state == State::saved  ? ""
                      : state == State::kept ? ", a saving that was cut off goes on"
                                             : ", the folder has another version than was saved");
    return Opened{.storage = std::move(storage), .document = std::move(*document), .state = state};
}

// ---- saving ----

std::vector<std::string> Storage::unsaved(const Document& document) const {
    return differing(seen_, hashes_of(document.files()));
}

// Right before it is written over: whatever there is not exactly what this program wrote or read last goes to the
// copies now, whoever has kept it before; and the version of before once a day.
Words Storage::keep_before(const Disk& disk, const Hashes& after, const Moment& when) {
    const auto keep = [&](const PackageFiles& files, const Hashes& sums, bool left) {
        const bool known = sums == known_;
        if (sums.empty() || sums == after || (known && copied_day_ == when.date()) || (left && !known)) {
            return Words{};
        }
        const auto copy = copies_->keep(files, known ? VersionKind::day : VersionKind::outside, when);
        if (!copy) {
            return Words{
                std::format("No copy could be kept ({}), so nothing was written.", copy.error().en),
                std::format("Es ließ sich keine Kopie anlegen ({}), darum wurde nichts geschrieben.", copy.error().de)};
        }
        if (std::ranges::find(allowed_, sums) != allowed_.end()) {
            tell({std::format("Another version is kept whole: {}", shown(*copy)),
                  std::format("Eine andere Fassung bleibt ganz erhalten: {}", shown(*copy))});
        }
        return Words{};
    };
    Words fault = keep(disk.folder, disk.folder_sums, disk.folder_sums == left_);
    if (fault.empty() && disk.state && disk.state_sums != disk.folder_sums) {
        fault = keep(disk.state->files, disk.state_sums, false);
    }
    copied_day_ = fault.empty() ? when.date() : copied_day_;
    return fault;
}

// Writes the state in one step, if nobody has written there since the last look.
Words Storage::write_state(const PackageFiles& files, const Disk& disk, bool done, const Moment& when) {
    bool changed = false;
    const auto ready = [&] {
        changed = state_mark() != state_mark_;
        return !changed;
    };
    std::size_t bytes = 0;
    for (const auto& [name, text] : files.files) {
        bytes += text.size();
    }
    const auto problem = write_version(copies_->state(),
                                       {.files = files,
                                        .kind = VersionKind::saved,
                                        .time = when.text(),
                                        .program = std::string{version_string()},
                                        .done = done,
                                        .before = done ? Hashes{} : disk.folder_sums},
                                       ready);
    state_lost_ = state_lost_ && (changed || problem);
    if (!changed && !problem) {
        state_mark_ = state_mark();
        // The last word on a version is said when the whole of it was read there again.
        if (const auto back = done ? read_version(copies_->state()) : Expected<KeptVersion, Unread>{KeptVersion{}};
            done && (!back || !back->done || hashes_of(back->files) != hashes_of(files))) {
            return unread_words(back ? Unread::damaged : back.error());
        }
    }
    return changed   ? Words{"Another program has saved this campaign just now.",
                           "Gerade hat ein anderes Programm diese Kampagne gespeichert."}
           : problem ? file_words(path_to_text(copies_->state().filename()), *problem, bytes)
                     : Words{};
}

// Makes a file of the folder what it is to be (nullptr = there is none), if it still is what was read there.
Words Storage::replace(const std::string& name, const std::string* now, const std::string* after) const {
    const fs::path file = folder_ / path_from_text(name);
    Words fault;
    const auto as_read = [&] {
        BeforeEachStep::now();
        fault = {};
        if (campaign::is_link(file) || (file.parent_path() != folder_ && campaign::is_link(file.parent_path()))) {
            fault = {std::format("{} is a link to another file; nothing is written there", name),
                     std::format("{} ist eine Verknüpfung zu einer anderen Datei; dort wird nichts geschrieben", name)};
            return false;
        }
        const auto there = read_file_text(file, kMostOfOne, kPatience);
        if (there ? now == nullptr || *there != *now : now != nullptr || there.error().why != ReadError::Why::missing) {
            fault = {
                std::format("{} was changed by another program just now, or cannot be read", name),
                std::format("{} wurde gerade von einem anderen Programm geändert oder lässt sich nicht lesen", name)};
        }
        return fault.empty();
    };
    std::error_code ec;
    if (after == nullptr) {
        if (!as_read()) {
            return fault;
        }
        fs::remove(file, ec);
        return fs::exists(file, ec) ? file_words(name, FileProblem::replace, 0) : Words{};
    }
    BeforeEachStep::now();
    fs::create_directories(file.parent_path(), ec);  // without the folder the writing itself fails and says so
    const auto problem = replace_file_when(file, bytes_of(*after), as_read);
    return !fault.empty() ? fault : problem ? file_words(name, *problem, after->size()) : Words{};
}

SaveResult Storage::save(const Document& document, const Moment& when) {
    const PackageFiles after = document.files();
    const Hashes sums = hashes_of(after);
    const auto stop = [&](State state, Words why) {
        OPENMOO2_LOG_WARN("editor", "'{}' {}: {}", log::path_str(folder_),
                          state == State::kept ? "is saved, but not all of its folder" : "is not saved", why.en);
        return SaveResult{.state = state, .why = std::move(why)};
    };
    // A file is in the way. That everything is kept is said only when the whole state is read there now.
    const auto half = [&](Words why) {
        const auto state =
            copies_ ? read_version(copies_->state()) : Expected<KeptVersion, Unread>{Unexpected{Unread::missing}};
        if (!state || hashes_of(state->files) != sums) {
            return stop(State::failed, std::move(why));
        }
        why.en += " Everything is saved in one file; the folder of the campaign follows as soon as it can.";
        why.de += " Alles ist in einer Datei gespeichert; der Ordner der Kampagne folgt, sobald es geht.";
        return stop(State::kept, std::move(why));
    };
    const auto changed = [&] {
        return stop(State::changed, {"Another version of this campaign lies in its folder.",
                                     "Im Ordner dieser Kampagne liegt eine andere Fassung."});
    };
    const Alone alone{folder_};
    if (Words fault = alone.fault(); !fault.empty()) {
        return stop(State::failed, std::move(fault));
    }
    const auto disk = look();
    if (!disk) {
        return stop(State::failed, disk.error());
    }
    if (std::ranges::any_of(foreign(*disk, sums),
                            [&](const Version& v) { return std::ranges::find(allowed_, *v.sums) == allowed_.end(); })) {
        return changed();
    }
    const auto done = [&](std::vector<std::string> names) {
        known_ = left_ = sums;
        allowed_.clear();
        beside_.clear();
        beside_copy_.clear();
        beside_copy_sums_.clear();
        return SaveResult{.files = std::move(names)};
    };
    std::vector<std::string> names = differing(disk->folder_sums, sums);
    // A folder that never had a state is whole by itself; without a change nothing is written there.
    if (names.empty() && (disk->state ? disk->state->done && disk->state_sums == sums : !state_lost_)) {
        return done({});
    }
    if (copies_) {
        if (Words fault = keep_before(*disk, sums, when); !fault.empty()) {
            return stop(State::failed, std::move(fault));
        }
        if (!(disk->going_on && disk->state_sums == sums)) {
            if (Words fault = write_state(after, *disk, false, when); !fault.empty()) {
                return stop(State::failed, std::move(fault));
            }
        }
    }
    const bool ours = disk->folder_sums == known_ || disk->folder_sums == left_;
    known_ = sums;
    if (ours) {
        left_ = disk->folder_sums;
    }
    for (const std::string& name : names) {
        if (Words fault = replace(name, disk->folder.find(name), after.find(name)); !fault.empty()) {
            return half(std::move(fault));
        }
        if (ours && after.find(name) != nullptr) {
            left_[name] = sum_of(sums, name);
        } else if (ours) {
            left_.erase(name);
        }
    }
    // Only what is read there again is said to be saved.
    const auto again = look();
    if (!again) {
        return half(again.error());
    }
    if (!foreign(*again, sums).empty()) {
        return changed();
    }
    if (again->folder_sums != sums || (copies_ && again->state_sums != sums)) {
        return half({"The files are not what was written.", "Die Dateien sind nicht, was geschrieben wurde."});
    }
    if (copies_) {
        if (Words fault = write_state(after, *again, true, when); !fault.empty()) {
            return half(std::move(fault));
        }
    }
    OPENMOO2_LOG_DEBUG("editor", "'{}' saved: {} files", log::path_str(folder_), names.size());
    return done(std::move(names));
}

// ---- two versions ----

namespace {
Words changed_again() {
    return {"The other version is another one by now. Look at it once more.",
            "Die andere Fassung ist inzwischen eine andere. Sieh sie dir noch einmal an."};
}
}  // namespace

bool Storage::changed_outside(const Document& document) {
    const Alone alone{folder_, std::chrono::milliseconds{0}};
    if (!alone.fault().empty()) {
        return false;  // somebody saves there just now: the next look sees what became of it
    }
    // The page asks every two seconds, and mostly nothing has happened: then the state is not read again.
    if (const auto folder = read_each(folder_); folder && hashes_of(*folder) == seen_ && state_mark() == state_mark_) {
        return false;
    }
    const auto disk = look();
    return disk && !foreign(*disk, hashes_of(document.files())).empty();
}

Expected<std::optional<Choice>, Words> Storage::question(const Document& document) {
    asked_.clear();
    const PackageFiles mine = document.files();
    const Alone alone{folder_};
    if (Words fault = alone.fault(); !fault.empty()) {
        return Unexpected{std::move(fault)};
    }
    const auto disk = look();
    if (!disk) {
        return Unexpected{disk.error()};
    }
    const Hashes sums = hashes_of(mine);
    const auto others = foreign(*disk, sums);
    if (others.empty()) {
        return std::optional<Choice>{};
    }
    for (const Version& v : others) {
        asked_.push_back(*v.sums);
    }
    const PackageFiles& theirs = *others.front().files;
    const bool of_folder = &theirs == &disk->folder;
    const auto opens = Document::open(theirs);
    return std::optional{
        Choice{.mine_time = disk->state && disk->state_sums == sums ? disk->state->time : std::string{},
               .theirs_time = of_folder ? newest_time(folder_, theirs) : disk->state->time,
               .difference = difference(mine, theirs),
               .gone = theirs.files.empty(),
               .half = of_folder && disk->half,
               .can_take = !(of_folder && disk->half) && campaign::fault_of_files(theirs).empty() && opens &&
                           too_many_stations(*opens).empty(),
               .third_time = others.size() > 1 ? std::optional{disk->state->time} : std::nullopt,
               .copies = copies_ ? copies_->folder() : fs::path{}}};
}

ChangeResult Storage::take_outside(Document& document, const Moment& when) {
    const Alone alone{folder_};
    if (Words fault = alone.fault(); !fault.empty()) {
        return Unexpected{std::move(fault)};
    }
    const auto disk = look();
    if (!disk) {
        return Unexpected{disk.error()};
    }
    const PackageFiles mine = document.files();
    const auto others = foreign(*disk, hashes_of(mine));
    if (others.empty() || !std::ranges::equal(others, asked_, {}, [](const Version& v) { return *v.sums; })) {
        return Unexpected{changed_again()};
    }
    PackageFiles theirs = *others.front().files;
    // Is it a campaign at all? Asked before anything is kept or changed.
    if (Words fault{campaign::fault_of_files(theirs), campaign::fault_of_files(theirs, true)}; !fault.empty()) {
        return Unexpected{std::move(fault)};
    }
    const auto other = Document::open(theirs);
    if (!other) {
        return Unexpected<Words>{{campaign::sentences_of(other.error()), campaign::sentences_of(other.error(), true)}};
    }
    if (Words fault = too_many_stations(*other); !fault.empty()) {
        return Unexpected{std::move(fault)};
    }
    if (disk->half && others.front().files == &disk->folder) {
        return Unexpected<Words>{{"Some of its files are new and some are old: it is no version of its own.",
                                  "Einige ihrer Dateien sind neu, andere alt: Sie ist keine eigene Fassung."}};
    }
    if (!copies_) {
        return Unexpected<Words>{{"There is no folder for copies.", "Es gibt keinen Ordner für Kopien."}};
    }
    const auto copy = copies_->keep(mine, VersionKind::outside, when);
    if (!copy) {
        return Unexpected{copy.error()};
    }
    // The other one, too: from now on it is his own, and after an Undo it is the one that was not chosen.
    if (const auto other_copy = copies_->keep(theirs, VersionKind::outside, when); !other_copy) {
        return Unexpected{other_copy.error()};
    }
    beside_copy_.clear();  // it may be this very copy: now it is a version that was not chosen, and stays (#2888)
    beside_copy_sums_.clear();
    if (const auto files = campaign::read_parts(folder_)) {
        theirs.passed_over = files->passed_over;
    }
    if (auto done = document.take("the other version of the files", theirs); !done) {
        return done;
    }
    allowed_ = asked_;
    tell({std::format("Taken over. Your version is kept whole: {}", shown(*copy)),
          std::format("Übernommen. Deine Fassung bleibt ganz erhalten: {}", shown(*copy))});
    return std::monostate{};
}

ChangeResult Storage::keep_mine(const Document& document) {
    const Alone alone{folder_};
    if (Words fault = alone.fault(); !fault.empty()) {
        return Unexpected{std::move(fault)};
    }
    const auto disk = look();
    if (!disk) {
        return Unexpected{disk.error()};  // it is there and cannot be kept, so it is not written over
    }
    if (!copies_) {
        return Unexpected<Words>{{"There is no folder for a copy of the other files.",
                                  "Es gibt keinen Ordner für eine Kopie der anderen Dateien."}};
    }
    if (const auto others = foreign(*disk, hashes_of(document.files()));
        others.empty() || !std::ranges::equal(others, asked_, {}, [](const Version& v) { return *v.sums; })) {
        return Unexpected{changed_again()};
    }
    allowed_ = asked_;
    return std::monostate{};
}

Expected<Words, Words> Storage::keep_version(const Document& document, const Moment& when) {
    if (!copies_) {
        return Unexpected<Words>{{"There is no folder for copies.", "Es gibt keinen Ordner für Kopien."}};
    }
    const PackageFiles mine = document.files();
    const Hashes sums = hashes_of(mine);
    const Words asked_again{"Both versions are kept, and you are asked again.",
                            "Beide Fassungen bleiben erhalten, und du wirst wieder gefragt."};
    {
        const Alone alone{folder_, FolderLock::kWait};  // the editor is left: nobody will try it again
        if (const auto disk = alone.fault().empty() ? look() : Expected<Disk, Words>{Unexpected{alone.fault()}}; disk) {
            if (std::error_code ec; disk->folder_sums.empty()) {
                fs::create_directories(folder_, ec);  // without it the campaign would count as deleted in the list
            }
            if (disk->state && disk->state_sums == sums) {
                return asked_again;
            }
            // Another program may still rely on the old state, so it is a copy first. `done`: no saving goes on; the
            // folder is another version, and that is what the next start asks about.
            // The state of a saving that was cut off says which files of the folder are new and which are old: when one
            // was changed since, that must not get lost, and the own version is the copy.
            // What this function itself has put there since the question came is only an older state of the own
            // version: it needs no copy, or there would be one more each time (#2888).
            const bool own = !beside_.empty() && disk->state && disk->state_sums == beside_;
            const bool free = !disk->state || own ||
                              (disk->state_sums == known_ && !disk->half &&
                               copies_->keep(disk->state->files, VersionKind::outside, when));
            if (free && write_state(mine, *disk, true, when).empty()) {
                known_ = beside_ = sums;
                return asked_again;
            }
        }
    }
    const std::vector<fs::path> before = copies_->files();
    const auto copy = copies_->keep(mine, VersionKind::outside, when);
    if (!copy) {
        return Unexpected{copy.error()};
    }
    if (*copy != beside_copy_) {
        // The new one lies there whole: now the one it replaces can go. One that was there already is not ours.
        // Nor is one that somebody has written over since.
        const auto last = beside_copy_.empty() ? Expected<KeptVersion, Unread>{Unexpected{Unread::missing}}
                                               : read_version(beside_copy_);
        if (std::error_code ec; last && hashes_of(last->files) == beside_copy_sums_) {
            BeforeEachStep::now();
            fs::remove(beside_copy_, ec);
        }
        beside_copy_ = std::ranges::find(before, *copy) == before.end() ? *copy : fs::path{};
        beside_copy_sums_ = sums;
    }
    return Words{std::format("The other version stays in the folder, yours is kept whole: {}.", shown(*copy)),
                 std::format("Die andere Fassung bleibt im Ordner, deine bleibt ganz erhalten: {}.", shown(*copy))};
}

// ---- for others ----

Words too_many_stations(const Document& document) {
    const JsonValue* stations = document.find({std::string{kMain}, std::string{"nodes"}});
    if (stations == nullptr || stations->items.size() <= campaign::kMaxStations) {
        return {};
    }
    return {std::format("This campaign has {} stations; at most {} are possible.", stations->items.size(),
                        campaign::kMaxStations),
            std::format("Diese Kampagne hat {} Stationen; höchstens {} sind möglich.", stations->items.size(),
                        campaign::kMaxStations)};
}

Expected<PackageFiles, Words> read_work(const fs::path& path) {
    const auto copies = campaign::is_packed(path) ? std::nullopt : copies_of(path);
    const Alone alone{path.filename() == fs::path{kMain} ? path.parent_path() : path};
    if (copies) {
        if (Words fault = alone.fault(); !fault.empty()) {
            return Unexpected{std::move(fault)};
        }
        auto state = read_version(copies->state());
        if (state && !state->done) {
            return std::move(state->files);
        }
        if (!state && state.error() != Unread::missing) {
            return Unexpected{unread_words(state.error())};
        }
        if (const fs::path note = older_note(*copies); !note.empty()) {
            return Unexpected{older_note_words(path_to_text(note))};
        }
    }
    auto files = campaign::read_files(path);
    if (files) {
        return std::move(*files);
    }
    const auto again = campaign::read_files(path, true);  // for the German words
    // Another sentence may follow, as in the list of campaigns: so it ends as one (#3019).
    const auto ended = [](std::string words) {
        if (!words.empty() && std::string_view{".!?"}.find(words.back()) == std::string_view::npos) {
            words += '.';
        }
        return words;
    };
    return Unexpected{Words{ended(files.error()), ended(again ? files.error() : again.error())}};
}

std::vector<fs::path> cut_off_campaigns(const fs::path& campaigns) {
    std::vector<fs::path> out;
    std::error_code ec;
    for (auto it = fs::directory_iterator(copies_folder(campaigns), ec); !ec && it != fs::directory_iterator();
         it.increment(ec)) {
        const fs::path work = work_folder(campaigns) / it->path().filename();
        std::error_code one;
        if (fs::exists(fs::symlink_status(work / kMain, one))) {
            continue;
        }
        const auto state = read_version(Copies{it->path()}.state());
        const bool cut_off = state ? !state->done : state.error() != Unread::missing;
        if (cut_off || (state && fs::is_directory(work, one))) {
            out.push_back(work);
        }
    }
    std::ranges::sort(out);
    return out;
}

}  // namespace openmoo2::editor
