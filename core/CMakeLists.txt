# core/CMakeLists.txt
add_library(ecuio-core STATIC
    src/core.cpp
    src/core_awake.cpp
    src/core_detail.cpp
    src/core_did_read.cpp
    src/core_getters.cpp
    src/core_monitors.cpp
    src/core_raw.cpp
    src/core_dispatch.cpp
    src/core_pick.cpp
    src/session_focus.cpp
    src/session_listeners.cpp
    src/uri_profile.cpp
    src/signal/frame_decoder.cpp
    src/refused_signals.cpp
    src/dtc_titles.cpp
    src/export.cpp
    src/export_csv.cpp
    src/export_events.cpp
    src/export_folder.cpp
    src/export_pcapng.cpp
    src/export_wide.cpp
    src/health.cpp
    src/health_build.cpp
    src/health_write.cpp
    src/host_awake.cpp
    src/host_end_hold.cpp
    src/host_power.cpp
    src/host_clock.cpp
    src/frames_read.cpp
    src/import.cpp
    src/json.cpp
    src/obdb_import.cpp
    src/request/request_engine_declared.cpp
    src/request/request_engine_diag.cpp
    src/request/request_engine_ident.cpp
    src/request/request_engine_modules.cpp
    src/request/request_engine_pack.cpp
    src/request/request_engine_scan.cpp
    src/request/request_engine_table.cpp
    src/request/request_engine_walk.cpp
    src/profile_registry.cpp
    src/queue.cpp
    src/request/request_engine_focus.cpp
    src/request/request_engine_quiet.cpp
    src/request/request_engine_reply.cpp
    src/request/request_engine_rotation.cpp
    src/request/request_engine_send.cpp
    src/request/request_engine_services.cpp
    src/request/request_engine_session.cpp
    src/request/request_engine_state.cpp
    src/recording/recorder.cpp
    src/recording/recorder_armed.cpp
    src/recording/recorder_attach.cpp
    src/recording/recorder_control.cpp
    src/recording/recorder_text.cpp
    src/recording/recorder_writer.cpp
    src/recording/recording_check.cpp
    src/recording/recording_reader.cpp
    src/recording/recording_evaluate.cpp
    src/recording/recording_reader_events.cpp
    src/recording/recording_reader_source.cpp
    src/recording/recording_reader_rows.cpp
    src/recording/recording_reader_stats.cpp
    src/recording/recording_reader_search.cpp
    src/scrub.cpp
    src/scrub_frames.cpp
    src/sha256.cpp
    src/transports/mock_transport.cpp
    src/transports/replay_transport.cpp
    src/transports/j2534_loader.cpp
    src/transports/j2534_transport.cpp
    src/transports/j2534_worker.cpp
    src/transports/elm327_transport.cpp
    src/transports/elm327_exchange.cpp
    src/transports/elm327_worker.cpp
    src/transports/elm327_setup.cpp
    src/transports/elm327_listen.cpp
    src/transports/elm327_close.cpp
    src/transports/elm327_port.cpp
    src/transports/elm327_tcp.cpp
    src/transports/elm327_stream.cpp
    src/transports/dvi_setup.cpp
    src/transports/dvi_transport.cpp
    src/transports/dvi_worker.cpp
    src/transports/elm327_log.cpp
    src/serial_ports.cpp
    src/sim/sim.cpp
    src/sim/sim_build.cpp
    src/sim/sim_bus.cpp
    src/transports/socketcan_interfaces.cpp
    src/transports/socketcan_request.cpp
    src/transports/socketcan_transport.cpp
    src/signal/signals.cpp
    src/signal/signal_file.cpp
    src/signal/signal_file_parts.cpp
    src/signal/signal_file_rules.cpp
    src/signal/signal_file_source.cpp
    src/signal/signal_file_format3.cpp
    src/signal/signal_file_merged.cpp
    src/signal/signal_file_merge.cpp
    src/signal/signal_file_merge_notes.cpp
    src/signal/signal_file_merge_signals.cpp
    src/signal/signal_file_readers.cpp
    src/signal/signal_expr.cpp
    src/signal/signal_chain.cpp
    src/signal/signal_file_expr.cpp
    src/signal/signal_keys.cpp
    src/signal/signal_set_module.cpp
    src/recording/recording_keys.cpp
    src/condition_file.cpp
    src/condition_eval.cpp
    src/core_checks.cpp
    src/live_check.cpp
    src/plugin/plugin.cpp
    src/plugin/plugin_manifest.cpp
    src/plugin/plugin_format4.cpp
    src/plugin/plugin_kline.cpp
    src/plugin/plugin_operation_closing.cpp
    src/plugin/plugin_operations.cpp
    src/plugin/plugin_flash_pick.cpp
    src/plugin/plugin_operation_getters.cpp
    src/plugin/plugin_memory.cpp
    src/plugin/plugin_conversation.cpp
    src/plugin/plugin_expected.cpp
    src/plugin/plugin_fingerprint.cpp
    src/plugin/plugin_publisher.cpp
    src/plugin/plugin_merge.cpp
    src/plugin/plugin_pages.cpp
    src/plugin/plugin_pack.cpp
    src/plugin/plugin_wrap.cpp
    src/security_store.cpp
    src/store_file.cpp
    src/consent_store.cpp
    src/consent_store_api.cpp
    src/consent_lines.cpp
    src/unlock_line.cpp
    src/dump_export.cpp
    src/dump_file.cpp
    src/dump_record.cpp
    src/operation/operation_sink.cpp
    src/operation/operation_journal.cpp
    src/core_operation.cpp
    src/core_operation_flash.cpp
    src/core_operation_closed.cpp
    src/core_operation_codes.cpp
    src/operation/operation_identity.cpp
    src/operation/operation_pick.cpp
    src/operation/operation_restore.cpp
    src/core_recovery.cpp
    src/core_expected.cpp
    src/journal_list.cpp
    src/core_consent.cpp
    src/security_store_owner.cpp
    src/conversation.cpp
    src/conversation_registry.cpp
    src/conversation_bind.cpp
    src/core_conversation.cpp
    src/signal/signal_sets.cpp
    src/obd2_signal_sets.cpp
    src/uds_generic.cpp
    src/vin.cpp
    src/wasm_sandbox.cpp
    src/transports/j2534_surrogate_client.cpp
    src/transports/j2534_surrogate_io.cpp
    src/transports/j2534_surrogate_ops.cpp
    src/transports/j2534_surrogate_pipe.cpp
)

