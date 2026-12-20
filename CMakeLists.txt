cmake_minimum_required(VERSION 3.16)

find_program(KITE_CCACHE_PROGRAM ccache)
if(KITE_CCACHE_PROGRAM AND NOT CMAKE_CXX_COMPILER_LAUNCHER)
    set(CMAKE_CXX_COMPILER_LAUNCHER "${KITE_CCACHE_PROGRAM}")
endif()

project(Kite VERSION 0.1.0 LANGUAGES CXX)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR AND NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE "Release" CACHE STRING "Choose the type of build (Debug, Release, RelWithDebInfo, MinSizeRel)" FORCE)
endif()

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

set(KITE_IS_TOP_LEVEL OFF)
if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
    set(KITE_IS_TOP_LEVEL ON)
endif()

option(KITE_BUILD_TESTS "Build Kite tests" ${KITE_IS_TOP_LEVEL})
option(KITE_BUILD_QT_PARITY_TESTS "Build optional Qt5/Qt6 parity comparison tests when QtCore is installed" ${KITE_IS_TOP_LEVEL})
option(KITE_BUILD_EXAMPLES "Build Kite examples" ${KITE_IS_TOP_LEVEL})
option(KITE_STRICT_WARNINGS "Enable strict compiler warnings when building Kite directly" ON)
option(KITE_ENABLE_PCH "Enable precompiled headers for Kite tests" ON)

if(KITE_IS_TOP_LEVEL AND KITE_STRICT_WARNINGS)
    if(MSVC)
        add_compile_options(/W4 /Zc:preprocessor)
    else()
        add_compile_options(-Wall -Wextra -Wpedantic -Wnon-virtual-dtor)
    endif()
endif()
option(KITE_BUILD_COMPILED "Compile heavy Kite modules into binary libraries (KITE_COMPILED_LIB)" OFF)
option(KITE_ENABLE_SSL "Enable optional OpenSSL TLS support (SslSocket, Crypto)" ON)
option(KITE_ENABLE_ZLIB "Enable optional zlib acceleration for Compression and Archive" ON)
option(KITE_ENABLE_LIBARCHIVE "Enable optional libarchive support for Archive (RAR, 7z, ZIP64, XZ, BZ2)" ON)
option(KITE_ENABLE_SQLITE "Enable optional SQLite3 support for SqlDatabase" ON)
option(KITE_ENABLE_MYSQL "Enable optional MySQL/MariaDB support for SqlDatabase" ON)
option(KITE_ENABLE_POSTGRES "Enable optional PostgreSQL (libpq) support for SqlDatabase" ON)
option(KITE_STATIC_SQL_DRIVERS "Link SQL drivers statically at build time instead of loading dynamically at runtime" OFF)

find_package(Threads REQUIRED)
if(KITE_ENABLE_SSL)
    find_package(OpenSSL QUIET)
endif()
if(KITE_ENABLE_ZLIB)
    find_package(ZLIB QUIET)
endif()
if(KITE_ENABLE_LIBARCHIVE)
    find_package(LibArchive QUIET)
endif()
if(KITE_STATIC_SQL_DRIVERS)
    if(KITE_ENABLE_SQLITE)
        find_package(SQLite3 QUIET)
    endif()
    if(KITE_ENABLE_MYSQL)
        find_path(KITE_MYSQL_INCLUDE_DIR mysql.h PATH_SUFFIXES mysql mariadb)
        find_library(KITE_MYSQL_LIBRARY NAMES mariadb mysqlclient)
    endif()
    if(KITE_ENABLE_POSTGRES)
        find_path(KITE_POSTGRES_INCLUDE_DIR libpq-fe.h PATH_SUFFIXES postgresql pgsql)
        find_library(KITE_POSTGRES_LIBRARY NAMES pq)
    endif()
endif()

add_executable(kite_sql_gen tools/kite_sql_gen/main.cpp)
add_executable(Kite::kite_sql_gen ALIAS kite_sql_gen)
target_link_libraries(kite_sql_gen PRIVATE Kite::Sql)
set_target_properties(kite_sql_gen PROPERTIES EXPORT_NAME kite_sql_gen)

add_executable(kite_json_gen tools/kite_json_gen/main.cpp)
add_executable(Kite::kite_json_gen ALIAS kite_json_gen)
target_link_libraries(kite_json_gen PRIVATE Kite::Core)
set_target_properties(kite_json_gen PROPERTIES EXPORT_NAME kite_json_gen)

add_executable(kite_xml_gen tools/kite_xml_gen/main.cpp)
add_executable(Kite::kite_xml_gen ALIAS kite_xml_gen)
target_link_libraries(kite_xml_gen PRIVATE Kite::Core)
set_target_properties(kite_xml_gen PROPERTIES EXPORT_NAME kite_xml_gen)

add_executable(kite_csv_gen tools/kite_csv_gen/main.cpp)
add_executable(Kite::kite_csv_gen ALIAS kite_csv_gen)
target_link_libraries(kite_csv_gen PRIVATE Kite::Core)
set_target_properties(kite_csv_gen PROPERTIES EXPORT_NAME kite_csv_gen)

add_executable(kite_settings_gen tools/kite_settings_gen/main.cpp)
add_executable(Kite::kite_settings_gen ALIAS kite_settings_gen)
target_link_libraries(kite_settings_gen PRIVATE Kite::Core)
set_target_properties(kite_settings_gen PROPERTIES EXPORT_NAME kite_settings_gen)

