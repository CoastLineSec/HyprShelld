foreach(required IN ITEMS
    CMAKE_EXECUTABLE
    BUILD_DIRECTORY
    STAGE_DIRECTORY
    INSTALL_PREFIX
    INSTALL_BINDIR
    INSTALL_LIBDIR
    INSTALL_LIBEXECDIR
    INSTALL_DATADIR
    INSTALL_QMLDIR
    INSTALL_SYSTEMD_UNIT_DIR
    INSTALL_EDS_CREDENTIAL_MODULE_DIR
    QML_EXECUTABLE
    DBUS_RUN_SESSION
    BUSCTL
    DBUS_CONFIG
    MODULE_PROBE
    DESKTOP_FILE_VALIDATE
    SETTINGS_SMOKE_EXECUTABLE
    SETTINGS_DESKTOP_ID
    PROJECT_SOURCE_DIRECTORY
    PROJECT_BINARY_DIRECTORY
)
    if(NOT DEFINED ${required} OR "${${required}}" STREQUAL "")
        message(FATAL_ERROR "Missing required argument: ${required}")
    endif()
endforeach()

file(REMOVE_RECURSE "${STAGE_DIRECTORY}")
file(MAKE_DIRECTORY "${STAGE_DIRECTORY}")

# Model an in-place installation over the old service, activation and bar files.
set(shell_bus_names
    org.hyprshelld.Config1
    org.hyprshelld.ComponentManager1
    org.hyprshelld.Compositor1
    org.hyprshelld.Search1
    org.hyprshelld.Color1
)
set(moved_bar_assets
    BarSurface.qml
    HyprlandWorkspaceSource.qml
    HyprlandSocketRequest.qml
    HyprlandEventStream.qml
    HyprlandWorkspaceProtocol.js
    WorkspaceProjection.js
    components/BarComponentHost.qml
    components/BuiltinComponentFactory.qml
    components/ComponentFactory.qml
    components/DeclarativeComponentFactory.qml
    components/LauncherButtonComponent.qml
    components/TimeComponent.qml
    components/WorkspaceSwitcherComponent.qml
)
set(preinstalled_obsolete_files
    "${STAGE_DIRECTORY}${INSTALL_BINDIR}/hyprshelld-launchd"
    "${STAGE_DIRECTORY}${INSTALL_SYSTEMD_UNIT_DIR}/hyprshelld-launchd.service"
    "${STAGE_DIRECTORY}${INSTALL_SYSTEMD_UNIT_DIR}/hyprshelld.target.wants/hyprshelld-launchd.service"
    "${STAGE_DIRECTORY}${INSTALL_DATADIR}/dbus-1/services/org.hyprshelld.Launcher1.service"
    "${STAGE_DIRECTORY}${INSTALL_DATADIR}/hyprshelld/dbus/org.hyprshelld.Launcher1.xml"
)
foreach(name IN LISTS shell_bus_names)
    list(APPEND preinstalled_obsolete_files "${STAGE_DIRECTORY}${INSTALL_DATADIR}/dbus-1/services/${name}.service")
endforeach()
foreach(asset IN ITEMS ${moved_bar_assets} LauncherSurface.qml LauncherSurfaceRouter.qml)
    list(APPEND preinstalled_obsolete_files "${STAGE_DIRECTORY}${INSTALL_DATADIR}/hyprshelld/surfaced/${asset}")
endforeach()
foreach(path IN LISTS preinstalled_obsolete_files)
    cmake_path(GET path PARENT_PATH parent)
    file(MAKE_DIRECTORY "${parent}")
    file(WRITE "${path}" "obsolete test artifact\n")
endforeach()
set(activation_symlink "${STAGE_DIRECTORY}${INSTALL_DATADIR}/dbus-1/services/org.hyprshelld.Color1.service")
set(bar_symlink "${STAGE_DIRECTORY}${INSTALL_DATADIR}/hyprshelld/surfaced/BarSurface.qml")
set(obsolete_symlink_target "${STAGE_DIRECTORY}/obsolete-symlink-target")
file(WRITE "${obsolete_symlink_target}" "keep this file\n")
foreach(path IN ITEMS "${activation_symlink}" "${bar_symlink}")
    file(REMOVE "${path}")
    file(CREATE_LINK "${obsolete_symlink_target}" "${path}" SYMBOLIC)
endforeach()

set(install_command "${CMAKE_EXECUTABLE}" --install "${BUILD_DIRECTORY}")
if(DEFINED BUILD_CONFIG AND NOT "${BUILD_CONFIG}" STREQUAL "")
    list(APPEND install_command --config "${BUILD_CONFIG}")
endif()

execute_process(
    COMMAND
        "${CMAKE_EXECUTABLE}"
        -E
        env
        "DESTDIR=${STAGE_DIRECTORY}"
        ${install_command}
    RESULT_VARIABLE result
    OUTPUT_VARIABLE output
    ERROR_VARIABLE error
    TIMEOUT 30
)
if(NOT result EQUAL 0)
    message(FATAL_ERROR
        "Staged installation failed\nstdout:\n${output}\nstderr:\n${error}"
    )
endif()

set(bin_root "${STAGE_DIRECTORY}${INSTALL_BINDIR}")
set(lib_root "${STAGE_DIRECTORY}${INSTALL_LIBDIR}")
set(libexec_root "${STAGE_DIRECTORY}${INSTALL_LIBEXECDIR}")
set(data_root "${STAGE_DIRECTORY}${INSTALL_DATADIR}")
set(qml_root "${STAGE_DIRECTORY}${INSTALL_QMLDIR}")
set(systemd_root "${STAGE_DIRECTORY}${INSTALL_SYSTEMD_UNIT_DIR}")

# Qualification binaries must stay out of the desktop even when built.
file(GLOB_RECURSE worker_fixtures LIST_DIRECTORIES false
    "${STAGE_DIRECTORY}/hyprshelld-worker-runner"
    "${STAGE_DIRECTORY}/hyprshelld-worker-calculation")
if(worker_fixtures)
    message(FATAL_ERROR "Worker qualification fixtures reached the installation: ${worker_fixtures}")
endif()

