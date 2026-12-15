// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Command line and main loop of `openmoo2-viewer` (docs/tools/viewer.md). Two modes:
//   window   browse the data folder in an SDL window (canvas 640x480, whole-number scaling, black bars), optionally
//            with scripted keys and a PNG of the final canvas (--headless: no visible window, no sound)
//   compose  no window: draw a screen composition from a spec file, write it as PNG and compare it with a DOSBox
//   capture
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/render/geometry.hpp"
#include "openmoo2/viewer/keys.hpp"

namespace openmoo2::viewer {

// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
struct ViewerOptions {
    std::filesystem::path data_dir{};  // empty = content::default_data_dir()
    std::string open_archive{};        // --open ARCHIVE[:ENTRY]
    std::optional<std::size_t> open_entry{};
    bool headless = false;
    bool mute = false;        // --mute: sounds are only simulated (also implied by --headless and OPENMOO2_MUTE=1)
    std::int64_t frames = 0;  // > 0: exit after this many frames
    std::vector<KeyPress> keys{};
    std::filesystem::path snap{};  // PNG of the canvas after the keys and frames
    render::Size window_size{};
    bool fullscreen = false;
    bool vsync = true;
    // compose mode
    std::filesystem::path compose{};
    std::filesystem::path compare{};
    std::filesystem::path out{};
    std::filesystem::path diff{};
    std::string log_levels{};
    bool show_help = false;
    bool show_version = false;
};
// NOLINTEND(readability-redundant-member-init)

struct ViewerParse {
    ViewerOptions options{};
    std::string error{};
};

[[nodiscard]] ViewerParse parse_viewer_options(std::span<const std::string_view> args);
[[nodiscard]] std::string_view viewer_usage() noexcept;

// True if `path` is inside `folder` (both made absolute and normalised); the viewer never writes into the data folder.
[[nodiscard]] bool is_inside(const std::filesystem::path& path, const std::filesystem::path& folder);

// Exit codes: 0 ok, 1 failure (data, comparison differs), 2 usage.
int run_window(const ViewerOptions& options);
int run_compose(const ViewerOptions& options);
int viewer_main(std::span<const std::string_view> args);

}  // namespace openmoo2::viewer
