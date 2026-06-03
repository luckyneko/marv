# marv_set_warnings(<target>)
#
# Apply the project's warnings-as-errors policy to a target. Centralised so
# the library, tests, and benchmarks share one definition. Warnings are
# errors on every supported compiler — a change that introduces a warning is
# not done.
function(marv_set_warnings target)
	if(MSVC)
		string(REGEX REPLACE "/W[0-4]" "" CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS}")
		target_compile_options(${target} PRIVATE /WX /W4)
	else()
		target_compile_options(${target} PRIVATE -Werror -Wall -Wextra)
	endif()
endfunction()
