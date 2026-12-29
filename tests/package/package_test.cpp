// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The files of strangers (#158): names, limits and forms of a package, and archives that lie. Everything is made here.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "../formats/synthetic_disc.hpp"
#include "../formats/synthetic_zip.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/core/sha256.hpp"
#include "openmoo2/package/archive.hpp"
#include "openmoo2/package/head.hpp"
#include "openmoo2/package/names.hpp"
#include "openmoo2/package/words.hpp"

using namespace openmoo2;
using package::Archive;
namespace fs = std::filesystem;

namespace {

constexpr std::array<package::Place, 5> kPlaces{{
    {.ending = ".json", .only = "mod"},
    {.folder = "text/", .ending = ".json", .languages = true},
    {.folder = "rules/", .ending = ".json"},
    {.folder = "sounds/", .ending = ".wav", .most = package::kMostEntryBytes},
    {.folder = "pictures/", .ending = ".png", .most = package::kMostEntryBytes, .inside = true},
}};
const package::Format kFormat{.name = "openmoo2-test",
                              .main_file = "mod.json",
                              .ending = ".omtest",
                              .the_package = {"the mod", "der Mod"},
                              .places = kPlaces};

using Items = std::vector<test::ZipItem>;
Items with(Items more) {
    more.insert(more.begin(), {.name = "mod.json", .data = test::bytes_of("{}")});
    return more;
}
auto open(std::vector<std::uint8_t> bytes) {
    return Archive::read_bytes(kFormat, std::move(bytes), "test");
}
// The English sentence of a refusal; "" = the archive was taken. Every sentence has both languages.
std::string why(std::vector<std::uint8_t> bytes) {
    const auto archive = open(std::move(bytes));
    if (archive) {
        return {};
    }
    CHECK_FALSE(archive.error().text.de.empty());
    CHECK(archive.error().text.de != archive.error().text.en);
    return archive.error().sentence(Language::english);
}
bool says(const std::string& text, std::string_view part) {
    INFO(text);
    return text.find(part) != std::string::npos;
}

}  // namespace

TEST_CASE("package: which names may be in one", "[package]") {
    for (const char* good : {"mod.json", "text/en.json", "text/pt-BR.json", "rules/yards.json", "rules/a_b-2.json",
                             "sounds/33.wav", "pictures/buffer0/161-2.png"}) {
        INFO(good);
        CHECK(package::place_of(kFormat, good) != nullptr);
    }
    for (const char* bad : {"",
                            "mod.JSON",
                            "other.json",
                            "text/english.json",
                            "text/EN.json",
                            "rules/Yards.json",
                            "rules/.json",
                            "rules/a.b.json",
                            "rules/../x.json",
                            "rules/a/b.json",
                            "../mod.json",
                            "/mod.json",
                            "c:/mod.json",
                            "c:mod.json",
                            "rules\\a.json",
                            "rules/a.json ",
                            "rules/a\n.json",
                            "rules/\xC3\xA4.json",
                            "sounds/33.mp3",
                            "pictures/1.png",
                            "pictures/a/b/1.png",
                            "pictures/../1.png",
                            "saves/x.json",
                            "rules/con.txt"}) {
        INFO(bad);
        CHECK(package::place_of(kFormat, bad) == nullptr);
    }
    CHECK(package::place_of(kFormat, "rules/" + std::string(200, 'a') + ".json") == nullptr);
}

