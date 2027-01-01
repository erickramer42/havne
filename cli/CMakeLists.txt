# cli/CMakeLists.txt
# havne-cli (ADR-0031): core's public headers and nothing else, so it
# builds in the core-only tree and the Qt-free CI jobs test it.
add_executable(havne-cli
    main.cpp
    usage.cpp
    common.cpp
    session_lines.cpp
    label_lines.cpp
    session_module.cpp
    profile_source.cpp
    together.cpp
    stream/cmd_stream.cpp
    log/cmd_log.cpp
    view/cmd_view.cpp
    view/cmd_view_read.cpp
    view/cmd_view_args.cpp
    cmd_info.cpp
    plugins/cmd_plugins.cpp
    plugins/cmd_plugins_new.cpp
    plugins/cmd_plugins_together.cpp
    cmd_consent.cpp
    operation/cmd_dump.cpp
    operation/cmd_dumps.cpp
    operation/operation_run.cpp
    operation/cmd_write_args.cpp
    operation/cmd_write.cpp
    cmd_unlock.cpp
    signals/cmd_signals.cpp
    check/cmd_check.cpp
    transfer/cmd_transfer.cpp
    cmd_health.cpp
    sim/cmd_sim.cpp
    cmd_play.cpp
    clear/cmd_small.cpp
    cmd_enhanced_codes.cpp cmd_dids.cpp cmd_monitors.cpp cmd_triage.cpp)

find_package(Threads REQUIRED)
target_link_libraries(havne-cli PRIVATE ecuio-core Threads::Threads)
target_include_directories(havne-cli PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
app_enable_warnings(havne-cli)
# layout check's reader recurses once a level, to 1024: Windows' 1 MB main
# stack holds about 1300 in a Debug build, so take Linux's and macOS's 8 MB
if(MSVC)
    target_link_options(havne-cli PRIVATE /STACK:8388608)
endif()
app_add_version_resource(havne-cli havne-cli "Havne command-line client")
install(TARGETS havne-cli RUNTIME DESTINATION bin)   # the core package (ADR-0035)

# So the build tree's havne-cli runs the fake DLL
if(TARGET ecuio-j2534-surrogate)
    app_copy_beside(havne-cli ecuio-j2534-surrogate)
endif()
