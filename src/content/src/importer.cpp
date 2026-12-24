// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The import: copies the player's game files into the program's data folder, verifies them and writes a manifest.
#include "openmoo2/content/importer.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <format>
#include <fstream>
#include <map>
#include <set>
#include <sstream>

#include "openmoo2/content/error.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/prepared.hpp"
#include "openmoo2/content/source.hpp"
#include "openmoo2/core/log.hpp"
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
    t += std::format("  \"english_texts\": {},\n", jstr(m.english_texts));
    t += std::format("  \"text_source\": {},\n", jstr(m.text_source));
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

// Writes `text` to a *.part file and renames it over `target`.
void write_atomically(const fs::path& target, const std::string& text) {
    const fs::path tmp = fs::path(target.string() + ".part");
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        out << text;
        out.flush();
        if (!out) {
            throw ImportError("io-error", std::format("cannot write '{}'", to_utf8(tmp)), "cannot-write",
                              {to_utf8(tmp)});
        }
    }
    std::error_code ec;
    fs::rename(tmp, target, ec);
    if (ec) {
        throw ImportError("io-error",
                          std::format("cannot rename '{}' to '{}': {}", to_utf8(tmp), to_utf8(target), ec.message()),
                          "cannot-rename", {to_utf8(tmp), to_utf8(target), ec.message()});
    }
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
    const fs::path part = fs::path(to.string() + ".part");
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
    fs::rename(part, to, ec);
    if (ec) {
        throw ImportError("io-error",
                          std::format("cannot rename '{}' to '{}': {}", to_utf8(part), to_utf8(to), ec.message()),
                          "cannot-rename", {to_utf8(part), to_utf8(to), ec.message()});
    }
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
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        throw ImportError("no-manifest",
                          std::format("'{}' not found: the data folder '{}' has no import yet "
                                      "(run 'openmoo2-tool import run')",
                                      to_utf8(path), to_utf8(data_dir)),
                          "no-manifest", {to_utf8(path), to_utf8(data_dir)});
    }
    // Our own layout, read line by line: head fields first, then one file entry per line.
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
        } else if (line.find("\"english_texts\"") != std::string::npos) {
            m.english_texts = field(line, "english_texts");
        } else if (line.find("\"text_source\"") != std::string::npos) {
            m.text_source = field(line, "text_source");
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

}  // namespace

