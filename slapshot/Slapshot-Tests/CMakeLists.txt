file(GLOB_RECURSE SLAPSHOT_TEST_SOURCES CONFIGURE_DEPENDS
	"${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/*.h")

if(SLAPSHOT_DEV_EXCLUDE)
	list(FILTER SLAPSHOT_TEST_SOURCES EXCLUDE REGEX "${SLAPSHOT_DEV_EXCLUDE}")
endif()
add_executable(Slapshot-Tests ${SLAPSHOT_TEST_SOURCES})
slapshot_set_compile_options(Slapshot-Tests)
target_include_directories(Slapshot-Tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
# slapshot_lua: the scripting tests call the Lua C API directly.
target_link_libraries(Slapshot-Tests PRIVATE Slapshot::Slapshot slapshot_lua doctest::doctest)
if(TARGET Slapshot-EditorCore)
	target_link_libraries(Slapshot-Tests PRIVATE Slapshot-EditorCore)
	target_compile_definitions(Slapshot-Tests PRIVATE SS_HAS_EDITOR SS_RUNTIME_EXECUTABLE="$<TARGET_FILE:Slapshot-Runtime>")
	if(TARGET Slapshot-Editor)
		target_compile_definitions(Slapshot-Tests PRIVATE SS_EDITOR_EXECUTABLE="$<TARGET_FILE:Slapshot-Editor>")
		add_dependencies(Slapshot-Tests Slapshot-Editor)
	endif()
endif()
if(SLAPSHOT_HAS_NHL94)
	target_link_libraries(Slapshot-Tests PRIVATE Slapshot-NHL94)
	target_compile_definitions(Slapshot-Tests PRIVATE SS_HAS_NHL94)
endif()
target_compile_definitions(Slapshot-Tests PRIVATE
	SS_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data"
	SS_TEST_TEMP_DIR="${CMAKE_CURRENT_BINARY_DIR}/tmp"
	SS_PROJECTS_DIR="${CMAKE_SOURCE_DIR}/Projects"
	SS_REPOSITORY_ROOT="${CMAKE_SOURCE_DIR}/..")

add_test(NAME Slapshot-Tests COMMAND Slapshot-Tests WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")
set_tests_properties(Slapshot-Tests PROPERTIES TIMEOUT 1800)
