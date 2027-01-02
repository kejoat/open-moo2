// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A network game in the running program (net_game.hpp).
#include "openmoo2/app/net_game.hpp"

#include <algorithm>
#include <chrono>
#include <format>
#include <random>
#include <thread>
#include <utility>

#include "campaign_script.hpp"
#include "door_seat.hpp"
#include "mod_scripts.hpp"
#include "net_room_flow.hpp"
#include "net_room_window.hpp"
#include "net_windows.hpp"
#include "openmoo2/app/data_names.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/save/seats.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "turn_run.hpp"

namespace openmoo2::app {

net::Millis steady_millis() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

Luck random_luck() {
    std::random_device source;  // the operating system's on every platform we build for
    Luck out{};
    for (std::size_t n = 0; n < out.size(); n += 4) {
        const std::uint32_t four = source();
        for (std::size_t k = 0; k < 4; ++k) {
            out[n + k] = static_cast<std::uint8_t>(four >> (8 * k));
        }
    }
    return out;
}

GameList list_of_program(const Session& session, bool hosts) {
    return make_game_list(session, session.mods_on ? session.mods_on() : std::vector<ListedPart>{}, hosts);
}

// The mods a new game was set up with; the window Mods may say something else by now (#2942).
static std::vector<ListedPart> mods_of_new_game(const Session& session) {
    return session.new_game_mods.listed ? *session.new_game_mods.listed
           : session.mods_on            ? session.mods_on()
                                        : std::vector<ListedPart>{};
}

void look_after_net_game(Session& session, ui::ScreenStack* screens) {
    if (!session.net_game) {
        return;
    }
    session.net_game->frame();
    if (session.net_game->over()) {
        session.net_game.reset();
        return;
    }
    if (screens != nullptr && !screens->fading()) {  // it would not take the call then: in one of the next rounds
        if (auto next = session.net_game->calls()) {
            screens->request(std::move(*next));
        }
    }
}

// The questions about the scripts of the game went with the screens of the load: they come back (#2801).
static std::unique_ptr<ui::Screen> behind_questions(Session& session, std::unique_ptr<ui::Screen> first) {
    return behind_mod_question(session, behind_script_question(session, std::move(first)));
}

void show_net_game(Session& session, ui::ScreenStack& screens, const std::string& name) {
    // A game saved in the middle of a turn: its screen has the record and takes it along when it closes. So it closes
    // first, and the turn begins anew with the same record.
    const auto turn = std::exchange(session.turn, nullptr);
    screens.reset(others_play_screen(session, name));
    session.turn = turn;
    if (turn) {
        screens.request(ui::Transition::restart(behind_questions(session, turn_screen(session, name))));
        return;
    }
    auto next = open_next_player(session, name);
    if (!next) {
        OPENMOO2_LOG_ERROR("app", "the network game waits at the console: {}", next.error());
        return;
    }
    screens.request(ui::Transition::restart(behind_questions(session, std::move(*next))));
}

// ---- the computer that decides ----

namespace {
constexpr std::uint32_t kThisComputer = 0x7F000001;  // 127.0.0.1
}

HostedGame::HostedGame(Session& session, std::shared_ptr<net::Connector> connector, NetClock clock,
                       std::function<Luck()> luck, NetPatience patience)
    : session_(session),
      connector_(std::move(connector)),
      clock_(std::move(clock)),
      luck_(std::move(luck)),
      patience_(patience),
      table_(session) {}

HostedGame::~HostedGame() {
    close();
}

Expected<std::string, std::string> HostedGame::open(const std::vector<sim::PlayerId>& elsewhere, bool gathers) {
    if (host_) {
        return Unexpected<std::string>{"this network game is open already"};
    }
    if (!session_.save || !session_.program_is_remake()) {
        return Unexpected<std::string>{"a network game needs a game of the Remake"};
    }
    const std::vector<save::Seat> people = save::living_seats(*session_.save);
    for (const sim::PlayerId empire : elsewhere) {
        if (std::ranges::find(people, std::uint16_t{empire}, &save::Seat::empire) == people.end()) {
            return Unexpected<std::string>{
                std::format("empire {} is no person who plays in this game, so nobody can join for it", empire)};
        }
    }
    auto place = listen();
    if (!place) {
        return place;
    }
    listens(list_of_program(session_, true), *place, gathers);
    const SeatStore::Seats stored = stored_seats();
    // Whoever sat elsewhere in the saved game has a seat, also when he was not named: nobody here is asked for him, and
    // his secret stays.
    std::set<sim::PlayerId> all(elsewhere.begin(), elsewhere.end());
    for (const save::Seat& seat : people) {
        if (session_.seats_elsewhere.contains(seat.empire)) {
            all.insert(static_cast<sim::PlayerId>(seat.empire));
        }
    }
    for (const sim::PlayerId empire : all) {
        const auto his = stored.find(empire);
        host_->give_away(empire, his != stored.end() ? his->second : SeatKey{});
    }
    seats_of_ = session_.net_game_id;
    host_->gather(gathers);
    keep_seats();
    OPENMOO2_LOG_INFO("app", "the game is open for {} people at other computers", all.size());
    return place;
}

// Nobody gets in without a proof, so without the means for it nothing listens.
Expected<std::string, std::string> HostedGame::listen() {
    if (!net::can_take_part()) {
        return Unexpected<std::string>{"the processor lacks AES, PCLMUL or AVX, or libsodium does not start"};
    }
    if (!home_.open_at) {
        return connector_->listen();
    }
    look_for_address_ = clock_() + kLookForAddress;
    where_ = {.chosen = kThisComputer};
    wanted_.reset();
    at_home_.reset();
    Expected<std::string, std::string> place = Unexpected<std::string>{"this computer has no address"};
    for (const net::Card& card : home_.cards(net::Reach::home)) {
        where_.addresses.push_back(card.address);
        if (!place) {
            if (place = home_.open_at(card.address, net::Reach::home); place) {
                where_.chosen = card.address;
                wanted_ = at_home_ = card;
            }
        }
    }
    // In no network: the room is open all the same, and says so.
    return where_.addresses.empty() ? home_.open_at(kThisComputer, net::Reach::home) : place;
}

Expected<std::string, std::string> HostedGame::open_at(std::uint32_t address, bool others) {
    if (!host_ || !home_.open_at) {
        return Unexpected<std::string>{"this game is open on this computer alone"};
    }
    const net::Reach most = others ? net::Reach::others : net::Reach::home;
    const std::vector<net::Card> cards = home_.cards(most);
    const auto card_of = [&cards](std::uint32_t a) { return std::ranges::find(cards, a, &net::Card::address); };
    auto card = card_of(address);
    if (card == cards.end() && address != where_.chosen) {
        (void)open_at(where_.chosen, others);  // who may come counts all the same
        return Unexpected<std::string>{net::text_of_ipv4(address) + " is no address of this computer now"};
    }
    if (card == cards.end() && net::may_listen_on(address, most)) {
        return move_to(address, others);  // the switch alone: it is gone, and the person here still has to choose
    }
    if (card == cards.end()) {  // it goes with the switch: back to the one at home that the person had last, if there
        card = at_home_ ? card_of(at_home_->address) : cards.end();
    }
    if (card == cards.end()) {  // and never into another network: nothing is open until the person here chooses
        wanted_ = at_home_;
        where_.lost = !cards.empty();
        return move_to(kThisComputer, others);
    }
    auto place = move_to(card->address, others);
    if (!place && card_of(where_.chosen) != cards.end()) {
        where_.failed = false;  // the game goes on where it was
        return place;
    }
    wanted_ = *card;  // if it could not be opened it is tried again until it works
    if (place) {
        where_.lost = false;
        moved_at_.reset();
        shut_at_.reset();
    }
    return place;
}

Expected<std::string, std::string> HostedGame::move_to(std::uint32_t address, bool others) {
    const net::Reach most = others ? net::Reach::others : net::Reach::home;
    const bool moves = address != where_.chosen, switched = others != where_.others;
    where_.addresses.clear();
    std::optional<net::Card> at_home{};
    for (const net::Card& card : home_.cards(most)) {
        where_.addresses.push_back(card.address);
        if (card.address == address && net::reach_of(address) == net::Reach::home) {
            at_home = card;
        }
    }
    where_.others = others;
    auto place = home_.open_at(address, most);
    host_->only(most);
    where_.failed = !place;
    if (moves || switched || !place) {
        OPENMOO2_LOG_INFO("app", "the network game: people of other homes may join: {}, another address: {}{}", others,
                          moves, place ? std::string{} : ", failed: " + place.error());
    }
    if (place) {
        where_.chosen = address;
        place_ = *place;
        at_home_ = at_home ? at_home : at_home_;
    }
    return place;
}

// The network can take this computer's address at any time. It goes back to the wanted one as soon as that is there,
// and by itself only to another one of the same network. Into any other network, such as that of a company or a virtual
// machine, only the person here leads it: till then the room says that nobody can join.
void HostedGame::look_for_address() {
    const net::Millis now = clock_();
    if (!home_.open_at || now < look_for_address_) {
        return;
    }
    look_for_address_ = now + kLookForAddress;
    const std::vector<net::Card> cards = home_.cards(where_.others ? net::Reach::others : net::Reach::home);
    where_.addresses.clear();
    for (const net::Card& card : cards) {
        where_.addresses.push_back(card.address);
    }
    const auto there = [&cards](const auto& fits) { return std::ranges::find_if(cards, fits); };
    auto next = there([this](const net::Card& c) { return wanted_ && c.address == wanted_->address; });
    if (next == cards.end()) {
        next = there([this](const net::Card& c) { return wanted_ && net::same_network(c, *wanted_); });
    }
    where_.lost = next == cards.end() && !cards.empty();
    if (next == cards.end() || (next->address == where_.chosen && !where_.failed)) {
        return;
    }
    const bool another = next->address != where_.chosen;
    if (move_to(next->address, where_.others) && another) {
        moved_at_ = now;
    }
}

Expected<std::string, std::string> HostedGame::open_for(std::shared_ptr<GameToBe> next) {
    if (host_ || session_.in_game || !session_.program_is_remake()) {
        return Unexpected<std::string>{"people gather for a new game out of the main menu of the Remake only"};
    }
    auto place = listen();
    if (!place) {
        return place;
    }
    session_.forget_game();
    session_.save.reset();
    table_.gather_for(next);
    listens(make_list_of_new_game(session_, mods_of_new_game(session_)), *place, true);
    for (const sim::PlayerId seat : next->seats()) {
        if (seat != 0) {
            host_->give_away(seat);
        }
    }
    host_->look_anew();
    OPENMOO2_LOG_INFO("app", "people can gather for a new game");
    return place;
}

void HostedGame::listens(GameList list, std::string place, bool gathers) {
    // A turn without windows (--turns) waits for its questions here.
    const NetWait wait = [this] {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        const net::Millis now = clock_();
        host_->pump(now);
        return now;
    };
    host_ = std::make_shared<NetHost>(table_, std::move(list), wait, clock_, luck_(), patience_);
    mods_listed_ = session_.mods;
    host_->listen([connector = connector_] { return connector->accept(); }, ways_);
    session_.guests = host_;
    place_ = std::move(place);
    host_->gather(gathers, true);
}

// The room is open until the game is made. Whatever start_new_game() does in between, nobody hears before it is over.
Expected<std::unique_ptr<ui::Screen>, std::string> HostedGame::make() {
    if (!host_ || !next_game() || waiting_room().begin != NetRoom::Block::none) {
        return Unexpected<std::string>{"there is no new game that could begin now"};
    }
    making_ = Making{.next = next_game()};
    auto first = making_->next->make();  // the session tells this one with game_changed()
    const Making over = *std::exchange(making_, std::nullopt);
    if (first && over.made) {
        seats_of_.clear();  // the game gets its number now
        // Whoever loses the line and comes back has the mods the room asked for.
        host_->compare_with(make_game_list(session_, mods_of_new_game(session_), true));
        mods_listed_ = session_.mods;
        host_->tell_empires();
        keep_seats();
        OPENMOO2_LOG_INFO("app", "the network game is made and begins");
        return first;
    }
    if (over.made) {
        std::map<sim::PlayerId, sim::PlayerId> back;
        for (const auto& [seat, empire] : over.next->empires()) {
            back[empire] = seat;
        }
        table_.game_not_made(over.next);
        host_->renumber(back);
        host_->gather(true, true);
    }
    return first ? Unexpected<std::string>{"the new game did not take the seats along"} : std::move(first);
}

// The session has the new game: the people of the room are its first empires, and nobody here is called for those who
// sit elsewhere.
void HostedGame::empires_get_numbers() {
    making_->made = true;
    table_.game_made();
    host_->renumber(making_->next->empires());
    host_->gather(false, true);
}

void HostedGame::add_seat() {
    if (const auto seat = next_game() ? next_game()->add() : std::nullopt) {
        host_->give_away(*seat);
        host_->look_anew();
    }
}

void HostedGame::remove_seat(sim::PlayerId seat) {
    if (next_game() && next_game()->can_remove(seat)) {
        host_->take_back(seat);
        next_game()->remove(seat);
        host_->look_anew();
    }
}

void HostedGame::close() {
    if (!host_) {
        return;
    }
    OPENMOO2_LOG_INFO("app", "the network game is closed");
    settle_seats();
    host_->close();
    keep_seats(true);  // whoever has a seat finds it again when the game is opened the next time
    connector_->stop_listening();
    // Nobody sits elsewhere from now on. But a save made after this still says whose seats they were: the game can be
    // opened again.
    const auto elsewhere = session_.seats_elsewhere;
    for (const auto& [empire, guest] : host_->guests()) {
        host_->take_back(empire);
    }
    session_.seats_elsewhere = elsewhere;
    if (session_.guests == host_) {
        session_.guests.reset();
    }
    host_.reset();
}

void HostedGame::begin() {
    if (host_) {
        OPENMOO2_LOG_INFO("app", "the network game begins");
        host_->gather(false);
    }
}

void HostedGame::close_for_good() {
    close();
    left_ = true;
}

void HostedGame::frame() {
    if (host_ && (ends_at_ || game_is_gone())) {
        ends();
        return;
    }
    if (host_) {
        settle_seats();
    }
    if (host_) {
        // Switched on or off in the window Mods while the game is open. A new game that waits has the mods it was set
        // up with, whatever is switched now: whoever joins it needs those.
        if (!next_game() && mods_listed_ != session_.mods) {
            compare_anew();
        }
        look_for_address();
        host_->pump(clock_());
        keep_seats();
    }
}

// Whoever joins from now on is compared with this. Those who sit there stay.
void HostedGame::compare_anew() {
    mods_listed_ = session_.mods;
    host_->compare_with(next_game() ? make_list_of_new_game(session_, mods_of_new_game(session_))
                                    : list_of_program(session_, true));
}

SeatStore::Seats HostedGame::stored_seats() const {
    return store_ && !session_.net_game_id.empty() ? store_->seats_of(session_.net_game_id) : SeatStore::Seats{};
}

// Writes only when a seat has got another person or the game another number, and again after a while when that failed.
// The number is made here, once for a game, and goes into its saves; by it alone nobody gets a seat.
void HostedGame::keep_seats(bool now) {
    if (!session_.save || !session_.in_game) {
        return;
    }
    if (session_.net_game_id.empty()) {
        if (session_.turn) {
            return;  // its thread may be saving the game
        }
        session_.net_game_id = seats_of_ = game_id_from(luck_());
    }
    if (!store_) {
        return;
    }
    // Of a game that is over nothing stays.
    std::pair seats{session_.net_game_id, session_.game_end ? SeatStore::Seats{} : host_->secrets()};
    if (seats == kept_ || (unkept_ && !now && clock_() < keep_again_)) {
        return;
    }
    unkept_ = !store_->keep_seats(seats.first, seats.second);
    if (unkept_) {
        keep_again_ = clock_() + kKeepAgain;  // the room says so, the log says why
        // The old secret of a seat that was ended since then counts again after a new start.
        const auto ended = [&seats](const SeatStore::Seats& there) {
            return std::ranges::any_of(there, [&seats](const auto& seat) {
                const auto his = seats.second.find(seat.first);
                return his == seats.second.end() || his->second != seat.second;
            });
        };
        may_return_ = ended(stored_seats()) || (kept_.first == seats.first && ended(kept_.second));
    } else {
        kept_ = std::move(seats);
        may_return_ = false;
    }
}

void HostedGame::game_ended() {
    if (store_ && !session_.net_game_id.empty()) {
        (void)store_->keep_seats(session_.net_game_id, {});
        kept_ = {session_.net_game_id, {}};
    }
}

// The port closes at once. The lines stay for a moment, so that everybody hears that the game is over: what is under
// way, such as a copy of the game, goes first.
void HostedGame::ends() {
    const net::Millis now = clock_();
    if (!ends_at_) {
        OPENMOO2_LOG_INFO("app", "no game runs here any more: the network game ends");
        ends_at_ = now + kLastWords;
        connector_->stop_listening();
        where_.others = false;
        host_->only(net::Reach::here);
    }
    host_->pump(now);
    if (now >= *ends_at_ || host_->all_said()) {
        close_for_good();
    }
}

bool HostedGame::game_is_gone() const {
    return !session_.in_game && !next_game() && !making_;
}

NetRoom HostedGame::waiting_room() const {
    NetRoom out = host_ ? host_->waiting_room() : NetRoom{};
    out.unkept = unkept_ && !out.seats.empty();
    out.may_return = out.unkept && may_return_;
    out.begun = host_ && !host_->gathers();
    out.can_change = host_ && home_.open_at;
    out.others = where_.others;
    out.alone = out.can_change && where_.addresses.empty();
    out.lost = where_.lost;
    out.failed = where_.failed;
    out.moved = moved_at_ && now() - *moved_at_ < kMovedFor;
    out.shut = shut_at_ && now() - *shut_at_ < kMovedFor;
    return out;
}

void HostedGame::game_changed() {
    if (!host_) {
        return;
    }
    if (ends_at_) {      // the one that was open had ended: nothing of it touches this one
        store_.reset();  // its seats stand in the file already
        close_for_good();
        return;
    }
    if (making_) {
        if (!making_->made) {
            empires_get_numbers();
        }
        return;
    }
    if (next_game()) {  // the program has no way to open another game out of the room
        OPENMOO2_LOG_ERROR("app", "another game was opened while people gather for a new one: the room is closed");
        close();
        return;
    }
    const std::set<std::uint16_t> of_save = session_.seats_elsewhere;  // of the game that was loaded, if one was
    const int before = table_.games();
    (void)table_.stand();  // notices it, and puts the people elsewhere back into the session
    if (table_.games() == before) {
        return;
    }
    // Another state of the same game: everybody keeps the seat they have now. In any other game a seat belongs to
    // whoever has its secret there, not to the number: as far as this computer knows the people of that game their
    // seats wait for them, and all others are free. In a game that was never played over a line the seats of those who
    // are here are the free ones.
    NewSeats next{.game = session_.own_files,
                  .same = !session_.net_game_id.empty() && session_.net_game_id == seats_of_};
    const auto known = host_->guests();
    const SeatStore::Seats now = host_->secrets();
    const SeatStore::Seats stored = next.same ? SeatStore::Seats{} : stored_seats();
    const auto secret_in = [](const SeatStore::Seats& seats, sim::PlayerId empire) {
        const auto his = seats.find(empire);
        return his != seats.end() ? his->second : SeatKey{};
    };
    for (const auto& [empire, guest] : known) {
        if (next.same || (of_save.empty() && table_.has_person(empire))) {
            next.seats[empire] = next.same ? secret_in(now, empire) : SeatKey{};
        }
    }
    for (const std::uint16_t whose : of_save) {
        const auto empire = static_cast<sim::PlayerId>(whose);
        next.seats.try_emplace(empire, secret_in(stored, empire));
    }
    // Who sits elsewhere is asked for at once, also by the screens this load opens.
    for (const auto& [empire, guest] : known) {
        if (!next.seats.contains(empire)) {
            table_.take_back(empire);
            table_.no_seat(empire);
        }
    }
    for (const auto& [empire, secret] : next.seats) {
        if (!table_.far(empire) && !(next.same && known.contains(empire))) {
            host_->sits_elsewhere(empire);
        }
    }
    new_seats_ = std::move(next);
}

void HostedGame::settle_seats() {
    const auto next = std::exchange(new_seats_, std::nullopt);
    if (!next || !host_) {
        return;
    }
    const auto known = host_->guests();
    if (next->game != session_.own_files) {  // it could not be loaded after all: the game before goes on
        OPENMOO2_LOG_INFO("app", "the other game was not opened: all guests keep their seats");
        for (const auto& [empire, secret] : next->seats) {
            if (!known.contains(empire)) {
                table_.take_back(empire);
                table_.no_seat(empire);
            }
        }
        host_->chairs_again();
        return;
    }
    const net::Millis now_is = clock_();
    const SeatStore::Seats now = host_->secrets();
    for (const auto& [empire, guest] : known) {
        const auto his = next->seats.find(empire), here = now.find(empire);
        const bool theirs = his != next->seats.end() && here != now.end() && his->second == here->second;
        if (!next->same && !theirs) {
            OPENMOO2_LOG_INFO("app", "the seat of empire {} is not that of the game before", empire);
            host_->take_back(empire, net::Ended::other_game);
        }
    }
    const auto left = host_->guests();
    for (const auto& [empire, secret] : next->seats) {
        if (!left.contains(empire)) {
            OPENMOO2_LOG_INFO("app", "empire {} sits at another computer in this game: {}", empire,
                              secret != SeatKey{} ? "they can come back" : "the seat is free");
            host_->give_away(empire, secret);
        }
    }
    if (!next->same && host_->guests().empty()) {
        OPENMOO2_LOG_INFO("app", "nobody sits elsewhere in this game: the network game ends");
        close_for_good();
        return;
    }
    if (!next->same && where_.others) {  // that was for the game before
        (void)open_at(where_.chosen, false);
        shut_at_ = now_is;
    }
    seats_of_ = session_.net_game_id;
    compare_anew();  // this game has its own switches
}

void HostedGame::begins_waiting() {
    game_changed();
    if (host_) {
        host_->look_anew(new_seats_.has_value() || making_.has_value());
    }
    shown_ = session_.far_people;
    shown_next_ = next_here();
}

// Who may sit down at this computer now.
std::optional<sim::PlayerId> HostedGame::next_here() const {
    const auto next = host_ ? next_in_row(host_->told()) : std::nullopt;
    return next && !table_.far(*next) ? std::optional<sim::PlayerId>{*next} : std::nullopt;
}

ui::Transition HostedGame::goes_on(const std::string& name) {
    if (!session_.save || (host_ && human_at_computer(session_))) {
        // Whoever was played for can be back, and at his turn, before the list has looked again: it lights a line that
        // nobody may choose now.
        if (const auto here = human_at_computer(session_); here && shown_next_ && table_.far(*here)) {
            shown_next_.reset();
            return ui::Transition::replace(others_play_screen(session_, name)).fading(true, false);
        }
        return ui::Transition::stay();
    }
    if (session_.far_people == shown_ && next_here() == shown_next_ && !session_.turn &&
        !std::ranges::all_of(save::living_seats(*session_.save), &save::Seat::done)) {
        return ui::Transition::stay();
    }
    if (session_.turn) {
        const net::Millis now = clock_();
        if (now < turn_again_) {
            return ui::Transition::stay();
        }
        turn_again_ = now + kTurnAgain;
    }
    auto turn = open_next_player(session_, name);
    if (!turn) {
        OPENMOO2_LOG_ERROR("app", "the turn cannot begin: {}", turn.error());
        return ui::Transition::stay();
    }
    return ui::Transition::replace(std::move(*turn)).fading(true, false);
}

bool HostedGame::may_sit(sim::PlayerId empire) const {
    if (!host_) {
        return true;
    }
    if (host_->gathers()) {
        return false;
    }
    return !human_at_computer(session_) && next_here() == empire;
}

std::string HostedGame::news() const {
    for (const NetRoom::Refusal& refusal : waiting_room().refused) {  // the newest one that says something
        if (now() - refusal.at > kRefusalFor) {
            break;
        }
        if (std::string text = refusal_text(refusal, session_.language); !text.empty()) {
            return text;
        }
    }
    return {};
}

ui::OthersView HostedGame::others() const {
    return host_ ? others_view(session_, &host_->told(), {}) : others_view(session_, nullptr, {});
}

// ---- the computer of a guest ----

JoinedGame::JoinedGame(Session& session, std::shared_ptr<net::Connector> connector, std::string place,
                       std::function<void()> meanwhile, NetClock clock, const SeatKey& key, NetPatience patience,
                       net::LineGrows grow)
    : session_(session), connector_(std::move(connector)), clock_(std::move(clock)), place_(std::move(place)) {
    const bool may = session.program_is_remake() && !session.in_game;
    if (may) {
        session.forget_game();
        session.save.reset();
    }
    guest_ = std::make_unique<NetGuest>([line = connector_, place = place_] { return line->connect(place); },
                                        list_of_program(session, false),
                                        [this, meanwhile = std::move(meanwhile)] {
                                            meanwhile();
                                            return clock_();
                                        },
                                        key, patience, std::move(grow));
    if (!may) {
        fault_ = "a network game is joined from the main menu of the Remake";
        over_ = true;
    }
    game_ = session.own_files;
    mods_listed_ = session.mods;
}

// For the door. An order waits for a line that was just cut, and is refused when it does not come back soon: the window
// must not stand still while the other computer is off.
std::optional<Answer> JoinedGame::ask(const Request& request) {
    if (!guest_->here()) {
        const net::Millis since = gone_.value_or(clock_());
        gone_ = since;
        while (!guest_->here() && !guest_->final() && !guest_->closed() && clock_() < since + kShortBreak) {
            if (!guest_->joining()) {
                begin_try();
            }
            guest_->pump(guest_->wait());
        }
        if (!guest_->here()) {
            return std::nullopt;
        }
    }
    gone_.reset();
    const bool sits = std::holds_alternative<Request::Sit>(request.what);
    if (sits) {
        plays_ = lost_ = false;  // until the other computer names him anew
    }
    auto answer = guest_->line()(request);
    if (sits && answer && answer->code == Answer::Code::ok && guest_->turn()) {
        game_there_ = guest_->turn()->game;  // what opens now belongs to this game, also when nobody has looked yet
    }
    return answer;
}

void JoinedGame::keep_seat_in(std::shared_ptr<SeatStore> store, bool known) {
    store_ = std::move(store);
    secret_of_before_ = known;  // written again when he sits there: it is the game used last then
    for (const SeatStore::Guest& seat : store_&& known ? store_->guest_seats() : std::vector<SeatStore::Guest>{}) {
        if (seat.place == place_ && seat.secret != guest_->secret()) {
            more_.insert(more_.begin(), seat.secret);
        }
    }
}

JoinedGame::~JoinedGame() {
    session_.door.reset();  // it speaks through this line
}

bool JoinedGame::other_secret() {
    if (!secret_of_before_ || more_.empty()) {
        return false;
    }
    OPENMOO2_LOG_INFO("app", "the seat of an earlier run is none of the game that is open there now; {} more are known",
                      more_.size());
    guest_->begin_anew(more_.back());
    more_.pop_back();
    return true;
}

void JoinedGame::begin_try() {
    if (mods_listed_ != session_.mods) {
        mods_listed_ = session_.mods;
        guest_->compare_with(list_of_program(session_, false));
    }
    guest_->start();
}

// The seat for the next start, with what the page to join says about it: whose computer that is and the date.
void JoinedGame::keep_seat(net::Millis now) {
    if (!store_ || now < keep_again_) {
        return;
    }
    const auto& stands = guest_->turn();
    if (guest_->here() && kept_.secret == SeatKey{} && stands && stands->gathers && !guest_->room()) {
        return;  // the room comes in the next moment and says whose computer it is
    }
    SeatStore::Guest seat{.place = place_, .secret = guest_->secret(), .host = kept_.host, .stardate = kept_.stardate};
    if (guest_->room()) {
        const auto host = std::ranges::find(guest_->room()->seats, RoomWord::Who::host, &RoomWord::Seat::who);
        if (host != guest_->room()->seats.end() && host->chosen) {
            seat.host =
                data_name(session_, render::turned_name(host->name, guest_->room()->letters, names_language(session_)));
        }
    }
    if (const auto& turn = guest_->turn(); turn && !turn->over && turn->stardate != 0) {
        seat.stardate = turn->stardate;
    }
    if (seat == kept_) {
        return;
    }
    keep_again_ = now + HostedGame::kKeepAgain;  // also when it worked: the other side says how often something changes
    if (store_->keep_seat_at(seat)) {
        kept_ = std::move(seat);
        return;
    }
    if (!std::exchange(told_unkept_, true)) {
        session_.data_notice = render::utf8_to_font_text(
            session_.language == Language::german
                ? "Dein Platz kann hier nicht gemerkt werden. Nach einem Neustart brauchst du einen neuen Code."
                : "Your seat cannot be remembered here. After a new start you need a new code.");
    }
}

void JoinedGame::frame() {
    if (!over_ && (session_.own_files != game_ || (played_ && !session_.in_game))) {
        // He has loaded or begun a game of his own, or he is in the main menu: nothing of the other computer comes over
        // that, and the others do not wait for him.
        OPENMOO2_LOG_INFO("app", "another game or the main menu is open here: this program leaves the network game");
        guest_->leave();
        over_ = true;
        if (session_.own_files == game_) {
            session_.door.reset();  // else it went with the game before (Session::forget_game)
        }
    }
    played_ = session_.in_game;
    if (over_) {
        return;
    }
    const net::Millis now = clock_();
    guest_->pump(now);
    if (guest_->here()) {
        if (guest_->room() || (guest_->turn() && !guest_->turn()->gathers)) {
            room_ = guest_->room();
        }
        gone_.reset();
        asked_ = secret_of_before_ = false;
        keep_seat(now);
        if (!session_.door && guest_->empire()) {
            session_.door =
                std::make_shared<Door>([this](const Request& request) { return ask(request); }, *guest_->empire());
        }
        look_who_plays();
        return;
    }
    gone_ = gone_.value_or(now);
    if (!guest_->joining() && !secret_of_before_ && guest_->secret() != SeatKey{}) {
        // His program was turned away, such as for its mods, but the code has done its work: the seat is his.
        keep_seat(now);
    }
    if (guest_->ended() == net::Ended::no_seat && other_secret()) {
        again_at_ = now;
        tried_ = false;
    }
    if (at_door_) {
        if (!guest_->joining()) {
            turned_away_ = std::exchange(tried_, true);
            if (!turned_away_) {
                begin_try();
            }
        }
        return;
    }
    if (guest_->refused_at_door() && !std::exchange(refused_, true)) {
        again_at_ = now + kAgainRefused;
    }
    // After a minute he is asked first: a try that nobody answers lasts longer than the pause between two of them.
    if (!guest_->joining() && !guest_->final() && !guest_->closed() && !asked_ && now - *gone_ < kTriesFor &&
        now >= again_at_) {
        again_at_ = now + kAgainEvery;
        refused_ = false;
        begin_try();
    }
}

void JoinedGame::choose(const NewGameChoices& choice) {
    chosen_ = choice;
    guest_->choose(choice, names_language(session_));
}

// The other computer says whose turn it is. A word from before he sat down does not know of that yet, so his turn can
// only be lost after a word that has named him.
void JoinedGame::look_who_plays() {
    const auto& turn = guest_->turn();
    const auto& person = guest_->empire();
    if (!turn || !person || !session_.seats || session_.seats->at_computer != std::uint16_t{*person}) {
        plays_ = lost_ = false;
        return;
    }
    const bool his = turn->playing == *person && (!plays_ || turn->game == sat_in_) &&
                     std::ranges::find(turn->stand_in, *person) == turn->stand_in.end();
    // Also when an order of his got no answer: the door takes nothing more before he has sat down anew.
    lost_ = plays_ && (!his || (session_.door && session_.door->lost()));
    if (his) {
        plays_ = true;
        sat_in_ = copy_of_ = turn->game;
    }
}

bool JoinedGame::another_state() const {
    return sat_in_ && guest_->turn() && guest_->turn()->game != *sat_in_;
}

// Until the next word comes he only knows the state from before he ended his turn: by that it is still his.
void JoinedGame::begins_waiting() {
    old_ = guest_->turn();
    old_until_ = clock_() + kStaleFor;
}

ui::Transition JoinedGame::goes_on(const std::string& name) {
    name_ = name;
    if (!over_ && guest_->question() != nullptr) {
        return ui::Transition::replace(guest_windows_screen(session_, name)).fading(true, false);
    }
    if (!over_ && guest_->here() && guest_->room() && session_.assets && may_change()) {
        if (auto room = joined_room_screen(session_, name)) {
            note_change();
            return ui::Transition::replace(std::move(*room)).fading(true, false);
        } else if (!std::exchange(no_room_told_, true)) {
            OPENMOO2_LOG_WARN("app", "the room cannot be shown, the console takes its place: {}", room.error());
        }
    }
    const net::Millis now = clock_();
    if (over_ || !session_.door || !guest_->may_sit() || now < sit_at_ ||
        (guest_->turn() == old_ && now < old_until_)) {
        return ui::Transition::stay();
    }
    if (std::exchange(borrowed_, false)) {
        session_.save.reset();  // he sits down as with a program that knows nothing of the game
    }
    auto map = take_far_seat(session_, name);
    if (!map) {
        constexpr net::Millis kAgain = 500;
        OPENMOO2_LOG_DEBUG("app", "he does not sit down yet: {}", map.error());
        sit_at_ = now + kAgain;
        return ui::Transition::stay();
    }
    return ui::Transition::replace(std::move(*map)).fading(true, true);
}

std::string JoinedGame::sign() const {
    if (over_ || guest_->here() || !gone_ || at_door_) {
        return {};
    }
    const bool german = session_.language == Language::german;
    if (!guest_->empire()) {
        return german ? "Die Verbindung wird aufgebaut" : "Connecting";
    }
    if (asked_ || guest_->final() || guest_->closed()) {
        return german ? "Keine Verbindung" : "No connection";
    }
    const net::Millis seconds = (clock_() - *gone_) / 1000;
    return german ? std::format("Keine Verbindung, neuer Versuch läuft ({} s)", seconds)
                  : std::format("No connection, trying again ({} s)", seconds);
}

ui::OthersView JoinedGame::others() const {
    const auto& turn = guest_->turn();
    return others_view(session_, turn ? &*turn : nullptr, sign(), !turn || turn->game == copy_of_);
}

bool JoinedGame::may_change() const {
    return changes_ > 0 || clock_() - changes_since_ >= kChangeEvery;
}

void JoinedGame::note_change() {
    const net::Millis now = clock_();
    const net::Millis more = (now - changes_since_) / kChangeEvery;
    changes_ = static_cast<int>(std::min<net::Millis>(kMostChanges, changes_ + more)) - 1;
    changes_since_ += more * kChangeEvery;
}

std::optional<ui::Transition> JoinedGame::calls() {
    if (over_ || at_door_ || !may_change()) {
        return std::nullopt;
    }
    auto next = called_for();
    if (next) {
        note_change();
    }
    return next;
}

std::optional<ui::Transition> JoinedGame::called_for() {
    // The other computer says that the game is over, and then the line goes: that is one thing, and one box.
    const bool ended = (guest_->here() || guest_->closed()) && guest_->turn() && guest_->turn()->over;
    if (gone_ && !asked_ && !ended && !heard_end_ && !guest_->joining() &&
        (guest_->final() || guest_->closed() || clock_() - *gone_ >= kTriesFor)) {
        asked_ = true;
        auto box = no_connection_box(session_, *guest_);
        if (box) {
            return ui::Transition::push(std::move(*box));
        }
        OPENMOO2_LOG_WARN("app", "the box about the lost connection is not shown: {}", box.error());
        if (!guest_->final()) {
            try_again();
        }
    }
    if (guest_->here() && guest_->turn() && game_there_ != guest_->turn()->game) {
        const bool another = std::exchange(game_there_, guest_->turn()->game).has_value();
        if (another) {
            OPENMOO2_LOG_INFO("app",
                              "another game is open at the other computer: what is open here belongs to the old");
            window_.reset();
            plays_ = lost_ = heard_end_ = heard_fall_ = false;
            return waits_for_next_game();
        }
    }
    if (guest_->here() && guest_->take_missed()) {
        tell_missed();
    }
    // The boxes about an end stay until he has answered: a question that is still open goes silently.
    if (ended && !std::exchange(heard_end_, true)) {
        window_.reset();
        if (auto box = game_over_box(session_)) {
            return ui::Transition::push(std::move(*box));
        }
        return waits_for_next_game();  // without the pictures of the box the console says it
    }
    heard_end_ = heard_end_ && (ended || !guest_->here());
    const auto& turn = guest_->turn();
    const bool fell = guest_->here() && turn && guest_->empire() &&
                      std::ranges::find(turn->fallen, *guest_->empire()) != turn->fallen.end();
    if (fell && !std::exchange(heard_fall_, true)) {
        OPENMOO2_LOG_INFO("app", "empire {}, played here, has fallen; the others play on", *guest_->empire());
        window_.reset();
        if (auto box = fallen_box(session_)) {
            return ui::Transition::push(std::move(*box));
        }
        return waits_for_next_game();
    }
    heard_fall_ = heard_fall_ && (fell || !guest_->here());
    if (lost_ && guest_->here() && !ended && !fell) {
        OPENMOO2_LOG_INFO("app", "empire {}: the map here is not that of his turn any more, he sits down anew",
                          *guest_->empire());
        lost_ = plays_ = false;
        return waits_for_next_game();
    }
    const NetQuestion* question = guest_->question();
    if (!window_ || (question != nullptr && question->number == *window_)) {
        return std::nullopt;
    }
    OPENMOO2_LOG_INFO("app", "question {} of the turn closes, nobody waits for its answer any more", *window_);
    window_.reset();
    tell_missed();
    return ui::Transition::restart(guest_windows_screen(session_, name_));
}

void JoinedGame::tell_missed() {
    session_.data_notice =
        render::utf8_to_font_text(session_.language == Language::german ? "Das Spiel ging ohne deine Antwort weiter."
                                                                        : "The game went on without your answer.");
}

void JoinedGame::try_again() {
    if (guest_->here() && guest_->turn() && guest_->turn()->over) {
        guest_->leave();  // the line to the game that is over still stands: with it he would hear of the same end again
    }
    asked_ = heard_end_ = false;
    gone_ = clock_();
    begin_try();
    again_at_ = clock_() + kAgainEvery;
}

ui::Transition JoinedGame::waits_for_next_game() {
    if (session_.seats) {
        leave_computer(session_);  // he may have sat at his turn when the other computer went to its main menu
    }
    return ui::Transition::restart(others_play_screen(session_, name_));
}

ui::Transition JoinedGame::leave() {
    OPENMOO2_LOG_INFO("app", "the player leaves the network game");
    guest_->leave();
    over_ = true;
    Session& session = session_;
    session.forget_game();
    session.save.reset();
    session.in_game = false;
    return session.main_menu ? session.main_menu() : ui::Transition::quit();
}

void JoinedGame::shows(std::uint32_t number, const std::shared_ptr<const save::SaveFile>& copy) {
    window_ = number;
    if (!session_.save || borrowed_) {
        borrowed_ = true;
        copy_of_ = guest_->turn() ? std::optional{guest_->turn()->game} : std::nullopt;
        session_.save = copy;
        session_.viewer = guest_->empire().value_or(sim::PlayerId{0});
        session_.game_mode = save::SidecarMode::modern;
        session_.in_game = true;
    }
}

void JoinedGame::answer(std::uint32_t number, std::pair<int, int> said) {
    if (window_ == number) {
        window_.reset();
    }
    (void)guest_->reply(number, said);
}

const std::shared_ptr<JoinedGame::Attacks>& JoinedGame::confirmed() {
    const auto& turn = guest_->turn();
    const std::pair now{turn ? turn->game : 0U, turn ? turn->stardate : 0U};
    if (now != confirmed_in_) {
        confirmed_in_ = now;
        confirmed_ = std::make_shared<Attacks>();
    }
    return confirmed_;
}

}  // namespace openmoo2::app