set(required_files
    "${STAGE_DIRECTORY}${INSTALL_PREFIX}/lib/firewalld/zones/hyprshelld.xml"
    "${STAGE_DIRECTORY}${INSTALL_EDS_CREDENTIAL_MODULE_DIR}/libhyprshelld-credentials.so"
    "${data_root}/doc/hyprshelld/README.md"
    "${data_root}/doc/hyprshelld/docs/index.md"
    "${data_root}/doc/hyprshelld/examples/components/unit-converter/manifest.json"
    "${data_root}/doc/hyprshelld/examples/components/unit-converter/payload/widget.json"
    "${data_root}/doc/hyprshelld/docs/emaild.md"
    "${data_root}/doc/hyprshelld/docs/assets/showcase/hero.png"
    "${data_root}/doc/hyprshelld/docs/assets/showcase/quiet-peaks.webp"
    "${data_root}/doc/hyprshelld/docs/assets/showcase/quiet-peaks.png"
    "${data_root}/doc/hyprshelld/docs/tour.md"
    "${data_root}/doc/hyprshelld/docs/assets/guides/README.md"
    "${data_root}/doc/hyprshelld/data/branding/hyprshelld-logo.png"
    "${data_root}/doc/hyprshelld/data/branding/OFL-Manrope.txt"
    "${data_root}/doc/hyprshelld/data/wallpaper/backgrounds/quiet-peaks-light.png"
    "${data_root}/doc/hyprshelld/data/wallpaper/backgrounds/quiet-peaks-dark.png"
    "${data_root}/doc/hyprshelld/tools/reference/README.md"
    "${data_root}/doc/hyprshelld/tools/reference/online-accounts-consumer-contract.md"
    "${data_root}/doc/hyprshelld/tools/reference/online-accounts-requirement-coverage.md"
    "${data_root}/doc/hyprshelld/tools/reference/emaild-requirement-coverage.md"
    "${data_root}/doc/hyprshelld/packaging/arch/PKGBUILD.in"
    "${bin_root}/hyprshelld"
    "${bin_root}/hyprshelld-session-start"
    "${libexec_root}/hyprshelld/hyprshelld-session-verify"
    "${libexec_root}/hyprshelld/hyprshelld-auth-agent"
    "${bin_root}/hyprshelld-configd"
    "${bin_root}/hyprshelld-componentd"
    "${bin_root}/hyprshelld-compositord"
    "${bin_root}/hyprshelld-searchd"
    "${bin_root}/hyprshelld-colord"
    "${bin_root}/hyprshelld-themed"
    "${libexec_root}/hyprshelld/hyprshelld-notificationd"
    "${libexec_root}/hyprshelld/hyprshelld-trayd"
    "${libexec_root}/hyprshelld/hyprshelld-audiod"
    "${bin_root}/hyprshelld-accountsd"
    "${libexec_root}/hyprshelld/hyprshelld-agenda-read"
    "${libexec_root}/hyprshelld/hyprshelld-agenda-edit"
    "${bin_root}/hyprshelld-calendard"
    "${bin_root}/hyprshelld-email"
    "${bin_root}/hyprshelld-contacts"
    "${bin_root}/hyprshelld-files"
    "${bin_root}/hyprshelld-notepadd"
    "${bin_root}/hyprshelld-weather"
    "${bin_root}/hyprshelld-clock"
    "${bin_root}/hyprshelld-calculatord"
    "${bin_root}/hyprshelld-filesd"
    "${bin_root}/hyprshelld-emaild"
    "${bin_root}/hyprshelld-contactsd"
    "${bin_root}/hyprshelld-weatherd"
    "${bin_root}/hyprshelld-clockd"
    "${bin_root}/hyprshelld-colors"
    "${bin_root}/hyprshelld-settings"
    "${bin_root}/hyprshelld-lock"
    "${libexec_root}/hyprshelld/hyprshelld-lock-hint"
    "${libexec_root}/hyprshelld/hyprshelld-lock-prepare"
    "${libexec_root}/hyprshelld/hyprshelld-lock-clock"
    "${libexec_root}/hyprshelld/hyprshelld-lock-notification"
    "${libexec_root}/hyprshelld/hyprshelld-lock-control"
    "${libexec_root}/hyprshelld/hyprshelld-idle"
    "${data_root}/hyprshelld/dbus/org.hyprshelld.IdleLock1.xml"
    "${systemd_root}/hyprshelld-hypridle.service"
    "${data_root}/hyprshelld/lock-login/hyprlock-fallback.conf"
    "${data_root}/doc/hyprshelld/docs/lock-login.md"
    "${bin_root}/hyprshelld-wallpaper-image"
    "${libexec_root}/hyprshelld/hyprshelld-wallpaper-ipc-worker"
    "${data_root}/hyprshelld/wallpaper/hyprpaper.conf"
    "${data_root}/hyprshelld/wallpaper/backgrounds/quiet-peaks-light.png"
    "${data_root}/hyprshelld/wallpaper/backgrounds/quiet-peaks-dark.png"
    "${data_root}/hyprshelld/dbus/org.hyprshelld.Wallpaper1.xml"
    "${data_root}/licenses/hyprshelld/hyprpaper_core.xml"
    "${data_root}/licenses/hyprshelld/hyprland-lock-notify-v1.xml"
    "${data_root}/licenses/hyprshelld/jwt-cpp/LICENSE"
    "${data_root}/licenses/hyprshelld/jwt-cpp/LICENSE.picojson"
    "${libexec_root}/hyprshelld/hyprshelld-network-usage"
    "${libexec_root}/hyprshelld/hyprshelld-ap-isolate"
    "${libexec_root}/hyprshelld/hyprshelld-network-sharing"
    "${libexec_root}/hyprshelld/hyprshelld-iwd-enroll"
    "${libexec_root}/hyprshelld/hyprshelld-incoming-firewall"
    "${libexec_root}/hyprshelld/incoming_rules.py"
    "${libexec_root}/hyprshelld/sharing/common.py"
    "${libexec_root}/hyprshelld/sharing/tunnels.py"
    "${libexec_root}/hyprshelld/sharing/hotspot.py"
    "${systemd_root}/hyprshelld-network-usage-expire.timer"
    "${systemd_root}/hyprshelld-network-usage-expire.service"
    "${systemd_root}/hyprshelld-network-usage.service"
    "${lib_root}/systemd/system/hyprshelld-network-sharing@.service"
    "${lib_root}/systemd/system/hyprshelld-incoming-firewall.service"
    "${data_root}/polkit-1/actions/org.hyprshelld.network-sharing.policy"
    "${data_root}/polkit-1/actions/org.hyprshelld.network-enroll.policy"
    "${data_root}/polkit-1/actions/org.hyprshelld.incoming-firewall.policy"
    "${data_root}/dbus-1/system-services/org.hyprshelld.IncomingFirewall1.service"
    "${data_root}/dbus-1/system.d/org.hyprshelld.IncomingFirewall1.conf"
    "${lib_root}/firewalld/zones/hs-hotspot.xml"
    "${lib_root}/firewalld/policies/hs-hotspot-fwd.xml"
    "${lib_root}/firewalld/ipsets/hsd_home_inet.xml"
    "${lib_root}/firewalld/ipsets/hsd_home_inet6.xml"
    "${lib_root}/firewalld/ipsets/hsd_public_inet.xml"
    "${lib_root}/firewalld/ipsets/hsd_public_inet6.xml"
    "${lib_root}/firewalld/ipsets/hsd_work_inet.xml"
    "${lib_root}/firewalld/ipsets/hsd_work_inet6.xml"
    "${lib_root}/firewalld/ipsets/hsd_hyprshelld_inet.xml"
    "${lib_root}/firewalld/ipsets/hsd_hyprshelld_inet6.xml"
    "${qml_root}/HyprShelld/UI/ActiveWindowPanel.qml"
    "${qml_root}/HyprShelld/UI/MonitorMiniGraph.qml"
    "${qml_root}/HyprShelld/UI/KeyboardLayoutButton.qml"
    "${qml_root}/HyprShelld/UI/KeyboardLayoutPanel.qml"
    "${qml_root}/HyprShelld/UI/KeepAwakeButton.qml"
    "${qml_root}/HyprShelld/UI/KeepAwakePanel.qml"
    "${qml_root}/HyprShelld/UI/NightLightButton.qml"
    "${qml_root}/HyprShelld/UI/NightLightPanel.qml"
    "${qml_root}/HyprShelld/UI/ScratchPadButton.qml"
    "${qml_root}/HyprShelld/UI/ScratchPadPanel.qml"
    "${qml_root}/HyprShelld/UI/SystemMonitorButton.qml"
    "${qml_root}/HyprShelld/UI/LogicalCpuGrid.qml"
    "${qml_root}/HyprShelld/UI/MemoryDetails.qml"
    "${qml_root}/HyprShelld/UI/DriveHealth.qml"
    "${qml_root}/HyprShelld/UI/SensorReadouts.qml"
    "${qml_root}/HyprShelld/UI/TopApplications.qml"
    "${qml_root}/HyprShelld/UI/StorageReadouts.qml"
    "${qml_root}/HyprShelld/UI/GpuReadouts.qml"
    "${qml_root}/HyprShelld/UI/VirtualMachineReadouts.qml"
    "${qml_root}/HyprShelld/UI/MonitorSectionHeader.qml"
    "${qml_root}/HyprShelld/UI/SystemMonitorPanel.qml"
    "${qml_root}/HyprShelld/UI/PerformanceGraph.qml"
    "${qml_root}/HyprShelld/UI/ActiveWindowWidget.qml"
    "${qml_root}/HyprShelld/UI/MediaSession.qml"
    "${qml_root}/HyprShelld/UI/MediaButton.qml"
    "${qml_root}/HyprShelld/UI/MediaArtwork.qml"
    "${qml_root}/HyprShelld/UI/MediaGlyph.qml"
    "${qml_root}/HyprShelld/UI/MediaPanel.qml"
    "${qml_root}/HyprShelld/UI/EnterpriseWifiForm.qml"
    "${qml_root}/HyprShelld/UI/NetworkTraffic.js"
    "${qml_root}/HyprShelld/UI/NetworkTrafficChart.qml"
    "${qml_root}/HyprShelld/UI/NetworkTrafficPanel.qml"
    "${qml_root}/HyprShelld/UI/NetworkSharingQuick.qml"
    "${data_root}/hyprshelld/bard/NotificationPlacement.qml"
    "${data_root}/hyprshelld/bard/NotificationCorner.qml"
    "${data_root}/hyprshelld/bard/IncomingFirewallPrompt.qml"
    "${data_root}/hyprshelld/bard/IncomingFirewallRequests.qml"
    "${libexec_root}/hyprshelld/hyprshelld-nm-profile"
    "${libexec_root}/hyprshelld/hyprshelld-network-profile"
    "${data_root}/polkit-1/actions/org.hyprshelld.network.policy"
    "${data_root}/polkit-1/actions/org.hyprshelld.nm-profile.policy"
    "${lib_root}/systemd/system/hyprshelld-nm-preview@.service"
    "${libexec_root}/hyprshelld/hyprshelld-converter-runner"
    "${libexec_root}/hyprshelld/hyprshelld-temperature-convert"
    "${libexec_root}/hyprshelld/hyprshelld-component-inspector"
    "${libexec_root}/hyprshelld/hyprshelld-extract"
    "${lib_root}/libhyprshelld-client.so"
    "${lib_root}/libhyprshelld-ui.so"
    "${systemd_root}/hyprshelld.target"
    "${systemd_root}/session-hyprshelld.slice"
    "${systemd_root}/session-hyprshelld-components.slice"
    "${systemd_root}/hyprshelld.service"
    "${systemd_root}/hyprshelld-auth-agent.service"
    "${systemd_root}/hyprshelld-configd.service"
    "${systemd_root}/hyprshelld-componentd.service"
    "${systemd_root}/hyprshelld-compositord.service"
    "${systemd_root}/hyprshelld-searchd.service"
    "${systemd_root}/hyprshelld-colord.service"
    "${systemd_root}/hyprshelld-themed.service"
    "${systemd_root}/hyprshelld-accountsd.service"
    "${systemd_root}/hyprshelld-calendard.service"
    "${systemd_root}/hyprshelld-email.service"
    "${systemd_root}/hyprshelld-contacts.service"
    "${systemd_root}/hyprshelld-files.service"
    "${systemd_root}/hyprshelld-notepadd.service"
    "${systemd_root}/hyprshelld-weather.service"
    "${systemd_root}/hyprshelld-clock.service"
    "${systemd_root}/hyprshelld-calculatord.service"
    "${systemd_root}/hyprshelld-filesd.timer"
    "${systemd_root}/hyprshelld-filesd.service"
    "${systemd_root}/hyprshelld-emaild.service"
    "${systemd_root}/hyprshelld-contactsd.service"
    "${systemd_root}/hyprshelld-weatherd.service"
    "${systemd_root}/hyprshelld-clockd.service"
    "${systemd_root}/hyprshelld-notificationd.service"
    "${systemd_root}/hyprshelld-bard.service"
    "${systemd_root}/hyprshelld-launcherd.service"
    "${systemd_root}/hyprshelld-dockd.service"
    "${systemd_root}/hyprshelld-trayd.service"
    "${systemd_root}/hyprshelld-audiod.service"
    "${systemd_root}/hyprshelld-surfaced.service"
    "${systemd_root}/hyprshelld-hyprpaper.service"
    "${systemd_root}/hyprshelld-lock.service"
    "${systemd_root}/hyprshelld-lock-hint.service"
    "${data_root}/dbus-1/services/org.hyprshelld.Accounts1.service"
    "${data_root}/dbus-1/services/org.hyprshelld.Email1.service"
    "${data_root}/dbus-1/services/org.hyprshelld.Contacts1.service"
    "${data_root}/dbus-1/services/org.hyprshelld.Weather1.service"
    "${data_root}/dbus-1/services/org.hyprshelld.Clock1.service"
    "${data_root}/applications/${SETTINGS_DESKTOP_ID}.desktop"
    "${data_root}/applications/io.github.CoastLineSec.HyprShelld.Calendard.desktop"
    "${data_root}/applications/io.github.CoastLineSec.HyprShelld.Email.desktop"
    "${data_root}/applications/io.github.CoastLineSec.HyprShelld.Contacts.desktop"
    "${data_root}/applications/io.github.CoastLineSec.HyprShelld.Files.desktop"
    "${data_root}/applications/io.github.CoastLineSec.HyprShelld.Notepadd.desktop"
    "${data_root}/applications/io.github.CoastLineSec.HyprShelld.Weather.desktop"
    "${data_root}/applications/io.github.CoastLineSec.HyprShelld.Clock.desktop"
    "${data_root}/applications/io.github.CoastLineSec.HyprShelld.Calculator.desktop"
    "${data_root}/hyprshelld/components/io.github.coastlinesec.hyprshelld.calendard/manifest.json"
    "${data_root}/hyprshelld/components/io.github.coastlinesec.hyprshelld.calendard/settings.schema.json"
    "${data_root}/hyprshelld/components/io.github.coastlinesec.hyprshelld.emaild/manifest.json"
    "${data_root}/hyprshelld/components/io.github.coastlinesec.hyprshelld.contactsd/manifest.json"
    "${data_root}/hyprshelld/components/io.github.coastlinesec.hyprshelld.files/manifest.json"
    "${data_root}/hyprshelld/components/io.github.coastlinesec.hyprshelld.notepadd/manifest.json"
    "${data_root}/hyprshelld/components/io.github.coastlinesec.hyprshelld.weatherd/manifest.json"
    "${data_root}/hyprshelld/components/io.github.coastlinesec.hyprshelld.clockd/manifest.json"
    "${data_root}/hyprshelld/components/io.github.coastlinesec.hyprshelld.calculatord/manifest.json"
    "${data_root}/hyprshelld/components/io.github.coastlinesec.hyprshelld.emaild/settings.schema.json"
    "${data_root}/hyprshelld/components/io.github.coastlinesec.hyprshelld.contactsd/settings.schema.json"
    "${data_root}/hyprshelld/components/io.github.coastlinesec.hyprshelld.files/settings.schema.json"
    "${data_root}/hyprshelld/components/io.github.coastlinesec.hyprshelld.notepadd/settings.schema.json"
    "${data_root}/hyprshelld/components/io.github.coastlinesec.hyprshelld.weatherd/settings.schema.json"
    "${data_root}/hyprshelld/components/io.github.coastlinesec.hyprshelld.clockd/settings.schema.json"
    "${data_root}/hyprshelld/components/io.github.coastlinesec.hyprshelld.calculatord/settings.schema.json"
    "${data_root}/mime/packages/org.hyprshelld.component.xml"
    "${data_root}/hyprshelld/components/io.github.coastlinesec.hyprshelld.launcher/manifest.json"
    "${data_root}/hyprshelld/components/io.github.coastlinesec.hyprshelld.notifications/manifest.json"
    "${data_root}/hyprshelld/components/io.github.coastlinesec.hyprshelld.network/manifest.json"
    "${data_root}/hyprshelld/components/io.github.coastlinesec.hyprshelld.network/settings.schema.json"
    "${data_root}/hyprshelld/components/io.github.coastlinesec.hyprshelld.active-window/manifest.json"
    "${data_root}/hyprshelld/components/io.github.coastlinesec.hyprshelld.privacy-indicator/manifest.json"
    "${data_root}/hyprshelld/components/io.github.coastlinesec.hyprshelld.keyboard-layout/manifest.json"
    "${data_root}/hyprshelld/components/io.github.coastlinesec.hyprshelld.keep-awake/manifest.json"
    "${data_root}/hyprshelld/components/io.github.coastlinesec.hyprshelld.night-light/manifest.json"
    "${data_root}/hyprshelld/components/io.github.coastlinesec.hyprshelld.scratch-pad/manifest.json"
    "${data_root}/hyprshelld/components/io.github.coastlinesec.hyprshelld.weather/manifest.json"
    "${data_root}/hyprshelld/components/io.github.coastlinesec.hyprshelld.system-monitor/manifest.json"
    "${data_root}/hyprshelld/components/io.github.coastlinesec.hyprshelld.active-window/settings.schema.json"
    "${data_root}/hyprshelld/components/io.github.coastlinesec.hyprshelld.privacy-indicator/settings.schema.json"
    "${data_root}/hyprshelld/components/io.github.coastlinesec.hyprshelld.keyboard-layout/settings.schema.json"
    "${data_root}/hyprshelld/components/io.github.coastlinesec.hyprshelld.keep-awake/settings.schema.json"
    "${data_root}/hyprshelld/components/io.github.coastlinesec.hyprshelld.night-light/settings.schema.json"
    "${data_root}/hyprshelld/components/io.github.coastlinesec.hyprshelld.scratch-pad/settings.schema.json"
    "${data_root}/hyprshelld/components/io.github.coastlinesec.hyprshelld.weather/settings.schema.json"
    "${data_root}/hyprshelld/components/io.github.coastlinesec.hyprshelld.system-monitor/settings.schema.json"
    "${data_root}/hyprshelld/components/io.github.coastlinesec.hyprshelld.media/manifest.json"
    "${data_root}/hyprshelld/components/io.github.coastlinesec.hyprshelld.media/settings.schema.json"
    "${data_root}/hyprshelld/components/io.github.coastlinesec.hyprshelld.bluetooth/manifest.json"
    "${data_root}/hyprshelld/components/io.github.coastlinesec.hyprshelld.bluetooth/settings.schema.json"
    "${data_root}/hyprshelld/components/io.github.coastlinesec.hyprshelld.power/manifest.json"
    "${data_root}/hyprshelld/components/io.github.coastlinesec.hyprshelld.power/settings.schema.json"
    "${data_root}/hyprshelld/components/io.github.coastlinesec.hyprshelld.system-tray/manifest.json"
    "${data_root}/hyprshelld/components/io.github.coastlinesec.hyprshelld.audio/manifest.json"
    "${data_root}/hyprshelld/components/io.github.coastlinesec.hyprshelld.audio/settings.schema.json"
    "${data_root}/hyprshelld/components/io.github.coastlinesec.hyprshelld.microphone/manifest.json"
    "${data_root}/hyprshelld/components/io.github.coastlinesec.hyprshelld.microphone/settings.schema.json"
    "${data_root}/hyprshelld/components/io.github.coastlinesec.hyprshelld.time/manifest.json"
    "${data_root}/hyprshelld/components/io.github.coastlinesec.hyprshelld.time/settings.schema.json"
    "${data_root}/hyprshelld/components/io.github.coastlinesec.hyprshelld.workspace-switcher/manifest.json"
    "${data_root}/hyprshelld/components/io.github.coastlinesec.hyprshelld.workspace-switcher/settings.schema.json"
    "${data_root}/hyprshelld/defaults/components.json"
    "${data_root}/hyprshelld/defaults/hyprland.json"
    "${data_root}/hyprshelld/defaults/hyprland-template.json"
    "${data_root}/hyprshelld/dbus/org.hyprshelld.ComponentRuntime1.xml"
    "${data_root}/hyprshelld/dbus/org.hyprshelld.PluginPermissions1.xml"
    "${data_root}/hyprshelld/dbus/org.hyprshelld.Compositor1.xml"
    "${data_root}/hyprshelld/dbus/org.hyprshelld.Compositor2.xml"
    "${data_root}/hyprshelld/dbus/org.hyprshelld.Search1.xml"
    "${data_root}/hyprshelld/dbus/org.hyprshelld.Color1.xml"
    "${data_root}/hyprshelld/dbus/org.hyprshelld.Theme1.xml"
    "${data_root}/hyprshelld/dbus/org.hyprshelld.Tray1.xml"
    "${data_root}/hyprshelld/dbus/org.hyprshelld.Audio1.xml"
    "${data_root}/hyprshelld/dbus/org.hyprshelld.Microphone1.xml"
    "${data_root}/hyprshelld/dbus/org.hyprshelld.Accounts1.xml"
    "${data_root}/hyprshelld/dbus/org.hyprshelld.Email1.xml"
    "${data_root}/hyprshelld/dbus/org.hyprshelld.Accounts.Contacts1.xml"
    "${data_root}/hyprshelld/dbus/org.hyprshelld.Contacts1.xml"
    "${data_root}/hyprshelld/dbus/org.hyprshelld.Weather1.xml"
    "${data_root}/hyprshelld/dbus/org.hyprshelld.Clock1.xml"
    "${data_root}/hyprshelld/dbus/org.hyprshelld.ContactsApp1.xml"
    "${data_root}/hyprshelld/dbus/org.hyprshelld.FilesApp1.xml"
    "${data_root}/hyprshelld/dbus/org.hyprshelld.Notepadd1.xml"
    "${data_root}/hyprshelld/dbus/org.hyprshelld.WeatherApp1.xml"
    "${data_root}/hyprshelld/dbus/org.hyprshelld.ClockApp1.xml"
    "${data_root}/hyprshelld/dbus/org.hyprshelld.CalculatorApp1.xml"
    "${data_root}/hyprshelld/dbus/org.hyprshelld.Files1.xml"
    "${data_root}/hyprshelld/hyprland/action-catalog-v1.json"
    "${data_root}/hyprshelld/hyprland/action-catalog-v2.json"
    "${data_root}/hyprshelld/hyprland/config-catalog-v1.json"
    "${data_root}/hyprshelld/hyprland/config-catalog-v2.json"
    "${data_root}/hyprshelld/hyprland/source-manifest-v2.json"
    "${data_root}/hyprshelld/schemas/components/v1/manifest.schema.json"
    "${data_root}/hyprshelld/schemas/components/v1/integrity.schema.json"
    "${data_root}/hyprshelld/schemas/components/v1/settings.schema.json"
    "${data_root}/hyprshelld/schemas/components/v1/declarative.schema.json"
    "${data_root}/hyprshelld/schemas/components/v1/surface-plan.schema.json"
    "${data_root}/hyprshelld/schemas/hyprland/v1/action-catalog.schema.json"
    "${data_root}/hyprshelld/schemas/hyprland/v1/catalog.schema.json"
    "${data_root}/hyprshelld/schemas/hyprland/v1/config.schema.json"
    "${data_root}/hyprshelld/schemas/hyprland/v1/generation-manifest.schema.json"
    "${data_root}/hyprshelld/schemas/hyprland/v1/source-manifest.schema.json"
    "${data_root}/hyprshelld/schemas/hyprland/v2/action-catalog.schema.json"
    "${data_root}/hyprshelld/schemas/hyprland/v2/catalog.schema.json"
    "${data_root}/hyprshelld/schemas/hyprland/v2/config.schema.json"
    "${data_root}/hyprshelld/schemas/hyprland/v2/config-template.schema.json"
    "${data_root}/hyprshelld/schemas/hyprland/v2/generation-manifest.schema.json"
    "${data_root}/hyprshelld/schemas/hyprland/v2/source-manifest.schema.json"
    "${data_root}/hyprshelld/bard/shell.qml"
    "${data_root}/hyprshelld/bard/KeyboardLayoutSource.qml"
    "${data_root}/hyprshelld/bard/KeyboardLayoutProtocol.js"
    "${data_root}/hyprshelld/bard/SettingsLaunch.js"
    "${data_root}/hyprshelld/bard/components/ActiveWindowComponent.qml"
    "${data_root}/hyprshelld/bard/ConnectedFrame.qml"
    "${data_root}/hyprshelld/bard/OverviewGrid.qml"
    "${data_root}/hyprshelld/bard/OverviewSurface.qml"
    "${data_root}/hyprshelld/bard/BarPopoutFocus.qml"
    "${data_root}/hyprshelld/bard/BarPopoutSurface.qml"
    "${data_root}/hyprshelld/bard/BarRevealInput.qml"
    "${data_root}/hyprshelld/bard/BarRevealSurface.qml"
    "${data_root}/hyprshelld/bard/BarRevealLease.qml"
    "${data_root}/hyprshelld/bard/BarStartupReveal.qml"
    "${data_root}/hyprshelld/bard/FrameDockOutputs.qml"
    "${data_root}/hyprshelld/bard/LauncherRequest.qml"
    "${data_root}/hyprshelld/launcherd/shell.qml"
    "${data_root}/hyprshelld/dockd/shell.qml"
    "${data_root}/hyprshelld/dockd/DockSurface.qml"
    "${data_root}/hyprshelld/dockd/DockAppButton.qml"
    "${data_root}/hyprshelld/dockd/DockPinDragArea.qml"
    "${data_root}/hyprshelld/dockd/DockPinMenu.qml"
    "${data_root}/hyprshelld/dockd/DockRevealSurface.qml"
    "${data_root}/hyprshelld/surfaced/shell.qml"
    "${data_root}/hyprshelld/surfaced/ColorPickerSurface.qml"
    "${data_root}/hyprshelld/surfaced/AudioOsd.qml"
    "${data_root}/hyprshelld/surfaced/WallpaperTransitionRouter.qml"
    "${data_root}/hyprshelld/surfaced/WallpaperTransitionSurface.qml"
    "${data_root}/hyprshelld/surfaced/WallpaperTransitionRouting.js"
    "${data_root}/hyprshelld/launcherd/LauncherSurface.qml"
    "${data_root}/hyprshelld/launcherd/LauncherSurfaceRouter.qml"
    "${qml_root}/HyprShelld/Dock/qmldir"
    "${qml_root}/HyprShelld/Dock/PanelWindowTracker.qml"
    "${qml_root}/HyprShelld/Dock/PanelOverlap.js"
    "${qml_root}/HyprShelld/Dock/DockApplications.qml"
    "${qml_root}/HyprShelld/Dock/HyprlandSocketRequest.qml"
    "${qml_root}/HyprShelld/Dock/HyprlandWorkspaceSource.qml"
    "${qml_root}/HyprShelld/Dock/HyprlandEventStream.qml"
    "${qml_root}/HyprShelld/Dock/BarRevealInput.qml"
    "${qml_root}/HyprShelld/Dock/HyprlandWorkspaceProtocol.js"
    "${qml_root}/HyprShelld/Dock/WorkspaceProjection.js"
    "${qml_root}/HyprShelld/Dock/DockApplicationModel.js"
    "${qml_root}/HyprShelld/Client/qmldir"
    "${qml_root}/HyprShelld/Client/hyprshelld-client.qmltypes"
    "${qml_root}/HyprShelld/Client/libhyprshelld-clientplugin.so"
    "${qml_root}/HyprShelld/UI/qmldir"
    "${qml_root}/HyprShelld/UI/hyprshelld-ui.qmltypes"
    "${qml_root}/HyprShelld/UI/libhyprshelld-uiplugin.so"
    "${qml_root}/HyprShelld/UI/BluetoothSelection.js"
    "${qml_root}/HyprShelld/UI/BluetoothButton.qml"
    "${qml_root}/HyprShelld/UI/BluetoothIcon.qml"
    "${qml_root}/HyprShelld/UI/BluetoothControls.qml"
    "${qml_root}/HyprShelld/UI/BluetoothPrivacy.qml"
    "${qml_root}/HyprShelld/UI/BluetoothDiscovery.qml"
    "${qml_root}/HyprShelld/UI/BluetoothPairingPrompt.qml"
    "${qml_root}/HyprShelld/UI/BluetoothPairedDevices.qml"
    "${qml_root}/HyprShelld/UI/BluetoothDeviceManager.qml"
    "${qml_root}/HyprShelld/UI/BluetoothPanel.qml"
    "${qml_root}/HyprShelld/UI/Bar.qml"
    "${qml_root}/HyprShelld/UI/DockGeometry.qml"
    "${qml_root}/HyprShelld/UI/FrameGeometry.qml"
    "${qml_root}/HyprShelld/UI/FrameOutline.qml"
    "${qml_root}/HyprShelld/UI/FrameOutlinePath.js"
    "${qml_root}/HyprShelld/UI/NotificationButton.qml"
    "${qml_root}/HyprShelld/UI/SystemTrayWidget.qml"
    "${qml_root}/HyprShelld/UI/TrayArtwork.qml"
    "${qml_root}/HyprShelld/UI/TrayOrder.js"
    "${qml_root}/HyprShelld/UI/TrayButton.qml"
    "${qml_root}/HyprShelld/UI/TrayActions.qml"
    "${qml_root}/HyprShelld/UI/TrayPanel.qml"
    "${qml_root}/HyprShelld/UI/NotificationActions.qml"
    "${qml_root}/HyprShelld/UI/NotificationCenter.qml"
    "${qml_root}/HyprShelld/UI/TimeWidget.qml"
    "${qml_root}/HyprShelld/UI/BarWidgetFace.qml"
    "${qml_root}/HyprShelld/UI/BarIconReadout.qml"
    "${qml_root}/HyprShelld/UI/ControlMetrics.qml"
    "${qml_root}/HyprShelld/UI/ShellPalette.qml"
    "${qml_root}/HyprShelld/UI/ControlSurface.qml"
    "${qml_root}/HyprShelld/UI/ChoiceIndicator.qml"
    "${qml_root}/HyprShelld/UI/ShellSwitchIndicator.qml"
    "${qml_root}/HyprShelld/UI/ShellChoice.qml"
    "${qml_root}/HyprShelld/UI/ShellButton.qml"
    "${qml_root}/HyprShelld/UI/ShellSwitch.qml"
    "${qml_root}/HyprShelld/UI/ShellSwitchDelegate.qml"
    "${qml_root}/HyprShelld/UI/ShellSlider.qml"
    "${qml_root}/HyprShelld/UI/ShellComboBox.qml"
    "${qml_root}/HyprShelld/UI/ShellTextField.qml"
    "${qml_root}/HyprShelld/UI/ShellCheckBox.qml"
    "${qml_root}/HyprShelld/UI/ShellRadioButton.qml"
    "${qml_root}/HyprShelld/UI/ShellSpinBox.qml"
    "${qml_root}/HyprShelld/UI/ShellTextArea.qml"
    "${qml_root}/HyprShelld/UI/ShellTabButton.qml"
    "${qml_root}/HyprShelld/UI/ShellToolButton.qml"
    "${qml_root}/HyprShelld/UI/ShellItemDelegate.qml"
    "${qml_root}/HyprShelld/UI/ShellDialog.qml"
    "${qml_root}/HyprShelld/UI/ShellTime.qml"
    "${qml_root}/HyprShelld/UI/ColorPicker.qml"
    "${qml_root}/HyprShelld/UI/VolumeIndicator.qml"
    "${qml_root}/HyprShelld/UI/SpeakerIcon.qml"
    "${qml_root}/HyprShelld/UI/MicrophoneIcon.qml"
    "${qml_root}/HyprShelld/UI/NetworkButton.qml"
    "${qml_root}/HyprShelld/UI/NetworkIcon.qml"
    "${qml_root}/HyprShelld/UI/NetworkPanel.qml"
    "${qml_root}/HyprShelld/UI/WifiChooser.qml"
    "${qml_root}/HyprShelld/UI/HiddenWifiForm.qml"
    "${qml_root}/HyprShelld/UI/SavedWifiNetworks.qml"
    "${qml_root}/HyprShelld/UI/BarToolTip.qml"
    "${qml_root}/HyprShelld/UI/AudioButton.qml"
    "${qml_root}/HyprShelld/UI/AudioPanel.qml"
    "${qml_root}/HyprShelld/UI/PlaybackMixer.qml"
    "${qml_root}/HyprShelld/UI/BarHeightControl.qml"
    "${qml_root}/HyprShelld/UI/LauncherButton.qml"
    "${qml_root}/HyprShelld/UI/LauncherActionDrawer.qml"
    "${qml_root}/HyprShelld/UI/LauncherApplicationGrid.qml"
    "${qml_root}/HyprShelld/UI/LauncherApplicationTile.qml"
    "${qml_root}/HyprShelld/UI/LauncherCategoryPicker.qml"
    "${qml_root}/HyprShelld/UI/LauncherBusyIndicator.qml"
    "${qml_root}/HyprShelld/UI/LauncherFilterFeedback.qml"
    "${qml_root}/HyprShelld/UI/LauncherPanel.qml"
    "${qml_root}/HyprShelld/UI/SearchBarPanel.qml"
    "${qml_root}/HyprShelld/UI/SearchResultList.qml"
    "${qml_root}/HyprShelld/UI/SearchResultRow.qml"
    "${qml_root}/HyprShelld/UI/SearchResultSection.qml"
    "${qml_root}/HyprShelld/UI/SearchSourcePicker.qml"
    "${qml_root}/HyprShelld/UI/WorkspaceSwitcher.qml"
)

