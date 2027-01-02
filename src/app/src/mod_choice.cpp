// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The folder of the mods, the player's choice and the window for it (mod_choice.hpp).
#include "openmoo2/app/mod_choice.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <format>
#include <map>
#include <ranges>
#include <set>
#include <span>
#include <system_error>
#include <utility>

#include "campaign_boxes.hpp"
#include "campaign_script.hpp"
#include "mod_scripts.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/data_names.hpp"
#include "openmoo2/app/own_sounds.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/app/settings_store.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/picture_book.hpp"
#include "openmoo2/core/json.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/long_path.hpp"
#include "openmoo2/core/rule_file.hpp"
#include "openmoo2/core/sha256.hpp"
#include "openmoo2/core/utf8.hpp"
#include "openmoo2/formats/zip.hpp"
#include "openmoo2/mods/script.hpp"
#include "openmoo2/package/archive.hpp"
#include "openmoo2/ui/native_look.hpp"

namespace openmoo2::app {
namespace {

using package::Said;

// So many files of the folder are listed, and so long is the remembered list as long as anything in it is off.
constexpr std::size_t kMostMods = 200, kDigits = 8;
// What a box may hold of a stranger's words, so that it always fits the screen: so many lines of a kind, and letters.
// A sentence of the program (kLongestTold) is long enough for every one of ours, so none loses its middle (#1785); what
// an author wrote inside one is shortened where the sentence is made.
constexpr std::size_t kMostTold = 3, kLongestTold = 300, kLongestSummaryTold = 240, kLongestNote = 120;
// The box DETAILS fits the screen with so many lines. Nobody here knows how wide letters are, so a line counts with
// fewer than it holds.
constexpr std::size_t kMostDetailLines = 32, kLettersOfLine = 50;
constexpr std::string_view kFolderDigits = "folder", kZippedEnding = ".ommod.zip";
std::atomic<int> looks{0}, reads{0};

bool is_classic(const Session& session) {
    return session.program_is_classic();
}
bool is_german(const Session& session) {
    return session.language == Language::german;
}
std::string_view language_of(const Session& session) {
    return is_german(session) ? "de" : "en";
}
// The language of the names of the game, which may be another one than that of the program.
std::string_view names_code(const Session& session) {
    return data_language_word(names_language(session)).code;
}

// Whether a file is called NAME.ommod. Small and capital letters are the same: other systems write .OMMOD.
bool has_ending(std::string_view name, std::string_view ending) {
    const auto small = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; };
    return name.size() > ending.size() &&
           std::ranges::equal(name.substr(name.size() - ending.size()), ending, {}, small);
}

// Words of a stranger as one line: a line break in them could pass for a new sentence of the program.
std::string one_line(std::string text) {
    std::ranges::replace(text, '\n', ' ');
    return text;
}

// Whether something may be there: also when the folder around it does not say.
bool may_be_there(const std::filesystem::path& path) {
    std::error_code ec;
    return std::filesystem::status(path, ec).type() != std::filesystem::file_type::not_found;
}

// What is in the folder of the mods.
struct InFolder {
    std::vector<std::filesystem::path> files{};
    Said not_all{};     // why something may be missing here; empty = the folder was read to its end, or there is none
    bool held = false;  // because it could not be read
};
// The folder of the mods cannot be opened for the length of its path (#2150).
Said too_long_words() {
    return kNamesAreText ? Said{"the path of the folder of the mods is too long for this Windows",
                                "der Pfad des Ordners der Mods ist zu lang für dieses Windows"}
                         : Said{"the path of the folder of the mods is too long for this system",
                                "der Pfad des Ordners der Mods ist zu lang für dieses System"};
}

// One mod in the folder has too long a path (#2150).
Said mod_too_long_words() {
    return kNamesAreText ? Said{"the path of a mod is too long for this Windows",
                                "der Pfad eines Mods ist zu lang für dieses Windows"}
                         : Said{"the path of a mod is too long for this system",
                                "der Pfad eines Mods ist zu lang für dieses System"};
}

// Files with the ending of a mod and folders with a mod.json, by name. Links are not followed. `named`: the player has
// named the folder, so one that is not there is on a drive that is not connected.
InFolder files_in(const std::filesystem::path& folder, bool named) {
    InFolder found;
    std::vector<std::filesystem::path>& out = found.files;
    std::error_code ec;
    if (folder.empty()) {
        return found;
    }
    const package::Format& format = mods::mod_format();
    for (std::filesystem::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
        if (out.size() == kMostMods) {
            found.not_all = {std::format("the folder of the mods has more than {} mods", kMostMods),
                             std::format("im Ordner der Mods sind mehr als {} Mods", kMostMods)};
            break;
        }
        std::error_code one;
        const std::filesystem::file_type kind = it->symlink_status(one).type();
        const auto name = listed_name(it->path());
        // One that a zip program or a browser has called .ommod.zip, and a folder with mod.json.txt or only the
        // numbers, stand in the list with their mistake: else the player would look for them in vain.
        const bool file = kind == std::filesystem::file_type::regular && name &&
                          (has_ending(*name, format.ending) || has_ending(*name, kZippedEnding));
        // Windows calls such a one, or what is in it, "not there", and it would be struck off the player's list.
        if (name && ((file && path_too_long(it->path(), kShortFilePath)) ||
                     (kind == std::filesystem::file_type::directory &&
                      path_too_long(it->path() / std::string{format.main_file}, kShortFilePath)))) {
            found.not_all = mod_too_long_words();
            continue;
        }
        const bool made_here = kind == std::filesystem::file_type::directory && name &&
                               (may_be_there(it->path() / std::string{format.main_file}) ||
                                may_be_there(it->path() / (std::string{format.main_file} + ".txt")) ||
                                std::filesystem::is_directory(it->path() / "rules", one));
        if (file || made_here) {
            out.push_back(it->path());
        }
    }
    // Windows then says that there is no such folder, also when nobody has named it.
    const bool too_long = ec && path_too_long(folder, kShortFolderPath, ec);
    if (ec && (too_long || named || ec != std::errc::no_such_file_or_directory)) {
        OPENMOO2_LOG_WARN("app", "the folder of the mods cannot be read: {}: {}", log::path_str(folder), ec.message());
        found.held = true;
        found.not_all = too_long ? too_long_words()
                        : ec == std::errc::no_such_file_or_directory
                            ? Said{"the folder of the mods is not there", "der Ordner der Mods ist nicht da"}
                            : Said{"the folder of the mods cannot be read now",
                                   "der Ordner der Mods lässt sich gerade nicht lesen"};
    }
    std::ranges::sort(out);
    return found;
}

// Whether nobody can say now what the file is.
bool held(const ModFile& file) {
    return std::ranges::any_of(file.read.problems, &package::Problem::held);
}

// `named` = chosen with --mod: then its name does not matter.
ModFile read_anew(const std::filesystem::path& path, const Session& session, bool named, bool heads,
                  const std::shared_ptr<Patience>& patience) {
    reads += heads ? 0 : 1;
    std::error_code ec;
    ModFile out{.path = path, .name = path_to_text(path.filename()), .folder = std::filesystem::is_directory(path, ec)};
    if (!named && !out.folder && has_ending(out.name, kZippedEnding)) {
        out.read.problems.push_back({.text = {"the name must end in .ommod, not in .ommod.zip",
                                              "der Name muss auf .ommod enden, nicht auf .ommod.zip"}});
    } else if (auto archive = package::Archive::open(mods::mod_format(), path, patience, !heads); !archive) {
        out.read.problems.push_back(archive.error());
    } else {
        // Its pictures must fit those of the player's data. For a list their heads are enough.
        formats::FindPicture find;
        if (session.files && !heads) {
            find = [book = std::make_shared<content::PictureBook>(*session.files)](
                       std::string_view name, std::size_t entry) { return book->find(name, entry); };
        }
        out.read = mods::read_mod(**archive, session.rules.base(), session.rules.limits(), false, find);
        out.sha256 = (*archive)->sha256();
        out.heads = heads && !out.folder;
        out.passed_over = (*archive)->passed_over();
    }
    if (!out.read.mod) {
        const auto mistake = std::ranges::find(out.read.problems, false, &package::Problem::warning);
        OPENMOO2_LOG_WARN(
            "app", "mod {} cannot be used: {}", log::path_str(path),
            mistake == out.read.problems.end() ? std::string{} : log::untrusted(mistake->sentence(Language::english)));
    }
    return out;
}

// What was read of the files so far. Reading one of 64 MB takes half a second and more, and the folder is looked at
// again and again; so a file counts as the same while its size and time stay.
struct KeptMod {
    std::uintmax_t size = 0;
    std::filesystem::file_time_type time{};
    std::string checked{};   // the tables and the data it was checked against
    std::string content{};   // of a folder: what lies in it, see state_of
    std::uint64_t used = 0;  // the higher, the later it was asked for
    ModFile file{};
};

std::map<std::filesystem::path, KeptMod>& kept_mods() {
    static std::map<std::filesystem::path, KeptMod> kept;
    return kept;
}
std::uint64_t last_use = 0;

// What the pictures of a mod take, once they are made into entries.
std::uint64_t picture_bytes(const ModFile& file) {
    std::uint64_t sum = 0;
    for (const mods::ModPicture& p : file.read.mod ? file.read.mod->pictures : std::vector<mods::ModPicture>{}) {
        sum += p.entry ? p.entry->size() : 0;
    }
    return sum;
}
// Lets go of the mods with pictures that were asked for longest ago until `more` bytes find room. Those that are in use
// keep theirs in ui::Assets; the others are read again when somebody asks.
void make_room(std::map<std::filesystem::path, KeptMod>& kept, std::uint64_t more) {
    std::uint64_t sum = more;
    for (const auto& [path, k] : kept) {
        sum += picture_bytes(k.file);
    }
    while (more > 0 && sum > most_kept_picture_bytes()) {
        auto oldest = kept.end();
        for (auto at = kept.begin(); at != kept.end(); ++at) {
            if (picture_bytes(at->second.file) > 0 && (oldest == kept.end() || at->second.used < oldest->second.used)) {
                oldest = at;
            }
        }
        if (oldest == kept.end()) {
            return;
        }
        sum -= picture_bytes(oldest->second.file);
        kept.erase(oldest);
    }
}

// What a mod is checked against: the rule tables, and the player's data for its pictures.
std::string measure_of(const Session& session) {
    return rule_set_hash(session.rules.base()) +
           (session.files ? "|" + path_to_text(session.files->dir()) + "|" + content::font_archive_name(*session.files)
                          : std::string{});
}

// Name, size and time of everything in an author's folder, and the time of the newest. Nothing = it cannot be said, or
// there is too much in it: then the folder is read anew.
struct FolderState {
    std::string content{};
    std::filesystem::file_time_type newest{std::filesystem::file_time_type::min()};
};
std::optional<FolderState> state_of(const std::filesystem::path& folder) {
    constexpr std::size_t kMostSeen = 2 * package::kMostEntries;
    FolderState out;
    std::vector<std::string> lines;
    std::error_code ec;
    for (std::filesystem::recursive_directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code one;
        const bool file = it->is_regular_file(one);
        const std::uintmax_t size = file && !one ? it->file_size(one) : 0;
        const auto time = one ? std::filesystem::file_time_type{} : std::filesystem::last_write_time(it->path(), one);
        if (one || lines.size() == kMostSeen) {
            return std::nullopt;
        }
        out.newest = std::max(out.newest, time);
        lines.push_back(std::format("{}|{}|{}\n", path_to_text(it->path()), size, time.time_since_epoch().count()));
    }
    if (ec) {
        return std::nullopt;
    }
    std::ranges::sort(lines);
    for (const std::string& line : lines) {
        out.content += line;
    }
    return out;
}

// The same from what was kept. A folder is the same while everything in it has its name, size and time. `heads`: it
// need not be read to its end.
ModFile read_file(const std::filesystem::path& path, const Session& session, const std::string& measure, bool named,
                  bool heads, const std::shared_ptr<Patience>& patience) {
    // A file that was written a moment ago could change once more within the same tick of the clock of the disk.
    constexpr std::chrono::seconds kFresh{2};
    std::map<std::filesystem::path, KeptMod>& kept = kept_mods();
    std::error_code ec;
    const bool file = std::filesystem::is_regular_file(path, ec);
    const std::uintmax_t size = file ? std::filesystem::file_size(path, ec) : 0;
    const auto folder = !file && std::filesystem::is_directory(path, ec) ? state_of(path) : std::nullopt;
    const auto time = folder        ? folder->newest
                      : file && !ec ? std::filesystem::last_write_time(path, ec)
                                    : std::filesystem::file_time_type{};
    const std::string content = folder ? folder->content : std::string{};
    if ((!file && !folder) || ec || (named && file)) {
        return read_anew(path, session, named, false, patience);
    }
    if (const auto at = kept.find(path); at != kept.end()) {
        const KeptMod& k = at->second;
        if (k.size == size && k.time == time && k.content == content && k.checked == measure &&
            (heads || !k.file.heads)) {
            at->second.used = ++last_use;
            return k.file;
        }
        kept.erase(at);
    }
    ModFile out = read_anew(path, session, named, heads, patience);
    // Not as a difference: an empty folder has the earliest time there is, and no clock counts that far.
    const auto now = std::filesystem::file_time_type::clock::now();
    if (!held(out) && (time < now - kFresh || time > now + kFresh)) {
        if (kept.size() >= 2 * kMostMods) {
            kept.clear();
        }
        make_room(kept, picture_bytes(out));
        kept.emplace(
            path,
            KeptMod{
                .size = size, .time = time, .checked = measure, .content = content, .used = ++last_use, .file = out});
    }
    return out;
}

// Works out the check numbers of the files that were only looked into, a little at each call.
class CheckNumbers {
public:
    // True when one more is known.
    bool work(ModShelf& shelf) {
        constexpr std::chrono::milliseconds kTime{6};
        constexpr std::size_t kPiece = std::size_t{256} << 10;
        const auto until = std::chrono::steady_clock::now() + kTime;
        while (std::chrono::steady_clock::now() < until) {
            if (!file_ && !begin(shelf)) {
                return false;
            }
            piece_.resize(static_cast<std::size_t>(std::min<std::uint64_t>(kPiece, file_->size() - at_)));
            if (!piece_.empty() && file_->read(at_, piece_)) {
                given_up_.insert(path_);  // it is read when somebody switches it on, and that says what is wrong
                file_.reset();
                continue;
            }
            sum_.update(std::span<const std::uint8_t>{piece_});
            at_ += piece_.size();
            if (at_ == file_->size()) {
                file_.reset();
                return end(shelf, to_hex(sum_.finish()));
            }
        }
        return false;
    }

private:
    bool begin(const ModShelf& shelf) {
        const auto next = std::ranges::find_if(shelf.files, [this](const ModFile& f) {
            return f.heads && f.sha256.empty() && !given_up_.contains(f.path);
        });
        if (next == shelf.files.end()) {
            return false;
        }
        path_ = next->path;
        formats::DiscStatus error;
        file_ = std::make_unique<formats::FileSource>(path_, &error);
        at_ = 0;
        sum_.reset();
        return true;  // one that cannot be opened has no bytes: the next read says so
    }
    bool end(ModShelf& shelf, const std::string& sha256) {
        if (at_ == 0) {
            given_up_.insert(path_);
            return false;
        }
        if (const auto kept = kept_mods().find(path_); kept != kept_mods().end() && kept->second.size == at_) {
            kept->second.file.sha256 = sha256;
        }
        const auto file = std::ranges::find(shelf.files, path_, &ModFile::path);
        if (file == shelf.files.end() || !file->heads) {
            return false;
        }
        file->sha256 = sha256;
        return true;
    }

