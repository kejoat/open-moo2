// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Save folders, the ten slots, auto and quick saves, and loading into the running session (save_slots.hpp). The names
// of saves and leaders are the player's or the game's texts: the log gets the slot, the file and sizes only.
#include "openmoo2/app/save_slots.hpp"

#if !defined(_WIN32)
#include <unistd.h>
#endif

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cstring>
#include <ctime>
#include <format>
#include <fstream>
#include <span>
#include <system_error>
#include <utility>

#include "battle_questions.hpp"
#include "campaign_boxes.hpp"
#include "openmoo2/app/campaign_game.hpp"
#include "openmoo2/app/data_names.hpp"
#include "openmoo2/app/deleted_saves.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/app/kept_games.hpp"
#include "openmoo2/app/run_turns.hpp"
#include "openmoo2/app/saved_rules.hpp"
#include "openmoo2/app/settings_store.hpp"
#include "openmoo2/content/error.hpp"
#include "openmoo2/content/importer.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/folder_lock.hpp"
#include "openmoo2/core/local_time.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/long_path.hpp"
#include "openmoo2/core/read_file.hpp"
#include "openmoo2/core/safe_file.hpp"
#include "openmoo2/core/utf8.hpp"
#include "openmoo2/formats/text.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/remake_save.hpp"
#include "openmoo2/save/save_with_sidecar.hpp"
#include "openmoo2/save/seats.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/ui/assets.hpp"
#include "running_session.hpp"
#include "save_look.hpp"

namespace openmoo2::app {
namespace fs = std::filesystem;
namespace {

constexpr std::string_view kOriginalSuffix = ".GAM";
constexpr std::string_view kQuickSaveName = "QUICKSAVE";

// The file `name` of a folder in any letter case; empty = none. A case-sensitive disk may hold several: then the one
// written last, and when nobody knows which one that is the very name the program writes (#2237).
fs::path find_file(const std::vector<fs::path>& files, std::string_view name) {
    const std::string wanted = content::to_upper_ascii(name);
    std::vector<fs::path> found;
    std::ranges::copy_if(files, std::back_inserter(found), [&wanted](const fs::path& f) {
        return content::to_upper_ascii(content::to_utf8(f.filename())) == wanted;
    });
    if (found.size() < 2) {
        return found.empty() ? fs::path{} : std::move(found.front());
    }
    std::ranges::sort(found);  // a folder lists them in any order
    const auto own = std::ranges::find(found, name, [](const fs::path& f) { return content::to_utf8(f.filename()); });
    fs::path out = own != found.end() ? *own : found.front();
    for (const fs::path& f : found) {
        if (written_order(written_at(f), written_at(out)) > 0) {
            out = f;
        }
    }
    return out;
}

// The files of a folder; none when it cannot be read.
std::vector<fs::path> files_of(const fs::path& dir) {
    std::vector<fs::path> out;
    std::error_code ec;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code type_ec;
        if (it->is_regular_file(type_ec) && listed_name(it->path())) {
            out.push_back(it->path());
        }
    }
    return out;
}

// In any letter case.
bool has_suffix(const fs::path& file, std::string_view suffix) {
    return content::to_upper_ascii(content::to_utf8(file.extension())) == content::to_upper_ascii(suffix);
}

}  // namespace

std::optional<SaveTime> file_time(const fs::path& file) {
    std::error_code ec;
    const auto written = fs::last_write_time(file, ec);
    if (ec) {
        return std::nullopt;
    }
    // The file clock's epoch differs between the standard libraries: measured against "now" on both clocks.
    const auto age = std::chrono::duration_cast<std::chrono::seconds>(fs::file_time_type::clock::now() - written);
    // Rounded to the nearest second so that the two clock reads never move the time below its minute.
    const std::time_t when = std::chrono::system_clock::to_time_t(
        std::chrono::round<std::chrono::seconds>(std::chrono::system_clock::now()) - age);
    const std::optional<std::tm> local = local_time(when);
    if (!local) {
        return std::nullopt;
    }
    return SaveTime{local->tm_year + 1900, local->tm_mon + 1, local->tm_mday, local->tm_hour, local->tm_min};
}

namespace {

std::string slot_file_name(int number, std::string_view suffix) {
    return std::format("SAVE{}{}", number, suffix);
}

// The message without the folder in front of the file name: the boxes are narrow.
std::string short_message(std::string text, const fs::path& file) {
    const std::string name = content::to_utf8(file.filename());
    std::string slashes = content::to_utf8(file);
    std::ranges::replace(slashes, '\\', '/');
    for (const std::string& full : {content::to_utf8(file), slashes}) {
        for (std::size_t at = text.find(full); full != name && at != std::string::npos; at = text.find(full, at + 1)) {
            text.replace(at, full.size(), name);
        }
    }
    return text;
}

// Creates the folder of a save; an error text when the program cannot or must not write there.
std::string prepare_folder(const fs::path& dir) {
    std::string problem = save_folder_problem(dir);
    if (problem.empty()) {
        std::error_code ec;
        fs::create_directories(dir, ec);
        if (ec) {
            problem = std::format("cannot create the folder '{}': {}", content::to_utf8(dir), ec.message());
        }
    }
    if (!problem.empty()) {
        OPENMOO2_LOG_ERROR("app", "no save written: {}", problem);
    }
    return problem;
}

// Why a file was not written over, for the log.
std::string in_the_way_error(const Session& session) {
    const InTheWay& w = session.own_files->in_the_way;
    const std::string name = content::to_utf8(w.file.filename());
    const std::string_view what = w.same_game       ? "another state of this game"
                                  : w.stardate == 0 ? "no save"
                                                    : "another game";
    switch (w.why) {
        case InTheWay::Why::held:
            return std::format("{} is held by another program", name);
        case InTheWay::Why::no_copy:
        case InTheWay::Why::nothing:
            break;
    }
    return std::format("{} holds {} that cannot be kept", name, what);
}

// Writes `game` over `file` when what stands there may go or is kept (kept_games.hpp); the error text.
std::string write_over_file(const Session& session, const save::SaveFile& game, const fs::path& file, SaveWriter who) {
    if (same_file(file, session.own_files->spared)) {
        return "the player is about to load it";
    }
    if (session.game_is_remake() && save::is_original_save(first_file_bytes(file, save::kOriginalHeadSize))) {
        return write_game_save(session, game, file);  // refuses it (#574), so nothing has to make way
    }
    undo_half_deletions(file.parent_path());    // else this save would take the place of one that is to come back
    const FolderLock lock(file.parent_path());  // no other program writes there between the look and the save
    Keeping keeping(session, who, game);
    if (!keeping.make_way(file)) {
        return in_the_way_error(session);
    }
    std::string err = write_game_save(session, game, file);
    if (err.empty()) {
        keeping.written();
    }
    return err;
}

// Whether the slot shows this file under another letter case, and `file` itself stands elsewhere in the lists
// (#2237). A game of Classic writes over its own older states, but the player means the one the slot shows: this one
// gets a copy first. The Remake keeps what would be lost anyway.
bool hides_behind_twin(const Session& session, const fs::path& dir, const fs::path& file) {
    std::error_code ec;
    if (!session.game_is_classic() || !fs::is_regular_file(file, ec) || same_file(file, session.own_files->spared)) {
        return false;
    }
    const fs::path shown = find_file(files_of(dir), content::to_utf8(file.filename()));
    // On Windows both names are one file: nothing is hidden there.
    return !shown.empty() && shown.filename() != file.filename() && !same_file(shown, file);
}

// Writes `copy` to `dir`/SAVEn in the format of the game's mode, never over another game that could not be kept.
std::string write_slot(const Session& session, const fs::path& dir, int number, save::SaveFile copy, SaveWriter who) {
    session.own_files->in_the_way = {};
    if (dir.empty()) {
        return "there is no save folder (give one with --save-dir)";
    }
    if (std::string problem = prepare_folder(dir); !problem.empty()) {
        return problem;
    }
    copy.header.save_counter = static_cast<std::uint8_t>(number - 1);
    for (std::size_t i = 0; i < kBattleSwitchFields.size(); ++i) {
        copy.header.raw[save::kBattleSwitchOffset + i] = session.options.battle.*kBattleSwitchFields[i].field ? 1 : 0;
    }
    const fs::path file = game_save_path(session, dir, std::format("SAVE{}", number));
    if (hides_behind_twin(session, dir, file) && !keep_as_backup(file, session.own_files->spared) &&
        who == SaveWriter::automatic) {
        session.own_files->in_the_way = {.why = InTheWay::Why::no_copy, .file = file, .same_game = true};
        return in_the_way_error(session);
    }
    if (std::string err = write_over_file(session, copy, file, who); !err.empty()) {
        if (same_file(file, session.own_files->spared)) {
            OPENMOO2_LOG_INFO("app", "slot {} stays as it is: {}", number, err);
            return err;
        }
        OPENMOO2_LOG_ERROR("app", "slot {} not written to {}: {}", number, log::path_str(file), err);
        return short_message(std::move(err), file);
    }
    OPENMOO2_LOG_INFO("app", "game saved to slot {}: {} (stardate {}, {} letters of name)", number, log::path_str(file),
                      save::full_stardate(copy), copy.header.description.size());
    return {};
}

}  // namespace

bool SaveList::empty() const noexcept {
    return std::ranges::all_of(slots, [](const SaveSlot& s) { return s.state == SlotState::empty; });
}

fs::path save_folder(const Options& options, const ComfortSettings& settings) {
    if (!options.save_dir.empty()) {
        return content::from_utf8(options.save_dir);
    }
    if (!settings.save_dir.empty()) {
        return content::from_utf8(settings.save_dir);
    }
    return run_by_machine(options) ? fs::path{} : default_saves_dir();
}