foreach(asset IN LISTS moved_bar_assets)
    list(APPEND required_files "${data_root}/hyprshelld/bard/${asset}")
endforeach()
foreach(path IN LISTS required_files)
    if(NOT EXISTS "${path}")
        message(FATAL_ERROR "Staged installation is missing: ${path}")
    endif()
endforeach()

if(EXISTS "${bin_root}/hyprshelld-area-fixture-coordinator")
    message(FATAL_ERROR "The test location provider must stay out of the installation")
endif()

# Quickshell isolates the dock from the bar's import root. Each imported
# script must be available next to the installed QML that loads it.
file(GLOB dock_sources "${qml_root}/HyprShelld/Dock/*.qml")
foreach(source IN LISTS dock_sources)
    file(STRINGS "${source}" scripts REGEX [=[^ *import "[^"]+[.]js"]=])
    foreach(script IN LISTS scripts)
        string(REGEX REPLACE [=[^ *import "([^"]+[.]js)".*]=] "\\1" filename "${script}")
        if(NOT EXISTS "${qml_root}/HyprShelld/Dock/${filename}")
            message(FATAL_ERROR "Missing dock script ${filename} imported by ${source}")
        endif()
    endforeach()
endforeach()

foreach(shell IN ITEMS bard dockd launcherd surfaced)
    file(STRINGS "${data_root}/hyprshelld/${shell}/shell.qml" shell_id REGEX "^//@ pragma ShellId ")
    if(NOT shell_id STREQUAL "//@ pragma ShellId hyprshelld-${shell}")
        message(FATAL_ERROR "Staged ${shell} must declare its own Quickshell runtime ID: ${shell_id}")
    endif()
endforeach()

set(staged_native_lock "${libexec_root}/hyprshelld/hyprshelld-hyprlock")
set(staged_native_license "${data_root}/licenses/hyprshelld/hyprlock.LICENSE")
if(DEFINED NATIVE_HYPRLOCK AND NOT "${NATIVE_HYPRLOCK}" STREQUAL "")
    foreach(path IN ITEMS "${staged_native_lock}" "${staged_native_license}")
        if(NOT EXISTS "${path}" OR IS_DIRECTORY "${path}" OR IS_SYMLINK "${path}")
            message(FATAL_ERROR "Selected native lock installation is missing a regular file: ${path}")
        endif()
    endforeach()
    file(SHA256 "${NATIVE_HYPRLOCK}" native_source_hash)
    file(SHA256 "${staged_native_lock}" native_installed_hash)
    if(NOT native_installed_hash STREQUAL native_source_hash)
        message(FATAL_ERROR "The installed native lock differs from the selected artifact")
    endif()
    file(SHA256 "${PROJECT_SOURCE_DIRECTORY}/packaging/native/hyprlock.LICENSE" native_license_hash)
    file(SHA256 "${staged_native_license}" installed_native_license_hash)
    if(NOT installed_native_license_hash STREQUAL native_license_hash)
        message(FATAL_ERROR "The installed native lock is missing its unchanged upstream license")
    endif()
    # This early-exit identity probe does not create a locker, connect to the
    # compositor, authenticate, or invoke the compiled action helper.
    execute_process(COMMAND "${staged_native_lock}" --hsd-controls-version
        RESULT_VARIABLE native_result OUTPUT_VARIABLE native_identity
        ERROR_VARIABLE native_error TIMEOUT 2)
    if(NOT native_result EQUAL 0 OR NOT native_identity STREQUAL
        "hyprshelld-native-controls-v1\n${INSTALL_LIBEXECDIR}/hyprshelld/hyprshelld-lock-control\n")
        message(FATAL_ERROR "The installed native lock has an incompatible controls version or helper path: ${native_error}")
    endif()
elseif(EXISTS "${staged_native_lock}" OR IS_SYMLINK "${staged_native_lock}"
    OR EXISTS "${staged_native_license}" OR IS_SYMLINK "${staged_native_license}")
    message(FATAL_ERROR "A stock-only installation unexpectedly includes a private native lock artifact")
endif()

foreach(appearance IN ITEMS light dark)
    set(wallpaper_name "quiet-peaks-${appearance}.png")
    file(SHA256
        "${PROJECT_SOURCE_DIRECTORY}/data/wallpaper/backgrounds/${wallpaper_name}"
        source_wallpaper_hash)
    file(SHA256
        "${data_root}/hyprshelld/wallpaper/backgrounds/${wallpaper_name}"
        installed_wallpaper_hash)
    if(NOT installed_wallpaper_hash STREQUAL source_wallpaper_hash)
        message(FATAL_ERROR "Staged built-in wallpaper differs from source: ${wallpaper_name}")
    endif()
endforeach()

foreach(path IN LISTS preinstalled_obsolete_files)
    if(EXISTS "${path}" OR IS_SYMLINK "${path}")
        message(FATAL_ERROR "Staged installation contains an obsolete HyprShelld artifact: ${path}")
    endif()
endforeach()
file(READ "${obsolete_symlink_target}" obsolete_symlink_contents)
if(NOT obsolete_symlink_contents STREQUAL "keep this file\n")
    message(FATAL_ERROR "Retiring old artifacts modified their symbolic link target")
endif()

function(verify_retired_directory_symlink ancestor obsolete_file)
    string(REPLACE "/" "-" fixture "${ancestor}")
    set(probe_stage "${STAGE_DIRECTORY}/${fixture}-symlink-stage")
    set(link "${probe_stage}${INSTALL_DATADIR}/hyprshelld/${ancestor}")
    set(target "${STAGE_DIRECTORY}/${fixture}-symlink-target")
    cmake_path(GET link PARENT_PATH parent)
    file(MAKE_DIRECTORY "${parent}" "${target}")
    file(WRITE "${target}/${obsolete_file}" "keep this file\n")
    file(CREATE_LINK "${target}" "${link}" SYMBOLIC)

    execute_process(
        COMMAND "${CMAKE_EXECUTABLE}" -E env "DESTDIR=${probe_stage}"
            "${CMAKE_EXECUTABLE}" "-DCMAKE_INSTALL_PREFIX=${INSTALL_PREFIX}"
            -P "${BUILD_DIRECTORY}/data/remove_obsolete_artifacts.cmake"
        RESULT_VARIABLE result
        ERROR_VARIABLE error
        TIMEOUT 3
    )
    if(NOT result EQUAL 0 OR NOT IS_SYMLINK "${link}"
        OR NOT EXISTS "${target}/${obsolete_file}")
        message(FATAL_ERROR "Artifact cleanup changed symlinked directory ${ancestor}: ${error}")
    endif()
    file(READ "${target}/${obsolete_file}" contents)
    if(NOT contents STREQUAL "keep this file\n")
        message(FATAL_ERROR "Artifact cleanup modified the target of symlinked directory ${ancestor}")
    endif()
endfunction()

verify_retired_directory_symlink(surfaced BarSurface.qml)
verify_retired_directory_symlink(surfaced/components BarComponentHost.qml)

# This bus loads only staged service files, with no activation via host systemd.
list(APPEND shell_bus_names org.hyprshelld.Notifications1 org.hyprshelld.Audio1 org.hyprshelld.Tray1 org.hyprshelld.TrayRenderer1 org.kde.StatusNotifierWatcher)
set(staged_services "${data_root}/dbus-1/services")
string(REPLACE "&" "&amp;" staged_services "${staged_services}")
string(REPLACE "<" "&lt;" staged_services "${staged_services}")
string(REPLACE ">" "&gt;" staged_services "${staged_services}")
file(READ "${DBUS_CONFIG}" staged_bus_configuration)
string(REPLACE "</busconfig>"
    "    <servicedir>${staged_services}</servicedir>\n</busconfig>"
    staged_bus_configuration "${staged_bus_configuration}")
set(staged_bus_config "${STAGE_DIRECTORY}/staged-private-bus.conf")
file(WRITE "${staged_bus_config}" "${staged_bus_configuration}")
execute_process(
    COMMAND "${DBUS_RUN_SESSION}" "--config-file=${staged_bus_config}" --
        "${CMAKE_EXECUTABLE}" "-DBUSCTL=${BUSCTL}" "-DSHELL_BUS_NAMES=${shell_bus_names}"
        -P "${CMAKE_CURRENT_LIST_DIR}/verify_shell_activation_disabled.cmake"
    RESULT_VARIABLE activation_result
    OUTPUT_VARIABLE activation_output
    ERROR_VARIABLE activation_error
    TIMEOUT 10
)
if(NOT activation_result EQUAL 0)
    message(FATAL_ERROR "Staged D-Bus activation boundary failed\n${activation_output}\n${activation_error}")
endif()

file(
    GLOB_RECURSE installed_shortcut_reference_files
    LIST_DIRECTORIES false
    "${STAGE_DIRECTORY}/*keyboard-shortcuts-reference-v1.json"
    "${STAGE_DIRECTORY}/*legacy-keybindings.lua"
)
if(installed_shortcut_reference_files)
    message(FATAL_ERROR
        "The immutable keyboard shortcut source/artifact must remain embedded and private: "
        "${installed_shortcut_reference_files}"
    )
endif()

set(
    settings_desktop_file
    "${data_root}/applications/${SETTINGS_DESKTOP_ID}.desktop"
)

execute_process(
    COMMAND "${DESKTOP_FILE_VALIDATE}" "${settings_desktop_file}"
    RESULT_VARIABLE result
    OUTPUT_VARIABLE output
    ERROR_VARIABLE error
    TIMEOUT 10
)
if(NOT result EQUAL 0)
    message(FATAL_ERROR
        "The staged Settings desktop entry is invalid\n"
        "stdout:\n${output}\n"
        "stderr:\n${error}"
    )
endif()

set(calendard_desktop_file
    "${data_root}/applications/io.github.CoastLineSec.HyprShelld.Calendard.desktop")
execute_process(
    COMMAND "${DESKTOP_FILE_VALIDATE}" "${calendard_desktop_file}"
    RESULT_VARIABLE result
    OUTPUT_VARIABLE output
    ERROR_VARIABLE error
    TIMEOUT 10
)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "The staged Calendard desktop entry is invalid\n${output}\n${error}")
endif()
file(GET_RUNTIME_DEPENDENCIES
    EXECUTABLES "${bin_root}/hyprshelld-calendard"
    RESOLVED_DEPENDENCIES_VAR calendard_resolved_dependencies
    UNRESOLVED_DEPENDENCIES_VAR calendard_unresolved_dependencies)
if(calendard_unresolved_dependencies)
    message(FATAL_ERROR
        "The staged Calendard application has unresolved dependencies: ${calendard_unresolved_dependencies}")
endif()
execute_process(
    COMMAND "${bin_root}/hyprshelld-calendard" --help
    RESULT_VARIABLE result
    OUTPUT_VARIABLE output
    ERROR_VARIABLE error
    TIMEOUT 10
)
if(NOT result EQUAL 0 OR NOT output MATCHES "Usage: hyprshelld-calendard" OR NOT output MATCHES "--open-date YYYY-MM-DD")
    message(FATAL_ERROR "The staged Calendard help command failed\n${output}\n${error}")
endif()
execute_process(
    COMMAND "${bin_root}/hyprshelld-calendard" --open-date 2027-02-29
    RESULT_VARIABLE result
    ERROR_VARIABLE error
    TIMEOUT 10
)
if(NOT result EQUAL 2 OR NOT error MATCHES "YYYY-MM-DD")
    message(FATAL_ERROR "Staged Calendard did not reject an invalid date\n${error}")
endif()

set(contacts_desktop_file
    "${data_root}/applications/io.github.CoastLineSec.HyprShelld.Contacts.desktop")
execute_process(
    COMMAND "${DESKTOP_FILE_VALIDATE}" "${contacts_desktop_file}"
    RESULT_VARIABLE result
    OUTPUT_VARIABLE output
    ERROR_VARIABLE error
    TIMEOUT 10
)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "The staged Contactsd desktop entry is invalid\n${output}\n${error}")
endif()

execute_process(
    COMMAND "${bin_root}/hyprshelld-contacts" --help
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 10
)
if(NOT result EQUAL 0 OR NOT output MATCHES "Usage: hyprshelld-contacts")
    message(FATAL_ERROR "The staged Contacts help command failed\n${output}\n${error}")
endif()

set(weather_desktop_file "${data_root}/applications/io.github.CoastLineSec.HyprShelld.Weather.desktop")
execute_process(COMMAND "${DESKTOP_FILE_VALIDATE}" "${weather_desktop_file}"
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "The staged Weather desktop entry is invalid. ${output} ${error}")
endif()
execute_process(COMMAND "${bin_root}/hyprshelld-weather" --help
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error)
if(NOT result EQUAL 0 OR NOT output MATCHES "Usage: hyprshelld-weather")
    message(FATAL_ERROR "The staged Weather help command failed. ${output} ${error}")
endif()
file(GET_RUNTIME_DEPENDENCIES
    EXECUTABLES "${bin_root}/hyprshelld-weather" "${bin_root}/hyprshelld-weatherd"
    RESOLVED_DEPENDENCIES_VAR weather_resolved_dependencies
    UNRESOLVED_DEPENDENCIES_VAR weather_unresolved_dependencies)
if(weather_unresolved_dependencies)
    message(FATAL_ERROR "Unresolved Weather dependencies. ${weather_unresolved_dependencies}")
endif()

set(clock_desktop_file "${data_root}/applications/io.github.CoastLineSec.HyprShelld.Clock.desktop")
execute_process(COMMAND "${DESKTOP_FILE_VALIDATE}" "${clock_desktop_file}"
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "The staged Clock desktop entry is invalid. ${output} ${error}")
endif()
execute_process(COMMAND "${bin_root}/hyprshelld-clock" --help
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error)
if(NOT result EQUAL 0 OR NOT output MATCHES "Usage: hyprshelld-clock")
    message(FATAL_ERROR "The staged Clock help command failed. ${output} ${error}")
endif()
file(GET_RUNTIME_DEPENDENCIES
    EXECUTABLES "${bin_root}/hyprshelld-clock" "${bin_root}/hyprshelld-clockd"
    RESOLVED_DEPENDENCIES_VAR clock_resolved_dependencies
    UNRESOLVED_DEPENDENCIES_VAR clock_unresolved_dependencies)
if(clock_unresolved_dependencies)
    message(FATAL_ERROR "Unresolved Clock dependencies. ${clock_unresolved_dependencies}")
endif()

set(calculator_desktop_file "${data_root}/applications/io.github.CoastLineSec.HyprShelld.Calculator.desktop")
execute_process(COMMAND "${DESKTOP_FILE_VALIDATE}" "${calculator_desktop_file}"
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "The staged Calculator desktop entry is invalid. ${output} ${error}")
endif()
execute_process(COMMAND "${bin_root}/hyprshelld-calculatord" --help
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error)
if(NOT result EQUAL 0 OR NOT output MATCHES "Usage: hyprshelld-calculatord")
    message(FATAL_ERROR "The staged Calculator help command failed. ${output} ${error}")
endif()
file(GET_RUNTIME_DEPENDENCIES
    EXECUTABLES "${bin_root}/hyprshelld-calculatord"
    RESOLVED_DEPENDENCIES_VAR calculator_resolved_dependencies
    UNRESOLVED_DEPENDENCIES_VAR calculator_unresolved_dependencies)
if(calculator_unresolved_dependencies)
    message(FATAL_ERROR "Unresolved Calculator dependencies. ${calculator_unresolved_dependencies}")
endif()

set(notepadd_desktop_file
    "${data_root}/applications/io.github.CoastLineSec.HyprShelld.Notepadd.desktop")
execute_process(
    COMMAND "${DESKTOP_FILE_VALIDATE}" "${notepadd_desktop_file}"
    RESULT_VARIABLE result
    OUTPUT_VARIABLE output
    ERROR_VARIABLE error
    TIMEOUT 10
)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "The staged Notepadd desktop entry is invalid\n${output}\n${error}")
endif()