    std::filesystem::path path_{};
    std::unique_ptr<formats::FileSource> file_{};
    std::uint64_t at_ = 0;
    Sha256 sum_{};
    std::vector<std::uint8_t> piece_{};
    std::set<std::filesystem::path> given_up_{};
};

// The id of an archive without reading the rest of it; empty = it does not say so easily.
std::string id_of(const std::filesystem::path& path) {
    formats::DiscStatus error;
    auto file = std::make_shared<formats::FileSource>(path, &error);
    if (error || file->size() > package::kMostPackageBytes) {
        return {};
    }
    constexpr formats::ZipLimits kLimits{.entries = 2 * package::kMostEntries,
                                         .directory_bytes = std::uint64_t{1} << 20};
    const auto zip = formats::ZipArchive::open(std::move(file), kLimits);
    if (!zip) {
        return {};
    }
    const auto main = std::ranges::find(zip->entries(), mods::mod_format().main_file, &formats::ZipEntry::name);
    if (main == zip->entries().end() || main->size > package::kMostTextBytes) {
        return {};
    }
    const auto bytes = zip->read(*main);
    if (!bytes) {
        return {};
    }
    const JsonParseResult json = parse_json(std::string(bytes->begin(), bytes->end()));
    const JsonValue* const head = json.value ? json.value->find("package") : nullptr;
    const JsonValue* const id = head != nullptr ? head->find("id") : nullptr;
    return id != nullptr && id->is_string() ? id->string : std::string{};
}

// Whether the player has switched on another file of this mod than the one that is there now.
bool is_changed(const ModShelf& shelf, const ModFile& file) {
    return std::ranges::find(shelf.changed, file.id(), &ModWish::id) != shelf.changed.end();
}

// The place of a remembered mod that was not found. `file` = the one that cannot be used and may be it, or null and
// `not_all`.
ModFile missed_mod(const ModWish& wish, const ModFile* file, const Said& not_all) {
    ModFile out{.name = wish.id, .wanted = wish.on, .known_as = wish.id, .missed = wish.digits};
    package::Problem why{.held = file == nullptr || held(*file)};
    if (file == nullptr) {
        why.text = not_all;
    } else if (why.held) {
        why.text = {std::format("{} cannot be read now and may be its file", file->name),
                    std::format("{} lässt sich gerade nicht lesen und könnte seine Datei sein", file->name)};
    } else {
        why.text = {std::format("{} cannot be used and may be its file", file->name),
                    std::format("{} lässt sich nicht verwenden und könnte seine Datei sein", file->name)};
    }
    out.read.problems.push_back(std::move(why));
    return out;
}

// Which file belongs to which entry of the remembered list; nothing = the entry has none.
struct Matches {
    std::vector<std::optional<std::size_t>> file_of{};
    std::vector<bool> taken{};
    void take(std::size_t wish, std::size_t file) {
        file_of[wish] = file;
        taken[file] = true;
    }
};

// First every file that is there as it was. Then the folders whose mod.json cannot be read: they say no id, and are
// taken for the remembered folders that are missed, so their author hears of the mistake; when there are fewer of them
// than are missed, nobody knows whose they are. Last another version of a mod.
Matches matches_of(std::vector<ModFile>& all, const std::vector<ModWish>& wishes) {
    Matches m{.file_of = std::vector<std::optional<std::size_t>>(wishes.size()),
              .taken = std::vector<bool>(all.size(), false)};
    const auto find = [&](std::size_t w, const auto& fits) {
        for (std::size_t i = 0; i < all.size() && !m.file_of[w]; ++i) {
            if (!m.taken[i] && fits(all[i])) {
                m.take(w, i);
            }
        }
    };
    for (std::size_t w = 0; w < wishes.size(); ++w) {
        find(w, [&](const ModFile& f) { return f.read.head.id == wishes[w].id && f.digits() == wishes[w].digits; });
    }
    std::vector<std::size_t> missed;
    for (std::size_t w = 0; w < wishes.size(); ++w) {
        if (!m.file_of[w] && wishes[w].digits == kFolderDigits) {
            missed.push_back(w);
        }
    }
    const auto unknown = [](const ModFile& f) { return f.folder && f.read.head.id.empty(); };
    if (static_cast<std::ptrdiff_t>(missed.size()) <= std::ranges::count_if(all, unknown)) {
        for (const std::size_t w : missed) {
            find(w, unknown);
            all[*m.file_of[w]].known_as = wishes[w].id;
        }
    }
    for (std::size_t w = 0; w < wishes.size(); ++w) {
        find(w, [&](const ModFile& f) { return f.read.head.id == wishes[w].id; });
        if (m.file_of[w] && !wishes[w].on && all[*m.file_of[w]].heads) {
            all[*m.file_of[w]].remembered = wishes[w].digits;  // nobody has asked which version it is
        }
    }
    return m;
}

// The files in the order of the remembered list, the others behind them; which are on, and which are gone. Another
// version of a mod stands where the remembered one stood, switched off: the lower one of two wins, so its place counts.
// One rule for all (docs/design/held-files.md): what the player has switched on stays so until he switches it off or
// takes it out of the folder. So a mod is only gone when nothing there can be its file, and it has only changed when
// nothing that is held can be the file he knows.
void put_in_order(ModShelf& shelf, const std::vector<ModWish>& wishes) {
    std::vector<ModFile> all = std::exchange(shelf.files, {});
    Matches found = matches_of(all, wishes);
    std::vector<bool> chosen(all.size(), false);  // by file: switched on as it is
    for (std::size_t w = 0; w < wishes.size(); ++w) {
        if (const auto i = found.file_of[w]; i && wishes[w].on && all[*i].digits() == wishes[w].digits) {
            chosen[*i] = true;
        }
    }
    std::vector<std::optional<ModFile>> missed(wishes.size());
    for (std::size_t w = 0; w < wishes.size(); ++w) {
        const ModWish& wish = wishes[w];
        if (found.file_of[w] && all[*found.file_of[w]].digits() == wish.digits) {
            continue;
        }
        // The files that do not say whose they are, also one that was taken for another folder.
        const ModFile *in_use = nullptr, *damaged = nullptr;
        for (const ModFile& f : all) {
            if (f.read.head.id.empty() && f.folder == (wish.digits == kFolderDigits)) {
                const ModFile*& first = held(f) ? in_use : damaged;
                first = first == nullptr ? &f : first;
            }
        }
        // Another version, unless it is on, too: then he has decided about it already.
        bool other = false;
        for (std::size_t i = 0; i < all.size(); ++i) {
            other = other || (all[i].read.head.id == wish.id && !chosen[i]);
        }
        if (in_use != nullptr || !shelf.not_all.en.empty()) {  // there again in a moment, so one that is off waits, too
            missed[w] = missed_mod(wish, in_use, shelf.not_all);
            if (found.file_of[w]) {  // the other version stands behind the list
                found.taken[*std::exchange(found.file_of[w], std::nullopt)] = false;
            }
        } else if (wish.on && other) {
            shelf.changed.push_back(wish);
        } else if (wish.on && damaged != nullptr) {
            missed[w] = missed_mod(wish, damaged, {});
        } else if (wish.on) {
            shelf.gone.push_back(wish);
        } else if (damaged != nullptr) {
            shelf.unseen.push_back(wish);
        }
    }
    for (std::size_t w = 0; w < wishes.size(); ++w) {
        if (missed[w]) {
            shelf.on.push_back(false);
            shelf.files.push_back(std::move(*missed[w]));
        } else if (found.file_of[w]) {
            ModFile& file = all[*found.file_of[w]];
            file.wanted = wishes[w].on && file.digits() == wishes[w].digits;
            shelf.on.push_back(file.wanted && file.read.mod != nullptr);
            shelf.files.push_back(std::move(file));
        }
    }
    for (std::size_t i = 0; i < all.size(); ++i) {
        if (!found.taken[i]) {
            shelf.on.push_back(false);
            shelf.files.push_back(std::move(all[i]));
        }
    }
}

// Which of the switched-on ones count, and what they make of the rules.
void settle(ModShelf& shelf, const Session& session) {
    const RulesOfGame& rules = session.rules;
    shelf.order.clear();
    shelf.contests.clear();
    shelf.fault = {};
    shelf.game = {};
    shelf.left_out.assign(shelf.files.size(), Said{});
    std::vector<std::shared_ptr<const mods::Mod>> wish;
    std::vector<std::size_t> file_of;
    for (std::size_t i = 0; i < shelf.files.size(); ++i) {
        if (shelf.on[i]) {
            wish.push_back(shelf.files[i].read.mod);
            file_of.push_back(i);
        }
    }
    if (wish.empty()) {
        return;
    }
    const mods::LoadOrder order = mods::load_order(wish);
    for (const mods::LeftOut& l : order.left_out) {
        shelf.left_out[file_of[l.mod]] = l.why;
    }
    mods::ChangedRules changed = mods::apply_mods(rules.base(), wish, order.order, rules.limits());
    for (mods::Contest& c : changed.contests) {
        c.loser = file_of[c.loser];
        c.winner = file_of[c.winner];
        shelf.contests.push_back(std::move(c));
    }
    // Two mods with a file for the same sound: the later one has it.
    std::map<const formats::SoundPlace*, std::vector<std::pair<std::size_t, std::string_view>>> has;
    for (const std::size_t m : order.order) {
        for (const mods::ModSound& s : wish[m]->sounds) {
            has[s.place].emplace_back(m, s.file);
        }
    }
    for (const auto& [place, who] : has) {  // every other one loses against the last one (#2157)
        const auto& [last, file] = who.back();
        for (const auto& [m, own] : who) {
            if (m != last) {
                shelf.contests.push_back({.place = std::string{file}, .loser = file_of[m], .winner = file_of[last]});
            }
        }
    }
    // The same for a picture.
    std::map<std::string_view, std::vector<std::size_t>> painted;
    for (const std::size_t m : order.order) {
        for (const mods::ModPicture& p : wish[m]->pictures) {
            painted[p.file].push_back(m);
        }
    }
    for (const auto& [file, who] : painted) {
        for (const std::size_t m : who) {
            if (m != who.back()) {
                shelf.contests.push_back(
                    {.place = std::string{file}, .loser = file_of[m], .winner = file_of[who.back()]});
            }
        }
    }
    // The same for a thing that two of them name.
    std::map<std::string, std::vector<std::size_t>> named;
    for (const std::size_t m : order.order) {
        for (std::string& thing : wish[m]->named_things(names_code(session))) {
            named[std::move(thing)].push_back(m);
        }
    }
    for (const auto& [thing, who] : named) {
        for (const std::size_t m : who) {
            if (m != who.back()) {
                shelf.contests.push_back({.place = thing, .loser = file_of[m], .winner = file_of[who.back()]});
            }
        }
    }
    // A switch of the rules that two of them want otherwise (#2942).
    mods::SetSwitches switches = mods::switches_of(wish, order.order, language_of(session));
    for (const mods::Contest& c : switches.contests) {
        shelf.contests.push_back({.place = c.place, .loser = file_of[c.loser], .winner = file_of[c.winner]});
    }
    RuleChangeLines lines{rule_change_lines(rules.base(), changed.numbers)};
    if (const std::string fault = rules.new_game_fault(lines); !fault.empty()) {
        // Each number is allowed, but not all of them together (a sum of weights that is 0). The reader's words are
        // English.
        const mods::Clash clash = mods::clash_of(fault, wish, order.order, rules.limits());
        const auto whose = [&](std::string_view language, std::string_view nobody) {
            return clash.mod ? wish[*clash.mod]->title(language) : std::string{nobody};
        };
        shelf.fault = {std::format("{}: {}", whose("en", "The mods"), clash.problem.sentence(Language::english)),
                       std::format("{}: {}", whose("de", "Die Mods"), clash.problem.sentence(Language::german))};
        OPENMOO2_LOG_WARN("app", "the switched-on mods cannot be used together: {}", fault);
        return;
    }
    for (const std::size_t m : order.order) {
        shelf.order.push_back(file_of[m]);
        const mods::Mod& mod = *wish[m];
        if (!lines.empty() && !mod.numbers.empty()) {
            shelf.game.mods.push_back({.id = mod.head.id, .version = mod.head.version.text(), .sha256 = mod.content});
        }
        if (!mod.script.empty()) {
            shelf.game.scripted.push_back(wish[m]);
        }
    }
    shelf.game.changes = std::move(lines);
    shelf.game.switches = std::move(switches.lines);
}

std::vector<ModWish> read_wishes(const std::vector<std::string>& texts) {
    std::vector<ModWish> out;
    for (const std::string& t : texts) {
        if (auto w = ModWish::read(t)) {
            out.push_back(std::move(*w));
        }
    }
    return out;
}
// The list to remember. Those that are gone stay in it until a new game has told of them, those with another file until
// the player has decided about it.
std::vector<std::string> wishes_of(const ModShelf& shelf) {
    std::vector<std::string> out;
    for (std::size_t i = 0; i < shelf.files.size(); ++i) {
        // A file nobody knows an id of has no place of its own to remember.
        if (!shelf.files[i].id().empty()) {
            out.push_back(
                ModWish{.id = shelf.files[i].id(), .digits = shelf.files[i].digits(), .on = shelf.files[i].wanted}
                    .text());
        }
    }
    for (const std::vector<ModWish>* lost : {&shelf.gone, &shelf.changed, &shelf.unseen}) {
        for (const ModWish& w : *lost) {
            out.push_back(w.text());
        }
    }
    // What is switched off says little more than its place: it is given up first, from the end. What the player has
    // switched on is never dropped, also when the list grows longer (#2157).
    for (std::size_t i = out.size(); i-- > 0 && out.size() > kMostMods;) {
        if (out[i].starts_with('-')) {
            out.erase(out.begin() + static_cast<std::ptrdiff_t>(i));
        }
    }
    return out;
}

std::string title_of(const ModFile& file, std::string_view language) {
    constexpr std::size_t kLongest = 60;  // what a good mod may have; this one may be faulty for its title (#2001)
    return file.read.mod ? file.read.mod->title(language)
                         : shortened(one_line(file.read.title.empty() ? file.name : file.read.title), kLongest);
}

// "a number" / "12 numbers in 3 tables".
std::string numbers_text(const mods::Mod& mod, bool german) {
    if (mod.numbers.size() == 1) {
        return german ? "1 Zahl der Regeln" : "1 number of the rules";
    }
    return german ? std::format("{} Zahlen der Regeln in {} {}", mod.numbers.size(), mod.tables,
                                mod.tables == 1 ? "Tabelle" : "Tabellen")
                  : std::format("{} numbers of the rules in {} {}", mod.numbers.size(), mod.tables,
                                mod.tables == 1 ? "table" : "tables");
}

// "2 switches of the rules"
std::string switches_text(const mods::Mod& mod, bool german) {
    const std::size_t count = mod.switches.size();
    return german ? std::format("{} Schalter der Regeln", count)
                  : std::format("{} {} of the rules", count, count == 1 ? "switch" : "switches");
}

// What it changes of the rules, both or one of them; for a mod that has one.
std::string rules_text(const mods::Mod& mod, bool german) {
    if (mod.switches.empty()) {
        return (german ? "Ändert " : "Changes ") + numbers_text(mod, german);
    }
    const std::string sets = switches_text(mod, german);
    if (mod.numbers.empty()) {
        return (german ? "Stellt " : "Sets ") + sets;
    }
    return (german ? "Ändert " : "Changes ") + numbers_text(mod, german) + (german ? " und stellt " : " and sets ") +
           sets;
}

// "Replaces 1 piece of music and 3 sounds."; empty = none.
std::string sounds_text(const mods::Mod& mod, bool german) {
    const auto music = static_cast<std::size_t>(
        std::ranges::count_if(mod.sounds, [](const mods::ModSound& s) { return s.place->music; }));
    const std::size_t effects = mod.sounds.size() - music;
    std::string out;
    if (music > 0) {
        out = german ? std::format("{} {}", music, music == 1 ? "Musikstück" : "Musikstücke")
                     : std::format("{} {} of music", music, music == 1 ? "piece" : "pieces");
    }
    if (effects > 0) {
        out += out.empty() ? "" : german ? " und " : " and ";
        out += german ? std::format("{} {}", effects, effects == 1 ? "Ton" : "Töne")
                      : std::format("{} {}", effects, effects == 1 ? "sound" : "sounds");
    }
    return out.empty() ? out : std::format("{} {}.", german ? "Ersetzt" : "Replaces", out);
}

// "Gives 3 things of the game their own names."; empty = none for data with names in this language.
std::string names_text(const mods::Mod& mod, std::string_view names, bool german) {
    const std::size_t things = mod.named_things(names).size();
    if (things == 0) {
        return {};
    }
    if (things == 1) {
        return german ? "Gibt einem Ding des Spiels einen eigenen Namen." : "Gives one thing of the game its own name.";
    }
    return german ? std::format("Gibt {} Dingen des Spiels einen eigenen Namen.", things)
                  : std::format("Gives {} things of the game their own names.", things);
}

// "Replaces 3 pictures."; empty = none.
std::string pictures_text(const mods::Mod& mod, bool german) {
    const std::size_t n = mod.pictures.size();
    return n == 0   ? std::string{}
           : german ? std::format("Ersetzt {} {}.", n, n == 1 ? "Bild" : "Bilder")
                    : std::format("Replaces {} {}.", n, n == 1 ? "picture" : "pictures");
}

// The pictures that are for another copy of the game, the first one by name; empty = none.
std::string elsewhere_text(const mods::Mod& mod, bool german) {
    const std::vector<std::string>& files = mod.pictures_elsewhere;
    if (files.empty()) {
        return {};
    }
    const std::string more =
        files.size() == 1 ? std::string{}
        : german          ? std::format(" und {} {}", files.size() - 1, files.size() == 2 ? "weiteres" : "weitere")
                          : std::format(" and {} more", files.size() - 1);
    return german ? std::format("Passt nicht zu deiner Kopie des Spiels und bleibt weg: {}{}.", files.front(), more)
                  : std::format("Does not fit your copy of the game and is left out: {}{}.", files.front(), more);
}

// The lines that paragraphs take in the box DETAILS, rather too many than too few.
std::size_t lines_of(std::string_view paragraphs) {
    std::size_t lines = 0;
    for (const auto part : std::views::split(paragraphs, '\n')) {
        lines += static_cast<std::size_t>(std::ranges::distance(part)) / kLettersOfLine + 1;
    }
    return lines;
}

// "Takes the place of: example.old-yards, example.old-mines." (#2957); empty = none.
std::string places_text(const mods::Mod& mod, bool german) {
    std::string out;
    for (const std::string& id : mod.replaces | std::views::take(kMostTold)) {
        out += (out.empty() ? "" : ", ") + id;
    }
    if (const std::size_t all = mod.replaces.size(); all > kMostTold) {
        out += german ? std::format(" und {} weitere", all - kMostTold) : std::format(" and {} more", all - kMostTold);
    }
    return out.empty() ? out : std::format("{}: {}.", german ? "Tritt an die Stelle von" : "Takes the place of", out);
}

// The signs of what is in a mod (S104).
std::string signs_of(const mods::Mod& mod, bool german) {
    std::string out;
    const auto sign = [&](bool there, std::string_view en, std::string_view de) {
        if (there) {
            out += out.empty() ? "" : ", ";
            out += german ? de : en;
        }
    };
    sign(!mod.numbers.empty() || !mod.switches.empty(), "Rules", "Regeln");
    sign(!mod.named_things().empty(), "Names", "Namen");
    sign(!mod.sounds.empty(), "Sounds", "Töne");
    sign(!mod.pictures.empty(), "Pictures", "Bilder");
    sign(!mod.script.empty(), "Script", "Skript");
    return out;
}

}  // namespace

