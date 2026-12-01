# The runtime that exported games ship (no editor code).
add_executable(Slapshot-Runtime src/RuntimeApp.cpp)
slapshot_set_compile_options(Slapshot-Runtime)
target_link_libraries(Slapshot-Runtime PRIVATE Slapshot::Slapshot)
if(SLAPSHOT_HAS_NHL94)
	target_link_libraries(Slapshot-Runtime PRIVATE Slapshot-NHL94)
	target_compile_definitions(Slapshot-Runtime PRIVATE SS_HAS_NHL94)
endif()
set_target_properties(Slapshot-Runtime PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