std::vector<fs::path> original_save_folders(const fs::path& data_dir) {
    fs::path game = data_dir;
    std::error_code ec;
    if (fs::exists(data_dir / content::kManifestName, ec)) {
        // An imported copy: the saves stayed where the data came from (a folder; a disc image has none).
        try {
            game = content::from_utf8(content::read_manifest(data_dir).source);
        } catch (const content::ImportError& e) {
            OPENMOO2_LOG_INFO("app", "no saves of the original game listed: {}", e.what());
            return {};
        }
    }
    std::vector<fs::path> out;
    // One of the digital editions keeps its saves in a folder of its own below the game.
    for (const fs::path& dir : {game, game / "cloud_saves"}) {
        if (!dir.empty() && fs::is_directory(dir, ec)) {
            out.push_back(dir);
        }
    }
    OPENMOO2_LOG_DEBUG("app", "folders with saves of the original game for data '{}': {}", log::path_str(data_dir),
                       out.size());
    return out;
}

std::string save_folder_problem(const fs::path& dir) {
    for (const fs::path& f : files_of(dir)) {
        if (has_suffix(f, ".LBX") || content::to_upper_ascii(content::to_utf8(f.filename())) == "ORION2.EXE") {
            return std::format(
                "the save folder '{}' belongs to the original game, the program never writes there; choose another "
                "one with --save-dir",
                content::to_utf8(dir));
        }
    }
    return {};
}

std::string script_close_problem(const Options& options) {
    if (options.save_dir.empty()) {
        return "the command 'close' of an input script saves the game and needs a folder of its own (--save-dir DIR)";
    }
    const fs::path players = default_saves_dir().parent_path();
    if (players.empty()) {
        return {};
    }
    const auto plain = [](const fs::path& p) { return content::to_upper_ascii(content::to_utf8(p)); };
    std::error_code ec;
    const std::string players_name = plain(fs::weakly_canonical(players, ec));
    for (const std::string& given : {options.save_dir, options.auto_save_dir}) {
        if (given.empty()) {
            continue;
        }
        // The folder itself and every one above it: the player's may not be among them, under no other name either.
        fs::path at = fs::weakly_canonical(fs::absolute(content::from_utf8(given), ec), ec);
        for (;; at = at.parent_path()) {
            if (fs::equivalent(at, players, ec) || plain(at) == players_name) {
                return std::format(
                    "the command 'close' of an input script never saves into the player's own folder, got '{}'", given);
            }
            if (at == at.parent_path()) {
                break;
            }
        }
    }
    return {};
}

std::string newer_save_text(const Session& session, const fs::path& file) {
    const std::string name = content::to_utf8(file.filename());
    return session.language == Language::german
               ? std::format(
                     "{} wurde mit einer neueren Version von OpenMOO2 gespeichert. Zum Laden OpenMOO2 "
                     "aktualisieren.",
                     name)
               : std::format("{} was saved by a newer version of OpenMOO2. Update OpenMOO2 to load it.", name);
}

std::string other_size_text(const Session& session, const fs::path& file, std::uint64_t size) {
    const std::string name = content::to_utf8(file.filename());
    return session.language == Language::german
               ? std::format(
                     "{} hat {} Bytes, die Spielstände des Originals 1.31 und 1.40 haben {}. Er lässt sich nicht "
                     "laden, denn das Spiel könnte danach nie mehr gespeichert werden. Vielleicht stammt er vom "
                     "Community-Patch 1.50, dessen neuere Spielstände OpenMOO2 noch nicht lesen kann.",
                     name, size, save::kStandardSize)
               : std::format(
                     "{} has {} bytes, the saves of the original 1.31 and 1.40 have {}. It cannot be loaded, "
                     "because its game could never be saved again. Perhaps it comes from the community 1.50 "
                     "patch, whose newer saves OpenMOO2 cannot read yet.",
                     name, size, save::kStandardSize);
}

std::string broken_link_text(const Session& session, const fs::path& file, const save::BrokenLink& link) {
    const bool de = session.language == Language::german;
    // By RecordKind; the last ones also as "N of them".
    constexpr std::array<std::string_view, 11> kEnglish{
        "star",      "planet",    "colony",         "ship",     "empire",
        "leader",    "colonists", "kind of people", "building", "colonists on their way",
        "government"};
    constexpr std::array<std::string_view, 11> kGerman{
        "Stern",         "Planet",     "Kolonie",         "Schiff",  "Reich",
        "Anführer",      "Kolonisten", "Bevölkerungsart", "Gebäude", "Kolonisten unterwegs",
        "Regierungsform"};
    const auto word = [&](save::RecordKind kind) {
        return (de ? kGerman : kEnglish).at(static_cast<std::size_t>(kind));
    };
    const std::string name = content::to_utf8(file.filename());
    if (link.holds) {
        return de ? std::format(
                        "{} ist beschädigt und lässt sich nicht laden: {} {} hat {} {}, möglich sind höchstens {}. "
                        "Nimm einen anderen Spielstand.",
                        name, word(link.kind), link.record, link.number, word(link.names), link.count)
                  : std::format(
                        "{} is damaged and cannot be loaded: {} {} has {} {}, the most possible is {}. Use another "
                        "save.",
                        name, word(link.kind), link.record, link.number, word(link.names), link.count);
    }
    return de ? std::format(
                    "{} ist beschädigt und lässt sich nicht laden: {} {} verweist auf {} {}, und das gibt es in diesem "
                    "Spiel nicht. Nimm einen anderen Spielstand.",
                    name, word(link.kind), link.record, word(link.names), link.number)
              : std::format(
                    "{} is damaged and cannot be loaded: {} {} refers to {} {}, which does not exist in this game. "
                    "Use another save.",
                    name, word(link.kind), link.record, word(link.names), link.number);
}

std::string surplus_text(Session& session) {
    const auto reader = session.surplus_gone.empty() ? std::nullopt : human_at_computer(session);
    if (!reader || !session.save || !session.assets) {
        return {};
    }
    std::string names;
    for (const save::CrowdedColony& c : session.surplus_gone) {
        if (c.owner != *reader || c.colony >= session.save->colonies.size()) {
            continue;
        }
        const save::Colony& now = session.save->colonies[c.colony];
        if (now.owner == c.owner && now.planet < session.save->planets.size()) {
            names += names.empty() ? "" : ", ";
            names += printed_planet_name(session, session.save->planets[now.planet].star, now.planet);
        }
    }
    std::erase_if(session.surplus_gone, [&](const save::CrowdedColony& c) { return c.owner == *reader; });
    if (names.empty()) {
        return {};
    }
    return session.language == Language::german
               ? render::utf8_to_font_text(
                     "Hier lebten mehr Kolonisten, als eine Kolonie fassen kann, und nur 42 sind "
                     "geblieben: ") +
                     names + "."
               : render::utf8_to_font_text(
                     "More colonists lived here than a colony can hold, and only 42 have "
                     "stayed: ") +
                     names + ".";
}

std::string held_save_text(const Session& session, const fs::path& file) {
    const std::string name = content::to_utf8(file.filename());
    return session.language == Language::german
               ? std::format(
                     "{} lässt sich gerade nicht lesen. Vielleicht hat ein anderes Programm die Datei geöffnet. "
                     "Versuche es gleich noch einmal.",
                     name)
               : std::format("{} cannot be read now. Perhaps another program has the file open. Try again in a moment.",
                             name);
}

std::string damaged_save_text(const Session& session, const fs::path& file) {
    const bool de = session.language == Language::german;
    const std::string name = content::to_utf8(file.filename());
    if (std::error_code ec; !fs::exists(file, ec) && !ec) {
        return de ? std::format("Die Datei {} gibt es nicht.", name) : std::format("There is no file {}.", name);
    }
    return de ? std::format(
                    "{} ist beschädigt oder unvollständig und lässt sich nicht laden. Nimm einen anderen Spielstand.",
                    name)
              : std::format("{} is damaged or incomplete and cannot be loaded. Use another save.", name);
}

std::string unreadable_save_text(const Session& session, const SaveSlot& slot) {
    const bool de = session.language == Language::german;
    switch (slot.trouble) {
        case SaveTrouble::held:
            return held_save_text(session, slot.file);
        case SaveTrouble::other_version:
            return de ? "Eine andere Version des Spiels hat die Datei geschrieben. Nimm einen anderen Spielstand."
                      : "Another version of the game wrote the file. Use another save.";
        case SaveTrouble::too_long:
            return de ? "Der Pfad seiner Begleitdatei ist zu lang für dieses Windows. Verschiebe die Spielstände "
                        "weiter "
                        "nach oben."
                      : "The path of its companion file is too long for this Windows. Move the saves to a folder "
                        "higher "
                        "up.";
        case SaveTrouble::damaged:
            break;
    }
    return de ? "Die Datei ist beschädigt oder unvollständig. Nimm einen anderen Spielstand."
              : "The file is damaged or incomplete. Use another save.";
}

