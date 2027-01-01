# File/layer: app/bridge_sources.cmake | CMake, included by app/
# Testing: HARNESS: build-time; app_bridge compiles this list once for app_ui,
#     test_bridge and bench_bridge, so a file missing from it fails all three links.

# SessionBridge's own sources: the files that define the class and its
# models. A new bridge source joins this list alone.
set(APP_BRIDGE_SOURCES
    ${CMAKE_CURRENT_LIST_DIR}/bridge/bridge_awake.cpp
    ${CMAKE_CURRENT_LIST_DIR}/bridge/bridge_conditions.cpp
    ${CMAKE_CURRENT_LIST_DIR}/bridge/bridge_connect.cpp
    ${CMAKE_CURRENT_LIST_DIR}/bridge/bridge_diagnostics.cpp
    ${CMAKE_CURRENT_LIST_DIR}/bridge/bridge_diagnostics_entries.cpp
    ${CMAKE_CURRENT_LIST_DIR}/bridge/bridge_diagnostics_text.cpp
    ${CMAKE_CURRENT_LIST_DIR}/bridge/bridge_files.cpp
    ${CMAKE_CURRENT_LIST_DIR}/bridge/bridge_members.inc
    ${CMAKE_CURRENT_LIST_DIR}/bridge/bridge_module_codes.cpp
    ${CMAKE_CURRENT_LIST_DIR}/bridge/bridge_triage.cpp
    ${CMAKE_CURRENT_LIST_DIR}/bridge/bridge_profiles.cpp
    ${CMAKE_CURRENT_LIST_DIR}/bridge/bridge_recorder.cpp
    ${CMAKE_CURRENT_LIST_DIR}/bridge/bridge_recordings.cpp
    ${CMAKE_CURRENT_LIST_DIR}/bridge/bridge_room.cpp
    ${CMAKE_CURRENT_LIST_DIR}/bridge/bridge_sessioninfo.cpp
    ${CMAKE_CURRENT_LIST_DIR}/bridge/bridge_setup.cpp
    ${CMAKE_CURRENT_LIST_DIR}/bridge/bridge_store.cpp
    ${CMAKE_CURRENT_LIST_DIR}/bridge/bridge_support.cpp
    ${CMAKE_CURRENT_LIST_DIR}/bridge/bridge_together.cpp
    ${CMAKE_CURRENT_LIST_DIR}/bridge/bridgeformats.h
    ${CMAKE_CURRENT_LIST_DIR}/bridge/bridgeseams.h
    ${CMAKE_CURRENT_LIST_DIR}/bridge/bridgestate.h
    ${CMAKE_CURRENT_LIST_DIR}/bridge/bridgetext.h
    ${CMAKE_CURRENT_LIST_DIR}/bridge/corewords.h
    ${CMAKE_CURRENT_LIST_DIR}/bridge/choicerows.h
    ${CMAKE_CURRENT_LIST_DIR}/operation/consent_words.cpp
    ${CMAKE_CURRENT_LIST_DIR}/operation/consent_words.h
    ${CMAKE_CURRENT_LIST_DIR}/operation/consentflow.cpp
    ${CMAKE_CURRENT_LIST_DIR}/operation/consentflow_worker.cpp
    ${CMAKE_CURRENT_LIST_DIR}/operation/operationflow.cpp
    ${CMAKE_CURRENT_LIST_DIR}/operation/operation_copies.cpp
    ${CMAKE_CURRENT_LIST_DIR}/operation/operation_journals.cpp
    ${CMAKE_CURRENT_LIST_DIR}/operation/consentflow.h
    ${CMAKE_CURRENT_LIST_DIR}/recording/framelistmodel.cpp
    ${CMAKE_CURRENT_LIST_DIR}/recording/framelistmodel.h
    ${CMAKE_CURRENT_LIST_DIR}/platform/hostclock.h
    ${CMAKE_CURRENT_LIST_DIR}/bridge/sessionbridge.cpp
    ${CMAKE_CURRENT_LIST_DIR}/bridge/sessionbridge.h
    ${CMAKE_CURRENT_LIST_DIR}/signals/signallistmodel.cpp
    ${CMAKE_CURRENT_LIST_DIR}/signals/signallistmodel_chart.cpp
    ${CMAKE_CURRENT_LIST_DIR}/signals/signallistmodel.h
    ${CMAKE_CURRENT_LIST_DIR}/signals/signalmodules.cpp
    ${CMAKE_CURRENT_LIST_DIR}/signals/signalmodules.h
    ${CMAKE_CURRENT_LIST_DIR}/signals/signalplot.cpp
)