execute_process(
    COMMAND "${bin_root}/hyprshelld-notepadd" --help
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 10
)
if(NOT result EQUAL 0 OR NOT output MATCHES "Usage: hyprshelld-notepadd")
    message(FATAL_ERROR "The staged Notepadd help command failed\n${output}\n${error}")
endif()

file(READ "${notepadd_desktop_file}" notepadd_desktop_contents)
if(NOT notepadd_desktop_contents MATCHES "/hyprshelld-notepadd -- %f\n"
   OR NOT notepadd_desktop_contents MATCHES "MimeType=text/plain;text/markdown;")
    message(FATAL_ERROR "Notepadd must be an available plain text handler")
endif()
file(GET_RUNTIME_DEPENDENCIES
    EXECUTABLES "${bin_root}/hyprshelld-notepadd"
    RESOLVED_DEPENDENCIES_VAR notepadd_resolved_dependencies
    UNRESOLVED_DEPENDENCIES_VAR notepadd_unresolved_dependencies)
if(notepadd_unresolved_dependencies)
    message(FATAL_ERROR
        "The staged Notepadd application has unresolved dependencies: ${notepadd_unresolved_dependencies}")
endif()

set(files_desktop_file
    "${data_root}/applications/io.github.CoastLineSec.HyprShelld.Files.desktop")
