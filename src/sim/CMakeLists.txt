# sim: Deterministic simulation (ADR 0005): records, commands, turn processing, RNG. No I/O, no clock, no SDL.
# So far: the RNG (header only), the galaxy records and the player view of the read-only galaxy map (#61).
openmoo2_add_module(sim SOURCES src/player_view.cpp src/galaxy_rules.cpp src/galaxy_generator.cpp src/economy_rules.cpp
    src/economy.cpp src/economy_growth.cpp src/economy_empire.cpp src/economy_turn.cpp src/economy_production.cpp
    src/tech_tree.cpp src/research_view.cpp DEPS openmoo2::core)
