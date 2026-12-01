# The editor: a core library (editor state, agent protocol, exporter) that tests link, and the
# executable with the ImGui interface.
file(GLOB SLAPSHOT_EDITOR_CORE_SOURCES CONFIGURE_DEPENDS
	"${CMAKE_CURRENT_SOURCE_DIR}/src/EditorContext.*"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/AgentProtocol.*"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/Exporter.*"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/Gizmo2D.*"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/TilemapTools.*")

add_library(Slapshot-EditorCore STATIC ${SLAPSHOT_EDITOR_CORE_SOURCES})
slapshot_set_compile_options(Slapshot-EditorCore)
target_include_directories(Slapshot-EditorCore PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(Slapshot-EditorCore PUBLIC Slapshot::Slapshot)
# Development builds find the runtime in the build tree when it is not beside the editor.
target_compile_definitions(Slapshot-EditorCore PRIVATE SS_RUNTIME_EXECUTABLE="$<TARGET_FILE:Slapshot-Runtime>")
add_dependencies(Slapshot-EditorCore Slapshot-Runtime)

# The editor executable (ImGui interface).
file(GLOB SLAPSHOT_EDITOR_UI_SOURCES CONFIGURE_DEPENDS
	"${CMAKE_CURRENT_SOURCE_DIR}/src/EditorLayer.*"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/EditorApp.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/AgentServer.*"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/ImGui/*.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/ImGui/*.h"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/Panels/*.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/Panels/*.h")
if(SLAPSHOT_PLATFORM STREQUAL "macOS")
	list(APPEND SLAPSHOT_EDITOR_UI_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/src/ImGui/MetalImGuiBackend.mm")
	set_source_files_properties("${CMAKE_CURRENT_SOURCE_DIR}/src/ImGui/MetalImGuiBackend.mm" PROPERTIES COMPILE_FLAGS "-fobjc-arc")
endif()

add_executable(Slapshot-Editor ${SLAPSHOT_EDITOR_UI_SOURCES})
slapshot_set_compile_options(Slapshot-Editor)
target_link_libraries(Slapshot-Editor PRIVATE Slapshot-EditorCore slapshot_imgui)
if(SLAPSHOT_HAS_NHL94)
	target_link_libraries(Slapshot-Editor PRIVATE Slapshot-NHL94)
	target_compile_definitions(Slapshot-Editor PRIVATE SS_HAS_NHL94)
endif()
set_target_properties(Slapshot-Editor PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
