cmake_minimum_required(VERSION 3.24)
project(msla_display_emulator LANGUAGES CXX)

if(NOT WIN32 OR NOT CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    message(FATAL_ERROR "Use MinGW-w64 GCC on Windows: the firmware uses GNU C++ extensions.")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS ON)

set(EMULATED_DIR "${CMAKE_CURRENT_SOURCE_DIR}/emulated")
foreach(directory src include data)
    if(NOT IS_DIRECTORY "${EMULATED_DIR}/${directory}")
        message(FATAL_ERROR "Copy the PlatformIO project's ${directory}/ to emulated/${directory}/.")
    endif()
endforeach()

set(SFML_STATIC_LIBRARIES ON)
find_package(SFML 2.6.2 EXACT QUIET COMPONENTS graphics window system)
if(NOT SFML_FOUND)
    include(FetchContent)
    set(BUILD_SHARED_LIBS OFF)
    set(SFML_BUILD_AUDIO OFF)
    set(SFML_BUILD_NETWORK OFF)
    FetchContent_Declare(sfml
        GIT_REPOSITORY https://github.com/SFML/SFML.git
        GIT_TAG 2.6.2
        GIT_SHALLOW TRUE
    )
    FetchContent_MakeAvailable(sfml)
endif()

file(GLOB_RECURSE firmware_sources CONFIGURE_DEPENDS "${EMULATED_DIR}/src/*.cpp" "${EMULATED_DIR}/src/*.cc")
add_library(display_firmware OBJECT ${firmware_sources})
target_include_directories(display_firmware PRIVATE src/compat "${EMULATED_DIR}/src" "${EMULATED_DIR}/include")

add_executable(msla-display-emulator
    src/main.cpp
    src/window/serial_panel.cpp
    src/window/packet_journal.cpp
    src/runtime/com_port.cpp
    src/runtime/serial_preference.cpp
    src/runtime/runtime.cpp
    src/runtime/buzzer_audio.cpp
    src/runtime/filesystem.cpp
    src/runtime/touch.cpp
    src/display/tft.cpp
    src/display/tft_shapes.cpp
    src/display/tft_text.cpp
)
target_include_directories(msla-display-emulator PRIVATE src/compat "${EMULATED_DIR}/include")
target_compile_definitions(msla-display-emulator PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(msla-display-emulator PRIVATE display_firmware sfml-graphics winmm)
target_link_options(msla-display-emulator PRIVATE -static)

add_custom_target(display_assets
    COMMAND "${CMAKE_COMMAND}" -E copy_directory "${EMULATED_DIR}/data" "$<TARGET_FILE_DIR:msla-display-emulator>/data"
    VERBATIM
)
add_dependencies(msla-display-emulator display_assets)
