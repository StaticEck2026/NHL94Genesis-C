# Third-party dependencies.
#
# Each dependency is first looked up on the system (Homebrew, apt, a prefix in CMAKE_PREFIX_PATH).
# When it is not installed it is downloaded at configure time with FetchContent at a pinned version,
# so a clean macOS machine with only Xcode and CMake can build the engine.
include(FetchContent)
set(FETCHCONTENT_QUIET ON)
find_package(PkgConfig QUIET)
find_package(Threads REQUIRED)

# --- glm (header only) ------------------------------------------------------------------------
find_package(glm CONFIG QUIET)
if(NOT TARGET glm::glm)
	FetchContent_Declare(glm
		URL https://github.com/g-truc/glm/archive/refs/tags/1.0.1.tar.gz
		URL_HASH SHA256=9f3174561fd26904b23f0db5e560971cbf9b3cbda0b280f04d5c379d03bf234c)
	FetchContent_MakeAvailable(glm)
endif()

# --- nlohmann/json (header only) --------------------------------------------------------------
find_package(nlohmann_json 3.10 CONFIG QUIET)
if(NOT TARGET nlohmann_json::nlohmann_json)
	FetchContent_Declare(nlohmann_json
		URL https://github.com/nlohmann/json/releases/download/v3.11.3/json.tar.xz)
	FetchContent_MakeAvailable(nlohmann_json)
endif()

# --- Lua 5.4 ----------------------------------------------------------------------------------
# Lua is always built from source, as C++: lua_error then unwinds with a C++ exception, so the
# destructors of the engine's bindings run when a script error passes through them. A system Lua
# built as C would longjmp over those frames and leak (or skip unlocking) whatever they own.
FetchContent_Declare(lua
	URL https://www.lua.org/ftp/lua-5.4.7.tar.gz
	URL_HASH SHA256=9fbf5e28ef86c69858f6d3d34eccc32e911c1a28b4120ff3e84aaa70cfbf1e30)
FetchContent_MakeAvailable(lua)
file(GLOB SLAPSHOT_LUA_SOURCES "${lua_SOURCE_DIR}/src/*.c")
list(FILTER SLAPSHOT_LUA_SOURCES EXCLUDE REGEX "/(lua|luac)\\.c$")
set_source_files_properties(${SLAPSHOT_LUA_SOURCES} PROPERTIES LANGUAGE CXX)
add_library(slapshot_lua STATIC ${SLAPSHOT_LUA_SOURCES})
target_include_directories(slapshot_lua SYSTEM PUBLIC "${lua_SOURCE_DIR}/src")
target_compile_definitions(slapshot_lua PRIVATE LUA_USE_POSIX)
target_compile_options(slapshot_lua PRIVATE -w)
set_target_properties(slapshot_lua PROPERTIES POSITION_INDEPENDENT_CODE ON)

# --- Box2D 2.4 --------------------------------------------------------------------------------
find_package(box2d 2.4 CONFIG QUIET)
if(NOT TARGET box2d::box2d)
	set(BOX2D_BUILD_UNIT_TESTS OFF CACHE BOOL "" FORCE)
	set(BOX2D_BUILD_TESTBED OFF CACHE BOOL "" FORCE)
	set(BOX2D_BUILD_DOCS OFF CACHE BOOL "" FORCE)
	FetchContent_Declare(box2d
		URL https://github.com/erincatto/box2d/archive/refs/tags/v2.4.1.tar.gz)
	FetchContent_MakeAvailable(box2d)
	if(NOT TARGET box2d::box2d)
		add_library(box2d::box2d ALIAS box2d)
	endif()
endif()

# --- stb (image loading and writing, header only) ---------------------------------------------
find_path(SLAPSHOT_STB_INCLUDE_DIR NAMES stb_image.h PATH_SUFFIXES stb)
if(NOT SLAPSHOT_STB_INCLUDE_DIR)
	FetchContent_Declare(stb
		URL https://github.com/nothings/stb/archive/f0569113c93ad095470c54bf34a17b36646bbbb5.tar.gz)
	FetchContent_MakeAvailable(stb)
	set(SLAPSHOT_STB_INCLUDE_DIR "${stb_SOURCE_DIR}")
endif()
add_library(slapshot_stb INTERFACE)
target_include_directories(slapshot_stb SYSTEM INTERFACE "${SLAPSHOT_STB_INCLUDE_DIR}")

# --- miniaudio (single header) ----------------------------------------------------------------
find_path(SLAPSHOT_MINIAUDIO_INCLUDE_DIR NAMES miniaudio.h PATH_SUFFIXES miniaudio)
if(NOT SLAPSHOT_MINIAUDIO_INCLUDE_DIR)
	FetchContent_Declare(miniaudio
		URL https://github.com/mackron/miniaudio/archive/refs/tags/0.11.21.tar.gz)
	FetchContent_Populate(miniaudio)
	set(SLAPSHOT_MINIAUDIO_INCLUDE_DIR "${miniaudio_SOURCE_DIR}")
endif()
add_library(slapshot_miniaudio INTERFACE)
target_include_directories(slapshot_miniaudio SYSTEM INTERFACE "${SLAPSHOT_MINIAUDIO_INCLUDE_DIR}")
target_link_libraries(slapshot_miniaudio INTERFACE Threads::Threads ${CMAKE_DL_LIBS})
if(APPLE)
	target_link_libraries(slapshot_miniaudio INTERFACE "-framework CoreAudio" "-framework AudioToolbox" "-framework CoreFoundation")
endif()

# --- GLFW (window and input on macOS) ---------------------------------------------------------
if(SLAPSHOT_PLATFORM STREQUAL "macOS")
	find_package(glfw3 3.3 CONFIG QUIET)
	if(NOT TARGET glfw)
		set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
		set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
		set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
		set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)
		FetchContent_Declare(glfw
			URL https://github.com/glfw/glfw/archive/refs/tags/3.4.tar.gz)
		FetchContent_MakeAvailable(glfw)
	endif()
endif()

# --- Dear ImGui (editor UI) -------------------------------------------------------------------
if(SLAPSHOT_BUILD_EDITOR)
	if(PkgConfig_FOUND)
		pkg_check_modules(SLAPSHOT_IMGUI QUIET IMPORTED_TARGET imgui)
	endif()
	if(TARGET PkgConfig::SLAPSHOT_IMGUI AND NOT SLAPSHOT_PLATFORM STREQUAL "macOS")
		add_library(slapshot_imgui INTERFACE)
		target_link_libraries(slapshot_imgui INTERFACE PkgConfig::SLAPSHOT_IMGUI)
	else()
		# Built from source (the docking branch) where no system package fits, and always on
		# macOS so the GLFW and Metal back ends match the core.
		FetchContent_Declare(imgui
			URL https://github.com/ocornut/imgui/archive/refs/tags/v1.90.1-docking.tar.gz)
		FetchContent_Populate(imgui)
		set(SLAPSHOT_IMGUI_SOURCES
			"${imgui_SOURCE_DIR}/imgui.cpp"
			"${imgui_SOURCE_DIR}/imgui_demo.cpp"
			"${imgui_SOURCE_DIR}/imgui_draw.cpp"
			"${imgui_SOURCE_DIR}/imgui_tables.cpp"
			"${imgui_SOURCE_DIR}/imgui_widgets.cpp"
			"${imgui_SOURCE_DIR}/misc/cpp/imgui_stdlib.cpp")
		if(SLAPSHOT_PLATFORM STREQUAL "macOS")
			list(APPEND SLAPSHOT_IMGUI_SOURCES
				"${imgui_SOURCE_DIR}/backends/imgui_impl_glfw.cpp"
				"${imgui_SOURCE_DIR}/backends/imgui_impl_metal.mm")
			set_source_files_properties("${imgui_SOURCE_DIR}/backends/imgui_impl_metal.mm" PROPERTIES COMPILE_FLAGS "-fobjc-arc")
		endif()
		add_library(slapshot_imgui STATIC ${SLAPSHOT_IMGUI_SOURCES})
		target_include_directories(slapshot_imgui SYSTEM PUBLIC "${imgui_SOURCE_DIR}" "${imgui_SOURCE_DIR}/backends" "${imgui_SOURCE_DIR}/misc/cpp")
		if(SLAPSHOT_PLATFORM STREQUAL "macOS")
			target_link_libraries(slapshot_imgui PUBLIC glfw "-framework Metal" "-framework QuartzCore" "-framework Cocoa")
		endif()
	endif()
endif()

# --- doctest (tests only) ---------------------------------------------------------------------
if(SLAPSHOT_BUILD_TESTS)
	find_package(doctest CONFIG QUIET)
	if(NOT TARGET doctest::doctest)
		FetchContent_Declare(doctest
			URL https://github.com/doctest/doctest/archive/refs/tags/v2.4.11.tar.gz)
		FetchContent_MakeAvailable(doctest)
	endif()
endif()