// ---- the choice -----------------------------------------------------------------------------------------------------

std::filesystem::path mods_folder(const Options& options) {
    if (!options.mods_dir.empty()) {
        return content::from_utf8(options.mods_dir);
    }
    const std::filesystem::path saves = run_by_machine(options) ? std::filesystem::path{} : default_saves_dir();
    return saves.empty() ? saves : saves.parent_path() / "mods";
}

std::optional<ModWish> ModWish::read(std::string_view text) {
    ModWish out{.on = !text.starts_with('-')};
    text.remove_prefix(out.on ? 0 : 1);
    const std::size_t colon = text.find(':');
    if (colon == std::string_view::npos || !package::is_package_id(text.substr(0, colon))) {
        return std::nullopt;
    }
    out.id = text.substr(0, colon);
    out.digits = text.substr(colon + 1);
    const bool number =
        out.digits.size() == kDigits && out.digits.find_first_not_of("0123456789abcdef") == out.digits.npos;
    return number || out.digits == kFolderDigits ? std::optional{std::move(out)} : std::nullopt;
}

std::string ModWish::text() const {
    return std::format("{}{}:{}", on ? "" : "-", id, digits);
}

std::string ModFile::digits() const {
    if (!missed.empty()) {
        return missed;
    }
    if (heads && sha256.empty()) {
        return remembered.empty() ? std::string(kDigits, '0') : remembered;
    }
    return sha256.empty() ? std::string{kFolderDigits} : sha256.substr(0, kDigits);
}

