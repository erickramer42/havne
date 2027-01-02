# File/layer: app/CMakeLists.txt | CMake 3.21+, Qt 6.12+/Quick
# Testing: HARNESS: build-time behavior; verify by launching the app with
#     NO env vars and connecting the fake direct-load URI; the surrogate
#     must spawn from the exe dir. Verify the no-variable case still builds
#     clean (contributors without a win32 tree). Check CI invariant: this
#     file is app-side only, core stays Qt-free/untouched. Release builds
#     carry no QML debugging: stage.ps1 fails a package whose exe imports
#     QQmlDebuggingEnabler or that holds qmltooling, and sign-apk.sh an APK
#     whose libhavne names it or that holds qmltooling.

# 6.12 is the version CI and local builds use (macOS needs it), and
# REQUIRES sets every Qt policy up to it to NEW, QTP0004 among them.
find_package(Qt6 6.12 REQUIRED COMPONENTS Quick QuickControls2 Network LinguistTools)

qt_standard_project_setup(REQUIRES 6.12)

include(${CMAKE_CURRENT_SOURCE_DIR}/bridge_sources.cmake)

qt_add_library(app_bridge OBJECT
    ${APP_BRIDGE_SOURCES}
    conditions/alerttone.cpp
    conditions/alerttone.h
    bridge/carryover.cpp
    bridge/carryover.h
    conditions/conditionmodel.cpp
    conditions/conditionmodel.h
    conditions/conditionstore.cpp
    conditions/conditionstore.h
    recording/framefilter.cpp
    recording/framefilter.h
    bridge/healthreport.cpp
    bridge/healthreport.h
    signals/obdbimport.cpp
    signals/obdbimport.h
    plugins/pluginstore.cpp
    plugins/pluginstore_pages.cpp
    plugins/pluginstore_check.cpp
    plugins/pluginstore_import.cpp
    plugins/pluginstore_picks.cpp
    plugins/pluginstore_setup.cpp
    plugins/pluginstore.h
    plugins/pluginstore_parts.h
    bridge/readonce.cpp
    bridge/readonce.h
    recording/recordingimport.cpp
    recording/recordingimport.h
    signals/signalfilter.cpp
    signals/signalfilter.h
    platform/storemigration.cpp
    platform/storemigration.h
    bridge/variantshape.cpp
    bridge/variantshape.h
)
target_include_directories(app_bridge PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_include_directories(app_bridge PRIVATE ${CMAKE_SOURCE_DIR}/cli)
target_link_libraries(app_bridge PUBLIC Qt6::Core ecuio-core)
app_enable_warnings(app_bridge)

# The App QML module and the bridge it binds live in a static library
# of their own, so test_qml (tests/CMakeLists.txt) loads the same module
# the app does. Whatever links it also links app_uiplugin and imports
# the plugin with Q_IMPORT_QML_PLUGIN(AppPlugin), or the module's
# types are never registered.
qt_add_library(app_ui STATIC
    bluetooth/adapterrelay.cpp
    bluetooth/adapterrelay.h
    bluetooth/blepicker.cpp
    bluetooth/blepicker.h
    bluetooth/btconnect.cpp
    bluetooth/btconnect.h
    bluetooth/btretire.h
    bluetooth/bluetoothdevices.cpp
    bluetooth/bluetoothdevices.h
    bridge/bridgesingleton.h
    platform/documentpicker.cpp
    platform/documentpicker.h
    signals/exprcheck.cpp
    signals/exprcheck.h
    recording/recordingexport.cpp
    recording/recordingexport.h
    recording/recording_frameset.cpp
    recording/recording_frameset.h
    bluetooth/refusing_network.h
    recording/recording_pairs.cpp
    recording/recordingframes.cpp
    recording/recordingframes.h
    recording/recordingview.cpp
    recording/recordingview_asks.cpp
    recording/recordingview_queries.cpp
    recording/recordingview_stretches.cpp
    recording/recordingview_conditions.cpp
    recording/recordingview_internal.h
    recording/recordingview.h
    bridge/latencystats.h
    platform/urlwrite.h
    platform/accessiblehold.cpp
    platform/accessiblehold.h
    platform/phonewindow.cpp
    platform/phonewindow.h
    platform/sessionendguard.cpp
    platform/sessionendguard.h
    platform/windowtheme.cpp
    platform/windowtheme.h
)

set_source_files_properties(qml/Theme.qml qml/ChartLayout.qml qml/ChartViews.qml qml/ChartBands.qml qml/ComparePairs.qml qml/VehicleBook.qml qml/SetupFile.qml
                            qml/DashboardBook.qml qml/DashboardEdit.qml qml/SignalForm.qml qml/Immersive.qml
                            qml/ConditionBook.qml qml/SessionLabel.qml qml/WriteGuard.qml qml/NumberText.qml PROPERTIES
    QT_QML_SINGLETON_TYPE TRUE
)

qt_add_qml_module(app_ui
    URI App
    VERSION 1.0
    # Ends in the URI, as qmllint expects of a library's module
    OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/App
    QML_FILES
        qml/Main.qml
        qml/Immersive.qml
        qml/SessionLabel.qml
        qml/HiddenSignals.qml
        qml/KeepAwake.qml
        qml/HomePage.qml
        qml/ThemedButton.qml
        qml/ThemedCheckBox.qml
        qml/ThemedTextField.qml
        qml/PlainComboBox.qml
        qml/PlainMenuItem.qml
        qml/SegmentButton.qml
        qml/SegmentRow.qml
        qml/CsvGuessPreview.qml
        qml/DocumentOpenDialog.qml
        qml/DocumentSaveDialog.qml
        qml/RecordingExportPanel.qml
        qml/RecordingJumpRow.qml
        qml/StretchesPanel.qml
        qml/ConditionsPanel.qml
        qml/RecordingSpanStats.qml
        qml/RecordingFindings.qml
        qml/RecordingZoomRow.qml
        qml/RecordingSignalRows.qml
        qml/RecordingFramesView.qml
        qml/RecordingBaselineGone.qml
        qml/RecordingRefresh.qml
        qml/RecordingKeys.qml
        qml/RecordingSplitter.qml
        qml/RecordingSpanLine.qml
        qml/RecordingDetailRow.qml
        qml/RecordingEvents.qml
        qml/RecordingWatchers.qml
        qml/RecordingViews.qml
        qml/RecordingDialogs.qml
        qml/RecordingViewerTitle.qml
        qml/RecordingCompare.qml
        qml/RecordingDecode.qml
        qml/RecordingRowInfo.qml
        qml/RecordingFormat.qml
        qml/RecordingTexts.qml
        qml/RecordingSeries.qml
        qml/RecordingCursors.qml
        qml/RecordingOpen.qml
        qml/ChartPanes.qml
        qml/PaneDragArea.qml
        qml/PaneHandles.qml
        qml/PaneMenu.qml
        qml/RecordingReport.qml
        qml/RecordingFrameTest.qml
        qml/RecordingAbout.qml
        qml/RecordingList.qml
        qml/RecordingImportPanel.qml
        qml/RecordingChart.qml
        qml/ViewHead.qml
        qml/PageHeader.qml
        qml/DashboardPage.qml
        qml/DashCell.qml
        qml/DashCellPanel.qml
        qml/DashAddPanel.qml
        qml/DashSignalPanel.qml
        qml/DashNeeds.qml
        qml/DashNeedsPanel.qml
        qml/DashSetupOffer.qml
        qml/DashDriveStatus.qml
        qml/DashDriveSheet.qml
        qml/DashTopBar.qml
        qml/DashHistory.qml
        qml/DashLayoutFile.qml
        qml/DashAddFlow.qml
        qml/DashEdits.qml
        qml/DashPluginPages.qml
        qml/DashDrive.qml
        qml/DashPages.qml
        qml/LogNotice.qml
        qml/ConnectList.qml
        qml/DashPageStrip.qml
        qml/LogPage.qml
        qml/FrameFilterPanel.qml
        qml/FrameTable.qml
        qml/FrameIdList.qml
        qml/RecordingsPage.qml
        qml/SettingsPage.qml
        qml/Captioned.qml
        qml/HeaderButton.qml
        qml/Heading.qml
        qml/MainHeader.qml
        qml/MainTabBar.qml
        qml/LabeledFlow.qml
        qml/SettingsAdapter.qml
        qml/SettingsAdvanced.qml
        qml/SettingsList.qml
        qml/SettingsOwnComputed.qml
        qml/SettingsOwnForm.qml
        qml/SettingsSubpage.qml
        qml/SettingsConnect.qml
        qml/SettingsDisplay.qml
        qml/SettingsOwnSignals.qml
        qml/SettingsUri.qml
        qml/SettingsConnectFrom.qml
        qml/SettingsPicks.qml
        qml/SettingsImport.qml
        qml/SettingsRowActions.qml
        qml/SettingsOwn.qml
        qml/RemoveQuestion.qml
        qml/SettingsProfile.qml
        qml/SettingsRecording.qml
        qml/SettingsSignals.qml
        qml/SettingsPluginCheck.qml
        qml/SettingsTogether.qml
        qml/TogetherPartRow.qml
        qml/SettingsConsents.qml
        qml/ConsentBody.qml
        qml/ConsentButtons.qml
        qml/ConsentChanged.qml
        qml/ConsentDialog.qml
        qml/ConsentPage.qml
        qml/UnlockDialog.qml
        qml/SettingsAlerts.qml
        qml/SettingsAlertEditor.qml
        qml/AlertSignalPicker.qml
        qml/ConditionBook.qml
        qml/SettingsVehiclePicker.qml
        qml/SettingsVinLookup.qml
        qml/NavButton.qml
        qml/NavIcon.qml
        qml/NavRail.qml
        qml/NavDrawer.qml
        qml/Theme.qml
        qml/LiveSignalRow.qml
        qml/LiveViewPage.qml
        qml/DiagnosticsPage.qml
        qml/EcuCard.qml
        qml/OperationPanel.qml
        qml/HomeJournals.qml
        qml/RecoveryChecklist.qml
        qml/RecoveryPick.qml
        qml/RecoveryRetry.qml
        qml/HeldBand.qml
        qml/WriteQuestion.qml
        qml/WriteGuard.qml
        qml/NumberText.qml
        qml/SettingsBackups.qml
        qml/SettingsSetup.qml
        qml/SetupFile.qml
        qml/SectionLabel.qml
        qml/EnhancedCodesSection.qml
        qml/ChartLayout.qml
        qml/ChartViews.qml
        qml/ChartBands.qml
        qml/ComparePairs.qml
        qml/StripChart.qml
        qml/LiveClock.qml
        qml/VehicleBook.qml
        qml/DashboardBook.qml
        qml/DashboardEdit.qml
        qml/SignalForm.qml
        qml/SignalHub.qml
        qml/GaugeBase.qml
        qml/AlertBand.qml
        qml/DangerMark.qml
        qml/NightSwitch.qml
        qml/SegmentGauge.qml
        qml/SegmentReadout.qml
        qml/SparkGauge.qml
        qml/GaugeArc.qml
        qml/GaugeCard.qml
        qml/AnalogGauge.qml
        qml/RingGauge.qml
        qml/DigitalGauge.qml
        qml/BarGauge.qml
        qml/ShiftLightBar.qml
        qml/SignalFilterBar.qml
        qml/DoubleTapHandler.qml
    # Barlow (text) and Barlow Semi Condensed (values), SIL OFL 1.1: the
    # notices carry the license. Theme loads them with FontLoader
    RESOURCES
        fonts/Barlow-Regular.ttf
        fonts/Barlow-Medium.ttf
        fonts/Barlow-SemiBold.ttf
        fonts/Barlow-Bold.ttf
        fonts/BarlowSemiCondensed-Bold.ttf
        # The Dashboard's presets (DashboardBook.presetText reads them)
        layouts/desktop/standard.json
        layouts/desktop/temperatures.json
        layouts/desktop/showcase.json
        layouts/phone/standard.json
        layouts/phone/temperatures.json
        layouts/phone/showcase.json
)

target_include_directories(app_ui PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
# trap: qmltyperegistrar includes each QML type's header by its file name alone
target_include_directories(app_ui PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/bluetooth
                                          ${CMAKE_CURRENT_SOURCE_DIR}/bridge
                                          ${CMAKE_CURRENT_SOURCE_DIR}/platform)
# havne-cli's diagnostics line (cli/diagnostics_line.h, public headers
# only), which a clear's saved report is written in, and its one clear
# request over the ECUs (cli/clear/clear_request.h; ADR-0038)
target_include_directories(app_ui PRIVATE ${CMAKE_SOURCE_DIR}/cli)
target_link_libraries(app_ui PUBLIC
    Qt6::Quick
    Qt6::QuickControls2
    Qt6::Network
    ecuio-core
)
target_link_libraries(app_ui PRIVATE app_bridge)
app_enable_warnings(app_ui)
# PhoneWindow's iOS half (UIKit), the one Objective-C++ source
if(IOS)
    target_sources(app_ui PRIVATE platform/phonewindow_ios.mm)
    target_link_libraries(app_ui PRIVATE "-framework UIKit")
endif()

if(ANDROID OR WIN32 OR (APPLE AND NOT IOS) OR CMAKE_SYSTEM_NAME STREQUAL "Linux")
    find_package(Qt6 6.12 REQUIRED COMPONENTS Bluetooth)
    target_sources(app_ui PRIVATE bluetooth/btstream.cpp bluetooth/btstream.h bluetooth/pairedclassic.h)
    target_link_libraries(app_ui PUBLIC Qt6::Bluetooth)
    target_compile_definitions(app_ui PUBLIC APP_BLUETOOTH)
endif()
if(WIN32)
    target_sources(app_ui PRIVATE bluetooth/pairedclassic_win.cpp)
    target_link_libraries(app_ui PRIVATE bthprops)
elseif(APPLE AND NOT IOS)
    enable_language(OBJCXX)
    target_sources(app_ui PRIVATE bluetooth/pairedclassic_mac.mm)
    set_source_files_properties(bluetooth/pairedclassic_mac.mm PROPERTIES
        COMPILE_OPTIONS -Wno-deprecated-declarations)
    target_link_libraries(app_ui PRIVATE "-framework IOBluetooth")
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    find_package(Qt6 6.12 REQUIRED COMPONENTS DBus)
    target_sources(app_ui PRIVATE bluetooth/pairedclassic_linux.cpp)
    target_link_libraries(app_ui PRIVATE Qt6::DBus)
endif()
if(ANDROID)
    target_sources(app_ui PRIVATE bluetooth/btrelay.cpp bluetooth/btrelay.h)
    # The foreground service held while an adapter session is up
    # (ADR-0029; its Java half is in android/src)
    target_sources(app_ui PRIVATE platform/androidsession.cpp platform/androidsession.h)
    # platform/documentpicker.cpp's activity results (QtAndroidPrivate's listener)
    find_package(Qt6 6.12 REQUIRED COMPONENTS CorePrivate)
    target_link_libraries(app_ui PRIVATE Qt6::CorePrivate)
endif()
# The title bar's color (platform/windowtheme.cpp, DwmSetWindowAttribute)
if(WIN32)
    target_link_libraries(app_ui PUBLIC dwmapi)
endif()
# MSVC's C4702 (unreachable code) fires inside Qt's inline headers, as
# the generated QML registration code instantiates them; none of it is
# this project's code.
if(MSVC)
    target_compile_options(app_ui PRIVATE /wd4702)
endif()

qt_add_executable(havne
    MANUAL_FINALIZATION
    main.cpp
)

target_link_libraries(havne PRIVATE
    app_ui
    app_uiplugin
)
app_enable_warnings(havne)
qt_add_translations(havne
    SOURCE_TARGETS app_ui app_bridge
    TS_FILES translations/havne_en.ts
    RESOURCE_PREFIX /i18n
    NO_GENERATE_PLURALS_TS_FILE)
if(HAVNE_APP_GRAB)
    target_sources(havne PRIVATE platform/screengrab.cpp platform/featuredrive.cpp)
    target_link_libraries(havne PRIVATE Qt6::Quick Qt6::Network)
endif()
app_add_version_resource(havne havne "Havne ECU reader and logger"
    "${CMAKE_CURRENT_SOURCE_DIR}/windows/app.ico")

if(WIN32)
    set_target_properties(havne PROPERTIES WIN32_EXECUTABLE TRUE)
endif()
# The name people see is capitalized: Apple's bundle, which Finder and
# the home screen show (iOS's display name is Xcode's PRODUCT_NAME, the
# output name), and Android's launcher label. Executables elsewhere stay
# lowercase, as havne.exe and Linux's havne. Both bundle versions are
# project()'s: left unset, Qt fills in its placeholder, x.y for the
# version iOS shows (0.3 for 0.3.5), which CI's ios-build refuses
if(APPLE)
    set_target_properties(havne PROPERTIES
        MACOSX_BUNDLE TRUE
        OUTPUT_NAME Havne
        MACOSX_BUNDLE_BUNDLE_NAME Havne
        MACOSX_BUNDLE_GUI_IDENTIFIER io.github.erickramer42.havne
        MACOSX_BUNDLE_SHORT_VERSION_STRING "${Havne_VERSION}"
        MACOSX_BUNDLE_BUNDLE_VERSION "${Havne_VERSION}")
    # macOS: Qt's template plus the local network's prompt (iOS's
    # plist is set below)
    if(NOT IOS)
        set_target_properties(havne PROPERTIES
            MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/macos/Info.plist.in")
    endif()
endif()
# The app icon (packaging/icons/make_icons.py writes both). Android: an
# adaptive launcher icon, vector drawables in the package source's res/;
# Qt's manifest names it through QT_ANDROID_APP_ICON (Qt 6.9+).
# The package id is permanent: another one is another app (ADR-0001).
# The version name is project()'s, the version
# code major * 10000 + minor * 100 + patch, so each release installs
# over the one before.
if(ANDROID)
    math(EXPR _app_version_code
        "${Havne_VERSION_MAJOR} * 10000 + ${Havne_VERSION_MINOR} * 100 + ${Havne_VERSION_PATCH}")
    set_target_properties(havne PROPERTIES
        QT_ANDROID_PACKAGE_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/android"
        QT_ANDROID_APP_ICON "@mipmap/ic_launcher"
        QT_ANDROID_APP_NAME "Havne"
        QT_ANDROID_PACKAGE_NAME "io.github.erickramer42.havne"
        QT_ANDROID_VERSION_NAME "${Havne_VERSION}"
        QT_ANDROID_VERSION_CODE "${_app_version_code}")
endif()
# iOS: an asset catalog holding the 1024 px AppIcon, compiled by Xcode,
# and an Info.plist of the app's own (Qt's template plus the local
# network's prompt and the Files app's view of Documents), which CI's
# ios-build checks in the bundle
if(IOS)
    set(app_asset_catalog "${CMAKE_CURRENT_SOURCE_DIR}/ios/Assets.xcassets")
    target_sources(havne PRIVATE "${app_asset_catalog}")
    set_source_files_properties("${app_asset_catalog}" PROPERTIES
        MACOSX_PACKAGE_LOCATION Resources)
    set_target_properties(havne PROPERTIES
        XCODE_ATTRIBUTE_ASSETCATALOG_COMPILER_APPICON_NAME AppIcon
        MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/ios/Info.plist.in")
endif()
# Core's TCP socket (elm327://<address>) needs INTERNET: declared here,
# not left to the permissions Qt adds by default (ADR-0028).
# CI's android-build checks the merged manifest for it.
# Bluetooth needs CONNECT (a paired adapter, the paired list) and SCAN
# (BLE), the scan declared never for location. Android 12 (API 31) is the
# minimum, the first with those two: older releases want location for a
# scan, a path no phone here could test (ADR-0028 of
# 2026-10-28). CI's android-build checks the manifest and the minimum.
if(ANDROID)
    qt_add_android_permission(havne NAME android.permission.INTERNET)
    qt_add_android_permission(havne NAME android.permission.BLUETOOTH_CONNECT)
    qt_add_android_permission(havne NAME android.permission.BLUETOOTH_SCAN
        ATTRIBUTES usesPermissionFlags neverForLocation)
    # The session's foreground service (ADR-0029), type connectedDevice:
    # its two permissions, CHANGE_NETWORK_STATE so a WiFi adapter's session
    # qualifies without Bluetooth granted, and its notification
    qt_add_android_permission(havne NAME android.permission.FOREGROUND_SERVICE)
    qt_add_android_permission(havne
        NAME android.permission.FOREGROUND_SERVICE_CONNECTED_DEVICE)
    qt_add_android_permission(havne NAME android.permission.CHANGE_NETWORK_STATE)
    qt_add_android_permission(havne NAME android.permission.POST_NOTIFICATIONS)
    # The service's partial wake lock: with the screen off the CPU sleeps
    # otherwise, service or not
    qt_add_android_permission(havne NAME android.permission.WAKE_LOCK)
    set_target_properties(havne PROPERTIES QT_ANDROID_MIN_SDK_VERSION 31)
endif()

# QML debugging in Debug builds only. A build with QT_QML_DEBUG opens a
# debug server when launched with -qmljsdebugger, one that can run
# script in the app with no authentication, so no release carries it
# (packaging/windows/stage.ps1 checks the exe's imports).
if(QT_FEATURE_qml_debug)
    target_compile_definitions(havne PRIVATE $<$<CONFIG:Debug>:QT_QML_DEBUG>)
endif()
# Outside Debug, the APK carries no qmltooling plugins (the debug
# server's half): androiddeployqt deploys the plugin list Qt's CMake
# writes, which honors this exclusion. packaging/android/sign-apk.sh
# checks the release APK
if((ANDROID AND NOT CMAKE_BUILD_TYPE STREQUAL "Debug") OR IOS)
    qt_import_plugins(havne EXCLUDE_BY_TYPE qmltooling)
endif()

# --- Deploy Qt runtime DLLs next to the exe (Windows only) ---
if(WIN32)
    get_target_property(QT_WINDEPLOYQT_LOCATION Qt6::windeployqt IMPORTED_LOCATION)

    if(QT_WINDEPLOYQT_LOCATION)
        add_custom_command(TARGET havne POST_BUILD
            # Outside Debug, no qmltooling plugins: the debug server's
            # half, which nothing but a QT_QML_DEBUG build loads.
            # Microsoft's shader compilers stay out: Qt Quick runs without
            # them, and each brings the Windows SDK's distribution terms
            COMMAND ${QT_WINDEPLOYQT_LOCATION}
                    --no-compiler-runtime
                    --no-system-d3d-compiler
                    --no-system-dxc-compiler
                    "$<$<NOT:$<CONFIG:Debug>>:--skip-plugin-types;qmltooling>"
                    --qmldir ${CMAKE_CURRENT_SOURCE_DIR}/qml
                    $<TARGET_FILE:havne>
            COMMENT "Deploying Qt runtime DLLs"
            VERBATIM
            COMMAND_EXPAND_LISTS   # the Debug case expands to no argument
        )
    else()
        message(WARNING "windeployqt not found - manual deployment required")
    endif()
endif()

if(TARGET ecuio-j2534-surrogate)
    app_copy_beside(havne ecuio-j2534-surrogate)
endif()

# havne-cli ships beside havne.exe (ADR-0031), where it finds both
# surrogates, and stage.ps1 packs the folder
if(WIN32 AND TARGET havne-cli)
    app_copy_beside(havne havne-cli)
endif()

# The Win32 tree's x86 surrogate:
# Resolution order:
#   1. HAVNE_SURROGATE_SOURCE cache variable (explicit override)
#   2. Auto-detect: conventional sibling build-win32 tree
#      (development.md two-tree layout), any config, Release preferred
#   3. Neither -> STATUS message, no copy; runtime ECUIO_SURROGATE_EXE
#      env override still works (checked first by the client).
set(HAVNE_SURROGATE_SOURCE "" CACHE PATH "Win32-tree ecuio-j2534-surrogate.exe to deploy; empty = auto-detect")

if(WIN32 AND HAVNE_SURROGATE_SOURCE STREQUAL "")
    file(GLOB _sur_found "${CMAKE_SOURCE_DIR}/build-win32/surrogate/*/ecuio-j2534-surrogate.exe")
    if(EXISTS "${CMAKE_SOURCE_DIR}/build-win32/surrogate/Release/ecuio-j2534-surrogate.exe")
        list(INSERT _sur_found 0 "${CMAKE_SOURCE_DIR}/build-win32/surrogate/Release/ecuio-j2534-surrogate.exe")
    endif()
    list(LENGTH _sur_found _sur_found_n)
    if(_sur_found_n GREATER 0)
        list(GET _sur_found 0 HAVNE_SURROGATE_SOURCE)
    endif()
endif()

if(WIN32 AND NOT HAVNE_SURROGATE_SOURCE STREQUAL "")
    if(NOT EXISTS "${HAVNE_SURROGATE_SOURCE}")
        message(FATAL_ERROR "HAVNE_SURROGATE_SOURCE not found: ${HAVNE_SURROGATE_SOURCE}")
    endif()
    message(STATUS "Deploying Win32 J2534 surrogate: ${HAVNE_SURROGATE_SOURCE}")
    app_copy_beside(havne "${HAVNE_SURROGATE_SOURCE}")
elseif(WIN32)
    message(STATUS "No build-win32 surrogate found; build the Win32 tree per development.md and reconfigure, or set HAVNE_SURROGATE_SOURCE, or export ECUIO_SURROGATE_EXE at runtime")
endif()

qt_finalize_executable(havne)
