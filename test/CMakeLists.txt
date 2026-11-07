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

chiaki_test(chiaki-videodecoder-test videodecoder_test.cpp ../gui/src/videodecoder.cpp ../gui/src/chiakitypes.cpp)
target_link_libraries(chiaki-videodecoder-test FFMPEG::avcodec FFMPEG::avutil)
