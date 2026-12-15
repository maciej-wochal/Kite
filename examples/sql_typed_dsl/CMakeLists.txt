cmake_minimum_required(VERSION 3.16)

project(SqlTypedDslExample LANGUAGES CXX)

if(TARGET Kite::kite_sql_gen AND KITE_ENABLE_SQLITE AND (NOT KITE_STATIC_SQL_DRIVERS OR SQLite3_FOUND))
    add_executable(SqlTypedDslExample main.cpp)
    target_link_libraries(SqlTypedDslExample PRIVATE Kite::Kite)

    kite_add_sql_schema(
        TARGET SqlTypedDslExample
        OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/TelemetrySchema.h"
        INIT_SQL "${CMAKE_CURRENT_SOURCE_DIR}/schema.sql"
        NAMESPACE "Db::Telemetry"
        CONNECTION "telemetry"
    )
endif()
