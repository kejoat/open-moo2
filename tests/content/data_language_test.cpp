// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Which language the texts of a copy with several are shown in (#1565). Made-up folders, no game data.
#include "openmoo2/content/data_language.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <format>
#include <fstream>
#include <initializer_list>
#include <set>
#include <string>
#include <vector>

#include "../test_tmp.hpp"
#include "older_copy_fixture.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/edition.hpp"
#include "openmoo2/content/first_start.hpp"
#include "openmoo2/content/importer.hpp"

namespace fs = std::filesystem;
namespace c = openmoo2::content;
using openmoo2::DataLanguage;
using Languages = std::vector<DataLanguage>;

namespace {

constexpr std::initializer_list<DataLanguage> kAll{DataLanguage::english, DataLanguage::german, DataLanguage::french,
                                                   DataLanguage::spanish, DataLanguage::italian};

// The names of every file of these languages.
std::set<std::string, std::less<>> files_of(std::initializer_list<DataLanguage> languages) {
    std::set<std::string, std::less<>> out;
    for (const DataLanguage language : languages) {
        const c::LanguageFiles& f = c::language_files(language);
        for (const std::string_view name : {f.e_strings, f.fonts, f.h_strings, f.audience}) {
            out.emplace(name);
        }
        out.insert(f.others.begin(), f.others.end());
    }
    return out;
}

void write(const fs::path& file, std::string_view bytes) {
    std::ofstream(file, std::ios::binary) << bytes;
}

// A folder with those files, and one the edition's hint does not come from.
fs::path folder_with(const std::string& name, const std::set<std::string, std::less<>>& files) {
    const fs::path dir = openmoo2::test::unique_root(name);
    fs::create_directories(dir);
    for (const std::string& file : files) {
        write(dir / file, "x");
    }
    return dir;
}

// The end of the original's routine that decides, with the number `language` (an address of our own).
std::string program_of(char language, bool other_address = false) {
    const std::string address{"\x11\x22\x02\x00", 4};
    const std::string last = other_address ? std::string{"\x12\x22\x02\x00", 4} : address;
    return std::string(300, '\x88') + "\x88\x0D" + address + "\xEB\x07\xC6\x05" + address + std::string(1, '\0') +
           "\xC6\x05" + last + std::string(1, language) + std::string(100, '\x01');
}

// The computer's language, as the player's environment says it.
class Computer {
public:
    explicit Computer(const char* language) { set(language); }
    Computer(const Computer&) = delete;
    Computer& operator=(const Computer&) = delete;
    Computer(Computer&&) = delete;
    Computer& operator=(Computer&&) = delete;
    ~Computer() { set(""); }

private:
    static void set(const char* language) {
#if defined(_WIN32)
        _putenv_s("OPENMOO2_LANGUAGE", language);
#else
        setenv("OPENMOO2_LANGUAGE", language, 1);
#endif
    }
};

}  // namespace

TEST_CASE("data language: choice, then the original, then the computer, then the old order", "[content][language]") {
    const auto files = files_of(kAll);
    const c::HasFile there = [&files](std::string_view name) { return files.contains(name); };
    const auto answer = [&](DataLanguage chosen, std::optional<DataLanguage> original, std::string_view computer) {
        return c::language_of_data(there, chosen, original, computer);
    };
    for (const DataLanguage language : kAll) {
        CHECK(answer(language, DataLanguage::french, "es").language == language);
        CHECK(answer(DataLanguage::automatic, language, "es").language == language);
        CHECK(answer(DataLanguage::automatic, {}, openmoo2::data_language_word(language).code).language == language);
    }
    CHECK(answer(DataLanguage::german, DataLanguage::french, "es").reason == c::LanguageReason::chosen);
    CHECK(answer(DataLanguage::automatic, DataLanguage::french, "es").reason == c::LanguageReason::original);
    CHECK(answer(DataLanguage::automatic, {}, "es").reason == c::LanguageReason::computer);
    CHECK(answer(DataLanguage::automatic, {}, "pl").language == DataLanguage::german);
    CHECK(answer(DataLanguage::automatic, {}, "pl").reason == c::LanguageReason::order);
}

TEST_CASE("data language: a language the data do not have is never taken", "[content][language]") {
    const auto files = files_of({DataLanguage::english, DataLanguage::spanish});
    const c::HasFile there = [&files](std::string_view name) { return files.contains(name); };
    CHECK(c::language_of_data(there, DataLanguage::german, DataLanguage::french, "it").language ==
          DataLanguage::spanish);
    CHECK(c::language_of_data(there, DataLanguage::english, DataLanguage::french, "it").language ==
          DataLanguage::english);
    CHECK(c::languages_to_choose(there) == Languages{DataLanguage::english, DataLanguage::spanish});
    // Data from before 1.3 have none of the files of any language.
    const c::HasFile none = [](std::string_view) { return false; };
    CHECK(c::language_of_data(none, DataLanguage::automatic, {}, "de").language == DataLanguage::english);
}

