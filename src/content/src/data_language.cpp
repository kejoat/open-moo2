// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/content/data_language.hpp"

#include <algorithm>
#include <cstddef>
#include <fstream>
#include <iterator>
#include <system_error>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/utf8.hpp"

namespace openmoo2::content {
namespace {

namespace fs = std::filesystem;

constexpr std::array<LanguageFiles, kDataLanguages> kFiles{
    {{"ESTRINGS.LBX", "FONTS.LBX", "HESTRNGS.LBX", "DIPLOMSE.LBX", {"RSTRING0.LBX", "HERODATA.LBX", "EVENTMSE.LBX"}},
     {"ESTRGERM.LBX", "FONTSG.LBX", "HGSTRNGS.LBX", "DIPLOMSG.LBX", {"RSTRING1.LBX", "HERODATG.LBX", "EVENTMSG.LBX"}},
     {"ESTRFREN.LBX", "FONTSF.LBX", "HFSTRNGS.LBX", "DIPLOMSF.LBX", {"RSTRING2.LBX", "HERODATF.LBX", "EVENTMSF.LBX"}},
     {"ESTRSPAN.LBX", "FONTSS.LBX", "HSSTRNGS.LBX", "DIPLOMSS.LBX", {"RSTRING3.LBX", "HERODATS.LBX", "EVENTMSS.LBX"}},
     {"ESTRITAL.LBX", "FONTSI.LBX", "HISTRNGS.LBX", "DIPLOMSI.LBX", {"RSTRING4.LBX", "HERODATI.LBX", "EVENTMSI.LBX"}}}};

// The order in which a language is taken when nothing else decides; until #1565 the only rule.
constexpr std::array<DataLanguage, kDataLanguages> kOrder{
    DataLanguage::german, DataLanguage::french, DataLanguage::spanish, DataLanguage::italian, DataLanguage::english};

std::optional<DataLanguage> language_of_number(unsigned number) {
    return number < kDataLanguages ? std::optional{static_cast<DataLanguage>(number)} : std::nullopt;
}

// The file of a folder with this name in any letter case.
fs::path file_in(const fs::path& folder, std::string_view name) {
    std::error_code ec;
    for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code ec2;
        if (it->is_regular_file(ec2) && to_upper_ascii(listed_name(it->path()).value_or("")) == name) {
            return it->path();
        }
    }
    return {};
}

// The first `most` bytes of a file; empty when it cannot be read.
std::vector<std::uint8_t> bytes_of(const fs::path& file, std::size_t most) {
    std::ifstream in(file, std::ios::binary);
    std::vector<std::uint8_t> out;
    std::array<char, 4096> part{};
    while (in && out.size() < most) {
        in.read(part.data(), static_cast<std::streamsize>(part.size()));
        const auto got = static_cast<std::size_t>(in.gcount());
        std::ranges::transform(part.begin(), part.begin() + static_cast<std::ptrdiff_t>(got), std::back_inserter(out),
                               [](char c) { return static_cast<std::uint8_t>(c); });
    }
    return out;
}

}  // namespace

const LanguageFiles& language_files(DataLanguage language) noexcept {
    const auto n = static_cast<std::size_t>(language);
    return kFiles[n < kFiles.size() ? n : 0];
}

bool has_language(const HasFile& there, DataLanguage language) {
    if (language == DataLanguage::english) {  // the oldest data have none of the named files, and only this language
        return there(language_files(language).e_strings) || std::ranges::none_of(kOrder, [&there](DataLanguage l) {
                   return l != DataLanguage::english && has_language(there, l);
               });
    }
    if (language == DataLanguage::automatic) {
        return false;
    }
    const LanguageFiles& f = language_files(language);
    return there(f.e_strings) || (there(f.fonts) && there(f.h_strings));
}

std::vector<DataLanguage> languages_to_choose(const HasFile& there) {
    std::vector<DataLanguage> out;
    for (std::size_t n = 0; n < kDataLanguages; ++n) {
        const auto language = static_cast<DataLanguage>(n);
        const LanguageFiles& f = language_files(language);
        // Not the fonts: without a language's own file the game takes the English ones (ui::Assets).
        if (there(f.e_strings) && there(f.h_strings) && std::ranges::all_of(f.others, there)) {
            out.push_back(language);
        }
    }
    return out;
}

