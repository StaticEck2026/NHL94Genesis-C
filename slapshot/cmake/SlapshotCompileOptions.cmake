# Compile options shared by every first-party Slapshot target.
function(slapshot_set_compile_options target)
	target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
	if(SLAPSHOT_WARNINGS_AS_ERRORS)
		target_compile_options(${target} PRIVATE -Werror)
	endif()
	target_compile_definitions(${target} PRIVATE
		$<$<CONFIG:Debug>:SS_DEBUG>
		$<$<CONFIG:Release>:SS_RELEASE>
		$<$<CONFIG:RelWithDebInfo>:SS_RELEASE>)
	if(SLAPSHOT_DIST)
		target_compile_definitions(${target} PRIVATE SS_DIST)
	endif()
	if(SLAPSHOT_SANITIZE)
		target_compile_options(${target} PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
		target_link_options(${target} PRIVATE -fsanitize=address,undefined)
	endif()
endfunction()
