// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/app/file_notices.hpp"
#include "openmoo2/app/open_windows.hpp"
#include "openmoo2/app/options.hpp"
#include "openmoo2/app/own_files.hpp"
#include "openmoo2/app/play_time.hpp"
#include "openmoo2/app/pointer_clock.hpp"
#include "openmoo2/app/replay_record.hpp"
#include "openmoo2/app/rules_of_game.hpp"
#include "openmoo2/app/run_state.hpp"
#include "openmoo2/app/start_box.hpp"
#include "openmoo2/app/undo.hpp"
#include "openmoo2/audio/game_audio.hpp"
#include "openmoo2/audio/stream.hpp"
#include "openmoo2/core/build_lists.hpp"
#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/core/map_notes.hpp"
#include "openmoo2/core/message_log.hpp"
#include "openmoo2/core/scouts.hpp"
#include "openmoo2/formats/palette.hpp"
#include "openmoo2/net/address.hpp"
#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/scaling.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/leaders_screen.hpp"
#include "openmoo2/save/links.hpp"
#include "openmoo2/save/person_numbers.hpp"
#include "openmoo2/save/sidecar.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/council_view.hpp"
#include "openmoo2/sim/design_editor.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/empire_record.hpp"
#include "openmoo2/sim/galaxy.hpp"
#include "openmoo2/sim/hall_of_fame.hpp"
#include "openmoo2/sim/last_race.hpp"
#include "openmoo2/sim/new_game.hpp"
#include "openmoo2/sim/player_view.hpp"
#include "openmoo2/sim/race_rules.hpp"
#include "openmoo2/sim/remembered_rules.hpp"
#include "openmoo2/sim/rule_options.hpp"
#include "openmoo2/sim/score_view.hpp"
#include "openmoo2/sim/turn.hpp"
#include "openmoo2/sim/turn_reports.hpp"
#include "openmoo2/ui/build_screen.hpp"
#include "openmoo2/ui/colony_layout.hpp"
#include "openmoo2/ui/colony_scroll.hpp"
#include "openmoo2/ui/input.hpp"
#include "openmoo2/ui/map_camera.hpp"
#include "openmoo2/ui/map_zoom.hpp"
#include "openmoo2/ui/menu_letters.hpp"
#include "openmoo2/ui/news_screen.hpp"
#include "openmoo2/ui/planets_list_screen.hpp"
#include "openmoo2/ui/screen.hpp"
#include "openmoo2/ui/settings_pages.hpp"
#include "openmoo2/ui/ship_design_screen.hpp"
#include "openmoo2/ui/text_edit.hpp"
#include "openmoo2/ui/video.hpp"

namespace openmoo2::content {
class DataFiles;
struct Detection;
}  // namespace openmoo2::content
namespace openmoo2::ui {
class Assets;
struct EditorDesk;
}  // namespace openmoo2::ui
namespace openmoo2::save {
struct SaveFile;
}
namespace openmoo2::net {
struct Known;  // the code of a seat or the secret that follows it (net/word_door.hpp)
}
namespace openmoo2::campaign {
struct Package;
struct Run;
}  // namespace openmoo2::campaign
namespace openmoo2::mods {
struct GameScript;
}

