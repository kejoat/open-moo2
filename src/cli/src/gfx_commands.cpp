#include "openmoo2/cli/gfx_commands.hpp"

#include <algorithm>
#include <charconv>
#include <filesystem>
#include <format>
#include <fstream>
#include <map>
#include <optional>

#include "openmoo2/cli/png.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/formats/font.hpp"
#include "openmoo2/formats/lbx.hpp"
#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/formats/picture.hpp"

namespace openmoo2::cli {
namespace {

namespace fs = std::filesystem;
using namespace formats;

constexpr std::size_t kMaxTextLength = 4096;
constexpr const char* kGameData =
    "The exported files are game data: never commit or publish them. The tool writes only into --out\n"
    "(never the folder of the source files) and never modifies its input.\n";

CommandResult usage_error(std::string message) {
    return {.code = ExitCode::usage, .error_code = "usage", .message = std::move(message)};
}

CommandResult failure(std::string code, std::string message) {
    return {.code = ExitCode::failure, .error_code = std::move(code), .message = std::move(message)};
}

CommandResult from_gfx_error(const GfxError& e) {
    return failure(std::string{to_string(e.code)}, e.message);
}

// ---- argument parsing -------------------------------------------------------------------------------------------

struct OptionSpec {
    std::string_view name;
    bool takes_value;
};

struct Args {
    std::vector<std::string_view> positional;
    std::map<std::string, std::vector<std::string>, std::less<>> options;  // flags: one empty value per occurrence

    [[nodiscard]] bool has(std::string_view name) const { return options.contains(name); }
    [[nodiscard]] std::string_view value(std::string_view name) const {
        const auto it = options.find(name);
        return it == options.end() ? std::string_view{} : std::string_view{it->second.back()};
    }
    [[nodiscard]] const std::vector<std::string>& all(std::string_view name) const {
        static const std::vector<std::string> none;
        const auto it = options.find(name);
        return it == options.end() ? none : it->second;
    }
};

// Returns an error text or an empty string.
std::string parse_args(std::span<const std::string_view> in, std::span<const OptionSpec> specs, Args& out) {
    for (std::size_t i = 0; i < in.size(); ++i) {
        const std::string_view a = in[i];
        if (!a.starts_with("--")) {
            out.positional.push_back(a);
            continue;
        }
        const auto eq = a.find('=');
        const std::string_view name = a.substr(0, eq);
        const auto spec = std::ranges::find_if(specs, [&](const OptionSpec& s) { return s.name == name; });
        if (spec == specs.end()) {
            return std::format("unknown option '{}'", name);
        }
        if (!spec->takes_value) {
            if (eq != std::string_view::npos) {
                return std::format("option {} takes no value", name);
            }
            out.options[std::string{name}].emplace_back();
            continue;
        }
        std::string_view value;
        if (eq != std::string_view::npos) {
            value = a.substr(eq + 1);
        } else if (i + 1 < in.size()) {
            value = in[++i];
        } else {
            return std::format("option {} needs a value", name);
        }
        if (value.empty()) {
            return std::format("option {} needs a non-empty value", name);
        }
        out.options[std::string{name}].emplace_back(value);
    }
    return {};
}

bool parse_uint(std::string_view s, std::uint64_t max, std::uint64_t& out) {
    std::uint64_t v = 0;
    const auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), v);
    if (ec != std::errc{} || end != s.data() + s.size() || v > max) {
        return false;
    }
    out = v;
    return true;
}

// ---- files ------------------------------------------------------------------------------------------------------

struct Loaded {
    LbxArchive archive;
    std::string path;
};

Expected<Loaded, CommandResult> load_archive(std::string_view path) {
    std::error_code ec;
    if (!fs::is_regular_file(fs::path(std::string{path}), ec)) {
        return Unexpected{failure("file-not-found", std::format("{}: no such file", path))};
    }
    auto file = read_lbx_file(fs::path(std::string{path}));
    if (!file) {
        return Unexpected{failure(std::string{to_string(file.error().code)}, file.error().message)};
    }
    if (file->kind != LbxFileKind::archive) {
        return Unexpected{failure("not-an-archive", std::format("{}: a video, not an LBX archive", path))};
    }
    return Loaded{std::move(file->archive), std::string{path}};
}

std::string base_name(std::string_view path) {
    return fs::path(std::string{path}).filename().generic_string();
}
std::string stem_of(std::string_view path) {
    return fs::path(std::string{path}).stem().generic_string();
}

// "FILE:N" -> path and number (the last colon separates, so drive letters are fine).
bool split_spec(std::string_view spec, std::string& path, std::uint64_t& n) {
    const auto colon = spec.rfind(':');
    if (colon == std::string_view::npos || colon == 0) {
        return false;
    }
    path = std::string{spec.substr(0, colon)};
    return parse_uint(spec.substr(colon + 1), 65535, n);
}