std::uint64_t& most_kept_picture_bytes() noexcept {
    static std::uint64_t most = std::uint64_t{256} << 20;
    return most;
}
std::uint64_t kept_picture_bytes() {
    std::uint64_t sum = 0;
    for (const auto& [path, k] : kept_mods()) {
        sum += picture_bytes(k.file);
    }
    return sum;
}
void forget_read_mods() {
    kept_mods().clear();
}

int mod_folder_looks() noexcept {
    return looks;
}

int mods_read() noexcept {
    return reads;
}

ModShelf look_at_mods(const Options& options, const Session& session, ModLook look,
                      std::shared_ptr<Patience> patience) {
    ModShelf out;
    if (is_classic(session) || options.no_mods || !session.rules) {
        return out;
    }
    if (!patience) {
        patience = std::make_shared<Patience>();
    }
    const std::string measure = measure_of(session);
    if (!options.mods.empty()) {  // --mod: just these, all on, in this order
        out.fixed = true;
        for (const std::string& path : options.mods) {
            out.files.push_back(read_file(content::from_utf8(path), session, measure, true, false, patience));
            out.files.back().wanted = true;
            out.on.push_back(out.files.back().read.mod != nullptr);
        }
    } else {
        ++looks;
        out.folder = mods_folder(options);
        InFolder found = files_in(out.folder, !options.mods_dir.empty());
        const std::vector<ModWish> wishes = read_wishes(session.mods);
        const auto is_on = [&wishes](const std::string& id) {
            return id.empty() || std::ranges::any_of(wishes, [&id](const ModWish& w) { return w.on && w.id == id; });
        };
        for (const std::filesystem::path& path : found.files) {
            std::error_code ec;
            const bool off =
                look != ModLook::whole && std::filesystem::is_regular_file(path, ec) && !is_on(id_of(path));
            if (off && look == ModLook::on) {
                continue;
            }
            out.files.push_back(read_file(path, session, measure, false, off, patience));
        }
        out.not_all = std::move(found.not_all);
        out.folder_held = found.held;
        put_in_order(out, wishes);
    }
    settle(out, session);
    OPENMOO2_LOG_INFO("app", "mods: {} in {}, {} count for a new game, {} changed numbers, {} switches",
                      out.files.size(),
                      out.folder.empty() ? std::string{"the command line"} : log::path_str(out.folder),
                      out.order.size(), out.game.changes.lines().size(), out.game.switches.size());
    return out;
}

