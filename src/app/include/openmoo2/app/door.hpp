// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// One door for every change of a running game (network play step 2, #1722, docs/design/one-door.md). It has two forms.
// *Here*: the session holds the game and changes it itself, as always (Session::door is null). *Far*: the session of a
// person at another computer holds only his copy (save/player_copy.hpp, by his own numbers); what he wants goes as a
// message to the computer that decides, and the answer brings his new copy. The screens do not know which form it is:
// issue_command(), the marks of the screens, taking back, the talk with an empire, sitting down and the end of his turn
// ask Session::door.
//
// Nothing here knows a network. A `Line` carries one request and brings its answer; the only one so far is a call
// inside one program (tests). Requests and answers hold numbers, orders as text and names of the game, and nothing that
// points into the memory of the other side. The one sentence, why an order was refused, is for the log.
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "openmoo2/app/app.hpp"
#include "openmoo2/app/turn_reports.hpp"
#include "openmoo2/core/data_language.hpp"
#include "openmoo2/save/person_numbers.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/sim/audience_view.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/turn.hpp"

namespace openmoo2::app {

struct BattleQuestion;  // battle_questions.hpp

// ---- what a person's program asks ----

// What the screens note in a game without an order (settings_effects.cpp, turn_reports.cpp, home_star.cpp).
struct ScreenMark {
    enum class Kind : std::uint8_t {
        star_opened,        // number = star: the colony of his that opens there is noted
        colony_opened,      // number = colony
        colonists_back,     // number = colony, value = the first colonist in hand
        colony_calculated,  // number = colony
        notice_read,        // number = colony
        info_graphs,        // value = a bit for each graph
        info_page,          // value
        summary_shown,
        home_star,  // name = the new name of the star of his capital
    };
    Kind kind = Kind::summary_shown;
    std::uint16_t number = 0;
    std::uint8_t value = 0;
    std::string name{};
    friend bool operator==(const ScreenMark&, const ScreenMark&) = default;
};

// What belongs to him and not to the game, as the lines of a save: it stays with his program while he plays, and goes
// into the save of the computer that decides at the end of his turn.
struct OwnLines {
    std::vector<std::string> log{}, notes{}, waits{}, scouts{};
    friend bool operator==(const OwnLines&, const OwnLines&) = default;
};

// The turn somebody means who wants to sit down. Over a line he names it by the last word he has (TurnWord): the
// request can be so long on its way that another one has begun, whose windows he has not read.
struct TurnMeant {
    std::uint32_t game = 0, stardate = 0;
};

struct Request {
    using Sit = TurnMeant;  // he sits down for this turn, or comes back to it
    struct Order {          // the text form of an order (sim::to_text), with his numbers
        std::string text{};
    };
    struct Preview {  // what the answer to an order would be; nothing changes
        std::string text{};
    };
    struct Talk {  // what the talk with an empire offers
        std::uint8_t other = 0;
    };
    struct Mark {
        ScreenMark mark{};
    };
    struct Back {  // the game as it was after request number `to`
        std::uint32_t to = 0;
    };
    struct Keep {  // his own lines, so that they are there when his program ends in the middle of his turn
        OwnLines own{};
    };
    struct Done {  // his turn is over
        OwnLines own{};
    };
    std::uint32_t number = 0;  // counts up from 1; the same one again gets the same answer and changes nothing
    std::variant<Sit, Order, Preview, Talk, Mark, Back, Keep, Done> what{};
};

// ---- what the computer that decides answers ----

// What waits for him when he sits down.
struct SeatNews {
    bool first_look = false;    // of this turn
    bool reports_open = false;  // the reports of the turn were not through when he sat down
    TurnNews news{};
    std::vector<std::string> reports{};  // is_lost_planet_box(): numbers and names, worded where he sits
    Session::NewShipsCount new_ships{};
};

// The part of the talk's view that his copy cannot make: it weighs the thoughts of the other side.
struct TalkOffer {
    bool talks = true, dislikes = false;
    std::uint8_t refusal_message = 0;
    std::size_t entry_count = sim::kAudienceEntries;
    std::array<std::uint8_t, sim::kAudienceEntries> messages{};
    std::array<bool, sim::kAudienceEntries> enabled{};
    std::array<bool, 5> treaty_enabled{}, break_enabled{};
    sim::AudienceOffers offers{};
    // The empire has asked him for a technology: what he may choose for it, best first. The list alone: the price it
    // has in mind and what the others know stay here (#2292).
    std::vector<std::uint16_t> request_techs{};
    friend bool operator==(const TalkOffer&, const TalkOffer&) = default;
};

struct Answer {
    enum class Code : std::uint8_t {
        ok,
        refused,         // an order: `result` has the reason
        not_now,         // he does not sit at the game
        not_understood,  // no such order, empire or state
        out_of_step,     // the number does not follow the last one here: this computer was started anew, or he counts
                         // wrongly; he has to sit down with number 1
    };
    std::uint32_t number = 0;
    Code code = Code::ok;
    sim::CommandResult result{};       // Order, Preview; without anything that tells the state of the luck
    bool drew = false;                 // the order drew: it cannot be taken back
    bool all_done = false;             // Done: he was the last one
    std::vector<std::uint8_t> copy{};  // his new copy as a Remake save; empty = nothing has changed
    std::optional<SeatNews> news{};    // Sit
    bool first_time = false;  // Sit: this computer has not seen him since it was started. What his program remembers by
                              // numbers may be of a later state of the game: his lines come with the copy
    std::optional<TalkOffer> talk{};
};

// One request there, its answer back; nullopt = no answer came (the line broke), and the same request may be sent
// again.
using Line = std::function<std::optional<Answer>(const Request&)>;

// A question of the turn (battle_questions.hpp) for a person at another computer: its numbers are his, and `copy` is
// what he may know at this moment, for the window. Two numbers come back.
struct TurnQuestion {
    std::shared_ptr<const BattleQuestion> question{};  // numbers only: no tables, nothing to call
    std::vector<std::uint8_t> copy{};
};
using AskPerson = std::function<std::pair<int, int>(const TurnQuestion&)>;

// ---- the two sides ----

// The far form: Session::door of a person at another computer.
class Door {
public:
    explicit Door(Line line, sim::PlayerId person) : line_(std::move(line)), person_(person) {}

