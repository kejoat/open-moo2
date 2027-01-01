// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A computer that opens a game and means no good (#2595): whoever has a code may have got it from a stranger, whose
// program sends what it likes. Here such a host stands between a real one and the whole program of a guest. Both have
// proved themselves to him, so he reads every message, and passes it on changed: single bytes, other lengths, twice, as
// another kind, and copies of the game with false numbers, packed as they have to be. The person at the guest clicks
// here and there and looks at everything. Nothing may break, and when the host is honest again the guest plays on.
// The memory checks look on in the build with sanitizers. Made-up data, no network.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <deque>
#include <format>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "net_programs.hpp"
#include "openmoo2/app/net_messages.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/net/channel.hpp"
#include "openmoo2/net/word_door.hpp"
#include "openmoo2/ui/surface.hpp"

using namespace net_programs;
using app::NetKind;
using net::Bytes;

namespace {

class Liar {
public:
    // `there`: the line to the real host; `key`: a code of his.
    Liar(const Millis& now, net::Connector& there, const app::SeatKey& key, std::uint32_t seed)
        : calls(now, bad_line::Weather{.least = 1, .most = 5}, seed),
          now_(now),
          door_(
              calls, [this] { return now_; }, [](const net::Connection&) { return net::Origin{"the guest"}; }),
          way_(there, [this] { return now_; }),
          luck_(seed) {
        REQUIRE(door_.listen().has_value());
        code = *net::known_from_word(door_.offer(1));
        const auto letters = key.data();  // it is a code: a secret would be used as it is
        REQUIRE(way_.use(std::string_view{reinterpret_cast<const char*>(letters.data()), letters.size()}));
    }
    void round() {
        while (auto line = door_.accept()) {
            Both both;
            both.guest = channel(std::move(line));
            if (auto up = way_.connect("the next room")) {
                both.host = channel(std::move(up));
            }
            lines_.push_back(std::move(both));
        }
        for (Both& both : lines_) {
            if (!both.host) {
                both.guest->end(net::Ended::cut);
                continue;
            }
            while (auto message = both.guest->poll(now_)) {
                both.host->send(message->kind, std::move(message->bytes), now_);
            }
            while (auto message = both.host->poll(now_)) {
                pass_on(both, std::move(*message));
            }
            // Whatever ends one side ends the other one, with the same words.
            if (both.host->ended() != net::Ended::no) {
                both.guest->end(both.host->ended());
            } else if (both.guest->ended() != net::Ended::no) {
                ++refused[both.guest->ended()];
                both.host->end(net::Ended::left);
            }
        }
        std::erase_if(lines_, [](const Both& both) { return both.guest->ended() != net::Ended::no; });
    }

    bad_line::Connector calls;  // what the guest calls
    app::SeatKey code{};
    int every = 0;  // one message of so many is changed, 0 = none
    std::map<std::string, int> done{};
    std::map<net::Ended, int> refused{};  // how the guest has ended lines

private:
    struct Both {
        std::unique_ptr<net::Channel> guest{}, host{};
        app::CopyMemory from_host{}, to_guest{};
    };
    std::unique_ptr<net::Channel> channel(std::unique_ptr<net::Connection> line) {
        return std::make_unique<net::Channel>(
            std::move(line), [](std::uint8_t) { return std::optional{net::Channel::kMostBytes}; }, now_);
    }
    std::uint32_t roll(std::size_t below) {
        return static_cast<std::uint32_t>(luck_() % std::max<std::size_t>(below, 1));
    }

