# app: the game program. The library (openmoo2::app) holds the command line, the scene and the main loop; the
# executable openmoo2 is its main(). Later: screens, menus, simulation loop (M3 and on).
openmoo2_add_module(app
    SOURCES
        src/app.cpp
        src/options.cpp
    DEPS openmoo2::core openmoo2::formats openmoo2::render openmoo2::platform)

add_executable(openmoo2 main.cpp)
target_link_libraries(openmoo2 PRIVATE openmoo2::app)
openmoo2_configure_target(openmoo2)
