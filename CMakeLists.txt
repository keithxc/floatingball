cmake_minimum_required(VERSION 3.16)

project(FloatingBall VERSION 0.4.0 LANGUAGES CXX)

set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Qt6 6.8 REQUIRED COMPONENTS Widgets LinguistTools Network)

if(APPLE AND NOT IOS)
    enable_language(OBJCXX)
endif()

set(FLOATINGBALL_CORE_SOURCES
    ui_language.cpp uilanguage.h
    adaptive_ui.cpp adaptive_ui.h
    adaptive_overflow_bar.cpp
    adaptive_flow_layout.cpp adaptive_flow_layout.h
    motionpreferences.cpp
    panelkeyboard.cpp
    profile.cpp
    profile_validation.cpp
    floatingball_profile.cpp
    floatingball.cpp
    floatingball.h
    floatingball.ui
    floatingball_actions.cpp
    floatingball_docking.cpp
    floatingball_fan.cpp
    floatingball_input.cpp
    floatingball_paint.cpp
    floatingball_panels.cpp
    floatingball_pointer.cpp
    floatingball_screens.cpp
    floatingball_settings.cpp
    floatingball_status.cpp
    radialfan.cpp
    radialfan.h
    radialfan_drill_layout.cpp
    radialfan_hit.cpp
    radialfan_input.cpp
    radialfan_layout.cpp
    radialfan_paint.cpp
    radialfan_slots.cpp
    clipboardbubble.cpp
    clipboardbubble_keyboard.cpp
    clipboardreader.cpp
    clipboardreader_worker.cpp
    foregroundaction.cpp
    display_brightness.cpp display_brightness.h
    relative_slider_horizontal.cpp relative_slider_horizontal.h
    clipboardbubble.h
    quickdeck.cpp
    quickdeck.h
    quickdeck_displays.cpp
    quickdeckmacros.cpp
    systempopover.cpp
    systempopover_accessibility.cpp
    systempopover.h
    systempopover_bluetooth.cpp
    systempopover_cellular.cpp
    systempopover_displays.cpp
    systempopover_home.cpp
    systempopover_hotspot.cpp
    systempopover_hotspot_actions.cpp
    systempopover_layout.cpp
    systempopover_media.cpp
    systempopover_netstats.cpp
    systempopover_notifications.cpp
    systempopover_power.cpp
    systempopover_proxy.cpp
    systempopover_sliders.cpp
    systempopover_tailscale.cpp
    systempopover_tailscale_views.cpp
    systempopover_ui.cpp
    systempopover_widgets.cpp
    systempopover_wifi.cpp
    systempopover_wifi_actions.cpp
    tailscale_logic.cpp tailscale_logic.h
    tailscale_service.cpp tailscale_service.h
    applauncher.cpp
    applauncher_chrome.cpp
    applauncher_chrome_p.h
    applauncher_keyboard.cpp
    applauncher_motion.cpp
    applauncher_render.cpp
    applauncher.h
    applauncher_catalog.cpp
    applauncher_wave.cpp
    applauncher_wave_overlay.cpp
    applauncher_wave.h
    appcatalog_backend.h
    platform_capabilities.h
    uikit_widgets.cpp
    uikit_widgets.h
    floatingwindow.cpp
    floatingwindow.h
    floatingwindow_paint.cpp
    floatingwindow_menu.cpp
    touchscroll.h
    uiicons.h
    uiicons_lucide_data.cpp
    uiicons_lucide_data.h
)

qt_add_executable(FloatingBall MANUAL_FINALIZATION
    main.cpp
    singleinstance.cpp
)

add_library(floatingball-core STATIC ${FLOATINGBALL_CORE_SOURCES})
add_library(floatingball-release STATIC
    release_update.cpp release_update_json.cpp release_update_cache.cpp release_update_metadata.cpp)
