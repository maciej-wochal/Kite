cmake_minimum_required(VERSION 3.16)

project(SqlMigrationsExample LANGUAGES CXX)

if(TARGET Kite::kite_sql_gen AND KITE_ENABLE_SQLITE AND (NOT KITE_STATIC_SQL_DRIVERS OR SQLite3_FOUND))
    add_executable(SqlMigrationsExample main.cpp)
    target_link_libraries(SqlMigrationsExample PRIVATE Kite::Kite)

    kite_add_sql_schema(
        TARGET SqlMigrationsExample
        OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/MigratedSchema.h"
        MIGRATIONS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/migrations"
        NAMESPACE "Db::Plant"
        CONNECTION "plant"
    )
endif()
