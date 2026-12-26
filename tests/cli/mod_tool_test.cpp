// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The tool for the authors of mods (#158): check, pack, rules. Only our own example and made-up mods.
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include "../test_tmp.hpp"
#include "openmoo2/cli/tool.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

const std::string kRules = (fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules").string();
const std::string kExample = (fs::path(OPENMOO2_SOURCE_DIR) / "examples" / "mods" / "busy-yards").string();

// Exit code and output of one call, in this process, with the tables of the sources.
struct Run {
    int code;
    std::string out;
    std::string err;
};
Run run(std::initializer_list<std::string_view> args) {
    std::vector<std::string_view> v(args);
    v.insert(v.end(), {"--rules", kRules});
    std::ostringstream out, err;
    const int code = cli::Tool{}.run(v, out, err);
    return {code, out.str(), err.str()};
}
bool has(const std::string& text, std::string_view part) {
    INFO(text);
    return text.find(part) != std::string::npos;
}
std::string bytes(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

}  // namespace

TEST_CASE("mod tool: check says what a mod changes", "[cli][mods]") {
    const Run plain = run({"mod", "check", kExample});
    CHECK(plain.code == 0);
    CHECK(has(plain.out, "id: example.busy-yards"));
    CHECK(has(plain.out, "economy.building_cost.7: 45 instead of 60"));
    const Run json = run({"--json", "mod", "check", kExample});
    CHECK(json.code == 0);
    CHECK(has(json.out, "{\"name\": \"design.hull.2.0\", \"value\": 300, \"before\": 250}"));
    CHECK(has(json.out, "\"warnings\": []"));
    CHECK(run({"mod", "check", "no-such-file.ommod"}).code == 1);
    CHECK(run({"mod", "check"}).code == 2);
}

TEST_CASE("mod tool: a folder becomes one file, always the same, and a bad one does not", "[cli][mods]") {
    const fs::path root = test::unique_root("openmoo2-mod-tool");
    fs::create_directories(root);
    const std::string one = (root / "one.ommod").string(), two = (root / "two.ommod").string();
    CHECK(run({"mod", "pack", kExample, one}).code == 0);
    CHECK(run({"mod", "pack", kExample, two}).code == 0);
    CHECK_FALSE(bytes(one).empty());
    CHECK(bytes(one) == bytes(two));
    CHECK(run({"mod", "check", one}).code == 0);
    CHECK(run({"mod", "pack", kExample, one}).code == 1);  // it is there already
    CHECK(run({"mod", "pack", kExample, one, "--force"}).code == 0);
    CHECK(run({"mod", "pack", one, two}).code == 2);
    CHECK(run({"mod", "pack", kExample, (root / "one.zip").string()}).code == 2);
    // Two mistakes: both are told, and there is no file.
    const fs::path bad = root / "bad";
    fs::copy(kExample, bad, fs::copy_options::recursive);
    std::ofstream(bad / "rules" / "yards.json")
        << "{\"set\": {\n\"economy.building_cost.7\": -1,\n\"council.nothing\": 1}}";
    const Run failed = run({"mod", "pack", bad.string(), (root / "bad.ommod").string()});
    CHECK(failed.code == 1);
    CHECK(has(failed.err, "rules/yards.json, line 2"));
    CHECK(has(failed.err, "rules/yards.json, line 3: there is no rule"));
    CHECK_FALSE(fs::exists(root / "bad.ommod"));
    fs::remove_all(root);
}

TEST_CASE("mod tool: rules lists every number with its limits", "[cli][mods]") {
    const Run some = run({"mod", "rules", "economy.building"});
    CHECK(some.code == 0);
    CHECK(has(some.out, "economy.building_cost (0 to 30000)"));
    CHECK_FALSE(has(some.out, "council.interval"));
    const Run all = run({"--json", "mod", "rules"});
    CHECK(all.code == 0);
    CHECK(has(all.out, "{\"name\": \"council.interval\", \"rows\": 1, \"columns\": 1, "));
    CHECK(run({"mod", "rules", "nothing"}).code == 1);
}