    // So many bytes become something else, most of them in the numbers at the beginning of what was hit.
    void spoil(Bytes& bytes, int count) {
        constexpr std::uint8_t kOdd[]{0, 1, 0x7F, 0x80, 0xFE, 0xFF};
        for (int n = 0; n < count && !bytes.empty(); ++n) {
            const std::size_t at = roll(roll(3) == 0 ? std::min<std::size_t>(bytes.size(), 64) : bytes.size());
            bytes[at] = roll(2) == 0 ? kOdd[roll(std::size(kOdd))] : static_cast<std::uint8_t>(roll(256));
        }
    }
    void pass_on(Both& both, net::Message message) {
        const auto kind = static_cast<NetKind>(message.kind);
        const bool lies = every > 0 && roll(static_cast<std::size_t>(every)) == 0;
        // What holds a copy is packed anew: the next one goes as the difference from this one.
        if (kind == NetKind::answer) {
            auto answer = app::read_answer(message.bytes, both.from_host);
            REQUIRE(answer.has_value());
            if (every > 0 && !answer->copy.empty() && roll(2) == 0) {  // there are few of them
                spoil(answer->copy, 1 + static_cast<int>(roll(12)));
                ++done["copies"];
            }
            auto bytes = app::write_answer(*answer, both.to_guest);
            REQUIRE(bytes.has_value());
            message.bytes = std::move(*bytes);
        } else if (kind == NetKind::question) {
            auto question = app::read_question(message.bytes, both.from_host);
            REQUIRE(question.has_value());
            if (every > 0 && !question->asked.copy.empty() && roll(2) == 0) {
                spoil(question->asked.copy, 1 + static_cast<int>(roll(12)));
                ++done["copies of a question"];
            }
            auto bytes = app::write_question(*question, both.to_guest);
            REQUIRE(bytes.has_value());
            message.bytes = std::move(*bytes);
        }
        if (lies) {
            switch (roll(8)) {
                case 0:
                    message.bytes.resize(roll(message.bytes.size() + 1));
                    ++done["shorter"];
                    break;
                case 1:
                    message.bytes.resize(message.bytes.size() + 1 + roll(300), static_cast<std::uint8_t>(roll(256)));
                    ++done["longer"];
                    break;
                case 2:
                    both.guest->send(message.kind, message.bytes, now_);
                    ++done["twice"];
                    break;
                case 3:
                    message.kind = static_cast<std::uint8_t>(roll(14));
                    ++done["another kind"];
                    break;
                case 4:
                case 5:
                    spoil(message.bytes, 1 + static_cast<int>(roll(4)));
                    ++done["false bytes"];
                    break;
                default:
                    break;  // as it is, for a copy that was changed above
            }
        }
        both.guest->send(message.kind, std::move(message.bytes), now_);
    }

