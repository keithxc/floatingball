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

set(FLOATINGBALL_INCLUDE_DIRS
    ${CMAKE_CURRENT_SOURCE_DIR}/src/app
    ${CMAKE_CURRENT_SOURCE_DIR}/src/core
    ${CMAKE_CURRENT_SOURCE_DIR}/src/core/generated
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/common
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/orb
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/control_center
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/launcher
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/deck
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/clipboard
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/settings
    ${CMAKE_CURRENT_SOURCE_DIR}/src/platform/interfaces
    ${CMAKE_CURRENT_SOURCE_DIR}/src/platform/macos
    ${CMAKE_CURRENT_SOURCE_DIR}/src/platform/linux
    ${CMAKE_CURRENT_SOURCE_DIR}/src/platform/windows
)

set(FLOATINGBALL_CORE_SOURCES
    # Core (OS-agnostic)
    src/core/ui_language.cpp src/core/uilanguage.h
    src/core/motionpreferences.cpp src/core/motionpreferences.h
    src/core/profile.cpp src/core/profile.h
    src/core/profile_validation.cpp
    src/core/quickdeckmacros.cpp src/core/quickdeckmacros.h
    src/core/foregroundaction.cpp src/core/foregroundaction.h
    src/core/tailscale_logic.cpp src/core/tailscale_logic.h
    src/core/tailscale_service.cpp src/core/tailscale_service.h
    src/core/statusorbconfig.cpp
    src/core/systemtelemetry.cpp src/core/systemtelemetry.h
    src/core/notification_parser_p.cpp
    src/core/capturecommands.cpp src/core/capturecommands.h
    src/core/capturesettings.cpp src/core/capturesettings.h
    src/core/capturetext.cpp
    src/core/release_update_checker.cpp src/core/release_update_checker.h

    # UI Common
    src/ui/common/adaptive_ui.cpp src/ui/common/adaptive_ui.h
    src/ui/common/adaptive_overflow_bar.cpp
    src/ui/common/adaptive_flow_layout.cpp src/ui/common/adaptive_flow_layout.h
    src/ui/common/panelkeyboard.cpp src/ui/common/panelkeyboard.h
    src/ui/common/relative_slider_horizontal.cpp src/ui/common/relative_slider_horizontal.h
    src/ui/common/uikit_widgets.cpp src/ui/common/uikit_widgets.h
    src/ui/common/floatingwindow.cpp src/ui/common/floatingwindow.h
    src/ui/common/floatingwindow_paint.cpp
    src/ui/common/floatingwindow_menu.cpp
    src/ui/common/touchscroll.h
    src/ui/common/uiicons.h
    src/ui/common/uiicons_lucide_data.cpp src/ui/common/uiicons_lucide_data.h

    # UI Orb & Radial Fan
    src/ui/orb/floatingball.cpp src/ui/orb/floatingball.h src/ui/orb/floatingball.ui
    src/ui/orb/floatingball_actions.cpp
    src/ui/orb/floatingball_docking.cpp
    src/ui/orb/floatingball_fan.cpp
    src/ui/orb/floatingball_input.cpp
    src/ui/orb/floatingball_paint.cpp
    src/ui/orb/floatingball_panels.cpp
    src/ui/orb/floatingball_pointer.cpp
    src/ui/orb/floatingball_profile.cpp src/ui/orb/floatingball_profile.h
    src/ui/orb/floatingball_screens.cpp
    src/ui/orb/floatingball_settings.cpp
    src/ui/orb/floatingball_status.cpp
    src/ui/orb/radialfan.cpp src/ui/orb/radialfan.h
    src/ui/orb/radialfan_drill_layout.cpp
    src/ui/orb/radialfan_hit.cpp
    src/ui/orb/radialfan_input.cpp
    src/ui/orb/radialfan_layout.cpp
    src/ui/orb/radialfan_paint.cpp
    src/ui/orb/radialfan_slots.cpp
    src/ui/orb/statusorbrenderer.cpp src/ui/orb/statusorbrenderer.h

    # UI Control Center
    src/ui/control_center/systempopover.cpp src/ui/control_center/systempopover.h
    src/ui/control_center/systempopover_accessibility.cpp
    src/ui/control_center/systempopover_bluetooth.cpp
    src/ui/control_center/systempopover_cellular.cpp
    src/ui/control_center/systempopover_displays.cpp src/ui/control_center/systempopover_displays.h
    src/ui/control_center/systempopover_home.cpp
    src/ui/control_center/systempopover_hotspot.cpp
    src/ui/control_center/systempopover_hotspot_actions.cpp
    src/ui/control_center/systempopover_layout.cpp
    src/ui/control_center/systempopover_media.cpp
    src/ui/control_center/systempopover_netstats.cpp
    src/ui/control_center/systempopover_notifications.cpp
    src/ui/control_center/systempopover_power.cpp
    src/ui/control_center/systempopover_proxy.cpp
    src/ui/control_center/systempopover_sliders.cpp
    src/ui/control_center/systempopover_tailscale.cpp src/ui/control_center/systempopover_tailscale.h
    src/ui/control_center/systempopover_tailscale_views.cpp
    src/ui/control_center/systempopover_ui.cpp src/ui/control_center/systempopover_ui.h
    src/ui/control_center/systempopover_widgets.cpp src/ui/control_center/systempopover_widgets.h
    src/ui/control_center/systempopover_wifi.cpp
    src/ui/control_center/systempopover_wifi_actions.cpp

    # UI Launcher, Deck, Clipboard, Settings
    src/ui/launcher/applauncher.cpp src/ui/launcher/applauncher.h
    src/ui/launcher/applauncher_chrome.cpp src/ui/launcher/applauncher_chrome_p.h
    src/ui/launcher/applauncher_keyboard.cpp
    src/ui/launcher/applauncher_motion.cpp
    src/ui/launcher/applauncher_render.cpp
    src/ui/launcher/applauncher_catalog.cpp
    src/ui/launcher/applauncher_wave.cpp src/ui/launcher/applauncher_wave.h
    src/ui/launcher/applauncher_wave_overlay.cpp
    src/ui/deck/quickdeck.cpp src/ui/deck/quickdeck.h
    src/ui/deck/quickdeck_displays.cpp
    src/ui/clipboard/clipboardbubble.cpp src/ui/clipboard/clipboardbubble.h
    src/ui/clipboard/clipboardbubble_keyboard.cpp
    src/ui/clipboard/clipboardreader.cpp src/ui/clipboard/clipboardreader.h
    src/ui/clipboard/clipboardreader_worker.cpp
    src/ui/settings/orbfacestudio.cpp src/ui/settings/orbfacestudio.h
    src/ui/settings/release_update_ui.cpp src/ui/settings/release_update_ui.h

    # Platform Interface Facades
    src/platform/interfaces/appcatalog_backend.h
    src/platform/interfaces/platform_capabilities.h
    src/platform/interfaces/appdock.cpp src/platform/interfaces/appdock.h
    src/platform/interfaces/appdock_actions.cpp
    src/platform/interfaces/appdock_catalog.cpp
    src/platform/interfaces/appdock_desktop_catalog.cpp
    src/platform/interfaces/appdock_icons.cpp
    src/platform/interfaces/desktopactions.cpp src/platform/interfaces/desktopactions.h
    src/platform/interfaces/desktopactions_launchers.cpp
    src/platform/interfaces/desktopactions_system.cpp
    src/platform/interfaces/desktopactions_toast.cpp
    src/platform/interfaces/display_brightness.cpp src/platform/interfaces/display_brightness.h
    src/platform/interfaces/panelbackdrop.cpp src/platform/interfaces/panelbackdrop.h
    src/platform/interfaces/systemstatus.cpp src/platform/interfaces/systemstatus.h
    src/platform/interfaces/systemstatus_controls.cpp
    src/platform/interfaces/systemstatus_keyboard.cpp
    src/platform/interfaces/systemstatus_notifications.cpp
    src/platform/interfaces/systemstatus_tray.cpp
)

