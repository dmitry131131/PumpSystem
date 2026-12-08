cmake_minimum_required(VERSION 4.1.0)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

project(Monitor)

set(TARGET Monitor)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Points the webview at the local Monitor page.
set(HTML_FILE "file://${CMAKE_CURRENT_SOURCE_DIR}/html/index.html")

add_executable(${TARGET})

# Loads CPM to fetch the desktop application dependencies.
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/CPM.cmake) 

# TODO: Add GoogleTest through CPM when enabling the test target.

find_package(Threads)

# Provides command-line option parsing.
CPMAddPackage(
    NAME CLI11
    GIT_REPOSITORY "https://github.com/CLIUtils/CLI11"
    VERSION 2.5.0
)

# Provides JSON serialization for pump settings and snapshots.
CPMAddPackage(
    NAME nlohmann_json
    GIT_REPOSITORY "https://github.com/nlohmann/json.git"
    VERSION 3.12.0
)

# Provides the native window and JavaScript bindings.
CPMAddPackage(
    NAME webview
    GIT_REPOSITORY "https://github.com/webview/webview.git"
    GIT_TAG 0.12.0
)

# Downloads the serial library so it can be built with the Monitor compiler.
CPMAddPackage(
    NAME serial
    GIT_REPOSITORY "https://github.com/wjwwood/serial.git"
    GIT_TAG 1.2.1
    DOWNLOAD_ONLY YES
)
message(STATUS "serial source dir: ${serial_SOURCE_DIR}")

file(GLOB_RECURSE SERIAL_SOURCES
    "${serial_SOURCE_DIR}/src/*.cc"
)

add_library(serial STATIC ${SERIAL_SOURCES})
target_include_directories(serial PUBLIC
    "${serial_SOURCE_DIR}/include"
)

# TODO: Check GTK and WebKitGTK development dependencies during configuration.

target_link_libraries(${TARGET} PRIVATE CLI11::CLI11 serial webview::core nlohmann_json::nlohmann_json Threads::Threads)

target_include_directories(${TARGET} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include ${CMAKE_CURRENT_SOURCE_DIR}/../Include)

target_compile_options(${TARGET} PUBLIC
    -Wall 
    -Wextra 
    $<$<CONFIG:DEBUG>:-g -fsanitize=address>
    $<$<CONFIG:RELEASE>:-O3>
)

target_compile_definitions(${TARGET} PRIVATE 
    HTML_FILE="${HTML_FILE}"
)

# Links filesystem support and enables AddressSanitizer for debug builds.
target_link_options(${TARGET} PRIVATE -lstdc++fs 
    $<$<CONFIG:DEBUG>: -fsanitize=address>
)

add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/src)

set_target_properties(${TARGET}
                      PROPERTIES
                      RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

install(TARGETS ${TARGET}
        RUNTIME DESTINATION bin)