// Whether a look into the folder can find a mod that counts.
static bool any_mod_on(const Options& options, const Session& session) {
    return !is_classic(session) && !options.no_mods &&
           (!options.mods.empty() || std::ranges::any_of(read_wishes(session.mods), &ModWish::on));
}

std::vector<ListedPart> switched_on_mods(const Options& options, const Session& session) {
    return any_mod_on(options, session) ? listed_mods(look_at_mods(options, session, ModLook::on))
                                        : std::vector<ListedPart>{};
}

std::vector<sim::ModLine> switched_on_switches(const Options& options, const Session& session) {
    return any_mod_on(options, session) ? look_at_mods(options, session, ModLook::on).game.switches
                                        : std::vector<sim::ModLine>{};
}

std::string take_mods(const Options& options, Session& session) {
    session.new_game_mods = {.listed = std::vector<ListedPart>{}};
    session.new_game_mod_names.clear();
    if (!any_mod_on(options, session)) {
        return {};
    }
    const ModShelf shelf = look_at_mods(options, session, ModLook::on);
    const bool german = is_german(session);
    const std::string_view language = language_of(session);
    std::string out;
    std::size_t more = 0, said = 0;
    const auto say = [&](const std::string& text) {
        if (said == kMostTold) {
            ++more;
            return;
        }
        ++said;
        out += (out.empty() ? "" : "\n") + shortened(one_line(text), kLongestTold);
    };
    for (const ModWish& w : shelf.gone) {
        say(german ? std::format("Der Mod {} ist nicht mehr im Ordner der Mods.", w.id)
                   : std::format("The mod {} is gone from the folder of the mods.", w.id));
    }
    // What is told before every new game, and how that ends.
    bool decide = false, again = !shelf.fault.en.empty();
    for (const ModWish& w : shelf.changed) {
        const auto usable = std::ranges::find_if(
            shelf.files, [&w](const ModFile& f) { return f.read.head.id == w.id && f.read.mod != nullptr; });
        if (usable != shelf.files.end()) {
            decide = true;
            say(german ? std::format("Der Mod {} hat sich geändert, seit du ihn eingeschaltet hast.", w.id)
                       : std::format("The mod {} has changed since you switched it on.", w.id));
            continue;
        }
        again = true;
        const ModFile& f = *std::ranges::find(shelf.files, w.id, [](const ModFile& x) { return x.read.head.id; });
        const auto mistake = std::ranges::find(f.read.problems, false, &package::Problem::warning);
        say((german ? std::format("Der Mod {} hat sich geändert und lässt sich nicht verwenden: ", w.id)
                    : std::format("The mod {} has changed and cannot be used: ", w.id)) +
            mistake->sentence(session.language));
    }
    for (std::size_t i = 0; i < shelf.files.size(); ++i) {
        const ModFile& f = shelf.files[i];
        again = again || (f.wanted && !f.read.mod) || !shelf.left_out[i].en.empty();
        if (f.wanted && !f.missed.empty()) {
            const std::string& why = f.read.problems.front().text.in(session.language);
            say(german ? std::format("Der Mod {} wurde nicht gefunden: {}. Er bleibt eingeschaltet.", f.name, why)
                       : std::format("The mod {} was not found: {}. It stays switched on.", f.name, why));
        } else if (f.wanted && !f.read.mod && !f.read.problems.empty()) {
            const auto mistake = std::ranges::find(f.read.problems, false, &package::Problem::warning);
            say(std::format("{}: {}", f.name, mistake->sentence(session.language)));
        } else if (!shelf.left_out[i].en.empty()) {
            say(std::format("{}: {}.", title_of(f, language), shelf.left_out[i].in(session.language)));
        }
    }
    if (!shelf.fault.en.empty()) {
        say(shelf.fault.in(session.language));
    }
    for (const std::size_t i : shelf.order) {
        session.new_game_mod_names.push_back(
            std::format("{} {}", title_of(shelf.files[i], language), shelf.files[i].read.head.version.text()));
    }
    session.new_game_mods = shelf.game;
    session.new_game_mods.listed = listed_mods(shelf);
    // Whoever names a mod with --mod has decided about its script; mostly that is its author.
    std::vector<std::shared_ptr<const mods::Mod>>& scripted = session.new_game_mods.scripted;
    for (const auto& mod : scripted) {
        if (shelf.fixed) {
            allow_script_mark(session, mods::script_mark(*mod), false);
        } else if (!script_mark_allowed(session, mods::script_mark(*mod))) {  // an author's folder has a new text
            const std::string title = quoted_title(mod->title(language), kLongestNote);
            say(german
                    ? std::format("Das Skript des Mods {} hast du noch nicht erlaubt: Schalte den Mod im Fenster Mods "
                                  "aus und wieder ein.",
                                  title)
                    : std::format("You have not allowed the script of the mod {} yet: switch the mod off and on again "
                                  "in the window Mods.",
                                  title));
        }
    }
    std::erase_if(scripted,
                  [&session](const auto& mod) { return !script_mark_allowed(session, mods::script_mark(*mod)); });
    for (; scripted.size() > mods::kMostScripts; scripted.pop_back()) {
        const std::string title = quoted_title(scripted.back()->title(language), kLongestNote);
        say(german
                ? std::format("Höchstens {} Mods mit einem Skript gelten in einem Spiel: Das Skript von {} bleibt weg.",
                              mods::kMostScripts, title)
                : std::format("At most {} mods with a script count in a game: the script of {} is left out.",
                              mods::kMostScripts, title));
    }
    // Those that are gone are told once: the window cannot show them, so nobody could switch them off there. Those the
    // box had no room for wait for the next new game.
    if (!shelf.gone.empty()) {
        for (const ModWish& w : shelf.gone | std::views::take(kMostTold)) {
            std::erase(session.mods, w.text());
        }
        if (session.remember_mods) {
            session.remember_mods(session.mods);
        }
    }
    if (more > 0) {
        out += german ? std::format("\nUnd {} weitere.", more) : std::format("\nAnd {} more.", more);
    }
    if (decide) {
        out += german ? "\nDas kommt vor jedem neuen Spiel, bis du im Fenster Mods entscheidest: Schalte einen "
                        "geänderten Mod ein, damit er gilt, und wieder aus, wenn du ihn nicht willst."
                      : "\nThis comes before every new game until you decide in the window Mods: switch a changed mod "
                        "on to use it, and off again to do without it.";
    }
    if (again && !shelf.fixed) {
        out += german ? "\nWas ohne Wirkung ist, nennt jedes neue Spiel, bis du es im Fenster Mods ausschaltest."
                      : "\nEvery new game names what has no effect until you switch it off in the window Mods.";
    }
    if (!out.empty()) {
        out +=
            german ? "\nDas neue Spiel beginnt ohne diese Änderungen." : "\nThe new game begins without these changes.";
    }
    return out;
}

