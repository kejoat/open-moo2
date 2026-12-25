// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/cli/video_commands.hpp"

#include <algorithm>
#include <filesystem>
#include <format>
#include <fstream>
#include <optional>

#include "cli_common.hpp"
#include "openmoo2/cli/png.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/read_file.hpp"
#include "openmoo2/formats/smk.hpp"

namespace openmoo2::cli {
namespace {

namespace fs = std::filesystem;
using namespace formats;
using namespace common;

// A video file read into memory.
struct Clip {
    std::vector<std::uint8_t> bytes;
    std::string path;
};

// Reads and checks a video.
Expected<Clip, CommandResult> read_clip(std::string_view path) {
    std::error_code ec;
    const fs::path p{std::string{path}};
    if (!fs::is_regular_file(p, ec)) {
        return Unexpected{failure("file-not-found", std::format("{}: no such file", path))};
    }
    constexpr std::uint64_t kMostBytes = 1024ULL * 1024 * 1024;
    auto bytes = read_file_bytes(p, kMostBytes);
    if (!bytes) {
        return Unexpected{failure("io", std::format("{}: {}", path, bytes.error().text()))};
    }
    return Clip{.bytes = std::move(*bytes), .path = std::string{path}};
}

// A decoder error as the command's result.
CommandResult from_smk_error(const SmkError& e) {
    return failure(std::string{to_string(e.code)}, e.message);
}

// One sound track as JSON.
std::string track_json(std::size_t i, const SmkTrack& t) {
    return std::format("{{\"track\": {}, \"rate\": {}, \"channels\": {}, \"bits\": 8, \"packed\": {}}}", i, t.rate,
                       t.channels(), t.compressed ? "true" : "false");
}

// The `video info` command.
CommandResult run_video_info(const CommandContext& ctx) {
    constexpr std::string_view kUsage = "(usage: openmoo2-tool video info FILE)";
    Args args;
    if (const std::string err = parse_args(ctx.args, {}, args); !err.empty()) {
        return usage_error(err + " " + std::string{kUsage});
    }
    if (args.positional.size() != 1) {
        return usage_error(std::format("expected exactly one FILE {}", kUsage));
    }
    auto clip = read_clip(args.positional[0]);
    if (!clip) {
        return clip.error();
    }
    auto d = SmkDecoder::open(clip->bytes, base_name(clip->path));
    if (!d) {
        return from_smk_error(d.error());
    }
    const SmkInfo& i = d->info();
    CommandResult r;
    const double seconds = static_cast<double>(i.duration_micros()) / 1e6;
    r.data = {{"file", base_name(clip->path)},
              {"size", std::format("{}x{}", i.width, i.height)},
              {"frames", std::to_string(i.frames)},
              {"frame_micros", std::to_string(i.frame_micros)},
              {"fps", std::format("{:.3f}", 1e6 / i.frame_micros)},
              {"duration_seconds", std::format("{:.2f}", seconds)},
              {"palette_records", std::to_string(i.palette_records)}};
    std::string tracks;
    for (std::size_t t = 0; t < kSmkTracks; ++t) {
        const SmkTrack& tr = i.tracks[t];
        if (!tr.present) {
            continue;
        }
        r.data.emplace_back(std::format("audio{}", t),
                            std::format("{} Hz, {}, 8 bit, {}", tr.rate, tr.stereo ? "stereo" : "mono",
                                        tr.compressed ? "packed" : "raw"));
        tracks += (tracks.empty() ? "" : ", ") + track_json(t, tr);
    }
    r.json_data = std::format(
        "{{\"file\": {}, \"width\": {}, \"height\": {}, \"frames\": {}, \"frame_micros\": {}, \"duration_micros\": {}, "
        "\"palette_records\": {}, \"tracks\": [{}]}}",
        json_quote(base_name(clip->path)), i.width, i.height, i.frames, i.frame_micros, i.duration_micros(),
        i.palette_records, tracks);
    return r;
}

// ---- export -----------------------------------------------------------------------------------------------------

// A decoded frame as RGBA.
std::vector<std::uint8_t> frame_rgba(const SmkFrame& f) {
    std::vector<std::uint8_t> out(f.pixels.size() * 4);
    for (std::size_t i = 0; i < f.pixels.size(); ++i) {
        const Rgb& c = f.palette.colors[f.pixels[i]];
        out[4 * i] = c.r;
        out[4 * i + 1] = c.g;
        out[4 * i + 2] = c.b;
        out[4 * i + 3] = 255;
    }
    return out;
}

// A sound track as a WAV file.
std::vector<std::uint8_t> wav_file(std::span<const std::uint8_t> pcm, std::uint32_t rate, std::uint32_t channels) {
    std::vector<std::uint8_t> out;
    const auto put32 = [&](std::uint32_t v) {
        for (unsigned k = 0; k < 4; ++k) {
            out.push_back(static_cast<std::uint8_t>(v >> (8 * k)));
        }
    };
    const auto put16 = [&](std::uint32_t v) {
        out.push_back(static_cast<std::uint8_t>(v));
        out.push_back(static_cast<std::uint8_t>(v >> 8U));
    };
    const auto tag = [&](const char* t) { out.insert(out.end(), t, t + 4); };
    const auto size = static_cast<std::uint32_t>(pcm.size());
    tag("RIFF");
    put32(36 + size + (size & 1U));
    tag("WAVE");
    tag("fmt ");
    put32(16);
    put16(1);
    put16(channels);
    put32(rate);
    put32(rate * channels);
    put16(channels);
    put16(8);
    tag("data");
    put32(size);
    out.insert(out.end(), pcm.begin(), pcm.end());
    if ((size & 1U) != 0) {
        out.push_back(0x80);
    }
    return out;
}

// Where an export's files go.
struct Sink {
    fs::path dir;
    bool force = false;
    bool dry_run = false;
    std::vector<std::pair<std::string, std::size_t>> written;