TEST_CASE("package: ids, versions, languages, names of texts", "[package]") {
    CHECK(package::is_package_id("example.busy-yards"));
    for (const char* bad : {"", "example", "Example.yards", "example.", ".yards", "a..b", "a b.c", "a.b/c", "a.b:c"}) {
        INFO(bad);
        CHECK_FALSE(package::is_package_id(bad));
    }
    CHECK_FALSE(package::is_package_id("a." + std::string(100, 'b')));
    using package::PackageVersion;
    CHECK(PackageVersion::read("1.20.3")->text() == "1.20.3");
    for (const char* bad :
         {"", "1", "1.2", "1.2.3.4", "1.2.x", "1..3", " 1.2.3", "1.2.-3", "1.2.3-beta", "1.2.12345678"}) {
        INFO(bad);
        CHECK_FALSE(PackageVersion::read(bad));
    }
    CHECK(*PackageVersion::read("1.10.0") > *PackageVersion::read("1.9.9"));
    CHECK(PackageVersion::read("1.3.0")->serves(*PackageVersion::read("1.2.9")));
    CHECK_FALSE(PackageVersion::read("1.2.8")->serves(*PackageVersion::read("1.2.9")));
    CHECK_FALSE(PackageVersion::read("2.0.0")->serves(*PackageVersion::read("1.2.9")));
    CHECK(package::is_language("de"));
    CHECK_FALSE(package::is_language("deu"));
    CHECK_FALSE(package::is_text_key("Title"));
}

TEST_CASE("package: signs that cannot be seen are found, letters of every language are not", "[package]") {
    CHECK_FALSE(package::hidden_sign("Busy Yards: Größe, ship n°1, Космос, 船"));
    CHECK_FALSE(package::hidden_sign("\xF0\x9F\x9A\x80"));  // a picture sign has a picture
    CHECK(package::hidden_sign("a\nb") == "U+000A");
    CHECK_FALSE(package::hidden_sign("a\nb", true));
    CHECK(package::hidden_sign("a\tb", true) == "U+0009");
    CHECK(package::hidden_sign("abc\xE2\x80\xAE"
                               "def") == "U+202E");  // turns the direction
    CHECK(package::hidden_sign("abc\xE2\x80\x8B"
                               "def") == "U+200B");  // no width
    CHECK(package::hidden_sign("\xEF\xBB\xBF"
                               "abc") == "U+FEFF");
    CHECK(package::hidden_sign("a\xF3\xA0\x81\x81") == "U+E0041");
    CHECK(package::hidden_sign("a\x7F") == "U+007F");
}

TEST_CASE("package: an archive is read without being unpacked", "[package]") {
    const auto bytes = test::build_zip(with({{.name = "rules/", .data = {}},
                                             {.name = "rules/a.json", .data = test::bytes_of("numbers")},
                                             {.name = "pictures/buffer0/1.png", .data = test::bytes_of("p")}}));
    const auto archive = open(bytes);
    REQUIRE(archive.has_value());
    REQUIRE((*archive)->files().size() == 3);
    CHECK((*archive)->files().front().name == "mod.json");
    CHECK((*archive)->has("rules/a.json"));
    CHECK_FALSE((*archive)->has("rules/"));
    CHECK((*archive)->read("rules/a.json").value() == "numbers");
    CHECK_FALSE((*archive)->read("rules/b.json"));
    CHECK((*archive)->sha256() == sha256_hex(std::span<const std::uint8_t>{bytes}));
    // The archive our own tool writes is taken, too, and always the same.
    const auto one = test::bytes_of("{}");
    const auto two = test::bytes_of("numbers");
    const std::array<formats::ZipFile, 2> files{
        {{.name = "mod.json", .bytes = one}, {.name = "rules/a.json", .bytes = two}}};
    const auto packed = formats::write_stored_zip(files);
    CHECK(packed == formats::write_stored_zip(files));
    const auto again = open(packed);
    REQUIRE(again.has_value());
    CHECK((*again)->read("rules/a.json").value() == "numbers");
}

// Compress-Archive of Windows PowerShell 5.1 writes the folders of a name with '\\'.
TEST_CASE("package: a zip of the old Windows PowerShell is taken", "[package]") {
    const auto archive = open(test::build_zip(with({{.name = "rules\\a.json", .data = test::bytes_of("numbers")},
                                                    {.name = "pictures\\", .data = {}},
                                                    {.name = "pictures\\a\\1.png", .data = test::bytes_of("p")}})));
    REQUIRE(archive.has_value());
    CHECK((*archive)->has("pictures/a/1.png"));
    CHECK((*archive)->read("rules/a.json").value() == "numbers");
    // The names are looked at as before, and two spellings of one name are one name.
    CHECK(says(why(test::build_zip(with({{.name = "..\\evil.json", .data = {}}}))), "does not belong"));
    for (const char* name :
         {"./rules/a.json", ".\\rules\\a.json", "\\rules\\a.json", "C:\\rules\\a.json", "rules\\..\\a.json"}) {
        INFO(name);
        CHECK(says(why(test::build_zip(with({{.name = name, .data = {}}}))), "does not belong"));
    }
    CHECK(
        says(why(test::build_zip(with({{.name = "rules\\a.json", .data = {}}, {.name = "rules/a.json", .data = {}}}))),
             "twice"));
}

