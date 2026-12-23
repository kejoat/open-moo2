// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Helpers shared by the commands that read LBX files and write exports (image, palette, font, text, sound): argument
// parsing, archive loading and the output folder check. Private to the cli layer (not installed).
#include <algorithm>
#include <charconv>
#include <filesystem>
#include <format>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/cli/tool.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/lbx.hpp"

namespace openmoo2::cli::common {

namespace fs = std::filesystem;
using namespace formats;

inline constexpr const char* kGameData =
    "The exported files are game data: never commit or publish them. The tool writes only into --out\n"
    "(never the folder of the source files) and never modifies its input.\n";

// The two error results.
inline CommandResult usage_error(std::string message) {
    return {.code = ExitCode::usage, .error_code = "usage", .message = std::move(message)};
}

inline CommandResult failure(std::string code, std::string message) {
    return {.code = ExitCode::failure, .error_code = std::move(code), .message = std::move(message)};
}

// ---- argument parsing -------------------------------------------------------------------------------------------

// Command line options a command knows, and what was given.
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
inline std::string parse_args(std::span<const std::string_view> in, std::span<const OptionSpec> specs, Args& out) {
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

// A whole number up to `max`.
inline bool parse_uint(std::string_view s, std::uint64_t max, std::uint64_t& out) {
    std::uint64_t v = 0;
    const auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), v);
    if (ec != std::errc{} || end != s.data() + s.size() || v > max) {
        return false;
    }
    out = v;
    return true;
}

// ---- files ------------------------------------------------------------------------------------------------------

// A loaded archive and its path.
struct Loaded {
    LbxArchive archive;
    std::string path;
};

// Reads an LBX archive; the error is the command's result.
inline Expected<Loaded, CommandResult> load_archive(std::string_view path) {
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

// A path's file name and stem.
inline std::string base_name(std::string_view path) {
    return fs::path(std::string{path}).filename().generic_string();
}
inline std::string stem_of(std::string_view path) {
    return fs::path(std::string{path}).stem().generic_string();
}

// The output goes into a folder that is not the one holding a source file (the exports are game data).
inline std::optional<CommandResult> check_out_dir(const fs::path& out, std::span<const std::string> sources) {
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

}  // namespace openmoo2::cli::common