SaveSlot read_save_slot(const fs::path& file, int number, std::optional<DataLanguage> names,
                        std::optional<save::LoadedSave>* whole) {
    SaveSlot slot;
    slot.number = number;
    std::error_code ec;
    if (file.empty() || !fs::is_regular_file(file, ec)) {
        return slot;
    }
    slot.file = file;
    slot.time = file_time(file);
    auto loaded = look_into_save(file);
    if (!loaded) {
        slot.state = SlotState::damaged;
        slot.newer = loaded.error().code == save::SaveErrorCode::newer_program;
        OPENMOO2_LOG_WARN("app", "save {} is not readable: {}", log::path_str(file), loaded.error().message);
        slot.problem = short_message(loaded.error().message, file);
        if (loaded.error().code == save::SaveErrorCode::held) {
            slot.trouble = SaveTrouble::held;
        }
        if (loaded.error().code == save::SaveErrorCode::path_too_long) {
            slot.trouble = SaveTrouble::too_long;
        }
        return slot;
    }
    const save::SaveFile& s = loaded->save;
    slot.remake = loaded->format == save::SaveFormat::remake;
    slot.mods = loaded->sidecar && (!loaded->sidecar->rule_changes.empty() || !loaded->sidecar->mod_scripts.empty());
    slot.campaign = loaded->sidecar && !loaded->sidecar->campaign_run.empty();
    slot.name = shown_name(s.header.description, loaded->sidecar, names);
    if (const auto seats = save::living_seats(s); (seats.empty() ? 0 : seats.front().empire) < s.players.size()) {
        const save::Player& player = s.players[seats.empty() ? 0 : seats.front().empire];
        constexpr std::size_t kRacePicture = 0x25;
        slot.ruler = shown_name(player.leader, loaded->sidecar, names);
        slot.race = shown_name(player.race, loaded->sidecar, names);
        slot.race_picture = player.raw[kRacePicture];
        slot.owner = std::format("{}, {}", slot.ruler, slot.race);
    }
    slot.stardate_x10 = save::full_stardate(s);
    slot.date_shift = shift_of_save(loaded->sidecar ? &*loaded->sidecar : nullptr);
    if (!slot.remake && s.header.header_u32_0 != save::kFormatVersion) {
        slot.state = SlotState::damaged;
        slot.trouble = SaveTrouble::other_version;
        OPENMOO2_LOG_WARN("app", "save {} has the format number {:#x}, expected {:#x}", log::path_str(file),
                          s.header.header_u32_0, save::kFormatVersion);
        slot.problem = std::format("{}: format number {:#x}, a 1.31 save has {:#x}", content::to_utf8(file.filename()),
                                   s.header.header_u32_0, save::kFormatVersion);
        return slot;
    }
    slot.game_mode = static_cast<std::uint8_t>(save::game_mode(s));
    slot.state = slot.game_mode > 1 ? SlotState::network : SlotState::ready;
    if (SavedRules rules = check_saved_rules(*loaded, {}, Language::english, false);
        rules.answer == RulesAnswer::refuse) {
        slot.state = SlotState::damaged;
        slot.problem = std::move(rules.log);
        slot.needs = {std::move(rules.text), check_saved_rules(*loaded, {}, Language::german, false).text};
    }
    OPENMOO2_LOG_TRACE("app", "place {}: {} stardate {} game mode {} remake={}", number, log::path_str(file),
                       slot.stardate_x10, slot.game_mode, slot.remake);
    if (whole != nullptr) {
        *whole = std::move(*loaded);
    }
    return slot;
}

SaveSlot look_again(SaveSlot slot, std::optional<DataLanguage> names) {
    if (slot.state != SlotState::damaged || slot.trouble != SaveTrouble::held) {
        return slot;
    }
    OPENMOO2_LOG_DEBUG("app", "{} was held by another program: it is read again", log::path_str(slot.file));
    return read_save_slot(slot.file, slot.number, names);
}

bool stands_in_slot(std::span<const SlotFiles> slots, const fs::path& file) {
    return std::ranges::any_of(slots, [&file](const SlotFiles& s) { return s.first == file || s.second == file; });
}

int slot_number(const fs::path& file) {
    constexpr std::string_view kSlot = "SAVE";
    const std::string stem = content::to_upper_ascii(content::to_utf8(file.stem()));
    if (!stem.starts_with(kSlot) || stem.size() == kSlot.size() || stem[kSlot.size()] == '0') {
        return 0;
    }
    int number = 0;
    const char* const last = stem.data() + stem.size();
    const auto [end, ec] = std::from_chars(stem.data() + kSlot.size(), last, number);
    return ec == std::errc{} && end == last && number >= 1 && number <= kMostSaveSlots ? number : 0;
}

bool is_slot_file(const fs::path& file) {
    const int number = slot_number(file);
    return number >= 1 && number <= kSaveSlots;
}

// The files of slot `n` among those of a folder.
static SlotFiles files_of_slot(const std::vector<fs::path>& files, int n, bool original_only, bool classic) {
    SlotFiles slot{.number = n, .first = find_file(files, slot_file_name(n, kOriginalSuffix))};
    if (original_only) {
        return slot;
    }
    slot.second = find_file(files, slot_file_name(n, save::kRemakeSuffix));
    if (!classic) {
        std::swap(slot.first, slot.second);
    }
    if (slot.first.empty() ||
        (!slot.second.empty() && written_order(written_at(slot.second), written_at(slot.first)) > 0)) {
        std::swap(slot.first, slot.second);  // the newer game stands in the slot; nobody knows = that of the mode
    }
    return slot;
}

std::array<SlotFiles, kSaveSlots> slot_files(const fs::path& dir, bool original_only, bool classic) {
    std::array<SlotFiles, kSaveSlots> out;
    const std::vector<fs::path> files = files_of(dir);
    for (int n = 1; n <= kSaveSlots; ++n) {
        out[static_cast<std::size_t>(n - 1)] = files_of_slot(files, n, original_only, classic);
    }
    return out;
}

std::vector<SlotFiles> more_slot_files(const fs::path& dir) {
    std::vector<fs::path> files = files_of(dir);
    std::erase_if(files, [](const fs::path& f) {
        return slot_number(f) <= kSaveSlots || !(has_suffix(f, kOriginalSuffix) || has_suffix(f, save::kRemakeSuffix));
    });
    std::vector<int> numbers;
    for (const fs::path& f : files) {
        numbers.push_back(slot_number(f));
    }
    std::ranges::sort(numbers);
    const auto twice = std::ranges::unique(numbers);
    numbers.erase(twice.begin(), twice.end());
    std::vector<SlotFiles> out;
    for (const int n : numbers) {
        out.push_back(files_of_slot(files, n, false, false));
    }
    return out;
}

std::vector<SaveSlot> slots_for_saving(const Session& session) {
    const SaveList ten = own_slots(session);
    std::vector<SaveSlot> out(ten.slots.begin(), ten.slots.end());
    if (session.save_dir.empty() || session.program_is_classic()) {
        return out;
    }
    const auto more = more_slot_files(session.save_dir);
    const bool full = std::ranges::none_of(out, [](const SaveSlot& s) { return s.state == SlotState::empty; });
    if (more.empty() && !full) {
        return out;
    }
    const int last = more.empty() ? kSaveSlots : more.back().number;
    for (int n = kSaveSlots + 1; n <= std::min(last + kFreeSlots, kMostSaveSlots); ++n) {
        const auto there = std::ranges::find(more, n, &SlotFiles::number);
        out.push_back(there == more.end() ? SaveSlot{.number = n}
                                          : read_save_slot(there->first, n, names_shown(session)));
    }
    return out;
}

SaveList own_slots(const Session& session) {
    SaveList own{SaveListKind::own, session.save_dir, {}};
    const auto files = session.save_dir.empty() ? std::array<SlotFiles, kSaveSlots>{}
                                                : slot_files(session.save_dir, false, session.program_is_classic());
    for (std::size_t i = 0; i < files.size(); ++i) {
        own.slots[i] = read_save_slot(files[i].first, static_cast<int>(i) + 1, names_shown(session));
    }
    return own;
}

SaveSlot auto_save_slot(const Session& session) {
    const fs::path file =
        session.save_dir.empty()
            ? fs::path{}
            : slot_files(session.save_dir, false, session.program_is_classic())[kAutoSaveSlot - 1].first;
    return read_save_slot(file, kAutoSaveSlot, names_shown(session));
}