// A palette of a font archive, given as "FONTFILE:N" (palette N = archive entry N + 1).
struct PaletteSource {
    Vga6Palette colours{};
    std::array<BlendColour, kFontBlendCount> blends{};
    std::string file;  // path of the font archive
};

Expected<PaletteSource, CommandResult> load_palette_source(std::string_view spec) {
    std::string path;
    std::uint64_t n = 0;
    if (!split_spec(spec, path, n)) {
        return Unexpected{usage_error(std::format("'{}' is not FONTFILE:N (e.g. FONTS.LBX:5)", spec))};
    }
    auto archive = load_archive(path);
    if (!archive) {
        return Unexpected{archive.error()};
    }
    const auto& entries = archive->archive.entries;
    if (n + 1 >= entries.size()) {
        return Unexpected{failure("bad-index", std::format("{}: palette {} requested, the archive has {} palettes",
                                                           path, n, entries.empty() ? 0 : entries.size() - 1))};
    }
    auto entry = parse_palette_entry(entries[n + 1], std::format("{}:{}", base_name(path), n + 1));
    if (!entry) {
        return Unexpected{from_gfx_error(entry.error())};
    }
    PaletteSource out;
    out.colours = entry->colours;
    out.file = path;
    if (auto fonts = parse_font_file(entries[0], std::format("{}:0", base_name(path)))) {
        out.blends = fonts->blends;
    }
    return out;
}

Vga6Palette grey_ramp() {
    Vga6Palette p{};
    for (std::size_t i = 0; i < p.size(); ++i) {
        const auto v = static_cast<std::uint8_t>(i >> 2);
        p[i] = {v, v, v};
    }
    return p;
}

// The output goes into a folder that is not the one holding a source file (the exports are game data).
std::optional<CommandResult> check_out_dir(const fs::path& out, std::span<const std::string> sources) {
    std::error_code ec;
    for (const std::string& s : sources) {
        const fs::path parent = fs::absolute(fs::path(s), ec).parent_path();
        if (fs::exists(out, ec) && fs::exists(parent, ec) && fs::equivalent(out, parent, ec)) {
            return failure("output-in-source-folder",
                           std::format("{}: the output folder is the folder of the source file {}; choose another "
                                       "--out folder (the exports are game data and must not mix with the game files)",
                                       out.generic_string(), s));
        }
    }
    return std::nullopt;
}

// Writes (or, with dry_run, only lists) PNG files; names are checked for existing files before anything is written.
struct Writer {
    fs::path dir;
    bool force = false;
    bool dry_run = false;
    std::vector<std::pair<std::string, std::size_t>> written;  // path, bytes

    [[nodiscard]] std::optional<CommandResult> precheck(const std::vector<fs::path>& names) const {
        if (force) {
            return std::nullopt;
        }
        for (const fs::path& n : names) {
            std::error_code ec;
            if (fs::exists(dir / n, ec)) {
                return failure("output-exists", std::format("{} already exists; use --force to overwrite or choose "
                                                            "another --out folder",
                                                            (dir / n).generic_string()));
            }
        }
        return std::nullopt;
    }

    std::optional<CommandResult> write(const fs::path& name, std::uint32_t w, std::uint32_t h,
                                       std::span<const std::uint8_t> rgba) {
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
        const std::vector<std::uint8_t> png = encode_png_rgba(w, h, rgba);
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        out.write(reinterpret_cast<const char*>(png.data()),  // NOLINT(cppcoreguidelines-pro-type-reinterpret-cast)
                  static_cast<std::streamsize>(png.size()));
        out.close();
        if (!out) {
            return failure("io", std::format("cannot write {} ({} bytes)", path.generic_string(), png.size()));
        }
        OPENMOO2_LOG_DEBUG("cli", "wrote {} ({} bytes)", path.generic_string(), png.size());
        written.emplace_back(path.generic_string(), png.size());
        return std::nullopt;
    }
};

