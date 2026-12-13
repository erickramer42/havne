# cli/CMakeLists.txt
# havne-cli (ADR-0031): core's public headers and nothing else, so it
# builds in the core-only tree and the Qt-free CI jobs test it.
add_executable(havne-cli
    main.cpp
    usage.cpp
    common.cpp
    session_lines.cpp
    profile_source.cpp
    together.cpp
    cmd_stream.cpp
    cmd_log.cpp
    cmd_view.cpp
    cmd_view_read.cpp
    cmd_view_args.cpp
    cmd_info.cpp
    cmd_plugins.cpp
    cmd_plugins_together.cpp
    cmd_consent.cpp
    cmd_dump.cpp
    cmd_dumps.cpp
    operation_run.cpp
    cmd_write_args.cpp
    cmd_write.cpp
    cmd_unlock.cpp
    cmd_signals.cpp
    cmd_check.cpp
    cmd_transfer.cpp
    cmd_health.cpp
    cmd_sim.cpp
    cmd_play.cpp
    cmd_small.cpp
    cmd_enhanced_codes.cpp cmd_dids.cpp)

find_package(Threads REQUIRED)
target_link_libraries(havne-cli PRIVATE ecuio-core Threads::Threads)
app_enable_warnings(havne-cli)
# layout check's reader recurses once a level, to 1024: Windows' 1 MB main
# stack holds about 1300 in a Debug build, so take Linux's and macOS's 8 MB
if(MSVC)
    target_link_options(havne-cli PRIVATE /STACK:8388608)
endif()
app_add_version_resource(havne-cli havne-cli "Havne command-line client")
install(TARGETS havne-cli RUNTIME DESTINATION bin)   # the core package (ADR-0035)

# So the build tree's havne-cli runs the fake DLL
if(WIN32 AND TARGET ecuio-j2534-surrogate)
    app_copy_beside(havne-cli ecuio-j2534-surrogate)
endif()
