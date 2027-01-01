// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The files of a campaign from a folder or a save (package.hpp).
#include "openmoo2/campaign/package.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <optional>
#include <system_error>

#include "checks.hpp"
#include "openmoo2/campaign/script.hpp"
#include "openmoo2/core/json.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/read_file.hpp"
#include "openmoo2/core/sha256.hpp"
#include "openmoo2/core/utf8.hpp"

namespace openmoo2::campaign {
namespace {

constexpr std::string_view kMain = "campaign.json", kTextFolder = "text/", kTextEnding = ".json";
constexpr std::size_t kMostTextFiles = 30;
constexpr std::size_t kMostFiles = kMostTextFiles + 2;  // campaign.json and the script

// The largest size of a file.
std::size_t most_bytes(std::string_view name) {
    return name == kScriptFile ? scripting::kMaxScriptBytes : kMaxTextFile;
}

// The language of "text/en.json", nothing for any other name.
std::optional<std::string_view> text_language(std::string_view name) {
    if (!name.starts_with(kTextFolder) || !name.ends_with(kTextEnding) ||
        name.size() <= kTextFolder.size() + kTextEnding.size()) {
        return std::nullopt;
    }
    name.remove_prefix(kTextFolder.size());
    name.remove_suffix(kTextEnding.size());
    return is_language(name) ? std::optional{name} : std::nullopt;
}

// "campaign.json: the file cannot be read" in a language.
std::string not_read(std::string_view name, const ReadError& error, bool german) {
    return std::format("{}: {}", name, german ? error.text_de() : error.text());
}

// A whole file, not larger than it may be; `name` is what the message calls it.
Expected<std::string, std::string> read_file(const std::filesystem::path& path, std::string_view name, bool german) {
    auto text = openmoo2::read_file_text(path, most_bytes(name), kPatience);
    if (!text) {
        return Unexpected{not_read(name, text.error(), german)};
    }
    return std::move(*text);
}

// Whether somebody meant a file of texts by this name: "en.json.txt", "english.json", "de.txt".
bool meant_for_texts(std::string_view file) {
    return is_language(file.substr(0, file.find('.'))) || file.find(".json") != std::string_view::npos ||
           file.find(".JSON") != std::string_view::npos;
}

// Notes a file or folder that is not read.
void pass_over(PackageFiles& files, const std::string& name) {
    constexpr std::size_t kMost = 10;
    // What a program that was stopped while writing has left behind is nobody's text.
    if (files.passed_over.size() < kMost && !name.ends_with(".tmp")) {
        files.passed_over.push_back(name);
    }
}

// The script as a text: nothing of it runs here, for the player has not said yes to it yet. A saved game goes on
// without a script that this program does not take (parse_script), so for it this is only a warning.
void check_script(const Campaign& campaign, const PackageFiles& files, std::vector<Problem>& problems, FilesFrom from) {
    const std::string* text = files.find(kScriptFile);
    if (campaign.script.empty()) {
        if (text != nullptr && room_for(problems, true)) {
            problems.push_back(
                {.warning = true,
                 .file = std::string{kScriptFile},
                 .text =
                     std::format("campaign.json does not name it (\"script\": \"{}\"): it is not used", kScriptFile),
                 .text_de = std::format("campaign.json nennt es nicht (\"script\": \"{}\"): Es wird nicht benutzt",
                                        kScriptFile)});
        }
        return;
    }
    if (!room_for(problems, false)) {
        return;
    }
    if (text == nullptr) {
        problems.push_back({.warning = from == FilesFrom::save,  // the saved game goes on without it
                            .file = std::string{kScriptFile},
                            .text = "campaign.json names it, but the file is missing",
                            .text_de = "campaign.json nennt es, aber die Datei fehlt"});
    } else if (const std::string why = scripting::check_script_text(*text); !why.empty()) {
        problems.push_back(script_problem(why, from == FilesFrom::save));
    }
}

// Numbers of 32 bits, low byte first, and texts with their length in front.
void put32(std::vector<std::uint8_t>& out, std::size_t value) {
    for (int k = 0; k < 4; ++k) {
        out.push_back(static_cast<std::uint8_t>((value >> (8 * k)) & 0xFFU));
    }
}
void put_text(std::vector<std::uint8_t>& out, std::string_view text) {
    put32(out, text.size());
    out.insert(out.end(), text.begin(), text.end());
}
// The next number or text; false when the bytes end before.
bool take32(std::span<const std::uint8_t>& in, std::size_t& value) {
    if (in.size() < 4) {
        return false;
    }
    value = std::size_t{in[0]} | (std::size_t{in[1]} << 8) | (std::size_t{in[2]} << 16) | (std::size_t{in[3]} << 24);
    in = in.subspan(4);
    return true;
}
bool take_text(std::span<const std::uint8_t>& in, std::string& text) {
    std::size_t size = 0;
    if (!take32(in, size) || size > in.size()) {
        return false;
    }
    text.assign(in.begin(), in.begin() + static_cast<std::ptrdiff_t>(size));
    in = in.subspan(size);
    return true;
}

}  // namespace

const std::string* PackageFiles::find(std::string_view name) const noexcept {
    const auto found = std::ranges::find_if(files, [&](const auto& f) { return f.first == name; });
    return found == files.end() ? nullptr : &found->second;
}

std::string sentences_of(const std::vector<Problem>& problems, bool german) {
    std::string out;
    for (const Problem& p : problems) {
        out += (out.empty() ? "" : "\n") + p.sentence(german);
    }
    return out;
}

std::string text_file_name(std::string_view language) {
    return is_language(language) ? std::format("{}{}{}", kTextFolder, language, kTextEnding) : std::string{};
}

namespace {
std::string too_many_texts(bool german) {
    return german ? std::format("mehr als {} Dateien mit Texten", kMostTextFiles)
                  : std::format("more than {} files of texts", kMostTextFiles);
}
std::string too_large_together(std::uint64_t total, bool german) {
    return german
               ? std::format("die Kampagne hat {} Bytes Textdateien, erlaubt sind höchstens {}", total, kMaxPackedSize)
               : std::format("the campaign has {} bytes of text files, at most {} are allowed", total, kMaxPackedSize);
}
// Why the files are none of a campaign, or too large; one that is missing is no fault here.
std::string fault_of_parts(const PackageFiles& files, bool german) {
    std::size_t total = 0, texts = 0;
    for (const auto& [name, text] : files.files) {
        texts += text_language(name) ? std::size_t{1} : std::size_t{0};
        if (name != kMain && name != kScriptFile && !text_language(name)) {
            return german ? std::format("{} ist keine Datei einer Kampagne", log::untrusted(name, 60))
                          : std::format("{} is no file of a campaign", log::untrusted(name, 60));
        }
        if (text.size() > most_bytes(name)) {
            return german
                       ? std::format("{} hat {} Bytes, erlaubt sind höchstens {}", name, text.size(), most_bytes(name))
                       : std::format("{} has {} bytes, at most {} are allowed", name, text.size(), most_bytes(name));
        }
        total += text.size();
    }
    if (texts > kMostTextFiles) {  // as read_parts() counts: what is written can be opened again (#2787)
        return too_many_texts(german);
    }
    return total <= kMaxPackedSize ? std::string{} : too_large_together(total, german);
}
}  // namespace

std::string fault_of_files(const PackageFiles& files, bool german) {
    return files.find(kMain) == nullptr ? std::format("{} {}", kMain, german ? "fehlt" : "is missing")
                                        : fault_of_parts(files, german);
}

bool is_link(const std::filesystem::path& path) {
    std::error_code ec;
    const std::filesystem::file_type kind = std::filesystem::symlink_status(path, ec).type();
    // Windows has a second kind of link for folders, for which its library has a word of its own.
    return kind != std::filesystem::file_type::none && kind != std::filesystem::file_type::not_found &&
           kind != std::filesystem::file_type::unknown && kind != std::filesystem::file_type::regular &&
           kind != std::filesystem::file_type::directory;
}

Expected<PackageFiles, std::string> read_folder(const std::filesystem::path& path, bool german) {
    std::error_code ec;
    const std::filesystem::path folder = std::filesystem::is_directory(path, ec) ? path : path.parent_path();
    auto out = read_parts(folder, german);
    if (out && out->find(kMain) == nullptr) {
        return Unexpected{not_read(kMain, ReadError{.why = ReadError::Why::missing}, german)};
    }
    return out;
}

Expected<PackageFiles, std::string> read_parts(const std::filesystem::path& folder, bool german) {
    std::error_code ec;
    PackageFiles out;
    // What is behind a link belongs to somebody else: it is not read, and the editor writes nothing there.
    for (const std::string_view name : {kMain, kTextFolder.substr(0, kTextFolder.size() - 1)}) {
        if (is_link(folder / name)) {
            return Unexpected{std::format(
                "{} {}", name,
                german ? "ist eine Verknüpfung zu einem anderen Ort; in den Ordner der Kampagne gehört das Original"
                       : "is a link to another place; the folder of the campaign needs the original")};
        }
    }
    if (auto main = openmoo2::read_file_text(folder / "campaign.json", kMaxTextFile, kPatience)) {
        out.files.emplace_back(kMain, std::move(*main));
    } else if (main.error().why != ReadError::Why::missing) {
        return Unexpected{not_read(kMain, main.error(), german)};
    }
    const std::filesystem::path texts = folder / "text";
    std::size_t languages = 0;
    for (auto it = std::filesystem::directory_iterator(texts, ec); !ec && it != std::filesystem::directory_iterator();
         it.increment(ec)) {
        std::error_code kind;
        const std::string name = std::string{kTextFolder} + listed_name(it->path()).value_or("");
        if (!text_language(name) || is_link(it->path()) || !it->is_regular_file(kind)) {
            if (meant_for_texts(std::string_view{name}.substr(kTextFolder.size()))) {
                pass_over(out, name);
            }
            continue;
        }
        if (++languages > kMostTextFiles) {
            return Unexpected{too_many_texts(german)};
        }
        auto text = read_file(it->path(), name, german);
        if (!text) {
            return Unexpected{text.error()};
        }
        out.files.emplace_back(name, std::move(*text));
    }
    if (ec && ec != std::errc::no_such_file_or_directory) {  // else its texts would count as not written
        return Unexpected{
            std::format("{}: {}", kTextFolder,
                        german ? "der Ordner lässt sich gerade nicht lesen" : "the folder cannot be read now")};
    }
    // A file of texts that lies beside campaign.json, or in a folder with nearly the right name.
    ec.clear();
    for (auto it = std::filesystem::directory_iterator(folder, ec); !ec && it != std::filesystem::directory_iterator();
         it.increment(ec)) {
        std::error_code kind;
        const std::string name = listed_name(it->path()).value_or("");
        const bool texts_here = it->is_directory(kind) && (name == "texts" || name == "Text" || name == "Texts");
        const std::size_t dot = name.find('.');
        const bool of_language = dot != std::string::npos && is_language(std::string_view{name}.substr(0, dot));
        if (of_language || (texts_here && !std::filesystem::is_directory(folder / "text", kind))) {
            pass_over(out, name);
        }
    }
    // The script, a file of its own beside the texts; a link is not followed, as there.
    const std::filesystem::path scripts = folder / "script";
    std::error_code kind;
    if (!is_link(scripts) && !is_link(scripts / "main.lua") &&
        std::filesystem::is_regular_file(scripts / "main.lua", kind)) {
        auto text = read_file(scripts / "main.lua", kScriptFile, german);
        if (!text) {
            return Unexpected{text.error()};
        }
        out.files.emplace_back(kScriptFile, std::move(*text));
    } else {
        for (const char* near : {"main.lua", "scripts/main.lua", "script/main.lua.txt"}) {
            if (std::filesystem::is_regular_file(folder / near, kind)) {
                pass_over(out, near);
            }
        }
    }
    std::ranges::sort(out.passed_over);
    if (std::string fault = fault_of_parts(out, german); !fault.empty()) {
        return Unexpected{std::move(fault)};
    }
    std::ranges::sort(out.files);
    OPENMOO2_LOG_DEBUG("campaign", "{}: {} files", log::path_str(folder), out.files.size());
    return out;
}

const package::Format& campaign_format() noexcept {
    static constexpr std::array<package::Place, 6> kPlaces{{
        {.ending = ".json", .most = kMaxTextFile, .only = "campaign"},
        {.ending = ".txt", .only = "readme"},
        {.ending = ".txt", .only = "licence"},
        {.ending = ".txt", .only = "license"},
        {.folder = kTextFolder, .ending = kTextEnding, .most = kMaxTextFile, .languages = true},
        {.folder = "script/", .ending = ".lua", .most = scripting::kMaxScriptBytes, .only = "main"},
    }};
    static const package::Format kFormat{.name = "openmoo2-campaign",
                                         .major = kFormatMajor,
                                         .minor = kFormatMinor,
                                         .main_file = kMain,
                                         .ending = ".omcampaign",
                                         .the_package = {"the campaign", "die Kampagne"},
                                         .places = kPlaces};
    return kFormat;
}

bool is_packed(const std::filesystem::path& path) {
    std::error_code ec;
    return std::filesystem::is_regular_file(path, ec) && path.filename() != std::filesystem::path{kMain};
}

Expected<PackageFiles, std::string> files_of(const package::Archive& archive, bool german) {
    PackageFiles out;
    out.file_sha256 = archive.sha256();
    const auto played = [](std::string_view name) {
        return name == kMain || name == kScriptFile || text_language(name).has_value();
    };
    std::size_t count = 0;
    std::uint64_t total = 0;
    for (const package::PackedFile& f : archive.files()) {
        if (played(f.name)) {
            ++count;
            total += f.size;
        }
    }
    if (count > kMostFiles) {
        return Unexpected{too_many_texts(german)};
    }
    if (total > kMaxPackedSize) {
        return Unexpected{too_large_together(total, german)};
    }
    for (const package::PackedFile& f : archive.files()) {
        if (!played(f.name)) {
            continue;
        }
        auto text = archive.read(f.name);
        if (!text) {
            return Unexpected{text.error().sentence(german ? Language::german : Language::english)};
        }
        out.files.emplace_back(f.name, std::move(*text));
    }
    if (std::string fault = fault_of_files(out, german); !fault.empty()) {
        return Unexpected{std::move(fault)};
    }
    std::ranges::sort(out.files);
    return out;
}

Expected<PackageFiles, std::string> read_files(const std::filesystem::path& path, bool german) {
    if (!is_packed(path)) {
        return read_folder(path, german);
    }
    const auto archive = package::Archive::open(campaign_format(), path);
    if (!archive) {
        return Unexpected{archive.error().sentence(german ? Language::german : Language::english)};
    }
    auto out = files_of(**archive, german);
    if (out) {
        OPENMOO2_LOG_DEBUG("campaign", "{}: {} files, SHA-256 of the file {}", log::path_str(path), out->files.size(),
                           out->file_sha256);
    }
    return out;
}

std::string title_of(const PackageFiles& files, std::string_view language) {
    const std::string* main = files.find(kMain);
    if (main == nullptr) {
        return {};
    }
    const JsonParseResult parsed = parse_json(*main);
    const JsonValue* head = parsed.value ? parsed.value->find("package") : nullptr;
    const JsonValue* key = head != nullptr ? head->find("title") : nullptr;
    if (key == nullptr || !key->is_string()) {
        return {};
    }
    Texts texts;
    std::vector<Problem> problems;  // who opens the campaign tells them
    for (const auto& [name, text] : files.files) {
        if (const auto of = text_language(name)) {
            texts.read(*of, text, name, problems);
        }
    }
    const JsonValue* own = head->find("default_language");
    const std::string fallback = own != nullptr && own->is_string() ? own->string : std::string{"en"};
    texts.set_default_language(fallback);
    if (!texts.has(key->string, language) && !texts.has(key->string, fallback)) {
        return {};
    }
    return texts.find(key->string, language);
}

Expected<std::shared_ptr<const Package>, std::vector<Problem>> open_package(PackageFiles files, FilesFrom from) {
    std::vector<Problem> problems;
    const std::string* main = files.find(kMain);
    if (main == nullptr) {
        problems.push_back({.file = std::string{kMain},
                            .text = "the file is missing: it must have exactly this name and lie in the folder of the "
                                    "campaign",
                            .text_de = "die Datei fehlt: Sie muss genau so heißen und im Ordner der Kampagne liegen"});
        return Unexpected{std::move(problems)};
    }
    ReadResult read = read_campaign(*main, kMain, from);
    problems = std::move(read.problems);
    auto out = std::make_shared<Package>();
    for (const auto& [name, text] : files.files) {
        const auto language = text_language(name);
        if (!language) {
            continue;
        }
        // The checks look at the languages of "languages" only, so no other one may be shown.
        if (read.campaign && std::ranges::find(read.campaign->languages, *language) == read.campaign->languages.end()) {
            if (room_for(problems, true)) {
                problems.push_back(numbered(Fault::not_in_languages, {std::string{*language}}, name, 0, {}, true));
            }
            continue;
        }
        out->texts.read(*language, text, name, problems);
    }
    if (read.campaign) {
        out->campaign = std::move(*read.campaign);
        out->texts.set_default_language(out->campaign.default_language);
        std::vector<TextUse> shown;  // the words of the script that are texts
        if (const std::string* script = out->campaign.script.empty() ? nullptr : files.find(kScriptFile)) {
            for (const std::string& word : script_strings(*script)) {
                if (std::ranges::any_of(out->campaign.languages,
                                        [&](const std::string& l) { return out->texts.has(word, l); })) {
                    shown.push_back({word, 0, {}});
                }
            }
        }
        check_texts(out->campaign, out->texts, problems, from, shown);
        check_script(out->campaign, files, problems, from);
        check_ends(out->campaign, out->campaign.script.empty() ? nullptr : files.find(kScriptFile), kMain, problems);
    }
    for (const std::string& name : files.passed_over) {
        if (room_for(problems, true)) {
            problems.push_back(numbered(Fault::file_passed_over, {name}, name, 0, {}, true));
        }
    }
    if (std::ranges::any_of(problems, [](const Problem& p) { return !p.warning; })) {
        return Unexpected{std::move(problems)};
    }
    out->warnings = std::move(problems);
    const std::vector<std::uint8_t> packed = pack_files(files);
    out->sha256 = sha256_hex(std::span<const std::uint8_t>{packed});
    out->files = std::move(files);
    OPENMOO2_LOG_INFO("campaign", "campaign {} {} opened: {} stations, {} warnings, SHA-256 {}", out->campaign.id,
                      out->campaign.version, out->campaign.stations.size(), out->warnings.size(), out->sha256);
    return std::shared_ptr<const Package>{std::move(out)};
}

std::vector<std::uint8_t> pack_files(const PackageFiles& files) {
    std::vector<std::uint8_t> out;
    put32(out, files.files.size());
    for (const auto& [name, text] : files.files) {
        put_text(out, name);
        put_text(out, text);
    }
    return out;
}

Expected<PackageFiles, std::string> unpack_files(std::span<const std::uint8_t> bytes) {
    constexpr std::size_t kRoomForNames = 4096;
    std::size_t count = 0;
    PackageFiles out;
    if (bytes.size() > kMaxPackedSize + kRoomForNames || !take32(bytes, count) || count > kMostFiles) {
        return Unexpected{std::format("the campaign in the save is damaged ({} bytes, {} files)", bytes.size(), count)};
    }
    for (std::size_t i = 0; i < count; ++i) {
        std::string name, text;
        if (!take_text(bytes, name) || !take_text(bytes, text) ||
            (name != kMain && name != kScriptFile && !text_language(name)) || out.find(name) != nullptr) {
            return Unexpected{std::format("the campaign in the save is damaged at file {} of {}", i + 1, count)};
        }
        out.files.emplace_back(std::move(name), std::move(text));
    }
    if (!bytes.empty()) {
        return Unexpected{std::format("the campaign in the save has {} bytes too many", bytes.size())};
    }
    return out;
}

}  // namespace openmoo2::campaign
