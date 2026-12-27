-- SPDX-License-Identifier: AGPL-3.0-only
-- SPDX-FileCopyrightText: 2026 kejo.at
--
-- The Ledger: a bank lends money and wants it back. An example for authors (docs/modding/scripts.md).
-- Nothing in here lives on between two events. What has to last is a counter of campaign.json: debt, missed, battles.

local EVERY = 10    -- turns between two payments
local LEAST = 10    -- BC of the smallest payment
local PATIENCE = 3  -- missed payments until the bank takes everything

-- What is due now: a tenth of the treasury in whole BC (// and not /), never more than the debt.
local function payment()
  local tenth = game.treasury("player") // 10
  return math.min(math.max(tenth, LEAST), game.counter("debt"))
end

-- Before the first turn: the money.
on("turn_start", function(event)
  if event.turn == 1 then
    act.give_money("player", game.counter("debt"))
    act.message("loan.here")
  end
end)

-- Every tenth turn the bank comes. The goals look at the counters at the end of the next turn.
on("turn_end", function(event)
  if event.turn % EVERY ~= 0 or game.goal_state("paid") ~= "open" then
    return
  end
  local due = payment()
  if game.treasury("player") >= due then
    act.give_money("player", -due)
    act.add("debt", -due)
    act.message(due == game.counter("debt") and "loan.done" or "loan.paid")
    return
  end
  -- A question still gives the value from before the orders of this event, so one more is added by hand.
  act.add("missed", 1)
  act.message("loan.missed")
  if game.counter("missed") + 1 >= PATIENCE then
    act.end_map("lost")
  end
end)

-- A battle of the player: noted, and the first one is worth a word. `attacker` is missing when monsters attack.
on("battle_start", function(event)
  if event.attacker == "player" or event.defender == "player" then
    act.add("battles", 1)
    if game.counter("battles") == 0 then
      act.message("loan.war")
    end
  end
end)