LanguageAnswer language_of_data(const HasFile& there, DataLanguage chosen, std::optional<DataLanguage> original,
                                std::string_view computer) {
    if (chosen != DataLanguage::automatic && has_language(there, chosen)) {
        return {chosen, LanguageReason::chosen};
    }
    if (original && has_language(there, *original)) {
        return {*original, LanguageReason::original};
    }
    // The computer's language is not taken when only a part of it is there and another one is whole: nobody has asked
    // for it, and the game would start with a file missing (#1980). Then the first whole one goes in.
    if (const auto own = data_language_of(computer); own && has_language(there, *own)) {
        const std::vector<DataLanguage> whole = languages_to_choose(there);
        if (whole.empty() || std::ranges::find(whole, *own) != whole.end()) {
            return {*own, LanguageReason::computer};
        }
        for (const DataLanguage language : kOrder) {
            if (std::ranges::find(whole, language) != whole.end()) {
                return {language, LanguageReason::order};
            }
        }
    }
    for (const DataLanguage language : kOrder) {
        if (has_language(there, language)) {
            return {language, LanguageReason::order};
        }
    }
    return {DataLanguage::english, LanguageReason::order};
}

DataLanguage language_before_the_choice(const HasFile& there) {
    return language_of_data(there, DataLanguage::automatic, {}, {}).language;
}

std::optional<DataLanguage> language_of_program(std::span<const std::uint8_t> program) {
    // The routine that reads the installer's file ends: number -> variable, jump over "variable = 0", and then sets the
    // variable to a fixed number (docs/re/setup.md "Language"). The address of the variable differs between the builds,
    // but is the same three times.
    constexpr std::size_t kLength = 22, kFirst = 2, kSecond = 10, kThird = 17, kNumber = 21, kAddress = 4;
    const auto same = [&program](std::size_t a, std::size_t b) {
        return std::ranges::equal(program.subspan(a, kAddress), program.subspan(b, kAddress));
    };
    for (std::size_t at = 0; at + kLength <= program.size(); ++at) {
        if (program[at] != 0x88 || program[at + 1] != 0x0D) {
            continue;
        }
        const auto p = program.subspan(at, kLength);
        if (p[6] == 0xEB && p[7] == 0x07 && p[8] == 0xC6 && p[9] == 0x05 && p[14] == 0 && p[15] == 0xC6 &&
            p[16] == 0x05 && same(at + kFirst, at + kSecond) && same(at + kFirst, at + kThird)) {
            return language_of_number(p[kNumber]);
        }
    }
    return std::nullopt;
}

std::optional<DataLanguage> language_of_installed_copy(const fs::path& folder) {
    constexpr std::size_t kLargestProgram = 8ULL * 1024 * 1024;
    if (const fs::path program = file_in(folder, "ORION2.EXE"); !program.empty()) {
        if (const auto found = language_of_program(bytes_of(program, kLargestProgram))) {
            OPENMOO2_LOG_DEBUG("content", "the original in {} starts in '{}'", log::path_str(folder),
                               data_language_word(*found).code);
            return found;
        }
    }
    if (const fs::path answer = file_in(folder, "LANGUAGE.INI"); !answer.empty()) {
        const std::vector<std::uint8_t> text = bytes_of(answer, 1);  // one digit
        const auto found =
            !text.empty() && text.front() >= '0' ? language_of_number(text.front() - unsigned{'0'}) : std::nullopt;
        OPENMOO2_LOG_DEBUG("content", "the installer of {} wrote language {}", log::path_str(folder),
                           found ? data_language_word(*found).code : "unknown");
        return found;
    }
    return std::nullopt;
}

std::string computer_language() {
    const auto two_letters = [](std::string_view name) {
        std::string out;
        for (const char c : name.substr(0, 2)) {
            out += c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
        }
        return out;
    };
    for (const char* name : {"OPENMOO2_LANGUAGE", "LC_ALL", "LC_MESSAGES", "LANG"}) {
        if (const std::string v = environment_variable(name); !v.empty() && v != "C" && v != "POSIX") {
            return two_letters(v);
        }
    }
#if defined(_WIN32)
    wchar_t locale[LOCALE_NAME_MAX_LENGTH] = {};
    if (GetUserDefaultLocaleName(locale, LOCALE_NAME_MAX_LENGTH) > 2 && locale[0] < 0x80 && locale[1] < 0x80) {
        return two_letters(std::string{static_cast<char>(locale[0]), static_cast<char>(locale[1])});
    }
#endif
    return {};
}

bool has_polish_file(const HasFile& there) {
    return there("ESTRPOLI.LBX");
}

}  // namespace openmoo2::content
