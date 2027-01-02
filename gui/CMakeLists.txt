
set(CMAKE_INCLUDE_CURRENT_DIR ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

if(APPLE)
	enable_language(OBJCXX)
endif()

find_package(Qt6 REQUIRED COMPONENTS Core Gui Concurrent Svg Qml Quick Widgets)
if(Qt6_VERSION VERSION_GREATER_EQUAL "6.10.0")
	find_package(Qt6 REQUIRED COMPONENTS GuiPrivate)
endif()

find_package(Qt6 COMPONENTS WebEngineQuick)
find_package(Qt6 COMPONENTS DBus)

if(WIN32)
	add_definitions(-DWIN32_LEAN_AND_MEAN)
endif()

set(SOURCE_FILES
	include/exception.h
	src/main.cpp
	include/chiakitypes.h
	src/chiakitypes.cpp
	include/videodecoder.h
	src/videodecoder.cpp
	include/corestores.h
	src/corestores.cpp
	include/psnservice.h
	src/psnservice.cpp
	include/psnmessages.h
	src/psnmessages.cpp
	include/psnfriends.h
	src/psnfriends.cpp
	include/psninvite.h
	src/psninvite.cpp
	include/psnalerts.h
	src/psnalerts.cpp
	include/psnsocial.h
	src/psnsocial.cpp
	include/corelibrary.h
	src/corelibrary.cpp
	include/clicommands.h
	src/clicommands.cpp
	include/consoleaddresses.h
	src/consoleaddresses.cpp
	include/discoverymanager.h
	src/discoverymanager.cpp
	include/streamsession.h
	src/streamsession.cpp
	include/sessionlog.h
	src/sessionlog.cpp
	include/appversion.h
	src/appversion.cpp
	include/settings.h
	src/settings.cpp
	include/settingswrite.h
	include/savedaccounts.h
	src/savedaccounts.cpp
	include/accountchanges.h
	src/accountchanges.cpp
	include/host.h
	src/host.cpp
	res/resources.qrc
	include/controllermanager.h
	include/controllerartwork.h
	include/controllermapper.h
	include/controllerpreferences.h
	include/playerbuttons.h
	include/errorreport.h
	include/language.h
	include/loghistory.h
	include/logredactor.h
	include/qmllogs.h
	src/controllermanager.cpp
	src/controllerartwork.cpp
	src/controllermapper.cpp
	src/controllerpreferences.cpp
	src/playerbuttons.cpp
	src/errorreport.cpp
	src/language.cpp
	src/loghistory.cpp
	src/logredactor.cpp
	src/qmllogs.cpp
	src/privatedetails.cpp
	src/hapticroute.cpp
	include/couchseats.h
	src/couchseats.cpp
	include/streamplayers.h
	src/streamplayers.cpp
	include/psnaccountid.h
	src/psnaccountid.cpp
	include/psntoken.h
	src/psntoken.cpp
	include/psnqrsignin.h
	src/psnqrsignin.cpp
	include/jsonrequester.h
	src/jsonrequester.cpp
	include/updatecheck.h
	src/updatecheck.cpp
	src/qml/qml.qrc
	include/qmlmainwindow.h
	src/qmlmainwindow.cpp
	include/qmlbackend.h
	src/qmlbackend.cpp
	src/qmlbackendlibrary.cpp
	src/qmlbackendaccounts.cpp
	include/consolelist.h
	src/consolelist.cpp
	include/consolewait.h
	src/consolewait.cpp
	include/launchrequest.h
	src/launchrequest.cpp
	include/linkserver.h
	src/linkserver.cpp
	include/invitationlist.h
	include/qmlcontroller.h
	src/qmlcontroller.cpp
	include/qmlsettings.h
	src/qmlsettings.cpp
	include/qmlsvgprovider.h
	src/qmlsvgprovider.cpp
	include/qmlqrprovider.h
	src/qmlqrprovider.cpp
	include/displayhdr.h
	src/displayhdr.cpp
	include/audiodevice.h
	src/audiodevice.cpp
	include/hapticblocks.h
	include/hapticrumble.h
	src/hapticrumble.cpp
	include/rumbleplayer.h
	src/rumbleplayer.cpp
	include/dualsensewave.h
	src/dualsensewave.cpp
	include/hidkeyboard.h
	src/hidkeyboard.cpp
	include/lightmeter.h
	include/menuhandle.h
	src/lightmeter.cpp
	include/signinrenewal.h
	src/signinrenewal.cpp
	include/keepuntil.h
	include/streamlifecycle.h
	src/streamlifecycle.cpp
	include/stickinput.h
	src/stickinput.cpp
	src/playfailure.cpp
	include/partyvoicemachine.h
	src/partyvoicemachine.cpp
	include/microphoneclaim.h
	src/microphoneclaim.cpp
	src/partyvisits.cpp
	src/partyvoice.cpp
	src/partyvoicecore.cpp
	include/partyvoicestream.h
	src/partyvoicestream.cpp
	include/partyvoicecore.h
	src/voiceaudio.cpp
	include/echocanceller.h
	src/echocanceller.cpp
	include/partyvisits.h
	include/partyvoice.h
	include/voiceaudio.h
	include/sharedsound.h
	src/streamhistory.cpp
	src/statspanel.cpp
	include/systemdinhibit.h
	src/systemdinhibit.cpp
	)
set(RESOURCE_FILES "")

# A version with a tag, such as 2.0.0-beta, has the icons with the BETA badge
if(CHIAKI_VERSION_TAG)
	set(CHIAKI_ICON_DIR "${CMAKE_CURRENT_SOURCE_DIR}/beta")
else()
	set(CHIAKI_ICON_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
endif()

if(APPLE)
	list(APPEND RESOURCE_FILES "${CHIAKI_ICON_DIR}/chiaking.icns")
	if(CHIAKI_PARTY_VOICE)
		list(APPEND RESOURCE_FILES "${CMAKE_SOURCE_DIR}/LICENSES/party-voice-libraries.txt")
	endif()
elseif(WIN32)
	configure_file(
		${CMAKE_CURRENT_SOURCE_DIR}/chiaking.rc.in
		${CMAKE_CURRENT_SOURCE_DIR}/chiaking.rc
		@ONLY)
	list(APPEND RESOURCE_FILES "chiaking.rc")
endif()

if(CHIAKI_ENABLE_STEAMDECK_NATIVE AND LINUX)
	list(APPEND SOURCE_FILES
		include/sdinputcontext.h
		src/sdinputcontext.cpp
	)
endif()

if(APPLE)
	list(APPEND SOURCE_FILES
		include/macMicPermission.h
		src/macMicPermission.m
		src/displayhdr_mac.m
		include/macWakeSleep.h
		src/macWakeSleep.cpp
	)
elseif(WIN32)
	list(APPEND SOURCE_FILES
		include/windowsWakeSleep.h
		src/windowsWakeSleep.cpp
	)
endif()

add_executable(chiaki WIN32
		${RESOURCE_FILES}
		${SOURCE_FILES}
)
target_include_directories(chiaki PRIVATE include)

# The commit the logs name, read again on every build
set(CHIAKI_GIT_COMMIT "" CACHE STRING "Commit the logs name, for builds from outside a git checkout")
add_custom_target(chiaki-buildinfo
	COMMAND "${CMAKE_COMMAND}" "-DSOURCE_DIR=${PROJECT_SOURCE_DIR}" "-DOUTPUT=${CMAKE_CURRENT_BINARY_DIR}/buildinfo/buildinfo.h"
		"-DCHIAKI_GIT_COMMIT=${CHIAKI_GIT_COMMIT}" -P "${PROJECT_SOURCE_DIR}/cmake/BuildInfo.cmake"
	BYPRODUCTS "${CMAKE_CURRENT_BINARY_DIR}/buildinfo/buildinfo.h"
	VERBATIM)
add_dependencies(chiaki chiaki-buildinfo)
target_include_directories(chiaki PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/buildinfo")
target_compile_features(chiaki PRIVATE cxx_std_23)
if(CHIAKI_VERSION_TAG)
	target_compile_definitions(chiaki PRIVATE CHIAKI_BETA_ICON)
endif()

# Draws the sign-in QR code
add_library(qrcodegen STATIC "${CMAKE_CURRENT_SOURCE_DIR}/../third-party/qrcodegen/qrcodegen.cpp")
target_include_directories(qrcodegen PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/../third-party/qrcodegen")
target_compile_features(qrcodegen PRIVATE cxx_std_17)
target_link_libraries(chiaki qrcodegen)

add_library(placebo-libav-impl src/libav_impl.c)
target_link_libraries(placebo-libav-impl PkgConfig::LIBPLACEBO FFMPEG::avcodec FFMPEG::avutil FFMPEG::avformat)
target_link_libraries(chiaki PkgConfig::LIBPLACEBO placebo-libav-impl)

target_link_libraries(chiaki libchiaking::default_platform libchiaking::chiaki_ng libchiaking::libchiaking libchiaking::media_opus)

target_link_libraries(chiaki Qt::Core Qt::Gui Qt::GuiPrivate Qt::Concurrent Qt::Svg Qt::Qml Qt::Quick Qt::Widgets)
if (${Qt6DBus_FOUND} AND NOT WIN32)
	target_link_libraries(chiaki Qt::DBus)
if (NOT APPLE)
	target_compile_definitions(chiaki PRIVATE CHIAKI_HAVE_DBUS)
endif()
endif()
if (${Qt6WebEngineQuick_FOUND})
	target_link_libraries(chiaki Qt::WebEngineQuick)
	target_compile_definitions(chiaki PRIVATE CHIAKI_HAVE_WEBENGINE)
endif()
target_link_libraries(chiaki SDL3::SDL3)
if(CHIAKI_ENABLE_SPEEX)
  target_link_libraries(chiaki PkgConfig::SpeexDSP)
  target_compile_definitions(chiaki PRIVATE CHIAKI_GUI_ENABLE_SPEEX)
endif()
if(CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER)
	target_compile_definitions(chiaki PRIVATE CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER)
	# An unpatched SDL would send the waveform commands to the controller as an effects report
	if(CHIAKI_DUALSENSE_BT_HAPTICS)
		target_compile_definitions(chiaki PRIVATE CHIAKI_DUALSENSE_BT_HAPTICS)
	endif()
endif()
if(CHIAKI_ENABLE_SETSU)
	target_link_libraries(chiaki setsu)
	target_compile_definitions(chiaki PRIVATE CHIAKI_GUI_ENABLE_SETSU)
endif()
if(CHIAKI_ENABLE_STEAMDECK_NATIVE)
	target_link_libraries(chiaki sdeck)
	target_compile_definitions(chiaki PRIVATE QT_STATICPLUGIN CHIAKI_GUI_ENABLE_STEAMDECK_NATIVE)
endif()
if(CHIAKI_ENABLE_STEAM_SHORTCUT)
	target_link_libraries(chiaki cpp-steam-tools)
	target_compile_definitions(chiaki PRIVATE CHIAKI_GUI_ENABLE_STEAM_SHORTCUT)
endif()
if(APPLE)
	target_link_libraries(chiaki "-framework AVFoundation" "-framework IOKit" "-framework AppKit")
elseif(WIN32)
	target_link_libraries(chiaki dxgi)
endif()

# set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -fanalyzer")
set_target_properties(chiaki PROPERTIES
		MACOSX_BUNDLE TRUE
		MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/MacOSXBundleInfo.plist.in"
		MACOSX_BUNDLE_BUNDLE_NAME chiaki-ng
		MACOSX_BUNDLE_BUNDLE_VERSION ${CHIAKI_VERSION_NUMBER}
		MACOSX_BUNDLE_COPYRIGHT "thestr4ng3r (AGPLv3)"
		MACOSX_BUNDLE_GUI_IDENTIFIER "org.streetpea.chiaking"
		MACOSX_BUNDLE_ICON_FILE chiaking.icns
		RESOURCE "${RESOURCE_FILES}")

install(TARGETS chiaki
		RUNTIME DESTINATION bin
		BUNDLE DESTINATION bin)
install(FILES chiaking.desktop DESTINATION share/applications)
if(CHIAKI_PARTY_VOICE)
	install(FILES "${CMAKE_SOURCE_DIR}/LICENSES/party-voice-libraries.txt" DESTINATION share/licenses/chiaki-ng)
endif()
install(FILES "${CHIAKI_ICON_DIR}/chiaking.png" DESTINATION share/icons/hicolor/512x512/apps)
if(CHIAKI_VERSION_TAG)
	install(FILES "${CHIAKI_ICON_DIR}/chiaking.svg" DESTINATION share/icons/hicolor/scalable/apps)
else()
	install(FILES res/chiaking.svg DESTINATION share/icons/hicolor/scalable/apps)
endif()
install(FILES io.github.streetpea.Chiaki4deck.appdata.xml DESTINATION share/metainfo)

add_subdirectory(translations)
