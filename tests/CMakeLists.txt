find_package(GTest QUIET)

if(NOT GTest_FOUND)
    include(FetchContent)
    FetchContent_Declare(
        googletest
        GIT_REPOSITORY https://github.com/google/googletest.git
        GIT_TAG v1.14.0
    )
    set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(googletest)
endif()

if(TARGET havne-cli)
    option(HAVNE_CLI_TEST_SEAMS
        "havne-cli reads HAVNE_CLI_ASK_TERMINAL (tests only)" OFF)
    if(HAVNE_CLI_TEST_SEAMS)
        target_compile_definitions(havne-cli PRIVATE HAVNE_CLI_TEST_SEAMS=1)
    endif()
endif()

set(_app_source_env "HAVNE_TEST_SOURCE_DIR=${CMAKE_SOURCE_DIR}")
set(_app_j2534 OFF)
if(WIN32 OR (CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT ANDROID))
    set(_app_j2534 ON)
endif()
if(_app_j2534)
    set(_app_fake_props ENVIRONMENT_MODIFICATION
        "FAKE_J2534_DLL_PATH=set:$<TARGET_FILE:fake_j2534>")
endif()

if(MSVC)
    add_compile_definitions(_CRT_SECURE_NO_WARNINGS)
endif()

set(_app_test_opt "")
foreach(_lang C CXX)
    string(REGEX MATCHALL "(^| )[-/]O[0-9a-z]*" _found " ${CMAKE_${_lang}_FLAGS_RELEASE}")
    string(REGEX REPLACE "(^| )[-/]O[0-9a-z]*" "" CMAKE_${_lang}_FLAGS_RELEASE " ${CMAKE_${_lang}_FLAGS_RELEASE}")
    string(STRIP "${CMAKE_${_lang}_FLAGS_RELEASE}" CMAKE_${_lang}_FLAGS_RELEASE)
    if(_lang STREQUAL "CXX")
        foreach(_f IN LISTS _found)
            string(STRIP "${_f}" _f)
            list(APPEND _app_test_opt "$<$<CONFIG:Release>:${_f}>")
        endforeach()
    endif()
endforeach()

add_executable(test_core core/test_core.cpp core/test_core_dispatch.cpp
    core/test_core_drive_cycle.cpp core/test_core_clock_profile.cpp core/test_core_replay.cpp
    core/test_core_uri_profile.cpp
    core/test_core_replay_faults.cpp core/test_core_values.cpp core/test_core_chains.cpp core/test_core_merge.cpp
    core/test_status_guard.cpp
    core/test_core_demo_pids.cpp core/test_core_link.cpp core/test_core_vin_focus.cpp
    core/test_core_module_codes.cpp core/request/test_core_did_read.cpp
    core/test_json.cpp core/test_obdb_import.cpp bench/test_bench_load_judge.cpp
    core/recording/test_recorder.cpp core/recording/test_recorder_replay.cpp core/recording/test_recorder_focus.cpp
    core/recording/test_recorder_attach.cpp core/recording/test_recorder_file.cpp
    core/recording/test_recording.cpp core/recording/test_recording_reader.cpp
    core/recording/test_recording_hour.cpp core/recording/test_recording_stats.cpp
    core/recording/test_recording_stretches.cpp core/recording/test_recording_check.cpp
    core/recording/test_recording_frames.cpp core/test_candump_import.cpp core/test_export.cpp
    core/test_export_csv.cpp core/test_export_folder.cpp core/test_export_range.cpp
    core/test_export_frames.cpp core/test_export_cancel.cpp core/test_scrub_mask.cpp
    core/test_export_mask.cpp core/test_export_vin_messages.cpp
    core/recording/test_recording_keys.cpp
    core/test_sha256.cpp core/test_queue.cpp core/test_health.cpp core/test_health_recording.cpp
    core/test_health_baseline.cpp core/test_csv_import.cpp core/test_csv_import_recording.cpp
    core/signal/test_frames_read.cpp core/test_csv_guess.cpp core/test_csv_guess_rows.cpp
    core/test_csv_guess_call.cpp core/recording/test_recording_aids.cpp
    core/test_condition_session.cpp core/test_condition_session_link.cpp
    core/test_condition_recording.cpp core/test_condition_recording_events.cpp
    core/recording/test_recorder_modules.cpp
    core/recording/test_recorder_sessions.cpp
    core/recording/test_recorder_labels.cpp
    core/recording/test_armed_recorder.cpp core/request/test_pick_only.cpp
    core/test_key_window_setup.cpp core/test_security_store.cpp
    core/test_security_store_file.cpp core/test_security_store_lock.cpp
    core/test_security_store_owner.cpp core/test_security_store_salt.cpp
    core/test_conversation_registry.cpp
    core/test_consent_store.cpp core/test_consent_lines.cpp core/test_consent_session.cpp
    core/test_consent_again.cpp core/transports/test_mock_declared.cpp
    core/test_conversation_session.cpp core/test_core_conversation.cpp
    core/test_access_cut.cpp core/test_core_awake.cpp core/test_dump_file.cpp
    core/test_dump_record.cpp core/test_dump_export.cpp core/plugin/test_plugin_operations.cpp
    core/plugin/test_plugin_kernel.cpp core/plugin/test_plugin_flash.cpp core/plugin/test_plugin_memory.cpp
    core/operation/test_operation_plan.cpp core/test_dump_writer.cpp core/operation/test_operation_journal.cpp
    core/test_journal_list.cpp
    core/operation/test_session_operation.cpp
    core/operation/test_session_operation_ends.cpp
    core/operation/test_session_operation_record.cpp core/operation/test_session_operation_checks.cpp
    core/operation/test_session_operation_battery.cpp core/operation/test_session_operation_write.cpp
    core/operation/test_session_operation_kernel.cpp core/operation/test_session_operation_session.cpp
    core/operation/test_session_operation_flash.cpp core/operation/test_session_flash_kernel.cpp
    core/operation/test_session_recovery.cpp core/operation/test_session_recovery_car.cpp
    core/operation/test_session_recovery_image.cpp
    core/operation/test_session_recovery_close.cpp core/operation/test_session_recovery_unplaced.cpp
    core/operation/test_session_recovery_points.cpp
    core/operation/test_session_restore.cpp core/operation/test_session_flash_file.cpp
    core/request/test_session_identity.cpp
    core/operation/test_session_operation_held.cpp core/operation/test_session_operation_opening.cpp
    core/operation/test_session_operation_closing.cpp core/operation/test_session_operation_modules.cpp
    core/operation/test_session_operation_restart.cpp
    core/operation/test_session_operation_keyoff.cpp
    core/operation/test_session_operation_codes.cpp core/operation/test_session_operation_answers.cpp)

target_include_directories(test_core PRIVATE
    ${CMAKE_SOURCE_DIR}/core/src
)

target_link_libraries(test_core PRIVATE
    ecuio-core
    GTest::gtest_main
)


app_enable_warnings(test_core)
gtest_discover_tests(test_core DISCOVERY_TIMEOUT 60 PROPERTIES ENVIRONMENT "${_app_source_env}")
add_test(NAME DiscoveryTimeoutTest.EveryDiscoveryWaits
    COMMAND ${CMAKE_COMMAND} -DFILE=${CMAKE_CURRENT_SOURCE_DIR}/CMakeLists.txt
            -P ${CMAKE_CURRENT_SOURCE_DIR}/discovery_timeout.cmake)

add_test(NAME NoticesTest.TheApkCarriesEachNoticeAsItsSource
    COMMAND ${CMAKE_COMMAND} -DROOT=${CMAKE_SOURCE_DIR} -DMODE=apk
            -P ${CMAKE_CURRENT_SOURCE_DIR}/notices_match.cmake)
add_test(NAME NoticesTest.EachNoticeCarriesCoresData
    COMMAND ${CMAKE_COMMAND} -DROOT=${CMAKE_SOURCE_DIR} -DMODE=core
            -P ${CMAKE_CURRENT_SOURCE_DIR}/notices_match.cmake)
add_test(NAME NoticesTest.EachCitedLicenseIsInTheTree
    COMMAND ${CMAKE_COMMAND} -DROOT=${CMAKE_SOURCE_DIR} -DMODE=licenses
            -P ${CMAKE_CURRENT_SOURCE_DIR}/notices_match.cmake)
add_test(NAME NoticesTest.EachBundledFontIsNamed
    COMMAND ${CMAKE_COMMAND} -DROOT=${CMAKE_SOURCE_DIR} -DMODE=fonts
            -P ${CMAKE_CURRENT_SOURCE_DIR}/notices_match.cmake)

add_test(NAME ScreenGrabOffTest.TheOptionDefaultsToOff
    COMMAND ${CMAKE_COMMAND} -DROOT=${CMAKE_SOURCE_DIR}
            -P ${CMAKE_CURRENT_SOURCE_DIR}/screengrab_off.cmake)

add_executable(bench_recording bench/bench_recording.cpp)
target_include_directories(bench_recording PRIVATE ${CMAKE_SOURCE_DIR}/core/src)
target_link_libraries(bench_recording PRIVATE ecuio-core)
app_enable_warnings(bench_recording)

add_executable(bench_car bench/bench_car.cpp)
target_include_directories(bench_car PRIVATE ${CMAKE_SOURCE_DIR}/core/src)
target_link_libraries(bench_car PRIVATE ecuio-core)
app_enable_warnings(bench_car)

add_executable(test_signals core/signal/test_signals.cpp core/signal/test_signals_text.cpp core/signal/test_signal_tables.cpp core/signal/test_computed.cpp core/signal/test_signal_file.cpp core/signal/test_signal_file_gauge.cpp core/signal/test_signal_expr.cpp core/signal/test_signal_expr_checks.cpp core/signal/test_signal_expr_names.cpp core/signal/test_signal_set_module.cpp
    core/signal/test_signal_file_format3.cpp core/plugin/test_plugin_format3.cpp core/signal/test_signal_needs.cpp
    core/signal/test_signal_merged_text.cpp core/signal/test_signal_merge.cpp core/signal/test_signal_merge_bounds.cpp core/signal/test_signal_merge_base.cpp
    core/signal/test_signal_eval.cpp
    core/signal/test_signal_keys.cpp
    core/signal/test_computed_grammar.cpp
    core/plugin/test_plugin.cpp core/plugin/test_plugin_variants.cpp
    core/plugin/test_plugin_car.cpp core/plugin/test_plugin_wrap.cpp core/plugin/test_plugin_put.cpp
    core/plugin/test_plugin_least_core.cpp core/plugin/test_plugin_conversation.cpp core/plugin/test_plugin_pages.cpp
    core/plugin/test_plugin_conversation_rules.cpp core/plugin/test_plugin_conversation_gate.cpp core/test_base64.cpp
    core/plugin/test_plugin_fingerprint.cpp core/plugin/test_plugin_publisher.cpp
    core/plugin/test_plugin_expected.cpp
    core/test_condition_file.cpp core/test_condition_file_resolve.cpp
    core/test_condition_eval.cpp)

target_include_directories(test_signals PRIVATE
    ${CMAKE_SOURCE_DIR}/core/src
)

target_link_libraries(test_signals PRIVATE
    ecuio-core
    GTest::gtest_main
)

app_enable_warnings(test_signals)
gtest_discover_tests(test_signals DISCOVERY_TIMEOUT 60 PROPERTIES ENVIRONMENT "${_app_source_env}")

add_executable(test_obd2 core/request/test_obd2.cpp
    core/request/test_obd2_engine.cpp
    core/request/test_obd2_walk.cpp
    core/request/test_obd2_scan.cpp
    core/request/test_obd2_identification.cpp
    core/request/test_obd2_diagnostics.cpp
    core/request/test_dtc_uds.cpp
    core/request/test_module_codes.cpp
    core/request/test_monitors.cpp
    core/test_diagnostics_channel.cpp
    core/sim/test_sim_codes.cpp
    core/request/test_obd2_clear.cpp
    core/request/test_obd2_packing.cpp
    core/request/test_obd2_pid_support.cpp
    core/request/test_signal_labels.cpp
    core/request/test_obd2_sim_ecu.cpp
    core/request/test_obd2_sim_dids.cpp
    core/request/test_obd2_sim_ask.cpp
    core/request/test_obd2_focus.cpp
    core/request/test_session_control.cpp
    core/request/test_session_enter.cpp
    core/request/test_session_declared.cpp core/request/test_session_declared_obd.cpp
    core/request/test_request_table.cpp core/test_tier2_ceiling.cpp core/test_tier3_ceiling.cpp
    core/sim/test_sim_security.cpp core/sim/test_sim_kernel.cpp core/sim/test_sim_kline.cpp
    core/request/test_engine_talk.cpp core/request/test_engine_talk_write.cpp core/request/test_engine_hold.cpp
    core/test_key_window.cpp
    core/request/test_request_turns.cpp
    core/request/test_request_turns_key.cpp core/request/test_request_turns_session.cpp
    core/request/test_reply_segmented.cpp core/request/test_request_quiet.cpp
    core/request/test_request_quiet_reports.cpp core/request/test_request_counts.cpp
    core/request/test_request_slots.cpp core/request/test_request_modules.cpp core/request/test_pick_modules.cpp
    core/request/test_diag_visit.cpp core/request/test_probe_range.cpp core/request/test_clear_request.cpp
    core/transports/test_j2534_hold.cpp core/transports/test_j2534_hold_session.cpp core/transports/test_j2534_hold_key.cpp
    core/transports/test_j2534_hold_order.cpp core/transports/test_j2534_hold_absent.cpp core/sim/test_sim_car.cpp
    core/sim/test_sim_timing.cpp core/sim/test_sim_gateway.cpp core/sim/test_sim_gateway_lock.cpp
    core/sim/test_sim_gateway_view.cpp core/sim/test_sim_memory.cpp
    core/sim/test_sim_memory_upload.cpp core/sim/test_sim_memory_faults.cpp
    core/request/test_scan_retry.cpp core/test_security_access.cpp core/test_conversation.cpp
    core/test_conversation_requests.cpp core/operation/test_operation_run.cpp
    core/operation/test_operation_checks.cpp core/sim/test_sim_programming.cpp
    core/sim/test_sim_kernel_session.cpp core/operation/test_operation_kernel_run.cpp
    core/sim/test_sim_flash.cpp core/operation/test_operation_flash.cpp core/operation/test_flash_sequence.cpp
    core/operation/test_flash_verify.cpp core/test_memory_gate.cpp core/operation/test_flash_map.cpp)

target_include_directories(test_obd2 PRIVATE
    ${CMAKE_SOURCE_DIR}/core/src
)

target_link_libraries(test_obd2 PRIVATE
    ecuio-core
    GTest::gtest_main
)

app_enable_warnings(test_obd2)
gtest_discover_tests(test_obd2 DISCOVERY_TIMEOUT 60 PROPERTIES ENVIRONMENT "${_app_source_env}")

add_executable(test_elm327 core/transports/test_elm327.cpp core/transports/test_elm327_session.cpp
    core/transports/test_elm327_session_diag.cpp core/transports/test_elm327_session_close.cpp
    core/transports/test_elm327_session_scan.cpp core/transports/test_elm327_session_listen.cpp
    core/transports/test_elm327_session_uri.cpp core/transports/test_elm327_session_ports.cpp
    core/transports/test_elm327_session_stream.cpp core/transports/test_elm327_session_links.cpp
    core/transports/test_elm327_session_alloc.cpp
    core/transports/test_serial_ports.cpp core/transports/test_elm327_talk.cpp core/transports/test_elm327_turns.cpp
    core/transports/test_elm327_pack.cpp core/transports/test_elm327_gate.cpp
    core/transports/test_elm327_conversation.cpp core/transports/test_elm327_operation.cpp
    core/transports/test_elm327_modules.cpp
    core/transports/test_elm327_awake.cpp core/transports/test_elm327_consent.cpp core/transports/test_elm327_declared.cpp
    core/transports/test_elm327_legacy.cpp)
target_include_directories(test_elm327 PRIVATE
    ${CMAKE_SOURCE_DIR}/core/src
)
target_link_libraries(test_elm327 PRIVATE
    ecuio-core
    GTest::gtest_main
)
if(WIN32)
    target_link_libraries(test_elm327 PRIVATE ws2_32)
endif()
app_enable_warnings(test_elm327)
gtest_discover_tests(test_elm327 DISCOVERY_TIMEOUT 60 PROPERTIES TIMEOUT 30)

add_executable(test_dvi core/transports/test_dvi.cpp)
target_include_directories(test_dvi PRIVATE
    ${CMAKE_SOURCE_DIR}/core/src
)
target_link_libraries(test_dvi PRIVATE
    ecuio-core
    GTest::gtest_main
)
if(WIN32)
    target_link_libraries(test_dvi PRIVATE ws2_32)
endif()
app_enable_warnings(test_dvi)
gtest_discover_tests(test_dvi DISCOVERY_TIMEOUT 60 PROPERTIES TIMEOUT 30)

add_executable(test_sandbox core/plugin/test_wamr_build.cpp core/plugin/test_wasm_check.cpp
    core/plugin/test_sandbox.cpp core/plugin/test_sandbox_budget.cpp)
target_include_directories(test_sandbox PRIVATE ${WAMR_INCLUDE_DIR}
    ${CMAKE_SOURCE_DIR}/core/src)
target_compile_definitions(test_sandbox PRIVATE ${WAMR_EMBED_DEFINITIONS})
target_link_libraries(test_sandbox PRIVATE ecuio-core GTest::gtest_main)
app_enable_warnings(test_sandbox)
gtest_discover_tests(test_sandbox DISCOVERY_TIMEOUT 60 PROPERTIES TIMEOUT 60)

add_executable(test_socketcan core/transports/test_socketcan.cpp core/transports/test_socketcan_clock.cpp
    core/test_isotp.cpp core/transports/test_socketcan_send.cpp)
target_include_directories(test_socketcan PRIVATE ${CMAKE_SOURCE_DIR}/core/src)
target_link_libraries(test_socketcan PRIVATE ecuio-core GTest::gtest_main)
app_enable_warnings(test_socketcan)
gtest_discover_tests(test_socketcan DISCOVERY_TIMEOUT 60 PROPERTIES ENVIRONMENT "${_app_source_env}")

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_executable(test_vcan core/transports/test_vcan_socketcan.cpp
                   core/transports/test_vcan_requests.cpp core/transports/test_vcan_requests_focus.cpp
                   core/transports/test_vcan_requests_close.cpp
                   core/transports/test_vcan_requests_simbus.cpp core/transports/test_vcan_isotp.cpp
                   core/transports/test_vcan_talk.cpp core/transports/test_vcan_turns.cpp core/transports/test_vcan_car.cpp
                   core/transports/test_vcan_conversation.cpp core/transports/test_vcan_gateway.cpp
                   core/transports/test_vcan_memory.cpp core/transports/test_vcan_operation.cpp)
    find_package(Threads REQUIRED)
    target_link_libraries(test_vcan PRIVATE ecuio-core GTest::gtest_main Threads::Threads)
    target_include_directories(test_vcan PRIVATE ${CMAKE_SOURCE_DIR}/core/src)
    app_enable_warnings(test_vcan)
    gtest_discover_tests(test_vcan DISCOVERY_TIMEOUT 60 PROPERTIES ENVIRONMENT "${_app_source_env}" TIMEOUT 30 RESOURCE_LOCK vcan0)
endif()

