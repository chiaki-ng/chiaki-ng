find_package(Qt6 REQUIRED COMPONENTS Core Test)

function(chiaki_test name)
	add_executable(${name} ${ARGN})
	set_target_properties(${name} PROPERTIES AUTOMOC ON)
	target_compile_features(${name} PRIVATE cxx_std_23)
	target_include_directories(${name} PRIVATE ../gui/include)
	target_link_libraries(${name} Qt::Core Qt::Test libchiaking::default_platform libchiaking::chiaki_ng libchiaking::libchiaking)
	add_test(NAME ${name} COMMAND ${name})
endfunction()

chiaki_test(chiaki-corestores-test corestores_test.cpp ../gui/src/corestores.cpp)

find_package(Qt6 REQUIRED COMPONENTS Gui Quick)
chiaki_test(chiaki-dualsensewave-test dualsensewave_test.cpp ../gui/src/dualsensewave.cpp)
chiaki_test(chiaki-qrprovider-test qrprovider_test.cpp ../gui/src/qmlqrprovider.cpp)
target_link_libraries(chiaki-qrprovider-test Qt::Gui Qt::Quick qrcodegen)

chiaki_test(chiaki-videodecoder-test videodecoder_test.cpp ../gui/src/videodecoder.cpp ../gui/src/chiakitypes.cpp)
target_link_libraries(chiaki-videodecoder-test FFMPEG::avcodec FFMPEG::avutil)

# The real session on the core's scripted link, so no console is needed. Keeps its settings in a
# temporary folder: the app's own would otherwise be read and written.
chiaki_test(chiaki-streamsession-test streamsession_test.cpp
	../gui/src/chiakitypes.cpp
	../gui/src/controllermanager.cpp
	../gui/src/dualsensewave.cpp
	../gui/src/corelibrary.cpp
	../gui/src/corestores.cpp
	../gui/src/host.cpp
	../gui/src/sessionlog.cpp
	../gui/src/settings.cpp
	../gui/src/streamsession.cpp
	../gui/src/videodecoder.cpp
	../gui/include/controllermanager.h
	../gui/include/corelibrary.h
	../gui/include/settings.h
	../gui/include/streamsession.h)
target_compile_definitions(chiaki-streamsession-test PRIVATE CHIAKI_VERSION="test" CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER)
if(APPLE)
	enable_language(OBJCXX)
	target_sources(chiaki-streamsession-test PRIVATE ../gui/src/macMicPermission.m)
	target_link_libraries(chiaki-streamsession-test "-framework AVFoundation")
endif()
find_package(Qt6 REQUIRED COMPONENTS Gui)
target_link_libraries(chiaki-streamsession-test Qt::Gui FFMPEG::avcodec FFMPEG::avutil SDL2::SDL2 libchiaking::media_opus)
set_tests_properties(chiaki-streamsession-test PROPERTIES ENVIRONMENT "SDL_AUDIODRIVER=dummy;QT_QPA_PLATFORM=offscreen")
