// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Several humans play one game at one computer (docs/re/hotseat.md, #291). Every human gives his orders and ends his
// turn; between two of them stands a screen without anything of the game (ui::NextPlayerScreen), where the next one
// picks himself. When the last one is done the turn is computed once for all.
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "openmoo2/app/app.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/core/message_log.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/ui/audience_screen.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::app {

// What the screens keep per human between his turns; nothing of it reaches another human.
struct SeatView {
    ui::MapCamera map_camera{};
    std::optional<std::size_t> map_light{};  // Session::map_light
    ui::MapZoomView map_zoom{};
    std::optional<TurnBox> turn_box{};
    std::shared_ptr<std::size_t> report_tab = std::make_shared<std::size_t>(0);
    std::shared_ptr<ui::ColonyScroll> colony_scroll = std::make_shared<ui::ColonyScroll>();
    Session::FleetFilters fleet_filters{};
    std::optional<std::uint16_t> last_destination{};
    std::int16_t shown_star = -1;              // Session::shown_star (#571)
    std::uint8_t log_filter = kAllEventKinds;  // Session::log_filter
    std::shared_ptr<ui::DesignScreenMemory> design_memory = std::make_shared<ui::DesignScreenMemory>();
    MessageLog log{};           // his message log (#293): nobody else reads it
    bool fleets_noted = false;  // the fleets he knows at his colonies are taken (note_known_fleets)
};
// Per empire what its screens keep, and whose view the session holds.
struct SeatMemory {
    sim::PerEmpire<SeatView> views{};
    std::optional<std::uint16_t> at_computer{};  // the human whose view is in the session now
    // Another human answers in a talk: he sits at the computer (AnswersInTalk), however many screens say so.
    std::optional<std::uint16_t> answering{};
    int answer_screens = 0;
    // While the turn runs: whom its open window speaks to, -1 = nobody alone (what everybody may see, a call to the
    // computer, the main menu); none = no such window, `at_computer` counts.
    std::optional<int> window_for{};
    // For whoever comes next (a failed automatic save), in their order; a save keeps them (WaitingWindows::notices).
    std::vector<std::string> notices{};
    // Remake: the humans who lived when the turn began, and those of them it cost their empire, still to be told
    // (#569); a save keeps the second list (WaitingWindows::fallen).
    std::vector<std::uint16_t> before_turn{};
    std::vector<std::uint16_t> fallen{};
    // The only person of the game sat at another computer and has not sat down here since: his view is in his drawer,
    // and he is called before anything opens here.
    bool vacant = false;
    // The last turn left its news to whoever sits down; false = it gave them out itself, to the only person here.
    bool news_wait = false;
};

// The human who answers in a talk sits at the computer while this lives (#596): from the change of sides until the talk
// goes back or is broken off. Classic shows nothing that asks for it.
class AnswersInTalk {
public:
    AnswersInTalk(Session& session, std::size_t empire);
    ~AnswersInTalk();
    AnswersInTalk(const AnswersInTalk&) = delete;
    AnswersInTalk& operator=(const AnswersInTalk&) = delete;

private:
    std::shared_ptr<SeatMemory> seats_;
};

// The spies of `empire` at the viewer that a report may name; `now` = the number in the game. The Remake with several
// humans leaves out those another human has sent or called back in this turn (#1521): it takes his orders of this turn,
// which stand in the journal of the game, off again. So nothing more has to be saved, and an order that is taken back
// is gone here as well. Without a journal (an original save) the number stays `now`.
[[nodiscard]] std::uint8_t spies_before_orders(const Session& session, std::size_t empire, std::uint8_t now);

