// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Command framework of the fan and modding tool `openmoo2-tool` (issue #31).
//
//   openmoo2-tool [--json] <area> <action> [arguments]
//   openmoo2-tool --help | <area> --help | <area> <action> --help
//   openmoo2-tool --version
//
// Rules for every command (documented in docs/tools/README.md):
//   * no interactive prompts, ever; everything comes from the command line;
//   * `--help` on every level prints a description and examples;
//   * `--json` (global, before or after the command) switches the result on stdout to one JSON object with a stable
//     schema: {"ok": true, "data": {...}, "schema_version": N} or
//     {"ok": false, "error": {"code": "...", "message": "..."}, "schema_version": N};
//   * results go to stdout, diagnostics and progress to stderr;
//   * exit codes: see ExitCode.
#include <cstdint>
#include <functional>
#include <iosfwd>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace openmoo2::cli {

// "schema_version" of every JSON answer. It goes up when a field or an error code is renamed, removed or changes its
// meaning or type; new fields and new commands do not change it.
inline constexpr int kJsonSchemaVersion = 1;

enum class ExitCode : int {
    ok = 0,
    failure = 1,      // the command ran and failed (bad data, missing file, ...)
    usage = 2,        // invalid command line (unknown command, missing or bad argument)
    unavailable = 3,  // a required resource is missing (e.g. the player's game data is not imported yet)
    internal = 70,    // a bug: unexpected exception
};

// Key/value result of a command: printed as "key: value" lines, or as the JSON "data" object (values as strings).
using Fields = std::vector<std::pair<std::string, std::string>>;

struct CommandResult {
    ExitCode code = ExitCode::ok;
    Fields data{};             // on success: key/value lines, or the JSON "data" object with string values
    std::string text{};        // on success, optional: printed after `data` without --json (e.g. a table)
    std::string json_data{};   // on success, optional: a complete JSON object that replaces `data` with --json
    std::string error_code{};  // on failure: short stable identifier, e.g. "file-not-found"
    std::string message{};     // on failure: what happened, with the values involved
};

struct CommandContext {
    std::span<const std::string_view> args;  // arguments after <area> <action>, without --json
    bool json = false;
};

struct Command {
    std::string area;
    std::string action;
    std::string summary;   // one line
    std::string usage;     // arguments and options after "<area> <action>", e.g. "FILE --out DIR [--force]"
    std::string examples;  // lines of example invocations, printed under "Examples:"
    std::function<CommandResult(const CommandContext&)> run;
};

class Tool {
public:
    Tool();
    void add(Command command);

    // Every registered command (the documentation test compares them with docs/tools).
    [[nodiscard]] const std::vector<Command>& commands() const { return commands_; }

    // Runs the tool: args exclude the program name. Writes results to `out`, diagnostics and help for errors to `err`.
    int run(std::span<const std::string_view> args, std::ostream& out, std::ostream& err) const;

private:
    std::vector<Command> commands_;
};

// JSON string literal of `text` (quotes, escapes, control characters as \u00XX).
[[nodiscard]] std::string json_quote(std::string_view text);

}  // namespace openmoo2::cli
