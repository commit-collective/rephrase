# The layers of src/ (README.md, "Architecture"), bottom up: base → hal → platform/imx6 → midi, surface, engine, link,
# media, gui → app. Each is a static library app::<name> (cmake/Flags.cmake app_module); app/ links them into the program.
find_package(Threads REQUIRED)
find_package(PkgConfig REQUIRED)
find_package(Python3 3.8 REQUIRED COMPONENTS Interpreter) # the generators in tools/gen

add_subdirectory(base)
add_subdirectory(hal)
add_subdirectory(platform/imx6)
add_subdirectory(midi)
add_subdirectory(surface)
add_subdirectory(engine)
add_subdirectory(link)
add_subdirectory(media)
add_subdirectory(gui)
add_subdirectory(app)
