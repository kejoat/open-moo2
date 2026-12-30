// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The import: copies the player's game files into the program's data folder, verifies them and writes a manifest.
#include "openmoo2/content/importer.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <format>
#include <fstream>
#include <map>
#include <optional>
#include <ranges>
#include <set>
#include <span>
#include <sstream>

#include "openmoo2/content/error.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/prepared.hpp"
#include "openmoo2/content/source.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/read_file.hpp"
#include "openmoo2/core/safe_file.hpp"
#include "openmoo2/core/sha256.hpp"
#include "openmoo2/core/version.hpp"
#include "openmoo2/formats/lbx.hpp"

namespace openmoo2::content {
namespace fs = std::filesystem;
namespace {

constexpr std::size_t kCopyBuffer = 1U << 20;

// Quotes, backslashes and control characters escaped for the manifest.
std::string json_escape(std::string_view text) {
    std::string out;
    for (const char ch : text) {
        const auto c = static_cast<unsigned char>(ch);
        switch (ch) {
            case '"':
                out += "\\\"";
                break;
            case '\\':
                out += "\\\\";
                break;
            default:
                if (c < 0x20) {
                    out += std::format("\\u{:04x}", c);
                } else {
                    out += ch;
                }
        }
    }
    return out;
}

// Value of `"key": "text"` or `"key": 123` in one line of our own manifest ("" if absent). Strings are unescaped
// only for \\ and \" (the characters json_escape produces besides \u00XX, which never occur in the fields read).
std::string field(std::string_view line, std::string_view key) {
    const std::string needle = std::format("\"{}\":", key);
    const std::size_t at = line.find(needle);
    if (at == std::string_view::npos) {
        return {};
    }
    std::size_t i = at + needle.size();
    while (i < line.size() && line[i] == ' ') {
        ++i;
    }
    std::string out;
    if (i < line.size() && line[i] == '"') {
        for (++i; i < line.size() && line[i] != '"'; ++i) {
            if (line[i] == '\\' && i + 1 < line.size()) {
                ++i;
            }
            out += line[i];
        }
    } else {
        while (i < line.size() && line[i] != ',' && line[i] != '}' && line[i] != ' ') {
            out += line[i++];
        }
    }
    return out;
}

// A quoted JSON string, and the whole manifest file as text (one file entry per line).
std::string jstr(std::string_view v) {
    return '"' + json_escape(v) + '"';
}

std::string manifest_text(const Manifest& m) {
    std::string t = "{\n";
    t += "  \"format\": 1,\n";
    t += std::format("  \"tool\": {},\n", jstr(version_string()));
    t += std::format("  \"source\": {},\n", jstr(m.source));
    t += std::format("  \"edition\": {},\n", jstr(m.edition_id));
    t += std::format("  \"edition_label\": {},\n", jstr(m.edition_label));
    t += std::format("  \"match\": {},\n", jstr(m.match));
    t += std::format("  \"community_patch\": {},\n", jstr(m.community_patch));
    t += std::format("  \"original_language\": {},\n", jstr(m.original_language));
    t += std::format("  \"english_texts\": {},\n", jstr(m.english_texts));
    t += std::format("  \"text_source\": {},\n", jstr(m.text_source));
    t += std::format("  \"patched_from\": {},\n", jstr(m.patched_from));
    t += std::format("  \"patch_source\": {},\n", jstr(m.patch_source));
    std::string langs;
    for (const std::string& l : m.languages) {
        langs += (langs.empty() ? "" : ", ") + jstr(l);
    }
    t += std::format("  \"languages\": [{}],\n", langs);
    t += "  \"files\": [\n";
    for (std::size_t i = 0; i < m.files.size(); ++i) {
        const ManifestFile& f = m.files[i];
        t += std::format("    {{\"name\": {}, \"size\": {}, \"sha256\": \"{}\", \"known\": {}}}{}\n", jstr(f.name),
                         f.size, f.sha256, f.known ? "true" : "false", i + 1 < m.files.size() ? "," : "");
    }
    t += "  ]\n}\n";
    return t;
}

// The name a file has until it is complete.
fs::path with_part(fs::path target) {
    target += ".part";
    return target;
}

// Renames; a file that another program holds for a moment (a virus scanner) gets some more tries.
void move_file(const fs::path& from, const fs::path& to,
               std::chrono::steady_clock::time_point until = std::chrono::steady_clock::now() + kPatience) {
    std::error_code ec;
    do {
        ec.clear();
        fs::rename(from, to, ec);
        if (!ec) {
            return;
        }
    } while (wait_for_next_try(until));
    throw ImportError("io-error",
                      std::format("cannot rename '{}' to '{}': {}", to_utf8(from), to_utf8(to), ec.message()),
                      "cannot-rename", {to_utf8(from), to_utf8(to), ec.message()});
}

// Writes `text` to a *.part file and renames it over `target`.
void write_atomically(const fs::path& target, const std::string& text) {
    const fs::path tmp = with_part(target);
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        out << text;
        out.flush();
        if (!out) {
            throw ImportError("io-error", std::format("cannot write '{}'", to_utf8(tmp)), "cannot-write",
                              {to_utf8(tmp)});
        }
    }
    move_file(tmp, target);
    OPENMOO2_LOG_DEBUG("content", "wrote {} ({} bytes)", log::path_str(target), text.size());
}

// `inner` is `outer` or lies below it.
bool inside(const fs::path& inner, const fs::path& outer) {
    std::error_code ec;
    const fs::path a = fs::weakly_canonical(inner, ec);
    const fs::path b = fs::weakly_canonical(outer, ec);
    auto ai = a.begin();
    for (auto bi = b.begin(); bi != b.end(); ++bi, ++ai) {
        if (ai == a.end() || *ai != *bi) {
            return false;
        }
    }
    return true;
}

// Copies `from` to `to` (via to.part). The caller reads the copy back and compares its hash with the source's: that one
// pass checks the write and that the source did not change since it was hashed, so the copy itself does not hash.
void copy_bytes(const fs::path& from, const fs::path& to) {
    std::ifstream in(from, std::ios::binary);
    if (!in) {
        throw ImportError("io-error", std::format("cannot open '{}' for reading", to_utf8(from)), "open-read",
                          {to_utf8(from)});
    }
    const fs::path part = with_part(to);
    std::ofstream out(part, std::ios::binary | std::ios::trunc);
    if (!out) {
        throw ImportError("io-error", std::format("cannot create '{}'", to_utf8(part)), "cannot-create",
                          {to_utf8(part)});
    }
    std::uint64_t copied = 0;
    std::vector<char> buffer(kCopyBuffer);
    while (in) {
        in.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
        const std::streamsize got = in.gcount();
        if (got > 0) {
            out.write(buffer.data(), got);
            copied += static_cast<std::uint64_t>(got);
            if (!out) {
                break;
            }
        }
    }
    if (out) {
        out.flush();
    }
    if (!out) {
        std::error_code ignore;
        out.close();
        fs::remove(part, ignore);  // do not leave half a file behind
        throw ImportError("io-error",
                          std::format("write error in '{}' after {} bytes (disk full?)", to_utf8(part), copied),
                          "write-error", {to_utf8(part), std::to_string(copied)});
    }
    if (!in.eof()) {
        throw ImportError("io-error", std::format("read error in '{}' after {} bytes", to_utf8(from), copied),
                          "read-error", {to_utf8(from), std::to_string(copied)});
    }
    out.close();
    std::error_code ec;
    fs::remove(to, ec);
    move_file(part, to);
    OPENMOO2_LOG_TRACE("content", "copied {} to {}: {} bytes", log::path_str(from), log::path_str(to), copied);
}

// "a, b, c" for messages.
std::string join_names(const std::set<std::string>& names) {
    std::string out;
    for (const std::string& n : names) {
        out += (out.empty() ? "" : ", ") + n;
    }
    return out;
}

// The table knows a file of this name with this hash (in any edition).
bool known_file(const EditionTable& table, std::string_view name, std::string_view sha) {
    return std::ranges::any_of(table.files, [&](const KnownFile& k) { return k.name == name && k.sha256 == sha; });
}

// The file exists with this size and hash.
bool file_is(const fs::path& p, std::uint64_t size, const std::string& sha) {
    std::error_code ec;
    if (!fs::is_regular_file(p, ec) || fs::file_size(p, ec) != size) {
        return false;
    }
    return hash_file(p) == sha;
}

}  // namespace

