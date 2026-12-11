execute_process(COMMAND ${READELF} --notes ${BINARY}
    RESULT_VARIABLE code
    OUTPUT_VARIABLE notes
    ERROR_VARIABLE err)
if(NOT code EQUAL 0)
    message(FATAL_ERROR "readelf --notes ${BINARY} exited ${code}\n${err}")
endif()
foreach(probe session_start session_close frame)
    if(NOT notes MATCHES "Provider: ecuio[ \t\r\n]+Name: ${probe}[ \t\r\n]")
        message(FATAL_ERROR "${BINARY} has no USDT probe ecuio:${probe}\n${notes}")
    endif()
endforeach()
message(STATUS "${BINARY}: ecuio:session_start, session_close and frame")
