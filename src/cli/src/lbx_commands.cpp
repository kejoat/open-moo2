// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/cli/lbx_commands.hpp"

#include <algorithm>
#include <filesystem>
#include <format>
#include <fstream>
#include <map>

#include "cli_common.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/formats/lbx.hpp"

namespace openmoo2::cli {
namespace {

namespace fs = std::filesystem;
using formats::EntryType;
using formats::LbxFile;
using formats::LbxFileKind;

// Error results.
CommandResult usage_error(std::string message) {
    return {.code = ExitCode::usage, .error_code = "usage", .message = std::move(message)};
}

CommandResult failure(std::string code, std::string message) {
    return {.code = ExitCode::failure, .error_code = std::move(code), .message = std::move(message)};
}

CommandResult from_lbx_error(const formats::LbxError& e) {
    return failure(std::string{formats::to_string(e.code)}, e.message);
}

// Positional arguments and options of an lbx command.
struct Args {
    std::vector<std::string_view> positional;
    std::string_view out;
    bool has_out = false;
    bool dry_run = false;
    bool force = false;
};

// Parses FILE and the options of the actions; `allow_extract` enables --out, --dry-run and --force.
// Returns an error text or an empty string.
std::string parse_args(std::span<const std::string_view> in, bool allow_extract, Args& out) {
    for (std::size_t i = 0; i < in.size(); ++i) {
        const std::string_view a = in[i];
        if (allow_extract && (a == "--out" || a.starts_with("--out="))) {
            if (a == "--out") {
                if (i + 1 >= in.size()) {
                    return "--out needs a folder";
                }
                out.out = in[++i];
            } else {
                out.out = a.substr(6);
            }
            if (out.out.empty()) {
                return "--out needs a non-empty folder";
            }
            out.has_out = true;
        } else if (allow_extract && a == "--dry-run") {
            out.dry_run = true;
        } else if (allow_extract && a == "--force") {
            out.force = true;
        } else if (a.starts_with("--")) {
            return std::format("unknown option '{}'", a);
        } else {
            out.positional.push_back(a);
        }
    }
    if (out.positional.size() != 1) {
        return std::format("expected exactly one FILE, got {}", out.positional.size());
    }
    return {};
}

// Loads and parses the file; a missing file is "file-not-found".
Expected<LbxFile, CommandResult> load(const std::string& path) {
    std::error_code ec;
    if (!fs::is_regular_file(fs::path(path), ec)) {
        return Unexpected{failure("file-not-found", std::format("{}: no such file", path))};
    }
    auto file = formats::read_lbx_file(path);
    if (!file) {
        return Unexpected{from_lbx_error(file.error())};
    }
    return std::move(file).value();
}

// The kind of an LBX file in words.
const char* kind_name(LbxFileKind k) {
    return k == LbxFileKind::video ? "video" : "archive";
}

// JSON and text helpers.
std::string json_bool(bool b) {
    return b ? "true" : "false";
}

std::string json_video(const LbxFile& f) {
    return std::format("{{\"signature\": {}, \"width\": {}, \"height\": {}, \"frames\": {}}}",
                       json_quote(f.video.signature), f.video.width, f.video.height, f.video.frames);
}

std::string file_name(std::string_view path) {
    return fs::path(std::string{path}).filename().generic_string();
}

// Common part of the JSON of list and info.
std::string json_head(const LbxFile& f, std::string_view path) {
    return std::format("\"file\": {}, \"kind\": \"{}\", \"size_bytes\": {}", json_quote(file_name(path)),
                       kind_name(f.kind), f.size);
}

std::string video_text(const LbxFile& f) {
    return std::format("Smacker {}, {}x{}, {} frames", f.video.signature, f.video.width, f.video.height,
                       f.video.frames);
}

// The `lbx list` command.
CommandResult run_list(const CommandContext& ctx) {
    Args args;
    if (const std::string err = parse_args(ctx.args, false, args); !err.empty()) {
        return usage_error(err + " (usage: openmoo2-tool lbx list FILE)");
    }
    const std::string path{args.positional[0]};
    const auto file = load(path);
    if (!file.has_value()) {
        return file.error();
    }
    const LbxFile& f = file.value();
    const std::string name = file_name(path);
    CommandResult r;
    if (f.kind == LbxFileKind::video) {
        r.text = std::format("{}: video ({}), {} bytes\n", name, video_text(f), f.size);
        r.json_data = std::format("{{{}, \"video\": {}, \"entries\": []}}", json_head(f, path), json_video(f));
        return r;
    }
    const auto& a = f.archive;
    r.text = std::format("{}: LBX, {} entries, {} bytes, data starts at {}\n", name, a.count(), f.size, a.data_start());
    std::string entries;
    std::uint64_t off = a.data_start();
    for (std::size_t i = 0; i < a.count(); ++i) {
        const std::string_view type = formats::to_string(formats::guess_entry_type(a.entries[i]));
        r.text += std::format("  {:4d}  off={:9d}  size={:9d}  {}\n", i, off, a.entries[i].size(), type);
        entries += std::format("{}{{\"index\": {}, \"offset\": {}, \"size\": {}, \"type\": {}}}", i == 0 ? "" : ", ", i,
                               off, a.entries[i].size(), json_quote(type));
        off += a.entries[i].size();
    }
    r.json_data = std::format("{{{}, \"entry_count\": {}, \"data_start\": {}, \"entries\": [{}]}}", json_head(f, path),
                              a.count(), a.data_start(), entries);
    return r;
}

// The `lbx info` command.
CommandResult run_info(const CommandContext& ctx) {
    Args args;
    if (const std::string err = parse_args(ctx.args, false, args); !err.empty()) {
        return usage_error(err + " (usage: openmoo2-tool lbx info FILE)");
    }
    const std::string path{args.positional[0]};
    const auto file = load(path);
    if (!file.has_value()) {
        return file.error();
    }
    const LbxFile& f = file.value();
    CommandResult r;
    r.data = {{"file", file_name(path)}, {"kind", kind_name(f.kind)}, {"size_bytes", std::to_string(f.size)}};
    if (f.kind == LbxFileKind::video) {
        r.data.emplace_back("video", video_text(f));
        r.json_data = std::format("{{{}, \"video\": {}}}", json_head(f, path), json_video(f));
        return r;
    }
    const auto& a = f.archive;
    const bool zero_padding = std::ranges::all_of(a.padding, [](std::uint8_t b) { return b == 0; });
    std::map<std::string, std::size_t> types;  // sorted: stable output
    std::size_t empty = 0;
    for (const auto& e : a.entries) {
        const EntryType t = formats::guess_entry_type(e);
        ++types[std::string{formats::to_string(t)}];
        if (e.empty()) {
            ++empty;
        }
    }
    std::string type_text;
    std::string type_json;
    for (const auto& [name, n] : types) {
        type_text += std::format("{}{}={}", type_text.empty() ? "" : " ", name, n);
        type_json += std::format("{}{}: {}", type_json.empty() ? "" : ", ", json_quote(name), n);
    }
    r.data.insert(r.data.end(), {{"entry_count", std::to_string(a.count())},
                                 {"version", std::to_string(a.version)},
                                 {"data_start", std::to_string(a.data_start())},
                                 {"padding_bytes", std::to_string(a.padding.size())},
                                 {"padding_all_zero", json_bool(zero_padding)},
                                 {"trailing_bytes", std::to_string(a.tail.size())},
                                 {"empty_entries", std::to_string(empty)},
                                 {"entry_types", type_text}});
    r.json_data = std::format(
        "{{{}, \"entry_count\": {}, \"version\": {}, \"data_start\": {}, \"padding_bytes\": {}, "
        "\"padding_all_zero\": {}, \"trailing_bytes\": {}, \"empty_entries\": {}, \"entry_types\": {{{}}}}}",
        json_head(f, path), a.count(), a.version, a.data_start(), a.padding.size(), json_bool(zero_padding),
        a.tail.size(), empty, type_json);
    return r;
}

// The `lbx extract` command.
CommandResult run_extract(const CommandContext& ctx) {
    Args args;
    if (const std::string err = parse_args(ctx.args, true, args); !err.empty()) {
        return usage_error(err + " (usage: openmoo2-tool lbx extract FILE --out DIR [--dry-run] [--force])");
    }
    if (!args.has_out) {
        return usage_error(
            "--out DIR is required (usage: openmoo2-tool lbx extract FILE --out DIR [--dry-run] [--force])");
    }
    const std::string path{args.positional[0]};
    const auto file = load(path);
    if (!file.has_value()) {
        return file.error();
    }
    const LbxFile& f = file.value();
    if (f.kind == LbxFileKind::video) {
        return failure("not-an-archive", std::format("{}: a {}, not an LBX archive; there are no entries to extract",
                                                     path, video_text(f)));
    }
    const auto& a = f.archive;
    const fs::path out_dir{std::string{args.out}};
    const std::string sources[] = {path};
    if (auto bad = common::check_out_dir(out_dir, sources)) {
        return *bad;
    }
    const std::string stem = fs::path(path).stem().generic_string();
    struct Item {
        fs::path path;
        std::size_t size;
    };
    std::vector<Item> items;
    for (std::size_t i = 0; i < a.count(); ++i) {
        const auto ext = formats::file_extension(formats::guess_entry_type(a.entries[i]));
        items.push_back({out_dir / std::format("{}_{:04d}.{}", stem, i, ext), a.entries[i].size()});
    }
    if (!args.force) {
        for (const Item& it : items) {
            std::error_code ec;
            if (fs::exists(it.path, ec)) {
                return failure("output-exists", std::format("{} already exists; use --force to overwrite or choose "
                                                            "another --out folder",
                                                            it.path.generic_string()));
            }
        }
    }
    if (!args.dry_run) {
        std::error_code ec;
        fs::create_directories(out_dir, ec);
        if (ec) {
            return failure("io", std::format("cannot create folder {}: {}", out_dir.generic_string(), ec.message()));
        }
        for (std::size_t i = 0; i < items.size(); ++i) {
            std::ofstream out(items[i].path, std::ios::binary | std::ios::trunc);
            const auto& bytes = a.entries[i];
            out.write(
                reinterpret_cast<const char*>(bytes.data()),  // NOLINT(cppcoreguidelines-pro-type-reinterpret-cast)
                static_cast<std::streamsize>(bytes.size()));
            out.close();
            if (!out) {
                return failure(
                    "io", std::format("cannot write {} ({} bytes)", items[i].path.generic_string(), items[i].size));
            }
            OPENMOO2_LOG_DEBUG("cli", "wrote {} ({} bytes)", items[i].path.generic_string(), items[i].size);
        }
    }
    std::uint64_t total = 0;
    std::string files_json;
    CommandResult r;
    for (const Item& it : items) {
        total += it.size;
        r.text += std::format("  {} {} ({} bytes)\n", args.dry_run ? "would write" : "wrote", it.path.generic_string(),
                              it.size);
        files_json += std::format("{}{{\"path\": {}, \"size\": {}}}", files_json.empty() ? "" : ", ",
                                  json_quote(it.path.generic_string()), it.size);
    }
    r.data = {{"file", file_name(path)},
              {"out", out_dir.generic_string()},
              {"dry_run", json_bool(args.dry_run)},
              {"entries", std::to_string(items.size())},
              {"bytes", std::to_string(total)}};
    r.json_data = std::format(
        "{{\"file\": {}, \"out\": {}, \"dry_run\": {}, \"entries\": {}, \"bytes\": {}, "
        "\"files\": [{}]}}",
        json_quote(file_name(path)), json_quote(out_dir.generic_string()), json_bool(args.dry_run), items.size(), total,
        files_json);
    return r;
}

}  // namespace

// Adds the lbx commands.
void register_lbx_commands(Tool& tool) {
    tool.add({.area = "lbx",
              .action = "list",
              .summary = "list the entries of an LBX archive (offset, size, guessed type)",
              .usage = "FILE",
              .examples = "  openmoo2-tool lbx list SHIPS.LBX\n  openmoo2-tool --json lbx list INTRO.LBX\n"
                          "A video .LBX (Smacker) is reported as a video, not as an error.\n",
              .run = run_list});
    tool.add({.area = "lbx",
              .action = "info",
              .summary = "header facts of an LBX file (entry count, padding, video yes/no)",
              .usage = "FILE",
              .examples = "  openmoo2-tool lbx info SHIPS.LBX\n  openmoo2-tool --json lbx info SHIPS.LBX\n",
              .run = run_info});
    tool.add({.area = "lbx",
              .action = "extract",
              .summary = "write the entries of an LBX archive as files <NAME>_<index>.<ext>",
              .usage = "FILE --out DIR [--dry-run] [--force]",
              .examples =
                  "  openmoo2-tool lbx extract SHIPS.LBX --out out/ships\n"
                  "  openmoo2-tool lbx extract SHIPS.LBX --out out/ships --dry-run\n"
                  "The input is never modified. --out must not be the folder of FILE. Existing output files are an\n"
                  "error unless --force.\n"
                  "The extracted files are game data: never commit or publish them.\n",
              .run = run_extract});
}

}  // namespace openmoo2::cli