Manifest read_manifest(const fs::path& data_dir) {
    const fs::path path = data_dir / std::string(kManifestName);
    constexpr std::uint64_t kMostBytes = 16ULL * 1024 * 1024;
    auto text = read_file_text(path, kMostBytes, kPatience);
    if (!text && text.error().why == ReadError::Why::unreadable) {  // there, but another program holds it (#1113)
        throw ImportError("io-error", std::format("'{}': {}", to_utf8(path), text.error().text()), "manifest-held",
                          {to_utf8(path)});
    }
    if (!text) {
        throw ImportError("no-manifest",
                          std::format("'{}' not found: the data folder '{}' has no import yet "
                                      "(run 'openmoo2-tool import run')",
                                      to_utf8(path), to_utf8(data_dir)),
                          "no-manifest", {to_utf8(path), to_utf8(data_dir)});
    }
    // Our own layout, read line by line: head fields first, then one file entry per line.
    std::istringstream in(std::move(*text));
    Manifest m;
    std::string line;
    bool in_files = false;
    bool saw_format = false;
    while (std::getline(in, line)) {
        if (line.find("\"files\": [") != std::string::npos) {
            in_files = true;
        } else if (in_files) {
            if (line.find("\"name\"") == std::string::npos) {
                continue;
            }
            ManifestFile f;
            f.name = field(line, "name");
            const std::string size = field(line, "size");
            f.sha256 = field(line, "sha256");
            f.known = field(line, "known") == "true";
            // from_chars refuses letters, a sign and a number that does not fit; everything has to be read.
            const char* const size_end = size.data() + size.size();
            const auto [read_to, size_error] = std::from_chars(size.data(), size_end, f.size);
            if (f.name.empty() || f.sha256.size() != 64 || size_error != std::errc{} || read_to != size_end) {
                throw ImportError("bad-manifest", std::format("'{}': unreadable file entry: {}", to_utf8(path), line),
                                  "bad-manifest-entry", {to_utf8(path), line});
            }
            m.files.push_back(std::move(f));
        } else if (line.find("\"format\"") != std::string::npos) {
            saw_format = field(line, "format") == "1";
        } else if (line.find("\"source\"") != std::string::npos) {
            m.source = field(line, "source");
        } else if (line.find("\"edition\"") != std::string::npos) {
            m.edition_id = field(line, "edition");
        } else if (line.find("\"edition_label\"") != std::string::npos) {
            m.edition_label = field(line, "edition_label");
        } else if (line.find("\"match\"") != std::string::npos) {
            m.match = field(line, "match");
        } else if (line.find("\"community_patch\"") != std::string::npos) {
            m.community_patch = field(line, "community_patch");
        } else if (line.find("\"original_language\"") != std::string::npos) {
            m.original_language = field(line, "original_language");
        } else if (line.find("\"english_texts\"") != std::string::npos) {
            m.english_texts = field(line, "english_texts");
        } else if (line.find("\"text_source\"") != std::string::npos) {
            m.text_source = field(line, "text_source");
        } else if (line.find("\"patched_from\"") != std::string::npos) {
            m.patched_from = field(line, "patched_from");
        } else if (line.find("\"patch_source\"") != std::string::npos) {
            m.patch_source = field(line, "patch_source");
        } else if (line.find("\"languages\"") != std::string::npos) {
            std::istringstream ss(line.substr(line.find('[') + 1));
            std::string tok;
            while (std::getline(ss, tok, ',')) {
                const std::size_t a = tok.find('"');
                const std::size_t b = tok.rfind('"');
                if (a != std::string::npos && b > a) {
                    m.languages.push_back(tok.substr(a + 1, b - a - 1));
                }
            }
        }
    }
    if (!saw_format) {
        throw ImportError("bad-manifest",
                          std::format("'{}' is not an OpenMOO2 import manifest (format 1)", to_utf8(path)),
                          "bad-manifest", {to_utf8(path)});
    }
    OPENMOO2_LOG_DEBUG("content", "read manifest {}: edition '{}', {} files, English texts '{}'", log::path_str(path),
                       log::untrusted(m.edition_id), m.files.size(), log::untrusted(m.english_texts));
    return m;
}

namespace {
// Whose folder an import writes into.
enum class Target : std::uint8_t {
    ours,        // made by an import: our manifest or the mark of an unfinished one
    fresh,       // missing or empty
    unfinished,  // neither, but only names an import writes: check_unfinished() looks at the files
};

// Refuses a data folder because of `file`; nothing has been written.
[[noreturn]] void refuse_target(const fs::path& dir, const std::string& file) {
    OPENMOO2_LOG_DEBUG("content", "data folder {} refused: '{}' is not from an import", log::path_str(dir),
                       log::untrusted(file));
    throw ImportError("target-not-ours",
                      std::format("the data folder '{}' holds files that no OpenMOO2 import put there (for example "
                                  "'{}'), maybe an installed game; nothing was written. Name an empty or a new folder: "
                                  "data_dir in openmoo2.ini, --data or OPENMOO2_DATA_DIR; for openmoo2-tool --data-dir",
                                  to_utf8(dir), file),
                      "target-not-ours", {to_utf8(dir), file});
}

// Names an import writes: NAME.LBX in upper case, our own files, and their *.part.
bool import_writes(std::string_view name) {
    if (name.ends_with(".part")) {
        name.remove_suffix(5);
    }
    return name == kManifestName || name == kUnfinishedName || name == kTextsWarningName ||
           (name.ends_with(".LBX") && name == to_upper_ascii(std::string(name)));
}

// Refuses a folder with anything an import does not write: an installed game has its program and settings there.
Target check_target(const fs::path& dir) {
    std::error_code ec;
    if (!fs::exists(dir, ec) && !ec) {
        return Target::fresh;
    }
    if (fs::is_regular_file(dir / std::string(kUnfinishedName), ec)) {
        return Target::ours;
    }
    if (fs::is_regular_file(dir / std::string(kManifestName), ec)) {
        try {
            (void)read_manifest(dir);
            return Target::ours;
        } catch (const ImportError& e) {
            if (e.key() == "manifest-held") {
                throw;  // there and whole, only not to be read now (#1529)
            }
            OPENMOO2_LOG_WARN("content", "the manifest is damaged, the files decide: {}", e.what());
        }
    }
    bool empty = true;
    ec.clear();
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        const std::string name = to_utf8(it->path().filename());
        if (name == ".DS_Store" || name == "desktop.ini" || name == "Thumbs.db") {
            continue;  // written by the system's file manager
        }
        std::error_code type_ec;
        if ((name == kStagedFolder || name == kReplacedFolder) && it->is_directory(type_ec)) {
            continue;  // an exchange that was broken off
        }
        if (!import_writes(name) || !it->is_regular_file(type_ec)) {
            refuse_target(dir, name);
        }
        empty = false;
    }
    if (ec) {
        throw ImportError("io-error", std::format("cannot read folder '{}': {}", to_utf8(dir), ec.message()),
                          "folder-unreadable", {to_utf8(dir), ec.message()});
    }
    return empty ? Target::fresh : Target::unfinished;
}

// A file of the import: what it is called, where it comes from, what it is.
struct Planned {
    std::string name{};
    fs::path path{};
    std::uint64_t size = 0;
    std::string sha256{};
    bool known = false;
};

// Puts a file into the plan, in place of the one of the same name.
void put(std::vector<Planned>& plan, Planned item) {
    if (const auto at = std::ranges::find_if(plan, [&](const Planned& p) { return p.name == item.name; });
        at != plan.end()) {
        *at = std::move(item);
    } else {
        plan.push_back(std::move(item));
    }
}