    std::optional<CommandResult> write(const fs::path& name, std::span<const std::uint8_t> data) {
        const fs::path path = dir / name;
        if (dry_run) {
            written.emplace_back(path.generic_string(), 0);
            return std::nullopt;
        }
        std::error_code ec;
        fs::create_directories(dir, ec);
        if (ec) {
            return failure("io", std::format("cannot create folder {}: {}", dir.generic_string(), ec.message()));
        }
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        out.write(reinterpret_cast<const char*>(data.data()),  // NOLINT(cppcoreguidelines-pro-type-reinterpret-cast)
                  static_cast<std::streamsize>(data.size()));
        out.close();
        if (!out) {
            return failure("io", std::format("cannot write {} ({} bytes)", path.generic_string(), data.size()));
        }
        OPENMOO2_LOG_DEBUG("cli", "wrote {} ({} bytes)", path.generic_string(), data.size());
        written.emplace_back(path.generic_string(), data.size());
        return std::nullopt;
    }
};

// The result of an export.
CommandResult export_result(const Sink& s, std::string_view file, const SmkInfo& info) {
    CommandResult r;
    std::string files;
    std::uint64_t total = 0;
    for (const auto& [path, bytes] : s.written) {
        total += bytes;
        r.text += std::format("  {} {}\n", s.dry_run ? "would write" : "wrote", path);
        files += std::format("{}{{\"path\": {}, \"size\": {}}}", files.empty() ? "" : ", ", json_quote(path), bytes);
    }
    r.text += "The exported files are game data: never commit or publish them.\n";
    r.data = {{"file", std::string{file}},
              {"out", s.dir.generic_string()},
              {"dry_run", s.dry_run ? "true" : "false"},
              {"files", std::to_string(s.written.size())},
              {"bytes", std::to_string(total)},
              {"size", std::format("{}x{}", info.width, info.height)}};
    r.json_data = std::format(
        "{{\"file\": {}, \"out\": {}, \"dry_run\": {}, \"files\": [{}], \"bytes\": {}, \"game_data\": true}}",
        json_quote(file), json_quote(s.dir.generic_string()), s.dry_run ? "true" : "false", files, total);
    return r;
}

// What a video export writes.
struct ExportPlan {
    std::uint64_t first = 0;
    std::uint64_t last = 0;  // inclusive
    std::uint64_t every = 1;
    bool frames = true;
    bool audio = false;
    std::uint64_t track = 0;
};

// The file name of one frame.
fs::path frame_name(std::string_view stem, std::uint32_t index) {
    return fs::path(std::format("{}_{:05d}.png", stem, index));
}

// Decodes and writes frames and sound.
CommandResult do_export(const Clip& clip, const Args& args, const ExportPlan& plan, std::string_view usage) {
    auto d = SmkDecoder::open(clip.bytes, base_name(clip.path));
    if (!d) {
        return from_smk_error(d.error());
    }
    const SmkInfo info = d->info();
    if (plan.last >= info.frames) {
        return failure("bad-index", std::format("{}: frame {} requested, the clip has {} frames", base_name(clip.path),
                                                plan.last, info.frames));
    }
    if (plan.audio && (plan.track >= kSmkTracks || !info.tracks[plan.track].present)) {
        return failure("no-audio", std::format("{}: no audio track {}", base_name(clip.path), plan.track));
    }
    const fs::path out_dir{std::string{args.value("--out")}};
    const std::string sources[] = {clip.path};
    if (auto bad = check_out_dir(out_dir, sources)) {
        return *bad;
    }
    const std::string stem = stem_of(clip.path);
    const std::string audio_name = std::format("{}_track{}.wav", stem, plan.track);
    Sink sink{.dir = out_dir, .force = args.has("--force"), .dry_run = args.has("--dry-run"), .written = {}};
    std::vector<fs::path> names;
    if (plan.frames) {
        for (std::uint64_t f = plan.first; f <= plan.last; f += plan.every) {
            names.push_back(frame_name(stem, static_cast<std::uint32_t>(f)));
        }
    }
    if (plan.audio) {
        names.emplace_back(audio_name);
    }
    if (!sink.force) {
        for (const fs::path& n : names) {
            std::error_code ec;
            if (fs::exists(out_dir / n, ec)) {
                return failure("output-exists",
                               std::format("{} already exists; use --force to overwrite or choose another --out "
                                           "folder {}",
                                           (out_dir / n).generic_string(), usage));
            }
        }
    }
    std::vector<std::uint8_t> pcm;
    if (sink.dry_run) {
        for (const fs::path& n : names) {
            (void)sink.write(n, {});
        }
        return export_result(sink, base_name(clip.path), info);
    }
    // Frames depend on the previous ones: decode in order up to the last wanted one (all of them for audio).
    const std::uint64_t stop = plan.audio ? info.frames - 1 : plan.last;
    for (std::uint64_t f = 0; f <= stop; ++f) {
        auto frame = d->decode_next();
        if (!frame) {
            return from_smk_error(frame.error());
        }
        if (plan.audio) {
            pcm.insert(pcm.end(), frame->audio[plan.track].begin(), frame->audio[plan.track].end());
        }
        if (plan.frames && f >= plan.first && f <= plan.last && (f - plan.first) % plan.every == 0) {
            const auto rgba = frame_rgba(*frame);
            const auto png = encode_png_rgba(info.width, info.height, rgba);
            if (auto bad = sink.write(frame_name(stem, static_cast<std::uint32_t>(f)), png)) {
                return *bad;
            }
        }
    }
    if (plan.audio) {
        const SmkTrack& t = info.tracks[plan.track];
        const auto wav = wav_file(pcm, t.rate, t.channels());
        if (auto bad = sink.write(audio_name, wav)) {
            return *bad;
        }
    }
    return export_result(sink, base_name(clip.path), info);
}

// The `video frame` command.
CommandResult run_video_frame(const CommandContext& ctx) {
    static constexpr OptionSpec kOptions[] = {{"--out", true}, {"--force", false}, {"--dry-run", false}};
    constexpr std::string_view kUsage = "(usage: openmoo2-tool video frame FILE N --out DIR [--force] [--dry-run])";
    Args args;
    if (const std::string err = parse_args(ctx.args, kOptions, args); !err.empty()) {
        return usage_error(err + " " + std::string{kUsage});
    }
    if (args.positional.size() != 2) {
        return usage_error(std::format("expected FILE and N {}", kUsage));
    }
    if (!args.has("--out")) {
        return usage_error(std::format("--out DIR is required {}", kUsage));
    }
    std::uint64_t n = 0;
    if (!parse_uint(args.positional[1], 0xFFFFFFFFULL, n)) {
        return usage_error(std::format("N '{}' is not a number", args.positional[1]));
    }
    auto clip = read_clip(args.positional[0]);
    if (!clip) {
        return clip.error();
    }
    return do_export(*clip, args, {.first = n, .last = n, .every = 1, .frames = true, .audio = false, .track = 0},
                     kUsage);
}

// The `video export` command.
CommandResult run_video_export(const CommandContext& ctx) {
    static constexpr OptionSpec kOptions[] = {{"--out", true},        {"--from", true},   {"--to", true},
                                              {"--every", true},      {"--audio", false}, {"--track", true},
                                              {"--no-frames", false}, {"--force", false}, {"--dry-run", false}};
    constexpr std::string_view kUsage =
        "(usage: openmoo2-tool video export FILE --out DIR [--from N] [--to N] [--every K] [--no-frames] [--audio] "
        "[--track T] [--force] [--dry-run])";
    Args args;
    if (const std::string err = parse_args(ctx.args, kOptions, args); !err.empty()) {
        return usage_error(err + " " + std::string{kUsage});
    }
    if (args.positional.size() != 1) {
        return usage_error(std::format("expected exactly one FILE {}", kUsage));
    }
    if (!args.has("--out")) {
        return usage_error(std::format("--out DIR is required {}", kUsage));
    }
    ExportPlan plan{.first = 0,
                    .last = 0xFFFFFFFFULL,
                    .every = 1,
                    .frames = !args.has("--no-frames"),
                    .audio = args.has("--audio"),
                    .track = 0};
    if (!plan.frames && !plan.audio) {
        return usage_error("--no-frames without --audio exports nothing");
    }
    for (const auto& [name, field] : {std::pair<std::string_view, std::uint64_t*>{"--from", &plan.first},
                                      {"--to", &plan.last},
                                      {"--every", &plan.every},
                                      {"--track", &plan.track}}) {
        if (args.has(name) && !parse_uint(args.value(name), 0xFFFFFFFFULL, *field)) {
            return usage_error(std::format("{} '{}' is not a number", name, args.value(name)));
        }
    }
    if (plan.every == 0) {
        return usage_error("--every must be at least 1");
    }
    auto clip = read_clip(args.positional[0]);
    if (!clip) {
        return clip.error();
    }
    if (!args.has("--to")) {
        auto d = SmkDecoder::open(clip->bytes, base_name(clip->path));
        if (!d) {
            return from_smk_error(d.error());
        }
        // a --from behind the clip is a frame that does not exist (bad-index), not a range given the wrong way round
        plan.last = std::max<std::uint64_t>(d->info().frames - 1, plan.first);
    }
    if (plan.first > plan.last) {
        return usage_error(std::format("--from {} is after --to {}", plan.first, plan.last));
    }
    return do_export(*clip, args, plan, kUsage);
}

}  // namespace

// Adds the video commands.
void register_video_commands(Tool& tool) {
    tool.add({.area = "video",
              .action = "info",
              .summary = "header of a Smacker video clip (size, frames, frame rate, audio tracks)",
              .usage = "FILE",
              .examples = "  openmoo2-tool video info INTRO.LBX\n  openmoo2-tool --json video info INTRO.LBX\n"
                          "The intro and ending clips are Smacker 2 files with the extension .LBX.\n",
              .run = run_video_info});
    tool.add({.area = "video",
              .action = "frame",
              .summary = "write one frame of a clip as a PNG file",
              .usage = "FILE N --out DIR [--force] [--dry-run]",
              .examples = "  openmoo2-tool video frame INTRO.LBX 100 --out out/intro\n"
                          "Writes <NAME>_<frame:05>.png (8-bit RGBA with the palette of that frame). Frames build on\n"
                          "the previous ones, so the clip is decoded from the start up to frame N.\n" +
                          std::string{kGameData},
              .run = run_video_frame});
    tool.add(
        {.area = "video",
         .action = "export",
         .summary = "write frames (PNG) and the audio (WAV) of a clip",
         .usage = "FILE --out DIR [--from N] [--to N] [--every K] [--no-frames] [--audio] [--track T] [--force] "
                  "[--dry-run]",
         .examples = "  openmoo2-tool video export LOSERFIN.LBX --out out/loser --every 13\n"
                     "  openmoo2-tool video export INTRO.LBX --out out/intro --no-frames --audio\n"
                     "  openmoo2-tool video export AMEBAFIN.LBX --out out/ameba --from 10 --to 20 --dry-run\n"
                     "Frames are named <NAME>_<frame:05>.png (default: every frame; --every K keeps every K-th),\n"
                     "the audio <NAME>_track<T>.wav (8-bit PCM, unsigned; track 0 is the only one in the game's\n"
                     "clips). A full clip is many large files (stored PNG): use --every or a range. Existing files\n"
                     "are an error unless --force.\n" +
                     std::string{kGameData},
         .run = run_video_export});
}

}  // namespace openmoo2::cli
