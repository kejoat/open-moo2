// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/sim/turn_reports.hpp"

namespace openmoo2::sim {

namespace {
constexpr int kSlotSubject = 0, kSlotState = 1, kSlotTimer = 2, kSlotTarget = 3, kSlotA = 5, kSlotB = 7;
constexpr int kMessagePlain = 0, kMessageBeast = 9;
constexpr int kSubSettlers = 5, kSubStarvation = 4, kSubRising = 9;
constexpr int kStringRisingOwn = 105, kStringSettler1 = 97, kStringSettlers = 98, kStringBlockade = 99,
              kStringKilledOne = 100, kStringKilledMany = 101, kStringLurks = 114, kStringBeastYours = 115,
              kStringBeastOther = 116, kStringOfficerFirst = 143;
constexpr int kNoShip = 0xFFFF, kNoLeader = 0xFF;
}  // namespace

std::vector<NewsItem> collect_news(RecordTable& events, Rng& rng) {
    std::vector<NewsItem> items;
    for (int k = 0; k < events.count(); ++k) {
        const int state = events.u8(k, kSlotState);
        if (state != ev_run_news && state != ev_done_news && state != ev_new_news) {
            continue;
        }
        NewsItem it;
        it.slot = k;
        it.kind = k;
        it.state = state;
        it.subject = events.u8(k, kSlotSubject);
        it.timer = events.i8(k, kSlotTimer);
        it.target = events.u16(k, kSlotTarget);
        it.a = events.i16(k, kSlotA);
        it.b = events.i16(k, kSlotB);
        if (k >= 19 && k <= 23 && state == ev_run_news && it.target == 0xFFFF) {
            continue;  // a running monster that has no star to attack says nothing
        }
        it.variant = news_variant(k, state, it.a, [&rng] { return static_cast<int>(rng.rnd(4)) - 1; });
        if (it.variant < 0) {
            continue;
        }
        if (k >= 19 && k <= 23 && (it.variant == 0 || it.variant == 3)) {
            events.w16(k, kSlotTarget, 0xFFFF);  // the story told where the monster is: the star target is cleared
        }
        it.story_entry = news_story_entry(k, it.variant);
        const int pick = static_cast<int>(rng.rnd(4)) - 1;
        it.intro_entry = (items.empty() ? 0 : 4) + pick;
        items.push_back(it);
    }
    return items;
}

Message rising_message(int colony_planet, int rebel_empire, int rebels, int rebels_lost) {
    Message m;
    m.kind = kMessagePlain;
    m.f = {colony_planet, kSubRising, rebel_empire, rebels, rebels_lost, 0};
    return m;
}

Message settlers_message(int planet, int arrived, int killed, bool blockade) {
    Message m;
    m.kind = kMessagePlain;
    m.f = {planet, kSubSettlers, arrived, killed, blockade ? 1 : 0, 0};
    return m;
}

Message beast_message(int ship, int star, int leader, int fate, bool victim) {
    Message m;
    m.kind = kMessageBeast;
    m.f = {ship & 0xFF, (ship >> 8) & 0xFF, star, leader, fate, victim ? 1 : 0};
    return m;
}

std::vector<MessageLine> message_lines(const Message& m, int viewer) {
    using A = MessageArg;
    using K = ArgKind;
    std::vector<MessageLine> out;
    if (m.kind == kMessagePlain && m.f[1] == kSubRising) {
        const int rebel = m.f[2], rebels = m.f[3], lost = m.f[4];
        if (rebel == viewer) {
            if (rebels <= lost) {
                out.push_back({kStringRisingOwn + 1, {A{K::number, rebels}}});
            } else {
                out.push_back({kStringRisingOwn, {A{K::number, rebels}, A{K::number, lost}}});
            }
        } else if (lost < rebels) {
            out.push_back({rebels == 1 ? kStringRisingOwn + 2 : kStringRisingOwn + 3,
                           {A{K::number, rebels}, A{K::race_of_empire, rebel}, A{K::number, lost}}});
        } else {
            out.push_back({rebels == 1 ? kStringRisingOwn + 4 : kStringRisingOwn + 5,
                           {A{K::number, rebels}, A{K::race_of_empire, rebel}}});
        }
    } else if (m.kind == kMessagePlain && m.f[1] == kSubSettlers) {
        const int arrived = m.f[2], killed = m.f[3];
        out.push_back(
            {arrived == 1 ? kStringSettler1 : kStringSettlers, {A{K::number, arrived}, A{K::planet, m.f[0]}}});
        if (m.f[4] != 0) {
            out.push_back({kStringBlockade, {}, true});
        } else if (killed != 0) {
            out.push_back({killed == 1 ? kStringKilledOne : kStringKilledMany, {A{K::number, killed}}, true});
        }
    } else if (m.kind == kMessageBeast) {
        const int ship = m.f[0] | (m.f[1] << 8);
        if (ship == kNoShip) {
            out.push_back({kStringLurks, {}});
        } else if (m.f[5] != 0) {
            out.push_back({kStringBeastYours, {A{K::ship, ship}, A{K::star, m.f[2]}}});
            if (m.f[3] != kNoLeader) {
                out.push_back({kStringOfficerFirst + m.f[4], {A{K::leader, m.f[3]}}, true});
            }
        } else {
            out.push_back({kStringBeastOther, {A{K::ship_owner_race, ship}}});
        }
    }
    return out;
}

bool message_opens_summary(const Message& m, int, bool quiet_switch) {
    if (m.kind == kMessagePlain) {
        const int sub = m.f[1];
        if (sub == kSubStarvation || sub == kSubRising) {
            return true;
        }
        return sub <= 3 || sub == kSubSettlers ? !quiet_switch : false;
    }
    if (m.kind == kMessageBeast) {
        return (m.f[0] | (m.f[1] << 8)) != kNoShip && m.f[5] != 0;
    }
    return m.kind == 4 || m.kind == 5 || m.kind == 7;
}

std::array<std::uint8_t, kMessageBytes> message_bytes(const Message& m) {
    std::array<std::uint8_t, kMessageBytes> b{};
    b[0] = static_cast<std::uint8_t>(m.kind);
    b[1] = static_cast<std::uint8_t>(m.priority);
    for (std::size_t i = 0; i < 6; ++i) {
        b[2 + i] = static_cast<std::uint8_t>(m.f[i]);
    }
    return b;
}

Message message_from_bytes(const std::array<std::uint8_t, kMessageBytes>& b) {
    Message m;
    m.kind = b[0];
    m.priority = b[1];
    for (std::size_t i = 0; i < 6; ++i) {
        m.f[i] = b[2 + i];
    }
    return m;
}

}  // namespace openmoo2::sim