// Files of the game that a stopped import of another copy left in the folder: the game chooses its language by the
// names that are there. Only names the table knows, and only those `plan` lacks; anything else is the player's own.
// Returns how many archives went.
std::size_t remove_leftovers(const fs::path& dir, const EditionTable& table, const std::vector<Planned>& plan) {
    std::set<std::string> planned;
    for (const Planned& p : plan) {
        planned.insert(p.name);
    }
    std::set<std::string> others;
    for (const KnownFile& k : table.files) {
        if (!planned.contains(k.name)) {
            others.insert(k.name);
        }
    }
    std::size_t gone = 0;
    for (const std::string& name : others) {
        for (const fs::path& p : {dir / name, with_part(dir / name)}) {
            std::error_code ec;
            const bool was_there = fs::remove(p, ec);
            if (ec) {
                throw ImportError("io-error", std::format("cannot remove '{}': {}", to_utf8(p), ec.message()),
                                  "cannot-remove", {to_utf8(p), ec.message()});
            }
            if (was_there && p.extension() != ".part") {
                OPENMOO2_LOG_DEBUG("content", "{} is from a stopped import of another copy: removed", log::path_str(p));
                ++gone;
            }
        }
    }
    return gone;
}

// Not a game but something that goes with one: an official patch, whole or not, or an archive that is no game.
bool is_patch_source(const EditionTable& table, const PreparedSource& source, const Detection& d) {
    return d.is_patch() || (!d.importable() && (source.from_archive || !check_patches(table, d).empty()));
}

// "a; b" for labels.
void add_label(std::string& to, const std::string& label) {
    to += (to.empty() ? "" : "; ") + label;
}

// What laying the official patches over the older copy did.
struct PatchRun {
    std::vector<PreparedSource> keep{};         // the patches' scratch folders, until everything is copied
    std::vector<fs::path> done{};               // sources that are dealt with: not looked at for texts again
    std::map<std::string, std::string> from{};  // file -> label of the source it was taken from
};

// Issue #584: lays the official 1.31 patches among the further sources over the older copy in `plan`, file by file as
// the patch does in an installed game. Only a complete patch with the known hashes, in a language the copy has, and
// only if a known 1.31 edition comes out; otherwise the plan stays as it is and a note says why.
template <class AddNote>
PatchRun lay_patches(const ImportOptions& options, const EditionTable& table, std::vector<Planned>& plan,
                     ImportResult& r, const AddNote& add_note) {
    PatchRun run;
    const std::string older_label = r.detection.edition_label;
    const std::string older_id = r.detection.edition_id;
    for (const fs::path& other : options.text_sources) {
        std::error_code ec;
        if (is_disc_image_path(other) || fs::weakly_canonical(other, ec) == fs::weakly_canonical(options.source, ec)) {
            continue;  // a patch comes as an archive or a folder
        }
        PreparedSource source;
        Detection found;
        try {
            PrepareOptions po;
            po.scratch_dir = options.scratch_dir;
            po.progress = options.progress;
            po.on_file = options.on_file;
            source = prepare_source(other, po);
            constexpr std::size_t kMostPatchFiles = 60;  // a folder with more is a game: not hashed for nothing
            std::size_t archives = 0;
            for (fs::directory_iterator it(source.root, ec), end; !ec && it != end; it.increment(ec)) {
                archives += to_upper_ascii(to_utf8(it->path().extension())) == ".LBX" ? 1U : 0U;
            }
            if (archives > kMostPatchFiles) {
                continue;
            }
            found = detect(source.root, table, {}, options.on_file);
        } catch (const ImportError& e) {
            if (e.code() == "cancelled") {
                throw;
            }
            OPENMOO2_LOG_DEBUG("content", "no patch in {}: {}", log::path_str(other), log::untrusted(e.what()));
            continue;  // the search for texts says what is wrong with this source
        }
        const std::vector<PatchCheck> patches = check_patches(table, found);
        if (patches.empty() && source.from_archive && !found.importable()) {
            add_note({"note-patch-unknown",
                      {source.label},
                      std::format("'{}' is not one of the official 1.31 patches this program knows by their files; it "
                                  "was not laid over your copy",
                                  source.label)});
        }
        bool used = false;
        for (const PatchCheck& patch : patches) {
            if (!patch.complete()) {
                const std::string names = join_names({patch.wrong.begin(), patch.wrong.end()});
                add_note({"note-patch-changed",
                          {source.label, patch.label, names},
                          std::format("'{}' looks like '{}', but these files are missing or are not the official "
                                      "ones: {}; the patch was not laid over your copy",
                                      source.label, patch.label, names)});
                continue;
            }
            run.done.push_back(other);
            const auto unfit = [&] {
                add_note({"note-patch-unfit",
                          {patch.label, older_label},
                          std::format("'{}' does not fit '{}' (for example because the copy does not have the patch's "
                                      "language); it was not laid over your copy",
                                      patch.label, older_label)});
            };
            if (patch.language != "en" &&
                std::ranges::find(r.detection.languages, patch.language) == r.detection.languages.end()) {
                unfit();
                continue;
            }
            // The outcome first, on paper: it has to be a 1.31 edition the program knows.
            std::vector<Planned> next = plan;
            std::vector<std::string> changed;
            for (const SourceFile& f : found.files) {
                const auto have = std::ranges::find_if(plan, [&](const Planned& p) { return p.name == f.name; });
                if (!edition_has(table, patch.id, f.name) || (have != plan.end() && have->sha256 == f.sha256)) {
                    continue;
                }
                put(next, {f.name, f.path, f.size, f.sha256, true});
                changed.push_back(f.name);
            }
            std::vector<SourceFile> files;
            for (const Planned& p : next) {
                files.push_back({p.name, p.path, p.size, p.sha256, p.known, {}, {}});
            }
            Detection outcome = identify(r.detection.data_root, std::move(files), table);
            if (!outcome.importable() || outcome.pre_131 || outcome.is_patch()) {
                OPENMOO2_LOG_INFO("content", "patch {} not used: the outcome would be '{}' ({})", patch.id,
                                  outcome.edition_id, to_string(outcome.match));
                unfit();
                continue;
            }
            if (changed.empty()) {
                continue;  // the copy has all of them already
            }
            OPENMOO2_LOG_INFO("content", "patch {} laid over '{}': {} files, now '{}'", patch.id, older_id,
                              changed.size(), outcome.edition_id);
            plan = std::move(next);
            outcome.community_patch = r.detection.community_patch;
            outcome.community_patch_build = r.detection.community_patch_build;
            outcome.community_patch_folder = r.detection.community_patch_folder;
            outcome.community_patch_lbx = r.detection.community_patch_lbx;
            r.detection = std::move(outcome);
            r.patched_from = older_label;
            r.patches.push_back(patch.label);
            for (const std::string& name : changed) {
                run.from[name] = source.label;
            }
            used = true;
        }
        if (used) {
            add_label(r.patch_source, source.label);
            run.keep.push_back(std::move(source));
        }
    }
    for (const auto& [name, label] : run.from) {
        r.patch_files.push_back(name);
    }
    if (!r.patches.empty()) {
        std::string names;
        for (const std::string& p : r.patches) {
            add_label(names, p);
        }
        add_note({"note-patched",
                  {older_label, names, std::to_string(r.patch_files.size())},
                  std::format("Your copy was: {}. Laid over it: {} ({} files replaced or added). Your game is now "
                              "version 1.31; your copy itself was not changed.",
                              older_label, names, r.patch_files.size())});
        const auto other_text = [](const std::string& l) { return l == "fr" || l == "it" || l == "es"; };
        if (std::ranges::any_of(r.detection.languages, other_text)) {
            add_note({"note-patched-other-texts",
                      {},
                      "the official patch exists for the English and the German texts only; the French, Italian and "
                      "Spanish texts stay those of your copy"});
        }
    }
    return run;
}