execute_process(
    COMMAND "${DESKTOP_FILE_VALIDATE}" "${files_desktop_file}"
    RESULT_VARIABLE result
    OUTPUT_VARIABLE output
    ERROR_VARIABLE error
    TIMEOUT 10
)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "The staged Files desktop entry is invalid\n${output}\n${error}")
endif()

execute_process(
    COMMAND "${bin_root}/hyprshelld-files" --help
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 10
)
if(NOT result EQUAL 0 OR NOT output MATCHES "Usage: hyprshelld-files")
    message(FATAL_ERROR "The staged Files help command failed\n${output}\n${error}")
endif()

file(READ "${files_desktop_file}" files_desktop_contents)
if(NOT files_desktop_contents MATCHES "/hyprshelld-files %U\n"
   OR NOT files_desktop_contents MATCHES "MimeType=inode/directory;")
    message(FATAL_ERROR "Files must be an available directory handler")
endif()
file(GET_RUNTIME_DEPENDENCIES
    EXECUTABLES "${bin_root}/hyprshelld-files" "${bin_root}/hyprshelld-filesd"
    RESOLVED_DEPENDENCIES_VAR files_resolved_dependencies
    UNRESOLVED_DEPENDENCIES_VAR files_unresolved_dependencies)
if(files_unresolved_dependencies)
    message(FATAL_ERROR
        "The staged Files application has unresolved dependencies: ${files_unresolved_dependencies}")
