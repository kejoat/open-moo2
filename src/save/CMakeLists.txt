# save: Reading and writing the original save format (1.31 SAVEn.GAM, #50); the sidecar comes with its work package.
openmoo2_add_module(save SOURCES src/save.cpp DEPS openmoo2::core)