// The files the manifest of `dir` lists; names that would leave the folder are left out.
std::set<std::string> listed_files(const Manifest& m) {
    std::set<std::string> out;
    for (const ManifestFile& f : m.files) {
        if (f.name.find_first_of("/\\:") == std::string::npos && f.name.ends_with(".LBX")) {
            out.insert(f.name);
        }
    }
    return out;
}

// Some files of the earlier import are not back in their places: until they are, its list must not count (data_state).
void mark_as_mixed(const fs::path& dir) {
    OPENMOO2_LOG_WARN("content", "the data in {} are a mixture of two imports", log::path_str(dir));
    try {
        write_atomically(
            dir / std::string(kUnfinishedName),
            "Some files of the game imported here could not be put back after an import that failed, because "
            "another program held them. The next start puts them back and removes this file, or import again.\n");
    } catch (const ImportError& e) {
        OPENMOO2_LOG_WARN("content", "no mark, so the list goes: {}", log::untrusted(e.what()));
        std::error_code ec;
        fs::remove(dir / std::string(kManifestName), ec);
    }
}

// Exchanges the data: the staged files (complete and checked: their manifest is there) take the places of the old ones,
// files the new import does not have go, the new manifest last. Anything that fails puts the old import back. Works
// also when an earlier exchange stopped in the middle. Returns how many old files went without a new one.
std::size_t exchange_data(const fs::path& dir) {
    const fs::path stage = dir / std::string(kStagedFolder);
    const fs::path old = dir / std::string(kReplacedFolder);
    const std::string manifest{kManifestName};
    const std::set<std::string> now = listed_files(read_manifest(stage));
    std::set<std::string> before;
    bool before_known = false;
    try {
        before = listed_files(read_manifest(dir));
        before_known = true;
    } catch (const ImportError& e) {
        if (e.key() == "manifest-held") {
            throw;  // nothing has moved in this call, and without the list nothing could go back (#1529)
        }
        OPENMOO2_LOG_DEBUG("content", "exchange without an earlier manifest: {}", log::untrusted(e.what()));
    }
    std::error_code ec;
    std::size_t gone = 0;
    try {
        fs::create_directories(old, ec);
        for (const std::string& name : now) {
            if (!fs::exists(stage / name)) {
                continue;  // it was right already, or it has its place
            }
            if (fs::exists(dir / name)) {
                move_file(dir / name, old / name);
            }
            move_file(stage / name, dir / name);
        }
        for (const std::string& name : before) {
            if (!now.contains(name) && fs::exists(dir / name)) {
                move_file(dir / name, old / name);
                ++gone;
            }
        }
        move_file(stage / manifest, dir / manifest);
    } catch (const std::exception& e) {
        OPENMOO2_LOG_WARN("content", "the new data could not take its place, the old one goes back: {}",
                          log::untrusted(e.what()));
        // Whoever held one file may hold others, so the way back is patient, too: once for all files (#2544).
        const auto until = std::chrono::steady_clock::now() + 5 * kPatience;
        const auto back = [until](const fs::path& from, const fs::path& to) {
            try {
                move_file(from, to, until);
            } catch (const ImportError& fault) {
                OPENMOO2_LOG_WARN("content", "a file did not go back: {}", log::untrusted(fault.what()));
            }
        };
        const auto is_new = [&before](const std::string& name) { return !before.contains(name); };
        for (const std::string& name : now) {
            const bool replaced = fs::is_regular_file(old / name, ec);
            if (!fs::exists(stage / name, ec) && (replaced || (before_known && is_new(name)))) {
                back(dir / name, stage / name);
            }
        }
        for (const std::string& name : before) {
            if (fs::is_regular_file(old / name, ec)) {
                back(old / name, dir / name);
            }
        }
        const bool mixed = before_known &&
                           (std::ranges::any_of(before, [&](const auto& name) { return fs::exists(old / name, ec); }) ||
                            std::ranges::any_of(now, [&](const auto& name) {
                                return is_new(name) && fs::exists(dir / name, ec) && !fs::exists(stage / name, ec);
                            }));
        if (mixed) {
            mark_as_mixed(dir);
        }
        fs::remove(stage / manifest, ec);  // a new import goes on with the staged files, nothing does it by itself
        fs::remove(old, ec);               // only when it is empty: nothing of the old import is lost
        throw;
    }
    fs::remove_all(old, ec);
    if (ec) {  // drop_replaced takes it away later
        OPENMOO2_LOG_WARN("content", "cannot remove '{}': {}", log::path_str(old), ec.message());
    }
    fs::remove_all(stage, ec);
    if (ec) {
        OPENMOO2_LOG_WARN("content", "cannot remove '{}': {}", log::path_str(stage), ec.message());
    }
    return gone;
}

// Files that an ended exchange could not remove (#1530): a later one that fails would take them for its own and put
// them back. Only those go whose successor is in its place and right; anything else may be the last copy.
void drop_replaced(const fs::path& dir) {
    const fs::path old = dir / std::string(kReplacedFolder);
    std::error_code ec;
    if (!fs::is_directory(old, ec)) {
        return;
    }
    try {
        for (const ManifestFile& f : read_manifest(dir).files) {
            if (f.name.find_first_of("/\\:") == std::string::npos && fs::is_regular_file(old / f.name, ec) &&
                file_is(dir / f.name, f.size, f.sha256)) {
                fs::remove(old / f.name, ec);
            }
        }
    } catch (const std::exception& e) {
        OPENMOO2_LOG_WARN("content", "the replaced files stay: {}", log::untrusted(e.what()));
    }
    fs::remove(old, ec);  // only when it is empty
}

// Files of the import in `dir` that a failed exchange could not put back (#2544): those that its list wants go to their
// places now. When everything is as the list says, the mark goes, too.
void put_back(const fs::path& dir) {
    const fs::path old = dir / std::string(kReplacedFolder);
    std::error_code ec;
    if (!fs::is_directory(old, ec)) {
        return;
    }
    try {
        const Manifest list = read_manifest(dir);
        const std::set<std::string> names = listed_files(list);
        for (const ManifestFile& f : list.files) {
            if (names.contains(f.name) && fs::is_regular_file(old / f.name, ec) &&
                !file_is(dir / f.name, f.size, f.sha256) && file_is(old / f.name, f.size, f.sha256)) {
                move_file(old / f.name, dir / f.name);
                OPENMOO2_LOG_INFO("content", "{} of the earlier import is back in its place", f.name);
            }
        }
        const fs::path mark = dir / std::string(kUnfinishedName);
        if (!fs::exists(mark, ec)) {
            return;
        }
        bool whole = std::ranges::all_of(
            list.files, [&](const ManifestFile& f) { return file_is(dir / f.name, f.size, f.sha256); });
        for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
            const std::string name = to_upper_ascii(to_utf8(it->path().filename()));
            whole = whole && (!name.ends_with(".LBX") || names.contains(name));  // one of the other import
        }
        if (whole && !ec) {
            fs::remove(mark, ec);
        }
    } catch (const ImportError& e) {
        OPENMOO2_LOG_WARN("content", "the earlier import is not whole yet: {}", log::untrusted(e.what()));
    }
}

}  // namespace

bool finish_staged_import(const fs::path& data_dir) {
    std::error_code ec;
    const fs::path stage = data_dir / std::string(kStagedFolder);
    if (!fs::is_regular_file(stage / std::string(kManifestName), ec)) {
        put_back(data_dir);
        drop_replaced(data_dir);
        return false;
    }
    try {
        (void)read_manifest(stage);
    } catch (const ImportError& e) {
        if (e.key() == "manifest-held") {  // another program holds the list: the next start goes on with it (#1113)
            OPENMOO2_LOG_WARN("content", "the exchange of the data waits: {}", log::untrusted(e.what()));
            return false;
        }
        // Not written by an import that got this far: the old data stays.
        OPENMOO2_LOG_WARN("content", "the waiting import is not usable: {}", log::untrusted(e.what()));
        fs::remove(stage / std::string(kManifestName), ec);
        return false;
    }
    OPENMOO2_LOG_INFO("content", "an exchange of the data in {} was broken off: finishing it", log::path_str(data_dir));
    try {
        (void)exchange_data(data_dir);
    } catch (const ImportError& e) {
        if (e.key() != "manifest-held") {
            throw;
        }
        OPENMOO2_LOG_WARN("content", "the exchange of the data waits: {}", log::untrusted(e.what()));  // as above
        return false;
    }
    return true;
}

