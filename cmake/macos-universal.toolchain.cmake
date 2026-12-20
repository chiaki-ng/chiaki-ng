# Builds the app for one processor with the libraries of scripts/macos/build-deps.sh in place of
# Homebrew's. scripts/macos/build-universal.sh does this for both and joins them.
#
#   -DCMAKE_TOOLCHAIN_FILE=cmake/macos-universal.toolchain.cmake
#   -DCHIAKI_MACOS_DEPS=<folder of build-deps.sh>
#   -DCMAKE_OSX_ARCHITECTURES=arm64 or x86_64

list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES CHIAKI_MACOS_DEPS)

if(NOT EXISTS "${CHIAKI_MACOS_DEPS}/target")
	message(FATAL_ERROR "CHIAKI_MACOS_DEPS has to name a folder made by scripts/macos/build-deps.sh")
endif()
if(NOT CMAKE_OSX_ARCHITECTURES MATCHES "^(arm64|x86_64)$")
	message(FATAL_ERROR "CMAKE_OSX_ARCHITECTURES has to be arm64 or x86_64, one at a time: the core library picks its NEON code by it")
endif()

file(STRINGS "${CHIAKI_MACOS_DEPS}/target" chiaki_macos_target LIMIT_COUNT 1)
set(CMAKE_OSX_DEPLOYMENT_TARGET "${chiaki_macos_target}" CACHE STRING "Minimum OS X deployment version" FORCE)

set(chiaki_macos_prefix "${CHIAKI_MACOS_DEPS}/${CMAKE_OSX_ARCHITECTURES}")
set(CMAKE_PREFIX_PATH "${chiaki_macos_prefix};${CHIAKI_MACOS_DEPS}/qt")
# Nothing installed on this Mac may be found by accident
set(CMAKE_IGNORE_PREFIX_PATH "/opt/homebrew;/usr/local;/opt/local;/sw")
set(ENV{PKG_CONFIG_LIBDIR} "${chiaki_macos_prefix}/lib/pkgconfig")
set(ENV{PKG_CONFIG_PATH} "")

# An API newer than the target is an error, unless it is checked for at run time
set(CMAKE_C_FLAGS_INIT "-Werror=unguarded-availability")
set(CMAKE_OBJC_FLAGS_INIT "-Werror=unguarded-availability")

# LLVM's C++ library in place of the one in macOS, which has parts of C++23 only from 13.3 on
foreach(language CXX OBJCXX)
	set(CMAKE_${language}_FLAGS_INIT "-Werror=unguarded-availability -nostdinc++ -isystem \"${CHIAKI_MACOS_DEPS}/libcxx/include/c++/v1\"")
	set(CMAKE_${language}_STANDARD_LIBRARIES "-nostdlib++ \"${CHIAKI_MACOS_DEPS}/libcxx/lib/libc++.a\" -lc++abi")
endforeach()
