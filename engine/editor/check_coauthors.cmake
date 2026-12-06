string(RANDOM LENGTH 10 run)
set(dir "${REPORTS}/${run}")
file(MAKE_DIRECTORY "${dir}")
execute_process(COMMAND "${TEST}" prepare "${dir}" COMMAND_ERROR_IS_FATAL ANY)
file(SHA256 "${dir}/collaboration.ltmap" before)
# A CMake process pipeline starts both editors concurrently.
execute_process(COMMAND "${TEST}" West "${dir}" COMMAND "${TEST}" East "${dir}" TIMEOUT 20 COMMAND_ERROR_IS_FATAL ANY)
file(SHA256 "${dir}/collaboration.ltmap" after)
if(NOT before STREQUAL after)
    message(FATAL_ERROR "Editing submaps rewrote the world manifest")
endif()
execute_process(COMMAND "${TEST}" verify "${dir}" COMMAND_ERROR_IS_FATAL ANY)