std::vector<SaveList> list_saves(const Session& session) {
    std::vector<SaveList> lists;
    const bool classic = session.program_is_classic();
    SaveList own{SaveListKind::own, session.save_dir, {}};
    SaveList second{SaveListKind::own_second, session.save_dir, {}};
    for (std::size_t i = 0; i < own.slots.size(); ++i) {
        own.slots[i].number = second.slots[i].number = static_cast<int>(i) + 1;
    }
    using Files = std::vector<std::pair<fs::file_time_type, fs::path>>;
    Files rest;  // quick saves, auto-saves of every turn
    // All but those that stand in one of `slots` already.
    const auto add_rest = [&rest](const std::vector<fs::path>& files, const std::array<SlotFiles, kSaveSlots>& slots) {
        for (const fs::path& f : files) {
            std::error_code ec;
            if ((has_suffix(f, kOriginalSuffix) || has_suffix(f, save::kRemakeSuffix)) && !stands_in_slot(slots, f) &&
                !is_kept_game(f)) {
                rest.emplace_back(fs::last_write_time(f, ec), f);
            }
        }
    };
    // The newest first, ten to a list.
    const auto add_lists = [&lists, &session](SaveListKind kind, Files& files) {
        std::ranges::sort(files, std::ranges::greater{});
        for (std::size_t first = 0; first < files.size(); first += kSaveSlots) {
            SaveList& list = lists.emplace_back(SaveList{kind, files[first].second.parent_path(), {}});
            for (std::size_t i = 0; i < list.slots.size(); ++i) {
                list.slots[i].number = static_cast<int>(i) + 1;
                if (first + i < files.size()) {
                    list.slots[i] =
                        read_save_slot(files[first + i].second, static_cast<int>(i) + 1, names_shown(session));
                }
            }
        }
    };
    if (!session.save_dir.empty()) {
        const auto files = slot_files(session.save_dir, false, classic);
        for (std::size_t i = 0; i < files.size(); ++i) {
            own.slots[i] = read_save_slot(files[i].first, files[i].number, names_shown(session));
            second.slots[i] = read_save_slot(files[i].second, files[i].number, names_shown(session));
        }
        add_rest(files_of(session.save_dir), files);
    }
    std::error_code same_ec;
    if (!session.auto_save_dir.empty() &&
        (session.save_dir.empty() || !fs::equivalent(session.auto_save_dir, session.save_dir, same_ec))) {
        add_rest(files_of(session.auto_save_dir), {});  // --auto-save-dir: the quick and auto-saves are there
    }
    lists.push_back(std::move(own));
    if (!second.empty()) {
        lists.push_back(std::move(second));
    }
    add_lists(SaveListKind::others, rest);
    // The games that stood in the way of a save, then the backups of older versions. Classic has no such page.
    if (!classic) {
        std::vector<SaveSlot> kept;
        std::vector<fs::path> dirs{session.save_dir};
        if (!session.auto_save_dir.empty() && !(session.auto_save_dir == session.save_dir)) {
            dirs.push_back(session.auto_save_dir);
        }
        for (const fs::path& dir : dirs) {
            for (const fs::path& file : dir.empty() ? std::vector<fs::path>{} : kept_files(dir)) {
                SaveSlot slot =
                    read_save_slot(file, static_cast<int>(kept.size()) % kSaveSlots + 1, names_shown(session));
                slot.kept = true;
                if (slot.state == SlotState::ready && slot.campaign) {  // which of two branches it is
                    const log::Quiet quiet;
                    if (const auto save = save::load_save_with_sidecar(file)) {
                        slot.map_words = render::utf8_to_font_text(saved_map_words(session, *save));
                    }
                }
                if (is_kept_game(file) || slot.state == SlotState::ready || slot.state == SlotState::network) {
                    kept.push_back(std::move(slot));
                }
            }
        }
        for (std::size_t i = 0; i < kept.size(); ++i) {
            const std::size_t row = i % static_cast<std::size_t>(kSaveSlots);
            if (row == 0) {
                lists.push_back(SaveList{SaveListKind::kept, kept[i].file.parent_path(), {}});
            }
            lists.back().slots[row] = std::move(kept[i]);
        }
    }
    // The slots of the original game, to load only.
    for (const fs::path& dir : session.original_save_dirs) {
        std::error_code ec;
        if (dir.empty() || (!session.save_dir.empty() && fs::equivalent(dir, session.save_dir, ec))) {
            continue;
        }
        const auto slots = slot_files(dir, true);
        SaveList original{SaveListKind::original, dir, {}};
        for (std::size_t i = 0; i < slots.size(); ++i) {
            original.slots[i] = read_save_slot(slots[i].first, slots[i].number);
        }
        if (!original.empty()) {
            lists.push_back(std::move(original));
        }
        Files twins;  // of a slot, in another letter case (#2237)
        for (const fs::path& f : files_of(dir)) {
            if (is_slot_file(f) && has_suffix(f, kOriginalSuffix) && !stands_in_slot(slots, f)) {
                twins.emplace_back(fs::last_write_time(f, ec), f);
            }
        }
        add_lists(SaveListKind::original, twins);
    }
    int ready = 0;
    int unreadable = 0;
    for (const SaveList& list : lists) {
        for (const SaveSlot& slot : list.slots) {
            ready += slot.state == SlotState::ready ? 1 : 0;
            unreadable += slot.state == SlotState::damaged ? 1 : 0;
        }
    }
    // One line for the whole list: looking at the saves loads no game (#448).
    OPENMOO2_LOG_INFO("app", "list of saves read, nothing loaded: {} readable, {} unreadable, {} lists, folder '{}'",
                      ready, unreadable, lists.size(), log::path_str(session.save_dir));
    return lists;
}

std::string default_save_name(Session& session) {
    if (!session.save || session.viewer >= session.save->players.size()) {
        return {};
    }
    if (session.program_is_remake() && (played_by_seats(session) || human_empires(session) > 1)) {
        // Everybody at this computer reads the list: nothing about the empire of the one who saves (#572).
        constexpr int kFirstStardate = 35000;
        const int date = static_cast<int>(save::full_stardate(*session.save));
        return render::utf8_to_font_text(std::format(
            "{} {}, {} {}", session.language == Language::german ? "Spielzug" : "Turn", date - kFirstStardate + 1,
            session.language == Language::german ? "Sternzeit" : "stardate", stardate_text(session, date)));
    }
    const save::Player& p = session.save->players[session.viewer];
    int colonies = 0;
    for (const save::Colony& c : session.save->colonies) {
        if (c.used() && c.owner == session.viewer && c.raw[6] == 0) {  // +6: an outpost
            ++colonies;
        }
    }
    // The word comes from the player's own data, so it has the game's language.
    std::string word = colonies == 1 ? "colony" : "colonies";
    if (session.assets) {
        if (auto h = session.assets->data_h_strings()) {
            if (auto text = (*h)->at(colonies == 1 ? 0xBC : 0xBD)) {
                word = std::string{*text};
            }
        }
    }
    return std::format("{}, {}, {} {}", p.leader, p.race, colonies, word).substr(0, kNameLength);
}

std::string save_to_slot(Session& session, int number, std::string_view name, bool confirmed) {
    if (!session.save) {
        return "no game is running";
    }
    if (campaign_forbids_saving(session)) {
        return campaign_saving_text(session);
    }
    const int most = session.program_is_remake() ? kMostSaveSlots : kSaveSlots;
    if (number < 1 || number > most) {
        return std::format("save slot {} does not exist, the slots are 1 to {}", number, most);
    }
    save::SaveFile copy = *game_to_save(session);  // #554
    copy.header.description = name.empty() ? default_save_name(session) : std::string{name.substr(0, kNameLength)};
    session.clock.count();
    std::string err = write_slot(session, session.save_dir, number, std::move(copy),
                                 confirmed ? SaveWriter::confirmed : SaveWriter::player);
    if (err.empty()) {
        // The dialog opens on this slot the next time.
        session.options.last_slot = number;
        if (session.remember_options) {
            session.remember_options(session.options);
        }
    }
    return err;
}

std::string original_save_text(const Session& session, const std::string& name) {
    return session.language == Language::german
               ? std::format(
                     "{}: Das ist ein Spielstand des Originals. Er wird nicht überschrieben, denn das Original könnte "
                     "ihn danach nicht mehr laden. Verschiebe die Datei oder speichere auf einem anderen Platz.",
                     name)
               : std::format(
                     "{}: This is a save of the original game. It is not written over, because the original could not "
                     "load it any more. Move the file elsewhere or save to another place.",
                     name);
}

std::string long_path_advice(Language language) {
    const bool de = language == Language::german;
    if (!kNamesAreText) {
        return de ? "Verschiebe den Ordner weiter nach oben." : "Move the folder higher up.";
    }
    return de ? "Verschiebe den Ordner weiter nach oben oder schalte in Windows lange Pfade ein."
              : "Move the folder higher up, or switch on long paths in Windows.";
}

// Why the file `file` of `dir` was not written when a path is too long, else empty. Windows then says that there is no
// such folder or file (#2150).
static std::string not_saved_too_long(const fs::path& dir, const fs::path& file, Language language) {
    const bool de = language == Language::german;
    std::error_code ec;
    (void)fs::is_directory(dir, ec);
    std::string what;
    fs::path written = file;
    written += ".tmp";  // the longer name under which a save is written first
    if (path_too_long(dir, kShortFolderPath, ec)) {
        what = de ? "Der Pfad des Ordners für Spielstände ist zu lang" : "the path of the save folder is too long";
    } else if (path_too_long(written, kShortFilePath)) {
        const std::string name = content::to_utf8(file.filename());
        what = de ? std::format("Der Pfad der Datei {} ist zu lang", name)
                  : std::format("the path of the file {} is too long", name);
    } else {
        return {};
    }
    return std::format("{}: {} {}. {}",
                       de ? "Das Spiel konnte nicht gespeichert werden" : "The game could not be saved", what,
                       kNamesAreText ? (de ? "für dieses Windows" : "for this Windows")
                                     : (de ? "für dieses System" : "for this system"),
                       long_path_advice(language));
}

// Whether no copy of what stands in the way can be made because its name would be too long: a backup of a file that is
// no save, else a kept game (the longest number counts).
static bool copy_too_long(const InTheWay& w) {
    fs::path copy = w.file;
    if (w.stardate == 0) {
        copy += ".backup.tmp";
    } else {
        copy.replace_filename("KEPT10.omsave.tmp");
    }
    return path_too_long(copy, kShortFilePath);
}

