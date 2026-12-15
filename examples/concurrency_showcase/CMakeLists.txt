cmake_minimum_required(VERSION 3.16)

project(ConcurrencyShowcaseExample LANGUAGES CXX)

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
        target_link_libraries(KiteCore INTERFACE ${CMAKE_DL_LIBS} rt)
    endif()

    add_library(Kite INTERFACE)
    add_library(Kite::Kite ALIAS Kite)
    target_link_libraries(Kite INTERFACE KiteCore)
endif()

add_executable(ConcurrencyShowcaseExample
    main.cpp
)

target_link_libraries(ConcurrencyShowcaseExample PRIVATE Kite::Kite)