    const Millis& now_;
    net::WordHost door_;
    net::WordGuest way_;
    std::deque<Both> lines_{};
    std::mt19937 luck_;
};

// So many rounds with such a host; what he did is added to `done`.
void hostile_walk(std::uint32_t seed, int rounds, std::map<std::string, int>& done) {
    CAPTURE(seed);
    Opened o(std::format("openmoo2-net-hostile-{}", seed), 2);
    o.open();
    Liar liar(o.now, *o.line, o.free_code(), seed);
    std::mt19937 luck(seed + 1000);
    const auto roll = [&luck](std::size_t below) { return static_cast<std::uint32_t>(luck() % below); };

    std::unique_ptr<app::Session> session;
    Program guest;
    app::SeatKey secret{};
    const auto starts = [&] {  // his program is started anew, with what it has kept
        if (session && session->net_game) {
            auto& line = dynamic_cast<app::JoinedGame&>(*session->net_game).guest();
            secret = line.secret() != app::SeatKey{} ? line.secret() : secret;
        }
        guest.screens = std::make_unique<ui::ScreenStack>();
        if (session) {
            session->net_game.reset();
        }
        session = program(o.data, std::nullopt);
        guest.session = session.get();
        session->net_game = std::make_shared<app::JoinedGame>(
            *session, std::shared_ptr<net::Connector>(std::shared_ptr<void>{}, &liar.calls), "the next room",
            [&] {
                o.now += 5;
                liar.round();
                o.host.round();
            },
            [&o] { return o.now; }, secret != app::SeatKey{} ? secret : liar.code);
        guest.screens->push(app::others_play_screen(*session, "one door"));
    };
    starts();

    ui::Surface surface;
    const auto round = [&] {
        o.round();
        liar.round();
        guest.round();
    };
    for (int n = 0; n < 200; ++n) {
        round();
    }
    REQUIRE(o.who(1) == Who::here);

    // The person at a computer does something: any light of the keyboard, any place, Escape, or the turn ends.
    const auto acts = [&](Program& program, bool anything) {
        if (program.screens->empty() || program.screens->fading()) {
            return;
        }
        const std::string shown = program.shown();
        // While he waits for the others nearly every button leads out of the game.
        if ((shown == "hand-over" || shown == "net-room") && roll(25) != 0) {
            return;
        }
        if (shown == "galaxy-map" && roll(4) == 0) {
            click_at(*program.screens, kTurnButton);
            return;
        }
        if (roll(12) == 0) {
            ui::InputEvent escape;
            escape.type = ui::InputEvent::Type::key_down;
            escape.key = ui::Key::escape;
            program.screens->handle(escape);
            return;
        }
        const auto fields = program.screens->top()->mark_fields().places;
        if (!fields.empty() && roll(5) != 0) {
            const render::Rect at = fields[roll(fields.size())];
            click_at(*program.screens, {at.x + at.w / 2, at.y + at.h / 2});
        } else {
            click_at(*program.screens, anything ? render::Point{static_cast<std::int32_t>(roll(640)),
                                                                static_cast<std::int32_t>(roll(480))}
                                                : kSomewhere);
        }
    };
    const auto comes_back = [&] {
        auto* const game = dynamic_cast<app::JoinedGame*>(session->net_game.get());
        if (game == nullptr || game->over() || guest.screens->empty() || guest.shown() == "menu") {
            starts();
            ++done["new starts"];
        }
    };
    o.press(Action::begin);
    REQUIRE_FALSE(o.game().host()->gathers());
    liar.every = 8;
    for (int n = 0; n < rounds; ++n) {
        INFO("round " << n << ": the guest shows " << guest.shown() << ", the host " << o.host.shown());
        round();
        if (roll(8) == 0) {
            acts(guest, true);
            comes_back();
        }
        if (roll(30) ==
            0) {  // the person at the host plays as well as possible, so that the guest has his turn again and again
            if (o.host.shown() == "next-player" && !o.host.screens->fading()) {
                click_line(o.host);
            } else if (o.host.shown() == "galaxy-map" && !o.host.screens->fading()) {
                o.ends(o.host);
            } else if (o.host.shown() != "net-room" && o.host.shown() != "hand-over") {
                acts(o.host, false);
            }
        }
        if (roll(20) == 0) {
            guest.screens->draw(surface);
        }
        if (roll(4000) == 0) {
            starts();
            ++done["new starts"];
        }
        if (!o.session->net_game) {
            break;  // the host has gone to his menu
        }
    }
    for (const auto& [what, count] : liar.done) {
        done[what] += count;
    }
    for (const auto& [why, count] : liar.refused) {
        done["ended: " + std::string{net::to_string(why)}] += count;
    }

    // From now on he passes everything on as it is: the guest gets in again.
    liar.every = 0;
    if (o.session->net_game) {
        starts();
        // The host may still have the line of before: only when the guest is in, too, is it a new one.
        const auto here = [&] {
            const auto* const game = dynamic_cast<app::JoinedGame*>(session->net_game.get());
            return game != nullptr && const_cast<app::JoinedGame*>(game)->guest().here();
        };
        for (int n = 0; n < 6000 && !here(); ++n) {
            round();
        }
        REQUIRE(here());
        CHECK((o.who(1) == Who::here || o.who(1) == Who::back));
    }
    guest.screens.reset();
    session->net_game.reset();
}

}  // namespace

TEST_CASE("network hostile: a host who sends what he likes breaks nothing in the program of a guest (#2595)",
          "[app][net]") {
    std::map<std::string, int> done;
    for (std::uint32_t seed = 1; seed <= 4; ++seed) {
        hostile_walk(seed, 6000, done);
    }
    std::string story;
    for (const auto& [what, count] : done) {
        story += std::format("{} {}, ", count, what);
    }
    INFO(story);
    if (!content::environment_variable("OPENMOO2_WALK").empty()) {
        WARN(story);
    }
    for (const char* what : {"copies", "shorter", "longer", "twice", "another kind", "false bytes"}) {
        CAPTURE(what);
        CHECK(done[what] > 3);
    }
}

// OPENMOO2_WALK="FIRST COUNT ROUNDS".
TEST_CASE("network hostile: as many such hosts as somebody wants to wait for", "[.][net-hostile]") {
    std::istringstream words(content::environment_variable("OPENMOO2_WALK"));
    std::uint32_t first = 100, count = 20;
    int rounds = 20'000;
    words >> first >> count >> rounds;
    std::map<std::string, int> done;
    for (std::uint32_t seed = first; seed < first + count; ++seed) {
        hostile_walk(seed, rounds, done);
    }
    std::string story;
    for (const auto& [what, times] : done) {
        story += std::format("{} {}, ", times, what);
    }
    WARN(story);
}