TEST_CASE("package: archives that are none of ours are refused with a sentence", "[package]") {
    CHECK(says(why({}), "cannot be read"));
    CHECK(says(why(test::bytes_of("this is a web page, not a package at all")), "cannot be read"));
    CHECK(says(why(test::build_zip({{.name = "rules/a.json", .data = {}}})), "mod.json: the file is missing"));
    // In a folder of its own: the usual mistake when a folder is packed.
    CHECK(says(why(test::build_zip({{.name = "my-mod/mod.json", .data = {}}})), "does not belong"));
    for (const char* name :
         {"../../evil.json", "C:/evil.json", "rules/run.exe", "game.sav", "scripts/a.lua", "rules/A.json"}) {
        INFO(name);
        CHECK(says(why(test::build_zip(with({{.name = name, .data = test::bytes_of("x")}}))), "does not belong"));
    }
    CHECK(says(why(test::build_zip(with({{.name = "saves/", .data = {}}}))), "folder does not belong"));
    CHECK(says(why(test::build_zip(with({{.name = "rules/a.json", .data = test::bytes_of("1")},
                                         {.name = "rules/a.json", .data = test::bytes_of("2")}}))),
               "twice"));
    // More files than allowed, and one that is too large.
    Items many;
    for (std::size_t i = 0; i < package::kMostEntries; ++i) {
        many.push_back({.name = "rules/" + std::to_string(i) + ".json", .data = {}});
    }
    CHECK(says(why(test::build_zip(with(many))), "501 files"));
    CHECK(says(
        why(test::build_zip(with({{.name = "rules/a.json", .data = std::vector<std::uint8_t>((1U << 20) + 1, 'a')}}))),
        "1048577 bytes, at most 1048576"));
    // A wrong sum is told when the file is read.
    const auto damaged = open(test::build_zip(with({}), 1));
    REQUIRE(damaged.has_value());
    CHECK(says((*damaged)->read("mod.json").error().sentence(Language::german), "beschädigt"));
}

