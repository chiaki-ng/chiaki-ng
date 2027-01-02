# Writes buildinfo.h with the commit the app is built from, as the logs show it: run on every build, and the
# header changes only when the commit does. Builds from a tarball name none, unless CHIAKI_GIT_COMMIT does.
# Called as: cmake -DSOURCE_DIR=... -DOUTPUT=... [-DCHIAKI_GIT_COMMIT=...] -P BuildInfo.cmake
set(commit "${CHIAKI_GIT_COMMIT}")
if(NOT commit)
	find_package(Git QUIET)
	if(GIT_FOUND)
		# safe.directory: a container building a checkout it doesn't own, as the AppImage build does
		execute_process(COMMAND "${GIT_EXECUTABLE}" -c safe.directory=* -C "${SOURCE_DIR}" rev-parse --short=8 HEAD
			OUTPUT_VARIABLE commit OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET RESULT_VARIABLE failed)
		if(failed)
			set(commit "")
		elseif(commit)
			execute_process(COMMAND "${GIT_EXECUTABLE}" -c safe.directory=* -C "${SOURCE_DIR}" diff --quiet HEAD --
				RESULT_VARIABLE modified ERROR_QUIET)
			if(modified EQUAL 1)
				string(APPEND commit "-modified")
			endif()
		endif()
	endif()
endif()
set(content "#pragma once\n#define CHIAKI_GIT_COMMIT \"${commit}\"\n")
if(EXISTS "${OUTPUT}")
	file(READ "${OUTPUT}" previous)
endif()
if(NOT content STREQUAL "${previous}")
	file(WRITE "${OUTPUT}" "${content}")
endif()
