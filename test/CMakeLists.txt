find_package(Qt6 REQUIRED COMPONENTS Core Test)

function(chiaki_test name)
	# appversion.cpp: the logs' first line, which several of the app's files write
	add_executable(${name} ${ARGN} ../gui/src/appversion.cpp)
	add_dependencies(${name} chiaki-buildinfo)
	target_include_directories(${name} PRIVATE "${CMAKE_BINARY_DIR}/gui/buildinfo")
	set_target_properties(${name} PROPERTIES AUTOMOC ON)
	target_compile_features(${name} PRIVATE cxx_std_23)
	target_include_directories(${name} PRIVATE ../gui/include)
	target_link_libraries(${name} Qt::Core Qt::Test libchiaking::default_platform libchiaking::chiaki_ng libchiaking::libchiaking)
	add_test(NAME ${name} COMMAND ${name})
endfunction()

chiaki_test(chiaki-corestores-test corestores_test.cpp ../gui/src/corestores.cpp)

find_package(Qt6 REQUIRED COMPONENTS Network)
chiaki_test(chiaki-consoleaddresses-test consoleaddresses_test.cpp ../gui/src/consoleaddresses.cpp ../gui/src/host.cpp ../gui/src/chiakitypes.cpp)
target_link_libraries(chiaki-consoleaddresses-test Qt::Network)

find_package(Qt6 REQUIRED COMPONENTS Gui Quick)
chiaki_test(chiaki-menuhandle-test menuhandle_test.cpp)
chiaki_test(chiaki-dualsensewave-test dualsensewave_test.cpp ../gui/src/dualsensewave.cpp)
chiaki_test(chiaki-haptics-test haptics_test.cpp ../gui/src/hapticrumble.cpp)
chiaki_test(chiaki-stickinput-test stickinput_test.cpp ../gui/src/stickinput.cpp ../gui/src/hidkeyboard.cpp ../gui/src/chiakitypes.cpp)
chiaki_test(chiaki-controllermapper-test controllermapper_test.cpp ../gui/src/controllermapper.cpp ../gui/src/controllerartwork.cpp
	../gui/src/chiakitypes.cpp ../gui/include/controllermapper.h)
# A player's own buttons, on top of the controller's
chiaki_test(chiaki-playerbuttons-test playerbuttons_test.cpp ../gui/src/playerbuttons.cpp ../gui/src/chiakitypes.cpp ../gui/include/playerbuttons.h)
chiaki_test(chiaki-controllerpreferences-test controllerpreferences_test.cpp ../gui/src/controllerpreferences.cpp)
chiaki_test(chiaki-logredactor-test logredactor_test.cpp ../gui/src/logredactor.cpp ../gui/src/loghistory.cpp ../gui/src/errorreport.cpp)
chiaki_test(chiaki-hapticroute-test hapticroute_test.cpp ../gui/src/hapticroute.cpp)
chiaki_test(chiaki-couchseats-test couchseats_test.cpp ../gui/src/couchseats.cpp)
chiaki_test(chiaki-lightmeter-test lightmeter_test.cpp ../gui/src/lightmeter.cpp)
target_link_libraries(chiaki-lightmeter-test PkgConfig::LIBPLACEBO)
chiaki_test(chiaki-qrprovider-test qrprovider_test.cpp ../gui/src/qmlqrprovider.cpp)
target_link_libraries(chiaki-qrprovider-test Qt::Gui Qt::Quick qrcodegen)
set_tests_properties(chiaki-qrprovider-test PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)
chiaki_test(chiaki-uiscale-test uiscale_test.cpp)
target_link_libraries(chiaki-uiscale-test Qt::Gui Qt::Quick)
set_tests_properties(chiaki-uiscale-test PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)

chiaki_test(chiaki-videodecoder-test videodecoder_test.cpp ../gui/src/videodecoder.cpp ../gui/src/chiakitypes.cpp)
target_link_libraries(chiaki-videodecoder-test FFMPEG::avcodec FFMPEG::avutil)