# WAMR's objects join the archive (third_party/wamr.cmake), so core stays
# one library to link and install. Only a source that embeds it includes
# its header.
app_wamr_objects(ecuio-wamr)
target_sources(ecuio-core PRIVATE $<TARGET_OBJECTS:ecuio-wamr>)
target_include_directories(ecuio-core PRIVATE ${WAMR_INCLUDE_DIR})
target_compile_definitions(ecuio-core PRIVATE ${WAMR_EMBED_DEFINITIONS})
if(ECUIO_TEST_SEAMS)
    target_sources(ecuio-core PRIVATE src/talk_seam.cpp)
    target_compile_definitions(ecuio-core PUBLIC ECUIO_TEST_SEAMS=1)
endif()
# WAMR's Android port writes through the system log
if(ANDROID)
    target_link_libraries(ecuio-core PRIVATE log)
endif()

# trap: scripts/api_check.py and scripts/source_rules.py read this list, one header a line
set(ECUIO_PUBLIC_HEADERS
    include/ecuio/conditions.h
    include/ecuio/core.h
    include/ecuio/dump.h
    include/ecuio/j2534.h
    include/ecuio/obdb.h
    include/ecuio/operation.h
    include/ecuio/plugin.h
    include/ecuio/profile.h
    include/ecuio/queue.h
    include/ecuio/recording.h
    include/ecuio/serial.h
    include/ecuio/signal_sets.h
    include/ecuio/signals.h
    include/ecuio/sim.h
    include/ecuio/socketcan.h
    include/ecuio/stream.h
    include/ecuio/vin.h
)

