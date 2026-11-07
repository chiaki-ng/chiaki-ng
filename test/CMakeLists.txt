
add_library(munit "${CMAKE_CURRENT_SOURCE_DIR}/munit/munit.c")
target_include_directories(munit PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/munit")

# MinGW's tmpfile() fails in some Windows/MSYS environments. MUnit uses it
# only to buffer test stderr, so disable that optional capture on Windows.
if(WIN32)
	target_compile_definitions(munit PRIVATE MUNIT_NO_BUFFER)
endif()

set(CHIAKI_UNIT_SOURCES
				main.c
				http.c
				rpcrypt.c
				gkcrypt.c
				takion.c
				seqnum.c
				keystate.c
				feedback.c
				reorderqueue.c
				fec.c
				test_log.c
				test_log.h
				bitstream.c
				regist.c)

if(NOT CHIAKI_LIB_ENABLE_MBEDTLS)
	list(APPEND CHIAKI_UNIT_SOURCES aia.c)
endif()

if(CHIAKI_ENABLE_FFMPEG_DECODER)
	list(APPEND CHIAKI_UNIT_SOURCES ffmpegdecoder.c)
endif()

add_executable(chiaki-unit ${CHIAKI_UNIT_SOURCES})
add_test(NAME unit COMMAND chiaki-unit)

target_link_libraries(chiaki-unit chiaki-lib munit)

if(CHIAKI_ENABLE_FFMPEG_DECODER)
	target_link_libraries(chiaki-unit FFMPEG::avcodec FFMPEG::avutil)
endif()

if(CHIAKI_ENABLE_GUI)
	find_package(Qt6 REQUIRED COMPONENTS Core Test)
	add_executable(chiaki-corestores-test corestores_test.cpp ../gui/src/corestores.cpp)
	set_target_properties(chiaki-corestores-test PROPERTIES AUTOMOC ON)
	target_compile_features(chiaki-corestores-test PRIVATE cxx_std_23)
	target_include_directories(chiaki-corestores-test PRIVATE ../gui/include)
	target_link_libraries(chiaki-corestores-test Qt::Core Qt::Test libchiaking::default_platform libchiaking::chiaki_ng libchiaking::libchiaking)
	add_test(NAME chiaki-corestores-test COMMAND chiaki-corestores-test)
endif()
