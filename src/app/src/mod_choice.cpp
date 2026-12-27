// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The folder of the mods, the player's choice and the window for it (mod_choice.hpp).
#include "openmoo2/app/mod_choice.hpp"

#include <algorithm>
#include <atomic>
#include <format>
#include <ranges>
#include <system_error>
#include <utility>

#include "openmoo2/app/app.hpp"
#include "openmoo2/app/settings_store.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/utf8.hpp"
#include "openmoo2/package/archive.hpp"
#include "openmoo2/ui/native_look.hpp"

namespace openmoo2::app {
namespace {

using package::Said;

constexpr std::size_t kMostMods = 200, kDigits = 8;
// What a box may hold of a stranger's words, so that it always fits the screen: so many lines of a kind, and letters.
constexpr std::size_t kMostTold = 3, kLongestTold = 200, kLongestSummaryTold = 240, kLongestNote = 120;
constexpr std::string_view kFolderDigits = "folder", kZippedEnding = ".ommod.zip";
std::atomic<int> looks{0};

bool is_classic(const Session& session) {
    return session.program_is_classic();
}
bool is_german(const Session& session) {
    return session.language == Language::german;
}
std::string_view language_of(const Session& session) {
    return is_german(session) ? "de" : "en";
}

// Whether a file is called NAME.ommod. Small and capital letters are the same: other systems write .OMMOD.
bool has_ending(std::string_view name, std::string_view ending) {
    const auto small = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; };
    return name.size() > ending.size() &&
           std::ranges::equal(name.substr(name.size() - ending.size()), ending, {}, small);
}

// Words of a stranger as one line: a line break in them could pass for a new sentence of the program.
std::string one_line(std::string text) {
    std::ranges::replace(text, '\n', ' ');
    return text;
}

// Files with the ending of a mod and folders with a mod.json, by name. Links are not followed.
std::vector<std::filesystem::path> files_in(const std::filesystem::path& folder) {
    std::vector<std::filesystem::path> out;
    std::error_code ec;
    if (folder.empty()) {
        return out;
    }
    const package::Format& format = mods::mod_format();
    for (std::filesystem::directory_iterator it(folder, ec), end; !ec && it != end && out.size() < kMostMods;
         it.increment(ec)) {
        std::error_code one;
        const std::filesystem::file_type kind = it->symlink_status(one).type();
        const auto name = listed_name(it->path());
        // One that a zip program or a browser has called .ommod.zip, and a folder with mod.json.txt or only the
        // numbers, stand in the list with their mistake: else the player would look for them in vain.
        const bool file = kind == std::filesystem::file_type::regular && name &&
                          (has_ending(*name, format.ending) || has_ending(*name, kZippedEnding));
        const bool made_here = kind == std::filesystem::file_type::directory && name &&
                               (std::filesystem::exists(it->path() / std::string{format.main_file}, one) ||
                                std::filesystem::exists(it->path() / (std::string{format.main_file} + ".txt"), one) ||
                                std::filesystem::is_directory(it->path() / "rules", one));
        if (file || made_here) {
            out.push_back(it->path());
        }
    }
    std::ranges::sort(out);
    return out;
}

// `named` = chosen with --mod: then its name does not matter.
ModFile read_file(const std::filesystem::path& path, const RulesOfGame& rules, bool named) {
    std::error_code ec;
    ModFile out{.path = path, .name = path_to_text(path.filename()), .folder = std::filesystem::is_directory(path, ec)};
    if (!named && !out.folder && has_ending(out.name, kZippedEnding)) {
        out.read.problems.push_back({.text = {"the name must end in .ommod, not in .ommod.zip",
                                              "der Name muss auf .ommod enden, nicht auf .ommod.zip"}});
    } else if (auto archive = package::Archive::open(mods::mod_format(), path); !archive) {
        out.read.problems.push_back(archive.error());
    } else {
        out.read = mods::read_mod(**archive, rules.base(), rules.limits());
        out.sha256 = (*archive)->sha256();
        out.passed_over = (*archive)->passed_over();
    }
    if (!out.read.mod) {
        const auto mistake = std::ranges::find(out.read.problems, false, &package::Problem::warning);
        OPENMOO2_LOG_WARN(
            "app", "mod {} cannot be used: {}", log::path_str(path),
            mistake == out.read.problems.end() ? std::string{} : log::untrusted(mistake->sentence(Language::english)));
    }
    return out;
}

// The files in the order of the remembered list, the others behind them; which are on, and which are gone. Another
// version of a mod stands where the remembered one stood, switched off: the lower one of two wins, so its place counts.
void put_in_order(ModShelf& shelf, const std::vector<ModWish>& wishes) {
    std::vector<ModFile> all = std::exchange(shelf.files, {});
    std::vector<bool> taken(all.size(), false);
    std::vector<std::optional<std::size_t>> file_of(wishes.size());
    for (const bool same : {true, false}) {  // first every file that is there as it was
        for (std::size_t w = 0; w < wishes.size(); ++w) {
            for (std::size_t i = 0; i < all.size() && !file_of[w]; ++i) {
                if (!taken[i] && all[i].read.head.id == wishes[w].id &&
                    (!same || all[i].digits() == wishes[w].digits)) {
                    taken[i] = true;
                    file_of[w] = i;
                }
            }
        }
    }
    // A folder whose mod.json cannot be read says no id. It is taken for a remembered folder that is missed, so its
    // author hears of the mistake until it is repaired or he switches it off.
    for (std::size_t w = 0; w < wishes.size(); ++w) {
        for (std::size_t i = 0; i < all.size() && !file_of[w] && wishes[w].digits == kFolderDigits; ++i) {
            if (!taken[i] && all[i].folder && all[i].read.head.id.empty()) {
                taken[i] = true;
                file_of[w] = i;
                all[i].known_as = wishes[w].id;
            }
        }
    }
    for (std::size_t w = 0; w < wishes.size(); ++w) {
        const bool there = file_of[w] && all[*file_of[w]].digits() == wishes[w].digits;
        if (wishes[w].on && !there) {
            shelf.gone.push_back(wishes[w]);
        }
        if (file_of[w]) {
            ModFile& file = all[*file_of[w]];
            file.wanted = wishes[w].on && there;
            shelf.on.push_back(file.wanted && file.read.mod != nullptr);
            shelf.files.push_back(std::move(file));
        }
    }
    for (std::size_t i = 0; i < all.size(); ++i) {
        if (!taken[i]) {
            shelf.on.push_back(false);
            shelf.files.push_back(std::move(all[i]));
        }
    }
}

// Which of the switched-on ones count, and what they make of the rules.
void settle(ModShelf& shelf, const RulesOfGame& rules) {
    shelf.order.clear();
    shelf.contests.clear();
    shelf.fault = {};
    shelf.game = {};
    shelf.left_out.assign(shelf.files.size(), Said{});
    std::vector<std::shared_ptr<const mods::Mod>> wish;
    std::vector<std::size_t> file_of;
    for (std::size_t i = 0; i < shelf.files.size(); ++i) {
        if (shelf.on[i]) {
            wish.push_back(shelf.files[i].read.mod);
            file_of.push_back(i);
        }
    }
    if (wish.empty()) {
        return;
    }
    const mods::LoadOrder order = mods::load_order(wish);
    for (const mods::LeftOut& l : order.left_out) {
        shelf.left_out[file_of[l.mod]] = l.why;
    }
    mods::ChangedRules changed = mods::apply_mods(rules.base(), wish, order.order, rules.limits());
    for (mods::Contest& c : changed.contests) {
        c.loser = file_of[c.loser];
        c.winner = file_of[c.winner];
        shelf.contests.push_back(std::move(c));
    }
    RuleChangeLines lines{rule_change_lines(rules.base(), changed.numbers)};
    if (const std::string fault = rules.fault(lines); !fault.empty()) {
        // Each number is allowed, but not all of them together (a sum of weights that is 0). The reader's words are
        // English.
        const mods::Clash clash = mods::clash_of(fault, wish, order.order, rules.limits());
        const auto whose = [&](std::string_view language, std::string_view nobody) {
            return clash.mod ? wish[*clash.mod]->title(language) : std::string{nobody};
        };
        shelf.fault = {std::format("{}: {}", whose("en", "The mods"), clash.problem.sentence(Language::english)),
                       std::format("{}: {}", whose("de", "Die Mods"), clash.problem.sentence(Language::german))};
        OPENMOO2_LOG_WARN("app", "the switched-on mods cannot be used together: {}", fault);
        return;
    }
    for (const std::size_t m : order.order) {
        shelf.order.push_back(file_of[m]);
        const mods::Mod& mod = *wish[m];
        if (!lines.empty() && !mod.numbers.empty()) {
            shelf.game.mods.push_back({.id = mod.head.id, .version = mod.head.version.text(), .sha256 = mod.content});
        }
    }
    shelf.game.changes = std::move(lines);
}

std::vector<ModWish> read_wishes(const std::vector<std::string>& texts) {
    std::vector<ModWish> out;
    for (const std::string& t : texts) {
        if (auto w = ModWish::read(t)) {
            out.push_back(std::move(*w));
        }
    }
    return out;
}
// The list to remember. Those that are gone stay in it until a new game has told of them.
std::vector<std::string> wishes_of(const ModShelf& shelf) {
    std::vector<std::string> out;
    for (std::size_t i = 0; i < shelf.files.size(); ++i) {
        // A file nobody knows an id of has no place of its own to remember.
        if (!shelf.files[i].id().empty()) {
            out.push_back(
                ModWish{.id = shelf.files[i].id(), .digits = shelf.files[i].digits(), .on = shelf.files[i].wanted}
                    .text());
        }
    }
    for (const ModWish& w : shelf.gone) {
        if (out.size() < kMostMods) {
            out.push_back(w.text());
        }
    }
    return out;
}

std::string title_of(const ModFile& file, std::string_view language) {
    return file.read.mod ? file.read.mod->title(language) : file.read.title.empty() ? file.name : file.read.title;
}

// "a number" / "12 numbers in 3 tables".
std::string numbers_text(const mods::Mod& mod, bool german) {
    if (mod.numbers.size() == 1) {
        return german ? "1 Zahl der Regeln" : "1 number of the rules";
    }
    return german ? std::format("{} Zahlen der Regeln in {} {}", mod.numbers.size(), mod.tables,
                                mod.tables == 1 ? "Tabelle" : "Tabellen")
                  : std::format("{} numbers of the rules in {} {}", mod.numbers.size(), mod.tables,
                                mod.tables == 1 ? "table" : "tables");
}

// The signs of what is in a mod (S104).
std::string signs_of(const mods::Mod& mod, bool german) {
    std::string out;
    const auto sign = [&](bool there, std::string_view en, std::string_view de) {
        if (there) {
            out += out.empty() ? "" : ", ";
            out += german ? de : en;
        }
    };
    sign(!mod.numbers.empty(), "Rules", "Regeln");
    sign(mod.names > 0, "Names", "Namen");
    sign(mod.sounds > 0, "Sounds", "Töne");
    sign(mod.pictures > 0, "Pictures", "Bilder");
    return out;
}

}  // namespace