target_include_directories(ecuio-core
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<BUILD_INTERFACE:${CMAKE_BINARY_DIR}/generated>   # generated version.h
        $<INSTALL_INTERFACE:include>
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
)

app_enable_warnings(ecuio-core)
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang" AND NOT MSVC)
    target_compile_options(ecuio-core PRIVATE -Wthread-safety)
endif()

# The workers are std::threads; a program linking the archive needs the
# thread library too (glibc before 2.34 kept it apart from libc)
find_package(Threads REQUIRED)
target_link_libraries(ecuio-core PRIVATE Threads::Threads)

# bcrypt: BCryptGenRandom names the surrogate's pipe; ws2_32: a WiFi
# adapter's socket (elm327_tcp.cpp). A static library's private link
# still reaches whatever links core.
if(WIN32)
    target_link_libraries(ecuio-core PRIVATE bcrypt ws2_32)
    # Windows only: elsewhere it compiles to nothing, which Apple's ranlib
    # reports. Added before ecuio-core-mt reads the sources (below).
    target_sources(ecuio-core PRIVATE src/transports/j2534_surrogate_log.cpp)
endif()

# The host held awake (core/src/host_awake*.cpp, ADR-0033 "the
# host kept awake while a session reads"): Linux loads libsystemd at run
# time (dlopen), so it needs only the dl library; macOS its power
# assertions. Neither is Qt.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT ANDROID)
    target_sources(ecuio-core PRIVATE src/host_awake_linux.cpp
                                      src/transports/j2534_surrogate_posix.cpp)
    target_link_libraries(ecuio-core PRIVATE ${CMAKE_DL_LIBS})
elseif(APPLE AND NOT IOS)
    target_link_libraries(ecuio-core PRIVATE "-framework IOKit" "-framework CoreFoundation")
endif()

# USDT probes (ADR-0034, core/src/probes.h): systemtap's header-only
# <sys/sdt.h> (systemtap-sdt-dev), on Linux but not Android, whose NDK
# has none. Without it the probes compile to nothing. ECUIO_HAVE_SDT is
# a cache variable, so tests/ sees it too (ProbeNotesTest).
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT ANDROID)
    include(CheckIncludeFileCXX)
    check_include_file_cxx(sys/sdt.h ECUIO_HAVE_SDT)
    if(ECUIO_HAVE_SDT)
        target_compile_definitions(ecuio-core PRIVATE ECUIO_HAVE_SDT=1)
    else()
        message(STATUS "No <sys/sdt.h> (systemtap-sdt-dev): core builds without its USDT probes")
    endif()
endif()