// Before an import: an exchange that still waits for a held list must end first, else the new files mix with its
// (#1529).
static void finish_or_stop(const fs::path& data_dir) {
    std::error_code ec;
    const fs::path waiting = data_dir / std::string(kStagedFolder) / std::string(kManifestName);
    if (!finish_staged_import(data_dir) && fs::is_regular_file(waiting, ec)) {
        throw ImportError("io-error", std::format("'{}': the exchange of an earlier import waits", to_utf8(waiting)),
                          "manifest-held", {to_utf8(waiting)});
    }
}

ImportResult import_data(const ImportOptions& options, const EditionTable& table) {
    OPENMOO2_LOG_SCOPE("content::import_data", "dry_run={} source={}", options.dry_run, to_utf8(options.source));
    ImportResult r;
    r.dry_run = options.dry_run;
    r.data_dir = options.data_dir.empty() ? default_data_dir() : options.data_dir;
    r.manifest_path = r.data_dir / std::string(kManifestName);
    const auto add_note = [&r](Message m) {
        r.notes.push_back(m.text);
        r.note_messages.push_back(std::move(m));
    };

    // The main source: unpacked if needed, its edition detected.
    PrepareOptions prepare;
    prepare.scratch_dir = options.scratch_dir;
    prepare.progress = options.progress;
    prepare.on_file = options.on_file;
    PreparedSource own;  // when the caller gave none
    if (options.prepared == nullptr) {
        own = prepare_source(options.source, prepare);
    }
    const PreparedSource& primary = options.prepared != nullptr ? *options.prepared : own;
    r.source = options.source;
    OPENMOO2_LOG_DEBUG("content", "main source: {}", primary.label);
    const fs::path root = primary.root;
    r.source_label = primary.label;
    r.detection =
        options.detection != nullptr ? *options.detection : detect(root, table, options.progress, options.on_file);
    // A patch named first: the first game among the other sources is the main one, else the game imported earlier.
    if (is_patch_source(table, primary, r.detection)) {
        std::optional<fs::path> game;
        PreparedSource game_source;
        Detection game_found;
        std::optional<ImportError> unreadable;
        for (const fs::path& other : options.text_sources) {
            try {
                PreparedSource candidate = prepare_source(other, prepare);
                Detection found = detect(candidate.root, table, options.progress, options.on_file);
                if (is_patch_source(table, candidate, found) || (game && !found.importable())) {
                    continue;
                }
                game = other;
                game_source = std::move(candidate);
                game_found = std::move(found);
                if (game_found.importable()) {
                    break;
                }
            } catch (const ImportError& e) {
                if (e.code() == "cancelled") {
                    throw;
                }
                if (!unreadable) {
                    unreadable = e;
                }
            }
        }
        if (!game && unreadable) {
            throw *unreadable;
        }
        if (!game && !check_patches(table, r.detection).empty()) {
            if (!options.dry_run) {
                finish_or_stop(r.data_dir);
            }
            std::error_code have_ec;
            if (fs::is_regular_file(r.data_dir / std::string(kManifestName), have_ec)) {
                game = r.data_dir;
                game_source = prepare_source(r.data_dir, prepare);
                game_found = detect(game_source.root, table, options.progress, options.on_file);
            }
        }
        if (game) {
            OPENMOO2_LOG_INFO("content", "'{}' is a patch, the game is '{}'", log::path_str(options.source),
                              log::path_str(*game));
            ImportOptions turned = options;
            turned.source = *game;
            turned.prepared = &game_source;
            turned.detection = &game_found;
            turned.text_sources = {options.source};
            for (const fs::path& other : options.text_sources) {
                if (other != *game) {
                    turned.text_sources.push_back(other);
                }
            }
            return import_data(turned, table);
        }
    }
    const Detection d = r.detection;  // of the main source; r.detection changes when a patch is laid over it
    // Refusals: unknown edition, a patch without a game, or a target that overlaps the source or holds other files.
    if (!d.importable() && !options.allow_unknown) {
        const std::string best = d.scores.empty() ? "none" : table.profiles[d.scores.front().profile].id;
        const ProfileScore s = d.scores.empty() ? ProfileScore{} : d.scores.front();
        throw ImportError(
            "unknown-edition",
            std::format("'{}' is not a recognised edition (closest: {}, {} files match, {} differ, {} missing, "
                        "{} extra; verdict {}); use --allow-unknown to import it anyway",
                        primary.label, best, s.matching, s.different, s.missing, s.extra, to_string(d.match)),
            "unknown-edition",
            {primary.label, best, std::to_string(s.matching), std::to_string(s.different), std::to_string(s.missing),
             std::to_string(s.extra), std::string(to_string(d.match))});
    }
    if (d.is_patch()) {
        throw ImportError("patch-only-source",
                          std::format("'{}' is {}: a patch holds only some of the files and is no game; give the game "
                                      "(a disc, an install, GOG or Steam) first and the patch as a further --source",
                                      primary.label, d.edition_label),
                          "patch-only-source", {primary.label, d.edition_label});
    }
    // The game imported earlier may be the main source (a patch is added later): what stays is not touched.
    std::optional<Manifest> earlier;
    if (inside(r.data_dir, root) && inside(root, r.data_dir)) {
        try {
            earlier = read_manifest(r.data_dir);
        } catch (const ImportError& e) {
            if (e.key() == "manifest-held") {
                throw;  // there is an import (#1529)
            }
            OPENMOO2_LOG_DEBUG("content", "the source is the data folder, without an import: {}",
                               log::untrusted(e.what()));
        }
    }
    r.from_earlier_import = earlier.has_value();
    if (!earlier && (inside(r.data_dir, root) || inside(root, r.data_dir))) {
        throw ImportError("target-inside-source",
                          std::format("the data folder '{}' and the source '{}' must not "
                                      "contain each other",
                                      to_utf8(r.data_dir), to_utf8(root)),
                          "target-inside-source", {to_utf8(r.data_dir), to_utf8(root)});
    }
    if (!options.dry_run) {
        finish_or_stop(r.data_dir);
    }
    const Target target = check_target(r.data_dir);
    OPENMOO2_LOG_DEBUG("content", "data folder {}: {}", log::path_str(r.data_dir),
                       target == Target::ours ? "from an import" : (target == Target::fresh ? "new" : "unfinished"));

    // The plan: every file of the main source; the English text files may come from another source.
    std::vector<Planned> plan;
    // Damaged files (issue #292) are not copied from this source: the ones the edition needs are looked for in the
    // further sources, the others are left out.
    std::set<std::string> damaged_need;
    for (const SourceFile& f : d.files) {
        if (!f.damage.empty()) {
            if (std::ranges::any_of(d.damaged, [&](const DamagedFile& x) { return x.name == f.name; })) {
                damaged_need.insert(f.name);
            } else {
                OPENMOO2_LOG_WARN("content", "{} is damaged and not needed: not copied", log::untrusted(f.name));
                add_note({"note-damaged-skipped",
                          {f.name},
                          std::format("{} is damaged and not needed for this game; it was not copied", f.name)});
            }
            continue;
        }
        plan.push_back({f.name, f.path, f.size, f.sha256.empty() ? hash_file(f.path) : f.sha256, f.known});
    }
    std::set<std::string> not_there;  // of them those the source does not have at all (#1442)
    for (const DamagedFile& f : d.damaged) {
        if (f.code == kFileMissing) {
            damaged_need.insert(f.name);
            not_there.insert(f.name);
        }
    }
    const auto find_planned = [&](std::string_view name) {
        return std::ranges::find_if(plan, [&](const Planned& p) { return p.name == name; });
    };
    const auto verified = [&](std::string_view name) {
        const auto it = find_planned(name);
        return it != plan.end() && is_official_131_text(table, name, it->sha256);
    };

    // An older copy: the whole official patch is laid over it (issue #584).
    PatchRun patched;
    if (d.importable() && older_origin(table, d)) {
        patched = lay_patches(options, table, plan, r, add_note);
        for (const auto& [name, label] : patched.from) {
            if (damaged_need.erase(name) != 0) {
                r.damaged_replaced.push_back(name);
            }
        }
    }
    // With the English patch the English texts are those of 1.31, also the files that the patch leaves as they are.
    const bool english_patched = r.detection.importable() && older_origin(table, r.detection) && !r.detection.pre_131 &&
                                 r.detection.english_texts == "1.31";

    // Text files that are not the official 1.31 ones yet. The six English ones are always wanted; the German ones
    // only if the main source has them (an English game has none).
    std::set<std::string> lacking;
    std::set<std::string> lacking_english;
    for (const std::string_view name : english_text_files()) {
        if (!verified(name) && (!english_patched || edition_has(table, "patch-1.31-en", name))) {
            lacking.insert(std::string(name));
            lacking_english.insert(std::string(name));
        }
    }
    std::set<std::string> german_present;
    std::set<std::string> lacking_german;
    for (const std::string_view name : german_text_files()) {
        if (find_planned(name) != plan.end()) {
            german_present.insert(std::string(name));
            if (!verified(name)) {
                lacking.insert(std::string(name));
                lacking_german.insert(std::string(name));
            }
        }
    }
    std::map<std::string, std::string> origin;  // text file -> label of the source it comes from
    for (const std::string_view name : english_text_files()) {
        origin[std::string(name)] = primary.label;
    }
    for (const std::string& name : german_present) {
        origin[name] = primary.label;
    }
    for (const auto& [name, label] : patched.from) {
        if (const auto text = origin.find(name); text != origin.end()) {
            text->second = label;
            r.text_files_replaced.push_back(name);
        }
    }
    if (!r.text_files_replaced.empty()) {
        r.text_source = r.patch_source;
    }
    // Further sources give official 1.31 texts and good copies of damaged files.
    std::vector<PreparedSource> donors;  // keep their scratch folders until everything is copied
    for (const fs::path& other : options.text_sources) {
        if (lacking.empty() && damaged_need.empty()) {
            break;
        }
        std::error_code ec;
        if (fs::weakly_canonical(other, ec) == fs::weakly_canonical(options.source, ec)) {
            continue;
        }
        if (std::ranges::find(patched.done, other) != patched.done.end()) {
            continue;  // a complete patch: laid over the copy, or a note says why not
        }
        PrepareOptions po;
        po.scratch_dir = options.scratch_dir;
        po.progress = options.progress;
        po.on_file = options.on_file;
        po.keep = [&](std::string_view n) {
            return lacking.contains(std::string(n)) || damaged_need.contains(std::string(n));
        };
        try {
            PreparedSource donor = prepare_source(other, po);
            std::vector<std::string> taken;
            bool repaired = false;
            for (fs::directory_iterator it(donor.root, ec), end; !ec && it != end; it.increment(ec)) {
                const std::string name = to_upper_ascii(to_utf8(it->path().filename()));
                std::error_code e2;
                const bool repairs = damaged_need.contains(name);
                if ((!lacking.contains(name) && !repairs) || !it->is_regular_file(e2)) {
                    continue;
                }
                // A repair must be a sound archive that the table knows (any edition); a text file must be an
                // official 1.31 one.
                if (repairs && !formats::check_lbx_layout(it->path())) {
                    continue;
                }
                const std::string sha = hash_file(it->path());
                const bool official = is_official_131_text(table, name, sha);
                if (repairs ? !known_file(table, name, sha) : !official) {
                    continue;
                }
                Planned item{name, it->path(), static_cast<std::uint64_t>(it->file_size(e2)), sha, true};
                put(plan, std::move(item));
                if (repairs) {
                    repaired = true;
                    damaged_need.erase(name);
                    r.damaged_replaced.push_back(name);
                    const bool missed = not_there.contains(name);
                    add_note({missed ? "note-missing-taken" : "note-damaged-taken",
                              {name, primary.label, donor.label},
                              std::format("{} was {} in '{}' and was taken from '{}'", name,
                                          missed ? "missing" : "damaged", primary.label, donor.label)});
                }
                if (official && lacking.contains(name)) {
                    taken.push_back(name);
                }
            }
            OPENMOO2_LOG_DEBUG("content", "text source {}: {} text files taken, repaired a file {}",
                               log::path_str(other), taken.size(), repaired);
            for (const std::string& n : taken) {
                lacking.erase(n);
                lacking_english.erase(n);
                lacking_german.erase(n);
                origin[n] = donor.label;
                r.text_files_replaced.push_back(n);
            }
            if (!taken.empty()) {
                r.text_source += (r.text_source.empty() ? "" : "; ") + donor.label;
            }
            if (!taken.empty() || repaired) {
                donors.push_back(std::move(donor));
            }
        } catch (const ImportError& e) {
            if (e.code() == "cancelled") {  // the player's stop, no fault of this source
                throw;
            }
            if (e.code() == "nothing-needed") {
                // Not a failure: the main source already has the official versions of what this source holds.
                OPENMOO2_LOG_INFO("content", "text source '{}': {}", log::path_str(other), log::untrusted(e.what()));
                add_note({"note-source-no-texts",
                          {to_utf8(other), join_names(lacking)},
                          std::format("'{}' holds none of the text files still missing ({}); they are not in "
                                      "that source and need another one",
                                      to_utf8(other), join_names(lacking))});
                continue;
            }
            add_note({"note-source-unusable",
                      {to_utf8(other)},
                      std::format("could not use '{}' for the English texts: {}", to_utf8(other), e.what()),
                      {e.message()}});
            OPENMOO2_LOG_WARN("content", "text source '{}' skipped: {}", log::path_str(other),
                              log::untrusted(e.what()));
        }
    }
    if (!damaged_need.empty()) {
        std::set<std::string> names = damaged_need;
        const bool one = names.size() == 1;
        if (!options.allow_unknown && std::ranges::includes(not_there, names)) {
            throw ImportError(
                "damaged-files",
                std::format(
                    "'{}': {} without which the game does not run ({}) and no other source has {}; add a "
                    "second source that does (for example the disc or another install) with --source",
                    primary.label,
                    one ? std::string{"one file is missing"} : std::format("{} files are missing", names.size()),
                    join_names(names), one ? "it" : "them"),
                one ? "needed-files-missing-one" : "needed-files-missing",
                {primary.label, std::to_string(names.size()), join_names(names)});
        }
        if (!options.allow_unknown) {
            throw ImportError(
                "damaged-files",
                std::format("'{}': {} ({}) and no other source has a good copy; add a second source that has {} (for "
                            "example the disc or another install) with --source",
                            primary.label,
                            one ? std::string{"one data file is damaged"}
                                : std::format("{} data files are damaged", names.size()),
                            join_names(names), one ? "it" : "them"),
                one ? "damaged-files-one" : "damaged-files",
                {primary.label, std::to_string(names.size()), join_names(names)});
        }
        for (const SourceFile& f : d.files) {  // allowed by the caller: take them as they are
            if (names.contains(f.name)) {
                plan.push_back({f.name, f.path, f.size, hash_file(f.path), false});
                add_note({"note-damaged-kept", {f.name}, std::format("{} is damaged and was imported anyway", f.name)});
            }
        }
    }
    // Files of the edition that no source had: the import goes on without them, but it says so.
    std::set<std::string> absent;
    for (const KnownFile& k : table.files) {
        if (find_planned(k.name) == plan.end() && !absent.contains(k.name) &&
            edition_has(table, r.detection.edition_id, k.name)) {
            absent.insert(k.name);
        }
    }
    if (!absent.empty()) {
        constexpr std::size_t kMostNames = 4;
        std::string names;
        for (const std::string& n : absent | std::views::take(kMostNames)) {
            names += (names.empty() ? "" : ", ") + n;
        }
        names += absent.size() > kMostNames ? ", ..." : "";
        const bool one = absent.size() == 1;
        add_note({one ? "note-files-missing-one" : "note-files-missing",
                  {std::to_string(absent.size()), names},
                  std::format("{} of the game {} missing in your copy: {}. What is in {} (pictures, sounds or texts) "
                              "is missing in the game too",
                              one ? std::string{"one file"} : std::format("{} files", absent.size()),
                              one ? "is" : "are", names, one ? "it" : "them")});
    }
    // What the texts of the result are, and the notes that say so.
    std::ranges::sort(r.text_files_replaced);
    std::sort(r.damaged_replaced.begin(), r.damaged_replaced.end());
    std::ranges::sort(plan, [](const Planned& a, const Planned& b) { return a.name < b.name; });
    r.english_texts =
        lacking_english.empty() ? "1.31" : (r.detection.english_texts.empty() ? "unknown" : r.detection.english_texts);
    r.classic_texts_warning = r.english_texts != "1.31";
    const auto origins = [&](auto names_begin, auto names_end) {
        std::string joined;
        std::set<std::string> seen;
        for (auto it = names_begin; it != names_end; ++it) {
            const std::string& label = origin[std::string(*it)];
            if (seen.insert(label).second) {
                joined += (joined.empty() ? "" : "; ") + label;
            }
        }
        return joined;
    };
    r.english_texts_source = origins(english_text_files().begin(), english_text_files().end());
    if (!german_present.empty()) {
        r.german_texts = lacking_german.empty() ? "1.31" : "1.30";
        r.german_texts_source = origins(german_present.begin(), german_present.end());
        if (!lacking_german.empty() && !r.detection.pre_131) {  // for an older copy the note about it says enough
            add_note({"note-german-old",
                      {join_names(lacking_german)},
                      std::format("the German texts are older than the official 1.31 ones ({}); add the "
                                  "official German 1.31 patch as another --source to get the exact 1.31 texts",
                                  join_names(lacking_german))});
        }
    }
    if (!r.patches.empty() && !lacking_english.empty()) {
        add_note({"note-patched-english-old",
                  {},
                  "the English texts are still those of your copy; the official English 1.31 patch brings them to 1.31 "
                  "too, now or later"});
    }
    const bool patch_given = std::ranges::any_of(
        options.text_sources, [](const fs::path& src) { return to_upper_ascii(to_utf8(src.extension())) == ".ZIP"; });
    if (lacking_english.empty() && r.text_files_replaced.empty()) {
        r.english_texts_message = {"en-texts-ok", {}, "the English texts are the official 1.31 ones"};
    } else if (lacking_english.empty()) {
        const bool one = r.text_files_replaced.size() == 1;
        r.english_texts_message = {
            one ? "en-texts-ok-from-one" : "en-texts-ok-from",
            {std::to_string(r.text_files_replaced.size()), r.text_source},
            std::format("the English texts are the official 1.31 ones; {} taken from {} because the main source has {}",
                        one ? std::string{"one file was"} : std::format("{} files were", r.text_files_replaced.size()),
                        r.text_source, one ? "an older one" : "older ones")};
    } else if (patch_given) {
        // #95: do not suggest the patch archive again; what is missing is in no source given so far.
        r.english_texts_message = {"en-texts-missing-patch",
                                   {r.english_texts, join_names(lacking_english)},
                                   std::format("the English texts are the {} ones, not the official 1.31 ones; these "
                                               "files are in none of the given sources ({}); add an English install "
                                               "(or GOG/Steam data) with another --source to get them",
                                               r.english_texts, join_names(lacking_english))};
    } else {
        r.english_texts_message = {"en-texts-missing",
                                   {r.english_texts, join_names(lacking_english)},
                                   std::format("the English texts are the {} ones, not the official 1.31 ones ({}); "
                                               "add an English 1.31 source (GOG, Steam, an English install or the "
                                               "official English 1.31 patch) with another --source to get the "
                                               "exact 1.31 texts",
                                               r.english_texts, join_names(lacking_english))};
    }
    r.english_texts_note = r.english_texts_message.text;
    OPENMOO2_LOG_DEBUG("content", "texts: English {}, German '{}', {} files from further sources", r.english_texts,
                       r.german_texts, r.text_files_replaced.size());
    if (r.detection.pre_131) {
        std::string differ;
        for (std::size_t i = 0; i < r.detection.differs_from_131.size() && i < 8; ++i) {
            differ += (differ.empty() ? "" : ", ") + r.detection.differs_from_131[i];
        }
        // First of the notes: it is what the player should know about this copy.
        const bool unplayable = unplayable_version(r.detection);
        Message older{
            differ.empty() ? "note-pre131" : "note-pre131-eg",
            {r.detection.edition_label, std::to_string(r.detection.differs_from_131.size()),
             std::to_string(r.detection.missing_for_131.size()), differ},
            std::format("Your copy is: {}. It is older than the official 1.31, the version this program is made "
                        "for. It works too; if you have the official 1.31 patch, add it as a further source, "
                        "now or later, and your game becomes version 1.31 ({} files differ from 1.31{}{}, and "
                        "{} files of an English 1.31 game are missing).",
                        r.detection.edition_label, r.detection.differs_from_131.size(),
                        differ.empty() ? "" : ", for example ", differ, r.detection.missing_for_131.size())};
        if (unplayable) {
            // Version 1.1 and 1.2: the import takes the files, but nothing can be played from them (#1799).
            older = {"note-unplayable",
                     {r.detection.edition_label},
                     std::format("Your copy is: {}. OpenMOO2 cannot play it yet: no game can be started or loaded, "
                                 "for lack of files that came with later versions. What helps is the English official "
                                 "patch 1.31: give it to the import with this copy, or later on its own, and your game "
                                 "becomes version 1.31.",
                                 r.detection.edition_label)};
        }
        r.notes.insert(r.notes.begin(), older.text);
        r.note_messages.insert(r.note_messages.begin(), std::move(older));
    }

    Manifest m;
    m.source = earlier ? earlier->source : primary.label;
    m.edition_id = r.detection.edition_id;
    m.edition_label = r.detection.edition_label;
    m.match = std::string(to_string(r.detection.match));
    m.community_patch = earlier ? earlier->community_patch : d.community_patch;
    m.languages = r.detection.languages;
    m.original_language = earlier ? earlier->original_language : d.original_language;
    m.english_texts = r.english_texts;
    m.text_source = r.text_source;
    m.patched_from = r.patched_from.empty() ? "" : d.edition_id;
    m.patch_source = r.patch_source;
    if (earlier) {  // what was known about it stays known
        m.text_source = m.text_source.empty() ? earlier->text_source : m.text_source;
        m.patched_from = earlier->patched_from.empty() ? m.patched_from : earlier->patched_from;
        if (!earlier->patch_source.empty()) {
            std::string both = earlier->patch_source;
            if (!m.patch_source.empty()) {
                add_label(both, m.patch_source);
            }
            m.patch_source = both;
        }
    }

    // Without manifest and mark: an older version's unfinished import has a *.part file or lacks files, and what is
    // there equals the source. A complete or different set of archives may be the player's own copy.
    if (target == Target::unfinished) {
        bool lacks = fs::exists(r.data_dir / std::string(kManifestName));  // a damaged manifest: it was ours
        for (const Planned& f : plan) {
            const fs::path there = r.data_dir / f.name;
            lacks = lacks || !fs::exists(there) || fs::exists(r.data_dir / (f.name + ".part"));
        }
        for (const Planned& f : plan) {
            const fs::path there = r.data_dir / f.name;
            if (fs::exists(there) && (!lacks || !file_is(there, f.size, f.sha256))) {
                refuse_target(r.data_dir, f.name);
            }
        }
        std::error_code list_error;
        for (fs::directory_iterator it(r.data_dir, list_error), end; !list_error && it != end;
             it.increment(list_error)) {
            const std::string name = to_utf8(it->path().filename());
            if (name.ends_with(".LBX") && find_planned(name) == plan.end()) {
                refuse_target(r.data_dir, name);
            }
        }
        // A folder that cannot be listed to its end may hold foreign files: nothing is written there.
        if (list_error) {
            throw ImportError("io-error",
                              std::format("cannot read folder '{}': {}", to_utf8(r.data_dir), list_error.message()),
                              "folder-unreadable", {to_utf8(r.data_dir), list_error.message()});
        }
    }

    std::error_code ec;
    const fs::path mark = r.data_dir / std::string(kUnfinishedName);
    if (!options.dry_run) {
        fs::create_directories(r.data_dir, ec);
        if (ec) {
            throw ImportError("io-error",
                              std::format("cannot create the data folder '{}': {}", to_utf8(r.data_dir), ec.message()),
                              "cannot-create-data", {to_utf8(r.data_dir), ec.message()});
        }
        if (target != Target::ours) {
            write_atomically(mark,
                             "OpenMOO2 is importing game data into this folder, or an import was stopped. "
                             "The next import goes on from here and removes this file.\n");
        }
    }
    // Over an earlier import the new files are staged first: the old data stays whole until all of them are checked.
    std::error_code had_ec;
    const bool replaces =
        target == Target::ours && fs::is_regular_file(r.manifest_path, had_ec) && !fs::is_regular_file(mark, had_ec);
    const fs::path stage = r.data_dir / std::string(kStagedFolder);
    if (replaces && !options.dry_run) {
        fs::create_directories(stage, ec);
        if (ec) {
            throw ImportError("io-error",
                              std::format("cannot create the data folder '{}': {}", to_utf8(stage), ec.message()),
                              "cannot-create-data", {to_utf8(stage), ec.message()});
        }
    }
    std::set<std::string> staged;
    // Copy what differs and read every copy back.
    OPENMOO2_LOG_DEBUG("content", "plan: {} files", plan.size());
    std::size_t done = 0;
    for (const Planned& f : plan) {
        if (options.on_file) {
            options.on_file(f.name);
        }
        const fs::path place = r.data_dir / f.name;
        const fs::path dest = replaces ? stage / f.name : place;
        const std::string& sha = f.sha256;
        ++r.files;
        r.bytes_total += f.size;
        if (file_is(place, f.size, sha)) {
            ++r.skipped;
        } else if (replaces && file_is(dest, f.size, sha)) {  // staged by an import that was stopped
            ++r.skipped;
            staged.insert(f.name);
        } else {
            ++r.copied;
            staged.insert(f.name);
            r.bytes_copied += f.size;
            if (!options.dry_run) {
                // Room first: a full disk is found before anything is written, with the numbers.
                std::uint64_t room = 0;
                if (options.simulated_free_bytes) {
                    room = *options.simulated_free_bytes;
                    *options.simulated_free_bytes -= std::min(room, f.size);
                } else {
                    std::error_code space_ec;
                    const fs::space_info space = fs::space(r.data_dir, space_ec);
                    room = space_ec ? ~std::uint64_t{0} : static_cast<std::uint64_t>(space.available);
                }
                if (room < f.size) {
                    // What this file and those after it still need: needed is rounded up, free down (#1311).
                    // Editions have large files of one size with other contents, so the size alone says nothing.
                    std::uint64_t left = f.size;
                    for (const Planned& p : std::span(plan).subspan(r.files)) {
                        left += file_is(r.data_dir / p.name, p.size, p.sha256) ||
                                        (replaces && file_is(stage / p.name, p.size, p.sha256))
                                    ? 0
                                    : p.size;
                    }
                    const std::string needed = std::to_string((left + 1048575) / 1048576);
                    const std::string there = std::to_string(room / 1048576);
                    throw ImportError("io-error",
                                      std::format("not enough free space to copy '{}' and the files after it: {} MB "
                                                  "needed, {} MB free where '{}' is",
                                                  f.name, needed, there, to_utf8(r.data_dir)),
                                      "not-enough-space", {f.name, needed, there, to_utf8(r.data_dir)});
                }
                copy_bytes(f.path, dest);
                const std::string back = hash_file(dest);
                if (back != sha) {
                    std::error_code e2;
                    fs::remove(dest, e2);
                    throw ImportError("verify-failed",
                                      std::format("copy '{}' does not match the source '{}' (the source changed or the "
                                                  "write failed): expected {}, read back {}",
                                                  to_utf8(dest), to_utf8(f.path), sha, back),
                                      "copy-differs", {to_utf8(dest), to_utf8(f.path), sha, back});
                }
            }
        }
        m.files.push_back({f.name, f.size, sha, f.known});
        if (options.progress) {
            options.progress("copy", ++done, plan.size());
        }
    }

    if (!options.dry_run) {
        if (replaces) {
            // Files that an import of something else left in the waiting folder are not part of this one.
            std::vector<fs::path> strangers;
            for (fs::directory_iterator it(stage, ec), end; !ec && it != end; it.increment(ec)) {
                if (!staged.contains(to_utf8(it->path().filename()))) {
                    strangers.push_back(it->path());
                }
            }
            for (const fs::path& p : strangers) {
                fs::remove_all(p, ec);
            }
            write_atomically(stage / std::string(kManifestName), manifest_text(m));
            try {
                r.removed = exchange_data(r.data_dir);
            } catch (const ImportError& e) {
                if (e.key() ==
                    "manifest-held") {  // nothing has moved: as after every failure nothing goes on by itself
                    fs::remove(stage / std::string(kManifestName), ec);
                }
                throw;
            }
            // An older version could leave files of another copy that no list names. The new data is in place already.
            try {
                r.removed += remove_leftovers(r.data_dir, table, plan);
            } catch (const ImportError& e) {
                OPENMOO2_LOG_WARN("content", "a file of another copy stays: {}", log::untrusted(e.what()));
                add_note({"note-leftover-stays",
                          {e.args().front()},
                          std::format("'{}' is from another copy of the game and could not be removed; close the "
                                      "programs that use it and import again",
                                      e.args().front())});
            }
        } else {
            r.removed = remove_leftovers(r.data_dir, table, plan);
            write_atomically(r.manifest_path, manifest_text(m));
        }
        fs::remove(mark, ec);
    }
    OPENMOO2_LOG_INFO("content", "import {}: {} files, {} copied, {} skipped, {} removed into {}",
                      options.dry_run ? "planned" : "done", r.files, r.copied, r.skipped, r.removed,
                      to_utf8(r.data_dir));
    return r;
}

VerifyResult verify_data(const fs::path& data_dir, const ProgressFn& progress) {
    OPENMOO2_LOG_SCOPE("content::verify_data", "dir={}", to_utf8(data_dir));
    VerifyResult v;
    v.data_dir = data_dir;
    v.manifest = read_manifest(data_dir);
    std::size_t done = 0;
    for (const ManifestFile& f : v.manifest.files) {
        const fs::path p = data_dir / f.name;
        std::error_code ec;
        if (!fs::is_regular_file(p, ec)) {
            v.missing.push_back(f.name);
        } else if (fs::file_size(p, ec) != f.size || hash_file(p) != f.sha256) {
            v.different.push_back(f.name);
        } else {
            ++v.ok;
        }
        if (progress) {
            progress("verify", ++done, v.manifest.files.size());
        }
    }
    OPENMOO2_LOG_DEBUG("content", "verified {}: {} ok, {} missing, {} different", log::path_str(data_dir), v.ok,
                       v.missing.size(), v.different.size());
    return v;
}

}  // namespace openmoo2::content
