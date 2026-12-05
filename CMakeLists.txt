cmake_minimum_required(VERSION 3.24)
project(hot-sfxd VERSION 2.1.0 LANGUAGES CXX)

find_package(libobs 33 CONFIG QUIET)
if(NOT TARGET OBS::libobs)
    if(NOT MSVC OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8 OR NOT CMAKE_VS_PLATFORM_NAME STREQUAL "x64")
        message(FATAL_ERROR "Supply a libobs 33 SDK via CMAKE_PREFIX_PATH.")
    endif()
    include(cmake/InstalledObs.cmake)
endif()

add_library(${PROJECT_NAME} MODULE
    src/filter.cpp
    src/filter-properties.cpp
    src/fft-presets.cpp
    src/frequency-response.cpp
    src/plugin.cpp
    src/radio-cue.cpp
    src/radio-monitor.cpp
    src/spectral-filter.cpp
)
target_compile_features(${PROJECT_NAME} PRIVATE cxx_std_20)
target_link_libraries(${PROJECT_NAME} PRIVATE OBS::libobs)
set_target_properties(${PROJECT_NAME} PROPERTIES PREFIX "")
if(MSVC)
    target_compile_options(${PROJECT_NAME} PRIVATE /utf-8 /W4)
    set_property(TARGET ${PROJECT_NAME} PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

install(TARGETS ${PROJECT_NAME} RUNTIME DESTINATION ${PROJECT_NAME} LIBRARY DESTINATION ${PROJECT_NAME})
install(DIRECTORY data DESTINATION ${PROJECT_NAME})
install(FILES LICENSE DESTINATION ${PROJECT_NAME})

include(CTest)
if(BUILD_TESTING)
    add_executable(plugin-smoke-test tests/plugin-smoke.cpp)
    target_compile_features(plugin-smoke-test PRIVATE cxx_std_20)
    target_link_libraries(plugin-smoke-test PRIVATE OBS::libobs)
    foreach(rate IN ITEMS 44100 48000)
        add_test(NAME plugin-smoke-${rate} COMMAND plugin-smoke-test
                 "$<TARGET_FILE:${PROJECT_NAME}>" "${CMAKE_CURRENT_SOURCE_DIR}/data" "${CMAKE_CURRENT_BINARY_DIR}" ${rate})
        set_tests_properties(plugin-smoke-${rate} PROPERTIES
            ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:OBS::libobs>"
            TIMEOUT 30)
    endforeach()
endif()
