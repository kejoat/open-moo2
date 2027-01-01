// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A single-player campaign as its author wrote it (docs/design/campaign.md, issue #620; Remake only): the model of
// campaign.json, its strict reader with all checks, and the rules of a map made from it for the simulation.
//
// The files come from strangers: every size is limited, every mistake is a sentence with file, line, station and value,
// and nothing in them can crash the program. What the format knows but this version cannot play yet (pictures and
// films of the author, some conditions and effects) is refused with a sentence of its own.
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/campaign/condition.hpp"
#include "openmoo2/campaign/fault.hpp"
#include "openmoo2/campaign/guide.hpp"
#include "openmoo2/campaign/start.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/core/json.hpp"
#include "openmoo2/sim/mission.hpp"

namespace openmoo2::campaign {

inline constexpr std::string_view kFormatName = "openmoo2-campaign";
inline constexpr int kFormatMajor = 1;
inline constexpr int kFormatMinor = 0;

// Limits of design section 13.
inline constexpr std::size_t kMaxStations = 200, kMaxVariables = 256, kMaxLinks = 16, kMaxGoals = 12, kMaxFailures = 12,
                             kMaxTriggers = 200, kMaxPlaces = 64, kMaxEffects = 64, kMaxParts = 16,
                             kMaxConditions = 1000, kMaxPages = 10, kMaxEpilogue = 30, kMaxEmpires = 13,
                             kMaxDesigns = 40, kMaxGroups = 64, kMaxSteps = 100, kFewestForkOptions = 2,
                             kMostForkOptions = 6, kMaxScenes = 200, kMaxTalk = 40, kMaxAnswers = 6;
inline constexpr std::size_t kMaxAnswerEffects = 2000;           // of all answers that one map shows
inline constexpr std::size_t kMaxAllAnswerEffects = 50'000;      // of all maps and sequences, each counts what it shows
inline constexpr std::size_t kMaxAllAnswerConditions = 100'000;  // the same for the conditions of answers
inline constexpr std::size_t kMaxIdLength = 40, kMaxKeyLength = 120;
inline constexpr std::int64_t kMaxNumber = 1'000'000'000;
inline constexpr std::size_t kMaxTextFile = std::size_t{1024} * 1024;  // campaign.json and each file of texts
inline constexpr std::size_t kMaxProblems = 50;                        // so many mistakes and so many warnings are told

// ---- the model; `line` = the line in campaign.json ----

// An effect with the author's ids; the kinds are the orders of the simulation.
// Who sends a raid (#2928): these two stand in "who" of "create_ships", and no empire can have them as its id.
inline constexpr std::string_view kInvaders = "invaders", kMonsters = "monsters";

struct Effect {
    sim::CampaignOrderKind kind = sim::CampaignOrderKind::message;
    std::string who{}, whom{}, place{};
    std::string ref{};     // the variable, the goal, the ship group or the scene
    std::string design{};  // create_ships
    std::string text{};    // the text key, or the name of the result
    int number = -1;       // technology, building or leader
    int orbit = -1;        // place of the planet at the star, 0..4 from the inside
    int size = -1;         // change_planet: 0..4, -1 = as it is
    Number amount{};
    bool hold = false;
    sim::GoalState state = sim::GoalState::reached;
    sim::TreatyKind treaty = sim::TreatyKind::none;
    std::uint32_t line = 0;
};

struct Variable {
    std::string id{};
    bool counter = false;  // else a flag
    std::int64_t min = 0, max = 1, start = 0;
    std::string show{};  // of a counter the player sees (#2927): the text with its name; empty = he does not see it
    bool bar = false;    // and a bar beside the number, full at `max`
    std::uint32_t line = 0;
};
struct Goal {
    std::string id{};
    bool required = true;
    bool hidden = false;
    std::string text{};                // empty: the game writes the sentence (sentences.hpp)
    std::vector<Condition> only_if{};  // decided at the start: not true = the goal is not there
    Condition when{};
    Number hold_turns = same_number(1);
    Number until_turn{};
    Number points{};
    std::vector<Effect> then{};
    std::uint32_t line = 0;
};
struct Failure {
    std::string id{};
    std::string text{};
    std::vector<Condition> only_if{};
    Condition when{};
    Number hold_turns = same_number(1);
    std::uint32_t line = 0;
};
struct Trigger {
    std::string id{};
    std::vector<Condition> only_if{};
    Condition when{};
    Number repeat_every{};
    std::vector<Effect> then{};
    std::uint32_t line = 0;
};
// The first link whose `on` fits the result and whose `when` is true is taken; an empty `on` fits everything but a
// defeat. `when` asks for the answers at the start and for the story so far: flags, counters, the difficulty.
struct Link {
    std::string on{};
    std::vector<Condition> when{};
    std::string to{};
    std::uint32_t line = 0;
};
// A page of a briefing or an epilogue; `when` as for a link.
struct Page {
    std::string text{};  // text key
    std::vector<Condition> when{};
    std::uint32_t line = 0;
};

// A line on the page after a map (`on` as for a link, `when` as for a page) or on the card at the end (#2929).
struct CardLine {
    std::string on{};    // only on the page after a map
    std::string text{};  // text key
    std::vector<Condition> when{};
    std::uint32_t line = 0;
};
// A rank on the card: from so many points on, after the per cent of the level.
struct Rank {
    std::int64_t points = 0;
    std::string name{};  // text key
    std::uint32_t line = 0;
};
inline constexpr std::size_t kMostRanks = 5, kMostCardLines = 10;

// ---- somebody speaks (#1937) ----

// Where: a room of the game, a leader's portrait in a box, or the usual box.
enum class RoomKind : std::uint8_t { box, audience, news, invaders, council, leader };
struct Room {
    RoomKind kind = RoomKind::box;
    int race = -1;    // audience: whose room; council: whose delegate speaks, -1 = the hall alone
    int leader = -1;  // leader
    friend bool operator==(const Room&, const Room&) = default;
};
// Who: nobody, an empire of the map, a leader, or somebody with a name of the author's. At most one of them.
struct Speaker {
    std::string empire{};
    int leader = -1;
    std::string name{};  // text key
    friend bool operator==(const Speaker&, const Speaker&) = default;
};
// One line of a talk; `when` as for a page.
struct TalkLine {
    Speaker by{};
    std::string text{};  // text key
    std::vector<Condition> when{};
    std::uint32_t line = 0;
};
// What the player can say at the end of a talk (#2101). On a map it is an order of his, carried out at once; `then` has
// everything an event has. Between two maps only flags and counters change, and `needs` asks only for the story.
struct SceneAnswer {
    std::string id{};
    std::string text{};              // text key
    std::vector<Condition> needs{};  // none or one; not true = the answer is shown and cannot be given
    std::string needs_text{};        // text key, may be empty
    std::vector<TalkLine> reply{};
    std::vector<Effect> then{};
    bool again = false;  // behind the reply the question comes back without this answer
    std::string to{};    // the scene the talk goes on with; it stands later in the list, so every talk ends
    std::uint32_t line = 0;
};
// A talk. An event of a map (the effect "scene"), a step of a sequence or a briefing shows it. Without answers it is
// only listened to.
struct Scene {
    std::string id{};
    Room room{};
    std::vector<TalkLine> talk{};
    std::vector<SceneAnswer> answers{};
    std::uint32_t line = 0;
};
// The clips of the player's data a step can show, by our own names.
inline constexpr std::array<std::string_view, 10> kClipNames{
    "intro",           "victory",       "council_victory", "invaders_beaten",  "defeat",
    "invaders_attack", "invaders_home", "colony_devoured", "planet_destroyed", "guardian_beaten"};
// A step of a sequence: a text in the usual box, somebody who speaks in a room, a clip with a text behind it, or a
// scene of the list.
enum class StepKind : std::uint8_t { text, room, clip, scene };
struct Step {
    StepKind kind = StepKind::text;
    std::string text{};  // text key; may be empty for a clip, and is for a scene
    std::vector<Condition> when{};
    Room room{};          // StepKind::room
    Speaker by{};         // StepKind::room; never an empire: no map is there
    int clip = -1;        // StepKind::clip, place in kClipNames
    std::string scene{};  // StepKind::scene
    std::uint32_t line = 0;
};
// Race, banner and personality of a computer player: -1 = drawn from the seed. The human's are in Campaign.
struct Empire {
    std::string id{};
    bool human = false;
    int race = -1;
    int instead = -1;  // its race when the player has taken the first one
    int banner = -1;
    int personality = -1;
    std::string ruler{};                // text key; empty = one of the race's names from the player's data
    std::vector<int> knows{}, lacks{};  // technologies it has or has not at the start of the map (#2502)
    std::uint32_t line = 0;
};
// What research may do, for every empire (#2502): what the author does not say is as in every game. A map says it for
// itself, else it goes by the campaign, each member alone (research_on).
struct ResearchLimits {
    std::optional<bool> endless{};             // whether the levels behind the last field of a branch are there
    std::optional<Number> max_cost{};          // research points; what costs more is locked
    std::optional<std::vector<int>> locked{};  // technologies nobody can get until "allow" frees them
    std::uint32_t line = 0;
};
// A ship the orders of the map may create. `parts.name` stays empty here: the name is a text of the campaign.
struct Design {
    std::string id{};
    std::string name{};  // text key; empty = the game's own name of the class
    sim::CampaignDesign parts{};
    std::uint32_t line = 0;
};
struct Place {
    std::string id{};
    int star = -1;
    std::string name{};  // text key, may be empty
    std::uint32_t line = 0;
};

// What comes along into a map out of the bag of the run (bag.hpp, #2488). What is not named stays in the bag. The parts
// stand outside of Bring: inside, clang and gcc do not know their default values yet where std::optional asks for them.
struct BringMoney {
    int percent = 100;                     // of what is in the bag
    Number max = same_number(kMaxNumber);  // at most so much
    Number at_least{};                     // and at least so much, also out of an empty bag
};
struct BringTechnologies {
    std::optional<Number> max_cost{};  // up to so many research points; none = all
    bool progress = true;  // the finished fields and the endless levels, too (S192); else research begins anew
};
struct BringLeaders {
    std::optional<Number> choose{};  // so many; none = all who find a place
};
// So many ships may come along at most (the whole table of the original), and so many wait for a later map: far above
// any real campaign, so that a save and the file of a run always have room for them.
inline constexpr int kShipLimit = 500, kMostWaiting = 1000;
struct BringShips {
    Number choose = same_number(kShipLimit);
    int max_hull = 5;
    Number at_least{};
    std::string reserve{}, group{};
    std::uint32_t reserve_line = 0;  // in the file, for the check
};
struct Bring {
    std::optional<BringMoney> money{};
    std::optional<BringTechnologies> technologies{};
    std::optional<BringLeaders> leaders{};
    std::optional<BringShips> ships{};
    bool designs = false;
    std::uint32_t line = 0;
    [[nodiscard]] bool nothing() const noexcept { return !money && !technologies && !leaders && !ships && !designs; }
};

inline constexpr int kOthersAsChosen = -1;

// The stardate x 10 with which the rules count, and what a map can show instead: 1000.0 to 9000.0.
inline constexpr int kUsualDate = 35000, kFirstDate = 10000, kLastDate = 90000;

// A map from the galaxy generator with what is to be done on it.
struct Map {
    std::optional<std::uint32_t> seed{};  // none = another galaxy in every run
    int size = 0;                         // 0 small .. 3 huge
    int age = 1;                          // 0 mineral rich, 1 average, 2 organic rich
    int tech_level = 1;                   // 0 pre-warp, 1 average, 2 advanced
    std::string fingerprint{};            // of the galaxy the author saw (has_fingerprint), may be empty
    bool tactical_combat = true;
    bool random_events = true;
    bool invaders = true;
    std::array<bool, kStartOptions> as_chosen{};  // the values the player's answers give
    std::vector<Empire> empires{};                // the human is one of them
    int others = 0;  // nameless empires up to this number in all; kOthersAsChosen = up to the chosen number
    std::vector<Place> places{};
    std::vector<Design> designs{};
    ResearchLimits research{};            // done first of all
    std::vector<int> reserved_leaders{};  // for the story on this map
    Bring bring{};                        // carried out before at_start
    std::vector<Effect> at_start{};
    std::vector<Page> briefing{};
    std::string first_scene{};  // told before the briefing; empty = none
    std::uint32_t first_scene_line = 0;
    std::optional<bool> play_on{};  // as Campaign::play_on, for this map alone; none = as the campaign says
    int date = kUsualDate;          // the stardate x 10 its start shows; only shown, the rules know nothing of it
    std::vector<Goal> goals{};
    std::vector<std::string> left_out_goals{};  // those that the answers at the start took away (settled())
    std::vector<Failure> failures{};
    std::vector<Trigger> triggers{};
    Guide guide{};  // empty = none
    // Every effect of an answer in a scene of this map (fill_answer_effects), beside those above.
    std::vector<Effect> answer_effects{};
    bool usual_victory_wins = false;
    Number gold_turns{}, silver_turns{};   // 0 = no such medal
    std::vector<CardLine> result_lines{};  // on the page after the map
};
struct Ending {
    bool victory = true;
    Number points{};
    std::vector<Page> epilogue{};
    std::vector<CardLine> card_lines{};
};
// Something is told between two maps; then flags and counters change, then the links are looked at.
struct Sequence {
    std::vector<Step> steps{};
    std::vector<Effect> then{};  // set_flag and add only
};
// One way of a fork. One whose `needs` is not true is shown and cannot be taken; `needs_text` says why.
struct ForkOption {
    std::string id{};
    std::string text{};              // text key
    std::vector<Condition> needs{};  // as for a link
    std::string needs_text{};        // text key, may be empty
    std::vector<Effect> then{};      // set_flag and add only
    std::string to{};
    std::uint32_t line = 0;
};
// The player decides how the story goes on ("choice" in the file; Choices are the answers at the start).
struct Fork {
    std::string text{};  // text key, may be empty
    std::vector<ForkOption> options{};
};
// What a new kind costs belongs into the table of design section 13, and into scenes_of().
enum class StationKind : std::uint8_t { map, ending, sequence, fork };
struct Station {
    std::string id{};
    StationKind kind = StationKind::map;
    std::string title{};  // text key
    Map map{};            // StationKind::map
    Ending ending{};      // StationKind::ending
    Sequence sequence{};  // StationKind::sequence
    Fork fork{};          // StationKind::fork
    // The ways on from a map or a sequence, in the order they are looked at. Those of a fork are its options (ways_of).
    std::vector<Link> links{};
    std::uint32_t line = 0;
};

struct Author {
    std::string name{};
    std::string role{};
};

// When the player may save: never = the campaign leaves no trace (no save, no score), as the tutorial (S78).
enum class Saving : std::uint8_t { any_time, never };

struct Campaign {
    std::string id{}, version{}, licence{};
    std::string title{}, summary{};  // text keys
    std::vector<Author> authors{};
    std::vector<std::string> languages{};
    std::string default_language{};
    std::string start{};
    std::uint32_t start_line = 0;
    std::vector<Link> start_ways{};  // looked at before `start`: the first whose condition is true
    StartRules open{};               // what is asked at the start
    bool unsettled = false;          // something waits for the answers: settled() makes the campaign that is played
    // Set by settled(): the number of empires is or can be drawn by lot, so the usual log does not name it (#2637).
    bool secret_players = false;
    Saving saving = Saving::any_time;
    // Never in a file: its author tries it in the editor. Nothing is kept, but he sees medals, points and the card.
    bool tried_out = false;
    bool play_on = true;        // whether the player may stay on a map he has won, as long as a goal is open (#2444)
    std::vector<Rank> ranks{};  // rising; none = those of the program (card.hpp)
    int race = 0;               // of an own race the one of its picture
    std::optional<RacePicks> own_picks{};  // the player's own race; only after settled()
    int banner = 0;
    bool ask_ruler = false;
    // The first map begins with the screens of a new game, set as the campaign says; a guide explains them. The banner
    // the player takes there counts.
    bool new_game_screens = false;
    std::string ruler{};  // text key; empty and not asked = a name of the race from the player's data
    std::array<int, kLevels> game_levels{1, 2, 3};
    bool level_changes = true;                // between two maps
    std::vector<std::string> rule_options{};  // the preset as it is today; for a map: options_for()
    bool recommended_rules = true;            // the preset of the file, else "none"
    std::vector<std::string> options_on{};    // what the file names itself on top of the preset
    std::vector<std::string> options_off{};   // and what it takes away
    std::vector<Variable> variables{};
    std::string script{};       // the file of the script, "" = none (script.hpp)
    ResearchLimits research{};  // for every map that does not say otherwise
    std::vector<Scene> scenes{};
    std::vector<Station> stations{};