// ---- the choice -----------------------------------------------------------------------------------------------------

std::filesystem::path mods_folder(const Options& options) {
    if (!options.mods_dir.empty()) {
        return content::from_utf8(options.mods_dir);
    }
    const std::filesystem::path saves = run_by_machine(options) ? std::filesystem::path{} : default_saves_dir();
    return saves.empty() ? saves : saves.parent_path() / "mods";
}

std::optional<ModWish> ModWish::read(std::string_view text) {
    ModWish out{.on = !text.starts_with('-')};
    text.remove_prefix(out.on ? 0 : 1);
    const std::size_t colon = text.find(':');
    if (colon == std::string_view::npos || !package::is_package_id(text.substr(0, colon))) {
        return std::nullopt;
    }
    out.id = text.substr(0, colon);
    out.digits = text.substr(colon + 1);
    const bool number =
        out.digits.size() == kDigits && out.digits.find_first_not_of("0123456789abcdef") == out.digits.npos;
    return number || out.digits == kFolderDigits ? std::optional{std::move(out)} : std::nullopt;
}

std::string ModWish::text() const {
    return std::format("{}{}:{}", on ? "" : "-", id, digits);
}

std::string ModFile::digits() const {
    return sha256.empty() ? std::string{kFolderDigits} : sha256.substr(0, kDigits);
}

