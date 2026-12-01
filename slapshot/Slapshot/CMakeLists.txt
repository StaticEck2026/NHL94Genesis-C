# The engine static library.
file(GLOB_RECURSE SLAPSHOT_SOURCES CONFIGURE_DEPENDS
	"${CMAKE_CURRENT_SOURCE_DIR}/src/Slapshot/*.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/Slapshot/*.h"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/Platform/Headless/*.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/Platform/Headless/*.h"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/Platform/Software/*.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/Platform/Software/*.h")

if(SLAPSHOT_PLATFORM STREQUAL "macOS")
	file(GLOB_RECURSE SLAPSHOT_MACOS_SOURCES CONFIGURE_DEPENDS
		"${CMAKE_CURRENT_SOURCE_DIR}/src/Platform/Metal/*.mm"
		"${CMAKE_CURRENT_SOURCE_DIR}/src/Platform/Metal/*.h"
		"${CMAKE_CURRENT_SOURCE_DIR}/src/Platform/macOS/*.mm"
		"${CMAKE_CURRENT_SOURCE_DIR}/src/Platform/macOS/*.cpp"
		"${CMAKE_CURRENT_SOURCE_DIR}/src/Platform/macOS/*.h")
	list(APPEND SLAPSHOT_SOURCES ${SLAPSHOT_MACOS_SOURCES})
endif()

if(SLAPSHOT_DEV_EXCLUDE)
	list(FILTER SLAPSHOT_SOURCES EXCLUDE REGEX "${SLAPSHOT_DEV_EXCLUDE}")
endif()
add_library(Slapshot STATIC ${SLAPSHOT_SOURCES})
add_library(Slapshot::Slapshot ALIAS Slapshot)
slapshot_set_compile_options(Slapshot)

target_include_directories(Slapshot PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_compile_definitions(Slapshot PRIVATE SS_SOURCE_RESOURCES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/Resources")
target_compile_definitions(Slapshot PUBLIC
	GLM_FORCE_RADIANS
	GLM_FORCE_DEPTH_ZERO_TO_ONE
	GLM_ENABLE_EXPERIMENTAL
	$<$<CONFIG:Debug>:SS_DEBUG>
	$<$<BOOL:${SLAPSHOT_DIST}>:SS_DIST>)

target_link_libraries(Slapshot
	PUBLIC
		glm::glm
		nlohmann_json::nlohmann_json
		Threads::Threads
	PRIVATE
		slapshot_lua
		box2d::box2d
		slapshot_stb
		slapshot_miniaudio
		${CMAKE_DL_LIBS})

if(SLAPSHOT_PLATFORM STREQUAL "macOS")
	target_compile_definitions(Slapshot PUBLIC SS_PLATFORM_MACOS_WINDOWING)
	target_link_libraries(Slapshot PRIVATE glfw
		"-framework Metal" "-framework QuartzCore" "-framework Cocoa" "-framework GameController" "-framework IOKit")
	set_source_files_properties(${SLAPSHOT_MACOS_SOURCES} PROPERTIES COMPILE_FLAGS "-fobjc-arc")
endif()
