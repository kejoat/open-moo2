// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/cli/tool.hpp"

#include <catch2/catch_test_macros.hpp>
#include <sstream>

using openmoo2::cli::Tool;

namespace {
// Exit code and output of one call of the tool, run in this process.
struct Run {
    int code;
    std::string out;
    std::string err;
};
Run run(std::initializer_list<std::string_view> args) {
    const std::vector<std::string_view> v(args);
    std::ostringstream out;
    std::ostringstream err;
    const int code = Tool{}.run(v, out, err);
    return {code, out.str(), err.str()};
}
}  // namespace

TEST_CASE("tool: --version and --help", "[cli]") {
    CHECK(run({"--version"}).out.starts_with("OpenMOO2 "));
    const Run help = run({"--help"});
    CHECK(help.code == 0);
    CHECK(help.out.find("Examples:") != std::string::npos);
    CHECK(help.out.find("Exit codes") != std::string::npos);
}

TEST_CASE("tool: every command has --help with examples", "[cli]") {
    for (const auto* area : {"version", "about"}) {
        const Run r = run({area, "show", "--help"});
        CHECK(r.code == 0);
        CHECK(r.out.find("Examples:") != std::string::npos);
    }
}

TEST_CASE("tool: every command prints exactly one usage line with its arguments", "[cli]") {
    const std::vector<std::pair<std::vector<std::string_view>, std::string>> expected = {
        {{"version", "show"}, "usage: openmoo2-tool [--json] version show\n"},
        {{"about", "show"}, "usage: openmoo2-tool [--json] about show\n"},
        {{"lbx", "list"}, "usage: openmoo2-tool [--json] lbx list FILE\n"},
        {{"lbx", "info"}, "usage: openmoo2-tool [--json] lbx info FILE\n"},
        {{"lbx", "extract"}, "usage: openmoo2-tool [--json] lbx extract FILE --out DIR [--dry-run] [--force]\n"},
        {{"import", "detect"},
         "usage: openmoo2-tool [--json] import detect [--source <folder|image|patch.zip>]... [--scratch-dir "
         "<folder>]\n"},
        {{"import", "run"},
         "usage: openmoo2-tool [--json] import run [--source <folder|image|patch.zip>]... [--data-dir <folder>] "
         "[--scratch-dir <folder>] [--dry-run] [--allow-unknown]\n"},
        {{"import", "verify"}, "usage: openmoo2-tool [--json] import verify [--data-dir <folder>]\n"},
    };
    for (const auto& [command, line] : expected) {
        const Run r = run({command[0], command[1], "--help"});
        CHECK(r.code == 0);
        CHECK(r.out.find(line) != std::string::npos);
        std::size_t count = 0;
        for (std::size_t pos = 0; (pos = r.out.find("sage:", pos)) != std::string::npos; ++pos) {
            ++count;
        }
        CHECK(count == 1);
    }
}

TEST_CASE("tool: plain and JSON output", "[cli]") {
    const Run plain = run({"version", "show"});
    CHECK(plain.code == 0);
    CHECK(plain.out.find("version: ") == 0);
    const Run json = run({"--json", "version", "show"});
    CHECK(json.code == 0);
    CHECK(json.out.starts_with("{\"ok\": true, \"data\": {\"version\": \""));
    // --json also works after the command.
    CHECK(run({"version", "show", "--json"}).out == json.out);
}

TEST_CASE("tool: usage errors exit with 2, JSON errors have a stable shape", "[cli]") {
    CHECK(run({}).code == 2);
    CHECK(run({"nonsense"}).code == 2);
    const Run bad = run({"--json", "version", "nonsense"});
    CHECK(bad.code == 2);
    CHECK(bad.out.starts_with("{\"ok\": false, \"error\": {\"code\": \"usage\", \"message\": \""));
    CHECK(bad.out.find("nonsense") != std::string::npos);
}

TEST_CASE("tool: json_quote escapes", "[cli]") {
    CHECK(openmoo2::cli::json_quote("a\"b\\c\n\x01") == "\"a\\\"b\\\\c\\n\\u0001\"");
}
