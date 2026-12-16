cmake_minimum_required(VERSION 3.22)
project(HoustonMeter VERSION 1.0.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

message(STATUS "Configuring for processor: ${CMAKE_SYSTEM_PROCESSOR}")

set(_juce_candidates)
if(DEFINED JUCE_DIR AND NOT JUCE_DIR STREQUAL "")
    list(APPEND _juce_candidates "${JUCE_DIR}")
endif()
if(DEFINED ENV{JUCE_DIR} AND NOT "$ENV{JUCE_DIR}" STREQUAL "")
    list(APPEND _juce_candidates "$ENV{JUCE_DIR}")
endif()
list(APPEND _juce_candidates
    "${CMAKE_CURRENT_SOURCE_DIR}/../../../juce"
    "$ENV{HOME}/juce"
    "/home/juce")
list(REMOVE_DUPLICATES _juce_candidates)

set(JUCE_DIR_DEFAULT "")
foreach(_candidate IN LISTS _juce_candidates)
    get_filename_component(_candidate_abs "${_candidate}" ABSOLUTE)
    if(EXISTS "${_candidate_abs}/CMakeLists.txt")
        set(JUCE_DIR_DEFAULT "${_candidate_abs}")
        break()
    endif()
endforeach()

set(JUCE_DIR "${JUCE_DIR_DEFAULT}" CACHE PATH "Path to the JUCE checkout")
if(NOT EXISTS "${JUCE_DIR}/CMakeLists.txt")
    message(FATAL_ERROR
        "JUCE not found. Set JUCE_DIR, or place a JUCE checkout at "
        "${CMAKE_CURRENT_SOURCE_DIR}/../../../juce, /home/juce, or /home/<user>/juce.")
endif()
add_subdirectory("${JUCE_DIR}" JUCE)

set(_httplib_candidates)
if(DEFINED HTTPLIB_DIR AND NOT HTTPLIB_DIR STREQUAL "")
    list(APPEND _httplib_candidates "${HTTPLIB_DIR}")
endif()
if(DEFINED ENV{HTTPLIB_DIR} AND NOT "$ENV{HTTPLIB_DIR}" STREQUAL "")
    list(APPEND _httplib_candidates "$ENV{HTTPLIB_DIR}")
endif()
list(APPEND _httplib_candidates
    "${CMAKE_CURRENT_SOURCE_DIR}/../../../cpp-httplib"
    "$ENV{HOME}/cpp-httplib")
list(REMOVE_DUPLICATES _httplib_candidates)

set(HTTPLIB_DIR_DEFAULT "")
foreach(_candidate IN LISTS _httplib_candidates)
    get_filename_component(_candidate_abs "${_candidate}" ABSOLUTE)
    if(EXISTS "${_candidate_abs}/httplib.h")
        set(HTTPLIB_DIR_DEFAULT "${_candidate_abs}")
        break()
    endif()
endforeach()

set(HTTPLIB_DIR "${HTTPLIB_DIR_DEFAULT}" CACHE PATH "Path to the cpp-httplib checkout")
if(NOT EXISTS "${HTTPLIB_DIR}/httplib.h")
    message(FATAL_ERROR
        "cpp-httplib not found. Set HTTPLIB_DIR, or place a checkout at "
        "${CMAKE_CURRENT_SOURCE_DIR}/../../../cpp-httplib or $ENV{HOME}/cpp-httplib.")
endif()

set(_jack_include_candidates)
if(DEFINED JACK_INCLUDE_DIR AND NOT JACK_INCLUDE_DIR STREQUAL "")
    list(APPEND _jack_include_candidates "${JACK_INCLUDE_DIR}")
endif()
if(DEFINED CMAKE_SYSROOT AND NOT CMAKE_SYSROOT STREQUAL "")
    list(APPEND _jack_include_candidates "${CMAKE_SYSROOT}/usr/include")
endif()
if(DEFINED ARM_SYSROOT AND NOT ARM_SYSROOT STREQUAL "")
    list(APPEND _jack_include_candidates "${ARM_SYSROOT}/usr/include")
endif()
if(DEFINED PI_SYSROOT AND NOT PI_SYSROOT STREQUAL "")
    list(APPEND _jack_include_candidates "${PI_SYSROOT}/usr/include")
endif()
list(APPEND _jack_include_candidates
    "/usr/include"
    "/usr/local/include")
list(REMOVE_DUPLICATES _jack_include_candidates)

set(JACK_INCLUDE_DIR_DEFAULT "")
foreach(_candidate IN LISTS _jack_include_candidates)
    if(EXISTS "${_candidate}/jack/jack.h")
        set(JACK_INCLUDE_DIR_DEFAULT "${_candidate}")
        break()
    endif()
endforeach()

if(NOT JACK_INCLUDE_DIR_DEFAULT STREQUAL "")
    set(JACK_INCLUDE_DIR "${JACK_INCLUDE_DIR_DEFAULT}" CACHE PATH "Path to JACK headers" FORCE)
else()
    set(JACK_INCLUDE_DIR "" CACHE PATH "Path to JACK headers")
endif()
if(NOT EXISTS "${JACK_INCLUDE_DIR}/jack/jack.h")
    find_path(JACK_INCLUDE_DIR NAMES jack/jack.h REQUIRED)
endif()

find_library(JACK_LIBRARY NAMES jack REQUIRED)
if(NOT JACK_LIBRARY)
    message(FATAL_ERROR "libjack was not found. Install JACK development headers/libraries first.")
endif()

juce_add_console_app(HoustonMeterService
    PRODUCT_NAME "HoustonMeter"
    VERSION "1.0.0"
)

set_target_properties(HoustonMeterService PROPERTIES
    OUTPUT_NAME "houston_meter_service"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
)

target_sources(HoustonMeterService PRIVATE
    src/Log.cpp
    src/Log.h
    src/Main.cpp
    src/http/HttpApiServer.cpp
    src/http/HttpApiServer.h
    src/meter/MeterEngine.cpp
    src/meter/MeterEngine.h
)

target_include_directories(HoustonMeterService PRIVATE
    src
    "${JACK_INCLUDE_DIR}"
    "${HTTPLIB_DIR}"
)

target_compile_definitions(HoustonMeterService PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
)

target_link_libraries(HoustonMeterService PRIVATE
    juce::juce_core
    ${JACK_LIBRARY}
)

target_compile_options(HoustonMeterService PRIVATE
    $<$<CONFIG:Release>:-O3 -DNDEBUG>
    $<$<CONFIG:Debug>:-O0 -g>
)
