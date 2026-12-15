cmake_minimum_required(VERSION 3.16)

project(WebSocketMjpegExample LANGUAGES CXX)

if(NOT TARGET Kite::Kite)
    find_package(Threads REQUIRED)
    add_library(KiteCore INTERFACE)
    add_library(Kite::Core ALIAS KiteCore)
    target_include_directories(KiteCore INTERFACE
        ${CMAKE_CURRENT_SOURCE_DIR}/../../include
    )
    target_compile_features(KiteCore INTERFACE cxx_std_20)
    target_link_libraries(KiteCore INTERFACE Threads::Threads)
    if(UNIX AND NOT APPLE)
        target_link_libraries(KiteCore INTERFACE ${CMAKE_DL_LIBS})
    endif()

    add_library(KiteNetwork INTERFACE)
    add_library(Kite::Network ALIAS KiteNetwork)
    target_link_libraries(KiteNetwork INTERFACE KiteCore)
    if(WIN32)
        target_link_libraries(KiteNetwork INTERFACE ws2_32)
    endif()

    add_library(Kite INTERFACE)
    add_library(Kite::Kite ALIAS Kite)
    target_link_libraries(Kite INTERFACE KiteCore KiteNetwork)
endif()

add_executable(WebSocketMjpegExample
    main.cpp
)

target_link_libraries(WebSocketMjpegExample PRIVATE Kite::Kite)