std::string new_game_mod_names(const Session& session) {
    std::string out;
    for (const std::string& name : session.new_game_mod_names) {
        out += (out.empty() ? "" : ", ") + name;
    }
    return out;
}

// ---- the window -----------------------------------------------------------------------------------------------------

std::vector<ui::ModRow> mod_rows(const ModShelf& shelf, const Session& session) {
    const bool german = is_german(session);
    const std::string_view language = language_of(session);
    const auto own = [german](std::string_view en, std::string_view de) { return std::string{german ? de : en}; };
    std::vector<ui::ModRow> out;
    for (std::size_t i = 0; i < shelf.files.size(); ++i) {
        const ModFile& f = shelf.files[i];
        const package::Head& head = f.read.head;
        // A changed one that cannot be used can only be switched off, so it stands there as on.
        const bool changed = is_changed(shelf, f);
        ui::ModRow row{.title = title_of(f, language), .on = f.wanted || (changed && !f.read.mod)};
        const std::string author = head.authors.empty() ? std::string{} : head.authors.front().name;
        const auto mistake = std::ranges::find(f.read.problems, false, &package::Problem::warning);
        if (!f.read.mod) {
            row.usable = false;
            if (!f.missed.empty()) {
                const std::string& why = f.read.problems.front().text.in(session.language);
                row.text = german ? std::format("Dieser Mod wurde nicht gefunden: {}. Seine Wahl bleibt gemerkt.", why)
                                  : std::format("This mod was not found: {}. Your choice is remembered.", why);
                row.details = row.text;
                out.push_back(std::move(row));
                continue;
            }
            row.about = f.name;
            row.text = (changed ? own("This is no longer the file you switched on, and it cannot be used. ",
                                      "Das ist nicht mehr die Datei, die du eingeschaltet hast, und sie lässt sich "
                                      "nicht verwenden. ")
                                : own("This mod cannot be used. ", "Dieser Mod lässt sich nicht verwenden. ")) +
                       (mistake == f.read.problems.end() ? std::string{} : mistake->sentence(session.language));
            constexpr std::size_t kMost = 2 * kMostTold;  // nothing else stands in this box
            for (const package::Problem& p : f.read.problems | std::views::take(kMost)) {
                row.details +=
                    (row.details.empty() ? "" : "\n") + shortened(p.sentence(session.language), kLongestTold);
            }
            if (const std::size_t all = f.read.problems.size(); all > kMost) {
                row.details +=
                    german ? std::format("\nund {} weitere", all - kMost) : std::format("\nand {} more", all - kMost);
            }
            out.push_back(std::move(row));
            continue;
        }
        const mods::Mod& mod = *f.read.mod;
        row.signs = signs_of(mod, german);
        const std::string names = names_text(mod, names_code(session), german);
        row.about = std::format("{}, {} {}, {}", author, own("version", "Version"), head.version.text(), head.licence);
        const auto line = [&row](const std::string& text) { row.text += (row.text.empty() ? "" : "\n") + text; };
        // Sounds whose head is good and that were refused when they were played (#2605).
        std::vector<std::string> wrong;
        for (const mods::ModSound& s : mod.sounds) {
            if (const auto why = found_wrong(s.where.file, s.file)) {
                const package::Problem told{.file = s.file, .text = {why->en, why->de}};
                wrong.push_back(shortened(told.sentence(session.language), kLongestTold));
            }
        }
        // First what the program has to say, then the author's words: the window may have no room for all of them.
        if (shelf.fixed) {
            line(own("Chosen with --mod for this run: switch and order cannot be changed here.",
                     "Mit --mod für diesen Lauf gewählt: Schalter und Reihenfolge lassen sich hier nicht ändern."));
        }
        if (!row.on && changed) {
            line(own(
                "This is no longer the file you switched on. Switch it on to use it, and off again to do without it.",
                "Das ist nicht mehr die Datei, die du eingeschaltet hast. Schalte sie ein, damit sie gilt, und wieder "
                "aus, wenn du sie nicht willst."));
        }
        if (f.folder && std::ranges::count_if(shelf.files, [&](const ModFile& other) {
                            return other.folder && other.read.head.id == head.id;
                        }) > 1) {
            line(german ? std::format("Zwei Ordner haben die id {}: Gib jedem Mod eine eigene.", head.id)
                        : std::format("Two folders have the id {}: give each mod one of its own.", head.id));
        }
        if (!shelf.left_out[i].en.empty()) {
            line(own("Switched on, but has no effect: ", "Eingeschaltet, aber ohne Wirkung: ") +
                 shelf.left_out[i].in(session.language) + ".");
        } else if (row.on && !shelf.fault.en.empty()) {
            line(shelf.fault.in(session.language));
        } else if (mod.numbers.empty() && mod.switches.empty() && mod.sounds.empty() && names.empty() &&
                   mod.script.empty() && mod.pictures.empty()) {
            line(mod.named_things().empty() && !mod.replaces.empty() ? places_text(mod, german)
                 : !mod.pictures_elsewhere.empty() ? own("Changes nothing here.", "Ändert hier nichts.")
                 : mod.named_things().empty()
                     ? own("Changes nothing in this version of OpenMOO2.",
                           "Ändert in dieser Version von OpenMOO2 nichts.")
                     : own("Changes nothing here: its names are for a copy of the game in another language.",
                           "Ändert hier nichts: Seine Namen sind für ein Spiel in einer anderen Sprache."));
        } else if (!mod.numbers.empty() || !mod.switches.empty()) {
            line(rules_text(mod, german) + ". " +
                 (session.in_game ? own("Applies from the next new game on; this game goes on with its own rules.",
                                        "Gilt ab dem nächsten neuen Spiel; dieses Spiel geht mit seinen eigenen "
                                        "Regeln weiter.")
                                  : own("Applies from the next new game on.", "Gilt ab dem nächsten neuen Spiel.")));
        }
        if (!mod.script.empty() && shelf.left_out[i].en.empty() && (!row.on || shelf.fault.en.empty())) {
            line(
                own("Brings a script that acts between the turns. It counts from the next new game on, in a game with "
                    "one person.",
                    "Bringt ein Skript mit, das zwischen den Spielzügen handelt. Es gilt ab dem nächsten neuen Spiel, "
                    "in einem Spiel mit einer Person."));
        }
        if (!mod.sounds.empty() && shelf.left_out[i].en.empty() && (!row.on || shelf.fault.en.empty())) {
            line(sounds_text(mod, german) + " " +
                 (session.comforts.own_sounds
                      ? own("Sounds take effect as soon as this window is closed.",
                            "Töne gelten, sobald dieses Fenster geschlossen ist.")
                      : own("But \"Own sounds\" is off on the page Sound of the options.",
                            "Aber \"Eigene Töne\" ist in den Optionen auf der Seite Audio aus.")));
            if (!wrong.empty()) {  // the first one, DETAILS has the others
                line(own("Not played: ", "Wird nicht gespielt: ") + wrong.front() + ".");
            }
        }
        if (!names.empty() && shelf.left_out[i].en.empty() && (!row.on || shelf.fault.en.empty())) {
            line(names + " " +
                 own("Names take effect as soon as this window is closed.",
                     "Namen gelten, sobald dieses Fenster geschlossen ist."));
        }
        if (!mod.pictures.empty() && shelf.left_out[i].en.empty() && (!row.on || shelf.fault.en.empty())) {
            line(pictures_text(mod, german) + " " +
                 own("Pictures take effect as soon as this window is closed.",
                     "Bilder gelten, sobald dieses Fenster geschlossen ist."));
        }
        if (!mod.pictures_elsewhere.empty()) {
            line(elsewhere_text(mod, german));
        }
        // Who wants the same number: the lower one has it.
        for (std::size_t k = 0; k < shelf.files.size(); ++k) {
            const auto wins = std::ranges::count_if(
                shelf.contests, [&](const mods::Contest& c) { return c.winner == i && c.loser == k; });
            const auto loses = std::ranges::count_if(
                shelf.contests, [&](const mods::Contest& c) { return c.winner == k && c.loser == i; });
            const std::string other = title_of(shelf.files[k], language);
            // What others need, and hints, go before the order of the list: then the one above can count later (#2157).
            if (loses > 0) {
                const std::string where = k > i ? own("stands lower", "steht tiefer")
                                                : own("counts after this one", "zählt nach diesem hier");
                line(german ? std::format("{} {} und bestimmt {} davon.", other, where, loses)
                            : std::format("{} {} and decides {} of them.", other, where, loses));
            }
            if (wins > 0) {
                const std::string where =
                    i > k ? own("stands lower", "steht tiefer") : own("counts after it", "zählt danach");
                line(german ? std::format("{} ändert auch {} davon; dieser hier {} und bestimmt.", other, wins, where)
                            : std::format("{} also changes {} of them; this one {} and decides.", other, wins, where));
            }
        }
        const std::string summary = head.summary.empty()
                                        ? std::string{}
                                        : one_line(mod.words.find(head.summary, language, head.default_language));
        if (!summary.empty()) {
            line(own("The author says: ", "Der Autor schreibt: ") + summary);
        }
        const auto detail = [&row](const std::string& text) {
            row.details += (row.details.empty() ? "" : "\n") + text;
        };
        detail(std::format("{} {}", head.id, head.version.text()));
        const auto and_more = [&](std::size_t all) {
            if (all > kMostTold) {
                detail(german ? std::format("und {} weitere", all - kMostTold)
                              : std::format("and {} more", all - kMostTold));
            }
        };
        for (const package::Author& a : head.authors | std::views::take(kMostTold)) {
            detail(shortened(a.role.empty() ? a.name : std::format("{} ({})", a.name, a.role), kLongestNote));
        }
        and_more(head.authors.size());
        detail(own("Licence: ", "Lizenz: ") + head.licence);
        if (!mod.numbers.empty() || !mod.switches.empty()) {
            detail(rules_text(mod, german) + ".");
        }
        if (!mod.script.empty()) {
            detail(german ? std::format("Bringt ein Skript mit ({} Bytes).", mod.script.size())
                          : std::format("Brings a script ({} bytes).", mod.script.size()));
        }
        if (!mod.sounds.empty()) {
            detail(sounds_text(mod, german));
        }
        if (!mod.pictures.empty()) {
            detail(pictures_text(mod, german));
        }
        if (!names.empty()) {
            detail(names);
        }
        if (!mod.replaces.empty()) {
            detail(places_text(mod, german));
        }
        // Up to three notes of both kinds together, fewer when the mod brings so much that the box would be higher than
        // the screen; the end of the box is made first.
        std::vector<std::string> notes = wrong;
        for (const package::Problem& p : f.read.problems) {
            notes.push_back(shortened(p.sentence(session.language), kLongestTold));
        }
        for (const std::string& name : f.passed_over) {
            notes.push_back(own("Left out, no file of a mod: ", "Bleibt weg, keine Datei eines Mods: ") +
                            shortened(name, kLongestNote));
        }
        std::string end;
        const auto at_the_end = [&end](const std::string& text) { end += (end.empty() ? "" : "\n") + text; };
        if (f.heads && f.sha256.empty()) {
            at_the_end(own("The check number of the file is being worked out: open this box again in a moment.",
                           "Die Prüfzahl der Datei wird gerade berechnet: Öffne dieses Fenster gleich noch einmal."));
        } else if (f.sha256.empty()) {
            at_the_end(own("A folder, which may change at any time.", "Ein Ordner, der sich jederzeit ändern kann."));
        } else {
            // In groups of four, so that two people can compare it by reading it aloud.
            constexpr std::size_t kGroup = 4;
            std::string number;
            for (std::size_t at = 0; at < f.sha256.size(); at += kGroup) {
                number += (at == 0 ? "" : " ") + f.sha256.substr(at, kGroup);
            }
            at_the_end(own("Check number of the file: ", "Prüfzahl der Datei: ") + number);
            row.check = number.substr(0, 3 * kGroup + 2);  // 12 signs and their two blanks (#1713)
        }
        if (!summary.empty()) {
            at_the_end(own("The author says: ", "Der Autor schreibt: ") + shortened(summary, kLongestSummaryTold));
        }
        std::size_t told = 0;
        for (std::size_t lines = lines_of(row.details) + lines_of(end) + 1; told < std::min(notes.size(), kMostTold);
             ++told) {
            lines += lines_of(notes[told]);
            if (told > 0 && lines > kMostDetailLines) {
                break;
            }
            detail(notes[told]);
        }
        if (notes.size() > told) {
            detail(german ? std::format("und {} weitere", notes.size() - told)
                          : std::format("and {} more", notes.size() - told));
        }
        detail(end);
        out.push_back(std::move(row));
    }
    return out;
}

