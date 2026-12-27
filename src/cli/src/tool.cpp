// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/cli/tool.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <exception>
#include <format>
#include <iostream>
#include <set>

#include "openmoo2/cli/campaign_commands.hpp"
#include "openmoo2/cli/gfx_commands.hpp"
#include "openmoo2/cli/import_commands.hpp"
#include "openmoo2/cli/lbx_commands.hpp"
#include "openmoo2/cli/mod_commands.hpp"
#include "openmoo2/cli/picture_commands.hpp"
#include "openmoo2/cli/save_commands.hpp"
#include "openmoo2/cli/text_commands.hpp"
#include "openmoo2/cli/video_commands.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/version.hpp"

namespace openmoo2::cli {
namespace {

// True for --help and -h.
bool is_help(std::string_view a) {
    return a == "--help" || a == "-h";
}

// The text of --help.
std::string top_help(const std::vector<Command>& commands) {
    std::string text =
        "openmoo2-tool: tool for fans and modders of OpenMOO2 (the remake of Master of Orion II)\n\n"
        "usage: openmoo2-tool [--json] <area> <action> [arguments]\n"
        "       openmoo2-tool --version | --help\n\n"
        "Global options:\n"
        "  --json     machine-readable result on stdout: {\"ok\": true, \"data\": {...}} or\n"
        "             {\"ok\": false, \"error\": {\"code\": \"...\", \"message\": \"...\"}}, both with "
        "\"schema_version\"\n"
        "  --version  print the version\n"
        "  --help     print this text; also works after an area or an action\n\n"
        "Commands:\n";
    // align the summaries in one column, whatever the length of "<area> <action>"
    std::size_t width = 0;
    for (const Command& c : commands) {
        width = std::max(width, c.area.size() + 1 + c.action.size());
    }
    for (const Command& c : commands) {
        text += std::format("  {:<{}}  {}\n", c.area + " " + c.action, width, c.summary);
    }
    text +=
        "\nExit codes: 0 ok, 1 the command failed, 2 invalid command line, 3 a required resource is missing,\n"
        "70 internal error. The tool never asks questions.\n\n"
        "Examples:\n  openmoo2-tool version show\n  openmoo2-tool --json about show\n  openmoo2-tool lbx --help\n"
        "  openmoo2-tool lbx list --help\n";
    return text;
}

// The help of one command.
std::string command_help(const Command& c) {
    std::string text = std::format("openmoo2-tool {} {}: {}\n\nusage: openmoo2-tool [--json] {} {}{}{}\n", c.area,
                                   c.action, c.summary, c.area, c.action, c.usage.empty() ? "" : " ", c.usage);
    text += "\nExamples:\n" + c.examples;
    return text;
}

// Prints a result as text or as the JSON envelope.
void print_result(const CommandResult& r, bool json, std::ostream& out, std::ostream& err) {
    const std::string schema = std::format(", \"schema_version\": {}", kJsonSchemaVersion);
    if (r.code == ExitCode::ok) {
        if (json) {
            if (!r.json_data.empty()) {
                out << "{\"ok\": true, \"data\": " << r.json_data << schema << "}\n";
                return;
            }
            out << "{\"ok\": true, \"data\": {";
            for (std::size_t i = 0; i < r.data.size(); ++i) {
                out << (i == 0 ? "" : ", ") << json_quote(r.data[i].first) << ": " << json_quote(r.data[i].second);
            }
            out << "}" << schema << "}\n";
        } else {
            for (const auto& [key, value] : r.data) {
                out << key << ": " << log::printable(value) << '\n';
            }
            out << log::printable(r.text, false);  // the lines of a table are its own
        }
        return;
    }
    if (json) {
        out << "{\"ok\": false, \"error\": {\"code\": " << json_quote(r.error_code)
            << ", \"message\": " << json_quote(r.message) << "}" << schema << "}\n";
    } else {
        err << "openmoo2-tool: " << log::printable(r.message) << '\n';
    }
}

// The `version show` command.
CommandResult version_result() {
    const Version v = version();
    return CommandResult{.data = {{"version", std::format("{}.{}.{}", v.major, v.minor, v.patch)},
                                  {"name", std::string{version_string()}}}};
}

// Bytes of the UTF-8 character above ASCII the text begins with; 0 when it is none (cut off, too long, a surrogate).
std::size_t utf8_length(std::string_view text) {
    const auto at = [&](std::size_t i) { return static_cast<unsigned char>(text[i]); };
    const std::size_t length = at(0) >= 0xF0 ? 4 : at(0) >= 0xE0 ? 3 : at(0) >= 0xC0 ? 2 : 0;
    if (length == 0 || length > text.size() || at(0) > 0xF4) {
        return 0;
    }
    std::uint32_t code = at(0) & (0x7FU >> length);
    for (std::size_t i = 1; i < length; ++i) {
        if ((at(i) & 0xC0U) != 0x80) {
            return 0;
        }
        code = (code << 6) | (at(i) & 0x3FU);
    }
    constexpr std::array<std::uint32_t, 5> kSmallest{0, 0, 0x80, 0x800, 0x10000};
    return code < kSmallest[length] || code > 0x10FFFF || (code >= 0xD800 && code <= 0xDFFF) ? 0 : length;
}

// For the commands that take no argument: anything else is a mistake, not something to ignore.
CommandResult no_arguments(const CommandContext& ctx, std::string_view command, CommandResult result) {
    if (!ctx.args.empty()) {
        return {.code = ExitCode::usage,
                .error_code = "usage",
                .message = std::format("unknown argument '{}' (usage: openmoo2-tool {})", ctx.args.front(), command)};
    }
    return result;
}

}  // namespace

// A JSON string with its quotes. JSON is UTF-8: a byte that is none (a name in a changed file) becomes U+FFFD.
std::string json_quote(std::string_view text) {
    std::string out = "\"";
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char ch = text[i];
        const auto c = static_cast<unsigned char>(ch);
        if (c >= 0x80) {
            const std::size_t length = utf8_length(text.substr(i));
            out += length == 0 ? std::string_view{"\xEF\xBF\xBD"} : text.substr(i, length);
            i += length == 0 ? 0 : length - 1;
            continue;
        }
        switch (ch) {
            case '"':
                out += "\\\"";
                break;
            case '\\':
                out += "\\\\";
                break;
            case '\n':
                out += "\\n";
                break;
            case '\r':
                out += "\\r";
                break;
            case '\t':
                out += "\\t";
                break;
            default:
                if (c < 0x20) {
                    out += std::format("\\u{:04x}", c);
                } else {
                    out += ch;
                }
        }
    }
    out += '"';
    return out;
}

