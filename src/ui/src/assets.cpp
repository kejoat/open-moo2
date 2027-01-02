// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The screens' access to the player's LBX files: decoded pictures, sprites, fonts and texts, cached, in the
// data's language.
#include "openmoo2/ui/assets.hpp"

#include <algorithm>
#include <format>
#include <memory>
#include <set>
#include <utility>

#include "late_words.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/picture_book.hpp"
#include "openmoo2/core/german_names.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/formats/own_name.hpp"
#include "openmoo2/sim/build_screen_view.hpp"

namespace openmoo2::ui {
namespace {

constexpr std::size_t kFirstRaceName = 645, kRaces = 13;                      // E strings
constexpr std::size_t kFirstPlainWord = 83 + 204, kLastPlainWord = 83 + 211;  // technologies of the name list
constexpr std::size_t kColonyShipName = 124, kOutpostShipName = 192, kTransportName = 272;  // of the technology names
// Entry 0 of the help archives: a header, then one record per page (docs/re/formats/lbx-text.md "Help records").
constexpr std::size_t kHelpTableHeader = 4;
constexpr std::size_t kHelpRecordSize = 1403;
constexpr std::size_t kHelpTextOffset = 103;
constexpr std::size_t kHelpTitleLength = 80;
constexpr std::size_t kFirstRaceHelp = 630;  // the same order as the E strings

// A NUL-ended string of at most `length` bytes of a help record.
std::string help_field(std::span<const std::uint8_t> raw, std::size_t at, std::size_t length) {
    std::string s;
    for (std::size_t i = at; i < at + length && raw[i] != 0; ++i) {
        s.push_back(static_cast<char>(raw[i]));
    }
    return s;
}

}  // namespace

std::uint64_t Assets::next_pictures_number() noexcept {
    static std::uint64_t last = 0;
    return ++last;
}

// Compared by their bytes: the mods are read anew after each look at the window Mods.
bool Assets::set_own_pictures(OwnPictures pictures) {
    if (classic_) {
        return false;
    }
    const auto same = [](const auto& a, const auto& b) { return a.first == b.first && *a.second == *b.second; };
    if (std::ranges::equal(pictures, own_pictures_, same)) {
        return false;
    }
    own_pictures_ = std::move(pictures);
    pictures_.clear();
    sprites_.clear();
    pictures_number_ = next_pictures_number();
    return true;
}

Expected<std::span<const std::uint8_t>, std::string> Assets::picture_bytes(std::string_view archive,
                                                                           std::size_t entry) {
    if (!own_pictures_.empty()) {
        if (const auto at = own_pictures_.find({content::to_upper_ascii(archive), entry}); at != own_pictures_.end()) {
            return std::span<const std::uint8_t>{*at->second};
        }
    }
    return files_->entry(archive, entry);
}

// Picture `entry` of an archive, decoded once.
Expected<std::shared_ptr<const formats::Picture>, std::string> Assets::picture(std::string_view archive,
                                                                               std::size_t entry) {
    const std::string up = content::to_upper_ascii(archive);
    if (auto it = pictures_.find({up, entry}); it != pictures_.end()) {
        return it->second;
    }
    auto bytes = picture_bytes(up, entry);
    if (!bytes) {
        if (files_->file_path(up)) {
            OPENMOO2_LOG_WARN("ui", "picture {}:{} missing: {}", up, entry, bytes.error());
        } else {  // the archive is missing: told once by the data files
            OPENMOO2_LOG_TRACE("ui", "picture {}:{} missing: {}", up, entry, bytes.error());
        }
        return Unexpected<std::string>{bytes.error()};
    }
    auto pic = formats::parse_picture(*bytes, std::format("{}:{}", up, entry));
    if (!pic) {
        OPENMOO2_LOG_WARN("ui", "picture {}:{} not decoded: {}", up, entry, pic.error().message);
        return Unexpected<std::string>{pic.error().message};
    }
    auto shared = std::make_shared<const formats::Picture>(std::move(*pic));
    pictures_.emplace(std::make_tuple(up, entry), shared);
    OPENMOO2_LOG_TRACE("ui", "picture {}:{} loaded", up, entry);
    return shared;
}

// The languages whose fonts show letters in the place of signs that our own windows write (#1565).
static bool lacks_signs(DataLanguage language) {
    return language == DataLanguage::french || language == DataLanguage::spanish || language == DataLanguage::italian;
}

Assets::Assets(content::DataFiles& files, bool classic) : files_(&files), classic_(classic) {
    render::use_own_signs(lacks_signs(files.language()));
    render::use_data_letters(files.language());
}

// One frame of a picture as runs to draw, made once.
Expected<std::shared_ptr<const render::Sprite>, std::string> Assets::sprite(std::string_view archive, std::size_t entry,
                                                                            std::size_t frame) {
    const std::string up = content::to_upper_ascii(archive);
    if (auto it = sprites_.find({up, entry, frame}); it != sprites_.end()) {
        return it->second;
    }
    auto pic = picture(up, entry);
    if (!pic) {
        return Unexpected<std::string>{pic.error()};
    }
    auto bytes = picture_bytes(up, entry);
    if (!bytes) {
        return Unexpected<std::string>{bytes.error()};
    }
    auto s = render::make_sprite(*bytes, **pic, frame, std::format("{}:{}", up, entry));
    if (!s) {
        OPENMOO2_LOG_DEBUG("ui", "sprite {}:{} frame {} not made: {}", up, entry, frame, s.error().message);
        return Unexpected<std::string>{s.error().message};
    }
    auto shared = std::make_shared<const render::Sprite>(std::move(*s));
    sprites_.emplace(std::make_tuple(up, entry, frame), shared);
    OPENMOO2_LOG_TRACE("ui", "sprite {}:{} frame {} made", up, entry, frame);
    return shared;
}

Expected<Assets::Frames, std::string> Assets::frames_once(std::string_view archive, std::size_t entry) {
    const std::string up = content::to_upper_ascii(archive);
    const std::string name = std::format("{}:{}", up, entry);
    const bool kept = files_->is_open(up);
    const auto read = [&]() -> Expected<Frames, std::string> {
        auto bytes = picture_bytes(up, entry);
        if (!bytes) {
            return Unexpected<std::string>{bytes.error()};
        }
        const auto picture = formats::parse_picture(*bytes, name);
        if (!picture) {
            return Unexpected<std::string>{picture.error().message};
        }
        Frames out{.palette = picture->palette};
        for (std::size_t f = 0; f < picture->frame_count; ++f) {
            auto sprite = render::make_sprite(*bytes, *picture, f, name);
            if (!sprite) {
                return Unexpected<std::string>{sprite.error().message};
            }
            out.sprites.push_back(std::make_shared<const render::Sprite>(std::move(*sprite)));
        }
        return out;
    };
    auto out = read();
    if (!kept) {
        files_->let_go(up);
    }
    return out;
}

// Palette `n` of the font archive (entry n + 1).
Expected<std::shared_ptr<const formats::PaletteEntry>, std::string> Assets::font_palette(std::size_t n) {
    if (auto it = palettes_.find(n); it != palettes_.end()) {
        return it->second;
    }
    const std::string archive = font_archive_name();
    auto bytes = files_->entry(archive, n + 1);
    if (!bytes) {
        return Unexpected<std::string>{bytes.error()};
    }
    auto p = formats::parse_palette_entry(*bytes, std::format("{}:{}", archive, n + 1));
    if (!p) {
        return Unexpected<std::string>{p.error().message};
    }
    auto shared = std::make_shared<const formats::PaletteEntry>(*p);
    palettes_.emplace(n, shared);
    return shared;
}

// The font archive of the data's language.
std::string Assets::font_archive_name() const {
    return content::font_archive_name(*files_);
}

// A font set takes about 40 KiB (50 in MSVC's debug build) and is given on by value. A function without optimisation
// keeps room for every copy it ever makes, and a thread of Windows has 1 MiB: so the set lies on the heap, and each
// step has a function of its own, whose copies are gone when it returns.
using FontsOnHeap = std::unique_ptr<render::FontSet>;

static Expected<FontsOnHeap, std::string> read_fonts(const formats::FontFile& file, std::string_view name) {
    auto set = render::make_font_set(file, name);
    if (!set) {
        return Unexpected<std::string>{set.error().message};
    }
    return std::make_unique<render::FontSet>(std::move(*set));
}
static void free_letter_codes(render::FontSet& fonts) {
    fonts = render::with_free_letter_codes(std::move(fonts));
}
static void make_letters_whole(render::FontSet& fonts, DataLanguage language) {
    fonts = render::with_whole_letters(std::move(fonts), language);
}
static void add_own_signs(render::FontSet& fonts, const render::FontSet& english, bool only_free) {
    fonts = render::with_own_signs(std::move(fonts), english, only_free);
}
static void compose_umlauts(render::FontSet& fonts, bool german) {
    fonts = render::with_composed_umlauts(std::move(fonts), german);
}
static void add_plain_letters(render::FontSet& fonts) {
    fonts = render::with_plain_letters(std::move(fonts));
}

// The fonts with composed umlauts, loaded once.
Expected<std::shared_ptr<const render::FontSet>, std::string> Assets::fonts() {
    if (fonts_) {
        return fonts_;
    }
    const std::string archive = font_archive_name();
    auto bytes = files_->entry(archive, 0);
    if (!bytes) {
        OPENMOO2_LOG_WARN("ui", "fonts missing: {}", bytes.error());
        return Unexpected<std::string>{bytes.error()};
    }
    const std::string name = std::format("{}:0", archive);
    auto file = formats::parse_font_file(*bytes, name);
    if (!file) {
        OPENMOO2_LOG_WARN("ui", "fonts {} not read: {}", name, file.error().message);
        return Unexpected<std::string>{file.error().message};
    }
    auto set = read_fonts(*file, name);
    if (!set) {
        return Unexpected<std::string>{set.error()};
    }
    if (!classic_) {
        free_letter_codes(**set);
        if (archive != kFontArchive) {
            make_letters_whole(**set, files_->language());
        }
    }
    // Also German ones in the Remake: a name may come from a game with other data (#2149).
    if (archive != kFontArchive && (!classic_ || lacks_signs(files_->language()))) {
        const auto english = files_->entry(kFontArchive, 0);
        const auto plain = english ? formats::parse_font_file(*english, std::string{kFontArchive})
                                   : Expected<formats::FontFile, formats::GfxError>{file};
        const auto signs = plain ? read_fonts(*plain, kFontArchive)
                                 : Expected<FontsOnHeap, std::string>{std::make_unique<render::FontSet>(**set)};
        if (signs) {
            add_own_signs(**set, **signs, classic_);
        }
    }
    compose_umlauts(**set, archive == "FONTSG.LBX");
    if (!classic_) {
        add_plain_letters(**set);
    }
    fonts_ = std::shared_ptr<const render::FontSet>{std::move(*set)};
    return fonts_;
}

// The blend colours the font archive carries.
Expected<std::array<formats::BlendColour, formats::kFontBlendCount>, std::string> Assets::blend_colours() {
    const std::string archive = font_archive_name();
    auto bytes = files_->entry(archive, 0);
    if (!bytes) {
        OPENMOO2_LOG_WARN("ui", "fonts {}: blend colours missing: {}", archive, bytes.error());
        return Unexpected<std::string>{bytes.error()};
    }
    auto file = formats::parse_font_file(*bytes, std::format("{}:0", archive));
    if (!file) {
        return Unexpected<std::string>{file.error().message};
    }
    return file->blends;
}

// The names of the technology applications in the data's language.
Expected<std::shared_ptr<const std::vector<std::string>>, std::string> Assets::tech_names() {
    if (!tech_names_) {
        auto bytes = files_->entry("TECHNAME.LBX", language());
        if (!bytes) {
            return Unexpected<std::string>{bytes.error()};
        }
        tech_names_ = std::make_shared<const std::vector<std::string>>(formats::packed_strings(*bytes));
    }
    return tech_names_;
}

std::string_view Assets::QueuedShipNames::of_item(std::int16_t code) const noexcept {
    switch (code) {
        case sim::kQueueColonyShip:
            return own.colony;
        case sim::kQueueOutpostShip:
            return own.outpost;
        case sim::kQueueTransport:
            return own.transport;
        default:
            return {};
    }
}

std::string Assets::QueuedShipNames::of_record(std::uint8_t kind, std::string_view stored) const {
    const auto one = [kind](const SupportShipNames& names) -> std::string_view {
        switch (kind) {
            case 1:
                return names.colony;
            case 2:
                return names.transport;
            case 4:
                return names.outpost;
            default:
                return {};
        }
    };
    const std::string_view shown = one(own);
    if (shown.empty()) {
        return std::string{stored};
    }
    // Behind the name of the data may stand the ship's number, after a long one without a blank. A save from data of
    // another language has another word, which may only begin like ours.
    const std::string_view plain = one(data);
    const std::string_view rest =
        plain.empty() || !stored.starts_with(plain) ? std::string_view{} : stored.substr(plain.size());
    const bool number = rest.find_first_not_of("0123456789") == std::string_view::npos;
    return std::string{shown} +
           std::string{rest.empty() || (!number && is_word_letter(rest.front())) ? std::string_view{} : rest};
}

Assets::QueuedShipNames Assets::queued_ship_names() {
    const auto own = [&](std::size_t place) {
        const auto name = own_names_.things.find(place);
        return name == own_names_.things.end() ? std::string{} : name->second;
    };
    QueuedShipNames out{
        .own = {.colony = own(kColonyShipName), .outpost = own(kOutpostShipName), .transport = own(kTransportName)}};
    if (auto data = support_ship_names()) {
        out.data = std::move(*data);
    }
    return out;
}

// See the header. Only the words that differ from the list's are looked for elsewhere.
Expected<Assets::SupportShipNames, std::string> Assets::support_ship_names() {
    constexpr std::size_t kColonyWord = 230;                            // E string
    constexpr std::size_t kFrenchOutpost = 311, kSpanishOutpost = 353;  // H strings
    constexpr char kSoftHyphen = '\x08';
    const auto tech = tech_names();
    if (!tech) {
        return Unexpected<std::string>{tech.error()};
    }
    const auto name = [&](std::size_t k) { return k < (*tech)->size() ? (**tech)[k] : std::string{}; };
    SupportShipNames out{
        .colony = name(kColonyShipName), .outpost = name(kOutpostShipName), .transport = name(kTransportName)};
    const auto take = [](std::string& word, const auto& strings, std::size_t number) {
        if (!strings) {
            return;
        }
        if (const auto text = (*strings)->at(number); text && !text->empty()) {
            word = std::string{*text};
        }
    };
    switch (static_cast<DataLanguage>(language())) {
        case DataLanguage::german:  // the first half of the long word
            out.outpost = out.outpost.substr(0, out.outpost.find(kSoftHyphen));
            break;
        case DataLanguage::french:
            take(out.colony, data_e_strings(), kColonyWord);
            take(out.outpost, data_h_strings(), kFrenchOutpost);
            break;
        case DataLanguage::spanish:
            take(out.outpost, data_h_strings(), kSpanishOutpost);
            break;
        default:
            break;
    }
    return out;
}

namespace {
// The descriptions of the design screen: entry 1 the special systems, entry 3 the weapons (0 and 2 are their names).
// Every language has its own archive, in the order of language(); one without the archive gets the English texts.
Expected<std::shared_ptr<const std::vector<std::string>>, std::string> description_records(content::DataFiles& files,
                                                                                           unsigned language,
                                                                                           std::size_t entry) {
    constexpr std::string_view kArchives[] = {"TECHDESC.LBX", "GERTECD.LBX", "FRETECD.LBX", "SPATECD.LBX",
                                              "ITATECD.LBX"};
    std::string_view archive = kArchives[language < std::size(kArchives) ? language : 0];
    auto bytes = files.entry(archive, entry);
    if (!bytes && archive != kArchives[0]) {
        archive = kArchives[0];
        bytes = files.entry(archive, entry);
    }
    if (!bytes) {
        OPENMOO2_LOG_DEBUG("ui", "description entry {} of language {} missing: {}", entry, language, bytes.error());
        return Unexpected<std::string>{bytes.error()};
    }
    auto table = formats::parse_text_table(*bytes, std::format("{}:{}", archive, entry));
    if (!table) {
        return Unexpected<std::string>{table.error().message};
    }
    return std::make_shared<const std::vector<std::string>>(formats::record_strings(*table));
}
}  // namespace

// The design screen's texts of the special systems.
Expected<std::shared_ptr<const std::vector<std::string>>, std::string> Assets::special_descriptions() {
    if (!special_descriptions_) {
        auto records = description_records(*files_, language(), 1);
        if (!records) {
            return records;
        }
        special_descriptions_ = *records;
    }
    return special_descriptions_;
}

// The design screen's texts of the weapons.
Expected<std::shared_ptr<const std::vector<std::string>>, std::string> Assets::weapon_notes() {
    if (!weapon_notes_) {
        auto records = description_records(*files_, language(), 3);
        if (!records) {
            return records;
        }
        weapon_notes_ = *records;
    }
    return weapon_notes_;
}

// The language the texts of the data are shown in: 0 English .. 4 Italian (content/data_language.hpp).
unsigned Assets::language() const {
    return static_cast<unsigned>(files_->language());
}

// An entry of the language's help archive; English when the language has none.
Expected<std::span<const std::uint8_t>, std::string> Assets::help_entry(std::size_t entry) {
    constexpr std::string_view kHelpArchives[] = {"HELP.LBX", "GER_HELP.LBX", "FRE_HELP.LBX", "SPA_HELP.LBX",
                                                  "ITA_HELP.LBX"};
    const unsigned n = language();
    auto bytes = files_->entry(n < std::size(kHelpArchives) ? kHelpArchives[n] : kHelpArchives[0], entry);
    if (!bytes && n != 0) {
        bytes = files_->entry(kHelpArchives[0], entry);
    }
    if (bytes && entry == 0) {  // an older help has its pages at other numbers (#2504)
        if (!filled_help_) {
            filled_help_ = filled_help(*bytes, files_->language());
        }
        if (!filled_help_->empty()) {
            return std::span<const std::uint8_t>{*filled_help_};
        }
    }
    return bytes;
}

// The text of one help record.
Expected<std::string, std::string> Assets::help_text(std::size_t record) {
    auto help = help_record(record);
    if (!help) {
        return Unexpected<std::string>{help.error()};
    }
    return std::move(help->text);
}

// The raw bytes of help record `record`.
Expected<std::span<const std::uint8_t>, std::string> Assets::help_bytes(std::size_t record) {
    const auto bytes = help_entry(0);
    if (!bytes) {
        return Unexpected<std::string>{bytes.error()};
    }
    const std::size_t start = kHelpTableHeader + record * kHelpRecordSize;
    if (start + kHelpRecordSize > bytes->size()) {
        OPENMOO2_LOG_WARN("ui", "help record {} outside the help archive ({} bytes)", record, bytes->size());
        return Unexpected<std::string>{
            std::format("help record {} lies outside entry 0 of the help archive ({} bytes)", record, bytes->size())};
    }
    return bytes->subspan(start, kHelpRecordSize);
}

// One help record: title, text and the record of the next page (all ones = the following).
Expected<Assets::HelpRecord, std::string> Assets::help_record(std::size_t record) {
    constexpr std::size_t kNextOffset = 99;
    const auto raw = help_bytes(record);
    if (!raw) {
        return Unexpected<std::string>{raw.error()};
    }
    HelpRecord out;
    out.data_title = help_field(*raw, 0, kHelpTitleLength);
    out.title = shown_help_title(record, out.data_title);
    out.text = shown_help(help_field(*raw, kHelpTextOffset, kHelpRecordSize - kHelpTextOffset));
    if (auto own = own_help(record)) {
        out.text = std::move(*own);
    }
    std::uint32_t next = 0;
    for (std::size_t k = 0; k < 4; ++k) {
        next |= std::uint32_t{(*raw)[kNextOffset + k]} << (8U * k);
    }
    out.next = next == 0xFFFFFFFFU ? record + 1 : next;
    return out;
}

// A long text of the main text archive; English when the language has none.
Expected<std::string, std::string> Assets::main_text(std::size_t entry) {
    // The language's own file holds the texts of the data's language (German, French, Spanish, Italian: the same 14
    // entries; verified 2026-12-18 with the German data, the build screen's description of an item is German there).
    constexpr std::string_view kMainTextArchives[] = {"MAINTEXT.LBX", "MAINGERM.LBX", "MAINFREN.LBX", "MAINSPAN.LBX",
                                                      "MAINITAL.LBX"};
    const unsigned n = language();
    std::string_view archive = n < std::size(kMainTextArchives) ? kMainTextArchives[n] : kMainTextArchives[0];
    auto bytes = files_->entry(archive, entry);
    if (!bytes && n != 0) {
        archive = kMainTextArchives[0];
        bytes = files_->entry(archive, entry);
    }
    if (!bytes) {
        return Unexpected<std::string>{bytes.error()};
    }
    auto text = formats::parse_message(*bytes, std::format("{}:{}", archive, entry));
    if (!text) {
        return Unexpected<std::string>{text.error().message};
    }
    return shown_text(std::move(*text));
}

// Message `number` of a text archive that holds 6 entries per message, one per language.
Expected<std::string, std::string> Assets::language_message(std::string_view archive, std::size_t number) {
    auto text = data_message(archive, number);
    return text ? Expected<std::string, std::string>{shown_text(std::move(*text))} : text;
}

Expected<std::string, std::string> Assets::data_message(std::string_view archive, std::size_t number) {
    const std::size_t entry = 6 * number + language();
    auto bytes = files_->entry(archive, entry);
    if (!bytes) {
        OPENMOO2_LOG_DEBUG("ui", "message {} of {} missing: {}", number, archive, bytes.error());
        return Unexpected<std::string>{bytes.error()};
    }
    auto text = formats::parse_message(*bytes, std::format("{}:{}", archive, entry));
    if (!text) {
        return Unexpected<std::string>{text.error().message};
    }
    return std::move(*text);
}

// The H or E string table of the data's language.
Expected<std::shared_ptr<const formats::StringTable>, std::string> Assets::load_strings(bool h) {
    const content::LanguageFiles& own = content::language_files(files_->language());
    const std::string_view archive = h ? own.h_strings : own.e_strings;
    auto bytes = files_->entry(archive, 0);
    if (!bytes) {
        OPENMOO2_LOG_WARN("ui", "no strings table from {}: {}", archive, bytes.error());
        return Unexpected<std::string>{bytes.error()};
    }
    auto table = formats::parse_string_table(*bytes, std::format("{}:0", archive));
    if (!table) {
        OPENMOO2_LOG_WARN("ui", "no strings table from {}: {}", archive, table.error().message);
        return Unexpected<std::string>{table.error().message};
    }
    if (h) {
        if (const std::size_t missing = add_late_words(table->strings, files_->language()); missing != 0) {
            OPENMOO2_LOG_DEBUG("ui", "{} is an older table: {} strings are not in it", archive, missing);
        }
    }
    return std::make_shared<const formats::StringTable>(std::move(*table));
}

// The H, E, English E and R string tables, each loaded once.
Expected<std::shared_ptr<const formats::StringTable>, std::string> Assets::h_strings() {
    auto table = data_h_strings();
    return table ? shown_table(*table) : table;
}

Expected<std::shared_ptr<const formats::StringTable>, std::string> Assets::data_h_strings() {
    if (!h_strings_) {
        auto t = load_strings(true);
        if (!t) {
            return t;
        }
        h_strings_ = *t;
    }
    return h_strings_;
}

Expected<std::shared_ptr<const formats::StringTable>, std::string> Assets::e_strings() {
    auto table = data_e_strings();
    return table ? shown_table(*table) : table;
}

Expected<std::shared_ptr<const formats::StringTable>, std::string> Assets::data_e_strings() {
    if (!e_strings_) {
        auto t = load_strings(false);
        if (!t) {
            return t;
        }
        e_strings_ = *t;
    }
    return e_strings_;
}

Expected<std::shared_ptr<const formats::StringTable>, std::string> Assets::english_e_strings() {
    if (!english_e_strings_) {
        auto bytes = files_->entry(kEnglishEStrings, 0);
        if (!bytes) {
            return Unexpected<std::string>{bytes.error()};
        }
        auto table = formats::parse_string_table(*bytes, std::format("{}:0", kEnglishEStrings));
        if (!table) {
            return Unexpected<std::string>{table.error().message};
        }
        english_e_strings_ = std::make_shared<const formats::StringTable>(std::move(*table));
    }
    return english_e_strings_;
}

Expected<std::shared_ptr<const formats::StringTable>, std::string> Assets::r_strings() {
    auto table = data_r_strings();
    return table ? shown_table(*table) : table;
}

Expected<std::shared_ptr<const formats::StringTable>, std::string> Assets::data_r_strings() {
    if (!r_strings_) {
        const std::string archive = std::format("RSTRING{}.LBX", language());
        auto bytes = files_->entry(archive, 0);
        if (!bytes) {
            return Unexpected<std::string>{bytes.error()};
        }
        auto table = formats::parse_string_table(*bytes, std::format("{}:0", archive));
        if (!table) {
            return Unexpected<std::string>{table.error().message};
        }
        r_strings_ = std::make_shared<const formats::StringTable>(std::move(*table));
    }
    return r_strings_;
}

void Assets::set_own_names(OwnNames names) {
    own_names_ = classic_ ? OwnNames{} : std::move(names);
    shown_tech_names_.reset();
    shown_tables_.clear();
    race_names_.clear();
    own_codes_ = {};
    own_utf8_ = {};
    if (own_names_.empty()) {
        return;
    }
    if (const auto strings = data_e_strings()) {
        for (std::size_t race = 0; race < kRaces; ++race) {
            const auto name = (*strings)->at(kFirstRaceName + race);
            race_names_.push_back(name ? std::string{*name} : std::string{});
        }
    }
    own_codes_ = words_for(false);
    own_utf8_ = words_for(true);
}

// A sentence may use the regular plural even when the heading uses the singular.
static std::string regular_plural(std::string_view name, DataLanguage language) {
    if (language != DataLanguage::english && language != DataLanguage::french && language != DataLanguage::spanish) {
        return {};
    }
    const std::string word = name_key(name);
    return word.empty() || word.ends_with('s') ? std::string{} : word + "s";
}

// A race's help page often names the whole people. Use the raw heading, before any names are replaced.
static void race_titles(Assets& assets, const auto& add) {
    const auto help = assets.help_entry(0);
    if (!help) {
        return;
    }
    for (std::size_t race = 0; race < kRaces; ++race) {
        const std::size_t at = kHelpTableHeader + (kFirstRaceHelp + race) * kHelpRecordSize;
        if (at + kHelpTitleLength <= help->size()) {
            add(race, help_field(*help, at, kHelpTitleLength));
        }
    }
}

OwnWords Assets::words_for(bool utf8) {
    const auto written = [&](const std::string& codes) {
        return utf8 ? render::font_text_to_utf8(codes, static_cast<DataLanguage>(language())) : codes;
    };
    std::vector<OwnWords::Word> words;
    const auto add = [&](const std::string& name, const std::string* own = nullptr) {
        words.push_back({.name = written(name), .shown = written(own ? *own : name), .literal = own != nullptr});
    };
    for (std::size_t race = 0; race < race_names_.size(); ++race) {
        const std::string& name = race_names_[race];
        const auto own = own_names_.races.find(race);
        add(name, own == own_names_.races.end() ? nullptr : &own->second);
        if (const auto plural = regular_plural(name, files_->language()); !plural.empty()) {
            add(plural, own == own_names_.races.end() ? nullptr : &own->second);
        }
        // Some texts have the natural German name already.
        if (const std::string natural = natural_name(name, static_cast<int>(race));
            natural != name && own != own_names_.races.end()) {
            add(natural, &own->second);
            add(dative_name(natural), &own->second);  // in a waiting text of a campaign
        }
    }
    if (!own_names_.races.empty()) {
        race_titles(*this, [&](std::size_t race, const std::string& title) {
            const auto own = own_names_.races.find(race);
            add(title, own == own_names_.races.end() ? nullptr : &own->second);
        });
    }
    if (const auto names = tech_names()) {
        std::set<std::size_t> things;
        std::set<std::string> known;
        for (const formats::NameKind& kind : formats::name_kinds()) {
            for (int n = kind.lowest; n <= kind.highest && !kind.race; ++n) {
                const std::size_t place = formats::NamedThing{&kind, n}.place();
                if (place < (*names)->size()) {
                    const auto own = own_names_.things.find(place);
                    const std::string& name = (**names)[place];
                    // The names of the last technologies are plain words, which the data also use as headings.
                    const bool plain = place >= kFirstPlainWord && place <= kLastPlainWord;
                    add(name, plain || own == own_names_.things.end() ? nullptr : &own->second);
                    things.insert(place);
                    known.insert(name_key(name));
                }
            }
        }
        // The names nobody can change, so that no part of one is taken for the name of a thing.
        for (std::size_t place = 0; place < (*names)->size(); ++place) {
            const std::string& name = (**names)[place];
            if (!things.contains(place) && !known.contains(name_key(name))) {
                add(name);
            }
        }
    }
    return OwnWords{std::move(words)};
}

bool Assets::names_something(std::string_view codes) {
    if (!all_names_) {
        std::vector<OwnWords::Word> words;
        const auto add = [&words](std::string_view name) {
            words.push_back({.name = std::string{name}, .shown = "\x01"});  // any other word than the name
        };
        if (const auto names = tech_names()) {
            std::ranges::for_each(**names, add);
        }
        if (const auto strings = data_e_strings()) {
            for (std::size_t race = 0; race < kRaces; ++race) {
                if (const auto name = (*strings)->at(kFirstRaceName + race)) {
                    const std::string natural = natural_name(*name, static_cast<int>(race));
                    add(*name);
                    if (!classic_) {
                        add(regular_plural(*name, files_->language()));
                    }
                    add(natural);  // the same without one
                    add(dative_name(natural));
                }
            }
        }
        if (!classic_) {
            race_titles(*this, [&](std::size_t, const std::string& title) { add(title); });
        }
        all_names_ = OwnWords{std::move(words)};
    }
    return all_names_->in_text(codes) != codes || natural_text(codes) != codes;  // that one knows the singular, too
}

std::string Assets::closed_gaps(std::string_view text) {
    if (!gaps_) {
        std::vector<OwnWords::Word> words;
        if (const auto names = tech_names()) {
            const auto data = static_cast<DataLanguage>(language());
            for (const std::string& name : **names) {
                std::string torn = name;
                std::ranges::replace(torn, '\b', ' ');
                words.push_back(
                    {.name = render::font_text_to_utf8(torn, data), .shown = render::font_text_to_utf8(name, data)});
            }
        }
        gaps_ = OwnWords{std::move(words)};
    }
    return gaps_->in_text(text);
}

std::optional<std::string> Assets::own_race(std::size_t race, std::string_view stored) const {
    const auto own = own_names_.races.find(race);
    return own != own_names_.races.end() && race < race_names_.size() && race_names_[race] == stored
               ? std::optional{own->second}
               : std::nullopt;
}

std::string Assets::own_text(std::string_view text, std::span<const std::string> keep, bool utf8) const {
    return (utf8 ? own_utf8_ : own_codes_).in_text(text, keep);
}

Expected<std::shared_ptr<const std::vector<std::string>>, std::string> Assets::shown_tech_names() {
    auto names = tech_names();
    if (!names || own_names_.things.empty()) {
        return names;
    }
    if (!shown_tech_names_) {
        auto shown = std::make_shared<std::vector<std::string>>(**names);
        for (const auto& [place, name] : own_names_.things) {
            if (place < shown->size()) {
                (*shown)[place] = name;
            }
        }
        shown_tech_names_ = std::move(shown);
    }
    return shown_tech_names_;
}

bool Assets::set_natural_names(bool on) {
    const bool now = on && language() == static_cast<unsigned>(formats::Language::german);
    const bool changed = std::exchange(natural_names_, now) != now;
    if (changed) {
        shown_tables_.clear();
    }
    return changed;
}

std::string Assets::shown_text(std::string_view text, std::span<const std::string> keep, bool utf8) const {
    return (utf8 ? own_utf8_ : own_codes_).in_text(text, keep, natural_names_);
}

std::string Assets::shown_help_title(std::size_t record, std::string title) const {
    // The first pages are those of the technologies, by their number.
    constexpr std::size_t kLastTechnologyPage = 203, kFirstTechnologyName = 83;
    constexpr char kNoHeading = '\x14';
    if (const auto own = own_names_.things.find(kFirstTechnologyName + record);
        record <= kLastTechnologyPage && own != own_names_.things.end() && !title.starts_with(kNoHeading)) {
        return own->second;
    }
    return shown_help(std::move(title));
}

std::string Assets::shown_help(std::string text) const {
    return shown_text(classic_ ? std::move(text) : render::without_own_codes(std::move(text)));
}

std::shared_ptr<const formats::StringTable> Assets::shown_table(
    const std::shared_ptr<const formats::StringTable>& table) {
    if (!natural_names_ && own_codes_.empty()) {
        return table;
    }
    auto& shown = shown_tables_[table.get()];
    if (!shown) {
        auto copy = std::make_shared<formats::StringTable>(*table);
        for (std::string& text : copy->strings) {
            text = shown_text(std::move(text));
        }
        shown = std::move(copy);
    }
    return shown;
}

}  // namespace openmoo2::ui