endif()

set(email_desktop_file
    "${data_root}/applications/io.github.CoastLineSec.HyprShelld.Email.desktop")
execute_process(
    COMMAND "${DESKTOP_FILE_VALIDATE}" "${email_desktop_file}"
    RESULT_VARIABLE result
    OUTPUT_VARIABLE output
    ERROR_VARIABLE error
    TIMEOUT 10
)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "The staged Emaild desktop entry is invalid\n${output}\n${error}")
endif()
file(READ "${email_desktop_file}" email_desktop_contents)
if(NOT email_desktop_contents MATCHES "/hyprshelld-email -- %u\n"
   OR NOT email_desktop_contents MATCHES "MimeType=message/rfc822;x-scheme-handler/mailto;\n")
    message(FATAL_ERROR "The staged Emaild desktop entry must accept a single file or mail link")
endif()
file(GET_RUNTIME_DEPENDENCIES
    EXECUTABLES "${bin_root}/hyprshelld-contacts" "${bin_root}/hyprshelld-contactsd"
    RESOLVED_DEPENDENCIES_VAR contacts_resolved_dependencies
    UNRESOLVED_DEPENDENCIES_VAR contacts_unresolved_dependencies)
if(contacts_unresolved_dependencies)
    message(FATAL_ERROR
        "The staged Contacts applications have unresolved dependencies: ${contacts_unresolved_dependencies}")
