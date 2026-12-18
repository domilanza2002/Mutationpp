# Intentional termination runs in a child process.
execute_process(COMMAND "${PROGRAM}" "${MODE}"
    RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE errors TIMEOUT 15)
if(NOT "${status}" STREQUAL "${EXPECTED}" OR NOT "${output}" MATCHES "${MARKER}")
    message(FATAL_ERROR "Unexpected termination: ${status}\n${output}\n${errors}")
endif()
if("${output}" MATCHES "UNRELATED_PEER_MARKER")
    message(FATAL_ERROR "Reported another thread's exception")
endif()
