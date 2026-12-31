// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A campaign dropped on the window (#2526). The question holds the checked bytes until the player answers.
#include "campaign_drop.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "campaign_boxes.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/folder_lock.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/read_file.hpp"
#include "openmoo2/core/safe_file.hpp"
#include "openmoo2/core/sha256.hpp"
#include "openmoo2/package/names.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/campaign_list_screen.hpp"
#include "openmoo2/ui/choice_box.hpp"
#include "openmoo2/ui/screen_stack.hpp"

namespace openmoo2::app {
namespace {
namespace fs = std::filesystem;

// The folder itself is no link or junction. What stands above it is the player's own: a user folder can lie on another
// drive.
bool safe_folder(const fs::path& folder) {
    if (folder.empty()) {
        return false;
    }
    std::error_code ec;
    const auto kind = fs::symlink_status(folder, ec).type();
    return kind == fs::file_type::directory || kind == fs::file_type::not_found;
}

bool plain_file(const fs::path& file) {
    std::error_code ec;
    return fs::symlink_status(file, ec).type() == fs::file_type::regular;
}

// A possible replacement is one file in the player's folder. Never a folder, a run or an editor project.
struct Installed {
    fs::path file{};
    std::string version{}, number{};
    bool operator==(const Installed&) const = default;
};

// Compare the files themselves, even when their names tell a different story. An exact match wins over any version.
std::optional<Installed> installed(const fs::path& folder, const campaign::Campaign& incoming,
                                   std::string_view number) {
    if (!safe_folder(folder)) {
        return std::nullopt;
    }
    bool unread = false, more = false;
    const auto paths = campaigns_in(folder, &unread, &more);
    const auto wanted = package::PackageVersion::read(incoming.version);
    const auto patience = std::make_shared<Patience>();
    Installed match;
    for (const auto& path : paths) {
        if (campaign_ending(path) != campaign::campaign_format().ending || !plain_file(path)) {
            continue;
        }
        const auto archive = package::Archive::open(campaign::campaign_format(), path, patience);
        if (!archive) {
            unread = unread || archive.error().held;
            continue;
        }
        if ((*archive)->sha256() == number) {
            return Installed{path, incoming.version, (*archive)->sha256()};
        }
        auto files = campaign::files_of(**archive);
        if (!files || files->file_sha256.empty()) {
            continue;
        }
        const auto current = campaign::open_package(std::move(*files));
        if (!current || (*current)->campaign.id != incoming.id) {
            continue;
        }
        if (match.file.empty() || (package::PackageVersion::read(match.version) != wanted &&
                                   package::PackageVersion::read((*current)->campaign.version) == wanted)) {
            match = {path, (*current)->campaign.version, (*current)->files.file_sha256};
        }
    }
    if (unread || more) {
        return std::nullopt;  // the rest could hold this very file
    }
    return match;
}

// Check again before removing a file or counting a new one as written.
bool still_there(const fs::path& file, std::string_view number) {
    if (!plain_file(file)) {
        return false;
    }
    const auto bytes = read_file_bytes(file, package::kMostPackageBytes, kPatience);
    return bytes && sha256_hex(std::span<const std::uint8_t>{*bytes}) == number;
}

// The first word of a valid id can still be a DOS device. Keep the name portable.
fs::path free_name(const fs::path& folder, const campaign::Campaign& c, std::string_view number) {
    if (!package::is_package_id(c.id) || !package::PackageVersion::read(c.version) || !package::is_sha256(number)) {
        return {};
    }
    const auto first = c.id.substr(0, c.id.find('.'));
    const bool device = first == "con" || first == "prn" || first == "aux" || first == "nul" ||
                        (first.size() == 4 && (first.starts_with("com") || first.starts_with("lpt")) &&
                         first.back() >= '0' && first.back() <= '9');
    const auto stem = std::format("{}{}-{}-{}", device ? "-" : "", c.id, c.version, number.substr(0, 8));
    for (std::size_t n = 1; n <= kMostListed + 1; ++n) {
        const auto name = n == 1 ? stem : std::format("{}-{}", stem, n);
        const auto path = folder / (name + ".omcampaign");
        std::error_code ec;
        if (fs::symlink_status(path, ec).type() == fs::file_type::not_found) {
            return path;
        }
        if (ec) {
            break;
        }
    }
    return {};
}

// Takes the file away that the player agreed to replace, and no other: it first gets a name nobody else uses, and only
// then its bytes are looked at. What another program has put into its place meanwhile comes back. That name is one the
// list shows, so an end of the program in between loses nothing.
bool retire(const fs::path& folder, const Installed& old) {
    if (!still_there(old.file, old.number)) {
        return false;
    }
    const auto stem = content::to_utf8(old.file.stem());
    fs::path aside;
    std::error_code ec;
    for (std::size_t n = 1; aside.empty() && !ec && n <= kMostListed + 1; ++n) {
        auto path = folder / content::from_utf8(std::format("{}-old-{}.omcampaign", stem, n));
        if (move_to_free_name(old.file, path, ec)) {
            aside = std::move(path);
        }
    }
    if (aside.empty()) {
        return false;
    }
    if (still_there(aside, old.number) && fs::remove(aside, ec)) {
        return true;
    }
    (void)move_to_free_name(aside, old.file, ec);  // when somebody has the place, it stays under its new name
    OPENMOO2_LOG_WARN("app", "campaign {} changed while it was replaced: it stays", old.number);
    return false;
}

// Never truncate a file. Only after the new copy is safe may the one in the question go.
std::string install(Session& session, const fs::path& folder, const campaign::Package& incoming,
                    const std::vector<std::uint8_t>& bytes, const Installed& old, bool replace) {
    const auto& number = incoming.files.file_sha256;
    std::error_code ec;
    fs::create_directories(folder, ec);  // whoever plays from a folder named by hand may have none above it (#2830)
    const FolderLock lock(folder);       // no other OpenMOO2 adds or replaces one between the look and the copy
    if (lock.busy() || session.program_is_classic() || installed(folder, incoming.campaign, number) != old) {
        return campaign_words(session, "The campaigns have changed. Drop the file again.",
                              "Die Kampagnen haben sich geändert. Zieh die Datei noch einmal ins Fenster.");
    }
    // One more than the list shows would hide another one.
    const auto listed = campaigns_in(folder);
    const auto campaigns =
        std::ranges::count_if(listed, [](const fs::path& p) { return campaign_ending(p) != ".zip" || !plain_file(p); });
    if (!replace && campaigns >= static_cast<std::ptrdiff_t>(kMostListed)) {
        return campaign_words(session, "The list has room for 200 campaigns. Remove one first, or replace one.",
                              "Die Liste fasst 200 Kampagnen. Entferne erst eine oder ersetze eine.");
    }
    const auto file = ec || !safe_folder(folder) ? fs::path{} : free_name(folder, incoming.campaign, number);
    if (file.empty() || create_file(file, bytes) || !still_there(file, number) || !flush_folder(folder)) {
        OPENMOO2_LOG_ERROR("app", "campaign {} could not be stored in {}", number, log::path_str(folder));
        return campaign_words(session, "The campaign could not be copied. Check the folder and the free space.",
                              "Die Kampagne ließ sich nicht kopieren. Prüfe den Ordner und den freien Platz.");
    }
    session.campaign_files_changed = true;
    if (replace && !old.file.empty() && (!safe_folder(folder) || !retire(folder, old))) {
        // With both a full list would hide one, and nothing could be added any more. The new one is still the player's.
        if (campaigns >= static_cast<std::ptrdiff_t>(kMostListed) && still_there(file, number) &&
            fs::remove(file, ec)) {
            OPENMOO2_LOG_WARN("app", "campaign {} stays, so {} is taken back: the list is full", old.number, number);
            return campaign_words(
                session, "The old file could not be removed, and the list is full. Nothing was changed.",
                "Die alte Datei ließ sich nicht entfernen, und die Liste ist voll. Es hat sich nichts "
                "geändert.");
        }
        return campaign_words(session, "The new campaign was copied. The old file could not be removed.",
                              "Die neue Kampagne wurde kopiert. Die alte Datei ließ sich nicht entfernen.");
    }
    OPENMOO2_LOG_INFO("app", "campaign {} added to {}", number, log::path_str(folder));
    return {};
}

// Whoever got a damaged file can do nothing with names of files and numbers of bytes: these are for the log (#2836).
std::string cannot_be_read(const Session& session, std::string_view why) {
    OPENMOO2_LOG_ERROR("app", "a dropped campaign cannot be read: {}", log::untrusted(why, 400));
    return campaign_words(
        session,
        "This file is damaged, or it is no campaign. Get it once more from where you found it. The log file of the "
        "program says what exactly is wrong.",
        "Diese Datei ist beschädigt, oder sie ist keine Kampagne. Hol sie dir noch einmal dort, wo du sie gefunden "
        "hast. Was genau nicht stimmt, steht in der Protokolldatei des Programms.");
}
// A whole archive with a campaign the game refuses. One for a newer OpenMOO2 has no mistake and says so.
std::string cannot_be_played(const Session& session, const std::vector<campaign::Problem>& problems) {
    OPENMOO2_LOG_ERROR("app", "a dropped campaign cannot be played: {}",
                       log::untrusted(campaign::sentences_of(problems), 4000));
    const auto newer = std::ranges::find_if(problems, [](const campaign::Problem& p) {
        return p.fault == campaign::Fault::other_format || p.fault == campaign::Fault::not_playable_yet;
    });
    if (newer != problems.end()) {
        return session.language == Language::german && !newer->text_de.empty() ? newer->text_de : newer->text;
    }
    return campaign_words(
        session,
        "This campaign has mistakes in it and cannot be played. Only its author can repair it. The log file of the "
        "program says what exactly is wrong.",
        "In dieser Kampagne stecken Fehler, man kann sie nicht spielen. Nur ihr Autor kann sie berichtigen. Was genau "
        "nicht stimmt, steht in der Protokolldatei des Programms.");
}

// Release the archive before inspecting other files. Only the original bytes and the playable texts stay. The error is
// one for the log.
Expected<campaign::PackageFiles, std::string> dropped_files(const std::vector<std::uint8_t>& bytes) {
    const auto archive = package::Archive::read_bytes(campaign::campaign_format(), bytes, "drop");
    if (!archive) {
        return Unexpected{archive.error().sentence(Language::english)};
    }
    return campaign::files_of(**archive);
}

// Keep the author's words in their own fields, above the numbers and the question.
std::string preview(const Session& session, const campaign::Package& incoming, const Installed& old) {
    const auto& c = incoming.campaign;
    const bool de = session.language == Language::german;
    const auto field = [](std::string text) {
        std::ranges::replace(text, '\n', ' ');
        return text;
    };
    std::string authors, languages;
    for (const auto& author : c.authors) {
        authors += (authors.empty() ? "" : ", ") + field(author.name);
    }
    for (const auto& language : c.languages) {
        languages += (languages.empty() ? "" : ", ") + language;
    }
    std::string text = "Name: " + field(campaign_title(session, incoming)) + "\n" + (de ? "Von: " : "By: ") + authors +
                       "\nVersion: " + c.version + "\n" + (de ? "Sprachen: " : "Languages: ") + languages + "\n";
    if (!c.summary.empty()) {
        text +=
            (de ? "Beschreibung: " : "Description: ") + field(incoming.texts.find(c.summary, de ? "de" : "en")) + "\n";
    }
    const auto& number = incoming.files.file_sha256;
    std::size_t digits = 16;
    while (digits < number.size() && old.number.starts_with(number.substr(0, digits))) {
        digits += 4;
    }
    text += (de ? "Prüfzahl: " : "Check number: ") + ui::grouped_check_number(number, digits);
    if (old.file.empty()) {
        return text + (de ? "\nIn den Ordner der Kampagnen kopieren?" : "\nCopy to the campaigns folder?");
    }
    text += (de ? "\nSchon da: Version " : "\nAlready here: version ") + old.version + "\n" +
            ui::grouped_check_number(old.number, digits);
    if (package::PackageVersion::read(old.version) == package::PackageVersion::read(c.version)) {
        text += de ? "\nJemand hat die Datei geändert." : "\nSomebody has changed the file.";
    }
    return text + (de ? "\nBegonnene Spiele behalten ihre Kopie." : "\nGames in progress keep their own copy.");
}

}  // namespace

std::string campaign_zip_hint(const Session& session) {
    return campaign_words(session, "For a campaign, change .zip to .omcampaign without unpacking the file.",
                          "Ist das eine Kampagne, ändere die Endung von .zip in .omcampaign, ohne sie zu entpacken.");
}

CampaignDrop review_campaign_drop(const Options& options, Session& session, const fs::path& file) {
    if (session.program_is_classic()) {
        return {};
    }
    const auto ending = campaign_ending(file);
    if (ending == ".zip") {
        return {campaign_zip_hint(session)};
    }
    if (ending != campaign::campaign_format().ending) {
        return {};
    }
    if (!plain_file(file)) {
        return {campaign_words(session, "Drop a campaign file, not a folder or a link.",
                               "Zieh eine Kampagnendatei ins Fenster, keinen Ordner oder Link.")};
    }
    const bool de = session.language == Language::german;
    auto bytes = read_file_bytes(file, package::kMostPackageBytes, kPatience);
    if (!bytes && bytes.error().why == ReadError::Why::too_large) {
        OPENMOO2_LOG_ERROR("app", "a dropped campaign cannot be read: {}", bytes.error().text());
        return {campaign_words(session, "This file is too large for a campaign.",
                               "Diese Datei ist zu groß für eine Kampagne.")};
    }
    if (!bytes) {
        return {std::format("{}: {}.",
                            campaign_words(session, "The file cannot be used", "Die Datei lässt sich nicht verwenden"),
                            de ? bytes.error().text_de() : bytes.error().text())};
    }
    auto files = dropped_files(*bytes);
    if (!files) {
        return {cannot_be_read(session, files.error())};
    }
    auto incoming = campaign::open_package(std::move(*files));
    if (!incoming) {
        return {cannot_be_played(session, incoming.error())};
    }
    if (session.assets) {
        if (auto fault = without_room(session, **incoming); !fault.empty()) {
            return {std::move(fault)};
        }
    }
    const auto folder = campaign_folder(options);
    const auto old = installed(folder, (*incoming)->campaign, (*incoming)->files.file_sha256);
    if (!old) {
        return {campaign_words(session, "The campaigns folder cannot be checked completely.",
                               "Der Kampagnenordner lässt sich nicht vollständig prüfen.")};
    }
    if (old->number == (*incoming)->files.file_sha256) {
        return {campaign_words(session, "You have this campaign file already.", "Du hast diese Kampagnendatei schon.")};
    }
    return {.text = preview(session, **incoming, *old),
            .conflict = !old->file.empty(),
            .install = [&session, folder, package = *incoming, old = *old,
                        data = std::make_shared<std::vector<std::uint8_t>>(std::move(*bytes))](bool replace) {
                return install(session, folder, *package, *data, old, replace);
            }};
}

void DroppedFiles::add_early(std::string file) {
    add(std::move(file));
    waited_ = waited_ || waiting();
}

void DroppedFiles::add(std::string file) {
    const auto ending = campaign_ending(content::from_utf8(file));
    if (ending != campaign::campaign_format().ending && ending != ".zip") {
        return;  // nothing for this program
    }
    if (file_.empty()) {
        file_ = std::move(file);
    } else if (file != file_) {
        ++others_;
    }
}

bool DroppedFiles::may_ask(const Session& session, ui::ScreenStack& stack) {
    // Nobody at another computer waits for this question, no battle and no answer of the turn, and a folder that is
    // changing right now has no use for it.
    // A choice whose first page is only text asks nothing binding yet, but it is one question all the same.
    constexpr std::array<std::string_view, 5> kBusy{"turn-battles", "tactical", "ground-combat", "import",
                                                    "choice-box"};
    return !session.net_game && !session.run.active && !stack.top()->binding_question() &&
           std::ranges::none_of(kBusy, [&](std::string_view name) { return stack.has(name); });
}

void DroppedFiles::take_up(const Options& options, Session& session, ui::ScreenStack& stack) {
    if (file_.empty() || !session.assets || stack.empty() || stack.fading() || ui::is_film(stack.top()->name())) {
        return;  // a film or a fade is over soon: no word about that
    }
    if (!may_ask(session, stack)) {
        if (!std::exchange(waited_, true)) {
            OPENMOO2_LOG_INFO("app", "a dropped campaign waits: {} is open", stack.top()->name());
        }
        return;
    }
    std::string before;
    if (waited_) {
        before = campaign_words(session, "You dropped this file a while ago. It had to wait until now.\n",
                                "Du hast diese Datei vorhin ins Fenster gezogen. Sie musste bis jetzt warten.\n");
    }
    if (others_ != 0) {
        before += campaign_words(session, "Only one file at a time: drop the others again.\n",
                                 "Immer nur eine Datei: Zieh die anderen noch einmal ins Fenster.\n");
    }
    const auto file = content::from_utf8(std::exchange(file_, {}));
    waited_ = false;
    others_ = 0;
    stack.request(drop_campaign(options, session, file, before));
}

ui::Transition drop_campaign(const Options& options, Session& session, const fs::path& file, std::string_view before) {
    auto drop = review_campaign_drop(options, session, file);
    if (drop.text.empty() || !session.assets) {
        return ui::Transition::stay();
    }
    drop.text.insert(0, before);
    const auto tell = [&session](const std::string& text) {
        return show_campaign_boxes(session, {{campaign_words(session, "Campaign", "Kampagne"), text}}, {},
                                   ui::BoxPlace::screen);
    };
    if (!drop.install) {
        return tell(drop.text);
    }
    auto art = ui::load_notice_box_art(*session.assets);
    auto fonts = session.assets->fonts();
    if (!art || !fonts) {
        return ui::Transition::stay();
    }
    const auto words = [&session](std::string_view en, std::string_view de) {
        return render::utf8_to_font_text(campaign_words(session, en, de));
    };
    std::vector<ui::ChoiceOption> answers;
    if (drop.conflict) {
        answers.push_back({.text = words("KEEP BOTH", "BEIDE BEHALTEN")});
        answers.push_back({.text = words("REPLACE", "ERSETZEN")});
    } else {
        answers.push_back({.text = words("COPY", "KOPIEREN")});
    }
    const auto cancel = answers.size();
    answers.push_back({.text = words("CANCEL", "ABBRECHEN")});
    // Nothing else says that it worked: also in the list the new one can stand on another page (#2837).
    const auto copied = campaign_words(session, "The campaign was copied and stands in the list of campaigns now.",
                                       "Die Kampagne wurde kopiert und steht jetzt in der Liste der Kampagnen.");
    const auto replaced = campaign_words(session, "The campaign was replaced by the new one.",
                                         "Die Kampagne wurde durch die neue ersetzt.");
    const auto choose = [tell, cancel, copied, replaced, save = std::move(drop.install)](std::size_t option) {
        if (option == cancel) {
            return ui::Transition::pop();
        }
        const auto error = save(option == 1);
        return tell(!error.empty() ? error : option == 1 ? replaced : copied);
    };
    return ui::Transition::push(std::make_unique<ui::ChoiceBoxScreen>(
        *art, *fonts,
        ui::ChoiceBoxScreen::Words{.title = words("Campaign", "Kampagne"),
                                   .text = render::utf8_to_font_text(drop.text),
                                   .back = words("Back", "Zurück"),
                                   .next = words("Next", "Weiter")},
        std::move(answers), ui::ChoiceBoxScreen::Hooks{.choose = choose, .leave = [] { return ui::Transition::pop(); }},
        ui::BoxPlace::screen));
}

}  // namespace openmoo2::app