chiaki_test(chiaki-streamlifecycle-test streamlifecycle_test.cpp ../gui/src/streamlifecycle.cpp)

chiaki_test(chiaki-signinrenewal-test signinrenewal_test.cpp ../gui/src/signinrenewal.cpp ../gui/include/signinrenewal.h)

chiaki_test(chiaki-psnfriends-test psnfriends_test.cpp fakepsnservice.h ../gui/src/psnservice.cpp ../gui/src/psnfriends.cpp ../gui/src/psninvite.cpp ../gui/include/psnfriends.h ../gui/include/psninvite.h)
chiaki_test(chiaki-psnalerts-test psnalerts_test.cpp fakepsnservice.h ../gui/src/psnservice.cpp ../gui/src/psnmessages.cpp ../gui/src/psnalerts.cpp
	../gui/include/psnmessages.h ../gui/include/psnalerts.h)
chiaki_test(chiaki-psnsocial-test psnsocial_test.cpp fakepsnservice.h ../gui/src/psnservice.cpp ../gui/src/psnfriends.cpp ../gui/src/psninvite.cpp ../gui/src/psnmessages.cpp
	../gui/src/psnalerts.cpp ../gui/include/psnalerts.h ../gui/src/psnsocial.cpp ../gui/include/psnfriends.h ../gui/include/psninvite.h ../gui/include/psnmessages.h ../gui/include/psnsocial.h)
chiaki_test(chiaki-psnservice-test psnservice_test.cpp ../gui/src/psnservice.cpp)
target_link_libraries(chiaki-psnservice-test Qt::Network)
chiaki_test(chiaki-psnmessages-test psnmessages_test.cpp fakepsnservice.h ../gui/src/psnservice.cpp ../gui/src/psnmessages.cpp ../gui/include/psnmessages.h)
chiaki_test(chiaki-psnmessages-walk-test psnmessages_walk_test.cpp fakepsnservice.h ../gui/src/psnservice.cpp ../gui/src/psnmessages.cpp ../gui/include/psnmessages.h)

chiaki_test(chiaki-playfailure-test playfailure_test.cpp ../gui/src/playfailure.cpp)

chiaki_test(chiaki-partyvoicemachine-test partyvoicemachine_test.cpp ../gui/src/partyvoicemachine.cpp ../gui/src/microphoneclaim.cpp)
find_package(Qt6 REQUIRED COMPONENTS Concurrent)
chiaki_test(chiaki-partyvoice-test partyvoice_test.cpp ../gui/src/partyvoice.cpp ../gui/src/partyvisits.cpp ../gui/src/partyvoicemachine.cpp
	../gui/src/voiceaudio.cpp ../gui/src/echocanceller.cpp ../gui/src/audiodevice.cpp ../gui/include/partyvoice.h ../gui/include/partyvisits.h ../gui/include/voiceaudio.h)
target_link_libraries(chiaki-partyvoice-test SDL3::SDL3)
if(CHIAKI_ENABLE_SPEEX)
	target_link_libraries(chiaki-partyvoice-test PkgConfig::SpeexDSP)
	target_compile_definitions(chiaki-partyvoice-test PRIVATE CHIAKI_GUI_ENABLE_SPEEX)
endif()
set_tests_properties(chiaki-partyvoice-test PROPERTIES ENVIRONMENT "SDL_AUDIODRIVER=dummy")
if(CHIAKI_PARTY_VOICE)
	add_executable(chiaki-peerconnection-test peerconnection_test.cpp)
	target_compile_features(chiaki-peerconnection-test PRIVATE cxx_std_23)
	target_link_libraries(chiaki-peerconnection-test libchiaking_webrtc)
	add_test(NAME chiaki-peerconnection-test COMMAND chiaki-peerconnection-test)
endif()