endif()
file(GET_RUNTIME_DEPENDENCIES
    EXECUTABLES "${bin_root}/hyprshelld-email" "${bin_root}/hyprshelld-emaild"
    RESOLVED_DEPENDENCIES_VAR emaild_resolved_dependencies
    UNRESOLVED_DEPENDENCIES_VAR emaild_unresolved_dependencies)
if(emaild_unresolved_dependencies)
    message(FATAL_ERROR
        "The staged Emaild applications have unresolved dependencies: ${emaild_unresolved_dependencies}")
endif()
execute_process(
    COMMAND "${bin_root}/hyprshelld-email" --help
    RESULT_VARIABLE result
    OUTPUT_VARIABLE output
    ERROR_VARIABLE error
    TIMEOUT 10
)
if(NOT result EQUAL 0 OR NOT output MATCHES "Usage: hyprshelld-email"
   OR NOT output MATCHES "FILE.eml" OR NOT output MATCHES "mailto:")
    message(FATAL_ERROR "The staged Emaild help command failed\n${output}\n${error}")
endif()
foreach(invalid_message IN ITEMS "https://example.org/untrusted.eml" "file://host/share/mail.eml"
        "https://[broken/private.eml" "file:%2Ftmp%2Fprivate.eml"
        "file:relative.eml" "file:///tmp/private.eml?query" "file:///tmp/private.eml#fragment"
        "file:///tmp/private%00.eml" "file:///tmp/private%xy.eml" "//host/share/mail.eml"
        "--run-service" "--help" "--unknown.eml" "other.txt" "one.eml;two.eml"
        "mailto://host/private.eml" "mailto:private@example.test?attach=file:///tmp/secret"
        "mailto:private@example.test?subject=Hi%0D%0ABcc:other@example.test"
        "mailto:private@example.test?body=%ZZ" "mailto:?Bcc=private@example.test")
    execute_process(
        COMMAND "${CMAKE_EXECUTABLE}" -E env "DBUS_SESSION_BUS_ADDRESS=unix:path=/dev/null"
            "${bin_root}/hyprshelld-email" -- ${invalid_message}
        RESULT_VARIABLE result
        OUTPUT_VARIABLE output
        ERROR_VARIABLE error
        TIMEOUT 10
    )
    if(NOT result EQUAL 2 OR NOT error MATCHES "one local .eml file" OR output OR error MATCHES "private")
        message(FATAL_ERROR "Staged Emaild did not privately reject an invalid launch argument")
    endif()
