# NHL '94 as a hosted Mega Drive program (see NHL94Program.c).
#
# The game's C sources are those of the repository Slapshot sits in by default; point
# SLAPSHOT_NHL94_SOURCE_DIR at another checkout to use those. No ROM or ROM-derived data is
# needed to build: the user's cartridge dump is loaded at run time.
set(SLAPSHOT_NHL94_SOURCE_DIR "${CMAKE_SOURCE_DIR}/.." CACHE PATH "Root of the NHL94Genesis-C checkout")

if(NOT EXISTS "${SLAPSHOT_NHL94_SOURCE_DIR}/src/hal.h" OR NOT EXISTS "${SLAPSHOT_NHL94_SOURCE_DIR}/native/vanilla/mods.c")
	message(STATUS "Slapshot: NHL '94 sources not found at ${SLAPSHOT_NHL94_SOURCE_DIR}; the nhl94 program is not built")
	set(SLAPSHOT_HAS_NHL94 OFF PARENT_SCOPE)
	return()
endif()

file(GLOB SLAPSHOT_NHL94_GAME_SOURCES CONFIGURE_DEPENDS "${SLAPSHOT_NHL94_SOURCE_DIR}/src/*.c")
# src/rom.c loads the ROM from a file; the host supplies it instead (NHL94Program.c).
list(FILTER SLAPSHOT_NHL94_GAME_SOURCES EXCLUDE REGEX "/src/rom\\.c$")

add_library(Slapshot-NHL94 STATIC
	NHL94Program.c
	NHL94Program.h
	${SLAPSHOT_NHL94_GAME_SOURCES}
	"${SLAPSHOT_NHL94_SOURCE_DIR}/native/vanilla/mods.c")
target_include_directories(Slapshot-NHL94
	PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}"
	PRIVATE "${SLAPSHOT_NHL94_SOURCE_DIR}/src" "${CMAKE_SOURCE_DIR}/Slapshot/src")
# The game is built the way its own Makefile builds it (gnu11, -O2); its warnings are its own.
set_target_properties(Slapshot-NHL94 PROPERTIES C_STANDARD 11 C_EXTENSIONS ON)
target_compile_options(Slapshot-NHL94 PRIVATE -O2 -w)
set(SLAPSHOT_HAS_NHL94 ON PARENT_SCOPE)