int mod_folder_looks() noexcept {
    return looks;
}

ModShelf look_at_mods(const Options& options, const Session& session) {
    ModShelf out;
    if (is_classic(session) || options.no_mods || !session.rules) {
        return out;
    }
    if (!options.mods.empty()) {  // --mod: just these, all on, in this order
        out.fixed = true;
        for (const std::string& path : options.mods) {
            out.files.push_back(read_file(content::from_utf8(path), session.rules, true));
            out.files.back().wanted = true;
            out.on.push_back(out.files.back().read.mod != nullptr);
        }
    } else {
        ++looks;
        out.folder = mods_folder(options);
        for (const std::filesystem::path& path : files_in(out.folder)) {
            out.files.push_back(read_file(path, session.rules, false));
        }
        put_in_order(out, read_wishes(session.mods));
    }
    settle(out, session.rules);
    OPENMOO2_LOG_INFO("app", "mods: {} in {}, {} count for a new game, {} changed numbers", out.files.size(),
                      out.folder.empty() ? std::string{"the command line"} : log::path_str(out.folder),
                      out.order.size(), out.game.changes.lines().size());
    return out;
}

std::string take_mods(const Options& options, Session& session) {
    session.new_game_mods = {};
    session.new_game_mod_names.clear();
    const std::vector<ModWish> wishes = read_wishes(session.mods);
    if (is_classic(session) || options.no_mods ||
        (options.mods.empty() && std::ranges::none_of(wishes, &ModWish::on))) {
        return {};
    }
    ModShelf shelf = look_at_mods(options, session);
    const bool german = is_german(session);
    const std::string_view language = language_of(session);
    std::string out;
    std::size_t more = 0, said = 0;
    const auto say = [&](const std::string& text) {
        if (said == kMostTold) {
            ++more;
            return;
        }
        ++said;
        out += (out.empty() ? "" : "\n") + shortened(one_line(text), kLongestTold);
    };
    for (const ModWish& w : shelf.gone) {
        say(german ? std::format("Der Mod {} ist nicht mehr da oder hat sich geändert, seit du ihn eingeschaltet hast.",
                                 w.id)
                   : std::format("The mod {} is gone or has changed since you switched it on.", w.id));
    }
    for (std::size_t i = 0; i < shelf.files.size(); ++i) {
        const ModFile& f = shelf.files[i];
        if (f.wanted && !f.read.mod && !f.read.problems.empty()) {
            const auto mistake = std::ranges::find(f.read.problems, false, &package::Problem::warning);
            say(std::format("{}: {}", f.name, mistake->sentence(session.language)));
        } else if (!shelf.left_out[i].en.empty()) {
            say(std::format("{}: {}.", title_of(f, language), shelf.left_out[i].in(session.language)));
        }
    }
    if (!shelf.fault.en.empty()) {
        say(shelf.fault.in(session.language));
    }
    for (const std::size_t i : shelf.order) {
        session.new_game_mod_names.push_back(
            std::format("{} {}", title_of(shelf.files[i], language), shelf.files[i].read.head.version.text()));
    }
    session.new_game_mods = std::move(shelf.game);
    // Those that are gone are told once: the window cannot show them, so nobody could switch them off there.
    if (!shelf.gone.empty()) {
        shelf.gone.clear();
        session.mods = wishes_of(shelf);  // another version of one of them keeps its place, switched off
        if (session.remember_mods) {
            session.remember_mods(session.mods);
        }
    }
    if (more > 0) {
        out += german ? std::format("\nUnd {} weitere.", more) : std::format("\nAnd {} more.", more);
    }
    if (!out.empty()) {
        out +=
            german ? "\nDas neue Spiel beginnt ohne diese Änderungen." : "\nThe new game begins without these changes.";
    }
    return out;
}

