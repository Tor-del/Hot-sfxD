# Use the official public headers together with the exports of the installed
# Windows runtime. The Windows OBS installation does not include obs.lib.
set(OBS_SOURCE_DIR "" CACHE PATH "Official source tree matching the installed OBS Studio")
set(OBS_INSTALL_DIR "C:/Program Files/obs-studio" CACHE PATH "OBS Studio installation")
set(obs_dll "${OBS_INSTALL_DIR}/bin/64bit/obs.dll")
if(NOT EXISTS "${OBS_SOURCE_DIR}/libobs/obs-module.h" OR NOT EXISTS "${obs_dll}")
    message(FATAL_ERROR "Set OBS_SOURCE_DIR and OBS_INSTALL_DIR, or provide a libobs 33 SDK.")
endif()

set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${obs_dll}")
get_filename_component(msvc_bin "${CMAKE_LINKER}" DIRECTORY)
execute_process(COMMAND "${msvc_bin}/dumpbin.exe" /nologo /exports "${obs_dll}"
                OUTPUT_VARIABLE obs_exports COMMAND_ERROR_IS_FATAL ANY)
string(REGEX MATCHALL "\n +[0-9]+ +[0-9A-Fa-f]+ +[0-9A-Fa-f]+ +[A-Za-z_][A-Za-z_0-9]*"
       obs_export_lines "${obs_exports}")
set(obs_def "${CMAKE_CURRENT_BINARY_DIR}/obs-runtime.def")
set(obs_import "${CMAKE_CURRENT_BINARY_DIR}/obs-runtime.lib")
set(obs_definition "LIBRARY obs.dll\nEXPORTS\n")
foreach(line IN LISTS obs_export_lines)
    string(REGEX REPLACE ".* +([A-Za-z_][A-Za-z_0-9]*)$" "  \\1" symbol "${line}")
    string(APPEND obs_definition "${symbol}\n")
endforeach()
file(WRITE "${obs_def}" "${obs_definition}")
execute_process(COMMAND "${CMAKE_AR}" /nologo /machine:x64 "/def:${obs_def}" "/out:${obs_import}"
                COMMAND_ERROR_IS_FATAL ANY)

set(OBS_RELEASE_CANDIDATE 0)
set(OBS_BETA 0)
configure_file("${OBS_SOURCE_DIR}/libobs/obsconfig.h.in" "${CMAKE_CURRENT_BINARY_DIR}/obsconfig.h" @ONLY)
add_library(OBS::libobs SHARED IMPORTED)
set_target_properties(OBS::libobs PROPERTIES
    IMPORTED_IMPLIB "${obs_import}"
    IMPORTED_LOCATION "${obs_dll}"
    INTERFACE_INCLUDE_DIRECTORIES "${OBS_SOURCE_DIR}/libobs;${CMAKE_CURRENT_BINARY_DIR}"
)