# The real session on the core's scripted link, so no console is needed. Keeps its settings in a
# temporary folder: the app's own would otherwise be read and written.
chiaki_test(chiaki-streamsession-test streamsession_test.cpp
	../gui/src/rumbleplayer.cpp
	../gui/include/rumbleplayer.h
	../gui/src/chiakitypes.cpp
	../gui/src/controllermanager.cpp
	../gui/src/hapticrumble.cpp
	../gui/src/audiodevice.cpp
	../gui/src/controllerartwork.cpp
	../gui/src/controllermapper.cpp
	../gui/src/controllerpreferences.cpp
	../gui/src/playerbuttons.cpp
	../gui/src/loghistory.cpp
	../gui/src/logredactor.cpp
	../gui/src/privatedetails.cpp
	../gui/src/dualsensewave.cpp
	../gui/src/corelibrary.cpp
	../gui/src/corestores.cpp
	../gui/src/host.cpp
	../gui/src/sessionlog.cpp
	../gui/src/settings.cpp ../gui/src/savedaccounts.cpp
	../gui/src/hidkeyboard.cpp
	../gui/src/stickinput.cpp
	../gui/src/hapticroute.cpp
	../gui/src/playfailure.cpp
	../gui/src/streamhistory.cpp
	../gui/src/microphoneclaim.cpp
	../gui/src/partyvoicestream.cpp
	../gui/src/partyvoice.cpp
	../gui/src/partyvoicemachine.cpp
	../gui/src/partyvisits.cpp
	../gui/src/voiceaudio.cpp
	../gui/src/echocanceller.cpp
	../gui/include/partyvoice.h
	../gui/include/partyvisits.h
	../gui/include/voiceaudio.h
	../gui/src/streamsession.cpp
	../gui/src/couchseats.cpp
	../gui/src/streamplayers.cpp
	../gui/include/streamplayers.h
	../gui/src/videodecoder.cpp
	../gui/include/controllermanager.h
	../gui/include/controllermapper.h
	../gui/include/corelibrary.h
	../gui/include/settings.h
	../gui/include/streamsession.h)
# The pretend DualSense there answers as one on a patched SDL does
target_compile_definitions(chiaki-streamsession-test PRIVATE CHIAKI_VERSION="test" CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER CHIAKI_DUALSENSE_BT_HAPTICS
	STREAM_VIEW="${CMAKE_CURRENT_SOURCE_DIR}/../gui/src/qml/StreamView.qml")
if(APPLE)
	enable_language(OBJCXX)
	target_sources(chiaki-streamsession-test PRIVATE ../gui/src/macMicPermission.m)
	target_link_libraries(chiaki-streamsession-test "-framework AVFoundation")
endif()
find_package(Qt6 REQUIRED COMPONENTS Gui Qml)
target_link_libraries(chiaki-streamsession-test Qt::Gui Qt::Qml FFMPEG::avcodec FFMPEG::avutil SDL3::SDL3 libchiaking::media_opus)
if(CHIAKI_ENABLE_SPEEX)
	target_link_libraries(chiaki-streamsession-test PkgConfig::SpeexDSP)
	target_compile_definitions(chiaki-streamsession-test PRIVATE CHIAKI_GUI_ENABLE_SPEEX)
endif()
set_tests_properties(chiaki-streamsession-test PROPERTIES ENVIRONMENT "SDL_AUDIODRIVER=dummy;QT_QPA_PLATFORM=offscreen")

# Controllers made by SDL itself and its silent audio driver, so no hardware is needed
chiaki_test(chiaki-sdl-test sdl_test.cpp
	../gui/src/rumbleplayer.cpp
	../gui/include/rumbleplayer.h
	../gui/src/audiodevice.cpp
	../gui/src/chiakitypes.cpp
	../gui/src/controllermanager.cpp
	../gui/src/controllermapper.cpp
	../gui/include/controllermapper.h
	../gui/src/controllerartwork.cpp
	../gui/src/controllerpreferences.cpp
	../gui/src/hapticrumble.cpp
	../gui/src/dualsensewave.cpp
	../gui/include/controllermanager.h)
target_compile_definitions(chiaki-sdl-test PRIVATE CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER)
target_link_libraries(chiaki-sdl-test SDL3::SDL3)
set_tests_properties(chiaki-sdl-test PROPERTIES ENVIRONMENT "SDL_AUDIODRIVER=dummy")

