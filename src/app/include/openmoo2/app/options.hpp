#pragma once
// Command line of the game program `openmoo2` (ADR 0004: Modern is the default, --classic selects Classic).
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include "openmoo2/render/geometry.hpp"

namespace openmoo2::app {

enum class Presentation : std::uint8_t { modern, classic };

// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
struct Options {
    Presentation presentation = Presentation::modern;
    bool headless = false;       // offscreen video, dummy audio, software renderer (tests, CI)
    std::int64_t frames = 0;     // > 0: exit after this many frames (smoke tests); 0 = run until closed
    render::Size window_size{};  // empty = automatic
    bool fullscreen = false;
    bool vsync = true;
    std::string log_levels{};  // e.g. "info,platform=debug"
    std::string log_file{};    // empty = none
    bool show_help = false;
    bool show_version = false;
};
// NOLINTEND(readability-redundant-member-init)

struct ParseResult {
    Options options{};
    std::string error{};  // non-empty: the command line is invalid; names the argument and the problem
};

// args excludes the program name.
[[nodiscard]] ParseResult parse_options(std::span<const std::string_view> args);

[[nodiscard]] std::string_view usage_text() noexcept;

}  // namespace openmoo2::app
