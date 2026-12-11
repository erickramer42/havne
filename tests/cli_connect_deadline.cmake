# File/layer: tests/cli_connect_deadline.cmake | test-only, cmake -P, Windows
# Testing: HARNESS (CliConnectTest): havne-cli ends a connect that runs
#          past its deadline
#
#   cmake -DCLI=<havne-cli> -DDLL=<fake_j2534.dll> -P cli_connect_deadline.cmake
#
# trap: the open's 15 s hold, not a fixed bound, tells a CLI that waited for it from a slow start (the coverage tool)

set(ENV{HAVNE_CLI_CONNECT_MS} 500)
set(ENV{ECUIO_FAKE_OPEN_DELAY_MS} 15000)
set(ENV{ECUIO_SUR_OPEN_MS} 30000)
string(TIMESTAMP started "%s")
# VERB: stream (the default) or log, which writes nothing before its
# connect and so gets its start line before the error line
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
    TIMEOUT 20)
string(TIMESTAMP ended "%s")
math(EXPR took "${ended} - ${started}")
if(NOT code STREQUAL "3")
    message(FATAL_ERROR "havne-cli exited ${code}, not 3\n${out}\n${err}")
endif()
if(NOT out MATCHES "\"type\":\"error\"" OR
   NOT out MATCHES "the connect didn't finish within 1 s")
    message(FATAL_ERROR "no deadline error line:\n${out}")
endif()
string(FIND "${out}" "{\"type\":\"start\"" at_start)
if(NOT at_start EQUAL 0)
    message(FATAL_ERROR "the start line isn't first:\n${out}")
endif()
if(took GREATER_EQUAL 15)
    message(FATAL_ERROR "havne-cli took ${took} s: it waited for the open")
endif()