// Who plays here, who elsewhere, and what the rules see (docs/design/network-step-5.md section 2): three facts, and
// none is worked out from another.
// What the rules see: the mode of the game. With one person left it is that of a single one, wherever he sits, because
// only such a game has a council. For the rules, and for what one person hides from another within a turn.
[[nodiscard]] bool hotseat_game(const Session& session);
// Whether a person whose empire lives sits at another computer; the session may still name one who has fallen.
[[nodiscard]] bool person_elsewhere(const Session& session);
// Whether `empire` is a living person who sits at another computer than this one: here, or at the computer of a guest,
// where everybody else does.
[[nodiscard]] bool sits_elsewhere(const Session& session, std::size_t empire);
// Whether everybody who lives sits at other computers: this one only calculates and shows the console.
[[nodiscard]] bool all_elsewhere(const Session& session);
// Whether somebody has to sit down before a map may open, a log get a line or the news be told: several people, one at
// another computer, or one who came back from there and has not sat down here. Everything but the rules asks this.
[[nodiscard]] bool played_by_seats(const Session& session);
// The person of `empire` sits at another computer from now on, or here again. Nothing else changes where people sit.
void send_elsewhere(Session& session, std::uint16_t empire);
void bring_back(Session& session, std::uint16_t empire);
// A loaded game of one person who sat at another computer and has not heard the news of the last turn: he is called
// first, as if he came back from there.
void call_him_first(Session& session);
// Whether the last turn left its news to whoever sits down (SeatMemory::news_wait), and the note of the turn on that.
[[nodiscard]] bool news_wait(const Session& session);
void note_news(Session& session, bool wait);

// Whether the human has not looked yet at what this turn has for him. His log hears of new fleets at that look (#1170).
[[nodiscard]] bool first_look_open(const save::SaveFile& game, std::uint16_t empire);

// Who sits at the computer now, the one answer for everything that shows a view of the game (#567): the human of a
// game of one; with several the one who has sat down, or whom the turn's open window asks; none = nobody, so nothing of
// any human may be shown (between two turns, after loading, while somebody is called). `Session::viewer` is no answer:
// it still names the last one.
[[nodiscard]] std::optional<std::uint16_t> human_at_computer(const Session& session);
// The human of the map that already stands there (`Session::viewer`) has come to the computer.
void sit_down_at_map(Session& session);
// A turn begins: remembers who is still in the game, so that open_next_player() can tell the fallen.
void note_humans(Session& session);

// The screen between two turns. With one human left the game goes on as a game of one, as in the original: then this
// is his map. When everybody is done (a save written before the turn) the turn runs at once. Remake: whom the turn cost
// his empire is told first, and the last human is called when somebody else sits there (#569).
[[nodiscard]] Expected<std::unique_ptr<ui::Screen>, std::string> open_next_player(Session& session,
                                                                                  const std::string& name);

// The human `empire` sits down: the session shows his game. Returns his map with the windows of the turn.
[[nodiscard]] Expected<std::unique_ptr<ui::Screen>, std::string> take_seat(Session& session, std::uint16_t empire,
                                                                           const std::string& name);

// Marks the turn of the human at the computer as over; true when every human is done.
[[nodiscard]] bool finish_seat(Session& session);

// Remake: the human `empire` has to come to the computer while the turn runs. An `empire` of -1 gives the console
// alone, which stands behind what everybody may see. Never null: without its pictures the screen is black, because
// what it hides must not be seen by the one before.
[[nodiscard]] std::unique_ptr<ui::Screen> hand_over_screen(
    Session& session, int empire, std::string_view english = "A battle needs your decision.",
    std::string_view german = "Ein Kampf braucht deine Entscheidung.",
    std::function<ui::Transition()> follow = {});  // what comes instead of the screen below; unset = that one
// The console while the others play at their computers. In a network game what comes next opens by itself.
[[nodiscard]] std::unique_ptr<ui::Screen> others_play_screen(Session& session, const std::string& name);
// The same behind a question of the turn to somebody at another computer. It goes on by the turn, not by itself.
[[nodiscard]] std::unique_ptr<ui::Screen> asking_screen(Session& session, const std::string& name);

// The banners of those whose turn is over, for the map's upper frame.
void show_done_banners(Session& session, ui::GalaxyMapScreen& map);

// TURN of the human at the computer: the next one's turn, or the turn itself when he was the last.
[[nodiscard]] ui::Transition end_seat(Session& session, const std::string& name);

// What a turn's end changes for the humans in `next`, the save it ends in (nobody is done, no news were shown).
void begin_seats(save::SaveFile& next);