# KiteCore is always 100% header-only (INTERFACE) for maximum loop unrolling and inlining.
add_library(KiteCore INTERFACE)
add_library(Kite::Core ALIAS KiteCore)
target_include_directories(KiteCore INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_compile_features(KiteCore INTERFACE cxx_std_20)
target_link_libraries(KiteCore INTERFACE Threads::Threads)
if(WIN32)
    target_compile_definitions(KiteCore INTERFACE
        NOMINMAX
        WIN32_LEAN_AND_MEAN
        _CRT_SECURE_NO_WARNINGS
    )
    target_link_libraries(KiteCore INTERFACE advapi32 shell32 ole32)
endif()
if(UNIX AND NOT APPLE)
    target_link_libraries(KiteCore INTERFACE ${CMAKE_DL_LIBS} rt)
    target_link_options(KiteCore INTERFACE -Wl,--as-needed)
endif()

# Kite::Archive (Compression + Archive: optional zlib & libarchive)
if(KITE_BUILD_COMPILED)
    add_library(KiteArchive STATIC src/Compression.cpp src/Archive.cpp)
    add_library(Kite::Archive ALIAS KiteArchive)
    target_compile_definitions(KiteArchive PUBLIC KITE_COMPILED_LIB)
    target_link_libraries(KiteArchive PUBLIC KiteCore)
    if(KITE_ENABLE_ZLIB AND ZLIB_FOUND)
        target_compile_definitions(KiteArchive PUBLIC KITE_ENABLE_ZLIB)
        target_link_libraries(KiteArchive PRIVATE ZLIB::ZLIB)
    endif()
    if(KITE_ENABLE_LIBARCHIVE AND LibArchive_FOUND)
        target_compile_definitions(KiteArchive PUBLIC KITE_ENABLE_LIBARCHIVE)
        target_link_libraries(KiteArchive PRIVATE LibArchive::LibArchive)
    endif()
else()
    add_library(KiteArchive INTERFACE)
    add_library(Kite::Archive ALIAS KiteArchive)
    target_link_libraries(KiteArchive INTERFACE KiteCore)
    if(KITE_ENABLE_ZLIB AND ZLIB_FOUND)
        target_compile_definitions(KiteArchive INTERFACE KITE_ENABLE_ZLIB)
        target_link_libraries(KiteArchive INTERFACE ZLIB::ZLIB)
    endif()
    if(KITE_ENABLE_LIBARCHIVE AND LibArchive_FOUND)
        target_compile_definitions(KiteArchive INTERFACE KITE_ENABLE_LIBARCHIVE)
        target_link_libraries(KiteArchive INTERFACE LibArchive::LibArchive)
    endif()
endif()

# Kite::Sql (SQLite3, MySQL/MariaDB, PostgreSQL drivers + typed DSL)
if(KITE_BUILD_COMPILED)
    add_library(KiteSql STATIC src/Sql.cpp)
    add_library(Kite::Sql ALIAS KiteSql)
    target_compile_definitions(KiteSql PUBLIC KITE_COMPILED_LIB)
    target_link_libraries(KiteSql PUBLIC KiteCore)
    if(KITE_STATIC_SQL_DRIVERS)
        target_compile_definitions(KiteSql PUBLIC KITE_STATIC_SQL_DRIVERS)
    endif()
    if(KITE_ENABLE_SQLITE)
        if(KITE_STATIC_SQL_DRIVERS)
            if(SQLite3_FOUND)
                target_compile_definitions(KiteSql PUBLIC KITE_ENABLE_SQLITE)
                target_link_libraries(KiteSql PRIVATE SQLite::SQLite3)
            endif()
        else()
            target_compile_definitions(KiteSql PUBLIC KITE_ENABLE_SQLITE)
        endif()
    endif()
    if(KITE_ENABLE_MYSQL)
        if(KITE_STATIC_SQL_DRIVERS)
            if(KITE_MYSQL_INCLUDE_DIR AND KITE_MYSQL_LIBRARY)
                target_compile_definitions(KiteSql PUBLIC KITE_ENABLE_MYSQL)
                target_include_directories(KiteSql PRIVATE "${KITE_MYSQL_INCLUDE_DIR}")
                target_link_libraries(KiteSql PRIVATE "${KITE_MYSQL_LIBRARY}")
            endif()
        else()
            target_compile_definitions(KiteSql PUBLIC KITE_ENABLE_MYSQL)
        endif()
    endif()
    if(KITE_ENABLE_POSTGRES)
        if(KITE_STATIC_SQL_DRIVERS)
            if(KITE_POSTGRES_INCLUDE_DIR AND KITE_POSTGRES_LIBRARY)
                target_compile_definitions(KiteSql PUBLIC KITE_ENABLE_POSTGRES)
                target_include_directories(KiteSql PRIVATE "${KITE_POSTGRES_INCLUDE_DIR}")
                target_link_libraries(KiteSql PRIVATE "${KITE_POSTGRES_LIBRARY}")
            endif()
        else()
            target_compile_definitions(KiteSql PUBLIC KITE_ENABLE_POSTGRES)
        endif()
    endif()
else()
    add_library(KiteSql INTERFACE)
    add_library(Kite::Sql ALIAS KiteSql)
    target_link_libraries(KiteSql INTERFACE KiteCore)
    if(KITE_STATIC_SQL_DRIVERS)
        target_compile_definitions(KiteSql INTERFACE KITE_STATIC_SQL_DRIVERS)
    endif()
    if(KITE_ENABLE_SQLITE)
        if(KITE_STATIC_SQL_DRIVERS)
            if(SQLite3_FOUND)
                target_compile_definitions(KiteSql INTERFACE KITE_ENABLE_SQLITE)
                target_link_libraries(KiteSql INTERFACE SQLite::SQLite3)
            endif()
        else()
            target_compile_definitions(KiteSql INTERFACE KITE_ENABLE_SQLITE)
        endif()
    endif()
    if(KITE_ENABLE_MYSQL)
        if(KITE_STATIC_SQL_DRIVERS)
            if(KITE_MYSQL_INCLUDE_DIR AND KITE_MYSQL_LIBRARY)
                target_compile_definitions(KiteSql INTERFACE KITE_ENABLE_MYSQL)
                target_include_directories(KiteSql INTERFACE "${KITE_MYSQL_INCLUDE_DIR}")
                target_link_libraries(KiteSql INTERFACE "${KITE_MYSQL_LIBRARY}")
            endif()
        else()
            target_compile_definitions(KiteSql INTERFACE KITE_ENABLE_MYSQL)
        endif()
    endif()
    if(KITE_ENABLE_POSTGRES)
        if(KITE_STATIC_SQL_DRIVERS)
            if(KITE_POSTGRES_INCLUDE_DIR AND KITE_POSTGRES_LIBRARY)
                target_compile_definitions(KiteSql INTERFACE KITE_ENABLE_POSTGRES)
                target_include_directories(KiteSql INTERFACE "${KITE_POSTGRES_INCLUDE_DIR}")
                target_link_libraries(KiteSql INTERFACE "${KITE_POSTGRES_LIBRARY}")
            endif()
        else()
            target_compile_definitions(KiteSql INTERFACE KITE_ENABLE_POSTGRES)
        endif()
    endif()
endif()

# Kite::Network (TCP/UDP/HTTP/WebSocket/SMTP/OAuth2 + SslSocket & Crypto: optional OpenSSL)
if(KITE_BUILD_COMPILED)
    add_library(KiteNetwork STATIC src/SslSocket.cpp src/Crypto.cpp)
    add_library(Kite::Network ALIAS KiteNetwork)
    target_compile_definitions(KiteNetwork PUBLIC KITE_COMPILED_LIB)
    target_link_libraries(KiteNetwork PUBLIC KiteCore KiteArchive)
    if(WIN32)
        target_link_libraries(KiteNetwork PUBLIC ws2_32)
    endif()
    if(KITE_ENABLE_SSL AND OpenSSL_FOUND)
        target_compile_definitions(KiteNetwork PUBLIC KITE_ENABLE_SSL)
        target_link_libraries(KiteNetwork PRIVATE OpenSSL::SSL OpenSSL::Crypto)
        if(WIN32)
            target_link_libraries(KiteNetwork PRIVATE crypt32)
        endif()
    endif()
else()
    add_library(KiteNetwork INTERFACE)
    add_library(Kite::Network ALIAS KiteNetwork)
    target_link_libraries(KiteNetwork INTERFACE KiteCore KiteArchive)
    if(WIN32)
        target_link_libraries(KiteNetwork INTERFACE ws2_32)
    endif()
    if(KITE_ENABLE_SSL AND OpenSSL_FOUND)
        target_compile_definitions(KiteNetwork INTERFACE KITE_ENABLE_SSL)
        target_link_libraries(KiteNetwork INTERFACE OpenSSL::SSL OpenSSL::Crypto)
        if(WIN32)
            target_link_libraries(KiteNetwork INTERFACE crypt32)
        endif()
    endif()
endif()

add_library(KiteSerialPort INTERFACE)
add_library(Kite::SerialPort ALIAS KiteSerialPort)
target_link_libraries(KiteSerialPort INTERFACE KiteCore)

add_library(Kite INTERFACE)
add_library(Kite::Kite ALIAS Kite)
target_link_libraries(Kite INTERFACE KiteCore KiteNetwork KiteSerialPort KiteSql KiteArchive)

set_target_properties(KiteCore PROPERTIES EXPORT_NAME Core)
set_target_properties(KiteArchive PROPERTIES EXPORT_NAME Archive)
set_target_properties(KiteSql PROPERTIES EXPORT_NAME Sql)
set_target_properties(KiteNetwork PROPERTIES EXPORT_NAME Network)
set_target_properties(KiteSerialPort PROPERTIES EXPORT_NAME SerialPort)
set_target_properties(Kite PROPERTIES EXPORT_NAME Kite)

function(kite_add_sql_schema)
    set(options "")
    set(oneValueArgs
        TARGET
        OUTPUT
        OUTPUT_VARIABLE
        DRIVER
        DB
        HOST
        PORT
        USER
        PASS
        INIT_SQL
        MIGRATIONS_DIR
        NAMESPACE
        CONNECTION
    )
    set(multiValueArgs DEPENDS)
    cmake_parse_arguments(KITE_SQL "${options}" "${oneValueArgs}" "${multiValueArgs}" ${ARGN})

    if(NOT TARGET Kite::kite_sql_gen)
        message(FATAL_ERROR "kite_add_sql_schema: target Kite::kite_sql_gen is not available.")
    endif()

    if(NOT KITE_SQL_OUTPUT)
        set(KITE_SQL_OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/KiteSchema.h")
    endif()
    get_filename_component(KITE_SQL_OUTPUT_ABS "${KITE_SQL_OUTPUT}" ABSOLUTE BASE_DIR "${CMAKE_CURRENT_BINARY_DIR}")
    get_filename_component(KITE_SQL_OUTPUT_DIR "${KITE_SQL_OUTPUT_ABS}" DIRECTORY)

    if(NOT KITE_SQL_DRIVER)
        set(KITE_SQL_DRIVER "QSQLITE")
    endif()

    set(_cmd_args --driver "${KITE_SQL_DRIVER}")
    set(_depends Kite::kite_sql_gen ${KITE_SQL_DEPENDS})
    set(_pre_cmd "")

    if(KITE_SQL_INIT_SQL)
        get_filename_component(_init_sql_abs "${KITE_SQL_INIT_SQL}" ABSOLUTE BASE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
        list(APPEND _cmd_args --init-sql "${_init_sql_abs}")
        list(APPEND _depends "${_init_sql_abs}")
    endif()

    if(KITE_SQL_MIGRATIONS_DIR)
        get_filename_component(_mig_dir_abs "${KITE_SQL_MIGRATIONS_DIR}" ABSOLUTE BASE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
        file(GLOB _mig_files CONFIGURE_DEPENDS "${_mig_dir_abs}/*.sql")
        list(APPEND _cmd_args --migrations-dir "${_mig_dir_abs}")
        list(APPEND _depends ${_mig_files})
    endif()

    if(KITE_SQL_DB)
        set(_db_arg "${KITE_SQL_DB}")
    elseif(KITE_SQL_DRIVER STREQUAL "QSQLITE" AND (KITE_SQL_INIT_SQL OR KITE_SQL_MIGRATIONS_DIR))
        set(_db_arg "${KITE_SQL_OUTPUT_ABS}.template.db")
        set(_pre_cmd COMMAND "${CMAKE_COMMAND}" -E rm -f "${_db_arg}")
    else()
        set(_db_arg "")
    endif()

    if(_db_arg)
        list(APPEND _cmd_args --db "${_db_arg}")
    endif()
    if(KITE_SQL_HOST)
        list(APPEND _cmd_args --host "${KITE_SQL_HOST}")
    endif()
    if(KITE_SQL_PORT)
        list(APPEND _cmd_args --port "${KITE_SQL_PORT}")
    endif()
    if(KITE_SQL_USER)
        list(APPEND _cmd_args --user "${KITE_SQL_USER}")
    endif()
    if(KITE_SQL_PASS)
        list(APPEND _cmd_args --pass "${KITE_SQL_PASS}")
    endif()
    if(KITE_SQL_NAMESPACE)
        list(APPEND _cmd_args --namespace "${KITE_SQL_NAMESPACE}")
    endif()
    if(KITE_SQL_CONNECTION)
        list(APPEND _cmd_args --connection "${KITE_SQL_CONNECTION}")
    endif()

    list(APPEND _cmd_args --out "${KITE_SQL_OUTPUT_ABS}")

    add_custom_command(
        OUTPUT "${KITE_SQL_OUTPUT_ABS}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${KITE_SQL_OUTPUT_DIR}"
        ${_pre_cmd}
        COMMAND $<TARGET_FILE:Kite::kite_sql_gen> ${_cmd_args}
        DEPENDS ${_depends}
        COMMENT "Generating ${KITE_SQL_OUTPUT_ABS} via kite_sql_gen"
        VERBATIM
    )

    if(KITE_SQL_TARGET)
        if(NOT TARGET "${KITE_SQL_TARGET}")
            message(FATAL_ERROR "kite_add_sql_schema: TARGET '${KITE_SQL_TARGET}' does not exist.")
        endif()
        target_sources("${KITE_SQL_TARGET}" PRIVATE "${KITE_SQL_OUTPUT_ABS}")
        target_include_directories("${KITE_SQL_TARGET}" PRIVATE "${KITE_SQL_OUTPUT_DIR}")
    endif()

    if(KITE_SQL_OUTPUT_VARIABLE)
        set(${KITE_SQL_OUTPUT_VARIABLE} "${KITE_SQL_OUTPUT_ABS}" PARENT_SCOPE)
    endif()
endfunction()

function(kite_add_json_schema)
    set(options "")
    set(oneValueArgs
        TARGET
        INPUT
        OUTPUT
        OUTPUT_VARIABLE
        NAMESPACE
        ROOT
        MODE
    )
    set(multiValueArgs DEPENDS)
    cmake_parse_arguments(KITE_JSON "${options}" "${oneValueArgs}" "${multiValueArgs}" ${ARGN})

    if(NOT TARGET Kite::kite_json_gen)
        message(FATAL_ERROR "kite_add_json_schema: target Kite::kite_json_gen is not available.")
    endif()
    if(NOT KITE_JSON_INPUT)
        message(FATAL_ERROR "kite_add_json_schema: INPUT is required.")
    endif()

    get_filename_component(KITE_JSON_INPUT_ABS "${KITE_JSON_INPUT}" ABSOLUTE BASE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")

    if(NOT KITE_JSON_OUTPUT)
        set(KITE_JSON_OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/JsonSchema.h")
    endif()
    get_filename_component(KITE_JSON_OUTPUT_ABS "${KITE_JSON_OUTPUT}" ABSOLUTE BASE_DIR "${CMAKE_CURRENT_BINARY_DIR}")
    get_filename_component(KITE_JSON_OUTPUT_DIR "${KITE_JSON_OUTPUT_ABS}" DIRECTORY)

    set(_cmd_args --in "${KITE_JSON_INPUT_ABS}" --out "${KITE_JSON_OUTPUT_ABS}")
    if(KITE_JSON_NAMESPACE)
        list(APPEND _cmd_args --namespace "${KITE_JSON_NAMESPACE}")
    endif()
    if(KITE_JSON_ROOT)
        list(APPEND _cmd_args --root "${KITE_JSON_ROOT}")
    endif()
    if(KITE_JSON_MODE)
        list(APPEND _cmd_args --mode "${KITE_JSON_MODE}")
    endif()

    add_custom_command(
        OUTPUT "${KITE_JSON_OUTPUT_ABS}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${KITE_JSON_OUTPUT_DIR}"
        COMMAND $<TARGET_FILE:Kite::kite_json_gen> ${_cmd_args}
        DEPENDS Kite::kite_json_gen "${KITE_JSON_INPUT_ABS}" ${KITE_JSON_DEPENDS}
        COMMENT "Generating ${KITE_JSON_OUTPUT_ABS} via kite_json_gen"
        VERBATIM
    )

    if(KITE_JSON_TARGET)
        if(NOT TARGET "${KITE_JSON_TARGET}")
            message(FATAL_ERROR "kite_add_json_schema: TARGET '${KITE_JSON_TARGET}' does not exist.")
        endif()
        target_sources("${KITE_JSON_TARGET}" PRIVATE "${KITE_JSON_OUTPUT_ABS}")
        target_include_directories("${KITE_JSON_TARGET}" PRIVATE "${KITE_JSON_OUTPUT_DIR}")
    endif()

    if(KITE_JSON_OUTPUT_VARIABLE)
        set(${KITE_JSON_OUTPUT_VARIABLE} "${KITE_JSON_OUTPUT_ABS}" PARENT_SCOPE)
    endif()
endfunction()

function(kite_add_xml_schema)
    set(options "")
    set(oneValueArgs
        TARGET
        INPUT
        OUTPUT
        OUTPUT_VARIABLE
        NAMESPACE
        ROOT
    )
    set(multiValueArgs DEPENDS)
    cmake_parse_arguments(KITE_XML "${options}" "${oneValueArgs}" "${multiValueArgs}" ${ARGN})

    if(NOT TARGET Kite::kite_xml_gen)
        message(FATAL_ERROR "kite_add_xml_schema: target Kite::kite_xml_gen is not available.")
    endif()
    if(NOT KITE_XML_INPUT)
        message(FATAL_ERROR "kite_add_xml_schema: INPUT is required.")
    endif()

    get_filename_component(KITE_XML_INPUT_ABS "${KITE_XML_INPUT}" ABSOLUTE BASE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")

    if(NOT KITE_XML_OUTPUT)
        set(KITE_XML_OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/XmlSchema.h")
    endif()
    get_filename_component(KITE_XML_OUTPUT_ABS "${KITE_XML_OUTPUT}" ABSOLUTE BASE_DIR "${CMAKE_CURRENT_BINARY_DIR}")
    get_filename_component(KITE_XML_OUTPUT_DIR "${KITE_XML_OUTPUT_ABS}" DIRECTORY)

    set(_cmd_args --in "${KITE_XML_INPUT_ABS}" --out "${KITE_XML_OUTPUT_ABS}")
    if(KITE_XML_NAMESPACE)
        list(APPEND _cmd_args --namespace "${KITE_XML_NAMESPACE}")
    endif()
    if(KITE_XML_ROOT)
        list(APPEND _cmd_args --root "${KITE_XML_ROOT}")
    endif()

    add_custom_command(
        OUTPUT "${KITE_XML_OUTPUT_ABS}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${KITE_XML_OUTPUT_DIR}"
        COMMAND $<TARGET_FILE:Kite::kite_xml_gen> ${_cmd_args}
        DEPENDS Kite::kite_xml_gen "${KITE_XML_INPUT_ABS}" ${KITE_XML_DEPENDS}
        COMMENT "Generating ${KITE_XML_OUTPUT_ABS} via kite_xml_gen"
        VERBATIM
    )

    if(KITE_XML_TARGET)
        if(NOT TARGET "${KITE_XML_TARGET}")
            message(FATAL_ERROR "kite_add_xml_schema: TARGET '${KITE_XML_TARGET}' does not exist.")
        endif()
        target_sources("${KITE_XML_TARGET}" PRIVATE "${KITE_XML_OUTPUT_ABS}")
        target_include_directories("${KITE_XML_TARGET}" PRIVATE "${KITE_XML_OUTPUT_DIR}")
    endif()

    if(KITE_XML_OUTPUT_VARIABLE)
        set(${KITE_XML_OUTPUT_VARIABLE} "${KITE_XML_OUTPUT_ABS}" PARENT_SCOPE)
    endif()
endfunction()

function(kite_add_csv_schema)
    set(options "")
    set(oneValueArgs
        TARGET
        INPUT
        OUTPUT
        OUTPUT_VARIABLE
        NAMESPACE
        ROW_NAME
        TABLE_NAME
        DELIMITER
    )
    set(multiValueArgs DEPENDS)
    cmake_parse_arguments(KITE_CSV "${options}" "${oneValueArgs}" "${multiValueArgs}" ${ARGN})

    if(NOT TARGET Kite::kite_csv_gen)
        message(FATAL_ERROR "kite_add_csv_schema: target Kite::kite_csv_gen is not available.")
    endif()
    if(NOT KITE_CSV_INPUT)
        message(FATAL_ERROR "kite_add_csv_schema: INPUT is required.")
    endif()

    get_filename_component(KITE_CSV_INPUT_ABS "${KITE_CSV_INPUT}" ABSOLUTE BASE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")

    if(NOT KITE_CSV_OUTPUT)
        set(KITE_CSV_OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/CsvSchema.h")
    endif()
    get_filename_component(KITE_CSV_OUTPUT_ABS "${KITE_CSV_OUTPUT}" ABSOLUTE BASE_DIR "${CMAKE_CURRENT_BINARY_DIR}")
    get_filename_component(KITE_CSV_OUTPUT_DIR "${KITE_CSV_OUTPUT_ABS}" DIRECTORY)

    set(_cmd_args --in "${KITE_CSV_INPUT_ABS}" --out "${KITE_CSV_OUTPUT_ABS}")
    if(KITE_CSV_NAMESPACE)
        list(APPEND _cmd_args --namespace "${KITE_CSV_NAMESPACE}")
    endif()
    if(KITE_CSV_ROW_NAME)
        list(APPEND _cmd_args --row-name "${KITE_CSV_ROW_NAME}")
    endif()
    if(KITE_CSV_TABLE_NAME)
        list(APPEND _cmd_args --table-name "${KITE_CSV_TABLE_NAME}")
    endif()
    if(KITE_CSV_DELIMITER)
        list(APPEND _cmd_args --delimiter "${KITE_CSV_DELIMITER}")
    endif()

    add_custom_command(
        OUTPUT "${KITE_CSV_OUTPUT_ABS}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${KITE_CSV_OUTPUT_DIR}"
        COMMAND $<TARGET_FILE:Kite::kite_csv_gen> ${_cmd_args}
        DEPENDS Kite::kite_csv_gen "${KITE_CSV_INPUT_ABS}" ${KITE_CSV_DEPENDS}
        COMMENT "Generating ${KITE_CSV_OUTPUT_ABS} via kite_csv_gen"
        VERBATIM
    )

    if(KITE_CSV_TARGET)
        if(NOT TARGET "${KITE_CSV_TARGET}")
            message(FATAL_ERROR "kite_add_csv_schema: TARGET '${KITE_CSV_TARGET}' does not exist.")
        endif()
        target_sources("${KITE_CSV_TARGET}" PRIVATE "${KITE_CSV_OUTPUT_ABS}")
        target_include_directories("${KITE_CSV_TARGET}" PRIVATE "${KITE_CSV_OUTPUT_DIR}")
    endif()

    if(KITE_CSV_OUTPUT_VARIABLE)
        set(${KITE_CSV_OUTPUT_VARIABLE} "${KITE_CSV_OUTPUT_ABS}" PARENT_SCOPE)
    endif()
endfunction()

function(kite_add_settings_schema)
    set(options "")
    set(oneValueArgs
        TARGET
        INPUT
        OUTPUT
        OUTPUT_VARIABLE
        NAMESPACE
        ROOT
        FORMAT
    )
    set(multiValueArgs DEPENDS)
    cmake_parse_arguments(KITE_CFG "${options}" "${oneValueArgs}" "${multiValueArgs}" ${ARGN})

    if(NOT TARGET Kite::kite_settings_gen)
        message(FATAL_ERROR "kite_add_settings_schema: target Kite::kite_settings_gen is not available.")
    endif()
    if(NOT KITE_CFG_INPUT)
        message(FATAL_ERROR "kite_add_settings_schema: INPUT is required.")
    endif()

    get_filename_component(KITE_CFG_INPUT_ABS "${KITE_CFG_INPUT}" ABSOLUTE BASE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")

    if(NOT KITE_CFG_OUTPUT)
        set(KITE_CFG_OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/AppSettingsSchema.h")
    endif()
    get_filename_component(KITE_CFG_OUTPUT_ABS "${KITE_CFG_OUTPUT}" ABSOLUTE BASE_DIR "${CMAKE_CURRENT_BINARY_DIR}")
    get_filename_component(KITE_CFG_OUTPUT_DIR "${KITE_CFG_OUTPUT_ABS}" DIRECTORY)

    set(_cmd_args --in "${KITE_CFG_INPUT_ABS}" --out "${KITE_CFG_OUTPUT_ABS}")
    if(KITE_CFG_NAMESPACE)
        list(APPEND _cmd_args --namespace "${KITE_CFG_NAMESPACE}")
    endif()
    if(KITE_CFG_ROOT)
        list(APPEND _cmd_args --root "${KITE_CFG_ROOT}")
    endif()
    if(KITE_CFG_FORMAT)
        list(APPEND _cmd_args --format "${KITE_CFG_FORMAT}")
    endif()

    add_custom_command(
        OUTPUT "${KITE_CFG_OUTPUT_ABS}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${KITE_CFG_OUTPUT_DIR}"
        COMMAND $<TARGET_FILE:Kite::kite_settings_gen> ${_cmd_args}
        DEPENDS Kite::kite_settings_gen "${KITE_CFG_INPUT_ABS}" ${KITE_CFG_DEPENDS}
        COMMENT "Generating ${KITE_CFG_OUTPUT_ABS} via kite_settings_gen"
        VERBATIM
    )

    if(KITE_CFG_TARGET)
        if(NOT TARGET "${KITE_CFG_TARGET}")
            message(FATAL_ERROR "kite_add_settings_schema: TARGET '${KITE_CFG_TARGET}' does not exist.")
        endif()
        target_sources("${KITE_CFG_TARGET}" PRIVATE "${KITE_CFG_OUTPUT_ABS}")
        target_include_directories("${KITE_CFG_TARGET}" PRIVATE "${KITE_CFG_OUTPUT_DIR}")
    endif()

    if(KITE_CFG_OUTPUT_VARIABLE)
        set(${KITE_CFG_OUTPUT_VARIABLE} "${KITE_CFG_OUTPUT_ABS}" PARENT_SCOPE)
    endif()
endfunction()

if(KITE_IS_TOP_LEVEL)
    set(KITE_CONFIG_HAS_ZLIB OFF)
    if(KITE_ENABLE_ZLIB AND ZLIB_FOUND)
        set(KITE_CONFIG_HAS_ZLIB ON)
    endif()

    set(KITE_CONFIG_HAS_LIBARCHIVE OFF)
    if(KITE_ENABLE_LIBARCHIVE AND LibArchive_FOUND)
        set(KITE_CONFIG_HAS_LIBARCHIVE ON)
    endif()

    set(KITE_CONFIG_HAS_SSL OFF)
    if(KITE_ENABLE_SSL AND OpenSSL_FOUND)
        set(KITE_CONFIG_HAS_SSL ON)
    endif()

    set(KITE_CONFIG_HAS_SQLITE OFF)
    if(KITE_STATIC_SQL_DRIVERS AND KITE_ENABLE_SQLITE AND SQLite3_FOUND)
        set(KITE_CONFIG_HAS_SQLITE ON)
    endif()

    set(KITE_CONFIG_HAS_MYSQL OFF)
    if(KITE_STATIC_SQL_DRIVERS AND KITE_ENABLE_MYSQL AND KITE_MYSQL_INCLUDE_DIR AND KITE_MYSQL_LIBRARY)
        set(KITE_CONFIG_HAS_MYSQL ON)
    endif()

    set(KITE_CONFIG_HAS_POSTGRES OFF)
    if(KITE_STATIC_SQL_DRIVERS AND KITE_ENABLE_POSTGRES AND KITE_POSTGRES_INCLUDE_DIR AND KITE_POSTGRES_LIBRARY)
        set(KITE_CONFIG_HAS_POSTGRES ON)
    endif()

    install(
        TARGETS KiteCore KiteArchive KiteSql KiteNetwork KiteSerialPort Kite kite_sql_gen kite_json_gen kite_xml_gen kite_csv_gen kite_settings_gen
        EXPORT KiteTargets
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
        LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
        INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
    )

    install(
        DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/include/Kite
        DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
    )

    install(
        EXPORT KiteTargets
        FILE KiteTargets.cmake
        NAMESPACE Kite::
        DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/Kite
    )

    configure_package_config_file(
        ${CMAKE_CURRENT_SOURCE_DIR}/cmake/KiteConfig.cmake.in
        ${CMAKE_CURRENT_BINARY_DIR}/KiteConfig.cmake
        INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/Kite
    )

    write_basic_package_version_file(
        ${CMAKE_CURRENT_BINARY_DIR}/KiteConfigVersion.cmake
        VERSION ${PROJECT_VERSION}
        COMPATIBILITY SameMajorVersion
    )

    install(
        FILES
            ${CMAKE_CURRENT_BINARY_DIR}/KiteConfig.cmake
            ${CMAKE_CURRENT_BINARY_DIR}/KiteConfigVersion.cmake
        DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/Kite
    )
endif()

if(KITE_BUILD_TESTS)
    enable_testing()

    add_executable(StringTests tests/StringTests.cpp)
    target_link_libraries(StringTests PRIVATE Kite::Core)
    add_test(NAME StringTests COMMAND StringTests)

    add_executable(StringListTests tests/StringListTests.cpp)
    target_link_libraries(StringListTests PRIVATE Kite::Core)
    add_test(NAME StringListTests COMMAND StringListTests)

    add_executable(FileTests tests/FileTests.cpp)
    target_link_libraries(FileTests PRIVATE Kite::Core)
    add_test(NAME FileTests COMMAND FileTests)

    add_executable(DateTests tests/DateTests.cpp)
    target_link_libraries(DateTests PRIVATE Kite::Core)
    add_test(NAME DateTests COMMAND DateTests)

    add_executable(TimeTests tests/TimeTests.cpp)
    target_link_libraries(TimeTests PRIVATE Kite::Core)
    add_test(NAME TimeTests COMMAND TimeTests)

    add_executable(DateTimeTests tests/DateTimeTests.cpp)
    target_link_libraries(DateTimeTests PRIVATE Kite::Core)
    add_test(NAME DateTimeTests COMMAND DateTimeTests)

    add_executable(TimeZoneTests tests/TimeZoneTests.cpp)
    target_link_libraries(TimeZoneTests PRIVATE Kite::Core)
    add_test(NAME TimeZoneTests COMMAND TimeZoneTests)

    add_executable(ByteArrayTests tests/ByteArrayTests.cpp)
    target_link_libraries(ByteArrayTests PRIVATE Kite::Core)
    add_test(NAME ByteArrayTests COMMAND ByteArrayTests)

    add_executable(VariantTests tests/VariantTests.cpp)
    target_link_libraries(VariantTests PRIVATE Kite::Core)
    add_test(NAME VariantTests COMMAND VariantTests)

    add_executable(DirFileInfoTests tests/DirFileInfoTests.cpp)
    target_link_libraries(DirFileInfoTests PRIVATE Kite::Core)
    add_test(NAME DirFileInfoTests COMMAND DirFileInfoTests)

    add_executable(SettingsTests tests/SettingsTests.cpp)
    target_link_libraries(SettingsTests PRIVATE Kite::Core)
    add_test(NAME SettingsTests COMMAND SettingsTests)

    add_executable(SerialPortTests tests/SerialPortTests.cpp)
    target_link_libraries(SerialPortTests PRIVATE Kite::SerialPort)
    add_test(NAME SerialPortTests COMMAND SerialPortTests)

    add_executable(NetworkTests tests/NetworkTests.cpp)
    target_link_libraries(NetworkTests PRIVATE Kite::Network)
    add_test(NAME NetworkTests COMMAND NetworkTests)

    add_executable(HttpClientTests
        tests/HttpClientTests.cpp
        tests/HttpClientExtendedTests.cpp
    )
    target_link_libraries(HttpClientTests PRIVATE Kite::Network)
    add_test(NAME HttpClientTests COMMAND HttpClientTests)

    add_executable(HttpServerTests tests/HttpServerTests.cpp)
    target_link_libraries(HttpServerTests PRIVATE Kite::Network)
    add_test(NAME HttpServerTests COMMAND HttpServerTests)

    add_executable(SmtpClientTests tests/SmtpClientTests.cpp)
    target_link_libraries(SmtpClientTests PRIVATE Kite::Network)
    add_test(NAME SmtpClientTests COMMAND SmtpClientTests)

    add_executable(ThreadTests tests/ThreadTests.cpp)
    target_link_libraries(ThreadTests PRIVATE Kite::Core)
    add_test(NAME ThreadTests COMMAND ThreadTests)

    add_executable(DebugTests tests/DebugTests.cpp)
    target_link_libraries(DebugTests PRIVATE Kite::Core)
    add_test(NAME DebugTests COMMAND DebugTests)

    add_executable(ApplicationTests tests/ApplicationTests.cpp)
    target_link_libraries(ApplicationTests PRIVATE Kite::Core)
    add_test(NAME ApplicationTests COMMAND ApplicationTests)

    add_executable(TextStreamTests tests/TextStreamTests.cpp)
    target_link_libraries(TextStreamTests PRIVATE Kite::Core)
    add_test(NAME TextStreamTests COMMAND TextStreamTests)

    add_executable(TimerTests tests/TimerTests.cpp)
    target_link_libraries(TimerTests PRIVATE Kite::Core)
    add_test(NAME TimerTests COMMAND TimerTests)

    add_executable(ProcessTests tests/ProcessTests.cpp)
    target_link_libraries(ProcessTests PRIVATE Kite::Core)
    add_test(NAME ProcessTests COMMAND ProcessTests)

    add_executable(CsvTests tests/CsvTests.cpp)
    target_link_libraries(CsvTests PRIVATE Kite::Core)
    add_test(NAME CsvTests COMMAND CsvTests)

    add_executable(JsonTests tests/JsonTests.cpp)
    target_link_libraries(JsonTests PRIVATE Kite::Core)
    add_test(NAME JsonTests COMMAND JsonTests)

    add_executable(XmlTests tests/XmlTests.cpp)
    target_link_libraries(XmlTests PRIVATE Kite::Core)
    add_test(NAME XmlTests COMMAND XmlTests)

    add_executable(UrlTests tests/UrlTests.cpp)
    target_link_libraries(UrlTests PRIVATE Kite::Core)
    add_test(NAME UrlTests COMMAND UrlTests)

    add_executable(UuidTests tests/UuidTests.cpp)
    target_link_libraries(UuidTests PRIVATE Kite::Core)
    add_test(NAME UuidTests COMMAND UuidTests)

    add_executable(RandomGeneratorTests tests/RandomGeneratorTests.cpp)
    target_link_libraries(RandomGeneratorTests PRIVATE Kite::Core)
    add_test(NAME RandomGeneratorTests COMMAND RandomGeneratorTests)

    add_executable(RegularExpressionTests tests/RegularExpressionTests.cpp)
    target_link_libraries(RegularExpressionTests PRIVATE Kite::Core)
    add_test(NAME RegularExpressionTests COMMAND RegularExpressionTests)

    add_executable(FileSystemWatcherTests tests/FileSystemWatcherTests.cpp)
    target_link_libraries(FileSystemWatcherTests PRIVATE Kite::Core)
    add_test(NAME FileSystemWatcherTests COMMAND FileSystemWatcherTests)

    add_executable(StorageInfoTests tests/StorageInfoTests.cpp)
    target_link_libraries(StorageInfoTests PRIVATE Kite::Core)
    add_test(NAME StorageInfoTests COMMAND StorageInfoTests)

    add_executable(StandardPathsTests tests/StandardPathsTests.cpp)
    target_link_libraries(StandardPathsTests PRIVATE Kite::Core)
    add_test(NAME StandardPathsTests COMMAND StandardPathsTests)

    add_executable(EnvironmentTests tests/EnvironmentTests.cpp)
    target_link_libraries(EnvironmentTests PRIVATE Kite::Core)
    add_test(NAME EnvironmentTests COMMAND EnvironmentTests)

    if(KITE_BUILD_QT_PARITY_TESTS)
        find_package(Qt6 COMPONENTS Core QUIET)
        if(NOT Qt6_FOUND)
            find_package(Qt5 COMPONENTS Core QUIET)
        endif()
        if(Qt6_FOUND OR Qt5_FOUND)
            add_executable(QtParityTests
                tests/QtParityTests.cpp
                tests/QtParityCoreTypesTests.cpp
            )
            if(Qt6_FOUND)
                target_link_libraries(QtParityTests PRIVATE Kite::Core Qt6::Core)
                find_package(Qca-qt6 QUIET)
                if(Qca-qt6_FOUND)
                    target_link_libraries(QtParityTests PRIVATE qca-qt6)
                    target_compile_definitions(QtParityTests PRIVATE KITE_HAS_QCA)
                endif()
            else()
                target_link_libraries(QtParityTests PRIVATE Kite::Core Qt5::Core)
                find_package(Qca-qt5 QUIET)
                if(Qca-qt5_FOUND)
                    target_link_libraries(QtParityTests PRIVATE qca-qt5)
                    target_compile_definitions(QtParityTests PRIVATE KITE_HAS_QCA)
                endif()
            endif()

            if(KITE_ENABLE_SSL AND OpenSSL_FOUND)
                target_link_libraries(QtParityTests PRIVATE Kite::Network)
                target_compile_definitions(QtParityTests PRIVATE KITE_HAS_CRYPTO)
            endif()

            add_test(NAME QtParityTests COMMAND QtParityTests)

            if(NOT CMAKE_BUILD_TYPE STREQUAL "Debug")
                add_executable(QtBenchmarkTests tests/QtBenchmarkTests.cpp)
                if(Qt6_FOUND)
                    target_link_libraries(QtBenchmarkTests PRIVATE Kite::Kite Qt6::Core)
                else()
                    target_link_libraries(QtBenchmarkTests PRIVATE Kite::Kite Qt5::Core)
                endif()
                if(DEFINED KITE_BENCH_VARIANT_LABEL AND NOT KITE_BENCH_VARIANT_LABEL STREQUAL "")
                    target_compile_definitions(QtBenchmarkTests PRIVATE KITE_BENCH_VARIANT_LABEL="${KITE_BENCH_VARIANT_LABEL}")
                endif()
                if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
                    target_compile_options(QtBenchmarkTests PRIVATE -Wno-stringop-overflow)
                endif()
                add_test(NAME QtBenchmarkTests CONFIGURATIONS Release RelWithDebInfo MinSizeRel COMMAND QtBenchmarkTests)
            endif()
        endif()
    endif()

    add_executable(CommandLineParserTests tests/CommandLineParserTests.cpp)
    target_link_libraries(CommandLineParserTests PRIVATE Kite::Core)
    add_test(NAME CommandLineParserTests COMMAND CommandLineParserTests)

    add_executable(LocaleTests tests/LocaleTests.cpp)
    target_link_libraries(LocaleTests PRIVATE Kite::Core)
    add_test(NAME LocaleTests COMMAND LocaleTests)

    add_library(KiteTestPlugin SHARED tests/TestPlugin.cpp)
    add_executable(LibraryTests tests/LibraryTests.cpp)
    target_link_libraries(LibraryTests PRIVATE Kite::Core)
    target_compile_definitions(LibraryTests PRIVATE
        KITE_TEST_PLUGIN_PATH="$<TARGET_FILE:KiteTestPlugin>"
    )
    add_dependencies(LibraryTests KiteTestPlugin)
    add_test(NAME LibraryTests COMMAND LibraryTests)

    add_executable(WebSocketTests
        tests/WebSocketTests.cpp
        tests/WebSocketExtendedTests.cpp
    )
    target_link_libraries(WebSocketTests PRIVATE Kite::Network)
    add_test(NAME WebSocketTests COMMAND WebSocketTests)

    add_executable(CompressionTests tests/CompressionTests.cpp)
    target_link_libraries(CompressionTests PRIVATE Kite::Network)
    add_test(NAME CompressionTests COMMAND CompressionTests)

    add_executable(ArchiveTests tests/ArchiveTests.cpp)
    target_link_libraries(ArchiveTests PRIVATE Kite::Archive)
    if(KITE_ENABLE_LIBARCHIVE AND LibArchive_FOUND)
        target_link_libraries(ArchiveTests PRIVATE LibArchive::LibArchive)
    endif()
    add_test(NAME ArchiveTests COMMAND ArchiveTests)

    add_executable(SharedMemoryTests tests/SharedMemoryTests.cpp)
    target_link_libraries(SharedMemoryTests PRIVATE Kite::Core)
    find_package(OpenCV QUIET COMPONENTS core)
    if(OpenCV_FOUND)
        target_compile_definitions(SharedMemoryTests PRIVATE KITE_HAS_OPENCV_TESTS)
        target_include_directories(SharedMemoryTests PRIVATE ${OpenCV_INCLUDE_DIRS})
        target_link_libraries(SharedMemoryTests PRIVATE ${OpenCV_LIBS})
    endif()
    add_test(NAME SharedMemoryTests COMMAND SharedMemoryTests)

    add_executable(LocalSocketTests tests/LocalSocketTests.cpp)
    target_link_libraries(LocalSocketTests PRIVATE Kite::Core)
    add_test(NAME LocalSocketTests COMMAND LocalSocketTests)

    add_executable(ServiceTests tests/ServiceTests.cpp)
    target_link_libraries(ServiceTests PRIVATE Kite::Core)
    add_test(NAME ServiceTests COMMAND ServiceTests)

    add_executable(SchedulerTests tests/SchedulerTests.cpp)
    target_link_libraries(SchedulerTests PRIVATE Kite::Core)
    add_test(NAME SchedulerTests COMMAND SchedulerTests)

    add_executable(SqlTests
        tests/SqlTestModels.h
        tests/SqlTests.cpp
        tests/SqlTypedDslTests.cpp
        tests/SqlTypedDslMultiDbTests.cpp
        tests/SqlSecurityAndComplexDslTests.cpp
    )
    target_link_libraries(SqlTests PRIVATE Kite::Sql)
    add_test(NAME SqlTests COMMAND SqlTests)

    add_executable(MimeDatabaseTests tests/MimeDatabaseTests.cpp)
    target_link_libraries(MimeDatabaseTests PRIVATE Kite::Core)
    add_test(NAME MimeDatabaseTests COMMAND MimeDatabaseTests)

    add_executable(OAuth2Tests tests/OAuth2Tests.cpp)
    target_link_libraries(OAuth2Tests PRIVATE Kite::Network)
    add_test(NAME OAuth2Tests COMMAND OAuth2Tests)

    add_executable(HttpProxyTests
        tests/HttpProxyTests.cpp
        tests/HttpProxyTunnelsAndTlsTests.cpp
    )
    target_link_libraries(HttpProxyTests PRIVATE Kite::Network)
    if(KITE_ENABLE_SSL AND OpenSSL_FOUND)
        target_link_libraries(HttpProxyTests PRIVATE OpenSSL::SSL OpenSSL::Crypto)
    endif()
    add_test(NAME HttpProxyTests COMMAND HttpProxyTests)

    add_executable(WebServerTests
        tests/WebServerTests.cpp
        tests/WebServerAuthAndVhostTests.cpp
    )
    target_link_libraries(WebServerTests PRIVATE Kite::Network)
    add_test(NAME WebServerTests COMMAND WebServerTests)

    add_executable(KiteHeaderTests tests/KiteHeaderTests.cpp)
    target_link_libraries(KiteHeaderTests PRIVATE Kite::Kite)
    add_test(NAME KiteHeaderTests COMMAND KiteHeaderTests)

    add_executable(StdParityTests
        tests/StdParityTests.cpp
        tests/StdParityExtendedTests.cpp
    )
    target_link_libraries(StdParityTests PRIVATE Kite::Kite)
    add_test(NAME StdParityTests COMMAND StdParityTests)

    add_executable(StressAndPerfTests tests/StressAndPerfTests.cpp)
    target_link_libraries(StressAndPerfTests PRIVATE Kite::Kite)
    add_test(NAME StressAndPerfTests COMMAND StressAndPerfTests)

    add_executable(SchemaGenTests tests/SchemaGenTests.cpp)
    target_link_libraries(SchemaGenTests PRIVATE Kite::Core)
    kite_add_json_schema(
        TARGET SchemaGenTests
        INPUT tests/fixtures/cluster_config.json
        OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/generated/ClusterConfigSchema.h"
        NAMESPACE TestJsonSchema
        ROOT ClusterConfig
    )
    kite_add_xml_schema(
        TARGET SchemaGenTests
        INPUT tests/fixtures/device_profile.xml
        OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/generated/DeviceProfileSchema.h"
        NAMESPACE TestXmlSchema
    )
    kite_add_csv_schema(
        TARGET SchemaGenTests
        INPUT tests/fixtures/telemetry.csv
        OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/generated/TelemetryCsvSchema.h"
        NAMESPACE TestCsvSchema
        ROW_NAME SensorRow
        TABLE_NAME SensorTable
    )
    kite_add_settings_schema(
        TARGET SchemaGenTests
        INPUT tests/fixtures/app_config.ini
        OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/generated/AppSettingsSchema.h"
        NAMESPACE TestSettingsSchema
        ROOT AppConfig
    )
    add_test(NAME SchemaGenTests COMMAND SchemaGenTests)

    if(NOT CMAKE_BUILD_TYPE STREQUAL "Debug")
        add_executable(StdBenchmarkTests tests/StdBenchmarkTests.cpp)
        target_link_libraries(StdBenchmarkTests PRIVATE Kite::Kite)
        add_test(NAME StdBenchmarkTests CONFIGURATIONS Release RelWithDebInfo MinSizeRel COMMAND StdBenchmarkTests)
    endif()

    find_package(Python3 COMPONENTS Interpreter)
    if(Python3_FOUND)
        add_test(
            NAME StdUsageAudit
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/scripts/std_audit.py
        )
    endif()

    if(KITE_ENABLE_SSL AND OpenSSL_FOUND)
        add_executable(SslSocketTests tests/SslSocketTests.cpp)
        target_link_libraries(SslSocketTests PRIVATE Kite::Network OpenSSL::Crypto)
        add_test(NAME SslSocketTests COMMAND SslSocketTests)

        add_executable(CryptoTests tests/CryptoTests.cpp)
        target_link_libraries(CryptoTests PRIVATE Kite::Network)
        add_test(NAME CryptoTests COMMAND CryptoTests)
    endif()

    if(KITE_ENABLE_PCH AND NOT CMAKE_CXX_COMPILER_LAUNCHER MATCHES "ccache")
        set(KITE_PCH_TARGETS
            StringTests StringListTests FileTests DateTests TimeTests DateTimeTests TimeZoneTests
            ByteArrayTests VariantTests DirFileInfoTests SettingsTests SerialPortTests
            NetworkTests HttpClientTests HttpServerTests SmtpClientTests ThreadTests DebugTests
            ApplicationTests TextStreamTests TimerTests ProcessTests CsvTests JsonTests UrlTests
            XmlTests UuidTests RandomGeneratorTests RegularExpressionTests FileSystemWatcherTests
            StorageInfoTests StandardPathsTests EnvironmentTests CommandLineParserTests
            LocaleTests LibraryTests WebSocketTests CompressionTests ArchiveTests
            SharedMemoryTests LocalSocketTests ServiceTests SchedulerTests SqlTests KiteHeaderTests StdParityTests StdBenchmarkTests
        )
        if(KITE_ENABLE_SSL AND OpenSSL_FOUND)
            list(APPEND KITE_PCH_TARGETS SslSocketTests CryptoTests)
        endif()

        target_precompile_headers(StringTests PRIVATE
            <algorithm>
            <array>
            <atomic>
            <chrono>
            <condition_variable>
            <cstdint>
            <cstring>
            <filesystem>
            <fstream>
            <functional>
            <map>
            <memory>
            <mutex>
            <optional>
            <regex>
            <span>
            <sstream>
            <string>
            <string_view>
            <thread>
            <unordered_map>
            <unordered_set>
            <utility>
            <variant>
            <vector>
        )
        foreach(t ${KITE_PCH_TARGETS})
            if(NOT t STREQUAL "StringTests" AND TARGET ${t})
                target_precompile_headers(${t} REUSE_FROM StringTests)
            endif()
        endforeach()
    endif()
endif()

if(KITE_BUILD_EXAMPLES)
    add_subdirectory(examples/onvif_rtsp)
    add_subdirectory(examples/http_proxy_demo)
    add_subdirectory(examples/oauth2_smtp_demo)
    add_subdirectory(examples/reverse_proxy_webrtc_hls)
    add_subdirectory(examples/websocket_mjpeg)
    add_subdirectory(examples/shared_memory_ipc)
    add_subdirectory(examples/background_service)
    add_subdirectory(examples/sql_typed_dsl)
    add_subdirectory(examples/sql_migrations)
    add_subdirectory(examples/typed_schemas)
    add_subdirectory(examples/concurrency_showcase)
endif()

