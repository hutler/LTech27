# Use the compiler DLL in the published Windows wheel. Python is not needed.
set(room_sdk "${CMAKE_BINARY_DIR}/daslang-0.6.5")
file(MAKE_DIRECTORY "${room_sdk}")
set(room_archive "${room_sdk}/runtime.zip")
file(DOWNLOAD
    "https://github.com/GaijinEntertainment/daScript/releases/download/v0.6.5/daslang-0.6.5-py3-none-win_amd64.whl"
    "${room_archive}" EXPECTED_HASH SHA256=f5b1bdecefd9827c8008375aeef24810481cab81fb3bd8354fb918016133c7b4 TLS_VERIFY ON)
file(DOWNLOAD "https://raw.githubusercontent.com/GaijinEntertainment/daScript/v0.6.5/include/daScript/daScriptC.h"
    "${room_sdk}/daScriptC.h" EXPECTED_HASH SHA256=c5877648dc6e275d1952f5afec657bf6d2cb176e631acd8521be67de6da36f05 TLS_VERIFY ON)
set(room_das "${room_sdk}/daslang/_sdk")
if(NOT EXISTS "${room_das}/bin/libDaScriptDyn_runtime.dll" OR NOT EXISTS "${room_sdk}/extracted")
    file(ARCHIVE_EXTRACT INPUT "${room_archive}" DESTINATION "${room_sdk}" PATTERNS
        "daslang/_sdk/bin/libDaScriptDyn.dll" "daslang/_sdk/bin/libDaScriptDyn_runtime.dll" "daslang/_sdk/lib/libDaScriptDyn.lib"
        "daslang/_sdk/daslib/*" "daslang/_sdk/LICENSE" "daslang/_sdk/*.LICENSE")
    file(TOUCH "${room_sdk}/extracted")
endif()
add_library(room_das SHARED IMPORTED)
set_target_properties(room_das PROPERTIES IMPORTED_IMPLIB "${room_das}/lib/libDaScriptDyn.lib"
    IMPORTED_LOCATION "${room_das}/bin/libDaScriptDyn.dll" INTERFACE_INCLUDE_DIRECTORIES "${room_sdk}")
file(GLOB room_notices "${room_das}/*.LICENSE")
set(room_bin "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/$<CONFIG>")
add_custom_target(script_runtime
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${room_bin}/licenses/daslang"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE:room_das>" "${room_das}/bin/libDaScriptDyn_runtime.dll" "${room_bin}"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${room_das}/LICENSE" ${room_notices} "${room_bin}/licenses/daslang"
    COMMAND "${CMAKE_COMMAND}" -E copy_directory_if_different "${room_das}/daslib" "${room_bin}/daslib"
    VERBATIM)
add_custom_target(framework_scripts DEPENDS script_runtime
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${room_bin}/scripts"
    COMMAND "${CMAKE_COMMAND}" -E copy_directory_if_different "${CMAKE_CURRENT_SOURCE_DIR}/../game/gameplay" "${room_bin}/scripts/gameplay"
    COMMAND "${CMAKE_COMMAND}" -E copy_directory_if_different "${CMAKE_CURRENT_SOURCE_DIR}/../game/librequake/gameplay" "${room_bin}/scripts/gameplay/classes"
    VERBATIM)
add_custom_target(room_scripts DEPENDS framework_scripts
    COMMAND "${CMAKE_COMMAND}" -E copy_directory_if_different "${CMAKE_CURRENT_SOURCE_DIR}/../game/room/maps" "${room_bin}/maps"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/../game/room/objects.das" "${room_bin}/scripts"
    VERBATIM)
add_custom_target(episode_scripts DEPENDS framework_scripts
    COMMAND "${CMAKE_COMMAND}" -E copy_directory_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/../game/librequake/scripts" "${room_bin}/scripts/librequake"
    VERBATIM)