CommandResult export_result(const Writer& w, std::string_view what, std::string_view source) {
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

// ---- colours ----------------------------------------------------------------------------------------------------

std::array<std::uint8_t, 4> rgba_of(const Vga6& c, std::uint8_t alpha = 255) {
    return {expand_6bit(c.r), expand_6bit(c.g), expand_6bit(c.b), alpha};
}

// RGBA of a decoded frame; transparent where nothing is drawn. Blend pixels of translucent pictures become the blend
// colour with its percentage as alpha.
std::vector<std::uint8_t> frame_rgba(const Picture& pic, const Frame& f, const Vga6Palette& pal,
                                     const std::array<BlendColour, kFontBlendCount>& blends) {
    std::vector<std::uint8_t> out(f.pixels.size() * 4, 0);
    for (std::size_t i = 0; i < f.pixels.size(); ++i) {
        if (f.mask[i] == 0) {
            continue;
        }
        const std::uint8_t v = f.pixels[i];
        std::array<std::uint8_t, 4> px{};
        if (pic.translucent() && v >= kBlendFirst) {
            const BlendColour& b = blends[v - kBlendFirst];
            const Vga6 c{std::min<std::uint8_t>(b.r, 63), std::min<std::uint8_t>(b.g, 63),
                         std::min<std::uint8_t>(b.b, 63)};
            px = rgba_of(c, static_cast<std::uint8_t>(std::min(255, b.percent * 255 / 100)));
        } else {
            px = rgba_of(pal[v]);
        }
        std::ranges::copy(px, out.begin() + static_cast<std::ptrdiff_t>(4 * i));
    }
    return out;
}

// ---- image ------------------------------------------------------------------------------------------------------

std::string palette_text(const Picture& p) {
    return p.palette ? std::format("{}+{}", p.palette->start, p.palette->colours.size()) : std::string{};
}

std::string picture_json(std::size_t index, const Picture& p) {
    const std::string part =
        p.palette ? std::format("{{\"start\": {}, \"count\": {}}}", p.palette->start, p.palette->colours.size())
                  : std::string{"null"};
    return std::format(
        "{{\"index\": {}, \"width\": {}, \"height\": {}, \"frames\": {}, \"loop_frame\": {}, \"key_interval\": {}, "
        "\"flags\": {}, \"coding\": \"{}\", \"complete_frames\": {}, \"translucent\": {}, \"palette_part\": {}}}",
        index, p.width, p.height, p.frame_count, p.loop_frame, p.key_interval, p.flags, to_string(p.coding()),
        p.complete_frames() ? "true" : "false", p.translucent() ? "true" : "false", part);
}

std::string picture_line(std::size_t index, const Picture& p) {
    std::string line =
        std::format("  {:4d}  {}x{}  frames {}  loop {}  key {}  flags 0x{:02X}  {}", index, p.width, p.height,
                    p.frame_count, p.loop_frame, p.key_interval, p.flags, to_string(p.coding()));
    if (p.complete_frames()) {
        line += "  complete-frames";
    }
    if (p.translucent()) {
        line += "  translucent";
    }
    if (p.palette) {
        line += "  palette " + palette_text(p);
    }
    return line + "\n";
}

CommandResult run_image_info(const CommandContext& ctx) {
    constexpr std::string_view kUsage = "(usage: openmoo2-tool image info FILE [ENTRY])";
    Args args;
    if (const std::string err = parse_args(ctx.args, {}, args); !err.empty()) {
        return usage_error(err + " " + std::string{kUsage});
    }
    if (args.positional.empty() || args.positional.size() > 2) {
        return usage_error(std::format("expected FILE and an optional ENTRY {}", kUsage));
    }
    std::uint64_t only = 0;
    const bool single = args.positional.size() == 2;
    if (single && !parse_uint(args.positional[1], 65535, only)) {
        return usage_error(std::format("ENTRY '{}' is not a number", args.positional[1]));
    }
    const auto loaded = load_archive(args.positional[0]);
    if (!loaded) {
        return loaded.error();
    }
    const auto& entries = loaded->archive.entries;
    const std::string name = base_name(loaded->path);
    if (single && only >= entries.size()) {
        return failure("bad-index",
                       std::format("{}: entry {} requested, the archive has {} entries", name, only, entries.size()));
    }
    CommandResult r;
    std::string json;
    std::size_t listed = 0;
    for (std::size_t i = single ? only : 0; i < (single ? only + 1 : entries.size()); ++i) {
        const EntryType type = guess_entry_type(entries[i]);
        if (!single && type != EntryType::image && type != EntryType::image_anim) {
            continue;
        }
        const auto pic = parse_picture(entries[i], std::format("{}:{}", name, i));
        if (!pic) {
            if (single) {
                return from_gfx_error(pic.error());
            }
            r.text += std::format("  {:4d}  not a picture ({})\n", i, pic.error().message);
            continue;
        }
        r.text += picture_line(i, *pic);
        json += (json.empty() ? "" : ", ") + picture_json(i, *pic);
        ++listed;
    }
    r.data = {{"file", name}, {"entries", std::to_string(entries.size())}, {"pictures", std::to_string(listed)}};
    r.json_data = std::format("{{\"file\": {}, \"entry_count\": {}, \"pictures\": [{}]}}", json_quote(name),
                              entries.size(), json);
    return r;
}

Expected<PalettePart, CommandResult> load_part_source(std::string_view spec, std::string& file) {
    std::uint64_t n = 0;
    if (!split_spec(spec, file, n)) {
        return Unexpected{usage_error(std::format("'{}' is not LBXFILE:ENTRY (e.g. MAINMENU.LBX:1)", spec))};
    }
    auto archive = load_archive(file);
    if (!archive) {
        return Unexpected{archive.error()};
    }
    if (n >= archive->archive.entries.size()) {
        return Unexpected{failure("bad-index", std::format("{}: entry {} requested, the archive has {} entries", file,
                                                           n, archive->archive.entries.size()))};
    }
    auto pic = parse_picture(archive->archive.entries[n], std::format("{}:{}", base_name(file), n));
    if (!pic) {
        return Unexpected{from_gfx_error(pic.error())};
    }
    if (!pic->palette) {
        return Unexpected{failure("no-palette-part", std::format("{}:{} has no palette part", file, n))};
    }
    return *pic->palette;
}

CommandResult run_image_export(const CommandContext& ctx) {
    static constexpr OptionSpec kOptions[] = {{"--out", true},     {"--frame", true},        {"--frames", false},
                                              {"--palette", true}, {"--with-palette", true}, {"--force", false},
                                              {"--dry-run", false}};
    constexpr std::string_view kUsage =
        "(usage: openmoo2-tool image export FILE ENTRY --out DIR [--frame N | --frames] [--palette FONTFILE:N] "
        "[--with-palette LBXFILE:ENTRY]... [--force] [--dry-run])";
    Args args;
    if (const std::string err = parse_args(ctx.args, kOptions, args); !err.empty()) {
        return usage_error(err + " " + std::string{kUsage});
    }
    if (args.positional.size() != 2) {
        return usage_error(std::format("expected FILE and ENTRY, got {} arguments {}", args.positional.size(), kUsage));
    }
    if (!args.has("--out")) {
        return usage_error(std::format("--out DIR is required {}", kUsage));
    }
    if (args.has("--frame") && args.has("--frames")) {
        return usage_error("--frame and --frames exclude each other");
    }
    std::uint64_t entry_no = 0;
    if (!parse_uint(args.positional[1], 65535, entry_no)) {
        return usage_error(std::format("ENTRY '{}' is not a number", args.positional[1]));
    }
    std::uint64_t frame_no = 0;
    if (args.has("--frame") && !parse_uint(args.value("--frame"), 65535, frame_no)) {
        return usage_error(std::format("--frame '{}' is not a number", args.value("--frame")));
    }
    const std::string path{args.positional[0]};
    const auto loaded = load_archive(path);
    if (!loaded) {
        return loaded.error();
    }
    const auto& entries = loaded->archive.entries;
    const std::string name = std::format("{}:{}", base_name(path), entry_no);
    if (entry_no >= entries.size()) {
        return failure("bad-index", std::format("{}: entry {} requested, the archive has {} entries", base_name(path),
                                                entry_no, entries.size()));
    }
    const std::vector<std::uint8_t>& entry = entries[entry_no];
    const auto pic = parse_picture(entry, name);
    if (!pic) {
        return from_gfx_error(pic.error());
    }
    if (args.has("--frame") && frame_no >= pic->frame_count) {
        return failure("bad-index", std::format("{}: frame {} requested, the picture has {} frames", name, frame_no,
                                                pic->frame_count));
    }

    // Palette: base (font archive palette or a grey ramp), then the parts of the --with-palette pictures, then the
    // own part.
    std::vector<std::string> sources{path};
    Vga6Palette base = grey_ramp();
    std::array<BlendColour, kFontBlendCount> blends{};
    blends[0] = {50, 0, 0, 0};
    if (args.has("--palette")) {
        auto src = load_palette_source(args.value("--palette"));
        if (!src) {
            return src.error();
        }
        base = src->colours;
        blends = src->blends;
        sources.push_back(src->file);
    }
    std::vector<PalettePart> parts;
    for (const std::string& spec : args.all("--with-palette")) {
        std::string file;
        auto part = load_part_source(spec, file);
        if (!part) {
            return part.error();
        }
        parts.push_back(std::move(*part));
        sources.push_back(file);
    }
    if (pic->palette) {
        parts.push_back(*pic->palette);
    }
    std::vector<const PalettePart*> part_ptrs;
    for (const PalettePart& p : parts) {
        part_ptrs.push_back(&p);
    }
    const Vga6Palette pal = compose_palette(base, part_ptrs);

    const fs::path out_dir{std::string{args.value("--out")}};
    if (auto bad = check_out_dir(out_dir, sources)) {
        return *bad;
    }
    Writer writer{.dir = out_dir, .force = args.has("--force"), .dry_run = args.has("--dry-run"), .written = {}};
    const bool all = args.has("--frames");
    const std::size_t first = all ? 0 : frame_no;
    const std::size_t last = all ? pic->frame_count : frame_no + 1;
    const auto file_name = [&](std::size_t f) {
        return fs::path(std::format("{}_{:04d}_{:03d}.png", stem_of(path), entry_no, f));
    };
    std::vector<fs::path> names;
    for (std::size_t f = first; f < last; ++f) {
        names.push_back(file_name(f));
    }
    if (auto bad = writer.precheck(names)) {
        return *bad;
    }
    std::optional<CommandResult> write_error;
    const auto emit = [&](std::size_t f, const Frame& frame) {
        if (!write_error && f >= first && f < last) {
            write_error = writer.write(file_name(f), pic->width, pic->height, frame_rgba(*pic, frame, pal, blends));
        }
    };
    if (all) {
        const auto done = for_each_frame(entry, *pic, emit, name);
        if (!done) {
            return from_gfx_error(done.error());
        }
    } else {
        const auto frame = decode_frame(entry, *pic, frame_no, name);
        if (!frame) {
            return from_gfx_error(frame.error());
        }
        emit(frame_no, *frame);
    }
    if (write_error) {
        return *write_error;
    }
    CommandResult r = export_result(writer, std::format("picture entry {}", entry_no), path);
    r.data.emplace_back("entry", std::to_string(entry_no));
    r.data.emplace_back("size", std::format("{}x{}", pic->width, pic->height));
    return r;
}

// ---- palette ----------------------------------------------------------------------------------------------------

CommandResult run_palette_export(const CommandContext& ctx) {
    static constexpr OptionSpec kOptions[] = {
        {"--out", true}, {"--palette", true}, {"--force", false}, {"--dry-run", false}};
    constexpr std::string_view kUsage =
        "(usage: openmoo2-tool palette export FONTFILE --out DIR [--palette N] [--force] [--dry-run])";
    Args args;
    if (const std::string err = parse_args(ctx.args, kOptions, args); !err.empty()) {
        return usage_error(err + " " + std::string{kUsage});
    }
    if (args.positional.size() != 1) {
        return usage_error(std::format("expected exactly one FONTFILE, got {} {}", args.positional.size(), kUsage));
    }
    if (!args.has("--out")) {
        return usage_error(std::format("--out DIR is required {}", kUsage));
    }
    std::uint64_t only = 0;
    if (args.has("--palette") && !parse_uint(args.value("--palette"), 65535, only)) {
        return usage_error(std::format("--palette '{}' is not a number", args.value("--palette")));
    }
    const std::string path{args.positional[0]};
    const auto loaded = load_archive(path);
    if (!loaded) {
        return loaded.error();
    }
    const auto& entries = loaded->archive.entries;
    if (entries.size() < 2) {
        return failure("no-palettes", std::format("{}: {} entries, a font archive has the fonts in entry 0 and "
                                                  "palettes after it",
                                                  base_name(path), entries.size()));
    }
    if (args.has("--palette") && only + 1 >= entries.size()) {
        return failure("bad-index", std::format("{}: palette {} requested, the archive has {} palettes",
                                                base_name(path), only, entries.size() - 1));
    }
    const fs::path out_dir{std::string{args.value("--out")}};
    const std::string sources[] = {path};
    if (auto bad = check_out_dir(out_dir, sources)) {
        return *bad;
    }
    Writer writer{.dir = out_dir, .force = args.has("--force"), .dry_run = args.has("--dry-run"), .written = {}};
    const std::size_t from = args.has("--palette") ? only : 0;
    const std::size_t to = args.has("--palette") ? only + 1 : entries.size() - 1;
    std::vector<fs::path> names;
    for (std::size_t n = from; n < to; ++n) {
        names.emplace_back(std::format("{}_palette{:02d}.png", stem_of(path), n));
        names.emplace_back(std::format("{}_cursors{:02d}.png", stem_of(path), n));
    }
    if (auto bad = writer.precheck(names)) {
        return *bad;
    }
    for (std::size_t n = from; n < to; ++n) {
        const auto pe = parse_palette_entry(entries[n + 1], std::format("{}:{}", base_name(path), n + 1));
        if (!pe) {
            return from_gfx_error(pe.error());
        }
        constexpr std::size_t kCell = 8;
        constexpr std::size_t kSide = 16 * kCell;
        std::vector<std::uint8_t> swatch(kSide * kSide * 4);
        for (std::size_t y = 0; y < kSide; ++y) {
            for (std::size_t x = 0; x < kSide; ++x) {
                const auto px = rgba_of(pe->colours[(y / kCell) * 16 + x / kCell]);
                std::ranges::copy(px, swatch.begin() + static_cast<std::ptrdiff_t>(4 * (y * kSide + x)));
            }
        }
        std::vector<std::uint8_t> cursors(kCursorSize * kCursorCount * kCursorSize * 4, 0);
        for (std::size_t c = 0; c < kCursorCount; ++c) {
            for (std::size_t y = 0; y < kCursorSize; ++y) {
                for (std::size_t x = 0; x < kCursorSize; ++x) {
                    const std::uint8_t v = pe->cursors[c][y * kCursorSize + x];
                    if (v != 0) {
                        const auto px = rgba_of(pe->colours[v]);
                        const std::size_t at = (y * kCursorCount * kCursorSize + c * kCursorSize + x) * 4;
                        std::ranges::copy(px, cursors.begin() + static_cast<std::ptrdiff_t>(at));
                    }
                }
            }
        }
        if (auto bad = writer.write(names[2 * (n - from)], kSide, kSide, swatch)) {
            return *bad;
        }
        if (auto bad = writer.write(names[2 * (n - from) + 1], kCursorSize * kCursorCount, kCursorSize, cursors)) {
            return *bad;
        }
    }
    CommandResult r = export_result(writer, "palettes and cursors", path);
    r.data.emplace_back("palettes", std::to_string(to - from));
    return r;
}

// ---- font -------------------------------------------------------------------------------------------------------

Expected<FontFile, CommandResult> load_fonts(const Loaded& loaded) {
    if (loaded.archive.entries.empty()) {
        return Unexpected{failure("no-fonts", std::format("{}: the archive has no entries", base_name(loaded.path)))};
    }
    auto ff = parse_font_file(loaded.archive.entries[0], std::format("{}:0", base_name(loaded.path)));
    if (!ff) {
        return Unexpected{from_gfx_error(ff.error())};
    }
    return std::move(*ff);
}

CommandResult run_font_info(const CommandContext& ctx) {
    Args args;
    const std::string err = parse_args(ctx.args, {}, args);
    if (!err.empty() || args.positional.size() != 1) {
        return usage_error((err.empty() ? std::string{"expected exactly one FONTFILE"} : err) +
                           " (usage: openmoo2-tool font info FONTFILE)");
    }
    const auto loaded = load_archive(args.positional[0]);
    if (!loaded) {
        return loaded.error();
    }
    const auto ff = load_fonts(*loaded);
    if (!ff) {
        return ff.error();
    }
    CommandResult r;
    std::string fonts_json;
    r.text = "  font  height  hspace  vspace  glyphs  max-width\n";
    for (std::size_t f = 0; f < kFontCount; ++f) {
        const Font& fo = ff->fonts[f];
        const auto glyphs = static_cast<std::size_t>(std::ranges::count_if(fo.widths, [](auto w) { return w > 0; }));
        const unsigned max_width = *std::ranges::max_element(fo.widths);
        r.text += std::format("  {:4d}  {:6d}  {:6d}  {:6d}  {:6d}  {:9d}\n", f, fo.height, fo.hspace, fo.vspace,
                              glyphs, max_width);
        fonts_json += std::format(
            "{}{{\"index\": {}, \"height\": {}, \"horizontal_spacing\": {}, \"vertical_spacing\": {}, \"glyphs\": {}, "
            "\"max_width\": {}}}",
            f == 0 ? "" : ", ", f, fo.height, fo.hspace, fo.vspace, glyphs, max_width);
    }
    std::string blends_json;
    for (std::size_t i = 0; i < kFontBlendCount; ++i) {
        const BlendColour& b = ff->blends[i];
        blends_json += std::format("{}{{\"percent\": {}, \"r\": {}, \"g\": {}, \"b\": {}}}", i == 0 ? "" : ", ",
                                   b.percent, b.r, b.g, b.b);
    }
    const std::size_t palettes = loaded->archive.count() > 0 ? loaded->archive.count() - 1 : 0;
    r.data = {{"file", base_name(loaded->path)},
              {"fonts", std::to_string(kFontCount)},
              {"palettes", std::to_string(palettes)}};
    r.json_data = std::format("{{\"file\": {}, \"palettes\": {}, \"fonts\": [{}], \"blend_colours\": [{}]}}",
                              json_quote(base_name(loaded->path)), palettes, fonts_json, blends_json);
    return r;
}

bool parse_colours(std::string_view text, std::array<std::uint8_t, kFontColourSlots>& out) {
    std::vector<std::uint64_t> v;
    while (!text.empty()) {
        const auto comma = text.find(',');
        std::uint64_t n = 0;
        if (!parse_uint(text.substr(0, comma), 255, n)) {
            return false;
        }
        v.push_back(n);
        text = comma == std::string_view::npos ? std::string_view{} : text.substr(comma + 1);
    }
    if (v.empty() || v.size() > kFontColourSlots) {
        return false;
    }
    for (std::size_t i = 0; i < kFontColourSlots; ++i) {
        out[i] = static_cast<std::uint8_t>(v[std::min(i, v.size() - 1)]);  // fewer than 8: the last one repeats
    }
    return true;
}

struct Image {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::vector<std::uint8_t> rgba;
};

Expected<Image, CommandResult> render_sheet(const FontFile& ff, std::size_t font, const Vga6Palette& pal,
                                            const std::array<std::uint8_t, kFontColourSlots>& colours,
                                            std::string_view name) {
    const Font& fo = ff.fonts[font];
    const std::size_t cw = *std::ranges::max_element(fo.widths) + 2U;
    const std::size_t ch = static_cast<std::size_t>(fo.height) + 2;
    Image img{.width = static_cast<std::uint32_t>(cw * 16), .height = static_cast<std::uint32_t>(ch * 16), .rgba = {}};
    img.rgba.assign(std::size_t{img.width} * img.height * 4, 0);
    for (std::size_t code = 0; code < 256; ++code) {
        const auto g = decode_glyph(ff, font, code, name);
        if (!g) {
            return Unexpected{from_gfx_error(g.error())};
        }
        const std::size_t gx = (code % 16) * cw + 1;
        const std::size_t gy = (code / 16) * ch + 1;
        for (std::size_t y = 0; y < g->rows.size(); ++y) {
            for (std::size_t x = 0; x < g->rows[y].size(); ++x) {
                const std::uint8_t v = g->rows[y][x];
                if (v != 0 && gx + x < img.width && gy + y < img.height) {
                    const auto px = rgba_of(pal[colours[(v - 1U) & 7U]]);
                    std::ranges::copy(
                        px, img.rgba.begin() + static_cast<std::ptrdiff_t>(4 * ((gy + y) * img.width + gx + x)));
                }
            }
        }
    }
    return img;
}

Expected<Image, CommandResult> render_string(const FontFile& ff, std::size_t font, std::string_view text,
                                             const Vga6Palette& pal,
                                             const std::array<std::uint8_t, kFontColourSlots>& colours, unsigned style,
                                             std::uint8_t outline, std::string_view name) {
    const std::span<const std::uint8_t> bytes(reinterpret_cast<const std::uint8_t*>(text.data()),  // NOLINT
                                              text.size());
    const auto rendered = render_styled(ff, font, bytes, colours, style, outline, name);
    if (!rendered) {
        return Unexpected{from_gfx_error(rendered.error())};
    }
    std::int32_t x0 = 0;
    std::int32_t y0 = 0;
    auto x1 = static_cast<std::int32_t>(rendered->advance);
    auto y1 = static_cast<std::int32_t>(rendered->height);
    for (const TextPixel& p : rendered->pixels) {
        x0 = std::min(x0, p.x);
        y0 = std::min(y0, p.y);
        x1 = std::max(x1, p.x + 1);
        y1 = std::max(y1, p.y + 1);
    }
    Image img{.width = static_cast<std::uint32_t>(std::max(x1 - x0, 1)),
              .height = static_cast<std::uint32_t>(std::max(y1 - y0, 1)),
              .rgba = {}};
    img.rgba.assign(std::size_t{img.width} * img.height * 4, 0);
    for (const TextPixel& p : rendered->pixels) {
        const auto px = rgba_of(pal[p.colour]);
        const std::size_t at =
            (static_cast<std::size_t>(p.y - y0) * img.width + static_cast<std::size_t>(p.x - x0)) * 4;
        std::ranges::copy(px, img.rgba.begin() + static_cast<std::ptrdiff_t>(at));
    }
    return img;
}

CommandResult run_font_render(const CommandContext& ctx) {
    static constexpr OptionSpec kOptions[] = {
        {"--out", true},     {"--font", true},  {"--text", true},    {"--sheet", false}, {"--palette", true},
        {"--colours", true}, {"--style", true}, {"--outline", true}, {"--force", false}, {"--dry-run", false}};
    constexpr std::string_view kUsage =
        "(usage: openmoo2-tool font render FONTFILE --font N (--text TEXT | --sheet) --out DIR [--palette FONTFILE:N] "
        "[--colours C1[,C2...]] [--style 0-5] [--outline C] [--force] [--dry-run])";
    Args args;
    if (const std::string err = parse_args(ctx.args, kOptions, args); !err.empty()) {
        return usage_error(err + " " + std::string{kUsage});
    }
    if (args.positional.size() != 1) {
        return usage_error(std::format("expected exactly one FONTFILE, got {} {}", args.positional.size(), kUsage));
    }
    if (!args.has("--out") || !args.has("--font") || args.has("--text") == args.has("--sheet")) {
        return usage_error(std::format("--out, --font and exactly one of --text / --sheet are required {}", kUsage));
    }
    std::uint64_t font_no = 0;
    if (!parse_uint(args.value("--font"), kFontCount - 1, font_no)) {
        return usage_error(std::format("--font '{}' must be 0..{}", args.value("--font"), kFontCount - 1));
    }
    std::uint64_t style = 0;
    std::uint64_t outline = 0;
    if ((args.has("--style") && !parse_uint(args.value("--style"), 5, style)) ||
        (args.has("--outline") && !parse_uint(args.value("--outline"), 255, outline))) {
        return usage_error("--style must be 0..5 and --outline 0..255");
    }
    // Default colour slots: a ramp from white downwards, so shaded fonts show their shading on a grey palette.
    std::array<std::uint8_t, kFontColourSlots> colours{};
    for (std::size_t i = 0; i < kFontColourSlots; ++i) {
        colours[i] = static_cast<std::uint8_t>(255 - 16 * i);
    }
    if (args.has("--colours") && !parse_colours(args.value("--colours"), colours)) {
        return usage_error(
            std::format("--colours '{}' must be 1 to 8 numbers 0..255 separated by commas", args.value("--colours")));
    }
    const std::string_view text_arg = args.value("--text");
    if (text_arg.size() > kMaxTextLength) {
        return usage_error(std::format("--text has {} bytes, at most {}", text_arg.size(), kMaxTextLength));
    }
    const std::string path{args.positional[0]};
    const auto loaded = load_archive(path);
    if (!loaded) {
        return loaded.error();
    }
    const auto ff = load_fonts(*loaded);
    if (!ff) {
        return ff.error();
    }
    std::vector<std::string> sources{path};
    Vga6Palette pal = grey_ramp();
    if (args.has("--palette")) {
        auto src = load_palette_source(args.value("--palette"));
        if (!src) {
            return src.error();
        }
        pal = src->colours;
        sources.push_back(src->file);
    }
    const fs::path out_dir{std::string{args.value("--out")}};
    if (auto bad = check_out_dir(out_dir, sources)) {
        return *bad;
    }
    Writer writer{.dir = out_dir, .force = args.has("--force"), .dry_run = args.has("--dry-run"), .written = {}};
    const std::string name = std::format("{}:0", base_name(path));
    const bool sheet = args.has("--sheet");
    const fs::path file_name = std::format("{}_font{}{}.png", stem_of(path), font_no, sheet ? "" : "_text");
    if (auto bad = writer.precheck({file_name})) {
        return *bad;
    }
    const auto image = sheet ? render_sheet(*ff, font_no, pal, colours, name)
                             : render_string(*ff, font_no, text_arg, pal, colours, static_cast<unsigned>(style),
                                             static_cast<std::uint8_t>(outline), name);
    if (!image) {
        return image.error();
    }
    if (auto bad = writer.write(file_name, image->width, image->height, image->rgba)) {
        return *bad;
    }
    CommandResult r = export_result(writer, sheet ? "glyph sheet" : "text", path);
    r.data.emplace_back("size", std::format("{}x{}", image->width, image->height));
    return r;
}

}  // namespace

