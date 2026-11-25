cmake_minimum_required(VERSION 3.10)

project(legiongo_native)

if(NOT WIN32)
    message(FATAL_ERROR "legiongo_native is only supported on Windows")
endif()

add_library(legiongo_native
    include/legiongo.h
    include/legiongo_protocol.h
    src/legiongo.cpp
    src/legiongo_protocol.c
)

target_include_directories(legiongo_native PUBLIC include)
target_link_libraries(legiongo_native PRIVATE setupapi hid)