set_target_properties(floatingball-release PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
target_include_directories(floatingball-release PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_sources(floatingball-core PRIVATE
    release_update_checker.cpp release_update_checker.h release_update_ui.cpp release_update_ui.h)
set_source_files_properties(release_update_checker.cpp PROPERTIES
    COMPILE_DEFINITIONS "FLOATINGBALL_VERSION=\"${PROJECT_VERSION}\"")
qt_add_lrelease(TS_FILES
    translations/floatingball_en.ts translations/floatingball_zh_CN.ts
    translations/floatingball_zh_TW.ts
    translations/floatingball_ja.ts translations/floatingball_ko.ts
    translations/floatingball_de.ts
    QM_FILES_OUTPUT_VARIABLE ui_qm_files)
qt_add_resources(floatingball-core floatingball_ui_catalogs
    PREFIX "/i18n" BASE "${CMAKE_CURRENT_BINARY_DIR}" FILES ${ui_qm_files})
target_include_directories(floatingball-core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(floatingball-core PUBLIC Qt6::Widgets Qt6::Network floatingball-release)
target_sources(floatingball-core PRIVATE
    appdock.cpp appdock.h
    appdock_actions.cpp
    appdock_catalog.cpp
    appdock_desktop_catalog.cpp
    appdock_icons.cpp
    systemstatus.cpp systemstatus.h
    systemstatus_controls.cpp
    systemstatus_keyboard.cpp
    systemstatus_notifications.cpp
    notification_parser_p.cpp
    systemstatus_tray.cpp
    systemtelemetry.cpp systemtelemetry.h
    statusorbrenderer.cpp statusorbrenderer.h
    statusorbconfig.cpp
    orbfacestudio.cpp orbfacestudio.h
    desktopactions.cpp desktopactions.h
    capturecommands.cpp capturecommands.h
    capturesettings.cpp capturesettings.h
    capturetext.cpp
    desktopactions_launchers.cpp
    desktopactions_system.cpp
    desktopactions_toast.cpp
    panelbackdrop.cpp panelbackdrop.h
)

if(APPLE AND NOT IOS)
    target_sources(floatingball-core PRIVATE
        motionpreferences_mac.mm
        appdock_mac.mm
        appdock_ax_mac.mm
        appdock_windows_mac.mm
        systemstatus_mac.mm
        systemstatus_bluetooth_mac.mm
        systemstatus_media_mac.mm
        systemstatus_netbytes_mac.mm
        systemstatus_notif_mac.mm
        systemstatus_sensors_mac.mm
        panelbackdrop_mac.mm
        desktopactions_mac.mm
        foregroundaction_mac.mm
        display_brightness_mac.mm
    )
    target_link_libraries(floatingball-core PUBLIC
        "-framework AppKit"
        "-framework ApplicationServices"
        "-framework AudioToolbox"
        "-framework Carbon"
        "-framework CoreAudio"
        "-framework CoreGraphics"
        "-framework CoreMediaIO"
        "-framework CoreWLAN"
        "-framework Foundation"
        "-framework IOBluetooth"
        "-framework IOKit"
        "-framework QuartzCore"
        sqlite3
    )
endif()

if(UNIX AND NOT APPLE)
    target_sources(floatingball-core PRIVATE
        appdock_kwin.cpp
        appdock_linux_windows.cpp
        nmcliactions_linux.cpp
        systemstatus_linux_metrics.cpp
        systemstatus_linux_services.cpp
        systemstatus_linux_tray.cpp
        display_brightness_linux.cpp
    )
    find_package(Qt6 REQUIRED COMPONENTS DBus)
    target_link_libraries(floatingball-core PUBLIC Qt6::DBus)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        find_package(PkgConfig REQUIRED)
        pkg_check_modules(DBUS1 REQUIRED IMPORTED_TARGET dbus-1)
        target_link_libraries(floatingball-core PUBLIC PkgConfig::DBUS1)
    endif()
    find_package(LayerShellQt 6.6 QUIET)
    if(TARGET LayerShellQt::Interface)
        target_link_libraries(floatingball-core PUBLIC LayerShellQt::Interface)
        target_compile_definitions(floatingball-core PUBLIC FLOATINGBALL_LAYER_SHELL)
    endif()
    find_package(PkgConfig QUIET)
    if(PkgConfig_FOUND)
        pkg_check_modules(WAYLAND_CLIENT QUIET IMPORTED_TARGET wayland-client)
        pkg_check_modules(XCB QUIET IMPORTED_TARGET xcb)
    endif()
    if(TARGET PkgConfig::XCB)
        target_sources(floatingball-core PRIVATE appdock_x11.cpp)
        target_link_libraries(floatingball-core PUBLIC PkgConfig::XCB)
        target_compile_definitions(floatingball-core PUBLIC FLOATINGBALL_XCB)
    endif()
    if(TARGET PkgConfig::WAYLAND_CLIENT)
        find_package(Qt6 QUIET COMPONENTS GuiPrivate)
        target_link_libraries(floatingball-core PUBLIC PkgConfig::WAYLAND_CLIENT)
        target_compile_definitions(floatingball-core PUBLIC FLOATINGBALL_WAYLAND_CLIENT)
        if(TARGET Qt6::GuiPrivate)
            target_link_libraries(floatingball-core PUBLIC Qt6::GuiPrivate)
            target_compile_definitions(floatingball-core PUBLIC FLOATINGBALL_QT_GUI_PRIVATE)
        endif()
    endif()
endif()

if(WIN32)
    target_sources(floatingball-core PRIVATE
        windowsaudio.cpp windowsinput.cpp
        windowssurface.cpp windowssurface_qt.cpp
        display_brightness_win.cpp display_brightness_win_wmi.cpp
    )
    target_link_libraries(floatingball-core PUBLIC shell32 ole32 uuid user32 gdi32 comctl32
        dxva2 wbemuuid oleaut32)
endif()
target_link_libraries(FloatingBall PRIVATE floatingball-core)

set_target_properties(FloatingBall PROPERTIES
    MACOSX_BUNDLE_GUI_IDENTIFIER "dev.floatingball.FloatingBall"
    MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION}
    MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION}
    MACOSX_BUNDLE TRUE
    WIN32_EXECUTABLE TRUE
)

include(GNUInstallDirs)
include(cmake/AppIcon.cmake)
install(TARGETS FloatingBall
    BUNDLE DESTINATION .
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)

qt_finalize_executable(FloatingBall)

option(FLOATINGBALL_BUILD_TESTS "Build touch radial, control center, launcher and platform checks" OFF)
if(FLOATINGBALL_BUILD_TESTS)
    enable_testing()

    add_executable(floatingball-windows-logic-test tests/windows/chord-volume-test.cpp)
    set_target_properties(floatingball-windows-logic-test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
    target_include_directories(floatingball-windows-logic-test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    add_test(NAME windows-chords-and-volume COMMAND floatingball-windows-logic-test)
    add_executable(floatingball-windows-policy-test tests/windows/platform-policy-test.cpp)
    set_target_properties(floatingball-windows-policy-test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
    target_include_directories(floatingball-windows-policy-test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    add_test(NAME windows-platform-policy COMMAND floatingball-windows-policy-test)

    add_executable(floatingball-instance-test tests/instance-test.cpp singleinstance.cpp)
    target_include_directories(floatingball-instance-test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(floatingball-instance-test PRIVATE Qt6::Network)
    add_test(NAME single-instance-ipc COMMAND floatingball-instance-test)

    function(floatingball_add_check name source)
        add_executable(floatingball-${name}-test ${source})
        target_link_libraries(floatingball-${name}-test PRIVATE floatingball-core)
        add_test(NAME ${name} COMMAND floatingball-${name}-test ${ARGN})
        set_tests_properties(${name} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 45)
    endfunction()

    floatingball_add_check(tailscale tests/tailscale-test.cpp)
    floatingball_add_check(tailscale-ui tests/tailscale-ui-test.cpp "${CMAKE_CURRENT_BINARY_DIR}")
    floatingball_add_check(platform-contract tests/platform-contract-test.cpp "${CMAKE_CURRENT_BINARY_DIR}")
    floatingball_add_check(display-brightness tests/display-brightness-test.cpp)
    floatingball_add_check(relative-slider tests/relative-slider-test.cpp)
    floatingball_add_check(display-ui tests/display-ui-test.cpp "${CMAKE_CURRENT_BINARY_DIR}")
    floatingball_add_check(wave16-visual tests/wave16-visual-test.cpp
        "${CMAKE_CURRENT_BINARY_DIR}")
    target_sources(floatingball-wave16-visual-test PRIVATE tests/adaptive-ui-audit.cpp)
    set_tests_properties(wave16-visual PROPERTIES TIMEOUT 300)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    add_test(NAME wave16-i18n COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/wave16-i18n.py")

    add_executable(floatingball-release-update-core-test tests/release-update-core-test.cpp)
    set_target_properties(floatingball-release-update-core-test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
    target_link_libraries(floatingball-release-update-core-test PRIVATE floatingball-release)
    add_test(NAME release-update-core COMMAND floatingball-release-update-core-test)
    floatingball_add_check(release-update-network tests/release-update-network-test.cpp "${CMAKE_CURRENT_BINARY_DIR}")
    set_tests_properties(release-update-network PROPERTIES TIMEOUT 90)
    floatingball_add_check(adaptive-primitives tests/adaptive-primitives-test.cpp)
    floatingball_add_check(profile tests/profile-test.cpp)
    floatingball_add_check(profile-json tests/profile-json-test.cpp)
    floatingball_add_check(profile-settings tests/profile-settings-test.cpp)
    floatingball_add_check(quickdeck-macros tests/quickdeckmacros-test.cpp)
    floatingball_add_check(motion tests/motion-test.cpp "${CMAKE_CURRENT_BINARY_DIR}")
    floatingball_add_check(panel-keyboard tests/panelkeyboard-test.cpp "${CMAKE_CURRENT_BINARY_DIR}")
    set(adaptive_test_dir "${CMAKE_CURRENT_BINARY_DIR}/adaptive-ui-data")
    floatingball_add_check(adaptive-ui-zero-clip tests/adaptive-ui-guard-test.cpp "${adaptive_test_dir}" --dpi 1)
    target_sources(floatingball-adaptive-ui-zero-clip-test PRIVATE
        tests/adaptive-ui-audit.cpp tests/adaptive-update-audit.cpp)
    # Each DPR covers all surface states, including forward and reverse keyboard
    # traversal. Allow the instrumented builds time to exercise the same matrix.
    set_tests_properties(adaptive-ui-zero-clip PROPERTIES TIMEOUT 420
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_SCALE_FACTOR=1")
    foreach(scale IN ITEMS 1.5 2)
        add_test(NAME wave16-visual-dpr-${scale}
            COMMAND floatingball-wave16-visual-test "${CMAKE_CURRENT_BINARY_DIR}")
        set_tests_properties(wave16-visual-dpr-${scale} PROPERTIES TIMEOUT 300
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_SCALE_FACTOR=${scale}")
        add_test(NAME adaptive-ui-zero-clip-dpr-${scale}
            COMMAND floatingball-adaptive-ui-zero-clip-test "${adaptive_test_dir}" --dpi ${scale})
        set_tests_properties(adaptive-ui-zero-clip-dpr-${scale} PROPERTIES TIMEOUT 420
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_SCALE_FACTOR=${scale}")
    endforeach()

    floatingball_add_check(panel-security tests/panel-security-test.cpp)
    floatingball_add_check(helper-security tests/helper-security-test.cpp)
    floatingball_add_check(dock-security tests/dock-security-test.cpp)
    set_property(TEST dock-security APPEND PROPERTY ENVIRONMENT "FLOATINGBALL_TEST_TMPDIR=${CMAKE_CURRENT_BINARY_DIR}")
    floatingball_add_check(tray-parser tests/tray-parser-test.cpp)
    floatingball_add_check(ux-security tests/ux-security-test.cpp "${CMAKE_CURRENT_BINARY_DIR}")
    floatingball_add_check(clipboard-reader tests/clipboard-reader-test.cpp)
    floatingball_add_check(capture-commands tests/capturecommands-test.cpp)
    floatingball_add_check(capture-settings tests/capturesettings-test.cpp)
    # Use Qt's private QPA API only in the synthetic display fixture.
    find_package(Qt6 REQUIRED COMPONENTS GuiPrivate)
    floatingball_add_check(profile-screens tests/profile-screens-test.cpp)
    target_sources(floatingball-profile-screens-test PRIVATE tests/multiscreen-fixture.cpp)
    target_link_libraries(floatingball-profile-screens-test PRIVATE Qt6::GuiPrivate)
    add_executable(floatingball-mixed-dpi-test tests/multiscreen-test.cpp tests/multiscreen-fixture.cpp)
    target_link_libraries(floatingball-mixed-dpi-test PRIVATE floatingball-core Qt6::GuiPrivate)
    foreach(suite IN ITEMS layout topology)
        add_test(NAME mixed-dpi-${suite} COMMAND floatingball-mixed-dpi-test
            "${CMAKE_CURRENT_BINARY_DIR}/mixed-dpi-data" ${suite})
        set_tests_properties(mixed-dpi-${suite} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 45)
    endforeach()
    if(UNIX)
        add_test(NAME package-security COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_package_security.py")
        set_tests_properties(package-security PROPERTIES ENVIRONMENT "FLOATINGBALL_SECURITY_TEST_TMPDIR=${CMAKE_CURRENT_BINARY_DIR}")
    endif()
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        floatingball_add_check(nmcli-actions tests/nmcli-actions-test.cpp)
    endif()

    add_executable(floatingball-touch-ux-test
        tests/touch-ux-test.cpp
        tests/touch-ux-drill-down.cpp
        tests/touch-ux-gestures.cpp
        tests/touch-ux-linux.cpp
        tests/touch-ux-notifications.cpp
        tests/touch-ux-panels.cpp
        tests/touch-ux-status-replicas.cpp
        tests/touch-ux-test-support.cpp
        tests/touch-ux-window-rings.cpp
    )
    target_link_libraries(floatingball-touch-ux-test PRIVATE floatingball-core)
    add_test(NAME touch-ux-workflow
             COMMAND floatingball-touch-ux-test "${CMAKE_CURRENT_BINARY_DIR}/touch-ux-data")
    set_tests_properties(touch-ux-workflow PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(floatingball-telemetry-orb-test
        tests/telemetry-orb-test.cpp
    )
    target_link_libraries(floatingball-telemetry-orb-test PRIVATE floatingball-core)
    add_test(NAME telemetry-orb-workflow
             COMMAND floatingball-telemetry-orb-test "${CMAKE_CURRENT_BINARY_DIR}/telemetry-orb-data")
    set_tests_properties(telemetry-orb-workflow PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    if(APPLE AND NOT IOS)
        floatingball_add_check(display-mac-protocol tests/display-mac-protocol-test.mm)
        floatingball_add_check(native-status tests/native-status-test.mm)
        set_property(TEST native-status APPEND PROPERTY ENVIRONMENT "NATIVE_STATUS_TEST_TMP_ROOT=${CMAKE_CURRENT_BINARY_DIR}")
        add_executable(floatingball-macos-parity-test
            tests/macos-parity-test.mm
        )
        target_link_libraries(floatingball-macos-parity-test PRIVATE floatingball-core)
        add_test(NAME macos-parity-workflow
                 COMMAND floatingball-macos-parity-test "${CMAKE_CURRENT_BINARY_DIR}/macos-parity-data")
        set_tests_properties(macos-parity-workflow PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

        add_executable(floatingball-backdrop-check MACOSX_BUNDLE tests/backdrop-check.mm)
        target_link_libraries(floatingball-backdrop-check PRIVATE floatingball-core)
        set_target_properties(floatingball-backdrop-check PROPERTIES
            MACOSX_BUNDLE_GUI_IDENTIFIER "dev.floatingball.BackdropCheck"
        )
    endif()

    # Cover every registered CTest, including platform checks and DPR variants,
    # without replacing their existing offscreen or scratch-path settings.
    get_property(floatingball_all_tests DIRECTORY PROPERTY TESTS)
    set_property(TEST ${floatingball_all_tests} APPEND PROPERTY ENVIRONMENT
        "FLOATINGBALL_TEST_NO_HARDWARE=1")
endif()