// The message logs of the humans (#293): one per empire, in the lines of the Remake save, each group after a line
// `@<empire>`; the log of the human at the computer is the session's. A game with one human writes his lines alone.
[[nodiscard]] std::vector<std::string> seat_log_lines(const Session& session);
// Reads them back after a load: every drawer gets its own log. Lines before any marker (a save with one log) belong to
// the human of the game (the current player). Without a hot seat only his group counts.
void restore_seat_logs(Session& session);

// What the program has to say about the turn's end waits for the human who sits down next.
void keep_notices(Session& session, std::vector<std::string> notices);
// Who has to click when nobody sits at the computer that decides? Nobody: the others would wait for that click. This is
// the one place for it, a step of the main loop after everything that may open a window (windows_of_the_round). The
// words of a box over the console go onto the console; and while nobody plays here, it takes the place of a map or of a
// turn that is over. A window of the turn for somebody who sits here stays, and what is opened by hand (a menu, the
// list of saves). The table: docs/design/network-step-5.md section 2, "Who has to click".
void nobody_clicks(Session& session, ui::ScreenStack& screens);
// What the console has to say now, in the codes of the fonts.
[[nodiscard]] std::string console_notice(const Session& session);
// The call to `empire`; in a network game it also looks what comes meanwhile, because he may be back at his own
// computer.
[[nodiscard]] std::unique_ptr<ui::Screen> call_to_seat(Session& session, const std::string& name, std::uint16_t empire,
                                                       std::function<ui::Transition()> follow);

// The talk with another human at the same computer (docs/re/hotseat.md "Talks of two humans"): the scene names him in
// its header, and every order first goes to his side of the table, where he answers. Nothing happens with a computer
// player.
[[nodiscard]] Expected<std::shared_ptr<const ui::AudienceArt>, std::string> talk_art(
    Session& session, std::size_t other, std::shared_ptr<const ui::AudienceArt> art);
// Another human makes no lists of what he would swap, so the entry stays dark (a demand and a gift do the same).
void limit_talk(const Session& session, std::size_t other, sim::AudienceView& view);
void set_talk_handlers(Session& session, std::size_t other, ui::AudienceHandlers& handlers);
// The colonists of `owner` at a star that he offers to another human. The one place where an order of this turn shows
// before the turn has run (#1765): the buyer is told what the colonies hold now, not people who have left already.
[[nodiscard]] int offered_colonists(const save::SaveFile& game, std::size_t owner, std::size_t star);
// The scene is there, with a human or a computer player: its random numbers (sim::TalkScene, #411, #458).
void begin_talk(Session& session, std::size_t other);

// The set-up behind the main menu's button: the kind of game, the options, then the humans one after the other.
[[nodiscard]] Expected<std::unique_ptr<ui::Screen>, std::string> open_multiplayer_setup(const Options& options,
                                                                                        Session& session);

// The humans collected so far; the new-game screens add one (new_game.cpp).
struct HotseatHumans {
    sim::NewGameSettings settings{};
    std::vector<NewGameChoices> chosen{};
    bool network = false;  // they play at computers of their own (net_room_flow.hpp)
    // The pages are for one person of a network game (#2877): `chosen` are the others, whose races and banners are
    // dark. Set: the banner leads to `done` with the choice, and Escape on the first page to `leave`.
    std::function<ui::Transition(const NewGameChoices&)> done{};
    std::function<ui::Transition()> leave{};
};
// The box with the humans, after every new one. All places taken: the game starts.
[[nodiscard]] ui::Transition hotseat_players(const Options& options, Session& session,
                                             std::shared_ptr<HotseatHumans> humans);
// The race selection for the next human (new_game.cpp).
[[nodiscard]] ui::Transition choose_next_human(const Options& options, Session& session,
                                               std::shared_ptr<HotseatHumans> humans);
// The banners alone for somebody whose race and name stand (the banner was taken by somebody else meanwhile).
[[nodiscard]] ui::Transition choose_other_banner(const Options& options, Session& session,
                                                 std::shared_ptr<HotseatHumans> humans, const NewGameChoices& chosen);
// Back to the set-up, the main menu below it.
[[nodiscard]] ui::Transition back_to_multiplayer_setup(const Options& options, Session& session);

}  // namespace openmoo2::app