std::string new_game_mod_names(const Session& session) {
    std::string out;
    for (const std::string& name : session.new_game_mod_names) {
        out += (out.empty() ? "" : ", ") + name;
    }
    return out;
}

// ---- the window -----------------------------------------------------------------------------------------------------

std::vector<ui::ModRow> mod_rows(const ModShelf& shelf, const Session& session) {
    const bool german = is_german(session);
    const std::string_view language = language_of(session);
    const auto own = [german](std::string_view en, std::string_view de) { return std::string{german ? de : en}; };
    std::vector<ui::ModRow> out;
    for (std::size_t i = 0; i < shelf.files.size(); ++i) {
        const ModFile& f = shelf.files[i];
        const package::Head& head = f.read.head;
        ui::ModRow row{.title = title_of(f, language), .on = f.wanted};
        const std::string author = head.authors.empty() ? std::string{} : head.authors.front().name;
        const auto mistake = std::ranges::find(f.read.problems, false, &package::Problem::warning);
        if (!f.read.mod) {
            row.usable = false;
            row.about = f.name;
            row.text = own("This mod cannot be used. ", "Dieser Mod lässt sich nicht verwenden. ") +
                       (mistake == f.read.problems.end() ? std::string{} : mistake->sentence(session.language));
            constexpr std::size_t kMost = 2 * kMostTold;  // nothing else stands in this box
            for (const package::Problem& p : f.read.problems | std::views::take(kMost)) {
                row.details +=
                    (row.details.empty() ? "" : "\n") + shortened(p.sentence(session.language), kLongestTold);
            }
            if (const std::size_t all = f.read.problems.size(); all > kMost) {
                row.details +=
                    german ? std::format("\nund {} weitere", all - kMost) : std::format("\nand {} more", all - kMost);
            }
            out.push_back(std::move(row));
            continue;
        }
        const mods::Mod& mod = *f.read.mod;
        row.signs = signs_of(mod, german);
        row.about = std::format("{}, {} {}, {}", author, own("version", "Version"), head.version.text(), head.licence);
        const auto line = [&row](const std::string& text) { row.text += (row.text.empty() ? "" : "\n") + text; };
        // First what the program has to say, then the author's words: the window may have no room for all of them.
        if (shelf.fixed) {
            line(own("Chosen with --mod for this run: switch and order cannot be changed here.",
                     "Mit --mod für diesen Lauf gewählt: Schalter und Reihenfolge lassen sich hier nicht ändern."));
        }
        if (!row.on && std::ranges::find(shelf.gone, head.id, &ModWish::id) != shelf.gone.end()) {
            line(own(
                "This is no longer the file you switched on. Switch it on again to use it.",
                "Das ist nicht mehr die Datei, die du eingeschaltet hast. Schalte sie wieder ein, damit sie zählt."));
        }
        if (f.sha256.empty() && std::ranges::count_if(shelf.files, [&](const ModFile& other) {
                                    return other.sha256.empty() && other.read.head.id == head.id;
                                }) > 1) {
            line(german ? std::format("Zwei Ordner haben die id {}: Gib jedem Mod eine eigene.", head.id)
                        : std::format("Two folders have the id {}: give each mod one of its own.", head.id));
        }
        if (!shelf.left_out[i].en.empty()) {
            line(own("Switched on, but does not count: ", "Eingeschaltet, zählt aber nicht: ") +
                 shelf.left_out[i].in(session.language) + ".");
        } else if (row.on && !shelf.fault.en.empty()) {
            line(shelf.fault.in(session.language));
        } else if (!mod.numbers.empty()) {
            line(own("Changes ", "Ändert ") + numbers_text(mod, german) + ". " +
                 (session.in_game ? own("Counts from the next new game on; this game goes on with its own rules.",
                                        "Zählt ab dem nächsten neuen Spiel; dieses Spiel geht mit seinen eigenen "
                                        "Regeln weiter.")
                                  : own("Counts from the next new game on.", "Zählt ab dem nächsten neuen Spiel.")));
        } else {
            line(own("Changes nothing in this version of OpenMOO2.", "Ändert in dieser Version von OpenMOO2 nichts."));
        }
        // Who wants the same number: the lower one has it.
        for (std::size_t k = 0; k < shelf.files.size(); ++k) {
            const auto wins = std::ranges::count_if(
                shelf.contests, [&](const mods::Contest& c) { return c.winner == i && c.loser == k; });
            const auto loses = std::ranges::count_if(
                shelf.contests, [&](const mods::Contest& c) { return c.winner == k && c.loser == i; });
            const std::string other = title_of(shelf.files[k], language);
            if (loses > 0) {
                line(german ? std::format("{} steht tiefer und bestimmt {} davon.", other, loses)
                            : std::format("{} stands lower and decides {} of them.", other, loses));
            }
            if (wins > 0) {
                line(german ? std::format("{} davon will auch {}; dieser hier steht tiefer und bestimmt.", wins, other)
                            : std::format("{} of them {} wants, too; this one stands lower and decides.", wins, other));
            }
        }
        const std::string summary = head.summary.empty()
                                        ? std::string{}
                                        : one_line(mod.words.find(head.summary, language, head.default_language));
        if (!summary.empty()) {
            line(own("The author says: ", "Der Autor schreibt: ") + summary);
        }
        const auto detail = [&row](const std::string& text) {
            row.details += (row.details.empty() ? "" : "\n") + text;
        };
        detail(std::format("{} {}", head.id, head.version.text()));
        const auto and_more = [&](std::size_t all) {
            if (all > kMostTold) {
                detail(german ? std::format("und {} weitere", all - kMostTold)
                              : std::format("and {} more", all - kMostTold));
            }
        };
        for (const package::Author& a : head.authors | std::views::take(kMostTold)) {
            detail(shortened(a.role.empty() ? a.name : std::format("{} ({})", a.name, a.role), kLongestNote));
        }
        and_more(head.authors.size());
        detail(own("Licence: ", "Lizenz: ") + head.licence);
        if (!mod.numbers.empty()) {
            detail(own("Changes ", "Ändert ") + numbers_text(mod, german) + ".");
        }
        // Three notes of both kinds together: the box is no higher than the screen.
        std::vector<std::string> notes;
        for (const package::Problem& p : f.read.problems) {
            notes.push_back(p.sentence(session.language));
        }
        for (const std::string& name : f.passed_over) {
            notes.push_back(own("Left out, no file of a mod: ", "Bleibt weg, keine Datei eines Mods: ") + name);
        }
        for (const std::string& note : notes | std::views::take(kMostTold)) {
            detail(shortened(note, kLongestNote));
        }
        and_more(notes.size());
        if (mod.sha256.empty()) {
            detail(own("A folder, which may change at any time.", "Ein Ordner, der sich jederzeit ändern kann."));
        } else {
            // In groups of four, so that two people can compare it by reading it aloud.
            constexpr std::size_t kGroup = 4;
            std::string number;
            for (std::size_t at = 0; at < mod.sha256.size(); at += kGroup) {
                number += (at == 0 ? "" : " ") + mod.sha256.substr(at, kGroup);
            }
            detail(own("Check number of the file: ", "Prüfnummer der Datei: ") + number);
            row.check = number.substr(0, 3 * kGroup + 2);  // 12 signs and their two blanks (#1713)
        }
        if (!summary.empty()) {
            detail(own("The author says: ", "Der Autor schreibt: ") + shortened(summary, kLongestSummaryTold));
        }
        out.push_back(std::move(row));
    }
    return out;
}