// The sentences for a game that did not get to the file `stem` of `dir` (#1084).
// `first_written`: the file that is written first, when it is another one than `stem`.
static std::string not_saved_text(const Session& session, const fs::path& dir, std::string_view stem,
                                  std::string_view first_written = {}) {
    const bool de = session.language == Language::german;
    const std::string_view what = de ? "Das Spiel konnte nicht gespeichert werden" : "The game could not be saved";
    if (campaign_forbids_saving(session)) {
        return campaign_saving_text(session);
    }
    if (dir.empty()) {
        return std::format("{}: {}", what, de ? "Es gibt keinen Ordner für Spielstände." : "there is no save folder.");
    }
    if (!save_folder_problem(dir).empty()) {
        return std::format("{}: {}", what,
                           de ? "Der Ordner für Spielstände gehört zum Originalspiel, und dort schreibt OpenMOO2 nie."
                              : "the save folder belongs to the original game, and OpenMOO2 never writes there.");
    }
    // Classic keeps the sentences it had.
    if (std::string long_path =
            session.program_is_classic()
                ? std::string{}
                : not_saved_too_long(dir, game_save_path(session, dir, first_written.empty() ? stem : first_written),
                                     session.language);
        !long_path.empty()) {
        return long_path;
    }
    if (std::error_code ec; !fs::is_directory(dir, ec)) {  // a stick or a network drive that is gone
        return std::format(
            "{}: {}", what,
            de ? std::format("Der Ordner für Spielstände ist nicht erreichbar ({}).", content::to_utf8(dir))
               : std::format("the save folder cannot be reached ({}).", content::to_utf8(dir)));
    }
    const std::string name = content::to_utf8(game_save_path(session, {}, stem));
    if (const InTheWay& w = session.own_files->in_the_way;
        w.why != InTheWay::Why::nothing && w.file == game_save_path(session, dir, stem)) {
        if (w.why == InTheWay::Why::held) {
            return de ? std::format(
                            "{}. {} lässt sich gerade nicht lesen, vielleicht hat ein anderes Programm die Datei "
                            "geöffnet. Darüber schreibt OpenMOO2 nicht.",
                            what, name)
                      : std::format(
                            "{}. {} cannot be read now, perhaps another program has the file open. OpenMOO2 does not "
                            "write over it.",
                            what, name);
        }
        if (!session.program_is_classic() && copy_too_long(w)) {
            return std::format("{}: {}. {}", what,
                               de ? "Der Pfad der Kopie dessen, was dort liegt, wäre zu lang"
                                  : "the path of a copy of what stands there would be too long",
                               long_path_advice(session.language));
        }
        const std::string date = stardate_text(session, w.stardate, w.date_shift);
        const std::string there =
            w.same_game       ? (de ? std::format("einen anderen Stand dieser Partie (Sternzeit {})", date)
                                    : std::format("another state of this game (stardate {})", date))
            : w.stardate == 0 ? std::string{de ? "keinen Spielstand" : "no save"}
                              : (de ? std::format("eine andere Partie ({}, Sternzeit {})", w.ruler, date)
                                    : std::format("another game ({}, stardate {})", w.ruler, date));
        return de ? std::format(
                        "{}. {} enthält {}, und eine Kopie davon ist gerade nicht möglich. Deshalb bleibt die "
                        "Datei, wie sie ist.",
                        what, name, there)
                  : std::format("{}. {} holds {}, and a copy of it cannot be made now. So the file stays as it is.",
                                what, name, there);
    }
    if (session.game_is_remake() &&
        save::is_original_save(first_file_bytes(game_save_path(session, dir, stem), save::kOriginalHeadSize))) {
        return std::format("{}. {}", what, original_save_text(session, name));
    }
    return de ? std::format(
                    "{}. Vielleicht ist der Datenträger voll, oder {} ist schreibgeschützt oder in einem anderen "
                    "Programm geöffnet.",
                    what, name)
              : std::format("{}. Perhaps the disk is full, or {} is write-protected or open in another program.", what,
                            name);
}

std::string slot_not_saved_text(const Session& session, int number) {
    return not_saved_text(session, session.save_dir, std::format("SAVE{}", number));
}

std::string auto_not_saved_text(const Session& session) {
    return not_saved_text(session, !session.auto_save_dir.empty() ? session.auto_save_dir : session.save_dir,
                          std::format("SAVE{}", kAutoSaveSlot));
}

std::string file_not_saved_text(const Session& session, const fs::path& file) {
    return not_saved_text(session, file.parent_path(), content::to_utf8(file.stem()));
}

std::string turn_not_saved_text(const Session& session) {
    return std::format(
        "{} {}", not_saved_text(session, session.turn_save_dir, "AUTOSAVE", "AUTOSAVE0"),
        session.language == Language::german
            ? "Von den älteren automatischen Spielständen geht keiner verloren. OpenMOO2 versucht es in jedem Spielzug "
              "wieder."
            : "None of the older automatic saves is lost. OpenMOO2 tries again every turn.");
}

std::string kept_question(const Session& session, int number) {
    const InTheWay& w = session.own_files->in_the_way;
    if (session.game_is_classic() || w.file.empty() || w.why != InTheWay::Why::no_copy) {
        return {};
    }
    const bool de = session.language == Language::german;
    const std::string date = stardate_text(session, w.stardate, w.date_shift);
    // A copy that can never be made is not one that cannot be made "now" (#2150).
    const bool never = copy_too_long(w);
    const std::string there = w.same_game ? (de ? std::format("ein anderer Stand dieser Partie: Sternzeit {}", date)
                                                : std::format("another state of this game: stardate {}", date))
                              : w.stardate == 0
                                  ? std::string{de ? "eine Datei, die kein Spielstand ist" : "a file that is no save"}
                                  : (de ? std::format("eine andere Partie: {}, Sternzeit {}", w.ruler, date)
                                        : std::format("another game: {}, stardate {}", w.ruler, date));
    const std::string why =
        !never
            ? std::string{de ? "Eine Kopie ist gerade nicht möglich." : "A copy cannot be made now."}
            : std::format("{} {}", de ? "Der Pfad einer Kopie wäre zu lang." : "The path of a copy would be too long.",
                          long_path_advice(session.language));
    return de ? std::format("Auf Platz {} liegt {}. {} Speicherst du hier, ist {} verloren. Trotzdem hier speichern?",
                            number, there, why, w.same_game ? "er" : "sie")
              : std::format("Slot {} holds {}. {} If you save here, it is lost. Save here anyway?", number, there, why);
}

fs::path auto_save_folder(const Session& session) {
    if (!session.auto_save_dir.empty()) {
        return session.auto_save_dir;
    }
    return session.options.auto_save ? session.save_dir : fs::path{};
}

std::string write_new_game_save(const Session& session, std::uint32_t setup_end) {
    if (!session.save) {
        return "no game is running";
    }
    save::SaveFile copy = *session.save;
    copy.header.description.clear();
    copy.header.rng_seed = setup_end;
    return write_slot(session, !session.auto_save_dir.empty() ? session.auto_save_dir : session.save_dir, kAutoSaveSlot,
                      std::move(copy), SaveWriter::automatic);
}

// The folder of the saves the program writes by itself.
static const fs::path& own_save_dir(const Session& session) {
    return !session.auto_save_dir.empty() ? session.auto_save_dir : session.save_dir;
}

fs::path error_save_path(const Session& session) {
    const fs::path& dir = own_save_dir(session);
    return dir.empty() ? fs::path{} : game_save_path(session, dir, kErrorSaveName);
}

std::string write_error_save(const Session& session) {
    if (!session.save) {
        return "no game is running";
    }
    const fs::path file = error_save_path(session);
    if (file.empty()) {
        return "there is no save folder";
    }
    if (std::string problem = prepare_folder(file.parent_path()); !problem.empty()) {
        return problem;
    }
    save::SaveFile copy = *game_to_save(session);
    copy.header.description = render::utf8_to_font_text(
        session.language == Language::german ? "Nach einem Fehler gespeichert" : "Saved after an error");
    return write_over_file(session, copy, file, SaveWriter::automatic);
}

// The game goes to the second place beside slot 10, whose failure `first` is; `first` when that does not work either.
static std::string write_second_place(const Session& session, const fs::path& dir, std::string first) {
    if (dir.empty() || !prepare_folder(dir).empty()) {
        return first;
    }
    save::SaveFile copy = *game_to_save(session);
    const bool german = session.language == Language::german;
    const bool loads_ten =
        same_file(session.own_files->spared, game_save_path(session, dir, std::format("SAVE{}", kAutoSaveSlot)));
    copy.header.description = render::utf8_to_font_text(
        loads_ten ? (german ? "Vor dem Laden von Platz 10" : "Saved before slot 10 was loaded")
        : session.program_is_classic()
            ? (german ? "Beim Schließen gespeichert" : "Saved when the window was closed")
            : (german ? "Automatisch, Platz 10 war nicht frei" : "Automatic save, slot 10 was not free"));
    const fs::path file = game_save_path(session, dir, kClosedSaveName);
    const InTheWay why = session.own_files->in_the_way;  // the player is told about slot 10
    const std::string err = write_over_file(session, copy, file, SaveWriter::automatic);
    session.own_files->in_the_way = why;
    if (!err.empty()) {
        OPENMOO2_LOG_ERROR("app", "the second place {} is not written either: {}", log::path_str(file), err);
        return first;
    }
    if (loads_ten) {
        OPENMOO2_LOG_INFO("app", "slot {} is loaded next, the game is in {}", kAutoSaveSlot, log::path_str(file));
    } else {
        OPENMOO2_LOG_WARN("app", "slot {} could not be written, the game is in {} instead: {}", kAutoSaveSlot,
                          log::path_str(file), first);
    }
    session.own_files->second_place = true;
    return {};
}

std::string write_auto_save(const Session& session, const fs::path& spared) {
    if (!session.save) {
        return "no game is running";
    }
    if (session.door) {
        OPENMOO2_LOG_INFO("app", "the copy of a network game is not saved: the computer that decides saves it");
        return saved_elsewhere_text(session);  // whoever takes "" for saved would name a file that is not there
    }
    if (campaign_forbids_saving(session)) {
        return campaign_saving_text(session);
    }
    save::SaveFile copy = *game_to_save(session);  // #554
    copy.header.description = "(Auto Save)";       // as the original names it
    // Only for this one writing, whatever its end.
    struct Spare {
        fs::path& place;
        Spare(fs::path& at, const fs::path& file) : place(at) { place = file; }
        ~Spare() { place.clear(); }
        Spare(const Spare&) = delete;
        Spare& operator=(const Spare&) = delete;
        Spare(Spare&&) = delete;
        Spare& operator=(Spare&&) = delete;
    } const spare(session.own_files->spared, spared);
    const fs::path& dir = !session.auto_save_dir.empty() ? session.auto_save_dir : session.save_dir;
    std::string err = write_slot(session, dir, kAutoSaveSlot, std::move(copy), SaveWriter::automatic);
    session.own_files->second_place = false;
    // Classic writes slot 10 alone, as the original, but for the closing of the window.
    return err.empty() || session.program_is_classic() ? err : write_second_place(session, dir, std::move(err));
}