namespace openmoo2::app {

struct ModPages;  // mod_windows.hpp

// Scaling rules of a presentation mode (ADR 0004): Classic = fixed 640x480 at the largest whole factor; Modern =
// native: the canvas follows the window at a whole-number zoom, never below 640x480.
// (Widescreen runs: wide_stage.hpp.)
[[nodiscard]] render::ScalingSettings scaling_for(Presentation presentation) noexcept;

// Where the 640x480 screen sits in a canvas: the top-left corner of the centred picture (0,0 for a 640x480 canvas).
[[nodiscard]] render::Point screen_origin(render::Size canvas) noexcept;

// Puts the 640x480 screen picture into the canvas: Classic = the same picture; Modern (presentation level 1) = centred,
// the bars filled with `bar_index` (ADR 0004).
void place_screen(const render::Framebuffer8& screen, render::Framebuffer8& canvas, std::uint8_t bar_index);

// Draws the skeleton's test scene into `canvas` (the test picture, placed as by place_screen with kPatternFiller bars).
void draw_scene(render::Framebuffer8& canvas);

// Platform key (SDL keycode + kMod* bits) to a screen key; unnamed keys give Key::other. `sign`: Event::sign.
[[nodiscard]] ui::InputEvent key_event(std::uint32_t keycode, std::uint8_t modifiers, std::uint32_t sign = 0) noexcept;

// What a text field takes (#874).
using FieldText = ui::TextSigns;
// A character of the system's keyboard as the key press the fields know (the character as it is, never with `shift` for
// a letter of the game's fonts); none for a character the field does not take.
[[nodiscard]] std::optional<ui::InputEvent> typed_event(std::uint32_t character, FieldText field) noexcept;
// The same press for a screen that has no text field any more: the key with this character.
[[nodiscard]] ui::InputEvent as_key(ui::InputEvent typed) noexcept;
// Who gets a key press while a text field of the Remake is open on `screen` (#1459).
enum class TypingKey : std::uint8_t {
    field,    // the screen with the field alone, whatever the player has bound the key to
    program,  // the list of keys, the quick save and the campaign editor's F5 and F8: what is typed stays in the field
    nobody,   // every other function key
};
[[nodiscard]] TypingKey key_while_typing(std::string_view screen, const ui::InputEvent& key,
                                         const ComfortSettings& comfort);

// What differs between the data folder's edition and the one a 1.31 save expects (official 1.31 data): one sentence per
// difference, empty when the data fits. Only notes, never a refusal.
[[nodiscard]] std::vector<std::string> edition_notes(const content::Detection& detection);

// Identifies the folder with the importer's edition detection and logs each note of edition_notes() as a warning.
// `cancel` (optional) stops the hashing early. Hashing the *.LBX files is slow, so the verdict is cached in
// `cache_file` (default: a file in the system's temporary folder) keyed by the names, sizes and times of the files; an
// unchanged folder is then judged in milliseconds. The session runs the check on a thread.
void check_data_edition(const std::filesystem::path& dir, const std::atomic<bool>* cancel = nullptr,
                        const std::filesystem::path& cache_file = {});

// Cheap fingerprint of the folder's *.LBX files (name, size, modification time) for the edition check cache.
[[nodiscard]] std::string edition_fingerprint(const std::filesystem::path& dir);

// The result of the end-of-game checks that follow a turn (the original's turn_advance, docs/re/council.md section 6).
struct GameEnd {
    bool over = false;
    std::string reason{};   // one sentence: which check hit
    int score_empire = -1;  // the empire whose final score the original shows, -1 = none
    // The clips the original plays before the score screen (docs/re/videos.md "Endings"); empty = none.
    std::optional<ui::EndingCase> ending{};
    std::vector<int> score_empires{};  // every empire whose score screen follows, in order (several with Antares)
};

// A box over the map that was open when the turn ended (app/src/turn_box.hpp).
struct TurnBox {
    bool fleet = false;        // a fleet panel, else a star box
    std::uint16_t number = 0;  // the slot of its first ship, or the star
};

struct CampaignGame;
struct CampaignWay;    // the way through that campaign, as its file has it (app/src/campaign_runs.hpp)
struct EditorTest;     // a test game of the campaign editor (app/campaign_editor.hpp)
struct CampaignStart;  // the campaign of the running game (app/campaign_game.hpp)
struct TurnRecord;     // what the player did in the turn that runs, for a save in its middle (app/turn_record.hpp)
struct SeatMemory;     // what every human of a game at one computer gets back with his turn (app/hotseat.hpp)
class Door;            // the computer that decides, for a person at another one (app/door.hpp)
struct SeatNews;       // what waits for a person at another computer (app/door.hpp)
class TurnGuests;      // the people at other computers, for a turn that runs here (app/door.hpp)
class NetGame;         // a network game in the running program (app/net_game.hpp)
class HostedGame;      // the same at the computer that decides
class JoinedGame;      // and at that of a guest
struct ListedPart;     // a mod as two programs compare it (game_list.hpp)

// How the turn's thread stands when somebody has waited for it (Session::while_turn_runs).
enum class TurnStands : std::uint8_t {
    paused,    // a battle, a question or the council waits for the player
    happened,  // the turn is over, its game is in the session
    failed,    // over, too, but something went wrong
};

// The game's data while a save is open: the data folder, the decoded pictures and everything the screens keep, for the
// whole session.
class SaveHeads;  // save_shelf.hpp

struct Session {
    std::unique_ptr<content::DataFiles> files;
    std::unique_ptr<ui::Assets> assets;
    std::shared_ptr<const save::SaveFile> save;  // the loaded save, only read
    RulesOfGame rules;                           // the rule tables; read them with play_rules(session)
    std::string save_name{};                     // the loaded file's name, for messages
    // The race report's last tab: the original keeps it between openings (also for another empire).
    std::shared_ptr<std::size_t> report_tab = std::make_shared<std::size_t>(0);
    // The ship looked at last with SCAN in a battle had been captured: until the program ends the original calls every
    // ship so in the window opened on the map (fix.ui.captured_label).
    bool scanned_captured = false;
    // The right button means "cancel" from the start of the original until a map, the race selection or the hall of
    // fame opens. A battle of the automatic save of a game with several humans can come before that: the button turns
    // no ship then (fix.ui.right_button_after_load, docs/re/hotseat.md).
    bool right_button = false;
    // The program stood still (a turn, a game being loaded): what was pressed meanwhile was meant for the picture
    // before. The main loop drops it (Remake, #1504, docs/design/turn-moments.md) and takes both marks back.
    bool stood_still = false;
    // The same, and the player waits for what comes: the first window rests for a moment (ScreenStack::rest_window).
    bool window_rests = false;
    // While the turn's thread works longer than a moment: called by the screen thread again and again (#2121). It reads
    // nothing of the session, which the turn may be writing. `until_it_stands` waits for the next pause or the end of
    // the turn and says which. No error may leave it, for the same reason. Set by run() in the Remake; without it the
    // wait is one long one.
    std::function<void(const std::function<TurnStands()>& until_it_stands)> while_turn_runs{};
    std::chrono::milliseconds test_turn_time{};  // --test-slow-turn: so much longer takes each part of a turn
    std::function<void()> test_turn_holds{};     // tests only: the turn's thread is in it before each part of a turn
    // The original's clock at the pointer (#2477). Touched by the screen thread only.
    PointerClock clock{};
    // Set by run(). A game is read now: the picture that is seen gets the clock. It may not throw.
    std::function<void()> before_load{};
    bool turn_rests = false;  // a new turn: its map takes no TURN for as long (ScreenStack::rest_turn)
    // Where the colonies list and the colony screen's box with the colonies are scrolled to.
    std::shared_ptr<ui::ColonyScroll> colony_scroll = std::make_shared<ui::ColonyScroll>();
    std::filesystem::path save_to{};  // --save-to: where every turn end writes the game (empty = no)
    // --auto-save-dir: the folder of the auto-save (SAVE10.GAM, written before the turn end when the stardate x 10 is a
    // multiple of 4, as the original does). Empty = the save folder, while the auto-save option is on
    // (auto_save_folder, save_slots.hpp).
    std::filesystem::path auto_save_dir{};
    // The player's save folder and the folders with saves of the original game, which are only read (#236,
    // save_slots.hpp). Empty = the program neither lists nor writes saves (tests, headless runs without --save-dir).
    std::filesystem::path save_dir{};
    std::vector<std::filesystem::path> original_save_dirs{};
    // The switches of the original's settings dialog and the slot used last; `remember_options` stores a change in the
    // settings file (unset in tests).
    GameOptions options{};
    std::function<void(const GameOptions&)> remember_options{};
    // A game is open: loaded or started, and neither over (open_end_of_game) nor left for the main menu. Only then the
    // program saves by itself when the player leaves or closes the window.
    bool in_game = false;
    // What the GAME button of the map opens (set by run(), game_menu.hpp); unset = nothing.
    std::function<ui::Transition()> game_menu{};
    // Classic, Alt+F9 and Alt+F10 on the map: the question whether to load or to save the slot used last (set by run(),
    // ask_about_last_slot in game_menu.hpp); unset = nothing.
    std::function<ui::Transition(bool load)> last_slot_question{};
    // Opens a page of the Remake's settings over the open screen and comes back there (#540, set by run(),
    // settings_host.hpp); unset in Classic, which has the original's own page in its game menu.
    std::function<ui::Transition(ui::SettingsPage)> settings_page{};
    // Comfort setting "auto-save every turn" (#161): the folder that gets AUTOSAVE.GAM (+ sidecar) before every turn
    // end, on top of the cadence above. Empty = off.
    std::filesystem::path turn_save_dir{};
    // When the player was told last that the save of every turn, or that of slot 10, does not work (stardate x 10), 0 =
    // it works. The Remake says it again every ten turns and tries slot 10 at every turn while it does not work.
    std::int32_t turn_save_told = 0;
    std::int32_t auto_save_told = 0;
    // Comfort settings "overlays" (#170): information layers on the map and the colonies list; the screens read it at
    // every drawing. Never changes the game; all off in Classic (effective_comfort_settings).
    OverlaySettings overlays{};
    // The comforts in force (#234, effective settings: all off in Classic); run() keeps them current.
    ComfortFeatures comforts = ComfortFeatures::none();
    KeyBindings keys{};  // the player's own keys, for the texts that name one (#892)
    // Stores comforts a screen switched with a key or button of its own (#469, #2499): those of the leaders screen and
    // the still pictures of the encyclopedia, no others. Unset in Classic and in tests.
    std::function<void(const ComfortFeatures&)> remember_comforts{};
    // The message log of the game (#293, Remake only) and the state of "run turns" (#294); both only in memory and in
    // the Remake's own save (the log), never a rule.
    MessageLog log{};
    RunState run{};
    // The players' own notes on the map (#304, Remake only), one set per empire; saved with the Remake save only.
    sim::PerEmpire<MapNotes> notes{};
    std::uint8_t log_filter = kAllEventKinds;  // the kinds the log window shows; kept while the program runs
    std::vector<TurnEvent> news_events{};      // the events of the turn's news (the places the stories name), #293
    // What the ship design screen keeps between its openings while the program runs, as in the original.
    std::shared_ptr<ui::DesignScreenMemory> design_memory = std::make_shared<ui::DesignScreenMemory>();
    // The same for the planets list (sort order, restrictions) and the leaders screen (page); only Classic uses them.
    std::shared_ptr<ui::PlanetsListChoices> planets_choices = std::make_shared<ui::PlanetsListChoices>();
    // What the original's table of mouse fields still holds from the planets list (Classic, #2039).
    std::shared_ptr<ui::PlanetsFieldTable> planets_fields = std::make_shared<ui::PlanetsFieldTable>();
    std::shared_ptr<std::size_t> leaders_page = std::make_shared<std::size_t>(1);
    bool turn_confirmed = false;  // the question before this turn was answered with YES: do not ask again
    // Zoom and scroll of the galaxy map (Remake); kept over a turn end, reset with a loaded or new game.
    ui::MapCamera map_camera{};
    std::optional<std::size_t> map_light{};  // the star the keyboard's light was on last; kept and reset as the camera
    ui::MapZoomView map_zoom{};              // the same of Classic
    // Classic: the corner of the star box drawn last, as long as the program runs
    // (StarSystemPopup::open_like_original).
    std::shared_ptr<render::Point> star_box_corner = std::make_shared<render::Point>();
    // The colony whose screen (or build screen, landing, ground combat) was open last, as long as the program runs: the
    // original starts the numbers for the build screen's largest design from it (sim::OpenBuildScreen).
    std::uint16_t shown_colony = 0;
    // What the colony, build or ground combat screen that was open last leaves to the next ground combat of Classic
    // (ui::ground_horizon). In no saved game, as in the original.
    std::int32_t ground_horizon = ui::kGroundHorizon;
    // The command points the command summary counted: the map's panel shows them from then on, until an order or a turn
    // makes another save (`of`) with its own sums (docs/re/galaxy-map.md "The boxes behind the panel values").
    struct CommandCount {
        std::shared_ptr<const save::SaveFile> of{};
        std::int16_t total = 0;
        std::int16_t used = 0;
    };
    CommandCount command_count{};
    // What the ships finished in the last turn change on the map's panel. The player sees it when he is through the
    // windows of the turn, as in the original.
    struct NewShipsCount {
        std::int16_t command_points = 0;
        std::int16_t command_used = 0;
        std::int16_t income = 0;
        // New ships that go on to another star: until then their icon stays where they were built (#1082).
        struct Leaving {
            std::uint16_t ship = 0;
            std::uint16_t star = 0;   // in orbit there
            std::uint16_t order = 0;  // its star word (ship +0x65) since it was sent
        };
        std::vector<Leaving> leaving{};
        // Classic: owners of the stars and foreign fleets as the map shows them until then (#1780); null = as they are.
        std::shared_ptr<const sim::HeldMap> map{};
    };
    NewShipsCount new_ships_unread{};
    // The last window of the battles of the running turn was the ground combat screen: Classic holds no map then.
    bool ground_combat_last = false;
    // The job values of the colony calculated last (sim::JobMemory, #718), for the save it belongs to: another save (a
    // load) starts as after a load. An order taken back brings those from before it (UndoHistory).
    struct RememberedJobs {
        std::shared_ptr<const save::SaveFile> of{};
        sim::JobMemory memory{};
    };
    RememberedJobs remembered_jobs{};
    // Called after a turn end in which the end-of-game checks found the game over (docs/re/council.md section 6). The
    // score screen and the end clips are not ported: without a hook the program only logs it and the turns go on.
    std::function<void(const GameEnd&)> game_over_hook{};
    // The next main menu is the first one of the run and begins with its opening (#473); open_main_menu clears it.
    bool menu_opening = false;
    // Sound effects that game actions asked for (a turn end): the main loop plays and clears them every frame (#206).
    std::vector<audio::EffectOrder> pending_effects{};
    // The palette of the window in which the place of the next battle was chosen (ui::TacticalSetup::screen_before).
    std::shared_ptr<const formats::Vga6Palette> battle_choice_palette{};
    // The end of the game (issue #207): end_turn leaves the outcome here (and the score screens' numbers in
    // `end_scores`) for the screen that ended the turn, which shows the ending clips, the score screens and the hall of
    // fame (open_end_of_game) and clears it. Null = the game goes on.
    std::optional<GameEnd> game_end{};
    std::vector<sim::ScoreView> end_scores{};
    // The hall of fame file of the program's mode (hall_store.hpp), 452 bytes; empty = kept in memory only. It lies
    // in the user's folder (Options::keep_dir).
    std::filesystem::path hall_file{};
    // The custom race a game was started with last and its file beside the hall of fame (sim::LastRace); an empty path
    // = kept in memory only. Unset: not read yet.
    std::filesystem::path last_race_file{};
    // Whether the map is about to open a window of the turn (set by the main loop): then no page of a mod opens, and no
    // mod gives orders (#2847). Unset = nobody knows, as in tests without a map.
    std::function<bool()> window_comes{};
    // The secrets of the seats of network games (seat_store.hpp); empty = nothing is kept for the next start.
    std::filesystem::path seats_file{};
    std::optional<sim::LastRace> last_race{};
    // Classic without that file: the table the original fills in, kept until a score is written.
    std::optional<sim::HallOfFame> default_hall{};
    // The cache of the edition check, in the same folder; empty = the temporary folder (headless runs, tests).
    std::filesystem::path edition_cache{};
    // The sound sink and the video fit for the ending clips (set by run(); null = no clips are played).
    audio::AudioSink* audio_sink = nullptr;
    ui::VideoFit video_fit = ui::VideoFit::native;
    ui::VideoPace video_pace{};
    // The invaders' cost and maximum tables, which the original changes in its memory and never saves: they last as
    // long as the program runs (sim::InvaderPrices). With fix.invaders.tables_in_save they are saved in the sidecar /
    // Remake save, restored on load and reset by a new game.
    std::optional<sim::InvaderPrices> invader_prices{};
    // The width of the fleet panel shown last (the original starts with 200 and keeps it for the program's run; a
    // loaded file brings its own, #1758): the next panel on the right side stands at 527 less that width
    // (fix.ui.panel_place off).
    std::shared_ptr<std::int32_t> panel_width = std::make_shared<std::int32_t>(200);
    // What follows the end of the game: the main menu (set by run(); empty = the end screens just close).
    std::function<ui::Transition()> main_menu{};
    // Saves the running game as every way out of it does, and asks when that fails; `then` follows (set by run(),
    // leave_saved in game_menu.hpp). Unset: `then` at once.
    std::function<ui::Transition(const std::function<ui::Transition()>& then)> leave_saved{};
    // Makes this computer's end of a new network game (Remake, net_room_flow.hpp). Unset = there are none: in a program
    // without a window, unless a start option asks for it (NetStart).
    std::function<std::shared_ptr<HostedGame>()> new_net_game{};
    // Makes this computer's end of a game that is open at `place`; `key`: the code of a seat there, or the secret of
    // one he has had. Nobody is called before the main loop gives it a moment. Unset = nobody can join (as
    // new_net_game).
    std::function<std::shared_ptr<JoinedGame>(const std::string& place, const net::Known& key)> join_net_game{};
    // How far away the game may be that somebody joins here.
    net::Reach join_reach = net::Reach::here;
    // The hint before the first network game was read (after_network_hint), and who writes that down in the
    // settings, so that it does not come again.
    bool network_hint_read = false;
    std::function<void()> on_network_hint{};
    std::function<bool()> can_take_part{};  // tests only; unset = net::can_take_part()
    // The options of the program for the pages of a new game behind the room of a network game; they outlive it.
    const Options* new_game_options = nullptr;
    std::uint16_t viewer = 0;  // the player the screens show the game for
    // The colony without a project whose screen opened last among the windows after a turn.
    std::optional<std::uint16_t> idle_colony_shown{};
    // Colonies without a project whose screen the Remake could not show in this turn (#1803).
    std::set<std::uint16_t> idle_left_out{};
    std::optional<TurnBox> turn_box{};  // opens again after the turn
    // The turn that runs and waits for the player, or the one a loaded save was made in (#439); null = none.
    std::shared_ptr<TurnRecord> turn{};
    // The planet of a colony just founded by a colony ship (YES of the colonise question): the landing scene, the star
    // name prompt and the colony screen follow on the map's next prompt (docs/re/colonise-question.md, #205).
    std::optional<std::uint16_t> pending_landing{};
    // The turn's news (random events) not shown yet, in the original's order, then the boxes of our own after them
    // (app/src/turn_reports.cpp, docs/re/turn-reports.md, #225).
    std::vector<ui::NewsStory> pending_news{};
    std::vector<std::string> pending_reports{};
    // A notice about a file of the game data that could not be read (game_inputs.hpp, #541): the main loop shows it
    // over the screen and clears it. `windows_held`: a window after the turn waits for that file; TURN shows it.
    std::string data_notice{};
    // Said once over the first screen: numbers of the player's own rule tables that were limited (#2078). The words are
    // made then, when the language of the data is known.
    std::vector<sim::KeptNumber> tables_limited{};
    std::string data_missing{};         // the file it names, looked for at the next try
    std::set<std::string> lost_told{};  // files the player heard of because a window of this turn could not be shown
    // The turn has happened, its map could not be shown: the one before still stands there, and TURN brings the new
    // one.
    bool map_owed = false;
    // Stars whose settlers were refused after this turn: they wait and do not ask again before the next one.
    std::set<int> settlers_wait{};
    // What a loaded game says about its rules (saved_rules.hpp, #936), shown by the main loop as the notice above. A
    // text of its own, since a data notice holds the windows after a turn back.
    std::array<std::string, 2> rules_notice{};  // UTF-8, by Language: which one is known only when the data are open
    std::set<std::string> rules_told{};         // SavedRules::once of what was shown since the program started
    std::set<std::string> scripts_allowed{};    // marks of the scripts the player said yes to since then (#159)
    // Colonies of humans that had more colonists in the loaded file than places (#1183): the Remake tells each human
    // about his own as soon as he sits at the computer.
    std::vector<save::CrowdedColony> surplus_gone{};
    FileNotices file_notices{};  // files of the player another program holds, shown by the main loop
    bool windows_held = false;
    // A game of before #1766, loaded in the middle of a turn: its saves keep this number of the turn's calculation
    // until the invaders have been counted (save::recount_owed).
    std::optional<std::uint32_t> recount_owed{};
    // The names of `save` are in the signs of the data of this language, not in those of the open data (#2149): only
    // in Classic, and while a game is loaded. Else nothing.
    std::optional<DataLanguage> names_in{};
    // Nobody knows in the signs of which data the names of this game are (a save of the original, an older one of the
    // Remake whose recording does not prove it): they are never turned over, and no save of it claims to know.
    bool names_unknown = false;
    // The turn summary opens when the player is back on the map (the records are in the save's queue).
    bool pending_summary = false;
    // The announcement of an invader wave, shown before the news: their room or the clip.
    std::optional<sim::InvaderNotice> pending_invaders{};
    // The window after the turn that is open and only tells something: a save goes back behind it (#554). And what a
    // loaded save says still waits, one entry per empire, until its human is at the screen (#1008).
    std::optional<OpenWindow> open_window{};
    std::vector<WaitingWindows> loaded_windows{};
    // Several humans at one computer (docs/re/hotseat.md): per empire what the screens keep from turn to turn.
    std::shared_ptr<SeatMemory> seats{};
    // The door of docs/design/one-door.md (#1722). Null in every game that this computer decides itself. Set: `save` is
    // only the copy of the person at this computer, and every change goes through it.
    std::shared_ptr<Door> door{};
    // At the computer that decides: who sits at another one, and the numbers each of them knows the records by. Both
    // empty in every game at one computer.
    std::set<std::uint16_t> far_people{};
    std::map<std::uint16_t, save::PersonNumbers> person_numbers{};
    // What a save says of them (saved_seats.hpp). Whose seat is one for another computer: also while somebody here
    // plays for him, and in a loaded game that nobody has opened again. And the news of the turn, with the numbers of
    // the game, that he has got and not read yet.
    std::set<std::uint16_t> seats_elsewhere{};
    std::map<std::uint16_t, std::shared_ptr<const SeatNews>> far_news{};
    // The number of a network game, in its saves: under it the secrets of its seats stand in `seats_file` (SeatStore),
    // "" = it was never opened. By the number alone nobody gets a seat.
    std::string net_game_id{};
    // There, too: who asks them during a turn (Remake). It stays when another game is loaded, as the people do.
    std::shared_ptr<TurnGuests> guests{};
    // The network game this program is part of, at either end (Remake); null in every other game. The main loop gives
    // it its moment in every round.
    std::shared_ptr<NetGame> net_game{};
    // Where the draws of a new game for it come from; unset = the operating system (new_game_draws.hpp, #2595).
    std::shared_ptr<sim::DrawSource> net_draws{};
    // The next state of the random numbers of the running network game, out of the one it has (net_luck.hpp); unset = a
    // number of the operating system. Tests that compare with a game at one computer give the same one back.
    std::function<std::uint32_t(std::uint32_t)> net_luck{};
    // The campaign the running game belongs to (#620, Remake only); null = none, as in every ordinary game.
    std::shared_ptr<const CampaignGame> campaign{};
    bool campaign_files_changed = false;  // a drop while the list was open
    // The one that is being started on the screens of a new game; null = none.
    std::shared_ptr<const CampaignStart> campaign_start{};
    // Of the game whose replay this session plays (date_shift): it knows no campaign.
    int replay_date_shift = 0;
    // Rooms and clips of the player's data that a campaign wanted to show and that are not there (campaign_story.hpp):
    // each is told once while the program runs.
    std::set<std::string> rooms_missed{};
    // The way through the running campaign, as its file has it (campaign_runs.hpp, #2103); null = nothing is noted.
    std::shared_ptr<const CampaignWay> campaign_way{};
    // The ended map with an open question that slot 10 holds (keep_end_of_map).
    std::shared_ptr<const CampaignGame> end_kept{};
    // Between two maps of a run that goes on from its file: the names of the map before, as a game that holds nothing
    // else. Null = the map before is still open (`save`).
    std::shared_ptr<const save::SaveFile> story_names{};
    // The test game of the campaign editor (#1638); null = none was started. It stays while its map begins again.
    std::shared_ptr<const EditorTest> editor_test{};
    // The desk of the campaign editor, while it is open or its test runs: what is not saved there is asked for.
    std::weak_ptr<ui::EditorDesk> editor_desk{};
    // Goes to the station a run stands at: a new map, or the ending (install_campaigns; set by run()).
    std::function<Expected<ui::Transition, std::string>(const std::shared_ptr<const campaign::Package>&,
                                                        const campaign::Run&)>
        enter_station{};
    // The scripts of mods the running game was begun with (#2801, mods/script.hpp); null = none, as in Classic and in a
    // campaign.
    std::shared_ptr<const std::vector<mods::GameScript>> mod_scripts{};
    // The pages of their windows that are filled (#2804); never in a save. Null = none was opened yet.
    std::shared_ptr<ModPages> mod_pages{};
    // Whether the goals of the campaign stand beside the map when it is seen (#2927): the window knows (PanelsBeside).
    // Null = no window, so they do not.
    std::function<bool()> goals_in_view{};
    int script_misses =
        0;  // turns behind each other that did not count because this PC could not run the script (#159)
    // The empire whose election the human accepted, -1 = none: in the original's memory only, not in a save.
    int council_winner = -1;
    // The saves written or loaded for the running game that need no look before they are written over (#580).
    std::shared_ptr<OwnFiles> own_files = std::make_shared<OwnFiles>();
    // What the page LOAD has read of the saves since the program started (save_shelf.hpp).
    std::shared_ptr<SaveHeads> save_heads{};
    // Another game starts (loaded or new): nothing of the last one goes on. Its notices still to show, its orders for
    // the council, its end, its journal and settings are gone; only the invaders' tables stay, as in the original
    // (`invader_prices`).
    void forget_game() {
        report_tab = std::make_shared<std::size_t>(0);
        own_files = std::make_shared<OwnFiles>();
        undo.reset();
        replay.reset();
        idle_colony_shown.reset();
        idle_left_out.clear();
        turn_box.reset();
        turn.reset();
        last_destination.reset();
        build_waits.clear();
        scouts.clear();
        records.reset();
        play_time.begin();
        seats.reset();
        door.reset();
        far_people.clear();
        person_numbers.clear();
        seats_elsewhere.clear();
        far_news.clear();
        net_game_id.clear();
        campaign.reset();
        mod_scripts.reset();
        mod_pages.reset();
        script_misses = 0;
        pending_landing.reset();
        pending_reports.clear();
        pending_news.clear();
        pending_summary = false;
        pending_invaders.reset();
        open_window.reset();
        loaded_windows.clear();
        data_notice.clear();
        data_missing.clear();
        lost_told.clear();
        map_owed = false;
        settlers_wait.clear();
        rules_notice = {};
        surplus_gone.clear();
        windows_held = false;
        recount_owed.reset();
        names_in.reset();
        names_unknown = false;
        council_winner = -1;
        pending_effects.clear();
        game_end.reset();
        end_scores.clear();
        sidecar.reset();
        journal.clear();
        origin.clear();
        origin_sha256.clear();
        rules_choice_pending = false;
        rules_window.reset();
        map_camera = {};
        map_light.reset();
        map_zoom = {};
        log = MessageLog{};
        notes = {};
        run = {};
        news_events.clear();
        command_count = {};
        new_ships_unread = {};
        remembered_jobs = {};
        if (program_is_remake()) {
            shown_star = -1;  // a star of another game
            // Its list of colonies and its design name (#1454); the order of the lists and the weapon filter are taste.
            colony_scroll = std::make_shared<ui::ColonyScroll>(ui::ColonyScroll{.list_sort = colony_scroll->list_sort});
            design_memory = std::make_shared<ui::DesignScreenMemory>(
                ui::DesignScreenMemory{.filter = design_memory->filter,
                                       .weapon_sort = design_memory->weapon_sort,
                                       .special_sort = design_memory->special_sort});
        }
    }
    // Two questions, and every place has to ask the right one (docs/design/modes.md). They differ when Classic loads a
    // game of the Remake. scripts/ci/check_mode_questions.py lists who may ask the second one or read the fields below.
    // 1. How does the program look and act: what one sees, hears, presses and is told. In doubt this one.
    [[nodiscard]] bool program_is_classic() const noexcept {
        return program_mode.value_or(game_mode) == save::SidecarMode::classic;
    }
    [[nodiscard]] bool program_is_remake() const noexcept { return !program_is_classic(); }
    // 2. What does this game calculate and store: its rules, its file format, its recording.
    [[nodiscard]] bool game_is_classic() const noexcept { return game_mode == save::SidecarMode::classic; }
    [[nodiscard]] bool game_is_remake() const noexcept { return !game_is_classic(); }
    // A new game is one of the program's mode, whatever was loaded before.
    void game_takes_program_mode() noexcept { game_mode = program_mode.value_or(game_mode); }

