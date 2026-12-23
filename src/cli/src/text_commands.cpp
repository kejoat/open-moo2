// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/cli/text_commands.hpp"

#include <cstring>
#include <fstream>

#include "cli_common.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/formats/sound.hpp"
#include "openmoo2/formats/text.hpp"

namespace openmoo2::cli {
namespace {

using namespace formats;
using namespace common;

// The file name's stem in capitals.
std::string upper_stem(std::string_view path) {
    std::string s = stem_of(path);
    std::ranges::transform(s, s.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return s;
}

// Text kinds that are dumped as layouts.
bool dump_kind(LayoutKind k) {
    return k != LayoutKind::other && k != LayoutKind::empty && k != LayoutKind::binary &&
           k != LayoutKind::records_binary;
}

// ---- file writing (bytes; names checked before anything is written) ----------------------------------------------

// One file an export writes.
struct OutFile {
    fs::path name;
    std::string bytes;
};

// Writes an export's files into --out, never over existing ones without --force.
struct FileWriter {
    fs::path dir;
    bool force = false;
    bool dry_run = false;
    std::vector<std::pair<std::string, std::size_t>> written;

    std::optional<CommandResult> write_all(const std::vector<OutFile>& files) {
        std::error_code ec;
        if (!force) {
            for (const OutFile& f : files) {
                if (fs::exists(dir / f.name, ec)) {
                    return failure("output-exists", std::format("{} already exists; use --force to overwrite or choose "
                                                                "another --out folder",
                                                                (dir / f.name).generic_string()));
                }
            }
        }
        for (const OutFile& f : files) {
            const fs::path path = dir / f.name;
            if (dry_run) {
                written.emplace_back(path.generic_string(), 0);
                continue;
            }
            fs::create_directories(dir, ec);
            if (ec) {
                return failure("io", std::format("cannot create folder {}: {}", dir.generic_string(), ec.message()));
            }
            std::ofstream out(path, std::ios::binary | std::ios::trunc);
            out.write(f.bytes.data(), static_cast<std::streamsize>(f.bytes.size()));
            out.close();
            if (!out) {
                return failure("io", std::format("cannot write {} ({} bytes)", path.generic_string(), f.bytes.size()));
            }
            OPENMOO2_LOG_DEBUG("cli", "wrote {} ({} bytes)", path.generic_string(), f.bytes.size());
            written.emplace_back(path.generic_string(), f.bytes.size());
        }
        return std::nullopt;
    }
};

// The result of an export.
CommandResult export_result(const FileWriter& w, std::string_view what, std::string_view source) {
    CommandResult r;
    std::string files;
    std::uint64_t total = 0;
    for (const auto& [path, bytes] : w.written) {
        total += bytes;
        r.text += std::format("  {} {}\n", w.dry_run ? "would write" : "wrote", path);
        files += std::format("{}{{\"path\": {}, \"size\": {}}}", files.empty() ? "" : ", ", json_quote(path), bytes);
    }
    r.text += "The exported files are game data: never commit or publish them.\n";
    r.data = {{"file", base_name(source)},
              {"what", std::string{what}},
              {"out", w.dir.generic_string()},
              {"dry_run", w.dry_run ? "true" : "false"},
              {"files", std::to_string(w.written.size())},
              {"bytes", std::to_string(total)}};
    r.json_data = std::format(
        "{{\"file\": {}, \"what\": {}, \"out\": {}, \"dry_run\": {}, \"files\": [{}], \"bytes\": {}, "
        "\"game_data\": true}}",
        json_quote(base_name(source)), json_quote(what), json_quote(w.dir.generic_string()),
        w.dry_run ? "true" : "false", files, total);
    return r;
}

// Bytes as text.
std::string_view as_view(const Bytes& b) {
    return {reinterpret_cast<const char*>(b.data()), b.size()};  // NOLINT(cppcoreguidelines-pro-type-reinterpret-cast)
}

// ---- text -------------------------------------------------------------------------------------------------------

// The `text list` command.
CommandResult run_text_list(const CommandContext& ctx) {
    static constexpr std::string_view kUsage = "(usage: openmoo2-tool text list FILE)";
    Args args;
    if (const std::string err = parse_args(ctx.args, {}, args); !err.empty()) {
        return usage_error(err + " " + std::string{kUsage});
    }
    if (args.positional.size() != 1) {
        return usage_error(std::format("expected exactly one FILE, got {} {}", args.positional.size(), kUsage));
    }
    const std::string path{args.positional[0]};
    const auto loaded = load_archive(path);
    if (!loaded) {
        return loaded.error();
    }
    const std::string stem = upper_stem(path);
    CommandResult r;
    std::string rows;
    std::size_t total = 0;
    std::size_t listed = 0;
    const auto& entries = loaded->archive.entries;
    for (std::size_t i = 0; i < entries.size(); ++i) {
        const EntryLayout lay = classify_entry(stem, entries[i]);
        if (lay.kind == LayoutKind::other || lay.kind == LayoutKind::empty) {
            continue;
        }
        const std::size_t strings = entry_strings(stem, entries[i]).size();
        total += strings;
        ++listed;
        r.text += std::format("  #{} {} B {} count={} size={} strings={}\n", i, entries[i].size(), to_string(lay.kind),
                              lay.count, lay.record_size, strings);
        rows += std::format(
            "{}{{\"entry\": {}, \"bytes\": {}, \"kind\": \"{}\", \"count\": {}, \"record_size\": {}, \"strings\": {}}}",
            rows.empty() ? "" : ", ", i, entries[i].size(), to_string(lay.kind), lay.count, lay.record_size, strings);
    }
    r.data = {{"file", base_name(path)},
              {"entries", std::to_string(entries.size())},
              {"text_entries", std::to_string(listed)},
              {"strings", std::to_string(total)}};
    if (!is_text_archive(stem)) {
        r.text += "note: this archive is not one of the text or record archives (nothing to list)\n";
    }
    r.json_data = std::format("{{\"file\": {}, \"entries\": {}, \"strings\": {}, \"text_entries\": [{}]}}",
                              json_quote(base_name(path)), entries.size(), total, rows);
    return r;
}

// The strings of a block, one numbered line each.
std::string strings_text(const std::vector<std::string>& strings) {
    std::string out;
    for (std::size_t n = 0; n < strings.size(); ++n) {
        out += std::format("{}\t{}\n", n, escape_text(strings[n]));
    }
    return out;
}

// The `text dump` command.
CommandResult run_text_dump(const CommandContext& ctx) {
    static constexpr OptionSpec kOptions[] = {
        {"--out", true}, {"--string", true}, {"--force", false}, {"--dry-run", false}};
    static constexpr std::string_view kUsage =
        "(usage: openmoo2-tool text dump FILE [ENTRY] [--string N] [--out DIR] [--force] [--dry-run])";
    Args args;
    if (const std::string err = parse_args(ctx.args, kOptions, args); !err.empty()) {
        return usage_error(err + " " + std::string{kUsage});
    }
    if (args.positional.empty() || args.positional.size() > 2) {
        return usage_error(
            std::format("expected FILE and an optional ENTRY, got {} arguments {}", args.positional.size(), kUsage));
    }
    const bool has_entry = args.positional.size() == 2;
    if (!has_entry && !args.has("--out")) {
        return usage_error(std::format("give an ENTRY to print, or --out DIR to write all entries {}", kUsage));
    }
    if (args.has("--string") && !has_entry) {
        return usage_error(std::format("--string needs an ENTRY {}", kUsage));
    }
    std::uint64_t entry_no = 0;
    if (has_entry && !parse_uint(args.positional[1], 65535, entry_no)) {
        return usage_error(std::format("ENTRY '{}' is not a number 0..65535 {}", args.positional[1], kUsage));
    }
    std::uint64_t string_no = 0;
    if (args.has("--string") && !parse_uint(args.value("--string"), 65535, string_no)) {
        return usage_error(std::format("--string '{}' is not a number 0..65535", args.value("--string")));
    }
    const std::string path{args.positional[0]};
    const auto loaded = load_archive(path);
    if (!loaded) {
        return loaded.error();
    }
    const auto& entries = loaded->archive.entries;
    const std::string stem = upper_stem(path);
    if (has_entry && entry_no >= entries.size()) {
        return failure("bad-index", std::format("{}: entry {} requested, the archive has {} entries", base_name(path),
                                                entry_no, entries.size()));
    }
    const std::size_t first = has_entry ? static_cast<std::size_t>(entry_no) : 0;
    const std::size_t last = has_entry ? first + 1 : entries.size();

    if (!args.has("--out")) {  // print one entry to stdout
        const EntryLayout lay = classify_entry(stem, entries[first]);
        const std::vector<std::string> strings = entry_strings(stem, entries[first]);
        if (args.has("--string") && string_no >= strings.size()) {
            return failure("bad-index", std::format("{}:{}: string {} requested, the entry has {} strings",
                                                    base_name(path), first, string_no, strings.size()));
        }
        const std::size_t from = args.has("--string") ? static_cast<std::size_t>(string_no) : 0;
        const std::size_t to = args.has("--string") ? from + 1 : strings.size();
        CommandResult r;
        std::string items;
        for (std::size_t n = from; n < to; ++n) {
            r.text += std::format("{}\t{}\n", n, escape_text(strings[n]));
            items += std::format("{}{{\"number\": {}, \"text\": {}, \"codes\": {}}}", items.empty() ? "" : ", ", n,
                                 json_quote(escape_text(strings[n])), count_codes(strings[n]));
        }
        r.data = {{"file", base_name(path)},
                  {"entry", std::to_string(first)},
                  {"kind", std::string{to_string(lay.kind)}},
                  {"strings", std::to_string(strings.size())}};
        r.text +=
            "The texts are game data: never commit or publish them. Control and placeholder bytes show as \\xNN.\n";
        r.json_data = std::format(
            "{{\"file\": {}, \"entry\": {}, \"kind\": \"{}\", \"strings\": {}, \"items\": [{}], \"game_data\": true}}",
            json_quote(base_name(path)), first, to_string(lay.kind), strings.size(), items);
        return r;
    }

    const fs::path out_dir{std::string{args.value("--out")}};
    if (auto bad = check_out_dir(out_dir, std::vector<std::string>{path})) {
        return *bad;
    }
    std::vector<OutFile> files;
    for (std::size_t i = first; i < last; ++i) {
        if (!dump_kind(classify_entry(stem, entries[i]).kind)) {
            continue;
        }
        const std::vector<std::string> strings = entry_strings(stem, entries[i]);
        if (strings.empty()) {
            continue;
        }
        files.push_back({.name = std::format("{}_{:03d}.txt", stem, i), .bytes = strings_text(strings)});
    }
    FileWriter writer{.dir = out_dir, .force = args.has("--force"), .dry_run = args.has("--dry-run"), .written = {}};
    if (auto bad = writer.write_all(files)) {
        return *bad;
    }
    return export_result(writer, "text dumps", path);
}

// ---- sound ------------------------------------------------------------------------------------------------------

// A name fit for a file.
std::string safe_name(std::string_view name) {
    std::string out;
    for (const char c : name) {
        const bool ok =
            (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_' || c == '-';
        out += ok ? c : '_';
    }
    return out;
}

// One sound of an archive.
struct SoundRow {
    std::size_t entry = 0;
    WavInfo wav;
    std::string name;
    std::size_t bytes = 0;
};

// The sounds of an archive with their formats.
std::vector<SoundRow> sound_rows(const LbxArchive& a, const std::string& stem) {
    std::vector<std::string> names;
    if (stem == "SOUND" && !a.entries.empty()) {
        names = sound_names(a.entries[0]);
    }
    std::vector<SoundRow> rows;
    for (std::size_t i = 0; i < a.entries.size(); ++i) {
        auto wav = parse_wav(a.entries[i], std::format("{}:{}", stem, i));
        if (!wav) {
            continue;
        }
        const std::string name = (i > 0 && i <= names.size()) ? names[i - 1] : std::string{};
        rows.push_back({.entry = i, .wav = std::move(*wav), .name = name, .bytes = a.entries[i].size()});
    }
    return rows;
}

// Music track number of an entry in the streamed archives (0 = none).
unsigned track_of(const std::string& stem, std::size_t entry) {
    if (stem == "STREAM") {
        return static_cast<unsigned>(entry);
    }
    if (stem == "STREAMHD") {
        return static_cast<unsigned>(entry) + 100;
    }
    return 0;
}

// The `sound list` command.
CommandResult run_sound_list(const CommandContext& ctx) {
    static constexpr std::string_view kUsage = "(usage: openmoo2-tool sound list FILE)";
    Args args;
    if (const std::string err = parse_args(ctx.args, {}, args); !err.empty()) {
        return usage_error(err + " " + std::string{kUsage});
    }
    if (args.positional.size() != 1) {
        return usage_error(std::format("expected exactly one FILE, got {} {}", args.positional.size(), kUsage));
    }
    const std::string path{args.positional[0]};
    const auto loaded = load_archive(path);
    if (!loaded) {
        return loaded.error();
    }
    const std::string stem = upper_stem(path);
    const auto rows = sound_rows(loaded->archive, stem);
    CommandResult r;
    std::string json_rows;
    double seconds = 0.0;
    for (const SoundRow& s : rows) {
        const unsigned track = track_of(stem, s.entry);
        seconds += s.wav.seconds();
        r.text += std::format("  #{} {} B {}ch {} Hz {} bit {:.3f} s{}{}\n", s.entry, s.bytes, s.wav.channels,
                              s.wav.rate, s.wav.bits, s.wav.seconds(), s.name.empty() ? "" : " " + s.name,
                              track != 0 ? std::format(" (music track {})", track) : std::string{});
        json_rows += std::format(
            "{}{{\"entry\": {}, \"bytes\": {}, \"channels\": {}, \"rate\": {}, \"bits\": {}, \"pcm\": {}, "
            "\"data_bytes\": {}, \"seconds\": {:.3f}, \"name\": {}, \"track\": {}, \"riff_size_ok\": {}}}",
            json_rows.empty() ? "" : ", ", s.entry, s.bytes, s.wav.channels, s.wav.rate, s.wav.bits,
            s.wav.pcm() ? "true" : "false", s.wav.data_bytes, s.wav.seconds(),
            s.name.empty() ? std::string{"null"} : json_quote(s.name),
            track != 0 ? std::to_string(track) : std::string{"null"}, s.wav.riff_size_ok ? "true" : "false");
    }
    r.data = {{"file", base_name(path)},
              {"entries", std::to_string(loaded->archive.entries.size())},
              {"sounds", std::to_string(rows.size())},
              {"seconds", std::format("{:.1f}", seconds)}};
    r.json_data = std::format("{{\"file\": {}, \"entries\": {}, \"seconds\": {:.3f}, \"sounds\": [{}]}}",
                              json_quote(base_name(path)), loaded->archive.entries.size(), seconds, json_rows);
    return r;
}

// The `sound export` command.
CommandResult run_sound_export(const CommandContext& ctx) {
    static constexpr OptionSpec kOptions[] = {{"--out", true}, {"--force", false}, {"--dry-run", false}};
    static constexpr std::string_view kUsage =
        "(usage: openmoo2-tool sound export FILE [ENTRY] --out DIR [--force] [--dry-run])";
    Args args;
    if (const std::string err = parse_args(ctx.args, kOptions, args); !err.empty()) {
        return usage_error(err + " " + std::string{kUsage});
    }
    if (args.positional.empty() || args.positional.size() > 2 || !args.has("--out")) {
        return usage_error(std::format("FILE, an optional ENTRY and --out are required {}", kUsage));
    }
    std::uint64_t entry_no = 0;
    const bool has_entry = args.positional.size() == 2;
    if (has_entry && !parse_uint(args.positional[1], 65535, entry_no)) {
        return usage_error(std::format("ENTRY '{}' is not a number 0..65535 {}", args.positional[1], kUsage));
    }
    const std::string path{args.positional[0]};
    const auto loaded = load_archive(path);
    if (!loaded) {
        return loaded.error();
    }
    const std::string stem = upper_stem(path);
    const auto rows = sound_rows(loaded->archive, stem);
    std::vector<OutFile> files;
    for (const SoundRow& s : rows) {
        if (has_entry && s.entry != entry_no) {
            continue;
        }
        const std::string label = s.name.empty() ? std::string{} : "_" + safe_name(s.name);
        files.push_back({.name = std::format("{}_{:03d}{}.wav", stem, s.entry, label),
                         .bytes = std::string{as_view(loaded->archive.entries[s.entry])}});
    }
    if (has_entry && files.empty()) {
        return failure("bad-index", std::format("{}: entry {} is not a WAV sound (archive has {} entries)",
                                                base_name(path), entry_no, loaded->archive.entries.size()));
    }
    const fs::path out_dir{std::string{args.value("--out")}};
    if (auto bad = check_out_dir(out_dir, std::vector<std::string>{path})) {
        return *bad;
    }
    FileWriter writer{.dir = out_dir, .force = args.has("--force"), .dry_run = args.has("--dry-run"), .written = {}};
    if (auto bad = writer.write_all(files)) {
        return *bad;
    }
    return export_result(writer, "WAV sounds", path);
}

// The `sound track` command.
CommandResult run_sound_track(const CommandContext& ctx) {
    static constexpr std::string_view kUsage = "(usage: openmoo2-tool sound track TRACK)";
    Args args;
    if (const std::string err = parse_args(ctx.args, {}, args); !err.empty()) {
        return usage_error(err + " " + std::string{kUsage});
    }
    std::uint64_t track = 0;
    if (args.positional.size() != 1 || !parse_uint(args.positional[0], 100000, track)) {
        return usage_error(std::format("expected one TRACK number {}", kUsage));
    }
    const auto src = music_source(static_cast<unsigned>(track));
    if (!src) {
        return failure(std::string{to_string(src.error().code)}, src.error().message);
    }
    return CommandResult{.data = {{"track", std::to_string(track)},
                                  {"archive", std::format("{}.LBX", src->archive)},
                                  {"entry", std::to_string(src->entry)}}};
}

}  // namespace

// Adds the text and sound commands.
void register_text_commands(Tool& tool) {
    tool.add({.area = "text",
              .action = "list",
              .summary = "the text and record entries of an LBX archive (layout kind, record size, string count)",
              .usage = "FILE",
              .examples = "  openmoo2-tool text list ESTRINGS.LBX\n  openmoo2-tool --json text list JIMTEXT.LBX\n"
                          "Kinds: packed (string table addressed by number), message, diplomacy (alternative\n"
                          "wordings), records-text, records-mixed, packed-noheader (one entry per language).\n"
                          "Archives that hold no text are listed as empty.\n",
              .run = run_text_list});
    tool.add(
        {.area = "text",
         .action = "dump",
         .summary = "print the strings of one entry by number, or write the texts of an archive as files",
         .usage = "FILE [ENTRY] [--string N] [--out DIR] [--force] [--dry-run]",
         .examples = "  openmoo2-tool text dump ESTRINGS.LBX 0 --string 545\n"
                     "  openmoo2-tool --json text dump DIPLOMSE.LBX 3\n"
                     "  openmoo2-tool text dump HESTRNGS.LBX --out out/text\n"
                     "Strings are numbered from 0 in the order of the entry; control and placeholder bytes\n"
                     "(0x80-0x95 are replaced by the game before printing) are shown as \\xNN. With --out the\n"
                     "files <NAME>_<entry>.txt (lines \"number<TAB>text\") are written; existing files are an error\n"
                     "unless --force.\n" +
                     std::string{kGameData},
         .run = run_text_dump});
    tool.add({.area = "sound",
              .action = "list",
              .summary = "the WAV entries of an LBX archive (format, length, name, music track)",
              .usage = "FILE",
              .examples = "  openmoo2-tool sound list SOUND.LBX\n  openmoo2-tool --json sound list STREAM.LBX\n"
                          "SOUND.LBX entries carry their names; STREAM.LBX and STREAMHD.LBX entries show the music\n"
                          "track number the game uses (STREAM entry n = track n, STREAMHD entry n = track 100 + n).\n",
              .run = run_sound_list});
    tool.add({.area = "sound",
              .action = "export",
              .summary = "write the WAV entries of an archive (or one entry) as .wav files",
              .usage = "FILE [ENTRY] --out DIR [--force] [--dry-run]",
              .examples = "  openmoo2-tool sound export SOUND.LBX --out out/sound\n"
                          "  openmoo2-tool sound export STREAM.LBX 2 --out out/music --dry-run\n"
                          "The entries already are complete WAV files (8 bit PCM); they are written unchanged as\n"
                          "<NAME>_<entry>[_<sound name>].wav. Existing files are an error unless --force.\n" +
                          std::string{kGameData},
              .run = run_sound_export});
    tool.add({.area = "sound",
              .action = "track",
              .summary = "which archive and entry a music track number plays",
              .usage = "TRACK",
              .examples = "  openmoo2-tool sound track 2\n  openmoo2-tool sound track 117\n"
                          "Tracks 1-100 are entries of STREAM.LBX, tracks 101-200 entry TRACK-100 of STREAMHD.LBX.\n",
              .run = run_sound_track});
}

}  // namespace openmoo2::cli
