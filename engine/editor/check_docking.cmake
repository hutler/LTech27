string(RANDOM LENGTH 12 run)
set(work "${REPORTS}/${run}")
file(MAKE_DIRECTORY "${work}")
foreach(mode IN ITEMS save restore)
    execute_process(COMMAND "${EDITOR}" "--check-${mode}" "${work}"
        WORKING_DIRECTORY "${work}" RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE err TIMEOUT 70)
    message(STATUS "${mode} ${out}")
    if(NOT result STREQUAL "0")
        message(FATAL_ERROR "${mode} failed (${result}): ${err}\nReports: ${work}")
    endif()
endforeach()
message(STATUS "Verified GPU frames and layout across processes in ${work}")