    // Every function returns when the answer is there. Without one the game stays as it is, the order is refused as
    // `unsupported`, and so is everything else until he has sat down again (sit_down_far).
    [[nodiscard]] sim::CommandResult order(Session& session, const sim::Command& command);
    [[nodiscard]] sim::CommandResult preview(const Session& session, const sim::Command& command);
    [[nodiscard]] std::optional<TalkOffer> talk(std::uint8_t other);
    void mark(Session& session, const ScreenMark& mark);
    // The game after request `number`; null = it cannot come back.
    [[nodiscard]] std::shared_ptr<const save::SaveFile> back(const Session& session, std::uint32_t number);
    // His log, notes, waiting items and exploring ships go into the game's save.
    void keep(const Session& session);
    // His turn is over; nullopt = no answer, else whether he was the last one.
    [[nodiscard]] std::optional<bool> done(const Session& session);
    // Sits down: the answer with the copy. For sit_down_far().
    [[nodiscard]] Expected<Answer, std::string> sit();
    // The names of the computer that decides are in the signs of `there`, his in those of `here` (#2149): what he sends
    // from now on goes in the signs of `there`. Nothing = that computer has not said it, they go as they are.
    void set_letters(std::optional<DataLanguage> there, DataLanguage here) noexcept {
        there_ = there.value_or(here);
        here_ = here;
    }