endforeach()

foreach(name IN ITEMS Files Email Contacts Calendard Notepadd Weather Clock Calculator Settings)
    set(id "io.github.CoastLineSec.HyprShelld.${name}")
    file(STRINGS "${data_root}/applications/${id}.desktop" icon_line REGEX "^Icon=")
    if(NOT icon_line STREQUAL "Icon=${id}")
        message(FATAL_ERROR "Wrong desktop icon for ${id}")
    endif()
    set(art "${name}")
    if(name STREQUAL "Email" OR name STREQUAL "Contacts")
        string(APPEND art "d")
    endif()
    file(SHA256 "${PROJECT_SOURCE_DIRECTORY}/data/branding/icons/light/${art}-light.png" source_digest)
    file(SHA256 "${data_root}/icons/hicolor/256x256/apps/${id}.png" installed_digest)
    if(NOT source_digest STREQUAL installed_digest)
        message(FATAL_ERROR "Installed icon differs from ${art} artwork")
    endif()
endforeach()

file(READ "${settings_desktop_file}" settings_desktop_contents)
set(settings_desktop_contents "\n${settings_desktop_contents}")

foreach(required_line IN ITEMS
    "[Desktop Entry]"
    "Type=Application"
    "Name=HyprShelld Settings"
    "Exec=hyprshelld-settings"
    "TryExec=hyprshelld-settings"
    "Icon=${SETTINGS_DESKTOP_ID}"
    "Terminal=false"
    "Categories=Settings;DesktopSettings;Qt;"
    "StartupNotify=true"
    "StartupWMClass=${SETTINGS_DESKTOP_ID}"
)
    string(FIND "${settings_desktop_contents}" "\n${required_line}\n" line_index)
    if(line_index EQUAL -1)
        message(FATAL_ERROR
            "The staged Settings desktop entry is missing: ${required_line}"
        )
    endif()
endforeach()

file(
    GET_RUNTIME_DEPENDENCIES
    EXECUTABLES "${bin_root}/hyprshelld-settings"
    RESOLVED_DEPENDENCIES_VAR settings_resolved_dependencies
    UNRESOLVED_DEPENDENCIES_VAR settings_unresolved_dependencies
)

if(settings_unresolved_dependencies)
    message(FATAL_ERROR
        "The staged Settings application has unresolved dependencies: "
        "${settings_unresolved_dependencies}"
    )
endif()

set(settings_expected_product_dependencies
    "${lib_root}/libhyprshelld-client.so"
    "${lib_root}/libhyprshelld-ui.so"
)

cmake_path(NORMAL_PATH STAGE_DIRECTORY OUTPUT_VARIABLE normalized_stage_directory)
set(settings_normalized_dependencies)

foreach(dependency IN LISTS settings_resolved_dependencies)
    cmake_path(NORMAL_PATH dependency OUTPUT_VARIABLE normalized_dependency)
    list(APPEND settings_normalized_dependencies "${normalized_dependency}")

    string(FIND
        "${normalized_dependency}"
        "${normalized_stage_directory}/"
        stage_index
    )
    string(FIND
        "${normalized_dependency}"
        "${PROJECT_SOURCE_DIRECTORY}/"
        source_index
    )
    string(FIND
        "${normalized_dependency}"
        "${PROJECT_BINARY_DIRECTORY}/"
        binary_index
    )
    if(
        NOT stage_index EQUAL 0
        AND (NOT source_index EQUAL -1 OR NOT binary_index EQUAL -1)
    )
        message(FATAL_ERROR
            "The staged Settings application resolves a development dependency: "
            "${normalized_dependency}"
        )
    endif()
endforeach()

foreach(expected_dependency IN LISTS settings_expected_product_dependencies)
    cmake_path(
        NORMAL_PATH expected_dependency
        OUTPUT_VARIABLE normalized_expected_dependency
    )
    list(
        FIND
        settings_normalized_dependencies
        "${normalized_expected_dependency}"
        dependency_index
    )
    if(dependency_index EQUAL -1)
        message(FATAL_ERROR
            "The staged Settings application did not resolve its staged library: "
            "${normalized_expected_dependency}"
        )
    endif()
endforeach()

set(probe_config "${STAGE_DIRECTORY}/probe-config")
set(probe_state "${STAGE_DIRECTORY}/probe-state")
set(probe_data "${STAGE_DIRECTORY}/probe-data")
set(probe_system_data "${STAGE_DIRECTORY}/probe-system-data")
file(MAKE_DIRECTORY
    "${probe_config}"
    "${probe_state}"
    "${probe_data}"
    "${probe_system_data}"
)
execute_process(
    COMMAND
        "${CMAKE_EXECUTABLE}"
        -E
        env
        --unset=LD_LIBRARY_PATH
        --unset=QML2_IMPORT_PATH
        "QML_IMPORT_PATH=${qml_root}"
        "QT_QPA_PLATFORM=offscreen"
        "QT_FATAL_WARNINGS=1"
        "XDG_CONFIG_HOME=${probe_config}"
        "XDG_STATE_HOME=${probe_state}"
        "XDG_DATA_HOME=${probe_data}"
        "XDG_DATA_DIRS=${probe_system_data}"
        "${DBUS_RUN_SESSION}"
        "--config-file=${DBUS_CONFIG}"
        --
        "${QML_EXECUTABLE}"
        -import
        "${qml_root}"
        -input
        "${MODULE_PROBE}"
    RESULT_VARIABLE result
    OUTPUT_VARIABLE output
    ERROR_VARIABLE error
    TIMEOUT 15
)
if(NOT result EQUAL 0)
    message(FATAL_ERROR
        "Staged QML modules could not be loaded externally\n"
        "stdout:\n${output}\n"
        "stderr:\n${error}"
    )
endif()

execute_process(
    COMMAND
        "${CMAKE_EXECUTABLE}"
        -E
        env
        --unset=LD_LIBRARY_PATH
        --unset=QML_IMPORT_PATH
        --unset=QML2_IMPORT_PATH
        --unset=QT_PLUGIN_PATH
        --unset=QT_QPA_PLATFORM_PLUGIN_PATH
        "HYPRSHELLD_SETTINGS_EXECUTABLE=${bin_root}/hyprshelld-settings"
        "XDG_DATA_HOME=${probe_data}"
        "XDG_DATA_DIRS=${probe_system_data}"
        "${DBUS_RUN_SESSION}"
        "--config-file=${DBUS_CONFIG}"
        --
        "${SETTINGS_SMOKE_EXECUTABLE}"
    RESULT_VARIABLE result
    OUTPUT_VARIABLE output
    ERROR_VARIABLE error
    TIMEOUT 15
)
if(NOT result EQUAL 0)
    message(FATAL_ERROR
        "The staged Settings application could not be launched\n"
        "stdout:\n${output}\n"
        "stderr:\n${error}"
    )
endif()
