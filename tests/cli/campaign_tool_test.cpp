// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// `openmoo2-tool campaign format` (#1498).
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "../campaign/campaign_support.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/cli/tool.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {
struct Run {
    int code;
    std::string out;
    std::string err;
};
Run run(std::vector<std::string> args) {
    const std::vector<std::string_view> v(args.begin(), args.end());
    std::ostringstream out, err;
    const int code = cli::Tool{}.run(v, out, err);
    return {code, out.str(), err.str()};
}
bool has(const std::string& text, std::string_view part) {
    return text.find(part) != std::string::npos;
}
}  // namespace

TEST_CASE("campaign format: tidy once, the same the second time, mistakes with their lines", "[cli][editor]") {
    const fs::path folder = test::unique_root("campaign-tool") / "small";
    fs::create_directories(folder / "text");
    const auto write = [&](const campaign::PackageFiles& files) {
        for (const auto& [name, text] : files.files) {
            std::ofstream(folder / name, std::ios::binary) << text;
        }
    };
    write(test::small_files(test::with(test::small_campaign(), "\"star\": 3", "\"star\": 999")));
    const std::string name = folder.generic_string();

    const auto before = campaign::read_folder(folder);
    REQUIRE(before);
    const Run check = run({"campaign", "format", name, "--check"});
    CHECK(check.code == 1);
    CHECK(has(check.err, "text/en.json, campaign.json"));
    CHECK(campaign::read_folder(folder)->files == before->files);

    const Run first = run({"campaign", "format", name + "/campaign.json"});
    CHECK(first.code == 0);
    CHECK(has(first.out, "changed: 2"));
    CHECK(has(first.out, "mistake: campaign.json, line "));
    CHECK(has(first.out, "from 0 to 253, not 999"));
    const auto tidy = campaign::read_folder(folder);
    REQUIRE(tidy);
    CHECK(tidy->files != before->files);

    const Run second = run({"--json", "campaign", "format", name});
    CHECK(second.code == 0);
    CHECK(has(second.out, "\"changed\": []"));
    CHECK(has(second.out, "\"place\": \"campaign.json: nodes[0].places[0].star\""));
    CHECK(campaign::read_folder(folder)->files == tidy->files);
    CHECK(run({"campaign", "format", name, "--check"}).code == 0);

    // Only the two files are there: no copy, no leftovers.
    std::size_t entries = 0;
    for (const auto& e : fs::recursive_directory_iterator(folder)) {
        entries += e.is_regular_file() ? std::size_t{1} : std::size_t{0};
    }
    CHECK(entries == 2);
}

TEST_CASE("campaign format: what is no campaign is not touched", "[cli][editor]") {
    const fs::path folder = test::unique_root("campaign-tool") / "none";
    fs::create_directories(folder);
    const std::string name = folder.generic_string();
    CHECK(run({"campaign", "format"}).code == 2);
    CHECK(run({"campaign", "format", name + "/other.json"}).code == 2);
    CHECK(run({"campaign", "format", name}).code == 1);
    for (const char* text : {"{ \"a\":1 }", "{ broken", "\"x\""}) {
        std::ofstream(folder / "campaign.json", std::ios::binary | std::ios::trunc) << text;
        const Run r = run({"--json", "campaign", "format", name});
        INFO(text << " " << r.out);
        CHECK(r.code == 1);
        CHECK(has(r.out, "bad-campaign"));
        std::ifstream in(folder / "campaign.json", std::ios::binary);
        std::ostringstream now;
        now << in.rdbuf();
        CHECK(now.str() == text);
    }
}
