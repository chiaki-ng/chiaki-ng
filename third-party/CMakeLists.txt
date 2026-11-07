if(NOT CHIAKI_USE_SYSTEM_CURL) 
	##################
	# libcurl (with experimental WebSocket support enabled)
	##################
	set(BUILD_CURL_EXE OFF)
	set(BUILD_SHARED_LIBS OFF)
	set(BUILD_STATIC_LIBS ON)
	set(BUILD_TESTING OFF)
	set(BUILD_EXAMPLES OFF)
	set(CURL_DISABLE_INSTALL ON)
	set(HTTP_ONLY ON)
	set(ENABLE_WEBSOCKETS ON)
	set(CHIAKI_CURL_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/curl")
if(WIN32)
	include("${PROJECT_SOURCE_DIR}/cmake/CurlSchannelAia.cmake")
	set(USE_SSLEAY ON)
	set(CURL_USE_SCHANNEL ON)
endif()
	find_package(PkgConfig QUIET)
	if (PKG_CONFIG_FOUND)
		pkg_check_modules(PkgLibIdn2 IMPORTED_TARGET GLOBAL libidn2)
	endif ()

	if (PkgLibIdn2_FOUND)
		set(LIBIDN2_INCLUDE_DIR ${PkgLibIdn2_INCLUDE_DIRS} CACHE FILEPATH "libidn2 include path")
		set(LIBIDN2_LIBRARIES ${PkgLibIdn2_LIBRARIES} CACHE STRING "libidn2 libraries")
		set(LIBIDN2_VERSION ${PkgLibIdn2_VERSION})
		add_library(Libidn2::Libidn2 ALIAS PkgConfig::PkgLibIdn2)
		set(Libidn2_FOUND ON)
	endif()
	add_subdirectory("${CHIAKI_CURL_SOURCE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/curl")
	# Exported library is CURL::libcurl_static
	# The core's export names every target it links, so curl has to be in an export set
	# too. The component is left out of normal installs, so nothing here is installed.
	install(TARGETS libcurl_static EXPORT ChiakiBundledCurl
		ARCHIVE DESTINATION lib COMPONENT chiaki-bundled-curl EXCLUDE_FROM_ALL)
	install(EXPORT ChiakiBundledCurl NAMESPACE CURL:: DESTINATION lib/cmake/chiaki-bundled-curl
		COMPONENT chiaki-bundled-curl EXCLUDE_FROM_ALL)
endif()

if(CHIAKI_ENABLE_STEAM_SHORTCUT)
	add_subdirectory(cpp-steam-tools)
endif()