ui::ModsScreen::Actions mod_actions(Session& session, const std::shared_ptr<ModShelf>& shelf) {
    // Every change is remembered at once and asks anew which of them count.
    const auto changed = [&session, shelf] {
        session.mods = wishes_of(*shelf);
        ++session.mods_switched;
        if (session.remember_mods) {
            session.remember_mods(session.mods);
        }
        settle(*shelf, session);
        return mod_rows(*shelf, session);
    };
    // Of one that is off only the head was read. Now it is read to its end, and what is read then is what counts.
    const auto read_to_its_end = [&session, shelf](std::size_t row) {
        ModFile& file = shelf->files[row];
        if (file.heads) {
            ModFile whole =
                read_file(file.path, session, measure_of(session), false, false, std::make_shared<Patience>());
            whole.known_as = file.id();
            file = std::move(whole);
        }
    };
    ui::ModsScreen::Actions actions;
    actions.toggle = [&session, shelf, changed, read_to_its_end](std::size_t row) {
        if (shelf->fixed) {
            return mod_rows(*shelf, session);
        }
        read_to_its_end(row);
        ModFile& file = shelf->files[row];
        shelf->on[row] = file.wanted = !file.wanted && file.read.mod != nullptr;
        // Whoever switches the new version has seen that the old one is gone.
        std::erase_if(shelf->changed, [&file](const ModWish& w) { return w.id == file.id(); });
        OPENMOO2_LOG_INFO("app", "mod {} {} switched {}", file.id(), file.read.head.version.text(),
                          shelf->on[row] ? "on" : "off");
        return changed();
    };
    actions.ask = [&session, shelf, read_to_its_end](std::size_t row,
                                                     std::function<void()> then) -> std::optional<ui::Transition> {
        if (!shelf->fixed) {
            read_to_its_end(row);  // nobody is asked about the script of a mod that cannot be used
        }
        const ModFile& file = shelf->files[row];
        const std::string mark = file.read.mod ? mods::script_mark(*file.read.mod) : std::string{};
        if (shelf->fixed || script_mark_allowed(session, mark)) {
            return std::nullopt;
        }
        auto question =
            ask_for_marks(session,
                          mod_script_question(session, title_of(file, language_of(session)),
                                              !file.read.mod->window.empty(), file.read.mod->wants_orders()),
                          {mark}, [then = std::move(then)](bool yes) {
                              if (yes) {
                                  then();
                              }
                              return ui::Transition::stay();
                          });
        if (!question) {  // without the question the mod stays off
            OPENMOO2_LOG_ERROR("app", "mods: the question about a script cannot be shown: {}", question.error());
            return ui::Transition::stay();
        }
        return std::move(*question);
    };
    actions.move = [&session, shelf, changed](std::size_t row, bool down) {
        if (shelf->fixed) {
            return mod_rows(*shelf, session);
        }
        const std::size_t to = down ? row + 1 : row - 1;
        std::swap(shelf->files[row], shelf->files[to]);
        const bool was = shelf->on[row];
        shelf->on[row] = shelf->on[to];
        shelf->on[to] = was;
        return changed();
    };
    actions.later = [&session, shelf, numbers = std::make_shared<CheckNumbers>()]() {
        return numbers->work(*shelf) ? std::optional{mod_rows(*shelf, session)} : std::nullopt;
    };
    return actions;
}