    // The number of the last request that was answered.
    [[nodiscard]] std::uint32_t number() const noexcept { return number_; }
    [[nodiscard]] sim::PlayerId person() const noexcept { return person_; }
    // A request got no answer: nothing goes through before he has sat down anew.
    [[nodiscard]] bool lost() const noexcept { return lost_; }
    // The computer that decides has said that he does not sit at the game now.
    [[nodiscard]] bool away() const noexcept { return away_; }

private:
    [[nodiscard]] std::optional<Answer> ask(decltype(Request::what) what);
    Line line_;
    sim::PlayerId person_;
    std::uint32_t number_ = 0;
    DataLanguage there_ = DataLanguage::english, here_ = DataLanguage::english;  // set_letters
    bool lost_ = false;  // a request got no answer: nobody knows whether it was carried out, so he sits down anew
    bool away_ = false;  // the last answer to `sit`
};

// The person of `session.door` sits down: his copy, his news and what his program orders by itself at the start of a
// turn. A session that had no game yet takes his log, notes, waiting items and exploring ships from the save of the
// computer that decides. Returns the error, "" when he sits.
[[nodiscard]] std::string sit_down_far(Session& session);
// The same with his map and the windows of the turn, as take_seat() at one computer. Needs the pictures.
[[nodiscard]] Expected<std::unique_ptr<ui::Screen>, std::string> take_far_seat(Session& session,
                                                                               const std::string& name);

// What this computer has told a person at another one in this turn, or has seen of his empire: his orders are compared
// with it (door_check.hpp).
struct ToldHim {
    std::vector<sim::DesignRecordBytes> designs{};  // what his design slots have held
    // By empire: the lines of its exchange, the technology he gets and the one it wants for it. His screen keeps the
    // list of the scene until an order builds it anew, so until then every line counts that he was offered.
    std::map<std::uint8_t, std::set<std::pair<std::uint16_t, std::uint16_t>>> exchange{};
    // The proposal whose counter-offer he has heard and not answered yet.
    std::optional<sim::ProposeTreaty> asked{};
};

class GameToBe;  // a new game that has not been made yet (game_to_be.hpp)

// The computer that decides: it holds the game in an ordinary session with several humans, and some of them sit at
// other computers.
class HostTable {
public:
    // The session has to outlive the table. When it loads or begins another game the same people stay, and each sits
    // down as for the first time.
    explicit HostTable(Session& session) : session_(session) {}

    // From now on `empire` sits at another computer. `ask` gets the questions of the turn that are his; without it they
    // are answered with "nothing".
    void give_away(sim::PlayerId empire, AskPerson ask = {});
    // He is back at this computer, or goes on alone.
    void take_back(sim::PlayerId empire);
    [[nodiscard]] bool far(int empire) const noexcept;
    // Whether a person plays this empire in the game that is open, or has played it until it fell. After a load the
    // computer can play the empire of a guest: he has no seat then, until a game with him is open again.
    [[nodiscard]] bool has_person(int empire) const;
    // The seat is none for another computer any more, and no save says so. take_back() alone keeps it: somebody here
    // plays for a person who may come back.
    void no_seat(sim::PlayerId empire);

    // Before the game is made the seats are those of `next`, and nothing of the session is looked at or changed
    // (#2877).
    void gather_for(std::shared_ptr<GameToBe> next) { next_ = std::move(next); }
    // Null = the game of the session counts.
    [[nodiscard]] const std::shared_ptr<GameToBe>& next_game() const noexcept { return next_; }
    // The session holds the game now: nobody sits elsewhere in it yet. And when it could not be opened after all.
    void game_made();
    void game_not_made(std::shared_ptr<GameToBe> next);
    // Somebody new may come onto this seat: what was chosen there goes.
    void forget_choice(sim::PlayerId seat);

    // The public part of the list of players, in seat order. Empty outside a running game of the Remake.
    struct Person {
        sim::PlayerId empire = 0;  // before the game is made the number of the seat
        std::string name{}, race{};
        std::uint8_t race_picture = 0, banner = 0;
        bool own_race = false;  // `race` is a name somebody gave, not that of the picture's people
        bool chosen = true;     // false: the game is not made yet, and they have not chosen; only `empire` counts
        friend bool operator==(const Person&, const Person&) = default;
    };
    struct Roster {
        std::vector<Person> people{};
        int computers = 0;
        bool random = false;  // nobody is to know how many computer players there are (#705)
    };
    [[nodiscard]] Roster roster() const;
    // In whose signs its names are.
    [[nodiscard]] DataLanguage letters() const;

    // The answer to a request that came from the program of `empire`; who it is, the connection says, never the
    // request.
    [[nodiscard]] Answer answer(sim::PlayerId empire, const Request& request);
    // While a turn runs: the same without a look into the game, which is the turn's then. What was carried out before
    // is said again, and whoever wants to sit down hears "not now". Nothing = it has to wait for the end of the turn.
    [[nodiscard]] std::optional<Answer> answer_in_turn(sim::PlayerId empire, const Request& request);

