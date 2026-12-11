# trap: the open is held past this run's limit, so an exit at all is the CLI's own deadline: no clock judges a slow start (the coverage tool)

set(ENV{HAVNE_CLI_CONNECT_MS} 500)
set(ENV{ECUIO_FAKE_OPEN_DELAY_MS} 60000)
set(ENV{ECUIO_SUR_OPEN_MS} 120000)
if(NOT DEFINED VERB)
    set(VERB stream)
endif()
if(VERB STREQUAL "log")
    set(args log "j2534://${DLL}" "${CMAKE_CURRENT_BINARY_DIR}/deadline-log" --seconds 1)
else()
    set(args stream "j2534://${DLL}" --seconds 1)
endif()
execute_process(COMMAND ${CLI} ${args}
    RESULT_VARIABLE code
    OUTPUT_VARIABLE out
    ERROR_VARIABLE err
    TIMEOUT 50)
if(NOT code STREQUAL "3")
    message(FATAL_ERROR "havne-cli exited ${code}, not 3 (a timeout: it waited for the open)\n${out}\n${err}")
endif()
if(NOT out MATCHES "\"type\":\"error\"" OR
   NOT out MATCHES "the connect didn't finish within 1 s")
    message(FATAL_ERROR "no deadline error line:\n${out}")
endif()
string(FIND "${out}" "{\"type\":\"start\"" at_start)
if(NOT at_start EQUAL 0)
    message(FATAL_ERROR "the start line isn't first:\n${out}")
endif()