// The settings and what goes with them as a save of `game` would hold them now, to compare them later: in the place of
// the recording stands its SHA-256, for in a long game it has many megabytes.
static save::Sidecar settings_mark(const Session& session, const save::SaveFile& game) {
    save::Sidecar out = make_sidecar(session, &game);
    if (!out.replay.empty()) {
        const Sha256Digest digest = replay_digest(out.replay);
        out.replay = std::vector<std::uint8_t>(digest.begin(), digest.end());
    }
    return out;
}

void remember_loaded_state(Session& session, const fs::path& file) {
    if (session.game_is_classic() || !session.save) {
        return;
    }
    OwnFiles& own = *session.own_files;
    own.loaded_game = game_to_save(session);
    own.loaded_settings = std::make_shared<const save::Sidecar>(settings_mark(session, *own.loaded_game));
    own.loaded_from = file;
    own.looked_at.reset();
}

namespace {

// The session's game is the loaded one with nothing but the traces of screens that were looked at.
bool stands_after_looks(const Session& session, const save::SaveFile* game) {
    const OwnFiles& own = *session.own_files;
    return own.looked_at && game == own.looked_at.get() && session.journal.size() == own.looked_journal;
}

}  // namespace

bool only_looked(const Session& session) {
    const OwnFiles& own = *session.own_files;
    if (!session.save || !own.loaded_game || !own.loaded_settings) {
        return false;
    }
    return stands_after_looks(session, session.save.get()) ||
           (session.save == own.loaded_game && session.journal.size() == own.loaded_settings->journal.size());
}

void note_look(Session& session) {
    session.own_files->looked_at = session.save;
    session.own_files->looked_journal = session.journal.size();
}

bool given_by_opening(const sim::Command& command) {
    const auto* visit = std::get_if<sim::LeaderOrders>(&command.order);
    return (visit != nullptr && visit->steps.empty()) || std::holds_alternative<sim::OpenBuildScreen>(command.order) ||
           std::holds_alternative<sim::SeeColoniesList>(command.order);
}

bool nothing_played(const Session& session) {
    const OwnFiles& own = *session.own_files;
    // The question for the rules stands over the game, so nothing could be played, also by several people at one
    // computer. A save would hold the rules nobody has chosen, and never ask again (#1216).
    if (!session.rules_window.expired() && still_holds(session, own.loaded_from)) {
        return true;
    }
    if (!session.game_is_remake() || !own.loaded_game || !own.loaded_settings) {
        return false;
    }
    const std::shared_ptr<const save::SaveFile> game = game_to_save(session);
    const bool looked = stands_after_looks(session, game.get());
    if ((game != own.loaded_game && !looked) || !still_holds(session, own.loaded_from)) {
        return false;
    }
    save::Sidecar now = settings_mark(session, *own.loaded_game);
    if (looked) {  // the traces stand in these two as well
        now.journal = own.loaded_settings->journal;
        now.replay = own.loaded_settings->replay;
    }
    return now == *own.loaded_settings;
}

std::string write_closing_save(const Session& session) {
    std::string first = write_auto_save(session);
    if (first.empty() || !session.save || session.program_is_remake()) {
        return first;
    }
    return write_second_place(session, !session.auto_save_dir.empty() ? session.auto_save_dir : session.save_dir,
                              std::move(first));
}

ContinueGame continue_slot(const Session& session, SaveSlot slot) {
    if (session.save_dir.empty() || session.program_is_classic()) {
        return {.slot = std::move(slot)};  // the original continues with slot 10 alone
    }
    const fs::path file =
        find_file(files_of(session.save_dir), std::format("{}{}", kClosedSaveName, save::kRemakeSuffix));
    if (file.empty()) {
        return {.slot = std::move(slot)};
    }
    // When nobody knows which one is newer it is slot 10, and Continue asks about the other one (newer_states).
    const bool closed_first =
        slot.state == SlotState::empty || written_order(written_at(file), written_at(slot.file)) > 0;
    if (!closed_first && slot.state == SlotState::ready) {
        return {.slot = std::move(slot)};
    }
    SaveSlot closed = read_save_slot(file, kAutoSaveSlot, names_shown(session));
    SaveSlot& newer = closed_first ? closed : slot;
    SaveSlot& older = closed_first ? slot : closed;
    const bool held = newer.state == SlotState::damaged && newer.trouble == SaveTrouble::held;
    if (newer.state == SlotState::ready || held) {
        return {.slot = std::move(newer)};  // a held one is free again in a moment
    }
    if (newer.state == SlotState::damaged && older.state == SlotState::ready) {
        return {.slot = std::move(older), .instead_of = std::move(newer)};
    }
    return {.slot = std::move(slot)};
}

// Whether everybody can tell that `a` was written after `b` (kept-games.md "Which one is newer").
static bool surely_later(const fs::path& a, const fs::path& b) {
    return written_order(written_at(a), written_at(b)) > 0;
}

std::string companion_too_long_text(const Session& session, const fs::path& save) {
    const bool de = session.language == Language::german;
    const std::string name = content::to_utf8(save.filename());
    const std::string_view system = kNamesAreText ? (de ? "Windows" : "this Windows") : (de ? "System" : "this system");
    return std::format("{} {}",
                       de ? std::format("Der Pfad der Begleitdatei von {} ist zu lang für dieses {}.", name, system)
                          : std::format("The path of the companion file of {} is too long for {}.", name, system),
                       long_path_advice(session.language));
}

std::string refused_load_text(const Session& session, const fs::path& save, save::SaveErrorCode code) {
    if (code == save::SaveErrorCode::held) {
        return held_save_text(session, save);
    }
    // Classic keeps its sentence.
    if (code == save::SaveErrorCode::path_too_long && !session.program_is_classic()) {
        return companion_too_long_text(session, save);
    }
    return {};
}

std::string older_game_question(const Session& session, const ContinueGame& found) {
    const bool de = session.language == Language::german;
    const SaveSlot& newer = found.instead_of ? *found.instead_of : found.slot;
    const std::string name = content::to_utf8(newer.file.filename());
    std::string why;
    if (newer.newer) {
        why = newer_save_text(session, newer.file);
    } else if (!newer.needs[0].empty()) {
        why = newer.needs.at(static_cast<std::size_t>(session.language));
    } else if (newer.trouble == SaveTrouble::too_long) {
        why = companion_too_long_text(session, newer.file);
    } else if (newer.trouble == SaveTrouble::other_version) {
        why = de ? std::format("Eine andere Version des Spiels hat {} geschrieben.", name)
                 : std::format("Another version of the game wrote {}.", name);
    } else {
        why = de ? std::format("{} ist beschädigt oder unvollständig.", name)
                 : std::format("{} is damaged or incomplete.", name);
    }
    const std::string other = content::to_utf8(found.slot.file.filename());
    const std::string date = stardate_text(session, found.slot.stardate_x10, found.slot.date_shift);
    if (!surely_later(newer.file, found.slot.file)) {
        return de ? std::format("{} Es gibt einen anderen Spielstand: {}, Sternzeit {}. Soll er geladen werden?", why,
                                other, date)
                  : std::format("{} There is another save: {}, stardate {}. Load it?", why, other, date);
    }
    return de ? std::format("{} Es gibt einen älteren Spielstand: {}, Sternzeit {}. Soll er geladen werden?", why,
                            other, date)
              : std::format("{} There is an older save: {}, stardate {}. Load it?", why, other, date);
}