    // The hooks of a turn that runs without windows: questions for a person at another computer go to him, all others
    // to `here`. A turn with windows asks TurnGuests (turn_run.cpp).
    [[nodiscard]] sim::TurnHooks hooks(const sim::TurnHooks& here);

    // Who a question of the turn is for: the people at other computers, and whether its window opens here, too. What
    // only the others took part in is not shown here.
    struct Goes {
        std::vector<sim::PlayerId> to{};  // one at most when the turn waits for the answer
        bool here = true;
        std::optional<sim::PlayerId> person{};  // who of it sits here
    };
    [[nodiscard]] Goes goes_to(const BattleQuestion& q) const;
    // Keep a battle report for the save when no window here will write it.
    void keep_report(const BattleQuestion& q);
    // The question as he gets it: his numbers, his copy of this moment. Nothing = it cannot be made; nobody is asked.
    [[nodiscard]] std::optional<TurnQuestion> question_for(sim::PlayerId empire, const BattleQuestion& q);
    // What his answer means in the game: "nothing" when his window does not offer it.
    [[nodiscard]] std::pair<int, int> answer_in_game(sim::PlayerId empire, const BattleQuestion& q,
                                                     std::pair<int, int> answer) const;
    // What the turn goes on with after a window that only tells something. The error: a text is missing whose wordings
    // the turn draws from.
    [[nodiscard]] Expected<std::pair<int, int>, std::string> after_telling(const BattleQuestion& q) const;

    // Where the game stands between two turns. Also notices that the session holds another game than before.
    struct Stand {
        std::uint32_t stardate = 0;             // x 10
        std::vector<std::uint8_t> missing{};    // whose people have not ended their turn
        std::vector<std::uint8_t> fallen{};     // of people, and gone
        std::optional<std::uint8_t> playing{};  // whose person sits at the game; the last one here always does
        bool over = false;                      // no game runs here any more
    };
    [[nodiscard]] Stand stand();
    [[nodiscard]] bool game_runs() const;
    // Counts the games that this table has seen: another number, and nothing of before belongs to the game any more.
    [[nodiscard]] int games() const noexcept { return games_; }

private:
    // What one person can ask for in a turn, far more than anybody plays: the plan has 2000 orders, and the screens
    // note something every time one opens. Sitting down and the end of the turn always go through.
    static constexpr int kMostRequests = 10000, kMostOrders = 2000;
    // Lines of each kind in OwnLines, more than the largest game can have.
    static constexpr std::size_t kMostOwnLines = 8192;
    struct Chair {
        AskPerson ask{};
        int requests = 0, orders = 0;  // in this turn
        std::uint32_t last = 0;        // the request answered last, and its answer
        Answer last_answer{};
        save::SaveFile copy{};  // as he has it now
        bool seen = false;      // he has sat here since this computer was started
        ToldHim told{};
        std::map<std::uint32_t, UndoHistory::Point> points{};  // the game after his requests, as far as he can go back
    };
    [[nodiscard]] Answer sit(Chair& chair, sim::PlayerId empire);
    [[nodiscard]] Answer order(Chair& chair, sim::PlayerId empire, const std::string& text, bool preview);
    [[nodiscard]] Answer talk(Chair& chair, sim::PlayerId empire, std::uint8_t other);
    // Whoever has heard a counter-offer answers it: with anything but that proposal next, it is a NO, as in the scene
    // at one computer. True: the game has changed.
    bool close_question(Chair& chair, sim::PlayerId empire, const Request* next);
    [[nodiscard]] Answer mark(sim::PlayerId empire, const ScreenMark& mark);
    // False when it is more than any game has; then nothing is taken.
    [[nodiscard]] bool keep(sim::PlayerId empire, const OwnLines& own);
    [[nodiscard]] Answer done(Chair& chair, sim::PlayerId empire, const OwnLines& own);
    [[nodiscard]] Answer dispatch(Chair& chair, sim::PlayerId empire, const Request& request);
    // Empties the chairs when the session holds another game than before.
    void look_for_other_game();
    // Makes his copy anew and puts it into the answer.
    void send_copy(Chair& chair, sim::PlayerId empire, Answer& answer, bool beside = false);
    [[nodiscard]] std::pair<int, int> ask(int empire, const BattleQuestion& question);