TEST_CASE("data language: the computer's language is not taken when only a part of it is there (#1980)",
          "[content][language]") {
    auto files = files_of(kAll);
    for (const std::string_view name : c::needed_files()) {
        files.emplace(name);
    }
    const c::HasFile there = [&files](std::string_view name) { return files.contains(name); };
    const auto answer = [&there](std::string_view computer) {
        return c::language_of_data(there, DataLanguage::automatic, {}, computer);
    };
    CHECK(answer("fr").language == DataLanguage::french);
    files.erase("RSTRING2.LBX");
    CHECK(answer("fr").language == DataLanguage::german);
    CHECK(answer("fr").reason == c::LanguageReason::order);
    CHECK(answer("es").language == DataLanguage::spanish);
    // Chosen, or what the original of the copy starts in: the game says what it lacks.
    CHECK(c::language_of_data(there, DataLanguage::french, {}, "de").language == DataLanguage::french);
    CHECK(c::language_of_data(there, DataLanguage::automatic, DataLanguage::french, "de").language ==
          DataLanguage::french);
}

// The rule over every combination: a whole language goes before a partly one, a game that ran in a language before
// goes on in it, and another one than before comes only with a reason that is true. A language is whole, partly (a file
// every game needs is missing), without its font file only, or gone.
TEST_CASE("data language: a whole language goes before a partly one, in every combination (#1980)",
          "[content][language]") {
    enum State { whole, partly, no_font, gone };
    const Languages languages(kAll);
    std::size_t looked_at = 0;
    std::vector<std::string> wrong;
    for (unsigned set = 0; set < 1024; ++set) {  // four states of five languages
        std::array<State, 5> state{};
        std::set<std::string, std::less<>> files;
        for (std::size_t n = 0; n < 5; ++n) {
            state.at(n) = static_cast<State>((set >> (2 * n)) & 3U);
            const c::LanguageFiles& f = c::language_files(languages[n]);
            if (state.at(n) == gone) {
                continue;
            }
            files.insert({std::string{f.e_strings}, std::string{f.h_strings}});
            files.insert(f.others.begin(), f.others.end());
            if (state.at(n) == partly) {
                files.erase(std::string{f.others[0]});
            }
            if (state.at(n) != no_font) {
                files.emplace(f.fonts);
            }
        }
        const c::HasFile there = [&files](std::string_view name) { return files.contains(name); };
        const auto is_whole = [&state](DataLanguage l) {
            const State s = state.at(static_cast<std::size_t>(l));
            return s == whole || s == no_font;
        };
        const bool any_whole = std::ranges::any_of(languages, is_whole);
        const DataLanguage before = c::language_before_the_choice(there);
        for (const char* computer : {"en", "de", "fr", "es", "it", "pl"}) {
            for (std::size_t setting = 0; setting <= 5; ++setting) {
                const DataLanguage chosen = setting < 5 ? languages[setting] : DataLanguage::automatic;
                const auto got = c::language_of_data(there, chosen, {}, computer);
                const auto own = openmoo2::data_language_of(computer);
                ++looked_at;
                bool right = true;
                if (chosen != DataLanguage::automatic && c::has_language(there, chosen)) {
                    right = got.language == chosen && got.reason == c::LanguageReason::chosen;
                } else if (own && is_whole(*own)) {
                    right = got.language == *own && got.reason == c::LanguageReason::computer;
                } else if (own && c::has_language(there, *own)) {  // partly: a whole one, if there is any
                    right = any_whole ? is_whole(got.language) : got.language == *own;
                    right = right && (!is_whole(before) || got.language == before);
                } else {
                    right = got.language == before;
                }
                // Another language than before, and not by choice: the computer's, or the one before is not whole.
                if (got.language != before && got.reason == c::LanguageReason::order) {
                    right = right && !is_whole(before);
                }
                if (!right) {
                    wrong.push_back(std::format("set {} computer {} setting {}: {}", set, computer, setting,
                                                openmoo2::data_language_word(got.language).code));
                }
            }
        }
    }
    CHECK(looked_at == 1024U * 6U * 6U);
    INFO(wrong.size() << " wrong, the first: " << (wrong.empty() ? "" : wrong.front()));
    CHECK(wrong.empty());
}

TEST_CASE("data language: a missing file counts for the language that is played only", "[content][language]") {
    auto files = files_of(kAll);
    for (const std::string_view name : c::needed_files()) {
        files.emplace(name);
    }
    const c::HasFile there = [&files](std::string_view name) { return files.contains(name); };
    CHECK(c::needed_files_missing(there, DataLanguage::french).empty());
    files.erase("ESTRGERM.LBX");
    files.erase("DIPLOMSG.LBX");
    CHECK(c::needed_files_missing(there, DataLanguage::french).empty());
    CHECK(c::needed_files_missing(there, DataLanguage::german) == std::vector<std::string>{"ESTRGERM.LBX"});
    CHECK(c::languages_to_choose(there) ==
          Languages{DataLanguage::english, DataLanguage::french, DataLanguage::spanish, DataLanguage::italian});
    const auto talks = [&](DataLanguage language) {
        const auto late = c::late_files_missing(there, language);
        return std::ranges::count_if(late, [](const c::LateFile& f) { return f.name.starts_with("DIPLOMS"); });
    };
    CHECK(talks(DataLanguage::german) == 1);
    CHECK(talks(DataLanguage::french) == 0);
    // Chosen all the same, the game says what it lacks and does not go on in another language.
    CHECK(c::language_of_data(there, DataLanguage::german, {}, "").language == DataLanguage::german);
}