void register_gfx_commands(Tool& tool) {
    tool.add({.area = "image",
              .action = "info",
              .summary = "headers of the picture entries of an LBX archive (size, frames, flags, palette part)",
              .usage = "FILE [ENTRY]",
              .examples = "  openmoo2-tool image info MAINMENU.LBX\n  openmoo2-tool --json image info MAINMENU.LBX 0\n"
                          "Without ENTRY every entry that looks like a picture is listed.\n",
              .run = run_image_info});
    tool.add(
        {.area = "image",
         .action = "export",
         .summary = "write a picture entry (one or all frames) as PNG files",
         .usage = "FILE ENTRY --out DIR [--frame N | --frames] [--palette FONTFILE:N] "
                  "[--with-palette LBXFILE:ENTRY]... [--force] [--dry-run]",
         .examples = "  openmoo2-tool image export MAINMENU.LBX 0 --out out/menu --palette FONTS.LBX:5 "
                     "--with-palette MAINMENU.LBX:1 --frame 49\n"
                     "  openmoo2-tool image export BUFFER0.LBX 161 --out out/star --frames --palette FONTS.LBX:0\n"
                     "Colours: the base palette is palette N of a font archive (palette N = entry N+1; default a grey\n"
                     "ramp), then the palette parts of the --with-palette pictures, then the picture's own part.\n"
                     "Files are named <NAME>_<entry>_<frame>.png; transparent pixels have alpha 0. Existing files\n"
                     "are an error unless --force.\n" +
                     std::string{kGameData},
         .run = run_image_export});
    tool.add({.area = "palette",
              .action = "export",
              .summary = "write the palettes (swatches) and mouse cursors of a font archive as PNG files",
              .usage = "FONTFILE --out DIR [--palette N] [--force] [--dry-run]",
              .examples = "  openmoo2-tool palette export FONTS.LBX --out out/palettes\n"
                          "  openmoo2-tool palette export FONTS.LBX --palette 5 --out out/palettes\n"
                          "Per palette: <NAME>_paletteNN.png (16x16 colours of 8x8 pixels) and <NAME>_cursorsNN.png\n"
                          "(the 20 cursors side by side). Palette N is archive entry N+1.\n" +
                          std::string{kGameData},
              .run = run_palette_export});
    tool.add({.area = "font",
              .action = "info",
              .summary = "the six fonts of a font archive (height, spacing, glyph count) and its blend colours",
              .usage = "FONTFILE",
              .examples = "  openmoo2-tool font info FONTS.LBX\n  openmoo2-tool --json font info FONTS.LBX\n",
              .run = run_font_info});
    tool.add({.area = "font",
              .action = "render",
              .summary = "render a text or the glyph sheet of one font as a PNG file",
              .usage = "FONTFILE --font N (--text TEXT | --sheet) --out DIR [--palette FONTFILE:N] "
                       "[--colours C1[,C2...]] [--style 0-5] [--outline C] [--force] [--dry-run]",
              .examples =
                  "  openmoo2-tool font render FONTS.LBX --font 2 --text \"Hello\" --out out/font --style 1\n"
                  "  openmoo2-tool font render FONTS.LBX --font 1 --sheet --out out/font\n"
                  "--colours sets the eight colour slots (palette indices; a short list repeats its last value),\n"
                  "--style 1-5 adds the outline passes of the game in colour --outline. Without --palette the\n"
                  "colours are greys. Every byte of TEXT is one character code; control codes are not interpreted.\n" +
                  std::string{kGameData},
              .run = run_font_render});
}

}  // namespace openmoo2::cli