    [[nodiscard]] Roster roster_to_be() const;

    Session& session_;
    std::shared_ptr<GameToBe> next_{};
    std::map<sim::PlayerId, Chair> chairs_{};
    int games_ = 0;
    std::shared_ptr<const void> game_{};  // Session::own_files, another one for every game that is loaded or begun
};

// The bombs over a colony when its attacker sits at another computer: he cannot stop them one by one yet, so all fall,
// and this is what he is asked then.
[[nodiscard]] BattleQuestion all_bombs_fall(const BattleQuestion& q);

// The people at other computers while a turn with windows runs (Session::guests, turn_run.cpp). The thread of the
// window calls all of it, never the turn's: while that one works only look_after(), which touches nothing of the game,
// and the rest while it stands at a question.
class TurnGuests {
public:
    TurnGuests() = default;
    TurnGuests(const TurnGuests&) = delete;
    TurnGuests& operator=(const TurnGuests&) = delete;
    virtual ~TurnGuests() = default;

    // A turn is about to be run, nothing of it is there yet: who is back gets his seat now, because the last person of
    // a game never gets up from it.
    virtual void turn_comes() {}
    // Gives the number of the turn. Its end is told with it, also when the turn was dropped: that of a turn that is
    // over already ends no other one.
    [[nodiscard]] virtual int turn_begins() = 0;
    virtual void turn_over(int turn) = 0;
    // Again and again while the turn's thread works: the lines stay alive. No error may leave it.
    virtual void look_after() noexcept = 0;
    // Sends a question to whoever it is for. False: its window opens here (as well).
    [[nodiscard]] virtual bool takes(const BattleQuestion& q) = 0;
    // The guest's copy of this report has the same number as its line in the host's log.
    [[nodiscard]] virtual std::uint64_t take_report_number(sim::PlayerId) { return 0; }
    // Why the question taken last cannot be put as it should: a file of the data is missing. "" = it was put.
    [[nodiscard]] virtual const std::string& fault() const = 0;
    // The turn waits for a person at this computer; the others are told for whom. Until it goes on.
    virtual void waits_here(std::optional<sim::PlayerId> person) = 0;
    // A window of the turn, or the call to it, opens for the person at this computer, and closes again. Their time runs
    // like that of the others, but only while somebody waits for them. here_is_over(): it is used up, so the turn goes
    // on with "nothing".
    virtual void opens_here(bool /*council*/) {}
    virtual void closes_here() {}
    [[nodiscard]] virtual bool here_is_over() const { return false; }
    // The answer to the question taken last, as the turn goes on with it; nothing = the turn still waits.
    [[nodiscard]] virtual std::optional<std::pair<int, int>> said() = 0;
    // False: nobody is asked any more, because his seat was taken back. The question is to be put anew.
    [[nodiscard]] virtual bool waits() const = 0;
};

// A copy on its way: the game and, when he sits down, what stands beside it. `letters`: the language of its names
// (names_written).
[[nodiscard]] Expected<std::vector<std::uint8_t>, std::string> copy_to_bytes(
    const save::SaveFile& copy, const std::optional<save::Sidecar>& beside = std::nullopt,
    std::optional<DataLanguage> letters = std::nullopt);
struct ReceivedCopy {
    save::SaveFile game{};
    save::Sidecar beside{};
};
// `letters`: the language of the open data here, into whose signs the names go; whoever shows the copy gives it.
// `beside` still says the language they came in.
[[nodiscard]] Expected<ReceivedCopy, std::string> copy_from_bytes(std::span<const std::uint8_t> bytes,
                                                                  std::optional<DataLanguage> letters = std::nullopt);

// The numbers of all people at other computers, as lines of a save, and back after loading (Session::person_numbers).
[[nodiscard]] std::vector<std::string> person_number_lines(const Session& session);
void restore_person_numbers(Session& session);

}  // namespace openmoo2::app