TEST_CASE("data language: the program of an installed copy says what it starts in", "[content][language]") {
    const auto of = [](const std::string& program) {
        return c::language_of_program(std::vector<std::uint8_t>(program.begin(), program.end()));
    };
    for (const DataLanguage language : kAll) {
        CHECK(of(program_of(static_cast<char>(language))) == language);
    }
    CHECK_FALSE(of(program_of(5)));  // no language of ours
    CHECK_FALSE(of(program_of(2, true)));
    CHECK_FALSE(of(""));
    CHECK_FALSE(of(program_of(2).substr(0, 315)));  // cut off

    const fs::path dir = folder_with("language-installed", files_of(kAll));
    CHECK_FALSE(c::language_of_installed_copy(dir));
    write(dir / "LANGUAGE.INI", std::string{"3\0", 2});  // what the installer writes
    CHECK(c::language_of_installed_copy(dir) == DataLanguage::spanish);
    write(dir / "Orion2.exe", program_of(4));  // the program does not ask that file
    CHECK(c::language_of_installed_copy(dir) == DataLanguage::italian);
    write(dir / "Orion2.exe", "another program");
    CHECK(c::language_of_installed_copy(dir) == DataLanguage::spanish);
    write(dir / "LANGUAGE.INI", "9");
    CHECK_FALSE(c::language_of_installed_copy(dir));
    CHECK_FALSE(c::language_of_installed_copy(dir / "nothing"));
}

TEST_CASE("data language: a data folder takes the language of its copy until the player chooses one",
          "[content][language]") {
    const Computer computer("es");
    const fs::path dir = folder_with("language-folder", files_of(kAll));
    const auto language = [&dir](DataLanguage chosen) {
        c::DataFiles files(dir);
        files.choose_language(chosen);
        return files.language();
    };
    CHECK(language(DataLanguage::automatic) == DataLanguage::spanish);  // the computer's
    write(dir / "ORION2.EXE", program_of(2));
    CHECK(language(DataLanguage::automatic) == DataLanguage::french);
    CHECK(language(DataLanguage::german) == DataLanguage::german);
    CHECK(language(DataLanguage::english) == DataLanguage::english);
    // An import: the edition says it, or what was seen in the folder it came from.
    const auto manifest = [&dir](const std::string& edition, const std::string& seen) {
        write(dir / c::kManifestName, "{\n  \"format\": 1,\n  \"edition\": \"" + edition +
                                          "\",\n  \"original_language\": \"" + seen + "\",\n  \"files\": [\n  ]\n}\n");
    };
    manifest("cd-1.31", "");
    write(dir / "ORION2.EXE", program_of(4));  // not asked any more
    CHECK(language(DataLanguage::automatic) == DataLanguage::french);
    manifest("cd-1.30", "");
    CHECK(language(DataLanguage::automatic) == DataLanguage::german);
    manifest("cd-1.31", "it");
    CHECK(language(DataLanguage::automatic) == DataLanguage::italian);
    manifest("", "");
    CHECK(language(DataLanguage::automatic) == DataLanguage::spanish);
}

TEST_CASE("data language: an import keeps what the installed copy starts in", "[content][language][import]") {
    namespace o = openmoo2::test::older;
    const fs::path root = o::scratch("language-import");
    o::make_folder(root / "game", o::cd_131());
    write(root / "game" / "ORION2.EXE", program_of(1));
    c::ImportOptions options;
    options.source = root / "game";
    options.data_dir = root / "data";
    options.scratch_dir = root / "scratch";
    const c::ImportResult result = c::import_data(options, o::table());
    CHECK(result.detection.original_language == "de");
    CHECK(c::original_language_known(o::table(), result.detection));
    CHECK(c::read_manifest(root / "data").original_language == "de");

    // Without the program the edition says it; an older box with a patch leaves it open.
    fs::remove(root / "game" / "ORION2.EXE");
    CHECK(c::original_language_of(c::detect(root / "game", o::table())) == DataLanguage::french);
    o::make_folder(root / "patched", o::laid_over(o::cd_130(), o::patch_en()));
    const c::Detection patched = c::detect(root / "patched", o::table());
    CHECK(c::original_language_of(patched) == DataLanguage::german);
    CHECK_FALSE(c::original_language_known(o::table(), patched));
}