ImportResult import_data(const ImportOptions& options, const EditionTable& table) {
    OPENMOO2_LOG_SCOPE("content::import_data", "source={} dry_run={}", to_utf8(options.source), options.dry_run);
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
    OPENMOO2_LOG_DEBUG("content", "main source: {}", primary.label);
    const fs::path root = primary.root;
    r.source_label = primary.label;
    r.detection =
        options.detection != nullptr ? *options.detection : detect(root, table, options.progress, options.on_file);
    const Detection& d = r.detection;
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
    if (inside(r.data_dir, root) || inside(root, r.data_dir)) {
        throw ImportError("target-inside-source",
                          std::format("the data folder '{}' and the source '{}' must not "
                                      "contain each other",
                                      to_utf8(r.data_dir), to_utf8(root)),
                          "target-inside-source", {to_utf8(r.data_dir), to_utf8(root)});
    }
    const Target target = check_target(r.data_dir);
    OPENMOO2_LOG_DEBUG("content", "data folder {}: {}", log::path_str(r.data_dir),
                       target == Target::ours ? "from an import" : (target == Target::fresh ? "new" : "unfinished"));

    // The plan: every file of the main source; the English text files may come from another source.
    struct Planned {
        std::string name{};
        fs::path path{};
        std::uint64_t size = 0;
        std::string sha256{};
        bool known = false;
    };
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
    const auto find_planned = [&](std::string_view name) {
        return std::ranges::find_if(plan, [&](const Planned& p) { return p.name == name; });
    };
    const auto verified = [&](std::string_view name) {
        const auto it = find_planned(name);
        return it != plan.end() && is_official_131_text(table, name, it->sha256);
    };

    // Text files that are not the official 1.31 ones yet. The six English ones are always wanted; the German ones
    // only if the main source has them (an English game has none).
    std::set<std::string> lacking;
    std::set<std::string> lacking_english;
    for (const std::string_view name : english_text_files()) {
        if (!verified(name)) {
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
        PrepareOptions po;
        po.scratch_dir = options.scratch_dir;
        po.progress = options.progress;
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
                if (const auto at = find_planned(name); at != plan.end()) {
                    *at = std::move(item);
                } else {
                    plan.push_back(std::move(item));
                }
                if (repairs) {
                    repaired = true;
                    damaged_need.erase(name);
                    r.damaged_replaced.push_back(name);
                    add_note({"note-damaged-taken",
                              {name, primary.label, donor.label},
                              std::format("{} was damaged in '{}' and was taken from '{}'", name, primary.label,
                                          donor.label)});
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
        if (!options.allow_unknown) {
            throw ImportError(
                "damaged-files",
                std::format("'{}': {} data file(s) are damaged ({}) and no other source has a good copy; add a "
                            "second source that has them (for example the disc or another install) with --source",
                            primary.label, names.size(), join_names(names)),
                "damaged-files", {primary.label, std::to_string(names.size()), join_names(names)});
        }
        for (const SourceFile& f : d.files) {  // allowed by the caller: take them as they are
            if (names.contains(f.name)) {
                plan.push_back({f.name, f.path, f.size, hash_file(f.path), false});
                add_note({"note-damaged-kept", {f.name}, std::format("{} is damaged and was imported anyway", f.name)});
            }
        }
    }
    // What the texts of the result are, and the notes that say so.
    std::ranges::sort(r.text_files_replaced);
    std::sort(r.damaged_replaced.begin(), r.damaged_replaced.end());
    std::ranges::sort(plan, [](const Planned& a, const Planned& b) { return a.name < b.name; });
    r.english_texts = lacking_english.empty() ? "1.31" : (d.english_texts.empty() ? "unknown" : d.english_texts);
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
        if (!lacking_german.empty()) {
            add_note({"note-german-old",
                      {join_names(lacking_german)},
                      std::format("the German texts are older than the official 1.31 ones ({}); add the "
                                  "official German 1.31 patch as another --source to get the exact 1.31 texts",
                                  join_names(lacking_german))});
        }
    }
    const bool patch_given = std::ranges::any_of(
        options.text_sources, [](const fs::path& src) { return to_upper_ascii(to_utf8(src.extension())) == ".ZIP"; });
    if (lacking_english.empty() && r.text_files_replaced.empty()) {
        r.english_texts_message = {"en-texts-ok", {}, "the English texts are the official 1.31 ones"};
    } else if (lacking_english.empty()) {
        r.english_texts_message = {"en-texts-ok-from",
                                   {std::to_string(r.text_files_replaced.size()), r.text_source},
                                   std::format("the English texts are the official 1.31 ones; {} file(s) were taken "
                                               "from {} because the main source has older ones",
                                               r.text_files_replaced.size(), r.text_source)};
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
    if (d.pre_131) {
        std::string differ;
        for (std::size_t i = 0; i < d.differs_from_131.size() && i < 8; ++i) {
            differ += (differ.empty() ? "" : ", ") + d.differs_from_131[i];
        }
        add_note({differ.empty() ? "note-pre131" : "note-pre131-eg",
                  {d.edition_id, std::to_string(d.differs_from_131.size()), std::to_string(d.missing_for_131.size()),
                   differ},
                  std::format("this is {} data, older than the official 1.31: {} files differ from 1.31{}{}, and {} "
                              "files of an English 1.31 game are missing; the remake's Classic mode is built for "
                              "1.31 data, so import it only if you have no newer source",
                              d.edition_id, d.differs_from_131.size(), differ.empty() ? "" : " (e.g. ",
                              differ.empty() ? "" : differ + ")", d.missing_for_131.size())});
    }

    Manifest m;
    m.source = primary.label;
    m.edition_id = d.edition_id;
    m.edition_label = d.edition_label;
    m.match = std::string(to_string(d.match));
    m.community_patch = d.community_patch;
    m.languages = d.languages;
    m.english_texts = r.english_texts;
    m.text_source = r.text_source;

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
    const auto set_mark = [&mark] {
        write_atomically(mark,
                         "OpenMOO2 is importing game data into this folder, or an import was stopped. "
                         "The next import goes on from here and removes this file.\n");
    };
    if (!options.dry_run) {
        fs::create_directories(r.data_dir, ec);
        if (ec) {
            throw ImportError("io-error",
                              std::format("cannot create the data folder '{}': {}", to_utf8(r.data_dir), ec.message()),
                              "cannot-create-data", {to_utf8(r.data_dir), ec.message()});
        }
        if (target != Target::ours) {
            set_mark();
        }
    }
    // Copy what differs and read every copy back.
    OPENMOO2_LOG_DEBUG("content", "plan: {} files", plan.size());
    std::size_t done = 0;
    for (const Planned& f : plan) {
        if (options.on_file) {
            options.on_file(f.name);
        }
        const fs::path dest = r.data_dir / f.name;
        const std::string& sha = f.sha256;
        ++r.files;
        r.bytes_total += f.size;
        if (file_is(dest, f.size, sha)) {
            ++r.skipped;
        } else {
            ++r.copied;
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
                    const auto mb = [](std::uint64_t bytes) { return std::to_string((bytes + 1048575) / 1048576); };
                    throw ImportError("io-error",
                                      std::format("not enough free space to copy '{}': {} MB needed, {} MB free where "
                                                  "'{}' is",
                                                  f.name, mb(f.size), mb(room), to_utf8(r.data_dir)),
                                      "not-enough-space", {f.name, mb(f.size), mb(room), to_utf8(r.data_dir)});
                }
                if (r.copied == 1 && target == Target::ours) {
                    set_mark();  // from here on the files of two imports are mixed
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
        // Files of an earlier import that this source does not have: only ours (listed in the old manifest) go.
        try {
            const Manifest old = read_manifest(r.data_dir);
            std::set<std::string> now;
            for (const ManifestFile& f : m.files) {
                now.insert(f.name);
            }
            for (const ManifestFile& f : old.files) {
                if (!now.contains(f.name) && f.name.find_first_of("/\\") == std::string::npos) {
                    std::error_code e2;
                    if (fs::remove(r.data_dir / f.name, e2)) {
                        ++r.removed;
                    }
                    if (e2) {
                        OPENMOO2_LOG_WARN("content", "cannot remove '{}' of an earlier import: {}",
                                          log::untrusted(f.name), e2.message());
                    }
                }
            }
        } catch (const ImportError& e) {
            OPENMOO2_LOG_DEBUG("content", "no earlier manifest to clean up: {}", log::untrusted(e.what()));
        }
        write_atomically(r.manifest_path, manifest_text(m));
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