find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_Interpreter_FOUND)
    add_test(NAME CtestIncludeNamesTest.TheJ2534TimeoutNamesExist
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/ctest_include_names.py)
    set_tests_properties(CtestIncludeNamesTest.TheJ2534TimeoutNamesExist PROPERTIES TIMEOUT 60)
    foreach(_h fuzz_plugin_manifest fuzz_operation fuzz_operation_flash
            fuzz_operation_journal)
        add_executable(replay_${_h} ${CMAKE_SOURCE_DIR}/fuzz/${_h}.cpp
            fuzz_replay.cpp)
        target_include_directories(replay_${_h} PRIVATE ${CMAKE_SOURCE_DIR}/core/src)
        target_link_libraries(replay_${_h} PRIVATE ecuio-core)
        app_enable_warnings(replay_${_h})
        add_test(NAME FuzzSeedsTest.${_h}
            COMMAND ${Python3_EXECUTABLE} -B ${CMAKE_CURRENT_SOURCE_DIR}/fuzz_seeds_replay.py
                    ${CMAKE_SOURCE_DIR}/fuzz/seeds.py ${_h} $<TARGET_FILE:replay_${_h}>)
        set_tests_properties(FuzzSeedsTest.${_h} PROPERTIES TIMEOUT 120)
    endforeach()
    add_test(NAME GoldenTest.SelfTest
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/golden.py selftest)
    add_test(NAME RecordingCompareTest.SelfTest
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/recording_compare.py selftest)
    add_test(NAME AbiReportTest.SelfTest
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/abi_report.py selftest)
    add_test(NAME ApiCheckTest.SelfTest
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/api_check.py selftest)
    add_test(NAME VerifyScopeTest.SelfTest
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/verify_scope.py selftest)
    add_test(NAME DocsOnlyTest.SelfTest
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/docs_only.py selftest)
    add_test(NAME DocsOnlyTest.Lint
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/docs_only.py lint
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
    add_test(NAME DocsMapTest.SelfTest
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/docs_map.py selftest)
    add_test(NAME DocsMapTest.Lint
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/docs_map.py lint
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
    add_test(NAME DocBlocksTest.SelfTest
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/doc_blocks.py selftest)
    add_test(NAME DocsRefTest.SelfTest
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/docs_ref.py selftest)
    add_test(NAME ClosingCaptureTest.SelfTest
        COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_SOURCE_DIR}/scripts/closing_capture.py selftest)
    add_test(NAME BridgeTsanPairsTest.SelfTest
        COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_SOURCE_DIR}/scripts/bridge_tsan_pairs.py selftest)
    add_test(NAME PrTextCheckTest.SelfTest
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/pr_text_check.py selftest)
    add_test(NAME TestSizeTest.SelfTest
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/test_size.py selftest)
    add_test(NAME CiResultTest.SelfTest
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/ci_result.py selftest)
    add_test(NAME MutSchemaTest.SelfTest
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/mut_schema.py selftest)
    add_test(NAME SourceRulesTest.SelfTest COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/source_rules.py selftest)
    add_test(NAME StaleCheckTest.SelfTest COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_SOURCE_DIR}/scripts/stale_check.py selftest)
    add_test(NAME FeatureMapTest.SelfTest COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_SOURCE_DIR}/scripts/feature_map.py selftest)
    add_test(NAME FeatureMapTest.Map COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_SOURCE_DIR}/scripts/feature_map.py check)
    add_test(NAME TurnScriptsTest.SelfTest
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/turn_scripts_selftest.py)
    set_tests_properties(TurnScriptsTest.SelfTest PROPERTIES TIMEOUT 300 SKIP_RETURN_CODE 77)
    add_test(NAME MsvcEnvTest.SelfTest
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/msvc_env_selftest.py)
    set_tests_properties(MsvcEnvTest.SelfTest PROPERTIES TIMEOUT 120 SKIP_RETURN_CODE 77)
    add_test(NAME ConfigureTreeTest.SelfTest
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/configure_tree_selftest.py)
    set_tests_properties(ConfigureTreeTest.SelfTest PROPERTIES TIMEOUT 120 SKIP_RETURN_CODE 77)
    add_test(NAME ShellScriptsTest.SelfTest
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tidy_ratchet_selftest.py)
    set_tests_properties(ShellScriptsTest.SelfTest PROPERTIES TIMEOUT 300 SKIP_RETURN_CODE 77)
    add_test(NAME TidyCacheTest.SelfTest
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/tidy_cache.py selftest)
    add_test(NAME FileLengthTest.SelfTest
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/filelength_check.py selftest)
    set_tests_properties(FileLengthTest.SelfTest PROPERTIES TIMEOUT 120 SKIP_RETURN_CODE 77)
    add_test(NAME SbomTest.SelfTest
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/packaging/sbom.py selftest)
    add_test(NAME VendoredTest.WamrIsItsListedBytes COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/vendored_check.py check)
    add_test(NAME CommentCheckTest.SelfTest COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/comment_check.py selftest)
    add_test(NAME RulesCheckTest.TreeObeysTheRules COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/rules_check.py check)
    set_tests_properties(RulesCheckTest.TreeObeysTheRules PROPERTIES TIMEOUT 300)
    add_test(NAME WheelTest.SelfTest
        COMMAND ${Python3_EXECUTABLE} -B ${CMAKE_SOURCE_DIR}/packaging/python/make_wheel.py selftest)
    add_test(NAME VpicWmiTest.SelfTest
        COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_SOURCE_DIR}/scripts/vpic_wmi.py --selftest)
    add_test(NAME DtcTitlesTest.SelfTest
        COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_SOURCE_DIR}/scripts/dtc_titles.py --selftest)
    add_test(NAME SchemaKeysTest.EachObjectsKeysAreItsLoaders
        COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/schema_keys.py
                ${CMAKE_SOURCE_DIR})
    add_test(NAME PlainTextPinTest.SelfTest
        COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/plaintext_pin.py --selftest)
    add_test(NAME PlainTextPinTest.EveryTextSetsItsFormat
        COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/plaintext_pin.py
                ${CMAKE_SOURCE_DIR})
    add_test(NAME QmlRulesPinTest.SelfTest
        COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/qml_rules_pin.py --selftest)
    add_test(NAME QmlRulesPinTest.TheTreeKeepsTheQmlRules
        COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/qml_rules_pin.py
                ${CMAKE_SOURCE_DIR})
endif()