qt_add_executable(FloatingBall MANUAL_FINALIZATION
    src/app/main.cpp
    src/app/singleinstance.cpp
)

add_library(floatingball-core STATIC ${FLOATINGBALL_CORE_SOURCES})
add_library(floatingball-release STATIC
    src/core/release_update.cpp
    src/core/release_update_json.cpp
    src/core/release_update_cache.cpp
    src/core/release_update_metadata.cpp
)
set_target_properties(floatingball-release PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
target_include_directories(floatingball-release PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src/core)

set_source_files_properties(src/core/release_update_checker.cpp PROPERTIES
    COMPILE_DEFINITIONS "FLOATINGBALL_VERSION=\"${PROJECT_VERSION}\"")
qt_add_lrelease(TS_FILES
    translations/floatingball_en.ts translations/floatingball_zh_CN.ts
    translations/floatingball_zh_TW.ts
    translations/floatingball_ja.ts translations/floatingball_ko.ts
    translations/floatingball_de.ts
    QM_FILES_OUTPUT_VARIABLE ui_qm_files)
qt_add_resources(floatingball-core floatingball_ui_catalogs
    PREFIX "/i18n" BASE "${CMAKE_CURRENT_BINARY_DIR}" FILES ${ui_qm_files})
target_include_directories(floatingball-core PUBLIC ${FLOATINGBALL_INCLUDE_DIRS})
target_link_libraries(floatingball-core PUBLIC Qt6::Widgets Qt6::Network floatingball-release)

if(APPLE AND NOT IOS)
    target_sources(floatingball-core PRIVATE
        src/platform/macos/motionpreferences_mac.mm
        src/platform/macos/appdock_mac.mm
        src/platform/macos/appdock_ax_mac.mm
        src/platform/macos/appdock_windows_mac.mm
        src/platform/macos/systemstatus_mac.mm
        src/platform/macos/systemstatus_bluetooth_mac.mm
        src/platform/macos/systemstatus_media_mac.mm
        src/platform/macos/systemstatus_netbytes_mac.mm
        src/platform/macos/systemstatus_notif_mac.mm
        src/platform/macos/systemstatus_sensors_mac.mm
        src/platform/macos/panelbackdrop_mac.mm
        src/platform/macos/desktopactions_mac.mm
        src/platform/macos/foregroundaction_mac.mm
        src/platform/macos/display_brightness_mac.mm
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
        src/platform/linux/appdock_kwin.cpp
        src/platform/linux/appdock_linux_windows.cpp
        src/platform/linux/nmcliactions_linux.cpp
        src/platform/linux/systemstatus_linux_metrics.cpp
        src/platform/linux/systemstatus_linux_services.cpp
        src/platform/linux/systemstatus_linux_tray.cpp
        src/platform/linux/display_brightness_linux.cpp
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
        target_sources(floatingball-core PRIVATE src/platform/linux/appdock_x11.cpp)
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
        src/platform/windows/appdock_win.cpp
        src/platform/windows/systemstatus_win.cpp
        src/platform/windows/windowsaudio.cpp
        src/platform/windows/windowsinput.cpp
        src/platform/windows/windowssurface.cpp
        src/platform/windows/windowssurface_qt.cpp
        src/platform/windows/display_brightness_win.cpp
        src/platform/windows/display_brightness_win_wmi.cpp
    )
    target_link_libraries(floatingball-core PUBLIC
        shell32 ole32 uuid user32 gdi32
        dxva2 wbemuuid oleaut32 dwmapi iphlpapi powrprof propsys
    )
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
    target_include_directories(floatingball-windows-logic-test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src/core)
    add_test(NAME windows-chords-and-volume COMMAND floatingball-windows-logic-test)

    add_executable(floatingball-windows-policy-test tests/windows/platform-policy-test.cpp)
    set_target_properties(floatingball-windows-policy-test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
    target_include_directories(floatingball-windows-policy-test PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src/core
        ${CMAKE_CURRENT_SOURCE_DIR}/src/core/generated
        ${CMAKE_CURRENT_SOURCE_DIR}/src/platform/windows)
    add_test(NAME windows-platform-policy COMMAND floatingball-windows-policy-test)

    add_executable(floatingball-instance-test tests/instance-test.cpp src/app/singleinstance.cpp)
    target_include_directories(floatingball-instance-test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src/app ${CMAKE_CURRENT_SOURCE_DIR}/src/core)
    target_link_libraries(floatingball-instance-test PRIVATE Qt6::Network)
    add_test(NAME single-instance-ipc COMMAND floatingball-instance-test)

    function(floatingball_add_check name source)
        add_executable(floatingball-${name}-test ${source})
        target_link_libraries(floatingball-${name}-test PRIVATE floatingball-core)
        add_test(NAME ${name} COMMAND floatingball-${name}-test ${ARGN})
        set_tests_properties(${name} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 45)
    endfunction()

    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    add_test(NAME spec-codegen-check COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_CURRENT_SOURCE_DIR}/spec/codegen.py" --check)
    floatingball_add_check(spec-conformance tests/spec-conformance-test.cpp
        "${CMAKE_CURRENT_SOURCE_DIR}/spec/conformance")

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

    get_property(floatingball_all_tests DIRECTORY PROPERTY TESTS)
    set_property(TEST ${floatingball_all_tests} APPEND PROPERTY ENVIRONMENT
        "FLOATINGBALL_TEST_NO_HARDWARE=1")
endif()