void make_mods_folder(const ModShelf& shelf, const Session& session) {
    // One that is away for a moment: an empty folder in its place would say that every mod is gone.
    if (shelf.folder.empty() || (!shelf.not_all.en.empty() && !session.mods.empty())) {
        return;
    }
    std::error_code ec;  // not made: the window names it all the same
    std::filesystem::create_directories(shelf.folder, ec);
}

std::string no_mods_text(Language language) {
    return language == Language::german ? "Das Programm wurde mit --no-mods gestartet: Die Mods im Ordner sind aus. "
                                          "Ein geladenes Spiel behält die "
                                          "Regeln und Skripte, mit denen es begonnen wurde."
                                        : "The program was started with --no-mods: the mods in the folder are off. A "
                                          "loaded game keeps the rules "
                                          "and scripts it was begun with.";
}

Expected<std::unique_ptr<ui::Screen>, std::string> open_mods(const Options& options, Session& session) {
    if (is_classic(session)) {
        return Unexpected<std::string>{"mods are a part of the Remake; Classic is the original game"};
    }
    if (!session.assets || !session.rules) {
        return Unexpected<std::string>{"mods: the data or the rule tables are not open"};
    }
    auto art = ui::load_metal_art(*session.assets);
    if (!art) {
        return Unexpected<std::string>{art.error()};
    }
    const auto shelf = std::make_shared<ModShelf>(look_at_mods(options, session, ModLook::heads));
    make_mods_folder(*shelf, session);  // the player is sent there to put a file in
    std::string nothing =
        options.no_mods ? no_mods_text(session.language)
        : shelf->not_all.en == too_long_words().en
            ? std::format("{}. {}",
                          is_german(session) ? "Der Pfad des Ordners der Mods ist zu lang"
                                             : "The path of the folder of the mods is too long",
                          long_path_advice(session.language))
        : shelf->not_all.en == mod_too_long_words().en
            ? std::format("{}. {}",
                          is_german(session) ? "Der Pfad eines Mods ist zu lang" : "The path of a mod is too long",
                          long_path_advice(session.language))
        : !shelf->not_all.en.empty()
            ? (is_german(session)
                   ? std::format("Der Ordner der Mods lässt sich gerade nicht lesen: {}",
                                 content::to_utf8(shelf->folder))
                   : std::format("The folder of the mods cannot be read now: {}", content::to_utf8(shelf->folder)))
        : is_german(session)
            ? std::format(
                  "Hier ist noch kein Mod. Lege die Datei eines Mods (.ommod) in diesen Ordner und öffne das "
                  "Fenster noch einmal: {}",
                  content::to_utf8(shelf->folder))
            : std::format(
                  "There is no mod yet. Put the file of a mod (.ommod) into this folder and open the window "
                  "again: {}",
                  content::to_utf8(shelf->folder));
    auto screen = std::make_unique<ui::ModsScreen>(std::move(*art), mod_rows(*shelf, session), std::move(nothing),
                                                   session.language, mod_actions(session, shelf));
    screen->offer_read([&session](const std::string& title, const std::string& text) {  // the boxes of a campaign
        return show_campaign_boxes(session, {{title.empty() ? std::string{"Mods"} : title, text}}, {});
    });
    return std::unique_ptr<ui::Screen>{std::move(screen)};
}

}  // namespace openmoo2::app