// Registers every command.
Tool::Tool() {
    add({.area = "version",
         .action = "show",
         .summary = "print the version of this build",
         .usage = "",
         .examples = "  openmoo2-tool version show\n  openmoo2-tool --json version show\n",
         .run = [](const CommandContext& ctx) { return no_arguments(ctx, "version show", version_result()); }});
    add({.area = "about",
         .action = "show",
         .summary = "name, licence and project address",
         .usage = "",
         .examples = "  openmoo2-tool about show\n",
         .run = [](const CommandContext& ctx) {
             return no_arguments(
                 ctx, "about show",
                 {.data = {{"name", "OpenMOO2"},
                           {"description", "open-source remake of Master of Orion II"},
                           {"licence", "AGPL-3.0-only"},
                           {"game data", "none included; the program uses your own copy of the game"}}});
         }});
    register_lbx_commands(*this);
    register_gfx_commands(*this);
    register_text_commands(*this);
    register_video_commands(*this);
    register_import_commands(*this);
    register_save_commands(*this);
    register_mod_commands(*this);
    register_picture_commands(*this);
    register_campaign_commands(*this);
    register_campaign_numbers(*this);
}

void Tool::add(Command command) {
    commands_.push_back(std::move(command));
}

// Finds the command, runs it and prints its result; returns the exit code.
int Tool::run(std::span<const std::string_view> raw, std::ostream& out, std::ostream& err) const {
    OPENMOO2_LOG_SCOPE("Tool::run", "args={}", raw.size());
    bool json = false;
    std::vector<std::string_view> args;
    for (const std::string_view a : raw) {
        if (a == "--json") {
            json = true;
        } else {
            args.push_back(a);
        }
    }
    const auto usage_error = [&](std::string message, std::string_view hint) {
        CommandResult r{.code = ExitCode::usage, .error_code = "usage", .message = std::move(message)};
        print_result(r, json, out, err);
        if (!json) {
            err << hint;
        }
        return static_cast<int>(ExitCode::usage);
    };
    if (args.empty()) {
        return usage_error("no command given", top_help(commands_));
    }
    if (args[0] == "--version") {
        if (json) {
            print_result(version_result(), json, out, err);
        } else {
            out << version_string() << '\n';
        }
        return 0;
    }
    if (is_help(args[0])) {
        out << top_help(commands_);
        return 0;
    }
    // Area level.
    std::vector<const Command*> in_area;
    for (const Command& c : commands_) {
        if (c.area == args[0]) {
            in_area.push_back(&c);
        }
    }
    if (in_area.empty()) {
        return usage_error(std::format("unknown area '{}'", args[0]), "run 'openmoo2-tool --help' for the list\n");
    }
    // A script asked for JSON: the list of actions is help text, so an area alone is an incomplete command (#31).
    if (json && args.size() == 1) {
        return usage_error(std::format("no action given for area '{}'", args[0]), "");
    }
    if (args.size() == 1 || is_help(args[1])) {
        out << std::format("openmoo2-tool {}: actions\n", args[0]);
        for (const Command* c : in_area) {
            out << std::format("  {} {:<10} {}\n", c->area, c->action, c->summary);
        }
        return 0;
    }
    const auto found = std::ranges::find_if(in_area, [&](const Command* c) { return c->action == args[1]; });
    if (found == in_area.end()) {
        return usage_error(std::format("unknown action '{}' for area '{}'", args[1], args[0]),
                           std::format("run 'openmoo2-tool {} --help' for the list\n", args[0]));
    }
    const Command& command = **found;
    const std::span<const std::string_view> rest = std::span{args}.subspan(2);
    if (std::ranges::any_of(rest, is_help)) {
        out << command_help(command);
        return 0;
    }
    OPENMOO2_LOG_DEBUG("cli", "command {} {}, {} arguments", command.area, command.action, rest.size());
    for (const std::string_view a : rest) {
        OPENMOO2_LOG_DEBUG("cli", "argument '{}'", a);
    }
    CommandResult result;
    try {
        result = command.run({.args = rest, .json = json});
    } catch (const std::exception& e) {
        OPENMOO2_LOG_ERROR("cli", "command {} {} threw: {}", command.area, command.action, e.what());
        result = {.code = ExitCode::internal,
                  .error_code = "internal",
                  .message = std::format("internal error: {}", e.what())};
    }
    OPENMOO2_LOG_DEBUG("cli", "command {} {} ends with code {}: {}", command.area, command.action,
                       static_cast<int>(result.code), result.message);
    print_result(result, json, out, err);
    return static_cast<int>(result.code);
}

}  // namespace openmoo2::cli