# What the library shows and what a link may ask for, with settings in a temporary folder
find_package(Qt6 REQUIRED COMPONENTS Network Qml)
chiaki_test(chiaki-library-test library_test.cpp
	../gui/src/chiakitypes.cpp
	../gui/src/consolelist.cpp
	../gui/src/consolewait.cpp
	../gui/src/corestores.cpp
	../gui/src/host.cpp
	../gui/src/launchrequest.cpp
	../gui/src/linkserver.cpp
	../gui/src/controllerpreferences.cpp
	../gui/src/settings.cpp ../gui/src/savedaccounts.cpp
	../gui/include/consolewait.h
	../gui/include/launchrequest.h
	../gui/include/linkserver.h
	../gui/include/settings.h)
target_compile_definitions(chiaki-library-test PRIVATE TROPHY_ARRANGEMENT="${CMAKE_CURRENT_SOURCE_DIR}/../gui/src/qml/TrophyArrangement.js" CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER)
target_link_libraries(chiaki-library-test Qt::Gui Qt::Network Qt::Qml FFMPEG::avcodec FFMPEG::avutil SDL3::SDL3)

# The app's controllers with ones that SDL makes up
chiaki_test(chiaki-controller-test controller_test.cpp ../gui/src/chiakitypes.cpp ../gui/src/controllermanager.cpp
	../gui/src/controllermapper.cpp ../gui/src/controllerartwork.cpp ../gui/src/controllerpreferences.cpp ../gui/src/dualsensewave.cpp ../gui/src/hapticrumble.cpp
	../gui/src/qmlcontroller.cpp ../gui/include/qmlcontroller.h ../gui/include/controllermanager.h ../gui/include/controllermapper.h)
