cmake_minimum_required(VERSION 3.16)

project(TypedSchemasExample LANGUAGES CXX)

if(TARGET Kite::kite_json_gen AND TARGET Kite::kite_xml_gen AND TARGET Kite::kite_csv_gen AND TARGET Kite::kite_settings_gen)
    add_executable(TypedSchemasExample main.cpp)
    target_link_libraries(TypedSchemasExample PRIVATE Kite::Kite)

    kite_add_json_schema(
        TARGET TypedSchemasExample
        INPUT "${CMAKE_CURRENT_SOURCE_DIR}/cluster.json"
        OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/ClusterSchema.h"
        NAMESPACE AppModels
        ROOT ClusterConfig
    )

    kite_add_xml_schema(
        TARGET TypedSchemasExample
        INPUT "${CMAKE_CURRENT_SOURCE_DIR}/profile.xml"
        OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/ProfileSchema.h"
        NAMESPACE AppModels
    )

    kite_add_csv_schema(
        TARGET TypedSchemasExample
        INPUT "${CMAKE_CURRENT_SOURCE_DIR}/sensors.csv"
        OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/SensorsCsvSchema.h"
        NAMESPACE AppModels
        ROW_NAME SensorReading
        TABLE_NAME SensorTable
    )

    kite_add_settings_schema(
        TARGET TypedSchemasExample
        INPUT "${CMAKE_CURRENT_SOURCE_DIR}/service.ini"
        OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/ServiceSettingsSchema.h"
        NAMESPACE AppModels
        ROOT ServiceConfig
    )
endif()