if(TARGET havne-cli)
    add_executable(test_cli cli/test_cli.cpp cli/test_cli_view.cpp cli/test_cli_files.cpp
        cli/test_cli_signals.cpp cli/test_cli_elm327.cpp cli/test_cli_transfer.cpp
        cli/test_cli_health.cpp cli/test_cli_partial.cpp cli/test_cli_frames.cpp
        cli/test_cli_log.cpp cli/test_cli_together.cpp cli/test_cli_layout.cpp cli/test_cli_conditions.cpp
        cli/test_cli_expr.cpp cli/test_cli_pages.cpp
        cli/test_cli_summary.cpp cli/test_cli_sim.cpp
        cli/test_cli_unlock.cpp cli/test_cli_dump.cpp cli/test_cli_enhanced_codes.cpp
        cli/test_cli_write.cpp cli/test_cli_triage.cpp cli/test_cli_monitors.cpp)
    target_include_directories(test_cli PRIVATE ${CMAKE_SOURCE_DIR}/cli)
    find_package(Threads REQUIRED)
    target_link_libraries(test_cli PRIVATE ecuio-core GTest::gtest_main Threads::Threads)
    app_enable_warnings(test_cli)
    if(MSVC)
        target_link_options(test_cli PRIVATE /STACK:8388608)
    endif()
    gtest_discover_tests(test_cli DISCOVERY_TIMEOUT 60 PROPERTIES ENVIRONMENT "${_app_source_env}" TIMEOUT 30)

    if(Python3_Interpreter_FOUND)
        set(_cli_golden ${CMAKE_CURRENT_SOURCE_DIR}/golden/cli)
        set(_cli_replay "replay://${CMAKE_CURRENT_SOURCE_DIR}/fixtures/replay/2026-10-25-engine-start")
        function(app_cli_golden table golden)
            get_property(_rows GLOBAL PROPERTY CLI_GOLDEN_${table})
            if(_rows)
                list(APPEND _rows +++)
            else()
                set_property(GLOBAL APPEND PROPERTY CLI_GOLDEN_TABLES ${table})
            endif()
            list(APPEND _rows --golden ${golden} ${ARGN})
            set_property(GLOBAL PROPERTY CLI_GOLDEN_${table} "${_rows}")
        endfunction()
        app_cli_golden(ReplayThroughObd2 replay-obd2.jsonl
            -- $<TARGET_FILE:havne-cli> stream "${_cli_replay}?profile=obd2&speed=max"
               --values --count 300)
        app_cli_golden(ReplayThroughObd2 replay-packed.jsonl
            -- $<TARGET_FILE:havne-cli> stream
               "replay://${CMAKE_CURRENT_SOURCE_DIR}/fixtures/replay/packed-replies?profile=obd2&speed=max"
               --values)
        app_cli_golden(ReplayThroughObd2 replay-faults.jsonl --last 3
            -- $<TARGET_FILE:havne-cli> stream
               "${_cli_replay}?profile=obd2&speed=max&faults=drop:10,overflow:5,corrupt:2,truncate:2,stall:1:5&seed=3"
               --values)
        app_cli_golden(ReplayThroughObd2 replay-stretch.jsonl
            -- $<TARGET_FILE:havne-cli> stream
               "${_cli_replay}?profile=obd2&speed=max&from=100&to=102"
               --values)
        app_cli_golden(MockDriveCycle mock.jsonl --ignore t_us
            -- $<TARGET_FILE:havne-cli> stream mock://golden --values --count 40)
        app_cli_golden(MockDriveCycle replay-demo-16-byte.jsonl
            -- $<TARGET_FILE:havne-cli> stream
               "replay://${CMAKE_CURRENT_SOURCE_DIR}/fixtures/replay/demo-16-byte?profile=mock&speed=max"
               --values)
        app_cli_golden(MockDriveCycle stream-modules.jsonl --ignore t_us
            -- $<TARGET_FILE:havne-cli> stream
               "mock://golden?profile=uds-generic&diagnose=0&did=7E8:D100:u8,7E9:D101:u8,7EA:D102:u8,7EB:D103:u8,7EC:D104:u8,7ED:D105:u8"
               --count 8)
        app_cli_golden(MockDriveCycle vin.jsonl
            -- $<TARGET_FILE:havne-cli> vin "1fa fake10m0000001")
        app_cli_golden(MockDriveCycle dtc.jsonl
            -- $<TARGET_FILE:havne-cli> dtc "p0 301")
        app_cli_golden(MockDriveCycle nothing-to-scan.jsonl
            -- $<TARGET_FILE:havne-cli> stream mock://golden --until-scanned)
        app_cli_golden(MockDriveCycle bad-uri.jsonl --exit 3
            -- $<TARGET_FILE:havne-cli> stream "mock://golden?speed=2")
        app_cli_golden(MockDriveCycle unknown-profile.jsonl --exit 3
            -- $<TARGET_FILE:havne-cli> stream "mock://golden?profile=nonesuch")
        app_cli_golden(SimRefusesABadUri sim-bad-uri.jsonl --exit 3
            -- $<TARGET_FILE:havne-cli> sim "mock://sim?faults=silent:0" --on vcan0)
        app_cli_golden(SimRefusesABadUri sim-relative-recording.jsonl
            --exit 3
            -- $<TARGET_FILE:havne-cli> sim "replay://recordings/run?loop=1" --on vcan0)
        app_cli_golden(SimRefusesABadUri sim-bad-uri.jsonl --exit 3
            -- $<TARGET_FILE:havne-cli> sim "mock://sim?faults=silent:0"
               --elm327 tcp:0)
        app_cli_golden(SimRefusesABadUri sim-elm327-sa.jsonl
            --ignore listen
            -- $<TARGET_FILE:havne-cli> sim
               "mock://sim?modules=2&gateway=1&behind=7E9&sa=key:01020304:0A0B0C0D&sa_delay=200"
               --elm327 tcp:0 --seconds 1)
        function(app_cli_elm327 name modes timeout)
            add_test(NAME CliElm327RunTest.${name}
                COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/cli_elm327.py
                        ${modes} $<TARGET_FILE:havne-cli>
                        ${CMAKE_SOURCE_DIR}/plugins/example-sim)
            set_tests_properties(CliElm327RunTest.${name} PROPERTIES
                TIMEOUT ${timeout} SKIP_RETURN_CODE 77)
        endfunction()
        app_cli_elm327(TheEmulatorServesAHostAndTheSimulatedCar
            adapter,reconnect,session,journal-note,modules,gateway,codes-silent,slow-adapter,interrupt,clear-keeps,aimed,log 600)
        app_cli_elm327(TheMadeUpCarsModulesAllAnswer car 180)
        app_cli_elm327(PythonObdReadsIt python-obd 120)
        set_tests_properties(CliElm327RunTest.PythonObdReadsIt PROPERTIES COST 13)
        app_cli_golden(ClearClearsTheMock clear-mock.jsonl
            -- $<TARGET_FILE:havne-cli> clear mock://golden --yes)
        app_cli_golden(ClearClearsTheMock clear-mock-running.jsonl
            -- $<TARGET_FILE:havne-cli> clear mock://golden --yes --engine-running)
        app_cli_golden(ClearClearsTheMock clear-uds-mock.jsonl
            -- $<TARGET_FILE:havne-cli> clear mock://golden --uds --yes)
        app_cli_golden(ClearClearsTheMock bad-uri.jsonl --exit 3
            -- $<TARGET_FILE:havne-cli> clear "mock://golden?speed=2" --yes)
        app_cli_golden(EnhancedCodesReadsTheMock enhanced-codes-mock.jsonl
            -- $<TARGET_FILE:havne-cli> enhanced-codes mock://golden)
        app_cli_golden(EnhancedCodesReadsTheMock enhanced-codes-mock-ecu.jsonl
            -- $<TARGET_FILE:havne-cli> enhanced-codes mock://golden
               --ecu 0x7E8 --mask FF)
        app_cli_golden(EnhancedCodesReadsTheMock enhanced-codes-replay.jsonl --exit 3
            -- $<TARGET_FILE:havne-cli> enhanced-codes "${_cli_replay}?profile=obd2&speed=max")
        app_cli_golden(EnhancedCodesReadsTheMock enhanced-codes-no-ecu.jsonl --exit 2
            -- $<TARGET_FILE:havne-cli> enhanced-codes mock://golden --ecu 0x5)
        app_cli_golden(DidsReadsTheMock dids-mock.jsonl
            -- $<TARGET_FILE:havne-cli> dids mock://golden 1234 F195 F186 --ecu 7E8)
        app_cli_golden(DidsReadsTheMock dids-mock-refused.jsonl
            -- $<TARGET_FILE:havne-cli> dids mock://golden F186 0123)
        app_cli_golden(MonitorsReadsTheMock monitors-mock.jsonl
            -- $<TARGET_FILE:havne-cli> monitors mock://golden)
        app_cli_golden(MonitorsReadsTheMock monitors-no-ecu.jsonl --exit 2
            -- $<TARGET_FILE:havne-cli> monitors mock://golden --ecu 0x5)
        app_cli_golden(MonitorsReadsTheMock monitors-ecu.jsonl
            -- $<TARGET_FILE:havne-cli> monitors mock://golden --ecu 7E8
               --timeout 60)
        app_cli_golden(MonitorsReadsTheMock monitors-replay-refused.jsonl --exit 3
            -- $<TARGET_FILE:havne-cli> monitors "${_cli_replay}")
        add_test(NAME CliTransferRunTest.exports
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/cli_transfer.py
                    roundtrip,refusals,tshark,csv,folder $<TARGET_FILE:havne-cli>
                    ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/recording/findings
                    ${CMAKE_CURRENT_SOURCE_DIR}/golden/recording/replay-obd2)
        set_tests_properties(CliTransferRunTest.exports PROPERTIES
            TIMEOUT 300 SKIP_RETURN_CODE 77)
        add_test(NAME CliTransferRunTest.interrupts
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/cli_transfer_interrupt.py
                    interrupt,interrupt-twice,interrupt-late $<TARGET_FILE:havne-cli>
                    ${CMAKE_CURRENT_SOURCE_DIR}/golden/recording/replay-obd2)
        set_tests_properties(CliTransferRunTest.interrupts PROPERTIES
            TIMEOUT 360 SKIP_RETURN_CODE 77)
        add_test(NAME CliSignalTest.EnhancedCodesEndsAtAnInterrupt
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/cli_enhanced_interrupt.py
                    $<TARGET_FILE:havne-cli>)
        set_tests_properties(CliSignalTest.EnhancedCodesEndsAtAnInterrupt PROPERTIES
            TIMEOUT 60 SKIP_RETURN_CODE 77)
        add_test(NAME CliTriageTest.BootLikeEngineOnTheSim
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/cli_triage.py
                    $<TARGET_FILE:havne-cli>)
        set_tests_properties(CliTriageTest.BootLikeEngineOnTheSim PROPERTIES
            TIMEOUT 300)
        foreach(_mode csv-import csv-guess)
            string(REPLACE "-" "_" _case "${_mode}")
            add_test(NAME CliTransferRunTest.${_case}
                COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/cli_transfer_import.py
                        ${_mode} $<TARGET_FILE:havne-cli>
                        ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/import/csv)
            set_tests_properties(CliTransferRunTest.${_case} PROPERTIES TIMEOUT 120)
        endforeach()
        add_test(NAME CliHealthRunTest.session
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/cli_health.py
                    session $<TARGET_FILE:havne-cli>)
        set_tests_properties(CliHealthRunTest.session PROPERTIES TIMEOUT 180 COST 28)
        add_test(NAME CliHealthRunTest.recording
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/cli_health.py
                    recording $<TARGET_FILE:havne-cli>
                    ${CMAKE_CURRENT_SOURCE_DIR}/golden/recording/replay-obd2)
        set_tests_properties(CliHealthRunTest.recording PROPERTIES TIMEOUT 60)
        add_test(NAME CliExitTest.AFailedWriteIsExit1
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/cli_write_fail.py
                    $<TARGET_FILE:havne-cli>
                    ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/recording/pull-early
                    ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/recording/findings
                    ${CMAKE_CURRENT_SOURCE_DIR}/golden/recording/replay-obd2
                    ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/replay/2026-10-25-engine-start)
        set_tests_properties(CliExitTest.AFailedWriteIsExit1 PROPERTIES TIMEOUT 120)
        if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
            add_test(NAME CliTransferRunTest.candump
                COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/cli_transfer.py
                        candump $<TARGET_FILE:havne-cli>)
            set_tests_properties(CliTransferRunTest.candump PROPERTIES
                TIMEOUT 90 SKIP_RETURN_CODE 77 RESOURCE_LOCK vcan0)
        endif()
        add_test(NAME CliReplayTest.ACutRecordingEndsTheStream
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/cli_recording_changed.py
                    $<TARGET_FILE:havne-cli>)
        set_tests_properties(CliReplayTest.ACutRecordingEndsTheStream PROPERTIES TIMEOUT 30)
        add_test(NAME CliReplayTest.AnAbsentFieldIsNamed
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/cli_absent.py
                    $<TARGET_FILE:havne-cli>)
        set_tests_properties(CliReplayTest.AnAbsentFieldIsNamed PROPERTIES TIMEOUT 30)
        set(_cli_together ${CMAKE_CURRENT_SOURCE_DIR}/cli_together.py)
        set(_cli_merge ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/merge)
        add_test(NAME CliTogetherTest.TheRankedPickLeavesOutAnObd2SignalReadBeside
            COMMAND ${Python3_EXECUTABLE} ${_cli_together} ranked
                    $<TARGET_FILE:havne-cli> ${_cli_merge})
        set_tests_properties(CliTogetherTest.TheRankedPickLeavesOutAnObd2SignalReadBeside
            PROPERTIES TIMEOUT 120)
        add_test(NAME CliTogetherTest.PluginsTogetherWritesTheMergedSet
            COMMAND ${Python3_EXECUTABLE} ${_cli_together} out
                    $<TARGET_FILE:havne-cli> ${_cli_merge})
        add_test(NAME CliTogetherTest.ViewFramesDecodesThroughTheMergedSet
            COMMAND ${Python3_EXECUTABLE} ${_cli_together} view
                    $<TARGET_FILE:havne-cli> ${_cli_merge})
        if(WIN32)
            add_test(NAME CliLogRunTest.ALogNamesTheSignalsTheAdapterHasNoRoomFor
                COMMAND ${Python3_EXECUTABLE} ${_cli_together} noroom
                        $<TARGET_FILE:havne-cli> ${_cli_merge} $<TARGET_FILE:fake_j2534>)
            set_tests_properties(CliLogRunTest.ALogNamesTheSignalsTheAdapterHasNoRoomFor
                PROPERTIES TIMEOUT 120 SKIP_RETURN_CODE 77)
        endif()
        set(_cli_dids_pace ${CMAKE_CURRENT_SOURCE_DIR}/cli_dids_pace.py)
        add_test(NAME CliDidsRunTest.Elm327TakesGapAndPackframesNotHold
            COMMAND ${Python3_EXECUTABLE} ${_cli_dids_pace} elm $<TARGET_FILE:havne-cli>)
        set_tests_properties(CliDidsRunTest.Elm327TakesGapAndPackframesNotHold PROPERTIES TIMEOUT 60)
        if(WIN32)
            add_test(NAME CliDidsRunTest.TwoToSixDidsAnswerInOneRequest
                COMMAND ${Python3_EXECUTABLE} ${_cli_dids_pace} many
                        $<TARGET_FILE:havne-cli> $<TARGET_FILE:fake_j2534>)
            add_test(NAME CliDidsRunTest.AReadPeriodOverOneSecondPaces
                COMMAND ${Python3_EXECUTABLE} ${_cli_dids_pace} slow
                        $<TARGET_FILE:havne-cli> $<TARGET_FILE:fake_j2534>)
            add_test(NAME CliDidsRunTest.EcuNamesAModuleThePlainUriDoesNot
                COMMAND ${Python3_EXECUTABLE} ${_cli_dids_pace} named
                        $<TARGET_FILE:havne-cli> $<TARGET_FILE:fake_j2534>)
            set_tests_properties(CliDidsRunTest.TwoToSixDidsAnswerInOneRequest
                CliDidsRunTest.AReadPeriodOverOneSecondPaces
                CliDidsRunTest.EcuNamesAModuleThePlainUriDoesNot PROPERTIES TIMEOUT 60)
        endif()
        if(WIN32)
            add_test(NAME CliRefusedRunTest.ADidTheFakeEcuRefusesIsNamed
                COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/cli_refused.py
                        fake $<TARGET_FILE:havne-cli> $<TARGET_FILE:fake_j2534>)
            set_tests_properties(CliRefusedRunTest.ADidTheFakeEcuRefusesIsNamed
                PROPERTIES TIMEOUT 60)
            add_test(NAME CliRefusedRunTest.ARefusalPastTheBitmapsDropsIsNamed
                COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/cli_refused.py
                        fake-bitmap $<TARGET_FILE:havne-cli> $<TARGET_FILE:fake_j2534>)
            add_test(NAME CliRefusedRunTest.RefusalsPastTheListAreCounted
                COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/cli_refused.py
                        fake-more $<TARGET_FILE:havne-cli> $<TARGET_FILE:fake_j2534>)
            set_tests_properties(CliRefusedRunTest.ARefusalPastTheBitmapsDropsIsNamed
                CliRefusedRunTest.RefusalsPastTheListAreCounted PROPERTIES TIMEOUT 60)
            add_test(NAME CliSessionRunTest.TheStreamNamesEachModulesSession
                COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/cli_refused.py
                        session $<TARGET_FILE:havne-cli> $<TARGET_FILE:fake_j2534>)
            set_tests_properties(CliSessionRunTest.TheStreamNamesEachModulesSession
                PROPERTIES TIMEOUT 60)
            add_test(NAME CliVinRunTest.TheStreamNamesTheVehicleWhileItsIdentificationIsOut
                COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/cli_refused.py
                        vehicle $<TARGET_FILE:havne-cli> $<TARGET_FILE:fake_j2534>)
            set_tests_properties(CliVinRunTest.TheStreamNamesTheVehicleWhileItsIdentificationIsOut
                PROPERTIES TIMEOUT 60)
        elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
            add_test(NAME CliRefusedRunTest.ADidTheSimulatedEcuRefusesIsNamed
                COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/cli_refused.py
                        sim $<TARGET_FILE:havne-cli>)
            set_tests_properties(CliRefusedRunTest.ADidTheSimulatedEcuRefusesIsNamed
                PROPERTIES TIMEOUT 60 SKIP_RETURN_CODE 77 RESOURCE_LOCK vcan0)
        endif()
        if(WIN32)
            foreach(_case EngineRunningIsNotCleared EngineOffIsCleared
                    ARefusalIsNamed MovingIsNotCleared TheWordOnMovingClears
                    TwoEcusAreOneRequest
                    AnUnansweredClearTheReadAfterShowsGoneIsCleared
                    AnUnansweredReadStillSendsThe14)
                add_test(NAME CliClearRunTest.${_case}
                    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/cli_clear.py
                            ${_case} $<TARGET_FILE:havne-cli> $<TARGET_FILE:fake_j2534>)
                set_tests_properties(CliClearRunTest.${_case} PROPERTIES TIMEOUT 90)
            endforeach()
        elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
            add_test(NAME CliClearRunTest.TheSimulatedEcuIsCleared
                COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/cli_clear.py
                        TheSimulatedEcuIsCleared $<TARGET_FILE:havne-cli>)
            set_tests_properties(CliClearRunTest.TheSimulatedEcuIsCleared
                PROPERTIES TIMEOUT 90 SKIP_RETURN_CODE 77 RESOURCE_LOCK vcan0)
        endif()
        add_test(NAME CliPathTest.ANonAsciiPathWorks
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/cli_paths.py
                    $<TARGET_FILE:havne-cli>
                    ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/replay/2026-10-25-engine-start
                    ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/signal-files/daily-driver-extras.json
                    ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/obdb/example-car.json
                    ${CMAKE_SOURCE_DIR}/plugins/example-sim)
        set_tests_properties(CliPathTest.ANonAsciiPathWorks PROPERTIES TIMEOUT 120)
        add_test(NAME CliReplayTest.ATornLastRowIsLeftOut
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/cli_torn.py
                    $<TARGET_FILE:havne-cli>)
        set_tests_properties(CliReplayTest.ATornLastRowIsLeftOut PROPERTIES TIMEOUT 30)
        add_test(NAME CliReplayTest.ACopyOfConditionsItCantTakeIsSaid
            COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/cli_replay_conditions.py
                    $<TARGET_FILE:havne-cli>
                    ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/recording/conditions)
        set_tests_properties(CliReplayTest.ACopyOfConditionsItCantTakeIsSaid
            PROPERTIES TIMEOUT 60)
        add_test(NAME CliInfoRunTest.ASetIsJudgedOverTheRecording
            COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/cli_info_conditions.py
                    $<TARGET_FILE:havne-cli>
                    ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/replay/2026-10-25-engine-start
                    ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/conditions)
        set_tests_properties(CliInfoRunTest.ASetIsJudgedOverTheRecording
            PROPERTIES TIMEOUT 120)
        add_test(NAME CliConditionsRunTest.ADroppedEventIsCountedOnTheEndLine
            COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/cli_conditions_drop.py
                    $<TARGET_FILE:havne-cli>)
        set_tests_properties(CliConditionsRunTest.ADroppedEventIsCountedOnTheEndLine
            PROPERTIES TIMEOUT 200 COST 5)
        add_test(NAME CliReplayTest.AReplayReadsWithItsOwnSignalFile
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/cli_replay_signals.py
                    $<TARGET_FILE:havne-cli> "${_cli_replay}"
                    ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/signals/extras.json)
        set_tests_properties(CliReplayTest.AReplayReadsWithItsOwnSignalFile PROPERTIES TIMEOUT 60)
        set(_cli_record ${CMAKE_CURRENT_SOURCE_DIR}/cli_record.py)
        add_test(NAME CliRecordTest.AReplayIsRecordedAsCoreRecordsIt
            COMMAND ${Python3_EXECUTABLE} ${_cli_record} replay $<TARGET_FILE:havne-cli>
                    ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/replay/2026-10-25-engine-start
                    ${_cli_golden}/replay-record.jsonl
                    ${CMAKE_CURRENT_SOURCE_DIR}/golden/recording/replay-obd2)
        add_test(NAME CliRecordTest.TypedLinesAreMarkers
            COMMAND ${Python3_EXECUTABLE} ${_cli_record} marks $<TARGET_FILE:havne-cli>)
        set_tests_properties(CliRecordTest.AReplayIsRecordedAsCoreRecordsIt
            CliRecordTest.TypedLinesAreMarkers
            PROPERTIES TIMEOUT 60)
        set(_cli_log ${CMAKE_CURRENT_SOURCE_DIR}/cli_log.py)
        add_test(NAME CliLogRunTest.AMinimumTimeBetweenSweepsLimitsTheRows
            COMMAND ${Python3_EXECUTABLE} ${_cli_log} pace
                $<TARGET_FILE:havne-cli>)
        set_tests_properties(CliLogRunTest.AMinimumTimeBetweenSweepsLimitsTheRows
            PROPERTIES TIMEOUT 120)
        add_test(NAME CliLogRunTest.PickRankedAsksTheRankedSignals
            COMMAND ${Python3_EXECUTABLE} ${_cli_log} pick
                $<TARGET_FILE:havne-cli>)
        set_tests_properties(CliLogRunTest.PickRankedAsksTheRankedSignals
            PROPERTIES TIMEOUT 120)
        add_test(NAME CliLogRunTest.APickOnlySessionSaysNothingIsAsked
            COMMAND ${Python3_EXECUTABLE} ${_cli_log} pick-only
                $<TARGET_FILE:havne-cli>)
        set_tests_properties(CliLogRunTest.APickOnlySessionSaysNothingIsAsked
            PROPERTIES TIMEOUT 120)
        add_test(NAME CliGoldenTest.ALiveStartLineAnchorsItsClock
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/cli_clock.py
                $<TARGET_FILE:havne-cli>
                ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/replay/2026-10-25-engine-start)
        set_tests_properties(CliGoldenTest.ALiveStartLineAnchorsItsClock
            PROPERTIES TIMEOUT 60)
        add_test(NAME CliLogRunTest.ALiveSessionLineSaysAwake
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/cli_awake.py
                $<TARGET_FILE:havne-cli>)
        set_tests_properties(CliLogRunTest.ALiveSessionLineSaysAwake
            PROPERTIES TIMEOUT 120)
        add_test(NAME CliLogRunTest.AnArmedLogWritesAFolderPerWindow
            COMMAND ${Python3_EXECUTABLE} ${_cli_log} armed $<TARGET_FILE:havne-cli>
                    ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/replay/2026-10-25-engine-start)
        add_test(NAME CliLogRunTest.AnInterruptEndsTheLogWhole
            COMMAND ${Python3_EXECUTABLE} ${_cli_log} interrupt $<TARGET_FILE:havne-cli>)
        add_test(NAME CliLogRunTest.AClosedOutputEndsLogAndStreamQuietly
            COMMAND ${Python3_EXECUTABLE} ${_cli_log} closed-pipe $<TARGET_FILE:havne-cli>)
        set_tests_properties(CliLogRunTest.AnArmedLogWritesAFolderPerWindow
            CliLogRunTest.AClosedOutputEndsLogAndStreamQuietly
            PROPERTIES TIMEOUT 60)
        set_tests_properties(CliLogRunTest.AnInterruptEndsTheLogWhole
            PROPERTIES TIMEOUT 60 SKIP_RETURN_CODE 77)
        if(WIN32)
            add_test(NAME CliLogRunTest.AFocusTheSessionCantAskIsAnError
                COMMAND ${Python3_EXECUTABLE} ${_cli_log} focus-refused
                        $<TARGET_FILE:havne-cli> $<TARGET_FILE:fake_j2534>)
            set_tests_properties(CliLogRunTest.AFocusTheSessionCantAskIsAnError
                PROPERTIES TIMEOUT 60)
            add_test(NAME CliLogRunTest.ALogWritesTheSessionLineStreamDoes
                COMMAND ${Python3_EXECUTABLE} ${_cli_log} session
                        $<TARGET_FILE:havne-cli> $<TARGET_FILE:fake_j2534>
                        ${CMAKE_CURRENT_SOURCE_DIR}/golden/cli/log-session.jsonl)
            set_tests_properties(CliLogRunTest.ALogWritesTheSessionLineStreamDoes
                PROPERTIES TIMEOUT 60)
        endif()
        set(_cli_pulls ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/recording)
        app_cli_golden(ViewShowsWhatARecordingHolds view-one.jsonl
            -- $<TARGET_FILE:havne-cli> view ${_cli_pulls}/pull-early --columns 12)
        set(_cli_signals ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/signals)
        set(_cli_layouts ${CMAKE_CURRENT_SOURCE_DIR}/data/layouts)
        app_cli_golden(LayoutCheckReadsAFileAndNamesItsSignalFiles layout-check.jsonl
            -- $<TARGET_FILE:havne-cli> layout check ${_cli_layouts}/desktop-ok-with-files.json
               --form desktop)
        app_cli_golden(LayoutCheckReadsAFileAndNamesItsSignalFiles layout-check-other-form.jsonl --exit 1
            -- $<TARGET_FILE:havne-cli> layout check ${_cli_layouts}/phone-file-on-desktop.json
               --form desktop)
        app_cli_golden(LayoutCheckReadsAFileAndNamesItsSignalFiles layout-check-no-form.jsonl
            -- $<TARGET_FILE:havne-cli> layout check ${_cli_layouts}/format1-no-form.json)
        app_cli_golden(LayoutCheckReadsAFileAndNamesItsSignalFiles layout-check-dropped.jsonl
            -- $<TARGET_FILE:havne-cli> layout check ${_cli_layouts}/page-dropped.json)
        app_cli_golden(LayoutCheckReadsAFileAndNamesItsSignalFiles layout-check-missing.jsonl --exit 3
            -- $<TARGET_FILE:havne-cli> layout check ${_cli_layouts}/none.json)
        foreach(_form phone desktop)
            foreach(_preset standard)
                add_test(NAME CliLayoutPresetTest.${_form}_${_preset}
                    COMMAND havne-cli layout check
                            ${CMAKE_SOURCE_DIR}/app/layouts/${_form}/${_preset}.json
                            --form ${_form})
                set_tests_properties(CliLayoutPresetTest.${_form}_${_preset} PROPERTIES
                    TIMEOUT 60
                    PASS_REGULAR_EXPRESSION
                        "\"ok\":true.*\"dropped\":.\"pages\":0,\"cells\":0..*\"needs_files\":..,")
            endforeach()
        endforeach()
        set(_cli_layout_files ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/layouts)
        app_cli_golden(LayoutCheckReadsAFileAndNamesItsSignalFiles layout-check-at-the-bound.jsonl
            -- $<TARGET_FILE:havne-cli> layout check
               ${_cli_layout_files}/bom-at-the-bound.json)
        app_cli_golden(LayoutCheckReadsAFileAndNamesItsSignalFiles layout-check-nesting.jsonl
            -- $<TARGET_FILE:havne-cli> layout check ${_cli_layouts}/nesting-1024.json)
        app_cli_golden(LayoutCheckReadsAFileAndNamesItsSignalFiles layout-check-over.jsonl --exit 3
            -- $<TARGET_FILE:havne-cli> layout check
               ${_cli_layout_files}/bom-over-the-bound.json)
        app_cli_golden(LayoutCheckReadsAFileAndNamesItsSignalFiles layout-check-latin1.jsonl --exit 3
            -- $<TARGET_FILE:havne-cli> layout check ${_cli_layout_files}/latin1.json)
        app_cli_golden(SignalsCheckReadsAFile signals-check.jsonl
            -- $<TARGET_FILE:havne-cli> signals check ${_cli_signals}/extras.json)
        app_cli_golden(SignalsCheckReadsAFile signals-check-gauges.jsonl
            -- $<TARGET_FILE:havne-cli> signals check ${_cli_signals}/gauges.json)
        app_cli_golden(SignalsCheckReadsAFile stream-gauges.jsonl
            -- $<TARGET_FILE:havne-cli> stream "${_cli_replay}?speed=max&from=100&to=102"
               --signals ${_cli_signals}/gauges.json --values --count 1)
        app_cli_golden(SignalsCheckReadsAFile signals-refused.jsonl --exit 3
            -- $<TARGET_FILE:havne-cli> signals check ${_cli_signals}/refused.json)
        app_cli_golden(SignalsCheckReadsAFile signals-missing.jsonl --exit 3
            -- $<TARGET_FILE:havne-cli> signals check ${_cli_signals}/none.json)
        app_cli_golden(SignalsCheckReadsAFile signals-check-replaces.jsonl
            -- $<TARGET_FILE:havne-cli> signals check ${_cli_signals}/replaces.json)
        app_cli_golden(SignalsExprReadsAnExpressionAndWorksItOut signals-expr.jsonl
            -- $<TARGET_FILE:havne-cli> signals expr --signals ${_cli_signals}/chain.json
               "margin / 2 + oil" --value coolant=95 --value oil=110@1)
        app_cli_golden(SignalsExprReadsAnExpressionAndWorksItOut
            signals-expr-refused.jsonl --exit 3
            -- $<TARGET_FILE:havne-cli> signals expr --signals ${_cli_signals}/chain.json
               "max(coolant, oli)")
        app_cli_golden(SignalsExprReadsAnExpressionAndWorksItOut
            signals-expr-circle.jsonl --exit 3
            -- $<TARGET_FILE:havne-cli> signals expr --signals ${_cli_signals}/chain.json
               --key hottest "margin + 1")
        app_cli_golden(SignalsExprReadsAnExpressionAndWorksItOut signals-expr-stale.jsonl
            -- $<TARGET_FILE:havne-cli> signals expr --signals ${_cli_signals}/chain.json
               hot --value coolant=120@3.5 --value oil=90)
        app_cli_golden(SignalsExprReadsAnExpressionAndWorksItOut signals-expr-format.jsonl
            -- $<TARGET_FILE:havne-cli> signals expr --signals ${_cli_signals}/extras.json
               "max(obd2.rpm, road_speed) / 1000"
               --value obd2.pid_0c=2500 --value road_speed=40)
        app_cli_golden(SignalsExprReadsAnExpressionAndWorksItOut signals-expr-inputs.jsonl
            -- $<TARGET_FILE:havne-cli> signals expr --signals ${_cli_signals}/chain.json)
        app_cli_golden(SignalsExprReadsAnExpressionAndWorksItOut signals-expr-plugin.jsonl
            -- $<TARGET_FILE:havne-cli> signals expr
               --plugin ${CMAKE_SOURCE_DIR}/plugins/example-sim --variant my2019
               "clutch_slip / obd2.rpm" --value clutch_slip=30 --value obd2.rpm=1500)
        app_cli_golden(SignalsExprReadsAnExpressionAndWorksItOut signals-expr-missing.jsonl --exit 3
            -- $<TARGET_FILE:havne-cli> signals expr --signals ${_cli_signals}/none.json
               "a + b")
        set(_cli_conditions ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/conditions)
        app_cli_golden(ConditionsCheckReadsAFile conditions-check.jsonl
            -- $<TARGET_FILE:havne-cli> conditions check ${_cli_conditions}/example.json)
        app_cli_golden(ConditionsCheckReadsAFile conditions-check-obd2.jsonl
            -- $<TARGET_FILE:havne-cli> conditions check ${_cli_conditions}/example.json
               --profile obd2)
        app_cli_golden(ConditionsCheckReadsAFile conditions-check-mock.jsonl
            -- $<TARGET_FILE:havne-cli> conditions check --profile mock
               ${_cli_conditions}/example.json)
        app_cli_golden(ConditionsCheckReadsAFile
            conditions-check-signals.jsonl
            -- $<TARGET_FILE:havne-cli> conditions check ${_cli_conditions}/desk.json
               --signals ${_cli_signals}/extras.json)
        app_cli_golden(ConditionsCheckReadsAFile conditions-check-raw.jsonl
            -- $<TARGET_FILE:havne-cli> conditions check ${_cli_conditions}/desk.json
               --profile raw)
        app_cli_golden(ConditionsCheckReadsAFile conditions-refused.jsonl --exit 3
            -- $<TARGET_FILE:havne-cli> conditions check ${_cli_conditions}/refused.json)
        app_cli_golden(ConditionsCheckReadsAFile conditions-missing.jsonl --exit 3
            -- $<TARGET_FILE:havne-cli> conditions check ${_cli_conditions}/none.json)
        app_cli_golden(ConditionsCheckReadsAFile
            conditions-unknown-profile.jsonl --exit 3
            -- $<TARGET_FILE:havne-cli> conditions check ${_cli_conditions}/example.json
               --profile obd3)
        app_cli_golden(ConditionsCheckReadsAFile conditions-refused-signals.jsonl
            --exit 3
            -- $<TARGET_FILE:havne-cli> conditions check ${_cli_conditions}/example.json
               --signals ${_cli_signals}/refused.json)
        set(_cli_conditions_plugin ${CMAKE_SOURCE_DIR}/plugins/example-sim)
        app_cli_golden(ConditionsCheckReadsAFile
            conditions-check-plugin.jsonl
            -- $<TARGET_FILE:havne-cli> conditions check ${_cli_conditions}/plugin.json
               --plugin ${_cli_conditions_plugin} --variant my2019)
        app_cli_golden(ConditionsCheckReadsAFile
            conditions-check-plugin-base.jsonl
            -- $<TARGET_FILE:havne-cli> conditions check ${_cli_conditions}/plugin.json
               --variant base --plugin ${_cli_conditions_plugin})
        app_cli_golden(ConditionsCheckReadsAFile
            conditions-missing-plugin.jsonl --exit 3
            -- $<TARGET_FILE:havne-cli> conditions check ${_cli_conditions}/plugin.json
               --plugin ${_cli_conditions}/none.json)
        app_cli_golden(StreamJudgesConditionsOnAReplay stream-conditions.jsonl
            -- $<TARGET_FILE:havne-cli> stream "${_cli_replay}?profile=obd2&speed=max"
               --conditions ${_cli_conditions}/replay.json --count 300)
        app_cli_golden(StreamJudgesConditionsOnAReplay stream-conditions-mock.jsonl
            --ignore t_us
            -- $<TARGET_FILE:havne-cli> stream mock://x
               --conditions ${_cli_conditions}/replay.json --count 3)
        foreach(_pack knock-retard lean-under-boost oil-pressure)
            app_cli_golden(ConditionsCheckReadsAFile
                conditions-example-${_pack}.jsonl
                -- $<TARGET_FILE:havne-cli> conditions check --profile mock
                   ${CMAKE_SOURCE_DIR}/docs/examples/${_pack}.json)
            app_cli_golden(StreamJudgesConditionsOnAReplay
                stream-example-${_pack}.jsonl --ignore t_us
                -- $<TARGET_FILE:havne-cli> stream mock://x
                   --conditions ${CMAKE_SOURCE_DIR}/docs/examples/${_pack}.json
                   --count 3)
        endforeach()
        app_cli_golden(StreamJudgesConditionsOnAReplay
            stream-conditions-signals.jsonl
            -- $<TARGET_FILE:havne-cli> stream "${_cli_replay}?speed=max"
               --signals ${_cli_signals}/extras.json
               --conditions ${_cli_conditions}/desk.json --count 1)
        app_cli_golden(StreamJudgesConditionsOnAReplay stream-conditions-refused.jsonl
            --exit 3
            -- $<TARGET_FILE:havne-cli> stream mock://x
               --conditions ${_cli_conditions}/refused.json)
        app_cli_golden(StreamJudgesConditionsOnAReplay stream-conditions-missing.jsonl
            --exit 3
            -- $<TARGET_FILE:havne-cli> stream mock://x
               --conditions ${_cli_conditions}/none.json)
        app_cli_golden(StreamJudgesConditionsOnAReplay
            replay-own-conditions.jsonl
            -- $<TARGET_FILE:havne-cli> stream
               "replay://${_cli_pulls}/conditions?profile=obd2&speed=max")
        app_cli_golden(StreamJudgesConditionsOnAReplay
            replay-named-conditions.jsonl
            -- $<TARGET_FILE:havne-cli> stream
               "replay://${_cli_pulls}/conditions?profile=obd2&speed=max"
               --conditions ${_cli_conditions}/replay.json --count 3)
        app_cli_golden(SignalsCheckReadsAFile stream-signals.jsonl
            -- $<TARGET_FILE:havne-cli> stream "${_cli_replay}?speed=max&from=100&to=102"
               --signals ${_cli_signals}/extras.json --values --count 40)
        app_cli_golden(SignalsCheckReadsAFile stream-signals-refused.jsonl
            --exit 3
            -- $<TARGET_FILE:havne-cli> stream "${_cli_replay}?speed=max"
               --signals ${_cli_signals}/refused.json --values)
        app_cli_golden(SignalsCheckReadsAFile signals-check-chain.jsonl
            -- $<TARGET_FILE:havne-cli> signals check ${_cli_signals}/chain.json)
        app_cli_golden(SignalsCheckReadsAFile signals-check-example.jsonl
            -- $<TARGET_FILE:havne-cli> signals check ${CMAKE_SOURCE_DIR}/docs/examples/boost-ratio.json)
        app_cli_golden(SignalsCheckReadsAFile stream-example.jsonl
            -- $<TARGET_FILE:havne-cli> stream
               "replay://${CMAKE_CURRENT_SOURCE_DIR}/fixtures/replay/boost-ratio?speed=max"
               --signals ${CMAKE_SOURCE_DIR}/docs/examples/boost-ratio.json --values)
        set(_cli_example ${CMAKE_SOURCE_DIR}/plugins/example-sim)
        set(_cli_plugins ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/plugins)
        app_cli_golden(PluginsCheckReadsTheExample plugins-list.jsonl --exit 3
            -- $<TARGET_FILE:havne-cli> plugins list ${_cli_example}
               ${_cli_plugins}/packed.json ${_cli_plugins}/none)
        app_cli_golden(PluginsCheckReadsTheExample plugins-check.jsonl
            -- $<TARGET_FILE:havne-cli> plugins check ${_cli_example})
        app_cli_golden(PluginsCheckReadsTheExample plugins-check-long-on.jsonl
            -- $<TARGET_FILE:havne-cli> plugins check ${_cli_plugins}/packed.json
               --on vvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvv)
        app_cli_golden(PluginsCheckReadsTheExample
            plugins-check-format2.jsonl
            -- $<TARGET_FILE:havne-cli> plugins check ${_cli_plugins}/format2)
        app_cli_golden(PluginsCheckReadsTheExample plugins-check-pages.jsonl
            -- $<TARGET_FILE:havne-cli> plugins check ${_cli_plugins}/pages)
        app_cli_golden(PluginsCheckReadsTheExample plugins-check-pages-bad.jsonl
            --exit 1
            -- $<TARGET_FILE:havne-cli> plugins check ${_cli_plugins}/pages-bad.json)
        app_cli_golden(PluginsCheckReadsTheExample
            plugins-together.jsonl
            -- $<TARGET_FILE:havne-cli> plugins together
               --together obd2,user.engine-part,plugin.example-sim.base,user.trans-part
               --signals ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/merge/engine-part.json
               --plugin ${CMAKE_SOURCE_DIR}/plugins/example-sim
               --signals ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/merge/trans-part.json)
        app_cli_golden(PluginsCheckReadsTheExample
            plugins-together-twice.jsonl
            --exit 3 -- $<TARGET_FILE:havne-cli> plugins together
               --together user.trans-part,user.trans-part
               --signals ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/merge/trans-part.json)
        app_cli_golden(PluginsCheckReadsTheExample
            plugins-check-operation.jsonl
            -- $<TARGET_FILE:havne-cli> plugins check ${_cli_plugins}/operation.json)
        app_cli_golden(PluginsCheckReadsTheExample
            plugins-check-operation-download.jsonl
            -- $<TARGET_FILE:havne-cli> plugins check
               ${_cli_plugins}/operation-download.json)
        add_test(NAME CliPluginConversationTest.AFolderReadsAsItsPackedForm
            COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/cli_plugin_conversation.py
                    $<TARGET_FILE:havne-cli> ${_cli_plugins}/conversation.json)
        set_tests_properties(CliPluginConversationTest.AFolderReadsAsItsPackedForm
            PROPERTIES TIMEOUT 120)
        add_test(NAME CliPluginConversationTest.TheExampleUnlocksTheSimulatedEngine
            COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/cli_plugin_example_conversation.py
                    $<TARGET_FILE:havne-cli> ${CMAKE_SOURCE_DIR}/plugins/example-conversation)
        set_tests_properties(CliPluginConversationTest.TheExampleUnlocksTheSimulatedEngine
            PROPERTIES TIMEOUT 180)
        app_cli_golden(PluginsCheckReadsTheExample plugins-terms.jsonl
            -- $<TARGET_FILE:havne-cli> plugins terms
               ${_cli_plugins}/talker3.json --json)
        set(_cli_consent ${CMAKE_CURRENT_SOURCE_DIR}/cli_consent.py)
        add_test(NAME CliConsentTest.TheTermsTextIsItsGolden
            COMMAND ${Python3_EXECUTABLE} ${_cli_consent} terms
                    $<TARGET_FILE:havne-cli> ${_cli_plugins}/talker3.json
                    ${_cli_golden}/plugins-terms.txt)
        add_test(NAME CliConsentTest.GiveListAndWithdrawInTheDefaultStore
            COMMAND ${Python3_EXECUTABLE} ${_cli_consent} store
                    $<TARGET_FILE:havne-cli> ${_cli_plugins}/talker3.json)
        add_test(NAME CliConsentRunTest.ARunTalksOnlyWithAConsentRecord
            COMMAND ${Python3_EXECUTABLE} ${_cli_consent} run
                    $<TARGET_FILE:havne-cli> ${_cli_plugins}/talker3.json)
        set_tests_properties(CliConsentRunTest.ARunTalksOnlyWithAConsentRecord
            PROPERTIES TIMEOUT 120)
        add_test(NAME CliConsentRunTest.AShippedBuildIgnoresTheTerminalSeam
            COMMAND ${Python3_EXECUTABLE} ${_cli_consent} seam
                    $<TARGET_FILE:havne-cli> ${_cli_plugins}/talker3.json)
        set_tests_properties(CliConsentRunTest.AShippedBuildIgnoresTheTerminalSeam
            PROPERTIES TIMEOUT 120 SKIP_RETURN_CODE 77 LABELS "qt")
        if(HAVNE_CLI_TEST_SEAMS)
            set_property(TEST CliConsentRunTest.AShippedBuildIgnoresTheTerminalSeam
                APPEND PROPERTY ENVIRONMENT HAVNE_CLI_TEST_SEAMS=1)
        endif()
        add_test(NAME CliConsentRunTest.ADeclaredSessionIsAskedOnlyWithItsFilesRecord
            COMMAND ${Python3_EXECUTABLE} ${_cli_consent} declared
                    $<TARGET_FILE:havne-cli>)
        set_tests_properties(CliConsentRunTest.ADeclaredSessionIsAskedOnlyWithItsFilesRecord
            PROPERTIES TIMEOUT 120)
        if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
            add_test(NAME CliConsentRunTest.SocketCanAsksOnlyACarsLink
                COMMAND ${Python3_EXECUTABLE} ${_cli_consent} vcan
                        $<TARGET_FILE:havne-cli> ${_cli_plugins}/talker3.json)
            set_tests_properties(CliConsentRunTest.SocketCanAsksOnlyACarsLink PROPERTIES
                TIMEOUT 90 SKIP_RETURN_CODE 77 RESOURCE_LOCK vcan0)
        endif()
        add_executable(cli_unlock_fixture cli/cli_unlock_fixture.cpp)
        target_include_directories(cli_unlock_fixture PRIVATE
            ${CMAKE_SOURCE_DIR}/core/src)
        target_link_libraries(cli_unlock_fixture PRIVATE ecuio-core GTest::gtest)
        app_enable_warnings(cli_unlock_fixture)
        add_test(NAME CliConsentRunTest.AnUnlockOpensTheGatedLevelOnce
            COMMAND ${Python3_EXECUTABLE} ${_cli_consent} unlock
                    $<TARGET_FILE:havne-cli> $<TARGET_FILE:cli_unlock_fixture>)
        set_tests_properties(CliConsentRunTest.AnUnlockOpensTheGatedLevelOnce
            PROPERTIES TIMEOUT 180)
        add_executable(cli_dump_fixture cli/cli_dump_fixture.cpp)
        target_include_directories(cli_dump_fixture PRIVATE
            ${CMAKE_SOURCE_DIR}/core/src)
        target_link_libraries(cli_dump_fixture PRIVATE ecuio-core GTest::gtest)
        app_enable_warnings(cli_dump_fixture)
        set(_cli_dump ${CMAKE_CURRENT_SOURCE_DIR}/cli_dump.py)
        set(_dump_modes saved,refusals,abort,before,late,late-out,clear,keyoff)
        set(_dump_dll)
        if(WIN32)
            set(_dump_modes ${_dump_modes},kernel,dll-keyoff,dll-keyoff-slow)
            set(_dump_dll $<TARGET_FILE:fake_j2534>)
        endif()
        add_test(NAME CliDumpTest.ARunOnTheEmulatorKeepsRefusesAndLeaves
            COMMAND ${Python3_EXECUTABLE} ${_cli_dump} ${_dump_modes}
                    $<TARGET_FILE:havne-cli> $<TARGET_FILE:cli_dump_fixture>
                    ${_dump_dll})
        add_test(NAME CliConsentTest.APluginsConsentShowsItsPlansClasses
            COMMAND ${Python3_EXECUTABLE} ${_cli_consent} classes
                    $<TARGET_FILE:havne-cli> $<TARGET_FILE:cli_dump_fixture>
                    ${_cli_plugins}/talker3.json)
        set_tests_properties(CliDumpTest.ARunOnTheEmulatorKeepsRefusesAndLeaves
            PROPERTIES TIMEOUT 900 SKIP_RETURN_CODE 77)
        if(HAVNE_CLI_TEST_SEAMS)
            set_property(TEST CliDumpTest.ARunOnTheEmulatorKeepsRefusesAndLeaves
                APPEND PROPERTY ENVIRONMENT HAVNE_CLI_TEST_SEAMS=1)
        else()
            message(STATUS "HAVNE_CLI_TEST_SEAMS is off: the dump test's "
                           "clear case skips")
        endif()
        add_executable(cli_write_fixture cli/cli_write_fixture.cpp)
        target_include_directories(cli_write_fixture PRIVATE
            ${CMAKE_SOURCE_DIR}/core/src)
        target_link_libraries(cli_write_fixture PRIVATE ecuio-core
            GTest::gtest)
        app_enable_warnings(cli_write_fixture)
        set(_write_modes keyoff_words,unread,refusals,raw)
        if(WIN32)
            set(_write_modes written,restore,corrupt,read_back,read_silent,held,cancel,check,restored,plans,image,clear,reads,kernel,keyoff,points,vin,keyoff_past,codes,${_write_modes})
        else()
            set(_write_modes ${_write_modes},hangup)
        endif()
        if(_app_j2534)
            add_test(NAME CliWriteTest.TheWritesRunThroughTheFakeFlash
                COMMAND ${Python3_EXECUTABLE}
                        ${CMAKE_CURRENT_SOURCE_DIR}/cli_write.py ${_write_modes}
                        $<TARGET_FILE:havne-cli>
                        $<TARGET_FILE:cli_write_fixture>
                        $<TARGET_FILE:fake_j2534>)
            set_tests_properties(CliWriteTest.TheWritesRunThroughTheFakeFlash
                PROPERTIES TIMEOUT 1800)
        endif()
        if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
            add_test(NAME CliDumpTest.TheDumpHoldsAndChainsOnVcan
                COMMAND ${Python3_EXECUTABLE} ${_cli_dump} held,chain
                        $<TARGET_FILE:havne-cli> $<TARGET_FILE:cli_dump_fixture>)
            set_tests_properties(CliDumpTest.TheDumpHoldsAndChainsOnVcan
                PROPERTIES TIMEOUT 600 SKIP_RETURN_CODE 77 RESOURCE_LOCK vcan0)
        endif()
        add_test(NAME CliPluginRunTest.AFormat2ConversationPluginReadsSignalsOnly
            COMMAND ${Python3_EXECUTABLE} ${_cli_consent} no-publisher
                    $<TARGET_FILE:havne-cli> ${_cli_plugins}/conversation.json)
        app_cli_golden(PluginsCheckReadsTheExample
            plugins-check-bad-fixture.jsonl --exit 1
            -- $<TARGET_FILE:havne-cli> plugins check ${_cli_plugins}/bad-fixture)
        app_cli_golden(PluginsCheckReadsTheExample plugins-refused.jsonl
            --exit 3
            -- $<TARGET_FILE:havne-cli> plugins check ${_cli_signals}/extras.json)
        app_cli_golden(PluginsCheckReadsTheExample plugins-match.jsonl
            -- $<TARGET_FILE:havne-cli> plugins match ${_cli_example}
               --vin ZZZFAKE11K0000001)
        app_cli_golden(PluginsCheckReadsTheExample stream-plugin.jsonl
            --ignore t_us
            -- $<TARGET_FILE:havne-cli> stream
               "mock://x?profile=plugin.example-sim.base"
               --plugin ${_cli_example} --values --count 6)
        add_test(NAME DocBlocksTest.TheHowTosRun
            COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_SOURCE_DIR}/scripts/doc_blocks.py
                    run $<TARGET_FILE:havne-cli>
            WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
        set_tests_properties(DocBlocksTest.TheHowTosRun PROPERTIES TIMEOUT 300)
        add_test(NAME DocsRefTest.ThePagesMatchTheCode
            COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_SOURCE_DIR}/scripts/docs_ref.py
                    check $<TARGET_FILE:havne-cli>
            WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
        add_test(NAME SchemaFixturesTest.TheSchemasAndTheLoadersAgree
            COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/schema_fixtures_run.py
                    ${CMAKE_SOURCE_DIR} $<TARGET_FILE:havne-cli>)
        set_tests_properties(SchemaFixturesTest.TheSchemasAndTheLoadersAgree
            PROPERTIES TIMEOUT 120 SKIP_RETURN_CODE 77)
        if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
            add_test(NAME CliPluginRunTest.EveryPluginsFixturesPass
                COMMAND ${Python3_EXECUTABLE}
                        ${CMAKE_CURRENT_SOURCE_DIR}/cli_plugin_check.py
                        $<TARGET_FILE:havne-cli> ${CMAKE_SOURCE_DIR}/plugins
                        ${_cli_plugins}/repeat)
            set_tests_properties(CliPluginRunTest.EveryPluginsFixturesPass
                PROPERTIES TIMEOUT 300 SKIP_RETURN_CODE 77 RESOURCE_LOCK vcan0)
            add_test(NAME ExampleTest.isotp_fuzz_cli
                COMMAND ${Python3_EXECUTABLE} -B ${CMAKE_CURRENT_SOURCE_DIR}/example_isotp_fuzz.py
                        $<TARGET_FILE:havne-cli>)
            set_tests_properties(ExampleTest.isotp_fuzz_cli
                PROPERTIES TIMEOUT 300 SKIP_RETURN_CODE 77 RESOURCE_LOCK vcan0 LABELS "python")
        endif()
        set(_cli_obdb ${CMAKE_CURRENT_SOURCE_DIR}/cli_obdb_import.py)
        set(_obdb_set ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/obdb/example-car.json)
        add_test(NAME CliObdbImportTest.ASetConvertsToTheCommittedFile
            COMMAND ${Python3_EXECUTABLE} ${_cli_obdb} convert $<TARGET_FILE:havne-cli>
                    ${_obdb_set} ${_cli_golden}/obdb-import.jsonl
                    ${CMAKE_CURRENT_SOURCE_DIR}/golden/obdb/example-car.json)
        add_test(NAME CliObdbImportTest.AnOutThatCantBeWrittenWritesNothing
            COMMAND ${Python3_EXECUTABLE} ${_cli_obdb} unwritable
                    $<TARGET_FILE:havne-cli> ${_obdb_set})
        set_tests_properties(CliObdbImportTest.ASetConvertsToTheCommittedFile
            CliObdbImportTest.AnOutThatCantBeWrittenWritesNothing PROPERTIES TIMEOUT 60)
        app_cli_golden(SignalsCheckReadsAFile obdb-not-a-set.jsonl
            --exit 3
            -- $<TARGET_FILE:havne-cli> signals import obdb ${_cli_signals}/extras.json
               --out never-written.json)
        set(_cli_make ${CMAKE_CURRENT_SOURCE_DIR}/cli_plugin_make.py)
        set(_cli_made ${CMAKE_CURRENT_SOURCE_DIR}/golden/plugins)
        add_test(NAME CliPluginMakeTest.EachCommandsLinesAndPackageAreCommitted
            COMMAND ${Python3_EXECUTABLE} ${_cli_make} golden $<TARGET_FILE:havne-cli>
                    ${_cli_signals} ${_obdb_set} ${CMAKE_CURRENT_SOURCE_DIR}/golden)
        add_test(NAME CliPluginMakeTest.ARefusalSaysWhyAndLeavesNothing
            COMMAND ${Python3_EXECUTABLE} ${_cli_make} refused $<TARGET_FILE:havne-cli>
                    ${_cli_signals})
        set_tests_properties(CliPluginMakeTest.EachCommandsLinesAndPackageAreCommitted
            CliPluginMakeTest.ARefusalSaysWhyAndLeavesNothing PROPERTIES TIMEOUT 60)
        if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
            add_test(NAME CliPluginMakeTest.AWrappedFileDecodesAsTheFileOnVcan
                COMMAND ${Python3_EXECUTABLE} ${_cli_make} vcan $<TARGET_FILE:havne-cli>
                        ${_cli_signals})
            set_tests_properties(CliPluginMakeTest.AWrappedFileDecodesAsTheFileOnVcan
                PROPERTIES TIMEOUT 120 SKIP_RETURN_CODE 77 RESOURCE_LOCK vcan0)
        endif()
        app_cli_golden(PluginsCheckReadsTheExample plugins-check-licenses.jsonl
            -- $<TARGET_FILE:havne-cli> plugins check ${_cli_made}/plugins-put-renamed.json)
        app_cli_golden(PluginsCheckReadsTheExample plugins-check-obdb.jsonl
            -- $<TARGET_FILE:havne-cli> plugins check ${_cli_made}/obdb-import-plugin.json)
        app_cli_golden(ViewShowsWhatARecordingHolds view-enum.jsonl
            -- $<TARGET_FILE:havne-cli> view ${_cli_pulls}/fuel-status --columns 4)
        app_cli_golden(ViewShowsWhatARecordingHolds view-rise.jsonl
            -- $<TARGET_FILE:havne-cli> view ${_cli_pulls}/pull-early
               ${_cli_pulls}/pull-late --align-on rise:RPM:4000 --hysteresis 500
               --from -2 --to 8 --columns 10 --at 2 --signal RPM --signal VIN)
        app_cli_golden(ViewShowsWhatARecordingHolds view-marker.jsonl
            -- $<TARGET_FILE:havne-cli> view ${_cli_pulls}/pull-early
               ${_cli_pulls}/pull-late --align-on marker:pull --columns 8
               --signal Throttle)
        app_cli_golden(ViewShowsWhatARecordingHolds view-utc.jsonl
            -- $<TARGET_FILE:havne-cli> view ${_cli_pulls}/pull-early
               ${_cli_pulls}/pull-late --align-on utc --columns 4 --signal Coolant)
        app_cli_golden(ViewShowsWhatARecordingHolds view-unaligned.jsonl
            -- $<TARGET_FILE:havne-cli> view ${_cli_pulls}/pull-early
               --align-on rise:RPM:2010 --hysteresis 30 --columns 2 --signal RPM)
        app_cli_golden(ViewShowsWhatARecordingHolds view-engine-start.jsonl
            -- $<TARGET_FILE:havne-cli> view ${_cli_pulls}/start-early
               ${_cli_pulls}/start-late ${_cli_pulls}/pull-early
               --align-on engine-start --from -6 --to 4 --columns 10
               --at 0.5 --signal RPM)
        app_cli_golden(ViewShowsWhatARecordingHolds view-span.jsonl
            -- $<TARGET_FILE:havne-cli> view ${_cli_pulls}/pull-early
               ${_cli_pulls}/pull-late --align-on rise:RPM:4000 --hysteresis 500
               --from -2 --to 8 --columns 2 --signal RPM --signal VIN
               --span -1:1 --span 0:5)
        app_cli_golden(ViewShowsWhatARecordingHolds view-stretches-pulls.jsonl
            -- $<TARGET_FILE:havne-cli> view ${_cli_pulls}/pull-early
               ${_cli_pulls}/pull-late --align-on rise:RPM:4000 --hysteresis 500
               --columns 2 --signal RPM --stretches)
        app_cli_golden(ViewShowsWhatARecordingHolds view-align-pull.jsonl
            -- $<TARGET_FILE:havne-cli> view ${_cli_pulls}/pull-twice
               ${_cli_pulls}/pull-early --align-on pull:2,1 --from -1 --to 3
               --columns 8 --signal RPM --stretches pulls)
        app_cli_golden(ViewShowsWhatARecordingHolds view-stretches-cruise.jsonl
            -- $<TARGET_FILE:havne-cli> view ${_cli_pulls}/cruise --columns 1
               --stretches cruises)
        app_cli_golden(ViewShowsWhatARecordingHolds view-stretches-all.jsonl
            -- $<TARGET_FILE:havne-cli> view ${_cli_pulls}/pull-twice
               ${_cli_pulls}/cruise --columns 1 --signal "Vehicle Speed"
               --stretches all)
        app_cli_golden(ViewShowsWhatARecordingHolds
            view-stretches-imperial.jsonl
            -- $<TARGET_FILE:havne-cli> view ${_cli_pulls}/cruise --columns 1
               --stretches --units imperial --stretch-level cruise-floor=51
               --role "speed=Vehicle Speed")
        app_cli_golden(ViewShowsWhatARecordingHolds view-no-recording.jsonl
            --exit 3 -- $<TARGET_FILE:havne-cli> view ${_cli_pulls})
        set(_cli_frames ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/replay)
        app_cli_golden(ViewFramesDecodesAListenersWireFrames view-frames.jsonl
            -- $<TARGET_FILE:havne-cli> view ${_cli_pulls}/findings --frames
               --columns 4)
        app_cli_golden(ViewFramesDecodesAListenersWireFrames
            view-frames-replay.jsonl
            -- $<TARGET_FILE:havne-cli> view ${_cli_frames}/2026-10-25-engine-start
               --frames --profile obd2 --columns 3 --signal RPM
               --signal "Vehicle Speed")
        app_cli_golden(ViewFramesDecodesAListenersWireFrames
            view-frames-signals.jsonl
            -- $<TARGET_FILE:havne-cli> view ${_cli_frames}/packed-replies
               --frames --signals
               ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/signal-files/daily-driver-extras.json
               --columns 2)
        app_cli_golden(ViewFramesDecodesAListenersWireFrames
            view-frames-no-profile.jsonl
            --exit 3 -- $<TARGET_FILE:havne-cli> view ${_cli_frames}/packed-replies
               --frames)
        app_cli_golden(ViewFramesDecodesAListenersWireFrames
            view-frames-missing-folder.jsonl
            --exit 3 -- $<TARGET_FILE:havne-cli> view
               ${CMAKE_CURRENT_BINARY_DIR}/never-there --frames)
        add_test(NAME CliKeysRunTest.ViewAndExportTakeAKeyOrANameOneSignalHas
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/cli_keys.py recording
                    $<TARGET_FILE:havne-cli>)
        add_test(NAME CliKeysRunTest.LogTakesAKeyOrANameOneSignalHas
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/cli_keys.py log
                    $<TARGET_FILE:havne-cli>)
        add_test(NAME CliKeysRunTest.AComputedSignalGoesByItsAuthorsKey
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/cli_keys.py file
                    $<TARGET_FILE:havne-cli>)
        add_test(NAME CliKeysRunTest.ADeltaPairsByKeyElseByANameEachHasOnce
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/cli_keys.py delta
                    $<TARGET_FILE:havne-cli>)
        add_test(NAME CliViewRunTest.ColumnsCountEverySampleOnce
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/cli_view.py once
                    $<TARGET_FILE:havne-cli> ${_cli_pulls}/pull-early
                    ${_cli_pulls}/pull-late)
        add_test(NAME CliViewRunTest.ADeltaIsBetweenOneNameInOneUnit
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/cli_view.py deltas
                    $<TARGET_FILE:havne-cli> ${_cli_pulls}/pull-twice
                    ${_cli_pulls}/pull-early)
        add_test(NAME CliViewRunTest.ASpanEndingAtZeroHoldsTheSampleThere
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/cli_view.py instant
                    $<TARGET_FILE:havne-cli> ${_cli_pulls}/pull-twice
                    ${_cli_pulls}/pull-early)
        add_test(NAME CliViewRunTest.AnInterruptEndsEachSearch
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/cli_view.py interrupt
                    $<TARGET_FILE:havne-cli> ${_cli_pulls}/pull-twice
                    ${_cli_pulls}/pull-early)
        set_tests_properties(CliViewRunTest.AnInterruptEndsEachSearch
            PROPERTIES TIMEOUT 120 SKIP_RETURN_CODE 77)
        set_tests_properties(CliViewRunTest.ColumnsCountEverySampleOnce
            CliViewRunTest.ADeltaIsBetweenOneNameInOneUnit
            CliViewRunTest.ASpanEndingAtZeroHoldsTheSampleThere
            PROPERTIES TIMEOUT 60)
        app_cli_golden(InfoListsWhatsWrongWithARecording info-findings.jsonl
            -- $<TARGET_FILE:havne-cli> info ${_cli_pulls}/findings)
        app_cli_golden(InfoListsWhatsWrongWithARecording info-thresholds.jsonl
            -- $<TARGET_FILE:havne-cli> info ${_cli_pulls}/findings
               --gap 3 --rate-drop 20 --settle 20)
        app_cli_golden(InfoListsWhatsWrongWithARecording info-frames-only.jsonl
            -- $<TARGET_FILE:havne-cli> info
               ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/replay/2026-10-25-engine-start)
        app_cli_golden(InfoListsWhatsWrongWithARecording info-no-frames.jsonl
            --exit 3 -- $<TARGET_FILE:havne-cli> info ${_cli_pulls}/pull-early)
        app_cli_golden(InfoListsWhatsWrongWithARecording info-conditions.jsonl
            -- $<TARGET_FILE:havne-cli> info ${_cli_pulls}/conditions)
        app_cli_golden(ViewShowsWhatARecordingHolds view-conditions.jsonl
            -- $<TARGET_FILE:havne-cli> view ${_cli_pulls}/conditions
               --columns 3)
        app_cli_golden(InfoListsWhatsWrongWithARecording
            info-conditions-lost.jsonl
            -- $<TARGET_FILE:havne-cli> info ${_cli_pulls}/conditions-lost)
        app_cli_golden(FramesReadsAStretchAsRecorded frames-stretch.jsonl
            -- $<TARGET_FILE:havne-cli> frames
               ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/replay/2026-10-25-engine-start
               --from 100 --to 101)
        app_cli_golden(FramesReadsAStretchAsRecorded export-estimate.jsonl
            -- $<TARGET_FILE:havne-cli> export
               ${CMAKE_CURRENT_SOURCE_DIR}/golden/recording/replay-obd2
               --format csv --estimate)
        app_cli_golden(FramesReadsAStretchAsRecorded frames-missing-folder.jsonl
            --exit 3 -- $<TARGET_FILE:havne-cli> frames
               ${CMAKE_CURRENT_BINARY_DIR}/never-there)
        if(WIN32)
            add_test(NAME CliRecordTest.AnInterruptedCloseThatHangsStillEndsTheRecording
                COMMAND ${Python3_EXECUTABLE} ${_cli_record} hang $<TARGET_FILE:havne-cli>
                        $<TARGET_FILE:fake_j2534>)
            set_tests_properties(CliRecordTest.AnInterruptedCloseThatHangsStillEndsTheRecording
                PROPERTIES TIMEOUT 60 SKIP_RETURN_CODE 77)
        endif()
        get_property(_golden_tables GLOBAL PROPERTY CLI_GOLDEN_TABLES)
        foreach(_table IN LISTS _golden_tables)
            get_property(_rows GLOBAL PROPERTY CLI_GOLDEN_${_table})
            add_test(NAME CliGoldenTest.${_table}
                COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/golden.py run
                        --dir ${_cli_golden} --all-ignore core
                        --all-ignore t0_utc_us --all-ignore t0_utc_within_us
                        --all-ignore clock ${_rows})
            set_tests_properties(CliGoldenTest.${_table} PROPERTIES TIMEOUT 120)
        endforeach()
    endif()
    function(app_cli_usage name args)
        add_test(NAME CliUsageTest.${name}
            COMMAND ${CMAKE_COMMAND} -DCLI=$<TARGET_FILE:havne-cli> -DEXPECT=2
                    "-DARGS=${args}" -P ${CMAKE_CURRENT_SOURCE_DIR}/cli_exit.cmake)
    endfunction()
    function(app_cli_usage_says name args words)
        add_test(NAME CliUsageTest.${name}
            COMMAND ${CMAKE_COMMAND} -DCLI=$<TARGET_FILE:havne-cli> -DEXPECT=2
                    "-DARGS=${args}" "-DEXPECT_ERR=${words}"
                    -P ${CMAKE_CURRENT_SOURCE_DIR}/cli_exit.cmake)
    endfunction()
    app_cli_usage(NoArgumentsIsUsage "")
    app_cli_usage(NoUriIsUsage "stream")
    app_cli_usage(ACountOfZeroIsUsage "stream|mock://x|--count|0")
    app_cli_usage(TwoUrisIsUsage "stream|mock://a|mock://b")
    app_cli_usage(ALabelWithoutRecordIsUsage "stream|mock://x|--label|lap")
    app_cli_usage_says(StreamPickOtherThanRankedIsUsage "stream|mock://x|--pick|all"
        "--pick takes 'ranked'")
    app_cli_usage_says(TogetherAnEmptyProfileIsUsage "stream|mock://x|--together|obd2,,obd2"
        "--together takes one list of profiles")
    app_cli_usage_says(TogetherObd2AndItsModulesIsUsage
        "stream|mock://x|--together|obd2,obd2-modules"
        "obd2 or obd2-modules once, not both")
    app_cli_usage_says(TogetherAProfileNotGivenIsUsage
        "log|mock://x|out|--together|obd2,plugin.x.base"
        "--together names 'plugin.x.base', which isn't among what was given: obd2, obd2-modules")
    app_cli_usage_says(TogetherAPluginWithoutAPackageIsUsage
        "stream|mock://x|--together|obd2|--plugin"
        "--plugin takes a package")
    app_cli_usage_says(DumpWithoutAUriIsUsage "dump" "dump needs a URI")
    app_cli_usage_says(MonitorsWithoutAUriIsUsage "monitors" "monitors needs a URI")
    app_cli_usage_says(MonitorsEcuNotHexIsUsage "monitors|mock://x|--ecu|zz"
        "--ecu takes a CAN ID in hex")
    app_cli_usage_says(MonitorsTimeoutOfZeroIsUsage "monitors|mock://x|--timeout|0"
        "--timeout takes seconds")
    app_cli_usage_says(MonitorsUnknownOptionIsUsage "monitors|mock://x|--bogus"
        "unexpected '--bogus'")
    app_cli_usage_says(MonitorsTwoUrisIsUsage "monitors|mock://a|mock://b"
        "monitors takes one URI")
    app_cli_usage_says(DumpWithoutAPluginIsUsage "dump|mock://x|--out|d"
        "--plugin <pkg>")
    app_cli_usage_says(DumpYesTwiceIsUsage
        "dump|mock://x|--yes|--yes" "--yes is given once")
    app_cli_usage_says(DumpAConsentNotHexIsUsage
        "dump|mock://x|--consent|0123456z" "its first 8 or more digits")
    app_cli_usage_says(StreamAConsentTooShortIsUsage
        "stream|mock://x|--consent|0123456" "its first 8 or more digits")
    app_cli_usage_says(DumpAnOptionTwiceIsUsage
        "dump|mock://x|--out|a|--out|b" "--out takes one folder")
    app_cli_usage_says(DumpSeveralPlansNoneNamedIsUsage
        "dump|mock://x?profile=plugin.copier.base|--plugin|${CMAKE_CURRENT_SOURCE_DIR}/fixtures/plugins/operation.json|--out|d"
        "name one with --operation")
    app_cli_usage_says(DumpAnUnknownPlanIsUsage
        "dump|mock://x?profile=plugin.copier.base|--plugin|${CMAKE_CURRENT_SOURCE_DIR}/fixtures/plugins/operation.json|--out|d|--operation|none"
        "the plugin declares no dump plan 'none'")
    app_cli_usage_says(DumpTheOnlyVariantNeedsNoProfileInTheUri
        "dump|mock://x|--plugin|${CMAKE_CURRENT_SOURCE_DIR}/fixtures/plugins/operation.json|--out|d|--operation|none"
        "the plugin declares no dump plan 'none'")
    add_test(NAME CliUsageTest.CommandHelpIsThatCommands
        COMMAND havne-cli flash --help)
    set_tests_properties(CliUsageTest.CommandHelpIsThatCommands PROPERTIES
        PASS_REGULAR_EXPRESSION "havne-cli flash <uri>"
        FAIL_REGULAR_EXPRESSION "havne-cli stream")
    app_cli_usage_says(DumpsVerifyWithoutAFileIsUsage "dumps|verify"
        "dumps takes verify <file>")
    set(_cli_sha 0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef)
    app_cli_usage_says(WriteFlashWithoutAUriIsUsage "flash" "flash needs a URI")
    app_cli_usage_says(WriteFlashWithoutAPluginIsUsage
        "flash|mock://x|--image|${_cli_sha}" "--plugin <pkg>")
    app_cli_usage_says(WriteAnImageThatIsNoSha256IsUsage
        "flash|mock://x|--plugin|p|--image|0123" "64 hex digits")
    app_cli_usage_says(WriteAnImageTwiceIsUsage
        "flash|mock://x|--plugin|p|--image|${_cli_sha}|--image|${_cli_sha}"
        "names each image once")
    app_cli_usage_says(WriteTheOwnRestoreTwiceIsUsage
        "flash|mock://x|--own-restore|f|--own-restore" "given once")
    app_cli_usage_says(WriteTheOwnRestoreIsFlashs
        "restore|mock://x|c|--plugin|p|--image|${_cli_sha}|--own-restore"
        "--own-restore is flash's")
    app_cli_usage_says(WriteKeepCodesAndClearCausedIsUsage
        "recover|mock://x|--plugin|p|--keep-codes|--clear-caused"
        "--keep-codes keeps the codes --clear-caused clears")
    app_cli_usage_says(WriteRecoverTakesNoImage
        "recover|mock://x|--plugin|p|--image|${_cli_sha}" "with no --image")
    app_cli_usage_says(WriteFlashTakesNoRawIsUsage
        "flash|mock://x|--plugin|p|--image|${_cli_sha}|--raw|f"
        "--raw is restore's")
    app_cli_usage_says(WriteRestoreACopyAndARawIsUsage
        "restore|mock://x|c|--plugin|p|--raw|f|--image|${_cli_sha}"
        "restore needs one image")
    app_cli_usage_says(WriteRestoreRawWithoutItsShaIsUsage
        "restore|mock://x|--plugin|p|--raw|f" "--image <sha256>")
    app_cli_usage_says(WriteRecoverTakesNoRawIsUsage
        "recover|mock://x|--plugin|p|--raw|f" "no --raw")
    app_cli_usage_says(WriteTheJournalIsRecovers
        "flash|mock://x|--plugin|p|--image|${_cli_sha}|--journal|j"
        "--journal is recover's")
    app_cli_usage_says(WriteBatteryTwiceIsUsage
        "flash|mock://x|--battery-support|--battery-support"
        "--battery-support is given once")
    app_cli_usage_says(WriteYesTwiceIsUsage
        "restore|mock://x|--yes|--yes" "--yes is given once")
    app_cli_usage_says(WriteAFolderTwiceIsUsage
        "recover|mock://x|--folder|a|--folder|b" "--folder takes one folder")
    app_cli_usage_says(WriteAThirdPositionalIsUsage
        "restore|mock://x|c|d" "unexpected 'd'")
    app_cli_usage_says(WriteADumpPlanIsNoFlashsIsUsage
        "flash|mock://x?profile=plugin.copier.base|--plugin|${CMAKE_CURRENT_SOURCE_DIR}/fixtures/plugins/operation.json|--image|${_cli_sha}|--own-restore"
        "the plugin declares no plan to flash")
    app_cli_usage_says(TogetherAnotherProfileInTheUriIsUsage
        "stream|mock://x?profile=mock|--together|obd2"
        "the URI's profile= isn't --together's, obd2")
    app_cli_usage_says(ViewTogetherWithoutFramesIsUsage
        "view|somewhere|--together|obd2"
        "--together goes with --frames")
    app_cli_usage_says(PluginsTogetherWithoutTogetherIsUsage "plugins|together"
        "plugins together needs --together <profiles>")
    app_cli_usage_says(PluginsTogetherOutTwiceIsUsage
        "plugins|together|--together|obd2-modules|--out|a|--out|b"
        "unexpected '--out'")
    app_cli_usage_says(PluginsTogetherObd2AloneIsUsage
        "plugins|together|--together|obd2"
        "obd2 alone is the built-in set")
    app_cli_usage(StreamSecondsPastTheCapIsUsage "stream|mock://x|--seconds|31622401")
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        app_cli_usage_says(PlaySecondsPastTheCapIsUsage
            "play|mock://x|--to|vcan0|--seconds|31622401"
            "--seconds takes a whole number from 1 to 31622400")
        app_cli_usage_says(PlayWithoutAnInterfaceIsUsage "play|mock://x"
            "play needs a URI and --to <interface>")
    else()
        app_cli_usage_says(PlayNeedsLinux
            "play|mock://x|--to|vcan0" "play needs Linux")
    endif()
    app_cli_usage(SignalsForAnotherProfileIsUsage
        "stream|mock://x?profile=obd2|--signals|${CMAKE_CURRENT_SOURCE_DIR}/fixtures/signals/extras.json")
    app_cli_usage_says(ConditionsCheckWithoutAFileIsUsage "conditions|check"
        "conditions check takes a condition file")
    app_cli_usage_says(ConditionsCheckAPluginOfSeveralVariantsNeedsOne
        "conditions|check|${CMAKE_CURRENT_SOURCE_DIR}/fixtures/conditions/example.json|--plugin|${CMAKE_SOURCE_DIR}/plugins/example-sim"
        "--plugin needs --variant to name one of its variants: base, my2019")
    app_cli_usage_says(StreamTwoConditionFilesIsUsage
        "stream|mock://x|--conditions|a.json|--conditions|b.json"
        "--conditions takes one condition file")
    app_cli_usage_says(LogArmedWithoutConditionsIsUsage
        "log|mock://x|f|--armed" "--armed goes with --conditions")
    app_cli_usage_says(SignalsWithoutCheckIsUsage "signals"
        "signals takes check <file>")
    app_cli_usage_says(SignalsExprWithoutAFileIsUsage "signals|expr|a + b"
        "signals expr takes --signals")
    set(_cli_expr_chain "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/signals/chain.json")
    app_cli_usage_says(SignalsExprAValueForNoSignalIsUsage
        "signals|expr|--signals|${_cli_expr_chain}|oil|--value|oli=1"
        "--value oli: the expression reads 'oli', which no signal is")
    app_cli_usage_says(SignalsExprAPluginOfSeveralVariantsNeedsOne
        "signals|expr|--plugin|${CMAKE_SOURCE_DIR}/plugins/example-sim|oil_temp"
        "--plugin needs --variant to name one of its variants: base, my2019")
    app_cli_usage_says(SignalsImportWithoutOutIsUsage "signals|import|obdb|a.json"
        "signals import obdb needs --out <file>")
    app_cli_usage_says(SignalsImportAYearBeforeOBDIIIsUsage
        "signals|import|obdb|a.json|--out|b.json|--year|1979"
        "--year takes a model year, 1980 to 2100")
    app_cli_usage_says(SignalsImportAWmiWithoutAPluginIsUsage
        "signals|import|obdb|a.json|--out|b.json|--wmi|ZZZ"
        "--wmi and --years go with --plugin")
    app_cli_usage_says(SignalsImportYearsWithoutAWmiIsUsage
        "signals|import|obdb|a.json|--out|b.json|--plugin|--years|2015-2020"
        "--years goes with --wmi")
    app_cli_usage_says(SignalsImportAWmiThatIsntOneIsUsage
        "signals|import|obdb|a.json|--out|b.json|--plugin|--wmi|ZZI"
        "--wmi takes manufacturer codes")
    app_cli_usage_says(SignalsImportYearsBackwardsIsUsage
        "signals|import|obdb|a.json|--out|b.json|--plugin|--wmi|ZZZ|--years|2020-2015"
        "--years takes <from>-<to>")
    app_cli_usage_says(SignalsImportAWmiWithoutCodesIsUsage
        "signals|import|obdb|a.json|--out|b.json|--plugin|--wmi"
        "unexpected '--wmi'")
    app_cli_usage(SimSignalsWithoutAFileIsUsage "sim|mock://sim|--on|vcan0|--signals")
    set(_usage_example ${CMAKE_SOURCE_DIR}/plugins/example-sim)
    set(_talker3 ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/plugins/talker3.json)
    app_cli_usage(PluginsTermsAnOptionIsUsage "plugins|terms|${_talker3}|--fast")
    app_cli_usage_says(PluginsConsentGiveWithoutAValueIsUsage
        "plugins|consent|${_talker3}|--give" "plugins consent takes")
    app_cli_usage_says(PluginsConsentAShortFingerprintIsUsage
        "plugins|consent|${_talker3}|--give|db4d12bb"
        "--give takes the 64-digit fingerprint")
    app_cli_usage_says(PluginsConsentAFingerprintNotHexIsUsage
        "plugins|consent|${_talker3}|--give|zz4d12bbe83a964b459ad80c43f8f190c586ed452b55c004028a49c6ef97b1f5"
        "--give takes the 64-digit fingerprint")
    app_cli_usage_says(PluginsConsentAnotherPluginsFingerprintIsUsage
        "plugins|consent|${_talker3}|--give|0000000000000000000000000000000000000000000000000000000000000000"
        "--give does not match this plugin (its fingerprint begins")
    set(_talker3_run "stream|mock://x?profile=plugin.talker3.base|--plugin|${_talker3}")
    app_cli_usage_says(StreamUnlockWithoutAValueIsUsage
        "${_talker3_run}|--unlock" "--unlock takes <ecu>:<level>")
    app_cli_usage_says(StreamUnlockWithoutAColonIsUsage
        "${_talker3_run}|--unlock|pcm01" "--unlock takes <ecu>:<level>: the plugin's")
    app_cli_usage_says(StreamUnlockAnEcuNotThePluginsIsUsage
        "${_talker3_run}|--unlock|bcm:01" "talks to no ECU 'bcm'")
    app_cli_usage_says(StreamUnlockAnEvenLevelIsUsage
        "${_talker3_run}|--unlock|pcm:02" "a security level is odd")
    app_cli_usage_says(StreamUnlockALevelTheEcuDoesntDeclareIsUsage
        "${_talker3_run}|--unlock|pcm:03" "declares no level 03 for 'pcm'")
    app_cli_usage_says(StreamUnlockWithoutAPluginIsUsage
        "stream|mock://x|--unlock|pcm:01" "give it with --plugin")
    app_cli_usage_says(StreamUnlockADataPluginIsUsage
        "stream|mock://x?profile=plugin.example-sim.base|--plugin|${_usage_example}|--unlock|pcm:01"
        "reads signals only")
    app_cli_usage_says(StreamASecurityStoreWithoutUnlockIsUsage
        "stream|mock://x|--security-store|s.json" "go with --unlock")
    app_cli_usage_says(LogTwoConsentStoresIsUsage
        "log|mock://x|f|--consent-store|a|--consent-store|b"
        "--consent-store takes one file")
    app_cli_usage_says(TriageTwoPluginsIsUsage
        "triage|mock://x|--plugin|a|--plugin|b" "--plugin takes one package")
    app_cli_usage_says(PluginsListAnOptionIsUsage "plugins|list|x|--fast"
        "unexpected '--fast'")
    app_cli_usage_says(PluginsCheckAnEmptyInterfaceIsUsage "plugins|check|x|--on|"
        "plugins check takes <pkg>")
    app_cli_usage(PluginsMatchNotAVinIsUsage "plugins|match|x|--vin|FAKEJ2534VIN00001")
    app_cli_usage_says(PluginsWrapWithoutAnOutIsUsage "plugins|wrap|a.json"
        "plugins wrap needs --out <pkg>")
    app_cli_usage(PluginsWrapAFlagForTheFileIsUsage "plugins|wrap|--out|b.json")
    app_cli_usage(PluginsPutTwoVariantsIsUsage
        "plugins|put|a.json|f.json|--variant|v|--variant|w|--out|b.json")
    app_cli_usage(PluginsDropWithoutAVariantIsUsage "plugins|drop|a.json|--out|b.json")
    app_cli_usage(PluginForAnotherProfileIsUsage
        "stream|mock://x?profile=obd2|--plugin|${_usage_example}")
    app_cli_usage(PluginAndSignalsIsUsage
        "stream|mock://x?profile=plugin.example-sim.base|--plugin|${_usage_example}|--signals|${CMAKE_CURRENT_SOURCE_DIR}/fixtures/signals/extras.json")
    app_cli_usage(SimPluginWithoutItsVariantIsUsage
        "sim|mock://sim|--on|vcan0|--plugin|${_usage_example}")
    app_cli_usage_says(SimSignalsAndAPluginIsUsage
        "sim|mock://sim|--on|vcan0|--signals|a.json|--plugin|p"
        "--signals and --plugin each give the profile")
    app_cli_usage(NotAVinIsUsage "vin|FAKEJ2534VIN00001")
    app_cli_usage(LayoutWithoutACheckIsUsage "layout")
    app_cli_usage(NotADtcIsUsage "dtc|P5301")
    app_cli_usage(TwoDtcsIsUsage "dtc|P0301|P0420")
    app_cli_usage(SimSecondsOfZeroIsUsage "sim|mock://sim|--on|vcan0|--seconds|0")
    app_cli_usage(SimOnAndElm327IsUsage "sim|mock://sim|--on|vcan0|--elm327|tcp:0")
    app_cli_usage(SimElm327DeskBusIsUsage "sim|mock://sim|--elm327|tcp:0|--desk-bus")
    app_cli_usage(SimElm327NotTcpIsUsage "sim|mock://sim|--elm327|udp:35000")
    app_cli_usage(ClearWithoutAUriIsUsage "clear|--yes")
    app_cli_usage(ClearMovingWithoutRunningIsUsage "clear|mock://x|--yes|--moving")
    app_cli_usage(ClearAnUnknownOptionIsUsage "clear|mock://x|--yes|--force")
    app_cli_usage_says(ClearUdsWithoutYesOffATerminalIsUsage "clear|mock://x|--uds"
        "it needs --yes")
    app_cli_usage_says(ClearAnEcuWithoutUdsIsUsage "clear|mock://x|--yes|--ecu|7E8"
        "give --uds")
    app_cli_usage_says(ClearUdsAMissingEcuIsUsage "clear|mock://x|--uds|--yes|--ecu"
        "a module's reply ID")
    app_cli_usage(EnhancedCodesWithoutAUriIsUsage "enhanced-codes")
    app_cli_usage_says(DidsSevenDidsIsUsage "dids|mock://x|1|2|3|4|5|6|7"
        "1 to 6 DIDs")
    app_cli_usage(EnhancedCodesTwoUrisIsUsage "enhanced-codes|mock://a|mock://b")
    app_cli_usage_says(EnhancedCodesAMaskPastAByteIsUsage
        "enhanced-codes|mock://x|--mask|100" "--mask takes one byte in hex")
    app_cli_usage_says(EnhancedCodesANonHexEcuIsUsage
        "enhanced-codes|mock://x|--ecu|7E8x" "--ecu takes a CAN ID in hex")
    app_cli_usage_says(EnhancedCodesATimeoutOfZeroIsUsage
        "enhanced-codes|mock://x|--timeout|0" "--timeout takes seconds")
    app_cli_usage_says(ViewWithoutARecordingIsUsage "view"
        "view needs a recording's folder")
    app_cli_usage_says(ViewTooManyColumnsIsUsage "view|x|--columns|10001"
        "--columns takes 1 to 10000")
    app_cli_usage_says(ViewAnUnknownAlignmentIsUsage "view|x|--align-on|sideways"
        "--align-on takes rise:<signal>:<level>")
    app_cli_usage_says(ViewHysteresisWithoutARiseIsUsage
        "view|x|--align-on|marker:pull|--hysteresis|5"
        "--hysteresis goes with --align-on rise: or fall:")
    app_cli_usage_says(ViewANegativeHysteresisIsUsage
        "view|x|--align-on|rise:RPM:1|--hysteresis|-1"
        "--hysteresis takes 0 or more")
    app_cli_usage_says(ViewAPullForEachOfAnotherCountIsUsage
        "view|x|y|--align-on|pull:1,2,3" "one for each of the 2")
    app_cli_usage_says(ViewFromNotBeforeToIsUsage "view|x|--from|5|--to|5"
        "--from must come before --to")
    app_cli_usage_says(ViewSecondsThatArentAreUsage "view|x|--at|soon"
        "--at takes seconds")
    app_cli_usage_says(ViewASpanBackwardsIsUsage "view|x|--span|5:3"
        "--span takes A:B")
    app_cli_usage_says(ViewAPullGainOfWordsIsUsage
        "view|x|--align-on|pull:1|--stretch-level|pull-gain=some"
        "--stretch-level takes <key>=<value>")
    app_cli_usage_says(ViewAnUnknownRoleIsUsage "view|x|--stretches|--role|brake=Pedal"
        "--role takes throttle=, load=, speed= or rpm=")
    app_cli_usage_says(ViewAPullEndThatIsntOneIsUsage
        "view|x|--stretches|--pull-end|top" "--pull-end takes lift or top-speed")
    app_cli_usage_says(ViewAPullEndWithoutStretchesIsUsage
        "view|x|--pull-end|lift" "--pull-end and --units go with")
    app_cli_usage_says(ViewAPullEndWithoutAWordIsUsage "view|x|--stretches|--pull-end"
        "unexpected '--pull-end'")
    app_cli_usage_says(ViewUnitsThatArentAreUsage "view|x|--stretches|--units|furlongs"
        "--units takes metric or imperial")
    set(_cli_pull_early ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/recording/pull-early)
    app_cli_usage(ViewAlignedOnASignalNoRecordingHasIsUsage
        "view|${_cli_pull_early}|--align-on|rise:Boost:1")
    app_cli_usage(ViewARiseOnTextIsUsage "view|${_cli_pull_early}|--align-on|rise:VIN:1")
    app_cli_usage(ViewFromAfterTheDefaultEndIsUsage
        "view|${_cli_pull_early}|--from|100")
    app_cli_usage(ViewASpanOutsideTheAxisIsUsage
        "view|${_cli_pull_early}|--span|1:1000")
    app_cli_usage(ViewARoleOnTextIsUsage
        "view|${_cli_pull_early}|--stretches|--role|throttle=VIN")
    app_cli_usage_says(ViewAPluginWithoutFramesIsUsage "view|x|--plugin|a"
        "--profile, --signals and --plugin go with --frames")
    app_cli_usage_says(ViewSignalsAndAPluginIsUsage
        "view|x|--frames|--signals|a.json|--plugin|b"
        "--signals or --plugin, not both")
    app_cli_usage(ViewAProfileThatIsntTheSignalFilesIsUsage
        "view|${_cli_pull_early}|--frames|--profile|obd2|--signals|${CMAKE_CURRENT_SOURCE_DIR}/fixtures/signal-files/daily-driver-extras.json")
    app_cli_usage(ViewAProfileThatIsntAVariantIsUsage
        "view|${_cli_pull_early}|--frames|--profile|obd2|--plugin|${CMAKE_SOURCE_DIR}/plugins/example-sim")
    app_cli_usage(InfoWithoutARecordingIsUsage "info")
    app_cli_usage(InfoTwoRecordingsIsUsage "info|x|y")
    app_cli_usage(InfoAGapOfZeroIsUsage "info|x|--gap|0")
    app_cli_usage(InfoARateDropOfOneIsUsage "info|x|--rate-drop|1")
    app_cli_usage(InfoAnUnknownOptionIsUsage "info|x|--fast")
    app_cli_usage(FramesWithoutARecordingIsUsage "frames")
    app_cli_usage(ExportWithoutAFileIsUsage "export|rec")
    app_cli_usage(ImportWithoutCandumpIsUsage "import|bus.log|rec")
    app_cli_usage(HealthWithoutAFileIsUsage "health|mock://x")
    if(WIN32)
        add_test(NAME CliConnectTest.AConnectPastItsDeadlineEnds
            COMMAND ${CMAKE_COMMAND} -DCLI=$<TARGET_FILE:havne-cli>
                    -DDLL=$<TARGET_FILE:fake_j2534>
                    -P ${CMAKE_CURRENT_SOURCE_DIR}/cli_connect_deadline.cmake)
        set_tests_properties(CliConnectTest.AConnectPastItsDeadlineEnds
            PROPERTIES TIMEOUT 90)
        add_test(NAME CliConnectTest.ALogsConnectPastItsDeadlineEndsAfterAStartLine
            COMMAND ${CMAKE_COMMAND} -DCLI=$<TARGET_FILE:havne-cli>
                    -DDLL=$<TARGET_FILE:fake_j2534> -DVERB=log
                    -P ${CMAKE_CURRENT_SOURCE_DIR}/cli_connect_deadline.cmake)
        set_tests_properties(CliConnectTest.ALogsConnectPastItsDeadlineEndsAfterAStartLine
            PROPERTIES TIMEOUT 90)
    endif()
    if(UNIX)
        add_test(NAME CliSignalTest.InterruptEndsTheStreamCleanly
            COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/cli_signal.sh $<TARGET_FILE:havne-cli>)
        set_tests_properties(CliSignalTest.InterruptEndsTheStreamCleanly PROPERTIES TIMEOUT 30)
    elseif(WIN32 AND Python3_Interpreter_FOUND)
        add_test(NAME CliSignalTest.CtrlBreakEndsTheStreamCleanly
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/cli_ctrl_break.py
                    $<TARGET_FILE:havne-cli> "${_cli_replay}?profile=obd2")
        set_tests_properties(CliSignalTest.CtrlBreakEndsTheStreamCleanly PROPERTIES
            TIMEOUT 30 SKIP_RETURN_CODE 77)
    endif()
endif()

set(C_ABI_SOURCES core/abi/test_c_abi.c core/abi/test_c_abi_layout.c core/abi/test_c_abi_conditions.c
    core/abi/test_c_abi_core.c core/abi/test_c_abi_signalfile.c core/abi/test_c_abi_plugin.c
    core/abi/test_c_abi_diag.c core/abi/test_c_abi_recording.c core/abi/test_c_abi_exchange.c
    core/abi/test_c_abi_frames.c core/abi/test_c_abi_dump.c core/abi/test_c_abi_operation.c)
add_executable(test_c_abi ${C_ABI_SOURCES})
set_target_properties(test_c_abi PROPERTIES C_EXTENSIONS OFF)
app_enable_warnings(test_c_abi)
if(NOT MSVC)
    target_compile_options(test_c_abi PRIVATE -pedantic)
endif()

target_include_directories(test_c_abi PRIVATE
    ${CMAKE_SOURCE_DIR}/core/include
)

target_link_libraries(test_c_abi PRIVATE
    ecuio-core
)

add_test(NAME c_abi COMMAND test_c_abi)
set_tests_properties(c_abi PROPERTIES LABELS "abi")

add_executable(test_c_abi_merge core/abi/test_c_abi_merge.c)
set_target_properties(test_c_abi_merge PROPERTIES C_EXTENSIONS OFF)
app_enable_warnings(test_c_abi_merge)
if(NOT MSVC)
    target_compile_options(test_c_abi_merge PRIVATE -pedantic)
endif()
target_include_directories(test_c_abi_merge PRIVATE ${CMAKE_SOURCE_DIR}/core/include)
target_link_libraries(test_c_abi_merge PRIVATE ecuio-core)
add_test(NAME c_abi_merge COMMAND test_c_abi_merge)
set_tests_properties(c_abi_merge PROPERTIES LABELS "abi")

if(HAVNE_SHARED_CORE)
    add_executable(test_c_abi_shared ${C_ABI_SOURCES})
    set_target_properties(test_c_abi_shared PROPERTIES C_EXTENSIONS OFF)
    app_enable_warnings(test_c_abi_shared)
    if(NOT MSVC)
        target_compile_options(test_c_abi_shared PRIVATE -pedantic)
    endif()
    target_compile_definitions(test_c_abi_shared PRIVATE ECUIO_C_ABI_SHARED=1)
    target_include_directories(test_c_abi_shared PRIVATE ${CMAKE_SOURCE_DIR}/core/include)
    target_link_libraries(test_c_abi_shared PRIVATE ecuio)
    if(WIN32)
        app_copy_beside(test_c_abi_shared ecuio)
    endif()
    add_test(NAME c_abi_shared COMMAND test_c_abi_shared)
    set_tests_properties(c_abi_shared PROPERTIES LABELS "abi")

    add_executable(test_c_abi_merge_shared core/abi/test_c_abi_merge.c)
    set_target_properties(test_c_abi_merge_shared PROPERTIES C_EXTENSIONS OFF)
    app_enable_warnings(test_c_abi_merge_shared)
    if(NOT MSVC)
        target_compile_options(test_c_abi_merge_shared PRIVATE -pedantic)
    endif()
    target_include_directories(test_c_abi_merge_shared PRIVATE ${CMAKE_SOURCE_DIR}/core/include)
    target_link_libraries(test_c_abi_merge_shared PRIVATE ecuio)
    if(WIN32)
        app_copy_beside(test_c_abi_merge_shared ecuio)
    endif()
    add_test(NAME c_abi_merge_shared COMMAND test_c_abi_merge_shared)
    set_tests_properties(c_abi_merge_shared PROPERTIES LABELS "abi")

    if(MSVC)
        get_filename_component(_app_linker_dir "${CMAKE_LINKER}" DIRECTORY)
        find_program(APP_DUMPBIN dumpbin HINTS "${_app_linker_dir}" NO_DEFAULT_PATH)
        set(_app_exports_format dumpbin)
        set(_app_exports_tool "${APP_DUMPBIN}")
    elseif(APPLE)
        set(_app_exports_format macho)
        set(_app_exports_tool "${CMAKE_NM}")
    else()
        set(_app_exports_format elf)
        set(_app_exports_tool "${CMAKE_NM}")
    endif()
    if(NOT _app_exports_tool)
        message(FATAL_ERROR "HAVNE_SHARED_CORE: no ${_app_exports_format} tool to read the "
            "shared core's exports with (dumpbin beside link.exe, or CMAKE_NM)")
    endif()
    add_test(NAME ExportsTest.TheLibraryExportsTheDeclarations
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/exports_check.py exports
            $<TARGET_FILE:ecuio> ${_app_exports_format} ${_app_exports_tool}
            ${ECUIO_PUBLIC_HEADER_PATHS})
    add_test(NAME ExportsTest.EachAllocationHasItsRelease
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/exports_check.py releasers
            ${ECUIO_PUBLIC_HEADER_PATHS})
    set_tests_properties(ExportsTest.TheLibraryExportsTheDeclarations
        ExportsTest.EachAllocationHasItsRelease PROPERTIES LABELS "abi")
endif()

set(_app_python_pointer 0)
if(HAVNE_SHARED_CORE AND Python3_Interpreter_FOUND)
    execute_process(
        COMMAND ${Python3_EXECUTABLE} -c "import struct; print(struct.calcsize('P'))"
        OUTPUT_VARIABLE _app_python_pointer OUTPUT_STRIP_TRAILING_WHITESPACE
        RESULT_VARIABLE _app_python_rc)
    if(NOT _app_python_rc EQUAL 0)
        set(_app_python_pointer 0)
    endif()
endif()
if(_app_python_pointer EQUAL CMAKE_SIZEOF_VOID_P)
    if(WIN32 AND CMAKE_SIZEOF_VOID_P EQUAL 8)
        set(_app_surrogate_var ECUIO_SURROGATE_X64_EXE)
    else()
        set(_app_surrogate_var ECUIO_SURROGATE_EXE)
    endif()
    file(GLOB _app_python_tests CONFIGURE_DEPENDS
        ${CMAKE_SOURCE_DIR}/python/tests/test_*.py)
    foreach(_app_py IN LISTS _app_python_tests)
        get_filename_component(_app_name ${_app_py} NAME_WE)
        add_test(NAME PythonTest.${_app_name}
            COMMAND ${Python3_EXECUTABLE} -B ${CMAKE_SOURCE_DIR}/python/tests/run.py ${_app_py}
            WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}/python/tests)
        set(_app_env "HAVNE_LIBRARY=$<TARGET_FILE:ecuio>" "PYTHONDONTWRITEBYTECODE=1")
        if(_app_j2534)
            list(APPEND _app_env "HAVNE_FAKE_J2534_DLL=$<TARGET_FILE:fake_j2534>"
                 "${_app_surrogate_var}=$<TARGET_FILE:ecuio-j2534-surrogate>")
        endif()
        if(TARGET havne-cli)
            list(APPEND _app_env "HAVNE_CLI=$<TARGET_FILE:havne-cli>")
        endif()
        if(TARGET cli_unlock_fixture)
            list(APPEND _app_env "HAVNE_UNLOCK_FIXTURE=$<TARGET_FILE:cli_unlock_fixture>")
        endif()
        if(TARGET cli_dump_fixture)
            list(APPEND _app_env "HAVNE_DUMP_FIXTURE=$<TARGET_FILE:cli_dump_fixture>")
        endif()
        if(TARGET cli_write_fixture)
            list(APPEND _app_env "HAVNE_WRITE_FIXTURE=$<TARGET_FILE:cli_write_fixture>")
        endif()
        set_tests_properties(PythonTest.${_app_name} PROPERTIES
            ENVIRONMENT "${_app_env}" SKIP_RETURN_CODE 77 TIMEOUT 180 LABELS "python")
        if(_app_name MATCHES "^test_(vcan|did_scan|isotp_fuzz|operation_vcan)$")
            set_tests_properties(PythonTest.${_app_name} PROPERTIES
                RESOURCE_LOCK vcan0 LABELS "python;vcan")
        endif()
        if(_app_name STREQUAL "test_operation")
            set_tests_properties(PythonTest.${_app_name} PROPERTIES TIMEOUT 360)
        endif()
    endforeach()

    add_test(NAME ExampleTest.notebook
        COMMAND ${Python3_EXECUTABLE} -B ${CMAKE_CURRENT_SOURCE_DIR}/example_notebook.py)
    set_tests_properties(ExampleTest.notebook PROPERTIES
        ENVIRONMENT "HAVNE_LIBRARY=$<TARGET_FILE:ecuio>;PYTHONDONTWRITEBYTECODE=1"
        SKIP_RETURN_CODE 77 TIMEOUT 900 COST 38 LABELS "python")

    if(CMAKE_SIZEOF_VOID_P EQUAL 8 AND NOT "${CMAKE_C_FLAGS} ${CMAKE_CXX_FLAGS}" MATCHES "-fsanitize")
        set(_app_wheel_args --library $<TARGET_FILE:ecuio>)
        if(WIN32)
            list(APPEND _app_wheel_args
                --surrogate-x64 $<TARGET_FILE:ecuio-j2534-surrogate>
                --fake-dll $<TARGET_FILE:fake_j2534>)
            set(_app_wheel_x86 "${HAVNE_SURROGATE_SOURCE}")
            if(NOT _app_wheel_x86 AND EXISTS
                    "${CMAKE_SOURCE_DIR}/build-win32/surrogate/Release/ecuio-j2534-surrogate.exe")
                set(_app_wheel_x86 "${CMAKE_SOURCE_DIR}/build-win32/surrogate/Release/ecuio-j2534-surrogate.exe")
            endif()
            if(_app_wheel_x86)
                list(APPEND _app_wheel_args --surrogate-x86 ${_app_wheel_x86})
                get_filename_component(_app_wheel_win32 "${_app_wheel_x86}/../../.." ABSOLUTE)
                if(EXISTS "${_app_wheel_win32}/tests/Release/fake_j2534.dll")
                    list(APPEND _app_wheel_args --fake-dll-x86 "${_app_wheel_win32}/tests/Release/fake_j2534.dll")
                endif()
            endif()
        endif()
        if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT ANDROID)
            list(APPEND _app_wheel_args --surrogate $<TARGET_FILE:ecuio-j2534-surrogate>)
        endif()
        add_test(NAME WheelTest.Installed
            COMMAND ${Python3_EXECUTABLE} -B ${CMAKE_SOURCE_DIR}/tests/wheel_installed.py ${_app_wheel_args})
        set_tests_properties(WheelTest.Installed PROPERTIES
            SKIP_RETURN_CODE 77 TIMEOUT 300 LABELS "python")
        set(_app_wheel_registered 1)
    endif()
    list(LENGTH _app_python_tests _app_python_count)
endif()
if(NOT DEFINED _app_python_count)
    set(_app_python_count 0)
endif()
if(NOT DEFINED _app_wheel_registered)
    set(_app_wheel_registered 0)
endif()
set(_app_wheel_expected 0)
if(CMAKE_SIZEOF_VOID_P EQUAL 8 AND NOT "${CMAKE_C_FLAGS} ${CMAKE_CXX_FLAGS}" MATCHES "-fsanitize")
    set(_app_wheel_expected 1)
endif()
add_test(NAME RequiredTest.ThePythonTestsAreRegistered
    COMMAND ${CMAKE_COMMAND} -DPYTHON_TESTS=${_app_python_count}
            -DWHEEL=${_app_wheel_registered} -DWHEEL_EXPECTED=${_app_wheel_expected}
            -P ${CMAKE_CURRENT_SOURCE_DIR}/python_registered.cmake)
set_tests_properties(RequiredTest.ThePythonTestsAreRegistered PROPERTIES
    SKIP_REGULAR_EXPRESSION "skipped:" LABELS "python")

if(ECUIO_HAVE_SDT)
    find_program(APP_READELF readelf REQUIRED)
    set(_probe_binaries test_core)
    if(TARGET havne-cli)
        list(APPEND _probe_binaries havne-cli)
    endif()
    foreach(bin IN LISTS _probe_binaries)
        add_test(NAME ProbeNotesTest.${bin}
            COMMAND ${CMAKE_COMMAND} -DREADELF=${APP_READELF}
                    -DBINARY=$<TARGET_FILE:${bin}>
                    -P ${CMAKE_CURRENT_SOURCE_DIR}/probe_notes.cmake)
    endforeach()
endif()

if(NOT HAVNE_BUILD_CORE_ONLY)

    find_package(Qt6 6.12 COMPONENTS Core Gui Network REQUIRED)

    add_executable(test_bridge
        app/test_bridge.cpp
        app/test_bridge_session.cpp
        app/test_bridge_bluetooth.cpp
        app/test_bridge_frames.cpp
        app/test_bridge_frames_filter.cpp
        app/test_bridge_readonce.cpp
        app/test_bridge_obdb.cpp
        app/test_bridge_health.cpp
        app/test_bridge_replay.cpp
        app/test_bridge_replay_carryover.cpp
        app/test_bridge_replay_end.cpp
        app/test_bridge_room.cpp
        app/test_bridge_diagnostics.cpp
        app/test_bridge_module_codes.cpp
        app/test_bridge_triage.cpp
        app/test_bridge_signalfiles.cpp
        app/test_bridge_signalfiles_plugin.cpp
        app/test_bridge_signalfiles_picks.cpp
        app/test_bridge_live.cpp
        app/test_bridge_modules.cpp
        app/test_bridge_fake.cpp
        app/test_bridge_fake_pick.cpp
        app/test_bridge_fake_awake.cpp
        app/test_bridge_consent.cpp app/test_bridge_operation.cpp app/test_bridge_property.cpp
        app/test_bridge_property_driver.cpp
        app/test_bridge_declared.cpp
        app/test_bridge_signals.cpp
        app/test_bridge_signals_trace.cpp
        app/test_bridge_ticks.cpp
        app/test_bridge_together.cpp
        app/test_bridge_recorder.cpp
        app/test_bridge_recorder_armed.cpp
        app/test_bridge_conditions.cpp
        app/test_bridge_conditions_firing.cpp
        app/test_bridge_conditions_stale.cpp
        app/test_bridge_conditions_tones.cpp
        app/test_bridge_conditions_alloc.cpp
        app/test_recording_view.cpp
        app/test_recording_view_stretches.cpp
        app/test_recording_view_stats.cpp
        app/test_recording_view_open.cpp
        app/test_recording_view_passes.cpp
        app/test_recording_view_conditions.cpp
        app/test_recording_view_keys.cpp
        app/test_viewer_frames.cpp
        app/test_recording_import.cpp
        app/test_recording_import_map.cpp
        app/test_recording_export.cpp
        app/test_recording_export_estimate.cpp
        app/test_one_store.cpp
        app/test_one_store_update.cpp
        app/test_one_store_index.cpp
        app/test_one_store_wrap.cpp
        app/test_bridge_variantshape.cpp
        app/test_bridge_pluginpages.cpp
        app/test_bridge_gate.cpp
        app/test_store_migration.cpp
        app/test_store_migration_marks.cpp
        app/test_store_removal.cpp
        app/test_screengrab.cpp
        app/tsan_qt_edges.cpp
        ../app/recording/recordingview.cpp
        ../app/recording/recordingview_asks.cpp
        ../app/recording/recordingview_queries.cpp
        ../app/recording/recordingview_stretches.cpp
        ../app/recording/recordingview_conditions.cpp
        ../app/recording/recordingview_internal.h
        ../app/recording/recording_frameset.cpp
        ../app/recording/recording_pairs.cpp
        ../app/recording/recordingexport.cpp
        ../app/recording/recordingframes.cpp
        ../app/signals/exprcheck.cpp
        ../app/bluetooth/blepicker.cpp
        ../app/bluetooth/btconnect.cpp
        ../app/bluetooth/adapterrelay.cpp
        ../app/platform/windowtheme.cpp
        app/bridge_support.h
        app/old_state.h
        fakes/fake_bt_socket.h
        fakes/fake_theme.h
    )

    set_target_properties(test_bridge PROPERTIES AUTOMOC ON)
    app_enable_warnings(test_bridge)

    target_include_directories(test_bridge PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/../app
        ${CMAKE_SOURCE_DIR}/cli
        ${CMAKE_SOURCE_DIR}/core/src
    )

    target_link_libraries(test_bridge PRIVATE
        app_bridge
        ecuio-core
        Qt6::Core
        Qt6::Gui
        Qt6::Network
        GTest::gtest
    )
    if(WIN32)
        target_link_libraries(test_bridge PRIVATE dwmapi)
    endif()

    if(WIN32)
        add_custom_command(TARGET test_bridge POST_BUILD
            COMMAND ${CMAKE_COMMAND}
                    -E copy_if_different
                    $<TARGET_RUNTIME_DLLS:test_bridge>
                    $<TARGET_FILE_DIR:test_bridge>
            COMMAND_EXPAND_LISTS
            COMMENT "Copying Qt runtime DLLs to test_bridge output dir"
        )
    endif()

    gtest_discover_tests(test_bridge DISCOVERY_TIMEOUT 60 PROPERTIES ENVIRONMENT "${_app_source_env}" ${_app_fake_props} LABELS "qt")
    set_property(DIRECTORY APPEND PROPERTY TEST_INCLUDE_FILES
                 ${CMAKE_CURRENT_SOURCE_DIR}/bridge_processors.cmake)

    add_executable(bench_bridge
        bench/bench_bridge.cpp
    )
    set_target_properties(bench_bridge PROPERTIES AUTOMOC ON)
    app_enable_warnings(bench_bridge)
    target_include_directories(bench_bridge PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../app
                                                    ${CMAKE_SOURCE_DIR}/cli)
    target_link_libraries(bench_bridge PRIVATE app_bridge ecuio-core Qt6::Core)
    if(WIN32)
        add_custom_command(TARGET bench_bridge POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    $<TARGET_RUNTIME_DLLS:bench_bridge> $<TARGET_FILE_DIR:bench_bridge>
            COMMAND_EXPAND_LISTS
        )
    endif()

    get_filename_component(QT_BIN_DIR "${Qt6Core_DIR}/../../bin" REALPATH)

    find_package(Qt6 6.12 COMPONENTS QuickTest GuiPrivate REQUIRED)

    add_executable(test_qml app/test_qml.cpp)
    set_target_properties(test_qml PROPERTIES AUTOMOC ON
        QT_SKIP_DEFAULT_TESTCASE_DIRS ON)
    app_enable_warnings(test_qml)
    target_link_libraries(test_qml PRIVATE
        app_ui
        app_uiplugin
        Qt6::QuickTest Qt6::GuiPrivate
    )
    if(TARGET havne-cli)
        add_dependencies(test_qml havne-cli)
    endif()

    if(WIN32)
        set_target_properties(test_qml PROPERTIES
            RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/qmltest"
        )
        add_custom_command(TARGET test_qml POST_BUILD
            COMMAND Qt6::windeployqt
                    --no-compiler-runtime
                    --include-plugins qoffscreen
                    --qmldir ${CMAKE_SOURCE_DIR}/app/qml
                    --qmldir ${CMAKE_CURRENT_SOURCE_DIR}/qml
                    $<TARGET_FILE:test_qml>
            COMMENT "Deploying Qt runtime next to test_qml"
            VERBATIM
        )
    endif()

    set(_qml_test_env QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software
        "${_app_source_env}")
    if(WIN32)
        list(APPEND _qml_test_env "FAKE_J2534_DLL_PATH=$<TARGET_FILE:fake_j2534>")
    endif()
    if(TARGET havne-cli)
        list(APPEND _qml_test_env "HAVNE_CLI_PATH=$<TARGET_FILE:havne-cli>")
    endif()
    if(WIN32)
        file(TO_CMAKE_PATH "$ENV{SystemRoot}/Fonts" _qml_fonts)
        list(APPEND _qml_test_env "QT_QPA_FONTDIR=${_qml_fonts}")
    endif()
    set(_qml_cost_dashboard 8)
    set(_qml_cost_dashboard_pages 54)
    set(_qml_cost_dashboard_panel 19)
    set(_qml_cost_dashedit 55)
    set(_qml_cost_dashedit_gesture 62)
    set(_qml_cost_dashedit_undo 61)
    set(_qml_cost_phone 105)
    set(_qml_cost_driveview 28)
    set(_qml_cost_driveview_sheet 37)
    set(_qml_cost_recordings 4)
    set(_qml_cost_recordings_export 3)
    set(_qml_cost_recordings_layout 3)
    set(_qml_cost_recordings_cursors 4)
    set(_qml_cost_recordings_panes 3)
    set(_qml_cost_recordings_stretches 4)
    set(_qml_cost_recordings_compare 3)
    set(_qml_cost_recordings_baseline 3)
    set(_qml_cost_diagnostics 7)
    set(_qml_cost_alerts 7)
    set(_qml_cost_chartlayout_panes 1)
    set(_qml_cost_dashboardbook_files 1)
    set(_qml_cost_dashboardbook_writes 1)
    set(_qml_cost_documentpicker 3)
    set(_qml_cost_home 6)
    set(_qml_cost_kinds 4)
    set(_qml_cost_linkhealth 5)
    set(_qml_cost_liveview 14)
    set(_qml_cost_liveview_pause 13)
    set(_qml_cost_log 25)
    set(_qml_cost_recordings_keys 3)
    set(_qml_cost_settings 6)
    set(_qml_cost_settings_devices 9)
    set(_qml_cost_settings_listobdb 6)
    set(_qml_cost_settings_plugins 6)
    set(_qml_cost_settings_vehicle 10)
    set(_qml_cost_theme 6)
    set(_qml_cost_alertband 1)
    set(_qml_cost_components 5)
    set(_qml_cost_chartlayout 1)
    set(_qml_cost_dashboardbook 1)
    set(_qml_cost_driveplatform 1)
    set(_qml_cost_consent 1)
    set(_qml_cost_gauges 2)
    set(_qml_cost_settings_computed 2)
    set(_qml_cost_settings_own 8)
    set(_qml_cost_settings_store 4)
    set(_qml_cost_settings_unloadable 1)
    set(_qml_cost_settings_uri 4)
    set(_qml_cost_unlock 2)
    set(_qml_cost_storemove 1)
    set(_qml_cost_plaintext 1)
    set(_qml_cost_vehiclebook 2)
    set(_qml_timeout_phone 600)
    file(GLOB _qml_tests CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/qml/tst_*.qml)
    foreach(_qml_test IN LISTS _qml_tests)
        get_filename_component(_qml_name ${_qml_test} NAME_WE)
        string(REGEX REPLACE "^tst_" "" _qml_name ${_qml_name})
        add_test(NAME QmlTest.${_qml_name} COMMAND test_qml -input ${_qml_test})
        set_tests_properties(QmlTest.${_qml_name} PROPERTIES
            ENVIRONMENT "${_qml_test_env}"
            TIMEOUT 180
            PROCESSORS 2
            LABELS "qt"
        )
        if(DEFINED _qml_timeout_${_qml_name})
            set_tests_properties(QmlTest.${_qml_name} PROPERTIES
                TIMEOUT ${_qml_timeout_${_qml_name}})
        endif()
        if(DEFINED _qml_cost_${_qml_name})
            set_tests_properties(QmlTest.${_qml_name} PROPERTIES
                COST ${_qml_cost_${_qml_name}})
        endif()
    endforeach()
    add_test(NAME QmlTest.recordings_comma_locale
             COMMAND test_qml -input ${CMAKE_CURRENT_SOURCE_DIR}/qml/tst_recordings.qml)
    set_tests_properties(QmlTest.recordings_comma_locale PROPERTIES
        ENVIRONMENT "${_qml_test_env};HAVNE_TEST_LOCALE=de_DE"
        TIMEOUT 180
        PROCESSORS 2
        LABELS "qt"
    )
endif()

set(J2534_TEST_TIMEOUT_SECONDS 30)

function(app_deploy_surrogate target)
    if(TARGET ecuio-j2534-surrogate)
        app_copy_beside(${target} ecuio-j2534-surrogate)
    endif()
endfunction()

if(WIN32)
    add_executable(test_j2534_discovery
        core/transports/test_j2534_discovery.cpp
    )
    target_link_libraries(test_j2534_discovery PRIVATE
        ecuio-core
        GTest::gtest_main
    )
    set_target_properties(test_j2534_discovery PROPERTIES
        VS_DEBUGGER_WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
    )
    target_include_directories(test_j2534_discovery PRIVATE ${CMAKE_SOURCE_DIR}/core/src)
    app_enable_warnings(test_j2534_discovery)
    gtest_discover_tests(test_j2534_discovery DISCOVERY_TIMEOUT 60
        PROPERTIES TIMEOUT ${J2534_TEST_TIMEOUT_SECONDS}
    )
endif()

if(_app_j2534)
    add_library(fake_j2534 SHARED
        fakes/fake_j2534.cpp
        fakes/fake_j2534_read.cpp
        fakes/fake_j2534_write.cpp
        fakes/fake_j2534_ioctl.cpp
        $<$<BOOL:${WIN32}>:fakes/fake_j2534.def>
    )

    target_compile_definitions(fake_j2534 PRIVATE
        TEST_HOOKS_ENABLED
    )

    target_include_directories(fake_j2534 PRIVATE
        ${CMAKE_SOURCE_DIR}/core/include
        ${CMAKE_SOURCE_DIR}/core/src
    )

    set_target_properties(fake_j2534 PROPERTIES
        PREFIX ""
        OUTPUT_NAME "fake_j2534"
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>"
    )
    app_enable_warnings(fake_j2534)
    if(NOT WIN32)
        find_package(Threads REQUIRED)
        target_link_libraries(fake_j2534 PRIVATE Threads::Threads rt)
    endif()
endif()

if(WIN32)
    add_library(fake_j2534_legacy SHARED
        fakes/fake_j2534.cpp
        fakes/fake_j2534_read.cpp
        fakes/fake_j2534_write.cpp
        fakes/fake_j2534_ioctl.cpp
        fakes/fake_j2534_legacy.def
    )

    target_compile_definitions(fake_j2534_legacy PRIVATE
        TEST_HOOKS_ENABLED
    )

    target_include_directories(fake_j2534_legacy PRIVATE
        ${CMAKE_SOURCE_DIR}/core/include
        ${CMAKE_SOURCE_DIR}/core/src
    )

    set_target_properties(fake_j2534_legacy PROPERTIES
        PREFIX ""
        OUTPUT_NAME "fake_j2534_legacy"
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>"
    )
    app_enable_warnings(fake_j2534_legacy)
endif()

if(WIN32 AND NOT HAVNE_BUILD_CORE_ONLY)
    add_dependencies(test_bridge fake_j2534)
    app_deploy_surrogate(test_bridge)
    add_dependencies(test_qml fake_j2534)
    app_deploy_surrogate(test_qml)
endif()

if(WIN32)
    add_executable(test_j2534_load
        core/transports/test_j2534_load.cpp
    )
    target_link_libraries(test_j2534_load PRIVATE
        ecuio-core
        GTest::gtest_main
    )
    add_dependencies(test_j2534_load fake_j2534)
    app_deploy_surrogate(test_j2534_load)
    app_enable_warnings(test_j2534_load)
    gtest_discover_tests(test_j2534_load DISCOVERY_TIMEOUT 60
        PROPERTIES ENVIRONMENT "${_app_source_env}" ${_app_fake_props} TIMEOUT ${J2534_TEST_TIMEOUT_SECONDS}
    )
endif()

if(_app_j2534)
    add_executable(test_j2534_stream
        core/transports/test_j2534_stream.cpp
        core/transports/test_j2534_stream_requests.cpp
        core/transports/test_j2534_stream_rotation.cpp
        core/transports/test_j2534_stream_probe.cpp
        core/transports/test_j2534_start_probe.cpp
        core/transports/test_j2534_stream_session.cpp
        core/transports/test_j2534_module_codes.cpp
        core/transports/test_j2534_stream_clear.cpp
        core/transports/test_j2534_stream_stamps.cpp
        core/transports/test_j2534_stream_focus.cpp
        core/transports/test_j2534_stream_condition.cpp
        core/transports/test_j2534_clock.cpp
        core/transports/test_j2534_pack.cpp
    )
    target_include_directories(test_j2534_stream PRIVATE
        ${CMAKE_SOURCE_DIR}/core/src
    )
    target_link_libraries(test_j2534_stream PRIVATE
        ecuio-core
        GTest::gtest_main
    )
    add_dependencies(test_j2534_stream fake_j2534)
    app_deploy_surrogate(test_j2534_stream)
    app_enable_warnings(test_j2534_stream)
    gtest_discover_tests(test_j2534_stream DISCOVERY_TIMEOUT 60
        PROPERTIES ENVIRONMENT "${_app_source_env}" ${_app_fake_props} TIMEOUT ${J2534_TEST_TIMEOUT_SECONDS}
    )
endif()

if(_app_j2534)
    add_executable(test_j2534_surrogate
        core/transports/test_j2534_surrogate.cpp
        core/transports/test_j2534_surrogate_open.cpp
        core/transports/test_j2534_surrogate_wedged.cpp
        core/transports/test_j2534_surrogate_reads.cpp
    )
    target_link_libraries(test_j2534_surrogate PRIVATE
        ecuio-core
        GTest::gtest_main
    )
    add_dependencies(test_j2534_surrogate fake_j2534)
    app_deploy_surrogate(test_j2534_surrogate)

    app_enable_warnings(test_j2534_surrogate)
    gtest_discover_tests(test_j2534_surrogate DISCOVERY_TIMEOUT 60
        PROPERTIES ENVIRONMENT "${_app_source_env}" ${_app_fake_props} TIMEOUT ${J2534_TEST_TIMEOUT_SECONDS} RUN_SERIAL TRUE
    )
endif()

if(_app_j2534)
    add_executable(test_j2534_health
        core/transports/test_j2534_health.cpp
        core/transports/test_j2534_health_vx.cpp
        core/transports/test_j2534_health_replies.cpp
        core/transports/test_j2534_health_overflow.cpp
        core/transports/test_j2534_hold_bus.cpp
        core/transports/test_j2534_talk.cpp
        core/transports/test_j2534_car.cpp
        core/transports/test_j2534_conversation.cpp
        core/transports/test_j2534_operation.cpp
        core/transports/test_j2534_modules.cpp
    )
    target_link_libraries(test_j2534_health PRIVATE
        ecuio-core
        GTest::gtest_main
    )
    target_include_directories(test_j2534_health PRIVATE
        ${CMAKE_SOURCE_DIR}/core/src
    )
    add_dependencies(test_j2534_health fake_j2534)
    app_deploy_surrogate(test_j2534_health)
    app_enable_warnings(test_j2534_health)
    gtest_discover_tests(test_j2534_health DISCOVERY_TIMEOUT 60
        PROPERTIES ENVIRONMENT "${_app_source_env}" ${_app_fake_props} TIMEOUT ${J2534_TEST_TIMEOUT_SECONDS}
    )
endif()

if(WIN32)
    add_executable(test_j2534_connect
        core/transports/test_j2534_connect.cpp
    )
    target_link_libraries(test_j2534_connect PRIVATE
        ecuio-core
        GTest::gtest_main
    )
    target_include_directories(test_j2534_connect PRIVATE
        ${CMAKE_SOURCE_DIR}/core/src
    )
    add_dependencies(test_j2534_connect fake_j2534)
    add_dependencies(test_j2534_connect fake_j2534_legacy)
    app_deploy_surrogate(test_j2534_connect)
    app_enable_warnings(test_j2534_connect)
    gtest_discover_tests(test_j2534_connect DISCOVERY_TIMEOUT 60
        PROPERTIES ENVIRONMENT "${_app_source_env}" ${_app_fake_props} TIMEOUT ${J2534_TEST_TIMEOUT_SECONDS}
    )
    set_property(DIRECTORY APPEND PROPERTY TEST_INCLUDE_FILES
                 ${CMAKE_CURRENT_SOURCE_DIR}/j2534_timeouts.cmake)
endif()

if(WIN32)
    add_executable(test_j2534_routing
        core/transports/test_j2534_routing.cpp
        core/transports/test_j2534_pipe.cpp
    )
    target_include_directories(test_j2534_routing PRIVATE ${CMAKE_SOURCE_DIR}/core/src)
    target_link_libraries(test_j2534_routing PRIVATE
        ecuio-core
        GTest::gtest_main
    )
    add_dependencies(test_j2534_routing fake_j2534)
    app_deploy_surrogate(test_j2534_routing)
    app_enable_warnings(test_j2534_routing)
    gtest_discover_tests(test_j2534_routing DISCOVERY_TIMEOUT 60
        PROPERTIES ENVIRONMENT "${_app_source_env}" ${_app_fake_props} TIMEOUT ${J2534_TEST_TIMEOUT_SECONDS}
    )
endif()

find_package(Threads REQUIRED)
add_executable(test_pacing core/test_pacing.cpp core/test_pacing_quiet.cpp
                           core/test_pacing_session.cpp core/test_pacing_stall.cpp
                           core/test_pacing_t6.cpp)
target_include_directories(test_pacing PRIVATE ${CMAKE_SOURCE_DIR}/core/src
    ${CMAKE_SOURCE_DIR}/cli)
target_link_libraries(test_pacing PRIVATE ecuio-core GTest::gtest_main)
app_enable_warnings(test_pacing)
gtest_discover_tests(test_pacing DISCOVERY_TIMEOUT 60 PROPERTIES TIMEOUT 60)
add_executable(bench_pacing bench/bench_pacing.cpp)
target_include_directories(bench_pacing PRIVATE ${CMAKE_SOURCE_DIR}/core/src
    ${CMAKE_SOURCE_DIR}/cli)
target_link_libraries(bench_pacing PRIVATE ecuio-core)
app_enable_warnings(bench_pacing)

add_executable(bench_timing bench/bench_timing.cpp)
target_link_libraries(bench_timing PRIVATE ecuio-core Threads::Threads)
target_include_directories(bench_timing PRIVATE ${CMAKE_SOURCE_DIR}/core/src)
app_enable_warnings(bench_timing)
if(WIN32)
    add_dependencies(bench_timing fake_j2534)
    app_deploy_surrogate(bench_timing)
    target_link_libraries(bench_timing PRIVATE winmm)
endif()

get_property(_app_test_targets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
set(_app_optimized "")
foreach(_t IN LISTS _app_test_targets)
    get_target_property(_type ${_t} TYPE)
    if(_type STREQUAL "UTILITY" OR _type STREQUAL "INTERFACE_LIBRARY")
        continue()
    endif()
    get_target_property(_srcs ${_t} SOURCES)
    foreach(_s IN LISTS _srcs)
        if(_s MATCHES "^\\$<" OR NOT _s MATCHES "\\.(c|cc|cpp|cxx)$")
            continue()
        endif()
        get_filename_component(_abs "${_s}" ABSOLUTE BASE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
        string(FIND "${_abs}" "${CMAKE_CURRENT_SOURCE_DIR}/" _at)
        if(NOT _at EQUAL 0 OR _t MATCHES "^bench_")
            list(APPEND _app_optimized "${_abs}")
        endif()
    endforeach()
endforeach()
list(REMOVE_DUPLICATES _app_optimized)
if(_app_optimized AND _app_test_opt)
    set_source_files_properties(${_app_optimized} PROPERTIES COMPILE_OPTIONS "${_app_test_opt}")
endif()