ui::ModsScreen::Actions mod_actions(Session& session, const std::shared_ptr<ModShelf>& shelf) {
    // Every change is remembered at once and asks anew which of them count.
    const auto changed = [&session, shelf] {
        session.mods = wishes_of(*shelf);
        if (session.remember_mods) {
            session.remember_mods(session.mods);
        }
        settle(*shelf, session.rules);
        return mod_rows(*shelf, session);
    };
    ui::ModsScreen::Actions actions;
    actions.toggle = [&session, shelf, changed](std::size_t row) {
        if (shelf->fixed) {
            return mod_rows(*shelf, session);
        }
        ModFile& file = shelf->files[row];
        shelf->on[row] = file.wanted = !file.wanted && file.read.mod != nullptr;
        // Whoever switches the new version has seen that the old one is gone.
        std::erase_if(shelf->gone, [&file](const ModWish& w) { return w.id == file.id(); });
        OPENMOO2_LOG_INFO("app", "mod {} {} switched {}", file.id(), file.read.head.version.text(),
                          shelf->on[row] ? "on" : "off");
        return changed();
    };
    actions.move = [&session, shelf, changed](std::size_t row, bool down) {
        if (shelf->fixed) {
            return mod_rows(*shelf, session);
        }
        const std::size_t to = down ? row + 1 : row - 1;
        std::swap(shelf->files[row], shelf->files[to]);
        const bool was = shelf->on[row];
        shelf->on[row] = shelf->on[to];
        shelf->on[to] = was;
        return changed();
    };
    return actions;
}

