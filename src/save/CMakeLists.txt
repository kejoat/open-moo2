# save: Reading and writing the original save format (1.31 SAVEn.GAM, #50) and the conversion to the simulation records
# (#61); the sidecar comes with its work package.
openmoo2_add_module(save SOURCES src/save.cpp src/fields.cpp src/field_tables.cpp src/game_state.cpp src/colony_state.cpp
                    src/economy_state.cpp src/research_state.cpp DEPS openmoo2::core openmoo2::sim)