# The shared core (HAVNE_SHARED_CORE, the root CMakeLists.txt; ADR-0053):
# libecuio.so, libecuio.dylib or
# ecuio.dll, the archive linked whole (on MSVC, core's sources compiled
# again with the C runtime linked in, below), exporting the list
# scripts/ecuio_exports.py makes from ECUIO_PUBLIC_HEADERS at build time
# (generated/ecuio/: .def for link.exe, a version script for GNU ld, an
# exported symbols list for Apple's ld), so it lets out every declared
# function and nothing else; ExportsTest holds it to that. Whole, so it
# carries every object the archive has, as a program linking the archive
# gets the ones it calls. The soname follows CHANGELOG.md's promise:
# before 1.0 a minor version may break the ABI, so 0.x names its minor
# (libecuio.so.0.6, compatibility_version 0.6) and 1.0 on its major
# (libecuio.so.1). Windows names no version: the DLL is loaded by path.
if(HAVNE_SHARED_CORE)
    find_package(Python3 COMPONENTS Interpreter QUIET)
    if(NOT Python3_Interpreter_FOUND)
        message(FATAL_ERROR
            "HAVNE_SHARED_CORE=ON needs Python 3 to make the shared core's "
            "export list from the public headers: install it, point "
            "Python3_EXECUTABLE at it, or configure with -DHAVNE_SHARED_CORE=OFF.")
    endif()
    set(_ecuio_gen ${CMAKE_BINARY_DIR}/generated/ecuio)
    set(_ecuio_lists ${_ecuio_gen}/ecuio.exports ${_ecuio_gen}/ecuio.def
        ${_ecuio_gen}/ecuio.map ${_ecuio_gen}/ecuio.exp)
    list(TRANSFORM ECUIO_PUBLIC_HEADERS PREPEND ${CMAKE_CURRENT_SOURCE_DIR}/
        OUTPUT_VARIABLE _ecuio_headers)
    add_custom_command(OUTPUT ${_ecuio_lists}
        COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/scripts/ecuio_exports.py
            ${_ecuio_gen} ${_ecuio_headers}
        DEPENDS ${PROJECT_SOURCE_DIR}/scripts/ecuio_exports.py
            ${PROJECT_SOURCE_DIR}/scripts/api_check.py ${_ecuio_headers}
        COMMENT "The shared core's export list, from the public headers"
        VERBATIM)
    # A cache variable, so tests/ finds the headers
    set(ECUIO_PUBLIC_HEADER_PATHS "${_ecuio_headers}" CACHE INTERNAL "")

    # src/shared_core.cpp is empty: a library needs a source of its own
    add_library(ecuio SHARED src/shared_core.cpp ${_ecuio_gen}/ecuio.exports)
    set_source_files_properties(${_ecuio_gen}/ecuio.exports PROPERTIES HEADER_FILE_ONLY ON)
    # The archive's objects (linked whole below), except on MSVC, whose
    # library takes core's sources compiled /MT instead
    if(NOT MSVC)
        target_link_libraries(ecuio PRIVATE ecuio-core)
    endif()
    target_include_directories(ecuio INTERFACE
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<BUILD_INTERFACE:${CMAKE_BINARY_DIR}/generated>)
    app_enable_warnings(ecuio)
    if(Havne_VERSION_MAJOR EQUAL 0)
        set(_ecuio_soversion ${Havne_VERSION_MAJOR}.${Havne_VERSION_MINOR})
    else()
        set(_ecuio_soversion ${Havne_VERSION_MAJOR})
    endif()
    # Mach-O: compatibility_version is SOVERSION's, current_version VERSION's
    set_target_properties(ecuio PROPERTIES
        OUTPUT_NAME ecuio
        VERSION ${Havne_VERSION}
        SOVERSION ${_ecuio_soversion})
    if(MSVC)
        # The C runtime linked in (/MT), as the surrogates do (ADR-0053):
        # a program loading ecuio.dll may
        # already hold an older msvcp140.dll, which Windows would hand
        # this library too, and a DLL built with a newer STL can crash
        # against an older one (std::mutex, VS 2022 17.10 and
        # msvcp140.dll before 14.40). So core's sources compile once more
        # here, /MT, beside the archive's /MD for the app; the separate
        # heap is safe, since every allocation has its release in core
        # (ExportsTest.EachAllocationHasItsRelease).
        get_target_property(_ecuio_core_sources ecuio-core SOURCES)
        # WAMR's objects are /MD there; this library takes /MT ones
        list(FILTER _ecuio_core_sources EXCLUDE REGEX "TARGET_OBJECTS")
        app_wamr_objects(ecuio-wamr-mt STATIC_RUNTIME)
        add_library(ecuio-core-mt OBJECT ${_ecuio_core_sources})
        target_include_directories(ecuio-core-mt PRIVATE
            $<TARGET_PROPERTY:ecuio-core,INCLUDE_DIRECTORIES>)
        target_compile_definitions(ecuio-core-mt PRIVATE
            $<TARGET_PROPERTY:ecuio-core,COMPILE_DEFINITIONS>)
        app_enable_warnings(ecuio-core-mt)
        set_target_properties(ecuio-core-mt ecuio PROPERTIES
            MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
        target_sources(ecuio PRIVATE ${_ecuio_gen}/ecuio.def $<TARGET_OBJECTS:ecuio-core-mt>
            $<TARGET_OBJECTS:ecuio-wamr-mt>)
        target_link_libraries(ecuio PRIVATE bcrypt ws2_32)
    elseif(APPLE)
        set_source_files_properties(${_ecuio_gen}/ecuio.exp PROPERTIES HEADER_FILE_ONLY ON)
        target_sources(ecuio PRIVATE ${_ecuio_gen}/ecuio.exp)
        target_link_options(ecuio PRIVATE
            "LINKER:-force_load,$<TARGET_FILE:ecuio-core>"
            "LINKER:-exported_symbols_list,${_ecuio_gen}/ecuio.exp")
        set_target_properties(ecuio PROPERTIES LINK_DEPENDS ${_ecuio_gen}/ecuio.exp)
    else()
        set_source_files_properties(${_ecuio_gen}/ecuio.map PROPERTIES HEADER_FILE_ONLY ON)
        target_sources(ecuio PRIVATE ${_ecuio_gen}/ecuio.map)
        target_link_options(ecuio PRIVATE
            "LINKER:--whole-archive,$<TARGET_FILE:ecuio-core>,--no-whole-archive"
            "LINKER:--version-script=${_ecuio_gen}/ecuio.map")
        set_target_properties(ecuio PROPERTIES LINK_DEPENDS ${_ecuio_gen}/ecuio.map)
    endif()
    # A shared object's code must be position independent, the archive's
    # objects included (Windows' DLLs relocate without it)
    if(NOT WIN32)
        set_target_properties(ecuio-core PROPERTIES POSITION_INDEPENDENT_CODE ON)
    endif()
endif()

# Critical invariant: core never links Qt (ADR-0001). The check lives at
# the end of the root CMakeLists.txt, after every subdirectory has
# configured; the CI core-and-tests job also builds core with no Qt at all.

# The core package (ADR-0035): the archive, the public headers, a
# CMake package (find_package(ecuio) gives ecuio::core) and a pkg-config
# file, laid out by `cmake --install` for packaging/linux/
# make-core-packages.sh. Every path is relative to the prefix, so the
# tarball works wherever it's unpacked. The internal headers stay out.
if(NOT ANDROID AND NOT IOS)
    include(CMakePackageConfigHelpers)
    set_target_properties(ecuio-core PROPERTIES EXPORT_NAME core)
    install(TARGETS ecuio-core EXPORT ecuio ARCHIVE DESTINATION lib)
    install(FILES ${ECUIO_PUBLIC_HEADERS}
            ${CMAKE_BINARY_DIR}/generated/ecuio/version.h
        DESTINATION include/ecuio)
    install(EXPORT ecuio NAMESPACE ecuio:: FILE ecuioTargets.cmake
        DESTINATION lib/cmake/ecuio)
    configure_package_config_file(ecuioConfig.cmake.in
        ${CMAKE_CURRENT_BINARY_DIR}/ecuioConfig.cmake
        INSTALL_DESTINATION lib/cmake/ecuio)
    # Before 1.0 a minor version may break the ABI (CHANGELOG.md)
    write_basic_package_version_file(
        ${CMAKE_CURRENT_BINARY_DIR}/ecuioConfigVersion.cmake
        VERSION ${Havne_VERSION} COMPATIBILITY SameMinorVersion)
    install(FILES
            ${CMAKE_CURRENT_BINARY_DIR}/ecuioConfig.cmake
            ${CMAKE_CURRENT_BINARY_DIR}/ecuioConfigVersion.cmake
        DESTINATION lib/cmake/ecuio)
    configure_file(ecuio.pc.in ${CMAKE_CURRENT_BINARY_DIR}/ecuio.pc @ONLY)
    install(FILES ${CMAKE_CURRENT_BINARY_DIR}/ecuio.pc DESTINATION lib/pkgconfig)
    install(FILES ${PROJECT_SOURCE_DIR}/LICENSE
        DESTINATION share/doc/havne-core RENAME copyright)
    # The data core carries from others (ADR-0043, ADR-0044): the trouble
    # codes' titles under their MIT notice, vPIC's makes
    install(FILES ${CMAKE_CURRENT_SOURCE_DIR}/THIRD_PARTY_NOTICES.txt
        DESTINATION share/doc/havne-core RENAME THIRD_PARTY_NOTICES)
endif()
