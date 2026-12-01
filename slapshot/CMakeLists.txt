cmake_minimum_required(VERSION 3.24)

project(Slapshot VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_C_STANDARD 11)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
	set(CMAKE_BUILD_TYPE Debug CACHE STRING "Build type" FORCE)
endif()

if(APPLE)
	enable_language(OBJCXX)
	set(CMAKE_OSX_DEPLOYMENT_TARGET "13.3" CACHE STRING "Minimum macOS version")
	set(SLAPSHOT_PLATFORM_DEFAULT "macOS")
else()
	set(SLAPSHOT_PLATFORM_DEFAULT "Headless")
endif()

# "macOS" builds the Metal renderer, the Cocoa/GLFW window and the CoreAudio device on top of the
# headless platform. "Headless" builds the software renderer and null devices only; it is what CI
# and agent-driven sessions use, and the only platform available off macOS.
set(SLAPSHOT_PLATFORM "${SLAPSHOT_PLATFORM_DEFAULT}" CACHE STRING "Platform back end: macOS or Headless")
set_property(CACHE SLAPSHOT_PLATFORM PROPERTY STRINGS macOS Headless)
if(SLAPSHOT_PLATFORM STREQUAL "macOS" AND NOT APPLE)
	message(FATAL_ERROR "SLAPSHOT_PLATFORM=macOS requires building on macOS")
endif()

option(SLAPSHOT_BUILD_TESTS "Build the unit and integration tests" ON)
option(SLAPSHOT_BUILD_EDITOR "Build the editor executable" ON)
option(SLAPSHOT_WARNINGS_AS_ERRORS "Treat compiler warnings as errors in engine code" ON)
option(SLAPSHOT_SANITIZE "Build with AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
option(SLAPSHOT_DIST "Distribution build: strips editor-only code paths and trace logging" OFF)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(SlapshotCompileOptions)
include(SlapshotDependencies)

add_subdirectory(Slapshot)
add_subdirectory(Programs/NHL94)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Slapshot-Runtime/CMakeLists.txt")
add_subdirectory(Slapshot-Runtime)
endif()
if(SLAPSHOT_BUILD_EDITOR AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Slapshot-Editor/CMakeLists.txt")
	add_subdirectory(Slapshot-Editor)
endif()
if(SLAPSHOT_BUILD_TESTS)
	enable_testing()
	add_subdirectory(Slapshot-Tests)
endif()
