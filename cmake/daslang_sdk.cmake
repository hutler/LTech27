# Use the compiler DLL in the published Windows wheel. Python is not needed.
set(das_sdk_dir "${CMAKE_BINARY_DIR}/daslang-0.6.5")
file(MAKE_DIRECTORY "${das_sdk_dir}")
set(das_sdk_archive "${das_sdk_dir}/runtime.zip")
file(DOWNLOAD
    "https://github.com/GaijinEntertainment/daScript/releases/download/v0.6.5/daslang-0.6.5-py3-none-win_amd64.whl"
    "${das_sdk_archive}" EXPECTED_HASH SHA256=f5b1bdecefd9827c8008375aeef24810481cab81fb3bd8354fb918016133c7b4 TLS_VERIFY ON)
file(DOWNLOAD "https://raw.githubusercontent.com/GaijinEntertainment/daScript/v0.6.5/include/daScript/daScriptC.h"
    "${das_sdk_dir}/daScriptC.h" EXPECTED_HASH SHA256=c5877648dc6e275d1952f5afec657bf6d2cb176e631acd8521be67de6da36f05 TLS_VERIFY ON)
set(ltech_das "${das_sdk_dir}/daslang/_sdk")
if(NOT EXISTS "${ltech_das}/bin/libDaScriptDyn_runtime.dll" OR NOT EXISTS "${das_sdk_dir}/extracted")
    file(ARCHIVE_EXTRACT INPUT "${das_sdk_archive}" DESTINATION "${das_sdk_dir}" PATTERNS
        "daslang/_sdk/bin/libDaScriptDyn.dll" "daslang/_sdk/bin/libDaScriptDyn_runtime.dll" "daslang/_sdk/lib/libDaScriptDyn.lib"
        "daslang/_sdk/daslib/*" "daslang/_sdk/LICENSE" "daslang/_sdk/*.LICENSE")
    file(TOUCH "${das_sdk_dir}/extracted")
endif()
add_library(ltech_das SHARED IMPORTED)
set_target_properties(ltech_das PROPERTIES IMPORTED_IMPLIB "${ltech_das}/lib/libDaScriptDyn.lib"
    IMPORTED_LOCATION "${ltech_das}/bin/libDaScriptDyn.dll" INTERFACE_INCLUDE_DIRECTORIES "${das_sdk_dir}"
    INTERFACE_COMPILE_DEFINITIONS DAS_ENABLE_DLL=1)
file(GLOB das_notices "${ltech_das}/*.LICENSE")
function(ltech_deploy_das target destination)
    add_custom_target(${target}
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${destination}/licenses/daslang"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE:ltech_das>" "${ltech_das}/bin/libDaScriptDyn_runtime.dll" "${destination}"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${ltech_das}/LICENSE" ${das_notices} "${destination}/licenses/daslang"
        COMMAND "${CMAKE_COMMAND}" -E copy_directory_if_different "${ltech_das}/daslib" "${destination}/daslib"
        VERBATIM)
endfunction()
