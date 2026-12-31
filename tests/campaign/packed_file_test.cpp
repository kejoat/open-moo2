// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A campaign as one file (#465): the same campaign as its folder, never written to the disk, every bad archive refused
// with a sentence in both languages, and the second line of the run. Everything is made here.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "../formats/synthetic_disc.hpp"
#include "../formats/synthetic_zip.hpp"
#include "../test_tmp.hpp"
#include "campaign_support.hpp"
#include "openmoo2/campaign/run.hpp"
#include "openmoo2/campaign/run_file.hpp"
#include "openmoo2/campaign/script.hpp"
#include "openmoo2/core/sha256.hpp"

using namespace openmoo2;
using namespace openmoo2::campaign;
namespace fs = std::filesystem;

namespace {

using Items = std::vector<test::ZipItem>;

// The files of the small campaign as entries, then `more`.
Items small_items(Items more = {}) {
    Items out;
    for (const auto& [name, text] : test::small_files().files) {
        out.push_back({.name = name, .data = test::bytes_of(text)});
    }
    out.insert(out.end(), more.begin(), more.end());
    return out;
}
Expected<PackageFiles, std::string> read_bytes(std::vector<std::uint8_t> bytes, bool german = false) {
    const auto archive = package::Archive::read_bytes(campaign_format(), std::move(bytes), "test");
    if (!archive) {
        return Unexpected{archive.error().sentence(german ? Language::german : Language::english)};
    }
    return files_of(**archive, german);
}
// The English sentence of a refusal, "" = taken; the German one must be there and another one.
std::string why(const std::vector<std::uint8_t>& bytes) {
    const auto english = read_bytes(bytes), german = read_bytes(bytes, true);
    CHECK(english.has_value() == german.has_value());
    if (english) {
        return {};
    }
    CHECK_FALSE(german.error().empty());
    CHECK(german.error() != english.error());
    return english.error();
}
bool says(const std::string& text, std::string_view part) {
    INFO(text);
    return text.find(part) != std::string::npos;
}
fs::path written(const fs::path& path, std::span<const std::uint8_t> bytes) {
    fs::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary | std::ios::trunc)
        .write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    return path;
}

}  // namespace

TEST_CASE("campaign file: the same campaign as its folder, with a number of its own (#465)", "[campaign][package]") {
    const fs::path root = test::unique_root("campaign-file");
    fs::create_directories(root / "folder" / "text");
    for (const auto& [name, text] : test::small_files().files) {
        std::ofstream(root / "folder" / name, std::ios::binary) << text;
    }
    // Stored and packed, with what only people read; another order changes nothing for the game.
    Items items = small_items({{.name = "readme.txt", .data = test::bytes_of("Have fun.")},
                               {.name = "licence.txt", .data = test::bytes_of("CC0")},
                               {.name = "text/", .data = {}}});
    std::ranges::reverse(items);
    items.back().deflated = test::packed_plainly(items.back().data);
    const std::vector<std::uint8_t> bytes = test::build_zip(items);
    const fs::path file = written(root / "My Campaign (1).OMCAMPAIGN", bytes);
    const auto names_before = std::distance(fs::recursive_directory_iterator(root), fs::recursive_directory_iterator());

    CHECK(is_packed(file));
    CHECK_FALSE(is_packed(root / "folder"));
    CHECK_FALSE(is_packed(root / "folder" / "campaign.json"));
    CHECK_FALSE(is_packed(root / "nothing.omcampaign"));
    const auto from_file = read_files(file), from_folder = read_files(root / "folder"),
               from_main = read_files(root / "folder" / "campaign.json");
    INFO((from_file ? std::string{} : from_file.error()));
    REQUIRE((from_file && from_folder && from_main));
    CHECK(from_file->files == from_folder->files);
    CHECK(from_main->files == from_folder->files);
    CHECK(from_file->file_sha256 == sha256_hex(std::span<const std::uint8_t>{bytes}));
    CHECK(from_folder->file_sha256.empty());
    const auto packed = open_package(*from_file), folder = open_package(*from_folder);
    REQUIRE((packed && folder));
    CHECK((*packed)->sha256 == (*folder)->sha256);  // the number of the content: saves and runs go by it
    CHECK((*packed)->files.file_sha256 == from_file->file_sha256);
    // It was read, not unpacked.
    CHECK(std::distance(fs::recursive_directory_iterator(root), fs::recursive_directory_iterator()) == names_before);
}

TEST_CASE("campaign file: a file that is none of ours is refused with a sentence (#465)", "[campaign][package]") {
    CHECK(why(test::build_zip(small_items())).empty());
    CHECK(says(why({}), "cannot be read"));
    CHECK(says(why(test::bytes_of("this is a web page and no campaign")), "cannot be read"));
    CHECK(says(why(test::build_zip({{.name = "text/en.json", .data = test::bytes_of("{}")}})),
               "campaign.json: the file is missing"));
    CHECK(says(why(test::build_zip({{.name = "my-campaign/campaign.json", .data = {}}})), "does not belong"));
    for (const char* name : {"../../evil.json", "C:/evil.json", "text/run.exe", "game.sav", "script/other.lua",
                             "scripts/main.lua", "text/EN.json", "Campaign.json", "rules/yards.json", "maps/a.json"}) {
        INFO(name);
        CHECK(
            says(why(test::build_zip(small_items({{.name = name, .data = test::bytes_of("x")}}))), "does not belong"));
    }
    CHECK(says(why(test::build_zip(small_items({{.name = "text/en.json", .data = test::bytes_of("{}")}}))), "twice"));
    auto behind = test::build_zip(small_items());
    behind.push_back('x');
    CHECK(says(why(behind), "behind the end"));
    CHECK_FALSE(why(test::build_zip(small_items(), 1)).empty());  // wrong sums
}

