#pragma once
// Deterministic simulation (ADR 0005): records, commands, turn processing, RNG. No I/O, no clock, no SDL.
// So far the RNG (rng.hpp), the galaxy records (galaxy.hpp) and the player view (player_view.hpp); the rest comes with
// its work packages.
#include "openmoo2/sim/galaxy.hpp"
#include "openmoo2/sim/player_view.hpp"
#include "openmoo2/sim/rng.hpp"
#include "openmoo2/sim/turn.hpp"