target_link_libraries(chiaki-controller-test Qt::Quick SDL3::SDL3)
set_tests_properties(chiaki-controller-test PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
target_compile_definitions(chiaki-controller-test PRIVATE CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER)

chiaki_test(chiaki-qmllogs-test qmllogs_test.cpp ../gui/src/qmllogs.cpp ../gui/src/privatedetails.cpp ../gui/src/logredactor.cpp
	../gui/src/loghistory.cpp ../gui/src/errorreport.cpp ../gui/src/sessionlog.cpp ../gui/src/settings.cpp ../gui/src/savedaccounts.cpp ../gui/src/controllerpreferences.cpp
	../gui/src/host.cpp ../gui/src/chiakitypes.cpp ../gui/src/corestores.cpp ../gui/include/qmllogs.h ../gui/include/settings.h)
target_link_libraries(chiaki-qmllogs-test Qt::Gui SDL3::SDL3)
target_compile_definitions(chiaki-qmllogs-test PRIVATE CHIAKI_VERSION="test" CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER)
set_tests_properties(chiaki-qmllogs-test PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# What the statistics over a stream are made of
find_package(Qt6 REQUIRED COMPONENTS Widgets)
chiaki_test(chiaki-statspanel-test statspanel_test.cpp ../gui/src/statspanel.cpp ../gui/src/streamhistory.cpp)
target_link_libraries(chiaki-statspanel-test Qt::Widgets)
set_tests_properties(chiaki-statspanel-test PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The app's real screens with a stand-in backend, driven with controller keys
find_package(Qt6 REQUIRED COMPONENTS Concurrent Qml QuickControls2 Svg Widgets)
if(Qt6_VERSION VERSION_GREATER_EQUAL "6.10.0")
	find_package(Qt6 REQUIRED COMPONENTS GuiPrivate)
endif()
add_executable(chiaki-ui-harness
	ui/mockbackend.h
	ui/mockbackend.cpp
	ui/mockplayers.h
	ui/mockplayers.cpp
	../gui/src/couchseats.cpp
	ui/mockvoice.h
	ui/mockvoice.cpp
	ui/uiharness.cpp
	../gui/src/chiakitypes.cpp
	../gui/src/controllermanager.cpp
	../gui/src/hapticrumble.cpp
	../gui/src/audiodevice.cpp
	../gui/src/controllerartwork.cpp
	../gui/src/controllermapper.cpp
	../gui/src/controllerpreferences.cpp
	../gui/src/playerbuttons.cpp
	../gui/src/errorreport.cpp
	../gui/src/language.cpp
	../gui/src/loghistory.cpp
	../gui/src/logredactor.cpp
	../gui/src/privatedetails.cpp
	../gui/src/qmllogs.cpp
	../gui/src/dualsensewave.cpp
	../gui/src/corelibrary.cpp
	../gui/src/corestores.cpp
	../gui/src/host.cpp
	../gui/src/psnfriends.cpp
	../gui/src/psninvite.cpp
	../gui/src/psnmessages.cpp
	../gui/src/psnservice.cpp
	../gui/src/psnalerts.cpp
	../gui/src/psnsocial.cpp
	../gui/src/qmlqrprovider.cpp
	../gui/src/qmlsettings.cpp
	../gui/src/qmlsvgprovider.cpp
	../gui/src/sessionlog.cpp
	../gui/src/settings.cpp ../gui/src/savedaccounts.cpp
	../gui/src/streamlifecycle.cpp
	../gui/src/partyvisits.cpp
	../gui/src/partyvoice.cpp
	../gui/src/partyvoicemachine.cpp
	../gui/include/partyvisits.h
	../gui/include/partyvoice.h
	../gui/include/controllermanager.h
	../gui/include/controllermapper.h
	../gui/include/corelibrary.h
	../gui/include/psnfriends.h
	../gui/include/psninvite.h
	../gui/include/psnmessages.h
	../gui/include/psnalerts.h
	../gui/include/psnsocial.h
	../gui/include/qmllogs.h
	../gui/include/qmlsettings.h
	../gui/include/settings.h
	../gui/src/qml/qml.qrc
	../gui/res/resources.qrc)
set_target_properties(chiaki-ui-harness PROPERTIES AUTOMOC ON AUTORCC ON)
target_compile_features(chiaki-ui-harness PRIVATE cxx_std_23)
target_include_directories(chiaki-ui-harness PRIVATE ui ../gui/include)
target_compile_definitions(chiaki-ui-harness PRIVATE CHIAKI_VERSION="test" CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER)
target_sources(chiaki-ui-harness PRIVATE ../gui/src/appversion.cpp)
add_dependencies(chiaki-ui-harness chiaki-buildinfo)
target_include_directories(chiaki-ui-harness PRIVATE "${CMAKE_BINARY_DIR}/gui/buildinfo")
target_link_libraries(chiaki-ui-harness Qt::Concurrent Qt::Core Qt::GuiPrivate Qt::Network Qt::Qml Qt::Quick Qt::QuickControls2 Qt::Svg Qt::Widgets
	libchiaking::default_platform libchiaking::chiaki_ng libchiaking::libchiaking PkgConfig::LIBPLACEBO
	FFMPEG::avcodec FFMPEG::avutil SDL3::SDL3 qrcodegen)
add_test(NAME chiaki-ui-load COMMAND chiaki-ui-harness --load-all)
foreach(shard RANGE 3)
	add_test(NAME chiaki-ui-navigation-${shard} COMMAND ${CMAKE_COMMAND} -DHARNESS=$<TARGET_FILE:chiaki-ui-harness> -DSHARDS=4 -DSHARD=${shard}
		-DPATHS=${CMAKE_CURRENT_SOURCE_DIR}/ui/navigation.txt -P ${CMAKE_CURRENT_SOURCE_DIR}/ui/run_navigation.cmake)
	set_tests_properties(chiaki-ui-navigation-${shard} PROPERTIES SKIP_REGULAR_EXPRESSION "SKIPPED: no graphics")
	add_test(NAME chiaki-ui-layers-${shard} COMMAND ${CMAKE_COMMAND} -DHARNESS=$<TARGET_FILE:chiaki-ui-harness> -DSHARDS=4 -DSHARD=${shard}
		-DPATHS=${CMAKE_CURRENT_SOURCE_DIR}/ui/layers.txt -P ${CMAKE_CURRENT_SOURCE_DIR}/ui/run_navigation.cmake)
	set_tests_properties(chiaki-ui-layers-${shard} PROPERTIES SKIP_REGULAR_EXPRESSION "SKIPPED: no graphics")
endforeach()

chiaki_test(chiaki-settings-test settings_test.cpp ../gui/src/settings.cpp ../gui/src/savedaccounts.cpp ../gui/src/controllerpreferences.cpp ../gui/src/chiakitypes.cpp
	../gui/src/corestores.cpp ../gui/src/host.cpp ../gui/include/settings.h
	../gui/src/psntoken.cpp ../gui/include/psntoken.h ../gui/src/psnaccountid.cpp ../gui/include/psnaccountid.h ../gui/src/jsonrequester.cpp ../gui/include/jsonrequester.h)
target_link_libraries(chiaki-settings-test Qt::Gui Qt::Network SDL3::SDL3)
target_compile_definitions(chiaki-settings-test PRIVATE CHIAKI_VERSION="test" CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER)

# Accounts in settings files as this version and the one before write them
chiaki_test(chiaki-savedaccounts-test savedaccounts_test.cpp ../gui/src/settings.cpp ../gui/src/savedaccounts.cpp ../gui/src/controllerpreferences.cpp
	../gui/src/chiakitypes.cpp ../gui/src/corestores.cpp ../gui/src/host.cpp ../gui/include/settings.h)
target_link_libraries(chiaki-savedaccounts-test Qt::Gui SDL3::SDL3)
target_compile_definitions(chiaki-savedaccounts-test PRIVATE CHIAKI_VERSION="test" CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER)

# What keeps an account in use and what follows when it changes
chiaki_test(chiaki-accountchanges-test accountchanges_test.cpp ../gui/src/accountchanges.cpp ../gui/include/accountchanges.h
	../gui/src/settings.cpp ../gui/src/savedaccounts.cpp ../gui/src/controllerpreferences.cpp
	../gui/src/chiakitypes.cpp ../gui/src/corestores.cpp ../gui/src/host.cpp ../gui/include/settings.h)
target_link_libraries(chiaki-accountchanges-test Qt::Gui Qt::Concurrent SDL3::SDL3)
target_compile_definitions(chiaki-accountchanges-test PRIVATE CHIAKI_VERSION="test" CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER)

chiaki_test(chiaki-updatecheck-test updatecheck_test.cpp ../gui/src/updatecheck.cpp ../gui/include/updatecheck.h)
target_link_libraries(chiaki-updatecheck-test Qt::Network)
target_compile_definitions(chiaki-updatecheck-test PRIVATE CHIAKI_VERSION="test")

# A catalogue only this test uses, to see that one is built, found and loaded
find_package(Qt6 QUIET COMPONENTS LinguistTools)
if(Qt6LinguistTools_FOUND)
	chiaki_test(chiaki-language-test language_test.cpp ../gui/src/language.cpp ../gui/src/chiakitypes.cpp ../gui/src/corestores.cpp
		../gui/src/host.cpp ../gui/src/settings.cpp ../gui/src/savedaccounts.cpp ../gui/src/controllerpreferences.cpp ../gui/include/settings.h)
	target_link_libraries(chiaki-language-test Qt::Gui SDL3::SDL3)
	target_compile_definitions(chiaki-language-test PRIVATE CHIAKI_VERSION="test" CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER)
	qt6_add_lrelease(TS_FILES translations/chiaki-ng_de.ts translations/chiaki-ng_pt_BR.ts QM_FILES_OUTPUT_VARIABLE language_test_files)
	qt6_add_resources(chiaki-language-test language_test_files PREFIX "/test" BASE "${CMAKE_CURRENT_BINARY_DIR}" FILES ${language_test_files})
	# So that the language setting has something to choose
	qt6_add_resources(chiaki-ui-harness ui_languages PREFIX "/i18n" BASE "${CMAKE_CURRENT_BINARY_DIR}" FILES ${language_test_files})
endif()
