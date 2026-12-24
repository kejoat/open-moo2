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

TEST_CASE("tool: json_quote gives valid UTF-8 whatever the bytes", "[cli]") {
    using openmoo2::cli::json_quote;
    const std::string mark = "\xEF\xBF\xBD";                           // U+FFFD, in place of a byte that is no UTF-8
    CHECK(json_quote("K\xC3\xB6nig \xE2\x82\xAC \xF0\x9F\x98\x80") ==  // two, three and four bytes stay
          "\"K\xC3\xB6nig \xE2\x82\xAC \xF0\x9F\x98\x80\"");
    CHECK(json_quote("a\xE4z") == "\"a" + mark + "z\"");                               // Latin-1
    CHECK(json_quote("a\xC3") == "\"a" + mark + "\"");                                 // cut off
    CHECK(json_quote("\xC0\xAF") == "\"" + mark + mark + "\"");                        // a slash written too long
    CHECK(json_quote("\xF8\x90\x80\x80") == "\"" + mark + mark + mark + mark + "\"");  // no first byte
    CHECK(json_quote("\xED\xA0\x80") == "\"" + mark + mark + mark + "\"");             // half of a pair
}

TEST_CASE("tool: a switch of import takes no value", "[cli]") {
    for (const std::string_view a : {"--dry-run=no", "--allow-unknown=no"}) {
        const Run r = run({"import", "run", "--source", "no-such-folder", a});
        CHECK(r.code == 2);
        CHECK(r.err.find("takes no value") != std::string::npos);
    }
}