    [[nodiscard]] const Station* station(std::string_view id) const noexcept;
    [[nodiscard]] const Scene* scene(std::string_view id) const noexcept;
};

// Where the story can go on from a station, whatever its kind: the links, or the options of a fork; not one that the
// answers at the start have closed for good (settled()).
struct Way {
    std::string_view to{};
    std::uint32_t line = 0;
    const std::vector<Condition>* when = nullptr;  // never null in what ways_of() gives
};
[[nodiscard]] std::vector<Way> ways_of(const Station& station);
// The first maps that can come when the story stands at `from`, in the order of the ways: `from` itself when it is a
// map, else those behind the sequences and forks. A way that is closed by what is `known` is not followed.
[[nodiscard]] std::vector<const Station*> first_maps(const Campaign& campaign, std::string_view from,
                                                     const KnownAnswers& known = {});

// ---- reading ----

// One mistake (or a warning) in the files.
struct Problem {
    bool warning = false;
    std::string file{};
    std::uint32_t line = 0;  // 0 = the whole file
    std::string station{};
    std::string text{};
    std::string text_de{};
    // The same for a program: what an author can cause in the editor, and the values of the sentence.
    Fault fault = Fault::none;
    std::vector<std::string> values{};
    // "campaign.json, line 12, station first: ..."
    [[nodiscard]] std::string sentence(bool german = false) const;
};
// One of the numbered mistakes with its sentence in both languages (fault_words.hpp).
[[nodiscard]] Problem numbered(Fault fault, std::vector<std::string> values, std::string file, std::uint32_t line = 0,
                               std::string station = {}, bool warning = false);
struct ReadResult {
    std::optional<Campaign> campaign{};  // empty when there is a mistake
    std::vector<Problem> problems{};
};
// Where the files come from. A run that was saved began under the checks of an older program: what only the author can
// put right, and the game can play on with, is a mistake for the author and a warning for a save (#1410). A check that
// is added later follows this rule (docs/design/campaign.md, "Checks and saved games").
enum class FilesFrom : std::uint8_t { author, save };

// Reads and checks campaign.json. The texts are checked separately (texts.hpp).
[[nodiscard]] ReadResult read_campaign(std::string_view json, std::string_view file = "campaign.json",
                                       FilesFrom from = FilesFrom::author);

// Whether the text can be the id of a station, an empire, a goal ...
[[nodiscard]] bool is_id(std::string_view text) noexcept;

// The numbers of "format_version"; nullopt when it is not there or not like "1.0".
struct FormatVersion {
    int major = 0, minor = 0;
};
[[nodiscard]] std::optional<FormatVersion> format_version(const JsonValue& file);

// Whether something comes along into one of its maps: only then its run has a bag. A campaign without it is played and
// saved as before there was one.
[[nodiscard]] bool fills_bag(const Campaign& campaign) noexcept;

// The scenes that the station shows, by its steps, its briefing or the effects of its map, and those a talk goes on
// with: places in Campaign::scenes, each once.
[[nodiscard]] std::vector<std::size_t> scenes_of(const Campaign& campaign, const Station& station);
[[nodiscard]] std::vector<std::size_t> scenes_on(const Campaign& campaign, const Map& map);

// Fills Map::answer_effects; the reader does it once everything is read. What is too much is left out.
struct TooManyEffects {
    std::vector<std::size_t> maps{};        // stations (by index) with more than kMaxAnswerEffects
    std::optional<std::size_t> together{};  // the first station with which all have more than kMaxAllAnswerEffects
};
[[nodiscard]] TooManyEffects fill_answer_effects(Campaign& campaign);
// The conditions of all answers, each group and each of its parts; an answer counts for every map and every sequence
// that shows its scene. They are looked through once for each of these stations.
struct AnswerConditions {
    std::size_t together = 0;
    std::optional<std::size_t> over{};  // the first station with which there are more than kMaxAllAnswerConditions
};
[[nodiscard]] AnswerConditions answer_conditions(const Campaign& campaign);

// All text keys the campaign uses, each once, with the line of the first use.
struct TextUse {
    std::string key{};
    std::uint32_t line = 0;
    std::string station{};
};
[[nodiscard]] std::vector<TextUse> used_texts(const Campaign& campaign);

// ---- for the simulation ----

// Number of an empire in the game: the human is 0, the others follow in the order of the file; -1 = no such id.
[[nodiscard]] int empire_number(const Map& map, std::string_view id) noexcept;
[[nodiscard]] int place_star(const Map& map, std::string_view id) noexcept;
// The ship groups of the map in the order in which the file creates them; a group's number is its place here.
[[nodiscard]] std::vector<std::string> ship_groups(const Map& map);
// The first effect that makes the group, null = none does.
[[nodiscard]] const Effect* group_maker(const Map& map, std::string_view group) noexcept;
// The rules of a map with all ids and levels resolved. The names of the designs are left to the caller (texts).
[[nodiscard]] sim::Mission make_mission(const Campaign& campaign, const Map& map, Level level);
// A condition with its ids and level resolved, as make_mission does it (the guide asks between two turns).
[[nodiscard]] sim::MissionCondition resolve_condition(const Campaign& campaign, const Map& map, Level level,
                                                      const Condition& condition);
// The places that lie outside a galaxy of so many stars, as one sentence; empty = all fit.
[[nodiscard]] std::string check_places(const Map& map, int stars, bool german = false);
// The rule options of a map. One with a fixed seed is the galaxy its author saw: "recommended" then has the repairs of
// the galaxy generator that format 1.0 names, not those that a later program recommends (#1029).
[[nodiscard]] std::vector<std::string> options_for(const Campaign& campaign, const Map& map);
// Those repairs. A new one is no part of them: a map that wants it names it in "options".
[[nodiscard]] std::span<const std::string_view> generator_repairs() noexcept;
// Whether the option changes what the generator makes from a seed.
[[nodiscard]] bool changes_galaxy(std::string_view option);
// The fingerprint of a galaxy: "2-" and SHA-256 over the stars (place, class, size, wormhole, nebula) and their
// planets. The first kind, before 2026-12-25, has no "2-" and says nothing about wormholes and nebulae. The one with
// "3-" leaves out the home planets, which follow the races, so it is the same for every race that fits (#994).
enum class FingerprintKind : std::uint8_t { first, second, without_homes };
[[nodiscard]] std::string map_fingerprint(const sim::TurnState& game, FingerprintKind kind = FingerprintKind::second);
// Whether the galaxy is the one of a fingerprint in a file, of either kind.
[[nodiscard]] bool has_fingerprint(const sim::TurnState& game, std::string_view fingerprint);
[[nodiscard]] bool is_fingerprint(std::string_view text) noexcept;
[[nodiscard]] FingerprintKind fingerprint_kind(std::string_view text) noexcept;

}  // namespace openmoo2::campaign