TEST_CASE("package: an archive whose parts say two things is refused", "[package]") {
    const auto good = test::build_zip(with({{.name = "rules/a.json", .data = test::bytes_of("numbers")}}));
    CHECK(why(good).empty());
    // Behind the end, and before the beginning.
    auto bytes = good;
    bytes.push_back('x');
    CHECK(says(why(bytes), "behind the end"));
    // The local header of the second file: name, size, sum, method.
    const auto found = std::ranges::search(good, test::bytes_of("rules/a.json"));
    const auto name = static_cast<std::size_t>(found.begin() - good.begin());
    for (const std::size_t at : {name, name - 8, name - 12, name - 16, name - 22}) {
        bytes = good;
        bytes[at] ^= 1U;
        INFO("byte " << at);
        CHECK(says(why(bytes), "two different ways"));
    }
    // Both entries of the directory lead to the first file.
    bytes = good;
    const auto directory = std::ranges::search(good, std::vector<std::uint8_t>{'P', 'K', 1, 2});
    const auto second = static_cast<std::size_t>(directory.begin() - good.begin()) + 46 + 8;
    REQUIRE(bytes[second] == 'P');
    for (std::size_t k = 0; k < 4; ++k) {
        bytes[second + 42 + k] = 0;
    }
    CHECK(says(why(bytes), "shares its place"));
    // A few packed bytes that would become very many.
    auto growing =
        with({{.name = "sounds/1.wav", .data = std::vector<std::uint8_t>(200'000, 0), .deflated = {1, 2, 3}}});
    CHECK(says(why(test::build_zip(growing)), "3 packed bytes would become 200000"));
}

TEST_CASE("package: an author's folder is read, what does not belong into it is left alone", "[package]") {
    const fs::path root = test::unique_root("openmoo2-package");
    const auto write = [&](const char* name, std::string_view text) {
        fs::create_directories((root / name).parent_path());
        std::ofstream(root / name, std::ios::binary) << text;
    };
    CHECK_FALSE(Archive::open(kFormat, root / "none"));
    write("text/en.json", "{}");
    CHECK(Archive::open(kFormat, root).error().file == "mod.json");
    write("mod.json", "main");
    write("rules/a.json", "numbers");
    write("rules/deep/b.json", "x");
    write("notes.txt", "x");
    write(".git/config", "x");
    write("pictures/buffer0/1.png", "p");
    const auto folder = Archive::open(kFormat, root);
    REQUIRE(folder.has_value());
    CHECK((*folder)->files().size() == 4);
    CHECK((*folder)->read("rules/a.json").value() == "numbers");
    CHECK((*folder)->sha256().empty());
    // He hears of what is left alone, but for what belongs to other programs (#1659).
    write("rules/b.json.txt", "x");
    write("Music/1.wav", "x");
    CHECK(Archive::open(kFormat, root).value()->passed_over() ==
          std::vector<std::string>{"Music/", "notes.txt", "rules/b.json.txt", "rules/deep/"});
    // A main file whose real ending nobody sees is named.
    fs::rename(root / "mod.json", root / "Mod.json.txt");
    const auto hidden = Archive::open(kFormat, root);
    REQUIRE_FALSE(hidden.has_value());
    CHECK(hidden.error().text.en == "the file is missing; here lies \"Mod.json.txt\", which must be called mod.json");
    // Links are not followed, and the message does not ask for the name they have. Windows may refuse to make one.
    std::error_code no_link;
    fs::create_symlink(root / "Mod.json.txt", root / "mod.json", no_link);
    if (!no_link) {
        CHECK(Archive::open(kFormat, root).error().text.en ==
              "the file is a link, and links are not followed: put the file itself here");
        fs::remove(root / "mod.json");
    }
    fs::rename(root / "Mod.json.txt", root / "mod.json");
    fs::create_symlink(root / "mod.json", root / "rules" / "linked.json", no_link);
    if (!no_link) {
        CHECK(std::ranges::count(Archive::open(kFormat, root).value()->passed_over(), "rules/linked.json (link)") == 1);
        fs::remove(root / "rules" / "linked.json");
    }
    // A name that is no text has a sign in its place.
#ifdef _WIN32
    const fs::path no_text{std::wstring{L'\xD800'} + L".json"};
#else
    const fs::path no_text{"\xFF.json"};
#endif
    std::ofstream(root / "rules" / no_text) << "x";
    if (std::error_code none; fs::exists(root / "rules" / no_text, none)) {
        CHECK(std::ranges::count(Archive::open(kFormat, root).value()->passed_over(), "rules/?") == 1);
        fs::remove(root / "rules" / no_text);
    }
    // The same as a file.
    const auto bytes = test::build_zip(with({}));
    std::ofstream(root / "x.omtest", std::ios::binary)
        .write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    CHECK(Archive::open(kFormat, root / "x.omtest").has_value());
    fs::remove_all(root);
}

TEST_CASE("package: the head, and every mistake in it with its line", "[package]") {
    const auto read = [](const std::string& text) {
        std::vector<package::Problem> problems;
        const package::Fields fields("mod.json", problems);
        const JsonParseResult parsed = parse_json(text);
        REQUIRE(parsed.value);
        const package::Head head = package::read_head(*parsed.value, fields);
        return std::pair{head, problems};
    };
    const auto [head, none] = read(R"({"package": {"id": "a.b", "version": "1.2.3", "title": "title",
        "summary": "summary", "authors": [{"name": "Ä", "role": "author"}], "licence": "CC0-1.0",
        "languages": ["en", "de"], "default_language": "en", "needs_game": "0.1.0", "based_on": ["x"],
        "needs_mods": [{"id": "c.d", "version": "2.0.0"}]}})");
    CHECK(none.empty());
    CHECK(head.id == "a.b");
    CHECK(head.version.text() == "1.2.3");
    CHECK(head.needs_mods.at(0).id == "c.d");
    CHECK(head.needs_game->text() == "0.1.0");

    const auto [broken, all] = read(
        "{\"package\": {\n\"id\": \"A\",\n\"version\": 1,\n\"title\": \"No Name\",\n\"authors\": [],\n"
        "\"licence\": \"a\\u202Eb\",\n\"languages\": [\"en\"],\n\"default_language\": \"de\",\n\"colour\": 1,\n"
        "\"needs_mods\": [{\"id\": \"c.d\", \"version\": \"1.0.0\", \"sha256\": \"12\"}]}}");
    std::vector<std::uint32_t> lines;
    for (const package::Problem& p : all) {
        INFO(p.sentence(Language::english));
        CHECK_FALSE(p.warning);
        CHECK(p.text.en != p.text.de);
        lines.push_back(p.line);
    }
    std::ranges::sort(lines);
    CHECK(lines == std::vector<std::uint32_t>{2, 3, 4, 5, 6, 8, 9, 10});
}

TEST_CASE("package: a file of another or a newer format", "[package]") {
    const auto read = [](const std::string& text) {
        std::vector<package::Problem> problems;
        package::Fields fields("mod.json", problems);
        const JsonParseResult parsed = parse_json(text);
        REQUIRE(parsed.value);
        const bool good = fields.format(*parsed.value, "openmoo2-test", 1, 0);
        constexpr std::array<std::string_view, 2> kKnown{"format", "format_version"};
        fields.only(*parsed.value, {}, kKnown);
        return std::pair{good, problems};
    };
    CHECK(read(R"({"format": "openmoo2-test", "format_version": "1.0"})") ==
          std::pair{true, std::vector<package::Problem>{}});
    CHECK_FALSE(read(R"({"format": "openmoo2-campaign", "format_version": "1.0"})").first);
    CHECK_FALSE(read(R"({"format": "openmoo2-test", "format_version": "2.0"})").first);
    CHECK_FALSE(read(R"({"format": "openmoo2-test", "format_version": 1})").first);
    CHECK_FALSE(read(R"({"format": "openmoo2-test"})").first);
    // What a newer minor version has more is only a warning.
    const auto newer = read(R"({"format": "openmoo2-test", "format_version": "1.4", "shiny": 1})");
    CHECK(newer.first);
    CHECK(newer.second.size() == 2);
    CHECK_FALSE(package::has_mistake(newer.second));
    CHECK(package::has_mistake(read(R"({"format": "openmoo2-test", "format_version": "1.0", "shiny": 1})").second));
}

TEST_CASE("package: many warnings never hide a mistake", "[package]") {
    std::vector<package::Problem> problems;
    for (std::size_t i = 0; i < 3 * package::kMostProblems; ++i) {
        package::tell(problems, {.warning = true, .text = {"w", "w"}});
    }
    package::tell(problems, {.text = {"m", "m"}});
    CHECK(problems.size() == package::kMostProblems + 1);
    CHECK(package::has_mistake(problems));
}

TEST_CASE("package: words of an author", "[package]") {
    std::vector<package::Problem> problems;
    package::Words words;
    words.read("en", R"({"title": "Busy Yards", "two": "a\nb"})", "text/en.json", problems);
    words.read("de", R"({"title": "Fleißige Werften"})", "text/de.json", problems);
    CHECK(problems.empty());
    CHECK(words.find("title", "de", "en") == "Fleißige Werften");
    CHECK(words.find("two", "de", "en") == "a\nb");
    CHECK(words.find("three", "de", "en") == "three");
    words.read("fr", R"({"title": "a\u200Bb"})", "text/fr.json", problems);
    CHECK(problems.size() == 1);
    CHECK_FALSE(words.has("title", "fr"));  // a file with a mistake gives nothing
}
