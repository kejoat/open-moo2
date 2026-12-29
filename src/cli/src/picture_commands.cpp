// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/cli/picture_commands.hpp"

#include <filesystem>
#include <format>
#include <fstream>
#include <optional>

#include "cli_common.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/formats/picture_file.hpp"
#include "openmoo2/render/picture_windows.hpp"

namespace openmoo2::cli {
namespace {

using namespace common;

constexpr std::uintmax_t kMostBytes = 256 * 1024 * 1024;

// A colour limit of the command line (0..255); an error text when it is none.
std::string take_limit(const Args& args, std::string_view name, int& value) {
    if (!args.has(name)) {
        return {};
    }
    std::uint64_t n = 0;
    if (!parse_uint(args.value(name), 255, n)) {
        return std::format("{} needs a number 0..255, got '{}'", name, args.value(name));
    }
    value = static_cast<int>(n);
    return {};
}

// The `picture windows` command.
CommandResult run_picture_windows(const CommandContext& ctx) {
    static constexpr OptionSpec kOptions[] = {
        {"--out", true}, {"--force", false}, {"--dark", true}, {"--light", true}, {"--grey", true}};
    Args args;
    if (std::string error = parse_args(ctx.args, kOptions, args); !error.empty()) {
        return usage_error(std::move(error));
    }
    if (args.positional.size() != 1) {
        return usage_error("expected one picture: picture windows FILE [--out FILE.txt]");
    }
    render::WindowSearch search;
    for (std::string error : {take_limit(args, "--dark", search.darkest), take_limit(args, "--light", search.lightest),
                              take_limit(args, "--grey", search.grey)}) {
        if (!error.empty()) {
            return usage_error(std::move(error));
        }
    }
    const std::string name{args.positional[0]};
    const fs::path path = content::from_utf8(name);
    std::error_code ec;
    const std::uintmax_t size = fs::file_size(path, ec);
    if (ec) {
        return failure("file-not-found", std::format("{}: {}", name, ec.message()));
    }
    if (size > kMostBytes) {
        return failure("too-large", std::format("{} has {} bytes, at most {} are read", name, size, kMostBytes));
    }
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
    std::ifstream in(path, std::ios::binary);
    in.read(reinterpret_cast<char*>(bytes.data()),  // NOLINT(cppcoreguidelines-pro-type-reinterpret-cast)
            static_cast<std::streamsize>(bytes.size()));
    if (!in) {
        return failure("io", std::format("{} cannot be read", name));
    }
    const auto picture = formats::decode_picture(bytes);
    if (!picture) {
        return failure("bad-picture", std::format("{}: {} (needed: an ordinary PNG, JPEG, WebP, BMP, TGA or GIF file)",
                                                  name, picture.error().detail));
    }
    const std::vector<render::PictureWindow> windows = render::find_picture_windows(*picture, search);
    OPENMOO2_LOG_DEBUG("cli", "{}: {} windows", name, windows.size());
    if (windows.empty()) {
        return failure(
            "no-windows",
            std::format("{}: no round dark windows found; try other limits (--dark {}, --light {}, --grey {} "
                        "were used) or write the file by hand",
                        name, search.darkest, search.lightest, search.grey));
    }
    const std::string text = render::write_hall_places(
        {static_cast<std::int32_t>(picture->width), static_cast<std::int32_t>(picture->height)}, {.windows = windows});
    CommandResult out;
    out.data = {{"picture", name},
                {"size", std::format("{}x{}", picture->width, picture->height)},
                {"windows", std::to_string(windows.size())}};
    // The file is written all the same: it may be completed by hand.
    if (windows.size() < render::kFewestHallSeats) {
        out.data.emplace_back("warnings",
                              std::format("the game needs at least {} windows and takes its usual hall with fewer: "
                                          "try other limits or add lines by hand",
                                          render::kFewestHallSeats));
    }
    if (!args.has("--out")) {
        out.text = text;
        return out;
    }
    const std::string target{args.value("--out")};
    const fs::path to = content::from_utf8(target);
    if (!args.has("--force") && fs::exists(to, ec)) {
        return failure("output-exists", std::format("{} already exists; use --force to overwrite it", target));
    }
    std::ofstream file(to, std::ios::binary | std::ios::trunc);
    file << text;
    file.close();
    if (!file) {
        return failure("io", std::format("cannot write {}", target));
    }
    out.data.emplace_back("written", target);
    return out;
}

}  // namespace

void register_picture_commands(Tool& tool) {
    tool.add({.area = "picture",
              .action = "windows",
              .summary = "find the round windows of a painted council hall and write the file beside the picture",
              .usage = "FILE [--out FILE.txt] [--force] [--dark N] [--light N] [--grey N]",
              .examples = "  openmoo2-tool picture windows hall.png\n"
                          "  openmoo2-tool picture windows hall.jpg --out hall.txt\n"
                          "FILE is a PNG, JPEG, WebP, BMP, TGA or GIF picture.\n"
                          "A window is an even dark disc: its pixels are lighter than --dark (14) and darker than\n"
                          "--light (62) in every colour, and their colours differ by less than --grey (14).\n"
                          "The text file has the picture's name with .txt; it may be changed by hand.\n",
              .run = run_picture_windows});
}

}  // namespace openmoo2::cli
