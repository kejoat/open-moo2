// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A mod that uses everything a script of a mod has: its moments, its dice, every order, a question, a page and panels
// (#2802, #2804, #2845, #2846). For the tests of all of it in one game.
#include <algorithm>
#include <string>

#include "mod_support.hpp"

namespace openmoo2::test {

// It writes down in `log` which moments of a turn it was told, one digit for each
// kind: 6 an answer, 1 to 4 what happened, 5 the end of the turn. Whoever takes the offer gets money, and `taken`
// counts it.
inline constexpr const char* kEverythingMain = R"(
local function set(name, value) act.add(name, value - game.counter(name)) end
local function note(digit)
  local log = game.counter('log')
  if log % 10 ~= digit then set('log', log * 10 + digit) end
end

on('turn_start', function(e)
  set('last', game.counter('log')) set('log', 0)
  for who = 1, game.empires() do
    if game.person(who) then
      act.ask(who, 'offer', { 'offer.take', 'offer.leave', closed = 'offer.leave' })
      act.show(who, 'taken', game.counter('taken'))
      act.show(who, 'known', game.counter('known'))
    end
  end
end)
on('answered', function(e)
  if e.answer == 'offer.take' then
    act.add('taken', 1)
    act.give_money(e.who, 50 + game.random(1, 50))
    act.give_research(e.who, 5)
  else
    act.add('left', 1)
  end
  note(6)
end)
on('colony_founded', function(e)
  note(1) act.add('founded', 1)
  if not e.outpost then act.add_people(e.who, e.star, e.planet, 1) act.set_special(e.star, e.planet, 'gold') end
end)
on('colony_lost', function(e) note(2) end)
on('technology_known', function(e)
  note(3) act.add('known', 1)
end)
on('battle_fought', function(e) note(4) act.add('battles', 1) end)
on('turn_end', function(e)
  note(5)
  act.add('untold', e.left_out)
  for who = 1, game.empires() do
    if who > 1 then act.change_relation(1, who, game.random(-1, 1)) end
    if game.person(who) and game.turn() % 5 == 0 then act.tell(who, 'hello') end
  end
  if not game.flag('begun') then act.set_flag('begun', true) end
end))";
inline constexpr const char* kEverythingWindow = R"(
on('page', function(e)
  page.heading('head')
  page.text('taken') page.number(game.shown('taken') or 0) page.number(game.shown('known') or 0)
  page.bar('bar', game.shown('taken') or 0, 20)
  page.table() page.column('turn') page.column('income')
  for turn = math.max(1, e.turn - 9), e.turn do
    page.row() page.number(turn) page.number(game.own_at('income', turn))
  end
end)
on('panel', function(e)
  page.text('taken') page.number(game.shown('taken') or 0) page.number(game.own('treasury'))
  if e.colony then page.text('here') page.colony_name(e.colony) end
end))";

inline ModFiles everything_mod(const std::string& id = "test.all") {
    ModFiles files = mod_files(id, "", R"("variables": [{"id": "begun", "type": "flag"},
{"id": "taken", "type": "counter", "max": 1000000}, {"id": "left", "type": "counter", "max": 1000000},
{"id": "founded", "type": "counter", "max": 1000000}, {"id": "known", "type": "counter", "max": 1000000},
{"id": "battles", "type": "counter", "max": 1000000}, {"id": "untold", "type": "counter", "max": 1000000},
{"id": "log", "type": "counter", "max": 1000000000}, {"id": "last", "type": "counter", "max": 1000000000}],
"shown": ["taken", "known"], "panels": ["map", "colony", "colonies", "fleets"])");
    std::erase_if(files, [](const auto& f) { return f.first == "rules/numbers.json"; });
    for (auto& [name, text] : files) {
        if (name == "text/en.json") {
            text = R"({"title": "The Guild", "hello": "The guild greets you.", "offer": "The guild offers you {money}.",
"offer.take": "Yes, I take it", "offer.leave": "No", "head": "The guild", "taken": "Taken {1} times: {2}",
"bar": "Taken", "turn": "Turn", "income": "Income", "here": "Here: {1}"})";
        } else if (name == "text/de.json") {
            text = R"({"title": "Die Gilde", "hello": "Die Gilde grüßt dich.", "offer": "Die Gilde bietet dir {money}.",
"offer.take": "Ja, ich nehme es", "offer.leave": "Nein", "head": "Die Gilde", "taken": "{1} Mal genommen: {2}",
"bar": "Genommen", "turn": "Spielzug", "income": "Einnahmen", "here": "Hier: {1}"})";
        }
    }
    files.emplace_back("script/main.lua", kEverythingMain);
    files.emplace_back("script/window.lua", kEverythingWindow);
    return files;
}

}  // namespace openmoo2::test
