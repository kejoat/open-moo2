// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/cli/import_commands.hpp"

#include <format>
#include <iostream>
#include <optional>
#include <utility>

#include "openmoo2/content/edition.hpp"
#include "openmoo2/content/error.hpp"
#include "openmoo2/content/importer.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/prepared.hpp"
#include "openmoo2/content/source.hpp"
#include "openmoo2/content/warnings.hpp"
#include "openmoo2/core/log.hpp"

namespace openmoo2::cli {
namespace {
namespace c = openmoo2::content;

// What the import commands take.
struct Options {
    std::vector<std::filesystem::path> sources;
    std::optional<std::filesystem::path> data_dir;
    bool dry_run = false;
    bool allow_unknown = false;
    std::optional<std::filesystem::path> scratch_dir;
};

// Flags per command; returns an error text (usage error) or empty.
std::string parse_options(const CommandContext& ctx, Options& o, bool allow_source, bool allow_run_flags) {
    const auto& args = ctx.args;
    for (std::size_t i = 0; i < args.size(); ++i) {
        std::string_view a = args[i];
        std::string_view inline_value;
        bool has_inline = false;
        if (const std::size_t eq = a.find('='); a.starts_with("--") && eq != std::string_view::npos) {
            inline_value = a.substr(eq + 1);
            a = a.substr(0, eq);
            has_inline = true;
        }
        const auto value = [&]() -> std::optional<std::string_view> {
            if (has_inline) {
                return inline_value;
            }
            if (i + 1 < args.size()) {
                return args[++i];
            }
            return std::nullopt;
        };
        if (has_inline && allow_run_flags && (a == "--dry-run" || a == "--allow-unknown")) {
            return std::format("option {} takes no value", a);
        }
        if (a == "--source" && allow_source) {
            const auto v = value();
            if (!v || v->empty()) {
                return "--source needs a folder";
            }
            o.sources.emplace_back(std::string(*v));
        } else if (a == "--data-dir") {
            const auto v = value();
            if (!v || v->empty()) {
                return "--data-dir needs a folder";
            }
            o.data_dir = std::filesystem::path(std::string(*v));
        } else if (a == "--scratch-dir" && allow_source) {
            const auto v = value();
            if (!v || v->empty()) {
                return "--scratch-dir needs a folder";
            }
            o.scratch_dir = std::filesystem::path(std::string(*v));
        } else if (a == "--dry-run" && allow_run_flags) {
            o.dry_run = true;
        } else if (a == "--allow-unknown" && allow_run_flags) {
            o.allow_unknown = true;
        } else {
            return std::format("unknown argument '{}'", args[i]);
        }
    }
    return {};
}

// A source given on the command line.
c::Candidate given_candidate(const std::filesystem::path& p) {
    std::error_code ec;
    const bool folder = std::filesystem::is_directory(p, ec);  // a folder may be named like an image
    const c::SourceKind kind = !folder && c::is_disc_image_path(p)      ? c::SourceKind::disc_image
                               : !folder && c::is_patch_archive_path(p) ? c::SourceKind::patch_archive
                                                                        : c::SourceKind::folder;
    return {kind, p, "given on the command line"};
}

// The importer's options from the command line.
c::PrepareOptions prepare_options(const Options& o, const c::ProgressFn& progress) {
    c::PrepareOptions po;
    po.scratch_dir = o.scratch_dir.value_or(std::filesystem::path{});
    po.progress = progress;
    return po;
}

// The two error results.
CommandResult usage_error(std::string message) {
    return {.code = ExitCode::usage, .error_code = "usage", .message = std::move(message)};
}

CommandResult from_error(const c::ImportError& e) {
    const bool missing = e.code() == "no-source-found" || e.code() == "no-manifest";
    return {.code = missing ? ExitCode::unavailable : ExitCode::failure, .error_code = e.code(), .message = e.what()};
}

// Progress on stderr, never with --json.
c::ProgressFn progress_printer(const CommandContext& ctx) {
    if (ctx.json) {
        return {};
    }
    return [](std::string_view stage, std::size_t done, std::size_t total) {
        if (done == total || done % 50 == 0) {
            std::cerr << std::format("{}: {}/{} files\n", stage, done, total);
        }
    };
}

// A list joined with commas.
std::string join(const std::vector<std::string>& v) {
    std::string out;
    for (const std::string& s : v) {
        out += (out.empty() ? "" : ",") + s;
    }
    return out;
}

// The fields of one detected edition.
void add_detection(Fields& f, const std::string& prefix, const c::Detection& d, const c::EditionTable& table) {
    std::size_t known = 0;
    for (const c::SourceFile& s : d.files) {
        known += s.known ? 1 : 0;
    }
    f.emplace_back(prefix + "edition", d.edition_id.empty() ? "unknown" : d.edition_id);
    f.emplace_back(prefix + "edition_label", d.edition_label);
    f.emplace_back(prefix + "match", std::string(c::to_string(d.match)));
    f.emplace_back(prefix + "languages", join(d.languages));
    f.emplace_back(prefix + "language_hint", d.language_hint);
    f.emplace_back(prefix + "original_language", d.original_language);
    f.emplace_back(prefix + "community_patch", d.community_patch);
    f.emplace_back(prefix + "community_patch_build", d.community_patch_build);
    f.emplace_back(prefix + "community_patch_folder", d.community_patch_folder ? "yes" : "no");
    f.emplace_back(prefix + "community_patch_overlay_lbx", std::to_string(d.community_patch_lbx));
    f.emplace_back(prefix + "files", std::to_string(d.files.size()));
    f.emplace_back(prefix + "known_files", std::to_string(known));
    f.emplace_back(prefix + "bytes", std::to_string(d.total_bytes));
    f.emplace_back(prefix + "edition_english_texts", d.english_texts);
    f.emplace_back(prefix + "pre_1_31", d.pre_131 ? "yes" : "no");
    if (d.pre_131) {
        f.emplace_back(prefix + "differs_from_1_31", std::to_string(d.differs_from_131.size()));
        f.emplace_back(prefix + "missing_for_1_31", std::to_string(d.missing_for_131.size()));
    }
    if (!d.scores.empty()) {
        const c::ProfileScore& s = d.scores.front();
        f.emplace_back(prefix + "closest",
                       std::format("{}: {} match, {} differ, {} missing, {} extra", table.profiles[s.profile].id,
                                   s.matching, s.different, s.missing, s.extra));
    }
    // Damaged data files (cut-off or not an archive): "broken", not "another version" (issue #292).
    std::string damaged;
    for (const c::DamagedFile& bad : d.damaged) {
        damaged += (damaged.empty() ? "" : ", ") + std::format("{} ({})", bad.name, bad.code);
    }
    f.emplace_back(prefix + "damaged_files", std::to_string(d.damaged.size()));
    f.emplace_back(prefix + "damaged", damaged);
    // Official 1.31 patches (issue #584): which one this is, its wrong files, and the ones an older copy can use.
    std::string patches;
    std::string wrong;
    for (const c::PatchCheck& p : c::check_patches(table, d)) {
        patches += (patches.empty() ? "" : ",") + p.id;
        for (const std::string& name : p.wrong) {
            wrong += (wrong.empty() ? "" : ",") + name;
        }
    }
    f.emplace_back(prefix + "patch", patches);
    f.emplace_back(prefix + "patch_wrong_files", wrong);
    f.emplace_back(prefix + "wanted_patches", join(c::wanted_patches(table, d)));
    f.emplace_back(prefix + "importable", d.importable() && d.intact() && !d.is_patch() ? "yes" : "no");
}

// The `import detect` command.
CommandResult detect_command(const CommandContext& ctx) {
    Options o;
    if (const std::string err = parse_options(ctx, o, true, false); !err.empty()) {
        return usage_error(err +
                           " (usage: openmoo2-tool import detect [--source <folder|image|patch.zip>]... "
                           "[--scratch-dir <folder>])");
    }
    try {
        std::vector<c::Candidate> candidates;
        if (o.sources.empty()) {
            candidates = c::discover_sources(c::system_locations());
            if (candidates.empty()) {
                throw c::ImportError("no-source-found",
                                     "no installed Master of Orion II found (GOG registry entry, Steam library); "
                                     "give the game folder with --source <folder>");
            }
        } else {
            for (const auto& s : o.sources) {
                candidates.push_back(given_candidate(s));
            }
        }
        const c::EditionTable& table = c::builtin_edition_table();
        Fields f;
        f.emplace_back("sources", std::to_string(candidates.size()));
        std::size_t n = 0;
        for (const c::Candidate& cand : candidates) {
            const std::string prefix = std::format("source.{}.", ++n);
            f.emplace_back(prefix + "kind", std::string(c::to_string(cand.kind)));
            f.emplace_back(prefix + "path", c::to_utf8(cand.root));
            f.emplace_back(prefix + "origin", cand.note);
            try {
                const c::PreparedSource prepared =
                    c::prepare_source(cand.root, prepare_options(o, progress_printer(ctx)));
                f.emplace_back(prefix + "data_root", prepared.label);
                add_detection(f, prefix, c::detect(prepared.root, table, progress_printer(ctx)), table);
            } catch (const c::ImportError& e) {
                if (!o.sources.empty()) {
                    throw;  // an explicit source that cannot be read is the command's failure
                }
                f.emplace_back(prefix + "error", e.what());
            }
        }
        return {.data = std::move(f)};
    } catch (const c::ImportError& e) {
        return from_error(e);
    }
}

// The folders of all but the one source: they may supply texts, repairs and patches.
std::vector<std::filesystem::path> all_but(const std::vector<c::Candidate>& candidates, const c::Candidate& one) {
    std::vector<std::filesystem::path> out;
    for (const c::Candidate& other : candidates) {
        if (&other != &one) {
            out.push_back(other.root);
        }
    }
    return out;
}

// The `import run` command.
CommandResult run_command(const CommandContext& ctx) {
    Options o;
    if (const std::string err = parse_options(ctx, o, true, true); !err.empty()) {
        return usage_error(err +
                           " (usage: openmoo2-tool import run [--source <folder|image|patch.zip>]... "
                           "[--data-dir <folder>] [--scratch-dir <folder>] [--dry-run] [--allow-unknown])");
    }
    try {
        std::vector<c::Candidate> candidates;
        if (o.sources.empty()) {
            candidates = c::discover_sources(c::system_locations());
            if (candidates.empty()) {
                throw c::ImportError("no-source-found",
                                     "no installed Master of Orion II found (GOG registry entry, Steam library); "
                                     "give the game folder with --source <folder>");
            }
        } else {
            // The first game is the main source; the others may supply the English 1.31 text files (issue #34) or the
            // official patch for an older copy (issue #584).
            for (const auto& s : o.sources) {
                candidates.push_back(given_candidate(s));
            }
        }
        const c::EditionTable& table = c::builtin_edition_table();
        c::ImportOptions io;
        io.data_dir = o.data_dir.value_or(std::filesystem::path{});
        io.dry_run = o.dry_run;
        io.allow_unknown = o.allow_unknown;
        io.progress = progress_printer(ctx);
        io.scratch_dir = o.scratch_dir.value_or(std::filesystem::path{});
        FoundImport done;
        if (o.sources.empty()) {
            done = import_first_usable(candidates, io, table);
        } else {
            done.from = candidates.front();
            io.source = done.from.root;
            io.text_sources = all_but(candidates, candidates.front());
            done.result = c::import_data(io, table);
        }
        const c::ImportResult& r = done.result;
        Fields f;
        f.emplace_back("source", r.source_label);
        // With a patch named first another source is the game, or the import that was there already.
        const c::SourceKind kind = r.from_earlier_import        ? c::SourceKind::imported
                                   : r.source == done.from.root ? done.from.kind
                                                                : given_candidate(r.source).kind;
        f.emplace_back("source_kind", std::string(c::to_string(kind)));
        add_detection(f, "", r.detection, table);
        f.emplace_back("data_dir", c::to_utf8(r.data_dir));
        f.emplace_back("dry_run", r.dry_run ? "yes" : "no");
        f.emplace_back("copied", std::to_string(r.copied));
        f.emplace_back("skipped", std::to_string(r.skipped));
        f.emplace_back("removed", std::to_string(r.removed));
        f.emplace_back("bytes_copied", std::to_string(r.bytes_copied));
        f.emplace_back("manifest", r.dry_run ? "" : c::to_utf8(r.manifest_path));
        f.emplace_back("patched_from", r.patched_from);
        f.emplace_back("patch_source", r.patch_source);
        f.emplace_back("patch_files", join(r.patch_files));
        f.emplace_back("english_texts", r.english_texts);
        f.emplace_back("english_texts_note", r.english_texts_note);
        f.emplace_back("text_files_replaced", join(r.text_files_replaced));
        f.emplace_back("damaged_replaced", join(r.damaged_replaced));
        f.emplace_back("text_source", r.text_source);
        f.emplace_back("english_texts_source", r.english_texts_source);
        f.emplace_back("german_texts", r.german_texts);
        f.emplace_back("german_texts_source", r.german_texts_source);
        f.emplace_back("classic_texts_warning", r.classic_texts_warning ? "yes" : "no");
        // The message about 1.30 English texts after a real import (dry runs only report the state). Not marked
        // as shown: the game says it once itself when it starts in English (#633).
        std::string warning;
        if (!r.dry_run) {
            warning =
                c::peek_classic_texts_warning(r.data_dir, c::ui_language_from_environment()).value_or(std::string{});
        }
        f.emplace_back("classic_warning", warning);
        std::string notes;
        for (const std::string& n : r.notes) {
            notes += (notes.empty() ? "" : " | ") + n;
        }
        f.emplace_back("notes", notes);
        return {.data = std::move(f)};
    } catch (const c::ImportError& e) {
        return from_error(e);
    }
}

// The `import verify` command.
CommandResult verify_command(const CommandContext& ctx) {
    Options o;
    if (const std::string err = parse_options(ctx, o, false, false); !err.empty()) {
        return usage_error(err + " (usage: openmoo2-tool import verify [--data-dir <folder>])");
    }
    try {
        const std::filesystem::path dir = o.data_dir ? *o.data_dir : c::default_data_dir();
        const c::VerifyResult v = c::verify_data(dir, progress_printer(ctx));
        Fields f;
        f.emplace_back("data_dir", c::to_utf8(dir));
        f.emplace_back("edition", v.manifest.edition_id);
        f.emplace_back("edition_label", v.manifest.edition_label);
        f.emplace_back("languages", join(v.manifest.languages));
        f.emplace_back("files", std::to_string(v.manifest.files.size()));
        f.emplace_back("ok", std::to_string(v.ok));
        f.emplace_back("missing", std::to_string(v.missing.size()));
        f.emplace_back("different", std::to_string(v.different.size()));
        if (!v.passed()) {
            std::string names;
            for (const auto* list : {&v.missing, &v.different}) {
                for (const std::string& n : *list) {
                    names += (names.empty() ? "" : ", ") + n;
                }
            }
            return {.code = ExitCode::failure,
                    .error_code = "verify-failed",
                    .message = std::format("data folder '{}': {} of {} files are missing ({}) or differ from the "
                                           "manifest ({}): {}; run 'openmoo2-tool import run' again",
                                           c::to_utf8(dir), v.missing.size() + v.different.size(),
                                           v.manifest.files.size(), v.missing.size(), v.different.size(), names)};
        }
        return {.data = std::move(f)};
    } catch (const c::ImportError& e) {
        return from_error(e);
    }
}

}  // namespace

// See the header.
FoundImport import_first_usable(const std::vector<c::Candidate>& found, const c::ImportOptions& options,
                                const c::EditionTable& table) {
    std::optional<c::ImportError> last_error;
    for (const c::Candidate& cand : found) {
        c::ImportOptions io = options;
        io.source = cand.root;
        io.text_sources = all_but(found, cand);
        bool reading = true;  // the source is looked at, nothing is written yet
        try {
            c::PrepareOptions prepare;
            prepare.scratch_dir = io.scratch_dir;
            prepare.progress = io.progress;
            prepare.on_file = io.on_file;
            const c::PreparedSource prepared = c::prepare_source(cand.root, prepare);
            const c::Detection detection = c::detect(prepared.root, table, io.progress, io.on_file);
            io.prepared = &prepared;
            io.detection = &detection;
            reading = false;
            return {.result = c::import_data(io, table), .from = cand};
        } catch (const c::ImportError& e) {
            // The code of a file that cannot be read also stands for a full disk; the key tells them apart.
            const bool unreadable =
                reading && (e.key() == "open-read" || e.key() == "read-error" || e.key() == "size-unknown");
            if (!unreadable && e.code() != "unknown-edition" && e.code() != "no-game-data" &&
                e.code() != "source-not-found" && e.code() != "damaged-files") {
                throw;
            }
            OPENMOO2_LOG_WARN("cli", "skipping '{}': {}", c::to_utf8(cand.root), e.what());
            last_error = e;
        }
    }
    throw *last_error;
}

// Adds the import commands.
void register_import_commands(Tool& tool) {
    tool.add(
        {.area = "import",
         .action = "detect",
         .summary = "find your Master of Orion II (GOG, Steam, a folder or a disc image) and recognise its edition",
         .usage = "[--source <folder|image|patch.zip>]... [--scratch-dir <folder>]",
         .examples = "  openmoo2-tool import detect\n"
                     "  openmoo2-tool import detect --source \"D:\\Games\\Master of Orion 2\"\n"
                     "  openmoo2-tool --json import detect --source ~/moo2\n"
                     "  openmoo2-tool import detect --source D:\\moo2.cue\n"
                     "\nWithout --source the GOG (registry, Heroic, Lutris, Wine prefixes) and Steam installs are\n"
                     "searched. --source is a game folder, a disc image (.iso, .cue/.bin, .img/.ccd, .mds/.mdf) or an\n"
                     "official 1.31 patch archive (.zip); the files of\n"
                     "an image are extracted to a scratch folder first (--scratch-dir, $OPENMOO2_SCRATCH_DIR, else\n"
                     "the temp folder; about 330 MB for the retail CD). Nothing is copied or changed. --source can\n"
                     "be given several times.\n",
         .run = detect_command});
    tool.add(
        {.area = "import",
         .action = "run",
         .summary = "copy the data files into the OpenMOO2 data folder and verify them",
         .usage = "[--source <folder|image|patch.zip>]... [--data-dir <folder>] [--scratch-dir <folder>] [--dry-run] "
                  "[--allow-unknown]",
         .examples = "  openmoo2-tool import run\n"
                     "  openmoo2-tool import run --source \"D:\\Games\\Master of Orion 2\" --dry-run\n"
                     "  openmoo2-tool --json import run --data-dir ~/moo2-data\n"
                     "  openmoo2-tool import run --source D:\\ --source \"C:\\Downloads\\patch.zip\"\n"
                     "\n--data-dir default: %APPDATA%\\OpenMOO2\\data or\n"
                     "~/.local/share/OpenMOO2/data ($OPENMOO2_DATA_DIR overrides). --dry-run only plans,\n"
                     "--allow-unknown imports an unrecognised or incomplete edition too. Only *.LBX files are\n"
                     "copied; the source is never changed; running it again skips what is already correct.\n"
                     "\nSeveral --source: the first game is the main source; the others only supply the English 1.31\n"
                     "text files when the main one (e.g. a French or German box CD) has the 1.30 ones. Without\n"
                     "--source all found installs are used that way.\n"
                     "\nOlder copy + official 1.31 patch = version 1.31: name both, in any order; the patch is its\n"
                     ".zip archive or the unpacked folder. All its files replace the older ones in the imported data\n"
                     "(patched_from, patch_files). The patch alone is laid over the game imported earlier. A changed\n"
                     "patch, or one for a language the copy lacks, is not used, and a note says so. Next to a copy\n"
                     "that is 1.31 already the patch only supplies its texts. The\n"
                     "result says which English text level the data has and where each text set came from\n"
                     "(english_texts, english_texts_source, german_texts, classic_texts_warning). While the\n"
                     "English texts are not 1.31 and the game has not said so yet, an import prints the Classic mode\n"
                     "notice (classic_warning).\n",
         .run = run_command});
    tool.add({.area = "import",
              .action = "verify",
              .summary = "re-check the imported files against the import manifest",
              .usage = "[--data-dir <folder>]",
              .examples = "  openmoo2-tool import verify\n  openmoo2-tool --json import verify --data-dir ~/moo2-data\n"
                          "\nExit 3 if there is no import yet, exit 1 if a file is missing or differs.\n",
              .run = verify_command});
}

}  // namespace openmoo2::cli