Expected<std::unique_ptr<ui::Screen>, std::string> open_mods(const Options& options, Session& session) {
    if (is_classic(session)) {
        return Unexpected<std::string>{"mods are a part of the Remake; Classic is the original game"};
    }
    if (!session.assets || !session.rules) {
        return Unexpected<std::string>{"mods: the data or the rule tables are not open"};
    }
    auto art = ui::load_metal_art(*session.assets);
    if (!art) {
        return Unexpected<std::string>{art.error()};
    }
    const auto shelf = std::make_shared<ModShelf>(look_at_mods(options, session));
    if (!shelf->folder.empty()) {  // the player is sent there to put a file in
        std::error_code ec;        // not made: the window names it all the same
        std::filesystem::create_directories(shelf->folder, ec);
    }
    std::string nothing =
        options.no_mods
            ? (is_german(session) ? std::string{"Das Programm wurde mit --no-mods gestartet: Alle Mods sind aus."}
                                  : std::string{"The program was started with --no-mods: all mods are off."})
        : is_german(session)
            ? std::format(
                  "Hier ist noch kein Mod. Lege die Datei eines Mods (.ommod) in diesen Ordner und öffne das "
                  "Fenster noch einmal: {}",
                  content::to_utf8(shelf->folder))
            : std::format(
                  "There is no mod yet. Put the file of a mod (.ommod) into this folder and open the window "
                  "again: {}",
                  content::to_utf8(shelf->folder));
    return std::unique_ptr<ui::Screen>{std::make_unique<ui::ModsScreen>(
        std::move(*art), mod_rows(*shelf, session), std::move(nothing), session.language, mod_actions(session, shelf))};
}

}  // namespace openmoo2::app
