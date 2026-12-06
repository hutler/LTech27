string(RANDOM LENGTH 10 run)
set(work "${REPORTS}/${run}")
file(MAKE_DIRECTORY "${work}")
file(COPY "${CMAKE_CURRENT_LIST_DIR}/examples/stream_west.das" DESTINATION "${work}")
foreach(mode IN ITEMS write read)
    execute_process(COMMAND "${EDITOR}" "--check-map-${mode}" "${work}" WORKING_DIRECTORY "${work}"
        RESULT_VARIABLE code OUTPUT_VARIABLE out ERROR_VARIABLE err TIMEOUT 65)
    if(NOT code STREQUAL "0")
        message(FATAL_ERROR "${mode} failed: ${out} ${err} (${work})")
    endif()
endforeach()
message(STATUS "${out} Map files: ${work}")