namespace {

// How far a state is. In a campaign the map comes first, for a later map begins with the first date again; the attempt
// at it when `beside`, a state on the same map, has another one.
std::string state_words(const Session& session, const GameProgress& p, bool campaign, const GameProgress& beside) {
    const bool de = session.language == Language::german;
    const std::string date = stardate_text(session, p.stardate, p.date_shift);
    if (!campaign) {
        return de ? std::format("Sternzeit {}", date) : std::format("stardate {}", date);
    }
    std::string attempt;
    if (p.maps == beside.maps && p.attempt != beside.attempt) {
        attempt = de ? std::format(", Versuch {}", p.attempt) : std::format(", attempt {}", p.attempt);
    }
    return de ? std::format("Karte {}{}, Sternzeit {}", p.maps + 1, attempt, date)
              : std::format("map {}{}, stardate {}", p.maps + 1, attempt, date);
}

// Behind the words for a state whose file has the time of a wrong clock (#1853); else empty.
std::string wrong_clock_words(const Session& session, const fs::path& file) {
    return file.empty() || written_at(file).clock == WrittenAt::Clock::right ? std::string{}
           : session.language == Language::german                            ? ", gespeichert mit falsch gestellter Uhr"
                                                                             : ", saved while the clock was wrong";
}

// ", played on 24 Dec at 22:10"; empty when the time is not known.
std::string played_words(const Session& session, const fs::path& file) {
    constexpr std::array<std::string_view, 12> kMonths{"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                                       "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    if (std::string wrong = wrong_clock_words(session, file); !wrong.empty()) {
        return wrong;  // when it was played nobody knows
    }
    const auto t = file_time(file);
    if (!t || t->month < 1 || t->month > 12) {
        return {};
    }
    return session.language == Language::german
               ? std::format(", gespielt am {}.{}. um {}:{:02}", t->day, t->month, t->hour, t->minute)
               : std::format(", played on {} {} at {}:{:02}", t->day,
                             kMonths.at(static_cast<std::size_t>(t->month) - 1), t->hour, t->minute);
}

// Behind the words for a state of a campaign that went another way than the save it is compared with (#1577): two maps
// with one number are not the same map there.
std::string branch_words(const Session& session, const FurtherState& s) {
    return !s.other_branch                        ? std::string{}
           : session.language == Language::german ? ", auf einem anderen Weg der Kampagne"
                                                  : ", on another way through the campaign";
}

}  // namespace

std::string newer_state_question(const Session& session, const NewerState& newer, const fs::path& chosen) {
    using Kind = NewerState::Kind;
    const bool de = session.language == Language::german;
    const FurtherState& s = newer.state;
    const std::string file = content::to_utf8(s.file.filename());
    const std::string state =
        state_words(session, s.progress, s.campaign, newer.same ? s.chosen : s.progress) + branch_words(session, s);
    const std::string played = played_words(session, s.file);
    const bool surely = surely_later(s.file, chosen);
    const std::string older =
        state_words(session, s.chosen, s.campaign && newer.same, s.progress) + wrong_clock_words(session, chosen);
    // What NO opens; nothing when that is not known.
    std::string no;
    if (newer.same) {
        no = de ? std::format(" NO lädt den {} Spielstand: {}.", surely ? "älteren" : "anderen", older)
                : std::format(" NO loads the {} save: {}.", surely ? "older" : "other", older);
    } else if (!newer.chosen_ruler.empty()) {
        no = de ? std::format(" NO lädt eine andere Partie: {}, {}.", newer.chosen_ruler, older)
                : std::format(" NO loads another game: {}, {}.", newer.chosen_ruler, older);
    }
    switch (newer.kind) {
        case Kind::further:
            return further_state_question(session, s);
        case Kind::after_error:
            return (de ? std::format("Ein Fehler hat OpenMOO2 beendet. Die Partie wurde dabei gespeichert: {}. Der "
                                     "Fehler kann wiederkommen. Mit dieser Partie weiterspielen?",
                                     state)
                       : std::format(
                             "An error ended OpenMOO2. The game was saved then: {}. The error may come back. Go "
                             "on with this game?",
                             state)) +
                   no;
        case Kind::same_game:
            if (!surely) {
                return de ? std::format(
                                "{} ist vielleicht ein neuerer Spielstand dieser Partie: {}{}. In {}: {}. Mit "
                                "{} weiterspielen?",
                                file, state, played, content::to_utf8(chosen.filename()), older, file)
                          : std::format("{} may be a newer save of this game: {}{}. In {}: {}. Go on with {}?", file,
                                        state, played, content::to_utf8(chosen.filename()), older, file);
            }
            return de ? std::format(
                            "{} ist ein neuerer Spielstand dieser Partie: {}{}. In {}: {}. Mit dem neueren "
                            "weiterspielen?",
                            file, state, played, content::to_utf8(chosen.filename()), older)
                      : std::format("{} is a newer save of this game: {}{}. In {}: {}. Go on with the newer one?", file,
                                    state, played, content::to_utf8(chosen.filename()), older);
        case Kind::other_game:
            if (!newer.last) {
                return (de ? std::format("Vielleicht hast du zuletzt diese Partie gespielt: {}, {}{}. Damit "
                                         "weiterspielen?",
                                         newer.ruler, state, played)
                           : std::format("You may have played this game last: {}, {}{}. Go on with it?", newer.ruler,
                                         state, played)) +
                       no;
            }
            return (de ? std::format("Zuletzt hast du diese Partie gespielt: {}, {}{}. Damit weiterspielen?",
                                     newer.ruler, state, played)
                       : std::format("This is the game you played last: {}, {}{}. Go on with it?", newer.ruler, state,
                                     played)) +
                   no;
        case Kind::alone:
            break;
    }
    if (!newer.last) {
        return de ? std::format("Der letzte Spielstand ist vielleicht {}: {}, {}{}. Damit weiterspielen?", file,
                                newer.ruler, state, played)
                  : std::format("The last save may be {}: {}, {}{}. Go on with it?", file, newer.ruler, state, played);
    }
    return de ? std::format("Der letzte Spielstand ist {}: {}, {}{}. Damit weiterspielen?", file, newer.ruler, state,
                            played)
              : std::format("The last save is {}: {}, {}{}. Go on with it?", file, newer.ruler, state, played);
}

std::string further_state_question(const Session& session, const FurtherState& further) {
    const bool de = session.language == Language::german;
    const std::string there =
        state_words(session, further.progress, further.campaign, further.chosen) + branch_words(session, further);
    const std::string chosen = state_words(session, further.chosen, further.campaign, further.progress);
    const std::string played = played_words(session, further.file);
    if (written_order(written_at(further.file), written_at(further.chosen_file)) ==
        std::partial_ordering::unordered) {  // which of the two is the last one nobody knows
        const std::string other = chosen + wrong_clock_words(session, further.chosen_file);
        return de ? std::format(
                        "Du warst in dieser {} schon weiter: {}{}. Der andere Spielstand: {}. Mit dem weiter "
                        "fortgeschrittenen weiterspielen?",
                        further.campaign ? "Kampagne" : "Partie", there, played, other)
                  : std::format(
                        "You were already further in this {}: {}{}. The other save: {}. Go on with the further "
                        "one?",
                        further.campaign ? "campaign" : "game", there, played, other);
    }
    return de ? std::format(
                    "Du warst in dieser {} schon weiter: {}{}. Dein letzter Spielstand: {}. Mit dem späteren "
                    "weiterspielen?",
                    further.campaign ? "Kampagne" : "Partie", there, played, chosen)
              : std::format("You were already further in this {}: {}{}. Your last save: {}. Go on with the later one?",
                            further.campaign ? "campaign" : "game", there, played, chosen);
}

void remember_own_file(const Session& session, const fs::path& file, const save::SaveContent& content,
                       GameIdentity game, GameProgress progress) {
    OwnFiles& own = *session.own_files;
    own.files.insert_or_assign(file, own_file(content, std::move(game), progress));
    // The loaded file has another state now: whoever takes the order back has a game that is in no file (#1451).
    if (file == own.loaded_from && own.loaded_game && own.loaded_settings &&
        (game_to_save(session) != own.loaded_game ||
         settings_mark(session, *own.loaded_game) != *own.loaded_settings)) {
        own.loaded_game.reset();
    }
}

// The files of the save of every turn: 1 = AUTOSAVE, 2 = AUTOSAVE2 and so on. 0 = the new one until it has its place.
static fs::path turn_save_file(const Session& session, const fs::path& dir, int slot) {
    return game_save_path(session, dir, slot == 1 ? std::string{"AUTOSAVE"} : std::format("AUTOSAVE{}", slot));
}

// Moves a save with its sidecar, both or neither (#992); false when it had to stay.
static bool move_turn_save(const Session& session, const fs::path& from, const fs::path& to) {
    if (const std::string err = save::move_save_with_sidecar(from, to); !err.empty()) {
        OPENMOO2_LOG_WARN("app", "auto-save: cannot move {} to {}: {}", log::path_str(from), log::path_str(to), err);
        return false;
    }
    // What is remembered of the file goes with it; its content is compared again at its next use.
    auto& own = session.own_files->files;
    own.erase(to);
    if (auto node = own.extract(from)) {
        node.key() = to;
        own.insert(std::move(node));
    }
    OPENMOO2_LOG_DEBUG("app", "auto-save {} moved to {}", log::path_str(from), log::path_str(to));
    return true;
}

bool shift_auto_saves(const Session& session, const fs::path& dir, int slots) {
    std::optional<Keeping> keeping;
    if (session.save) {
        keeping.emplace(session, SaveWriter::automatic, *session.save);
    }
    const int last = std::clamp(slots, 1, kAutosaveSlotsMax);
    // Only the files below the first gap move, so the last one is lost only when every place is taken (#1110).
    int free = 1;
    std::error_code ec;
    while (free <= last && fs::exists(turn_save_file(session, dir, free), ec)) {
        ++free;
    }
    if (ec) {
        OPENMOO2_LOG_WARN("app", "auto-save: cannot look at {}: {}", log::path_str(turn_save_file(session, dir, free)),
                          ec.message());
        return false;
    }
    if (free > last) {
        free = last;
        if (keeping && !keeping->make_way(turn_save_file(session, dir, last))) {
            OPENMOO2_LOG_WARN("app", "auto-save: {}", in_the_way_error(session));
            return false;
        }
    }
    // From the oldest to the newest; the first that cannot move stops all, else the next one would take its place.
    for (int slot = free; slot > 1; --slot) {
        if (!move_turn_save(session, turn_save_file(session, dir, slot - 1), turn_save_file(session, dir, slot))) {
            return false;
        }
    }
    if (keeping) {
        keeping->written();
    }
    return true;
}

std::string write_turn_save(const Session& session, const fs::path& dir, int slots, const save::SaveFile& game) {
    if (std::string problem = prepare_folder(dir); !problem.empty()) {
        return problem;
    }
    undo_half_deletions(dir);
    const FolderLock lock(dir);  // as in write_over_file
    // The new save is whole on the disk before an older one moves or goes (#1110).
    const fs::path fresh = turn_save_file(session, dir, 0);
    const auto take_in = [&] {
        return shift_auto_saves(session, dir, slots) && move_turn_save(session, fresh, turn_save_file(session, dir, 1));
    };
    // One of an earlier turn that did not get its place: the program ended there, or a file was held.
    Keeping keeping(session, SaveWriter::automatic, game);
    if (std::error_code ec; fs::exists(fresh, ec)) {
        const bool whole = [&] {
            const log::Quiet quiet;
            return save::load_save_with_sidecar(fresh).has_value();
        }();
        if (!(whole && take_in()) && !keeping.make_way(fresh)) {
            return in_the_way_error(session);
        }
    }
    if (std::string err = write_game_save(session, game, fresh); !err.empty()) {
        return short_message(std::move(err), fresh);
    }
    keeping.written();
    if (!take_in()) {
        OPENMOO2_LOG_WARN("app", "the newest auto-save stays at {}", log::path_str(fresh));
    }
    return {};
}

fs::path quick_save_path(const Options& options, const Session& session) {
    const fs::path dir = options.auto_save_dir.empty() ? session.save_dir : content::from_utf8(options.auto_save_dir);
    return dir.empty() ? dir : game_save_path(session, dir, kQuickSaveName);
}

std::string write_quick_save(const Session& session, const fs::path& path) {
    if (!session.save) {
        return "no game is running";
    }
    if (campaign_forbids_saving(session)) {
        return campaign_saving_text(session);
    }
    if (std::string problem = prepare_folder(path.parent_path()); !problem.empty()) {
        return problem;
    }
    save::SaveFile copy = *game_to_save(session);  // #554
    copy.header.description = session.language == Language::german ? "Schnellspeicherstand" : "Quick save";
    std::string err = write_over_file(session, copy, path, SaveWriter::automatic);
    if (err.empty()) {
        OPENMOO2_LOG_INFO("app", "quick save written: {} (stardate {})", log::path_str(path),
                          save::full_stardate(copy));
    } else {
        OPENMOO2_LOG_ERROR("app", "quick save not written to {}: {}", log::path_str(path), err);
    }
    return err;
}

// `name`: of the save, in UTF-8.
static Expected<fs::path, std::string> keep_game(const Session& session, std::string_view name) {
    if (!session.save) {
        return Unexpected<std::string>{"no game is running"};
    }
    const bool german = session.language == Language::german;
    const auto not_kept = [&session](const std::string& problem, const fs::path& place) {
        OPENMOO2_LOG_ERROR("app", "the running game is not kept: {}", problem);
        return Unexpected<std::string>{file_not_saved_text(session, place)};
    };
    const fs::path any = session.save_dir.empty() ? fs::path{} : session.save_dir / kKeptName;
    const auto all_taken = [german] {
        return german ? std::format(
                            "Das Spiel konnte nicht gespeichert werden: Es gibt schon {} aufgehobene Partien ({}1 "
                            "bis {}{}). Verschiebe einige davon in einen anderen Ordner.",
                            kMostNumbers, kKeptName, kKeptName, kMostNumbers)
                      : std::format(
                            "The game could not be saved: there are {} kept games already ({}1 to {}{}). Move "
                            "some of them to another folder.",
                            kMostNumbers, kKeptName, kKeptName, kMostNumbers);
    };
    if (std::string problem = session.save_dir.empty() ? "there is no save folder" : prepare_folder(session.save_dir);
        !problem.empty()) {
        return not_kept(problem, any);
    }
    save::SaveFile copy = *game_to_save(session);
    copy.header.description = render::utf8_to_font_text(name);
    const FolderLock lock(session.save_dir);  // as in write_over_file
    Keeping keeping(session, SaveWriter::automatic, copy);
    const fs::path place = next_kept_file(session.save_dir);
    if (place.empty()) {
        OPENMOO2_LOG_ERROR("app", "the running game is not kept: no free number");
        return Unexpected<std::string>{all_taken()};
    }
    std::string problem;
    fs::path file = keeping.keep_running(session.save_dir, copy, problem);
    if (file.empty()) {
        return not_kept(problem, place);
    }
    keeping.written();
    return file;
}

Expected<fs::path, std::string> keep_before_rules(const Session& session) {
    return keep_game(session, session.language == Language::german ? "Vor der Änderung der Regeln"
                                                                   : "Before the rules were changed");
}

Expected<fs::path, std::string> keep_before_removal(const Session& session) {
    return keep_game(session, session.language == Language::german ? "Bevor jemand ging" : "Before somebody left");
}

Expected<std::unique_ptr<ui::Screen>, std::string> load_into_session(const Options& options, Session& session,
                                                                     const fs::path& path, bool at_one_computer) {
    OPENMOO2_LOG_SCOPE("app::load_into_session", "file={}", log::path_str(path));
    RunningGame before(session);
    if (session.before_load) {
        session.before_load();
    }
    session.stood_still = session.window_rests = true;  // what is pressed meanwhile is not meant for the loaded game
    // The start of the program with --load, on this session.
    Options load = options;
    load.load = content::to_utf8(path);
    load.at_one_computer = at_one_computer;
    if (load.data_dir.empty() && session.files) {
        load.data_dir = content::to_utf8(session.files->dir());  // the folder that is open already
    }
    auto map = open_galaxy_map(load, session);
    if (!map) {
        OPENMOO2_LOG_ERROR("app", "{} not loaded, the running game goes on: {}", log::path_str(path), map.error());
        std::move(before).restore(session);
        return Unexpected<std::string>{short_message(map.error(), path)};
    }
    session.save_to = content::from_utf8(options.save_to);
    session.auto_save_dir = content::from_utf8(options.auto_save_dir);
    ++session.revision;
    OPENMOO2_LOG_INFO("app", "game loaded: {} (stardate {})", log::path_str(path),
                      session.save ? save::full_stardate(*session.save) : 0U);
    return map;
}

Expected<LoadedGame, std::string> load_game(const Options& options, Session& session, const fs::path& file,
                                            bool at_one_computer) {
    auto map = load_into_session(options, session, file, at_one_computer);
    if (!map) {
        return Unexpected<std::string>{std::move(map).error()};
    }
    LoadedGame out;
    out.map = std::move(*map);
    if (session.rules_choice_pending) {
        auto window = open_import_rules_screen(session);
        if (window) {
            out.rules_window = std::move(*window);
        } else {
            OPENMOO2_LOG_WARN("app", "rule choice for the imported save not offered: {}", window.error());
        }
    }
    return out;
}

// The drive is there, no link on the way leads nowhere and no file stands in the way; and outside Windows, where a
// stick is a folder like any other, the program may write into the nearest folder that exists.
bool folder_can_be_there(const fs::path& folder) {
    std::error_code ec;
    fs::path at = fs::absolute(folder, ec).lexically_normal();
    if (!at.has_filename() && at.has_relative_path()) {
        at = at.parent_path();  // a slash at its end would hide a link
    }
    while (!ec && !at.empty() && !fs::exists(at, ec)) {
        if (std::error_code link; fs::symlink_status(at, link).type() != fs::file_type::not_found && !link) {
            return false;  // a link to a drive that is not connected
        }
        ec.clear();  // a drive that is not there may answer with an error
        const fs::path around = at.parent_path();
        if (around == at) {
            return false;
        }
        at = around;
    }
#if defined(_WIN32)
    return !ec && fs::is_directory(at, ec);
#else
    return !ec && fs::is_directory(at, ec) && (fs::is_directory(folder, ec) || ::access(at.c_str(), W_OK) == 0);
#endif
}

std::string lost_save_folder_text(const fs::path& folder, Language language) {
    if (folder.empty() || folder_can_be_there(folder)) {
        return {};
    }
    const std::string name = content::to_utf8(folder);
    OPENMOO2_LOG_WARN("app", "the folder of the saves is not there: {}", log::path_str(folder));
    return language == Language::german ? std::format(
                                              "Der Ordner für Spielstände ist nicht da: {}. Deshalb sind keine "
                                              "Spielstände zu sehen. Liegt er auf "
                                              "einem Stick oder Netzlaufwerk, verbinde es und starte das Spiel neu.",
                                              name)
                                        : std::format(
                                              "The save folder is not there: {}. So no saved games can be seen. If it "
                                              "is on a stick or a network "
                                              "drive, connect it and start the game again.",
                                              name);
}

std::string long_save_folder_text(const fs::path& folder, Language language) {
    std::error_code ec;
    (void)fs::is_directory(folder, ec);
    if (folder.empty() || !path_too_long(folder, kShortFolderPath, ec)) {
        return {};
    }
    OPENMOO2_LOG_WARN("app", "the path of the folder of the saves is too long: {}", log::path_str(folder));
    const bool de = language == Language::german;
    return std::format(
        "{} {} {}",
        de ? (kNamesAreText ? "Der Pfad deines Ordners für Spielstände ist zu lang für dieses Windows. Dort lässt "
                              "sich nicht speichern."
                            : "Der Pfad deines Ordners für Spielstände ist zu lang für dieses System. Dort lässt "
                              "sich nicht speichern.")
           : (kNamesAreText ? "The path of your save folder is too long for this Windows. Nothing can be saved there."
                            : "The path of your save folder is too long for this system. Nothing can be saved there."),
        long_path_advice(language), de ? "Starte dann das Spiel neu." : "Then start the game again.");
}

std::string unread_save_folder_text(const fs::path& folder, Language language) {
    std::error_code ec;
    if (folder.empty() || !fs::is_directory(folder, ec)) {
        return {};
    }
    const fs::directory_iterator look(folder, ec);
    if (!ec) {
        return {};
    }
    const std::string name = content::to_utf8(folder);
    OPENMOO2_LOG_WARN("app", "the folder of the saves cannot be read: {}: {}", log::path_str(folder), ec.message());
    return language == Language::german
               ? std::format(
                     "Der Ordner für Spielstände lässt sich nicht lesen: {}. Deshalb sind keine Spielstände zu sehen. "
                     "Prüfe, ob du ihn öffnen darfst, und starte das Spiel neu.",
                     name)
               : std::format(
                     "The save folder cannot be read: {}. So no saved games can be seen. Check that you may open it, "
                     "and start the game again.",
                     name);
}

}  // namespace openmoo2::app