    // The mode the program runs in (the start parameter): every game starts or is loaded in it, whatever the last one
    // was. Unset in tests: `game_mode` is used as it stands. Set it, but ask program_is_...() above.
    std::optional<save::SidecarMode> program_mode{};
    // The game's mode and the trusted sidecar of the loaded save: a save without sidecar (or with a stale or broken
    // one) is Classic. Set by open_galaxy_map; a game without a save starts in the mode of the command line. Set it,
    // but ask game_is_...() above.
    save::SidecarMode game_mode = save::SidecarMode::modern;
    std::optional<save::Sidecar> sidecar{};
    // The rule options chosen in the Rules window for the game being started (sorted ids, ADR 0006); start_new_game
    // puts them into the sidecar.
    std::vector<std::string> new_game_rule_options{};
    // What the switched-on mods change in the game being started (#158, Remake only; app/mod_choice.hpp fills it).
    NewGameMods new_game_mods{};
    std::vector<std::string> new_game_mod_names{};  // of those that count, for the Rules window
    // The player's choice in the window Mods (ComfortSettings::mods) and who keeps it. Unset in tests.
    std::vector<std::string> mods{};
    std::function<void(const std::vector<std::string>&)> remember_mods{};
    // Grows with every change in the window Mods: off and on again leaves `mods` as it was, but the file may be another
    // one, and its script is allowed now.
    unsigned mods_switched = 0;
    // Where he has set a switch otherwise than a mod (#2942, ComfortSettings::rules_against_mods), and who keeps it.
    std::vector<std::string> rules_against_mods{};
    std::function<void(const std::vector<std::string>&)> remember_against_mods{};
    // Looks which mods are switched on and count, for the comparison before a network game (S51, #2878); set by
    // NetStart.
    std::function<std::vector<ListedPart>()> mods_on{};
    // Opens the window Mods; set by run() in the Remake.
    std::function<ui::Transition()> open_mods{};
    // Lays the own names of the switched-on mods over the data (#2490, app/own_names.hpp); open_assets() asks it, set
    // by run() in the Remake. `held`: a file that may have some could not be read, it is looked for again.
    std::function<void()> name_things{};
    bool names_held = false;
    bool pictures_changed = false;  // and the pictures of mods (#2945): the open screens have not heard of it yet
    // An original save was imported into the Remake format without a sidecar (#203): the Rules window is offered once
    // before the game continues (run() pushes it, open_import_rules_screen builds it); Accept stores the choice.
    bool rules_choice_pending = false;
    // Held by that window: while it stands nobody has answered, and leaving the program writes nothing (#1216).
    std::weak_ptr<void> rules_window{};
    // Language of the remake's own windows and the player's remembered rule choice per mode (#194, comfort settings
    // `language`, `last_rules_*`). `remember_rules` is called when the Rules window is accepted: it stores the choice
    // in the settings (and writes the file when there is one). Unset in tests: nothing is remembered. All three hold
    // the words of sim/remembered_rules.hpp, never a plain list of what is on: read them with remembered_choice().
    Language language = Language::english;
    bool language_chosen = false;                          // else open_assets() takes the language of the data
    DataLanguage data_language = DataLanguage::automatic;  // the player's choice for the texts of the data (#1565)
    std::optional<std::vector<std::string>> last_rules_classic{};
    std::optional<std::vector<std::string>> last_rules_remake{};
    OwnRuleSets own_rules{};  // of the Rules window of the Remake (#1686, #1687)
    int moved_settings = 0;   // the player's ComfortSettings::moved_settings (moved_settings.hpp)
    // Only while a recorded turn from before #939 is played: its news were drawn only when they were shown.
    bool news_drawn_as_shown = false;
    // One turn has a message of its own when the computer's date is 1 April, as in the original (#941). Not set: the
    // date is asked. A replay and the tests say no, so that a turn does not depend on the day it is calculated on.
    std::optional<bool> first_of_april{};
    std::function<void(bool classic, const std::vector<std::string>&)> remember_rules{};
    std::function<void(const OwnRuleSets&)> remember_own_rules{};  // the same for own_rules
    // The command journal of the game (docs/design/commands.md): "<stardate x 10> <command text>" per applied command,
    // continued from the loaded sidecar and written into every sidecar of this session.
    std::vector<std::string> journal{};
    // Where the game came from, recorded in every Remake save (docs/design/remake-save.md, META origin): new-game, or
    // original-1.31 with the SHA-256 of the imported file, or kept from a loaded Remake save. Empty = new-game.
    std::string origin{};
    std::string origin_sha256{};
    // Counts the changes of `save` (commands, turn ends): screens built from an older state refresh their view.
    std::uint64_t revision = 0;
    // Counts the views of the galaxy built from `save` (session_galaxy_view): a test holds that a turn's messages share
    // one.
    mutable std::uint64_t views_built = 0;
    // The two filters of the fleets screen, kept while the program runs.
    struct FleetFilters {
        bool support = true;
        bool combat = true;
    };
    FleetFilters fleet_filters{};
    // The star whose system a box or the leaders screen showed last (0x1919C6): LEADERS on the fleets screen opens on
    // it. The Remake keeps it per human and forgets it with the game (#571), Classic as the original for all.
    std::int16_t shown_star = -1;
    // The star the player sent ships to last, for the key that sends others there (#296); one per human.
    std::optional<std::uint16_t> last_destination{};
    // The orders of this turn that can be taken back (#302, Remake only).
    UndoHistory undo{};
    // What the game keeps to be watched again (#300, Remake only).
    ReplayRecorder replay{};
    // The player's build lists (#295, settings) with the way to store a change (set by run()), and what waits at the
    // colonies outside the original's queues: part of the game, every entry belongs to one empire.
    std::vector<BuildList> build_lists{};
    std::function<void(const std::vector<BuildList>&)> remember_build_lists{};
    std::vector<BuildWait> build_waits{};
    // The ships that explore by themselves (#301), of every human.
    std::vector<Scout> scouts{};
    // What the game notes about each person's empire at every turn end (#2416, empire_records.hpp); null = nothing yet.
    std::shared_ptr<const sim::EmpireRecords> records{};
    PlayTime play_time{};  // of this attempt at the map of a campaign, for its card (#2929)
    struct EditionCheck;
    std::unique_ptr<EditionCheck> edition_check;
    // Starts the edition check of the data folder on its own thread (warnings arrive in the log when it is done).
    void start_edition_check(const std::filesystem::path& dir);
    // Waits for the check (`wait`) or cancels it, then drops it. The destructor cancels.
    void finish_edition_check(bool wait);
    Session();
    Session(Session&&) noexcept;
    Session& operator=(Session&&) noexcept;
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;
    ~Session();
};

// Loads `options.load` with the data of `options.data_dir` and returns its galaxy map screen. Errors name the file and
// the problem (no data folder, a broken save, missing pictures).
[[nodiscard]] Expected<std::unique_ptr<ui::Screen>, std::string> open_galaxy_map(const Options& options,
                                                                                 Session& session);

// The galaxy map of `session.save` with all its button handlers (needs `session.assets`); open_galaxy_map() and
// end_turn() use it. `name` is the file name for messages.
[[nodiscard]] Expected<std::unique_ptr<ui::Screen>, std::string> build_galaxy_map(Session& session,
                                                                                  const std::string& name);

// After a turn: arms the map's start prompt with the windows the original shows before the map is usable (news, the
// scene of a finished field and the choice of the next one, offers, questions, reports, messages, the turn summary and
// the colonies without a project; docs/re/turn-reports.md section 1). Does nothing for other screens or when nothing
// waits.
void arm_research_prompt(Session& session, ui::Screen& map);
// The galaxy map shows the session's game as it is now, after a change that no order of its own made.
void refresh_map_view(Session& session, ui::Screen& map);
// Lists the data folder and says which language of its texts the player wants. Look at error() of the result.
[[nodiscard]] std::unique_ptr<content::DataFiles> open_data_files(const Session& session,
                                                                  const std::filesystem::path& dir);
// Opens the pictures and texts of `session.files`; a session whose player chose no language then speaks the data's
// (German data: German, any other: English).
void open_assets(Session& session);
// The same for a game that was just loaded: as in the original only when the save says that the reports of its turn are
// not through yet (save 0x31FC8; so it is in the automatic save, which is written before them).
void arm_loaded_reports(Session& session, ui::Screen& map);
// The first screen of a loaded game behind --order and --turns: the map as it is now, and before it the question about
// a script that is not answered yet (#159, #2801).
[[nodiscard]] Expected<std::unique_ptr<ui::Screen>, std::string> map_behind_orders(const Options& options,
                                                                                   Session& session);

// Ends the turn of the loaded game (issue #174): runs sim::run_turn with the session's rule tables on the state of
// `session.save`, writes the result back into a copy of the save and makes that the session's save (the next screen
// opened shows it). With `session.save_to` the game is also written there (save + sidecar). Logs one line per step
// that ran. Errors (a port that reports the original would not have finished, a count that does not fit, a write
// failure) name the step or field and leave `session.save` unchanged. Without a file of the player's data that the turn
// needs it does not start: the error names the file (#541).
// `hooks` are handed to run_turn (the TURN button sets the tactical play hook, turn_run.hpp).
[[nodiscard]] std::string end_turn(Session& session, const sim::TurnHooks& hooks = {});

// The scale of the map (tenths of a galaxy unit per pixel) that end_turn() gives the rules: in Classic the zoom the
// player left the map at, which decides where a monster appears (#1233); 0 = the whole galaxy, always in the Remake.
[[nodiscard]] int zoom_of_turn(const Session& session);

// Applies a player command (issue #184) to the loaded game: the sim validates it on the state of `session.save` and
// applies it, the result replaces the session's save, the command goes into the journal and `revision` counts up.
// Every command is logged (info when applied, warning with the reason when refused). A refused command, or one that
// cannot be written back, changes nothing; the error then is in CommandResult::message.
[[nodiscard]] sim::CommandResult issue_command(Session& session, const sim::Command& command);

// The end-of-game checks of the original's turn_advance, run on the state after the turn (no human left, one empire
// left, Antares, council winner; modes 0 and 1 only). Clears the per-empire "message shown" bytes as the original does.
[[nodiscard]] GameEnd check_game_end(sim::TurnState& state, const sim::TurnRules& rules);

// The council screen for the meeting the running turn waits at (TurnHooks::council_vote, turn_run.cpp): the votes it
// shows are the ones the turn counts. `reply` gets the human's vote and answer once, then the screen closes. With
// `at_once` it gets them as soon as they are settled, and the ceremony goes on after that: another computer waits.
[[nodiscard]] Expected<std::unique_ptr<ui::Screen>, std::string> open_council_screen(
    Session& session, const sim::CouncilState& meeting, const sim::CouncilRules& rules,
    std::function<void(sim::CouncilPlan)> reply, bool at_once = false);

// The screen sequence of the end of the game for `session.game_end` (for every empire in `session.end_scores`
// the clips of the ending, its score screen and the hall of fame), entering each score into the hall file. `finish` is
// what follows the last screen (the main menu in the program). Clears `session.game_end`, and `session.in_game`: the
// end of a game changes no save, also when the window is closed there (#1130). Errors name the missing data; the game
// then stays open and `session.game_end` stays, the player is told (`data_notice`), and TURN tries again (#1146).
// Whether the screen before the end of the game goes to black: its first film comes up out of black (#1676). To be
// asked before open_end_of_game.
[[nodiscard]] bool end_begins_with_fade(const Session& session);
[[nodiscard]] Expected<std::unique_ptr<ui::Screen>, std::string> open_end_of_game(
    Session& session, std::function<ui::Transition()> finish);

// The hall of fame table of the file `session.hall_file` (HALL OF FAME button of the main menu). Without a file or with
// a damaged one Classic fills the table and writes it, as the original does; the Remake makes its copy of Classic's or
// shows an empty table (hall_store.hpp). A file that another program holds: an empty table, and the player is told.
[[nodiscard]] Expected<std::unique_ptr<ui::Screen>, std::string> open_hall_of_fame(Session& session);

// The nebula pictures the movement step needs (the cells of STARBG.LBX entry 9 + 4 * kind of every nebula in
// `nebulae`; not in a save), read from the player's data. Errors name the entry. 1.31 reads the cells 4 bytes too
// early, so ships are slowed down 4 cells beside the cloud; `true_place` (fix.galaxy.nebula_mark) reads them where the
// picture starts.
[[nodiscard]] Expected<std::vector<sim::MovementNebula>, std::string> load_movement_nebulae(
    content::DataFiles& files, std::span<const save::NebulaRecord> nebulae, bool true_place = false);

// Session::data_notice as a box: a step of the main loop. Not during a fade or a film, and not over a screen that waits
// for people at other computers; the console shows the notice itself.
void show_data_notice(Session& session, ui::ScreenStack& screens);

// The sidecar the program writes next to a save of this session: program version, the game's mode, the rule set of
// `session.rules` and (kept from the loaded sidecar) the overlays and options. save_sha256 is set when writing.
// `written` is the save it belongs to, when that is not the running game itself (its name and slot differ).
// `recording` false: without the recording for the replay, which in a long game is most of the work.
[[nodiscard]] save::Sidecar make_sidecar(const Session& session, const save::SaveFile* written = nullptr,
                                         bool recording = true);
// True when the game has the option fix.invaders.tables_in_save (#223): the invaders' tables go into the save's
// settings and come back on load; a new game resets them.
[[nodiscard]] bool invader_tables_saved(const Session& session);

// Writes `save` in the format of the game's mode (#157, docs/design/remake-save.md): Classic as the original's save
// file `path` and its sidecar `<path>.openmoo2` (make_sidecar), Modern as a Remake save (settings of make_sidecar,
// origin of the session). Returns the error text (file and values), empty on success.
// That includes the refusal for a person at another computer (Session::door), whose game is not here:
[[nodiscard]] std::string saved_elsewhere_text(const Session& session);
[[nodiscard]] std::string write_game_save(const Session& session, const save::SaveFile& save,
                                          const std::filesystem::path& path);

// The Rules window for an imported original save (#203, A6): the 1.31 rules are preselected (no options); Accept
// validates the choice, puts it into the session's sidecar and remembers it, then closes the window. Needs
// session.assets and session.rules; clears session.rules_choice_pending (the choice is offered once per load).
[[nodiscard]] Expected<std::unique_ptr<ui::Screen>, std::string> open_import_rules_screen(Session& session);
// Its Accept: the choice goes into the sidecar of the running game, not into the player's remembered rules for new
// games (#241). False when an id is not valid.
bool store_import_rules(Session& session, const std::vector<std::string>& chosen);

// The file of a save slot `stem` in `dir` for the game's mode: `<stem>.GAM` (Classic) or `<stem>.omsave` (Modern).
[[nodiscard]] std::filesystem::path game_save_path(const Session& session, const std::filesystem::path& dir,
                                                   std::string_view stem);

// The colony screen of colony slot `colony` of the loaded save (`session.save`, `session.assets`); errors name the
// colony, offset and value or the missing picture. Read-only: the save is never changed.
[[nodiscard]] Expected<std::unique_ptr<ui::Screen>, std::string> open_colony_screen(Session& session,
                                                                                    std::uint16_t colony);

// The build screen (behind CHANGE, issue #193) of colony slot `colony` of the loaded save. OK sends SetBuildQueue
// through issue_command(); the hot key B commits and then runs the checked buy of buy_flow().
[[nodiscard]] Expected<std::unique_ptr<ui::Screen>, std::string> open_build_screen(Session& session,
                                                                                   std::uint16_t colony,
                                                                                   bool from_colonies_list = false);

// BUY of colony slot `colony` as the original's screens do it (docs/re/build-screen.md "Buy"): a notice box with the
// reason when the colony cannot buy, else a question box that sends the BuyProduction command on YES. Returns the box
// to push (stay when the game cannot be asked, e.g. no data is loaded; the reason is logged).
[[nodiscard]] ui::Transition buy_flow(Session& session, std::uint16_t colony);
// The same for a queue that is not ordered yet: YES orders it and buys its first item, everything else orders nothing
// (#996).
[[nodiscard]] ui::Transition buy_flow(Session& session, const sim::SetBuildQueue& queue);

// The leader rules as the screens of the running game print them (fix.ui.spy_points); the game itself uses its own.
[[nodiscard]] sim::LeaderRules shown_leader_rules(const Session& session);

// The colonies list of the loaded save for its current player (`session.save`, `session.assets`, `session.rules`);
// errors name the record, offset and value or the missing picture. Clicking a row's name opens its colony screen over
// it.
[[nodiscard]] Expected<std::unique_ptr<ui::Screen>, std::string> open_colonies_list(Session& session);

// The research box (docs/re/research-screen.md) of the viewer's empire in the loaded save, drawn over the map. Needs
// `session.save`, `session.assets` and `session.rules`; errors name the save offset or the missing picture. Choosing
// a line sends the ChooseResearch command (#184).
[[nodiscard]] Expected<std::unique_ptr<ui::Screen>, std::string> open_research_screen(Session& session);
// The options screen of a new game and the screens after it. `session.assets` must be open.
[[nodiscard]] Expected<std::unique_ptr<ui::Screen>, std::string> open_new_game_options(const Options& options,
                                                                                       Session& session);
// The same options for several humans at one computer; they choose their races one after the other (hotseat.hpp).
struct HotseatHumans;
[[nodiscard]] Expected<std::unique_ptr<ui::Screen>, std::string> open_new_game_options(
    const Options& options, Session& session, std::shared_ptr<HotseatHumans> humans);
// The main menu of the player's data (`session.files` must be open): New Game leads through the options screen and
// the race selection to a freshly generated galaxy map (docs/re/new-game.md), Continue and Load to the saves
// (game_menu.hpp); Multi Player does nothing yet.
// Opens `session.files` / `session.assets` from the data folder when they are not open. Errors name the data problem.
[[nodiscard]] Expected<std::unique_ptr<ui::Screen>, std::string> open_main_menu(const Options& options,
                                                                                Session& session);

// What the player chose after the options screen (docs/re/new-game.md): the race (0..12 premade, 13 custom), the
// ruler's name and the banner colour (0..7, 0..12 with more empires).
struct NewGameChoices {
    std::uint8_t race = 0;  // the race of the portrait and emblem (a custom race keeps the picture's race here)
    std::string ruler_name{};
    std::uint8_t banner = 0;
    // The 31 pick bytes of a custom race (the custom race screen's result); empty for a premade race.
    std::optional<std::array<std::int8_t, sim::kPickBytes>> custom_picks{};
    std::string custom_name{};   // the name typed for a custom race, may be empty; counts only with custom_picks
    bool names_unknown = false;  // the names come from such a game (Session::names_unknown), of a campaign's last map
};

// A new game: generates the galaxy of `settings` for the human's choices with the C++ generator and returns its galaxy
// map. The galaxy seed is options.seed or taken from the clock; a network game has none (new_game_draws.hpp).
[[nodiscard]] Expected<std::unique_ptr<ui::Screen>, std::string> start_new_game(const Options& options,
                                                                                Session& session,
                                                                                const sim::NewGameSettings& settings,
                                                                                const NewGameChoices& choices);
// A campaign looks at the finished game before the session takes it, and may change it; an error stops the start and
// the running game stays (campaign_game.hpp).
using PrepareCampaign = std::function<Expected<std::shared_ptr<const CampaignGame>, std::string>(save::SaveFile&)>;
// The same for several humans at one computer, the first ones of the player list; the screen that asks who plays first
// follows (docs/re/hotseat.md).
[[nodiscard]] Expected<std::unique_ptr<ui::Screen>, std::string> start_new_game(const Options& options,
                                                                                Session& session,
                                                                                const sim::NewGameSettings& settings,
                                                                                std::span<const NewGameChoices> humans,
                                                                                const PrepareCampaign& prepare = {});
// The planets list of the loaded save for its current player (same inputs as the colonies list).
[[nodiscard]] Expected<std::unique_ptr<ui::Screen>, std::string> open_planets_list(Session& session);
// The diplomacy screen (race relations) of the loaded save for its current player.
[[nodiscard]] Expected<std::unique_ptr<ui::Screen>, std::string> open_diplomacy_screen(Session& session);
// The audience scene with the empire `empire` of the loaded save's current player (the AUDIENCE mode of the diplomacy
// screen and a portrait click).
[[nodiscard]] Expected<std::unique_ptr<ui::Screen>, std::string> open_audience_screen(Session& session,
                                                                                      std::size_t empire);
// The race report of the empire `empire` of the loaded save (the REPORT mode of the diplomacy screen and a portrait
// click).
[[nodiscard]] Expected<std::unique_ptr<ui::Screen>, std::string> open_report_screen(Session& session,
                                                                                    std::size_t empire);
// The information screen of the loaded save for its current player (the INFO button of the map); `page` 0..4 opens that
// page, -1 the one of the last opening or of the save. Read-only.
[[nodiscard]] Expected<std::unique_ptr<ui::Screen>, std::string> open_info_screen(Session& session, int page = -1);
// Whether the lists of leaders show a hero nobody has found yet: Classic does, as the original (#595).
[[nodiscard]] save::WaitingHeroes waiting_heroes(const Session& session);
// The leaders screen of the loaded save for its current player (colony leaders and ship officers).
[[nodiscard]] Expected<std::unique_ptr<ui::Screen>, std::string> open_leaders_screen(
    Session& session, std::optional<std::int16_t> star = std::nullopt);
// The fleets screen of the loaded save for its current player.
[[nodiscard]] Expected<std::unique_ptr<ui::Screen>, std::string> open_fleets_screen(Session& session);
// The tactical combat screen of the battle set-up file `options.tactical` (docs/re/tactical-combat-screen.md);
// opens `session.files` / `session.assets` from the data folder when they are not open. Read-only.
[[nodiscard]] Expected<std::unique_ptr<ui::Screen>, std::string> open_tactical_screen(const Options& options,
                                                                                      Session& session);
// The ship design screen for the current player, opened on design slot `slot` (0..4; ship_design_flow.cpp). BUILD
// stores the design with a command and calls `stored`; with Tactical Combat off the screen has no BUILD.
[[nodiscard]] Expected<std::unique_ptr<ui::Screen>, std::string> open_ship_design_screen(
    Session& session, int slot = 0, std::function<void()> stored = {});
// The same screen for a ship of the player to refit: BUILD hands the design to `chosen`.
[[nodiscard]] Expected<std::unique_ptr<ui::Screen>, std::string> open_refit_design_screen(
    Session& session, std::uint16_t ship, ui::BuildScreen::DesignChosen chosen);

// Puts the player's settings into the session, at the start and after every change of them: the one place, so that the
// test that no setting changes a game (tests/app/same_game_test.cpp) sees a new one by itself. `effective`: those in
// force (effective_comfort_settings). The language, the folders and the devices are set by run().
void apply_settings(Session& session, const ComfortSettings& effective);
// What the Rules window before a new game of this mode starts with: the last choice, else the recommended ones.
[[nodiscard]] std::vector<std::string> remembered_rules(const Session& session, sim::RuleMode mode);
// The same with the recommended ones that an own choice does not know yet (#1027).
[[nodiscard]] sim::RememberedRules remembered_choice(const Session& session, sim::RuleMode mode);
// Keeps the player's own sets of an accepted Rules window, for RulesScreen::offer_own_sets.
[[nodiscard]] std::function<void(const OwnRuleSets&)> keep_own_rules(Session& session);

// Loader of video clips from the data folder: reads the file `NAME.LBX` (any letter case) whole and opens it as a clip
// that plays its sound into `sink`. A clip that is not there or not a supported Smacker file is an error naming it.
// `files` and `sink` must outlive the loader and every player it made.
[[nodiscard]] ui::VideoLoader make_video_loader(content::DataFiles& files, audio::AudioSink& sink);
// The same for the logos before the intro: an entry of `NAME.LBX` with its frames.
[[nodiscard]] ui::LogoLoader make_logo_loader(content::DataFiles& files);

// Whether the first main menu of the run begins with its opening (docs/re/new-game.md).
[[nodiscard]] bool plays_menu_opening(const Options& options) noexcept;

// The start-up screen: the logos and clips of the player's data in the original's order, or null when the data folder
// has none of them (nothing to play, no error) or `options.skip_intro` is set.
[[nodiscard]] std::unique_ptr<ui::Screen> open_startup_videos(const Options& options, content::DataFiles& files,
                                                              audio::AudioSink& sink, ui::VideoFit fit,
                                                              ui::VideoPace pace = {});

// How films are shown with these options and settings: as large as the window allows only in the Remake (#520).
[[nodiscard]] ui::VideoFit video_fit(const Options& options, const ComfortSettings& settings) noexcept;
// Their fades: as fast as those between the screens; in the Remake a key or click ends a film without one.
[[nodiscard]] ui::VideoPace video_pace(const Session& session, const ComfortSettings& settings) noexcept;

// Whether a loop of the program waits a moment after a picture: without a window, or when the player has switched the
// wait for the screen off and no number of frames is asked for. A whole core would only draw else (#1855).
[[nodiscard]] constexpr bool loop_rests(bool headless, bool vsync, std::int64_t frame_limit) noexcept {
    return headless || (!vsync && frame_limit == 0);
}

// Whether a round of the main loop needs no new picture.
struct RoundLook {
    bool beside = false;  // the window shows the last picture by itself
    bool new_tick = false;
    bool new_input = false;
    bool same_screen = false;
    bool same_place = false;
    bool shows_nothing = false;   // ui::Screen::shows_nothing of the top screen, after another one was drawn
    bool wanted_as_file = false;  // a test run writes this round's picture
};
// Between two ticks, without an input, every screen looks as it did; and a screen that has nothing to show leaves the
// picture before it, also without a window.
[[nodiscard]] constexpr bool picture_stays(const RoundLook& look) noexcept {
    const bool as_before = look.beside && !look.new_tick && !look.new_input && look.same_screen && look.same_place;
    return look.shows_nothing || (as_before && !look.wanted_as_file);
}

// Runs the program: parses nothing, expects valid options. Returns the process exit code (0 ok, 1 runtime error).
int run(const Options& options);
// Whether a window of the program has shown a picture, and the error run() ended with before that (#1093).
[[nodiscard]] bool picture_shown() noexcept;
[[nodiscard]] std::string start_failure();
// Whether that error came from what the command line asked for (--load, --tactical, --campaign and their screens): a
// new installation would not help (#1400).
[[nodiscard]] bool start_failed_by_options() noexcept;
// Both begin anew with every start (#1093): the window of the import is no picture of the game, and neither is the game
// that ran before another copy of the data was chosen.
void begin_start() noexcept;
void note_picture_shown(bool worked_out = true) noexcept;
// How many pictures the main loop has worked out since begin_start() (#1852).
[[nodiscard]] std::int64_t pictures_worked_out() noexcept;
// How many pictures with the original's clock at the pointer have gone to the window since then (#2477).
[[nodiscard]] std::int64_t clocks_shown() noexcept;
// The pointer number of the last one that was laid over a picture for a wait: 7 to 10, of a battle 15 to 18; 0 = none.
[[nodiscard]] int clock_picture() noexcept;
// Of the game's own pointer: the dot of that picture which stays at the mouse in every size (Screen::pointer_hot).
[[nodiscard]] std::int32_t clock_hot() noexcept;
// How often the sign that a turn is being worked out has come since then (#2121).
[[nodiscard]] std::int64_t busy_signs_shown() noexcept;
// How often the system's own waiting pointer has come with it, and how often it has gone again (#2506).
[[nodiscard]] std::int64_t wait_pointers_shown() noexcept;
[[nodiscard]] std::int64_t wait_pointers_ended() noexcept;
void note_start_failure(const std::string& text, bool by_options = false);

// Entry point used by main(): parse, handle --help/--version, set up logging and crash handling, run. Exit codes: 0
// ok, 1 runtime error, 2 invalid command line.
int main_entry(std::span<const std::string_view> args, const StartBoxHost& host = {});
// Whether the console shows log lines with errors; if not, run() prints each error the user must see to stderr itself.
void set_console_shows_errors(bool shown) noexcept;

}  // namespace openmoo2::app