TEST_CASE("campaign file: 30 languages can be written and opened, 31 neither (#2787)", "[campaign][package]") {
    for (const bool script : {false, true}) {
        for (const std::size_t languages : {std::size_t{30}, std::size_t{31}}) {
            CAPTURE(script, languages);
            PackageFiles files{{{"campaign.json", test::small_campaign()}}};
            if (script) {
                files.files.emplace_back(kScriptFile, "local none = 1\n");
            }
            for (std::size_t i = 0; i < languages; ++i) {
                const std::string code{static_cast<char>('a' + i / 26), static_cast<char>('a' + i % 26)};
                files.files.emplace_back(text_file_name(code), "{}");
            }
            const auto folder = test::unique_root("campaign-languages") / "many";
            std::filesystem::remove_all(folder);  // the round before had more of them
            for (const auto& [name, text] : files.files) {
                std::filesystem::create_directories((folder / name).parent_path());
                std::ofstream(folder / name, std::ios::binary) << text;
            }
            const bool fits = languages == 30;
            CHECK(fault_of_files(files).empty() == fits);
            CHECK(fault_of_files(files, true).empty() == fits);
            const auto read = read_folder(folder);
            CHECK(read.has_value() == fits);
            if (!read) {
                CHECK(fault_of_files(files) == read.error());
            }
        }
    }
}

TEST_CASE("campaign file: its limits hold before anything is unpacked (#465)", "[campaign][package]") {
    const auto text = [](std::size_t size) { return std::vector<std::uint8_t>(size, ' '); };
    // One file, the script, all together, and their number.
    CHECK(says(why(test::build_zip(small_items({{.name = "text/fr.json", .data = text(kMaxTextFile + 1)}}))),
               "at most 1048576"));
    CHECK(says(why(test::build_zip(
                   small_items({{.name = std::string{kScriptFile}, .data = text(scripting::kMaxScriptBytes + 1)}}))),
               "at most 65536"));
    Items large, many;
    for (char c = 'a'; c <= 'e'; ++c) {
        large.push_back({.name = std::string{"text/x"} + c + ".json", .data = text(kMaxTextFile)});
    }
    CHECK(says(why(test::build_zip(small_items(large))), "at most 4194304 are allowed"));
    for (char c = 'a'; c <= 'z'; ++c) {
        many.push_back({.name = std::string{"text/x"} + c + ".json", .data = test::bytes_of("{}")});
        many.push_back({.name = std::string{"text/y"} + c + ".json", .data = test::bytes_of("{}")});
    }
    CHECK(says(why(test::build_zip(small_items(many))), "more than 30 files of texts"));
    // A few bytes that would become very many.
    CHECK(says(
        why(test::build_zip(small_items({{.name = "text/fr.json", .data = text(1'000'000), .deflated = {1, 2, 3}}}))),
        "3 packed bytes would become 1000000"));
}

TEST_CASE("campaign file: a run knows the file it was started from, from a folder it is as before (#465)",
          "[campaign][runs][package]") {
    auto files = test::small_files();
    const auto from_folder = open_package(files);
    files.file_sha256 = std::string(64, 'c');
    const auto from_file = open_package(files);
    REQUIRE((from_folder && from_file));
    const Run old = start_run(**from_folder, Level::normal, 7);
    Run run = start_run(**from_file, Level::normal, 7);
    CHECK(old.file_sha256.empty());
    CHECK(run.file_sha256 == files.file_sha256);
    CHECK(run.sha256 == old.sha256);
    run.again = 2;
    std::vector<std::string> lines = run_lines(run);
    REQUIRE(lines.size() == run_lines(old).size() + 2);
    CHECK(lines[lines.size() - 2] == "file " + files.file_sha256);
    CHECK(lines.back() == "again 2");
    const auto back = parse_run(lines);
    REQUIRE(back.has_value());
    CHECK(*back == run);
    for (const std::string& bad : {std::string{"file"}, std::string{"file abc"}, "file " + std::string(64, 'C'),
                                   "file " + std::string(64, 'c') + " x", "file " + std::string(65, 'c')}) {
        INFO(bad);
        std::vector<std::string> other = run_lines(old);
        other.push_back(bad);
        CHECK_FALSE(parse_run(other).has_value());
    }
    lines.push_back("file " + files.file_sha256);
    CHECK_FALSE(parse_run(lines).has_value());  // twice

    // Its file: an older program is told that a newer one wrote it, and one from a folder stays byte for byte.
    const auto file_of = [](const Run& r) {
        RunFile out{.ruler = "R", .files = {1, 2, 3}};
        out.current = take_entrance(out, {.run = r});
        return out;
    };
    const auto written_run = write_run_file(file_of(run));
    CHECK(written_run[18] == 1);
    CHECK(write_run_file(file_of(old))[18] == 0);
    const auto read = read_run_file(written_run);
    REQUIRE(read.has_value());
    CHECK(read->last().file_sha256 == files.file_sha256);
}
