set(hyprshelld_systemd_source_dir "${CMAKE_CURRENT_SOURCE_DIR}/systemd")
set(hyprshelld_systemd_binary_dir "${CMAKE_CURRENT_BINARY_DIR}/systemd")
file(MAKE_DIRECTORY "${hyprshelld_systemd_binary_dir}")

set(
    HYPRSHELLD_SYSTEMD_USER_UNIT_DIR
    "lib/systemd/user"
    CACHE PATH
    "Installation directory for systemd user units"
)

if(IS_ABSOLUTE "${QT6_INSTALL_QML}")
    set(HYPRSHELLD_QML_INSTALL_DIR "${QT6_INSTALL_QML}")
else()
    set(
        HYPRSHELLD_QML_INSTALL_DIR
        "${CMAKE_INSTALL_PREFIX}/${QT6_INSTALL_QML}"
    )
endif()

set(
    hyprshelld_systemd_unit_sources
    hyprshelld.target
    session-hyprshelld.slice
    session-hyprshelld-components.slice
    hyprshelld.service.in
    hyprshelld-auth-agent.service.in
    hyprshelld-configd.service.in
    hyprshelld-componentd.service.in
    hyprshelld-compositord.service.in
    hyprshelld-network-usage-expire.timer
    hyprshelld-network-usage-expire.service.in
    hyprshelld-network-usage.service.in
    hyprshelld-searchd.service.in
    hyprshelld-colord.service.in
    hyprshelld-themed.service.in
    hyprshelld-audiod.service.in
    hyprshelld-accountsd.service.in
    hyprshelld-calendard.service.in
    hyprshelld-email.service.in
    hyprshelld-emaild.service.in
    hyprshelld-contacts.service.in
    hyprshelld-contactsd.service.in
    hyprshelld-files.service.in
    hyprshelld-notepadd.service.in
    hyprshelld-weather.service.in
    hyprshelld-weatherd.service.in
    hyprshelld-clock.service.in
    hyprshelld-calculatord.service.in
    hyprshelld-clockd.service.in
    hyprshelld-filesd.timer
    hyprshelld-filesd.service.in
    hyprshelld-notificationd.service.in
    hyprshelld-bard.service.in
    hyprshelld-launcherd.service.in
    hyprshelld-dockd.service.in
    hyprshelld-trayd.service.in
    hyprshelld-surfaced.service.in
    hyprshelld-hyprpaper.service.in
    hyprshelld-lock.service.in
    hyprshelld-lock-hint.service.in
    hyprshelld-hypridle.service.in
)

set(hyprshelld_systemd_units)
set(HYPRSHELLD_SESSION_SYSTEMCTL "/usr/bin/systemctl")
configure_file(login/auth-agent.in login/hyprshelld-auth-agent @ONLY)
configure_file(login/session-start.in login/hyprshelld-session-start @ONLY)
configure_file(login/session-verify.in login/hyprshelld-session-verify @ONLY)
install(PROGRAMS "${CMAKE_CURRENT_BINARY_DIR}/login/hyprshelld-session-start"
    DESTINATION "${CMAKE_INSTALL_BINDIR}")
install(PROGRAMS
    "${CMAKE_CURRENT_BINARY_DIR}/login/hyprshelld-session-verify"
    "${CMAKE_CURRENT_BINARY_DIR}/login/hyprshelld-auth-agent"
    DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/hyprshelld")
if(HYPRSHELLD_BUILD_LOGIN)
    configure_file(login/hyprshelld-legacy-session@.service.in login/hyprshelld-legacy-session@.service @ONLY)
    install(FILES "${CMAKE_CURRENT_BINARY_DIR}/login/hyprshelld-legacy-session@.service"
        DESTINATION "${HYPRSHELLD_SYSTEMD_USER_UNIT_DIR}" COMPONENT Login EXCLUDE_FROM_ALL)
    configure_file(login/org.hyprshelld.Login1.service.in login/org.hyprshelld.Login1.service @ONLY)
    configure_file(login/hyprshelld-login-system.service.in login/hyprshelld-login-system.service @ONLY)
    install(FILES "${CMAKE_CURRENT_BINARY_DIR}/login/org.hyprshelld.Login1.service"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/dbus-1/system-services" COMPONENT Login EXCLUDE_FROM_ALL)
    install(FILES "${CMAKE_CURRENT_BINARY_DIR}/login/hyprshelld-login-system.service"
        DESTINATION "${CMAKE_INSTALL_LIBDIR}/systemd/system" COMPONENT Login EXCLUDE_FROM_ALL)
    install(FILES login/org.hyprshelld.Login1.conf
        DESTINATION "${CMAKE_INSTALL_DATADIR}/dbus-1/system.d" COMPONENT Login EXCLUDE_FROM_ALL)
    install(FILES login/org.hyprshelld.login.policy
        DESTINATION "${CMAKE_INSTALL_DATADIR}/polkit-1/actions" COMPONENT Login EXCLUDE_FROM_ALL)
    install(FILES "${PROJECT_SOURCE_DIR}/interfaces/dbus/org.hyprshelld.Login1.xml"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/hyprshelld/dbus" COMPONENT Login EXCLUDE_FROM_ALL)
    install(FILES login/greetd.toml login/greeter.lua login/desktop.lua login/hyprlogin-fallback.conf
        DESTINATION "${CMAKE_INSTALL_DATADIR}/hyprshelld/login" COMPONENT Login EXCLUDE_FROM_ALL)
    install(PROGRAMS login/login-greeter-session login/login-run-greeter login/login-prepare-vt login/login-recover-vt
        login/login-desktop-prepare login/login-desktop-cleanup login/login-start-shell
        DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/hyprshelld" COMPONENT Login EXCLUDE_FROM_ALL)
    install(FILES login/hyprshelld-login.service login/hyprshelld-login-console.service
        login/hyprshelld-login-status.socket login/hyprshelld-login-status@.service
        DESTINATION "${CMAKE_INSTALL_LIBDIR}/systemd/system" COMPONENT Login EXCLUDE_FROM_ALL)
    install(FILES login/hyprshelld-login.desktop
        DESTINATION "${CMAKE_INSTALL_DATADIR}/wayland-sessions" COMPONENT Login EXCLUDE_FROM_ALL)
    install(FILES login/hyprshelld-login.sysusers
        DESTINATION "${CMAKE_INSTALL_LIBDIR}/sysusers.d" RENAME hyprshelld-login.conf COMPONENT Login EXCLUDE_FROM_ALL)
    install(FILES login/hyprshelld-login.tmpfiles
        DESTINATION "${CMAKE_INSTALL_LIBDIR}/tmpfiles.d" RENAME hyprshelld-login.conf COMPONENT Login EXCLUDE_FROM_ALL)
    install(FILES login/hyprshelld-login-remove.hook
        DESTINATION "${CMAKE_INSTALL_DATADIR}/libalpm/hooks" COMPONENT Login EXCLUDE_FROM_ALL)
endif()
install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/lock-login/hyprlock-fallback.conf"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/hyprshelld/lock-login")
install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/wallpaper/hyprpaper.conf"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/hyprshelld/wallpaper")
install(FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/wallpaper/backgrounds/quiet-peaks-light.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/wallpaper/backgrounds/quiet-peaks-dark.png"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/hyprshelld/wallpaper/backgrounds")
install(FILES "${PROJECT_SOURCE_DIR}/interfaces/dbus/org.hyprshelld.Wallpaper1.xml"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/hyprshelld/dbus")
install(FILES "${PROJECT_SOURCE_DIR}/interfaces/dbus/org.hyprshelld.IdleLock1.xml"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/hyprshelld/dbus")

foreach(unit_source IN LISTS hyprshelld_systemd_unit_sources)
    string(REGEX REPLACE "\\.in$" "" unit_name "${unit_source}")
    set(unit_output "${hyprshelld_systemd_binary_dir}/${unit_name}")

    if(unit_source MATCHES "\\.in$")
        configure_file(
            "${hyprshelld_systemd_source_dir}/${unit_source}"
            "${unit_output}"
            @ONLY
        )
    else()
        configure_file(
            "${hyprshelld_systemd_source_dir}/${unit_source}"
            "${unit_output}"
            COPYONLY
        )
    endif()

    list(APPEND hyprshelld_systemd_units "${unit_output}")
endforeach()

install(
    FILES ${hyprshelld_systemd_units}
    DESTINATION "${HYPRSHELLD_SYSTEMD_USER_UNIT_DIR}"
)

set(hyprshelld_dbus_binary_dir "${CMAKE_CURRENT_BINARY_DIR}/dbus")
file(MAKE_DIRECTORY "${hyprshelld_dbus_binary_dir}")

configure_file(dbus/org.hyprshelld.Accounts1.service.in
    "${hyprshelld_dbus_binary_dir}/org.hyprshelld.Accounts1.service" @ONLY)

configure_file(dbus/org.hyprshelld.Email1.service.in
    "${hyprshelld_dbus_binary_dir}/org.hyprshelld.Email1.service" @ONLY)

configure_file(dbus/org.hyprshelld.Contacts1.service.in
    "${hyprshelld_dbus_binary_dir}/org.hyprshelld.Contacts1.service" @ONLY)
configure_file(dbus/org.hyprshelld.Weather1.service.in
    "${hyprshelld_dbus_binary_dir}/org.hyprshelld.Weather1.service" @ONLY)
configure_file(dbus/org.hyprshelld.Clock1.service.in
    "${hyprshelld_dbus_binary_dir}/org.hyprshelld.Clock1.service" @ONLY)

install(
    FILES
        "${hyprshelld_dbus_binary_dir}/org.hyprshelld.Accounts1.service"
        "${hyprshelld_dbus_binary_dir}/org.hyprshelld.Email1.service"
        "${hyprshelld_dbus_binary_dir}/org.hyprshelld.Contacts1.service"
        "${hyprshelld_dbus_binary_dir}/org.hyprshelld.Weather1.service"
        "${hyprshelld_dbus_binary_dir}/org.hyprshelld.Clock1.service"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/dbus-1/services"
)

set(
    hyprshelld_component_schema_files
    "${PROJECT_SOURCE_DIR}/interfaces/components/v1/manifest.schema.json"
    "${PROJECT_SOURCE_DIR}/interfaces/components/v1/integrity.schema.json"
    "${PROJECT_SOURCE_DIR}/interfaces/components/v1/settings.schema.json"
    "${PROJECT_SOURCE_DIR}/interfaces/components/v1/declarative.schema.json"
    "${PROJECT_SOURCE_DIR}/interfaces/components/v1/surface-plan.schema.json"
)

install(
    FILES ${hyprshelld_component_schema_files}
    DESTINATION "${CMAKE_INSTALL_DATADIR}/hyprshelld/schemas/components/v1"
)

set(
    hyprshelld_hyprland_schema_files
    "${PROJECT_SOURCE_DIR}/interfaces/hyprland/v1/action-catalog.schema.json"
    "${PROJECT_SOURCE_DIR}/interfaces/hyprland/v1/catalog.schema.json"
    "${PROJECT_SOURCE_DIR}/interfaces/hyprland/v1/config.schema.json"
    "${PROJECT_SOURCE_DIR}/interfaces/hyprland/v1/generation-manifest.schema.json"
    "${PROJECT_SOURCE_DIR}/interfaces/hyprland/v1/source-manifest.schema.json"
)

install(
    FILES ${hyprshelld_hyprland_schema_files}
    DESTINATION "${CMAKE_INSTALL_DATADIR}/hyprshelld/schemas/hyprland/v1"
)

set(
    hyprshelld_hyprland_v2_schema_files
    "${PROJECT_SOURCE_DIR}/interfaces/hyprland/v2/action-catalog.schema.json"
    "${PROJECT_SOURCE_DIR}/interfaces/hyprland/v2/catalog.schema.json"
    "${PROJECT_SOURCE_DIR}/interfaces/hyprland/v2/config.schema.json"
    "${PROJECT_SOURCE_DIR}/interfaces/hyprland/v2/config-template.schema.json"
    "${PROJECT_SOURCE_DIR}/interfaces/hyprland/v2/generation-manifest.schema.json"
    "${PROJECT_SOURCE_DIR}/interfaces/hyprland/v2/source-manifest.schema.json"
)

install(
    FILES ${hyprshelld_hyprland_v2_schema_files}
    DESTINATION "${CMAKE_INSTALL_DATADIR}/hyprshelld/schemas/hyprland/v2"
)

install(
    FILES
        "${CMAKE_CURRENT_SOURCE_DIR}/hyprland/config-catalog-057.json"
        "${CMAKE_CURRENT_SOURCE_DIR}/hyprland/action-catalog-057.json"
        "${CMAKE_CURRENT_SOURCE_DIR}/hyprland/action-catalog-v1.json"
        "${CMAKE_CURRENT_SOURCE_DIR}/hyprland/action-catalog-v2.json"
        "${CMAKE_CURRENT_SOURCE_DIR}/hyprland/config-catalog-v1.json"
        "${CMAKE_CURRENT_SOURCE_DIR}/hyprland/config-catalog-v2.json"
        "${CMAKE_CURRENT_SOURCE_DIR}/hyprland/source-manifest-v2.json"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/hyprshelld/hyprland"
)

install(
    FILES
        "${PROJECT_SOURCE_DIR}/interfaces/dbus/org.hyprshelld.Compositor1.xml"
        "${PROJECT_SOURCE_DIR}/interfaces/dbus/org.hyprshelld.Compositor2.xml"
        "${PROJECT_SOURCE_DIR}/interfaces/dbus/org.hyprshelld.ComponentRuntime1.xml"
        "${PROJECT_SOURCE_DIR}/interfaces/dbus/org.hyprshelld.PluginPermissions1.xml"
        "${PROJECT_SOURCE_DIR}/interfaces/dbus/org.hyprshelld.UnitConverter1.xml"
        "${PROJECT_SOURCE_DIR}/interfaces/dbus/org.hyprshelld.Search1.xml"
        "${PROJECT_SOURCE_DIR}/interfaces/dbus/org.hyprshelld.Color1.xml"
        "${PROJECT_SOURCE_DIR}/interfaces/dbus/org.hyprshelld.Theme1.xml"
        "${PROJECT_SOURCE_DIR}/interfaces/dbus/org.hyprshelld.Audio1.xml"
        "${PROJECT_SOURCE_DIR}/interfaces/dbus/org.hyprshelld.Microphone1.xml"
        "${PROJECT_SOURCE_DIR}/interfaces/dbus/org.hyprshelld.Tray1.xml"
        "${PROJECT_SOURCE_DIR}/interfaces/dbus/org.hyprshelld.Accounts1.xml"
        "${PROJECT_SOURCE_DIR}/interfaces/dbus/org.hyprshelld.Accounts.Contacts1.xml"
        "${PROJECT_SOURCE_DIR}/interfaces/dbus/org.hyprshelld.Accounts.Files1.xml"
        "${PROJECT_SOURCE_DIR}/interfaces/dbus/org.hyprshelld.LoginPublication1.xml"
        "${PROJECT_SOURCE_DIR}/src/emaild/org.hyprshelld.Email1.xml"
        "${PROJECT_SOURCE_DIR}/interfaces/dbus/org.hyprshelld.Contacts1.xml"
        "${PROJECT_SOURCE_DIR}/interfaces/dbus/org.hyprshelld.ContactsApp1.xml"
        "${PROJECT_SOURCE_DIR}/interfaces/dbus/org.hyprshelld.FilesApp1.xml"
        "${PROJECT_SOURCE_DIR}/interfaces/dbus/org.hyprshelld.Notepadd1.xml"
        "${PROJECT_SOURCE_DIR}/interfaces/dbus/org.hyprshelld.WeatherApp1.xml"
        "${PROJECT_SOURCE_DIR}/interfaces/dbus/org.hyprshelld.Weather1.xml"
        "${PROJECT_SOURCE_DIR}/interfaces/dbus/org.hyprshelld.ClockApp1.xml"
        "${PROJECT_SOURCE_DIR}/interfaces/dbus/org.hyprshelld.CalculatorApp1.xml"
        "${PROJECT_SOURCE_DIR}/interfaces/dbus/org.hyprshelld.Clock1.xml"
        "${PROJECT_SOURCE_DIR}/interfaces/dbus/org.hyprshelld.Files1.xml"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/hyprshelld/dbus"
)

install(
    FILES
        "${CMAKE_CURRENT_SOURCE_DIR}/defaults/components.json"
        "${CMAKE_CURRENT_SOURCE_DIR}/defaults/hyprland.json"
        "${CMAKE_CURRENT_SOURCE_DIR}/defaults/hyprland-template.json"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/hyprshelld/defaults"
)

set(
    hyprshelld_workspace_component_source_dir
    "${CMAKE_CURRENT_SOURCE_DIR}/components/io.github.coastlinesec.hyprshelld.workspace-switcher"
)

set(
    hyprshelld_launcher_component_source_dir
    "${CMAKE_CURRENT_SOURCE_DIR}/components/io.github.coastlinesec.hyprshelld.launcher"
)

install(
    FILES
        "${hyprshelld_launcher_component_source_dir}/manifest.json"
    DESTINATION
        "${CMAKE_INSTALL_DATADIR}/hyprshelld/components/io.github.coastlinesec.hyprshelld.launcher"
)

install(
    FILES
        "${hyprshelld_workspace_component_source_dir}/manifest.json"
        "${hyprshelld_workspace_component_source_dir}/settings.schema.json"
    DESTINATION
        "${CMAKE_INSTALL_DATADIR}/hyprshelld/components/io.github.coastlinesec.hyprshelld.workspace-switcher"
)

install(
    FILES
        "${CMAKE_CURRENT_SOURCE_DIR}/components/io.github.coastlinesec.hyprshelld.time/manifest.json"
        "${CMAKE_CURRENT_SOURCE_DIR}/components/io.github.coastlinesec.hyprshelld.time/settings.schema.json"
    DESTINATION
        "${CMAKE_INSTALL_DATADIR}/hyprshelld/components/io.github.coastlinesec.hyprshelld.time"
)

install(FILES "components/io.github.coastlinesec.hyprshelld.notifications/manifest.json"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/hyprshelld/components/io.github.coastlinesec.hyprshelld.notifications")

install(FILES "components/io.github.coastlinesec.hyprshelld.active-window/manifest.json"
              "components/io.github.coastlinesec.hyprshelld.active-window/settings.schema.json"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/hyprshelld/components/io.github.coastlinesec.hyprshelld.active-window")
install(FILES "components/io.github.coastlinesec.hyprshelld.privacy-indicator/manifest.json"
              "components/io.github.coastlinesec.hyprshelld.privacy-indicator/settings.schema.json"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/hyprshelld/components/io.github.coastlinesec.hyprshelld.privacy-indicator")
install(FILES "components/io.github.coastlinesec.hyprshelld.keyboard-layout/manifest.json"
              "components/io.github.coastlinesec.hyprshelld.keyboard-layout/settings.schema.json"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/hyprshelld/components/io.github.coastlinesec.hyprshelld.keyboard-layout")
install(FILES "components/io.github.coastlinesec.hyprshelld.keep-awake/manifest.json"
              "components/io.github.coastlinesec.hyprshelld.keep-awake/settings.schema.json"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/hyprshelld/components/io.github.coastlinesec.hyprshelld.keep-awake")
install(FILES "components/io.github.coastlinesec.hyprshelld.night-light/manifest.json"
              "components/io.github.coastlinesec.hyprshelld.night-light/settings.schema.json"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/hyprshelld/components/io.github.coastlinesec.hyprshelld.night-light")
install(FILES "components/io.github.coastlinesec.hyprshelld.scratch-pad/manifest.json"
              "components/io.github.coastlinesec.hyprshelld.scratch-pad/settings.schema.json"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/hyprshelld/components/io.github.coastlinesec.hyprshelld.scratch-pad")
install(FILES "components/io.github.coastlinesec.hyprshelld.weather/manifest.json"
              "components/io.github.coastlinesec.hyprshelld.weather/settings.schema.json"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/hyprshelld/components/io.github.coastlinesec.hyprshelld.weather")
install(FILES "components/io.github.coastlinesec.hyprshelld.system-monitor/manifest.json"
              "components/io.github.coastlinesec.hyprshelld.system-monitor/settings.schema.json"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/hyprshelld/components/io.github.coastlinesec.hyprshelld.system-monitor")
install(FILES "components/io.github.coastlinesec.hyprshelld.media/manifest.json"
              "components/io.github.coastlinesec.hyprshelld.media/settings.schema.json"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/hyprshelld/components/io.github.coastlinesec.hyprshelld.media")
install(FILES "components/io.github.coastlinesec.hyprshelld.bluetooth/manifest.json"
              "components/io.github.coastlinesec.hyprshelld.bluetooth/settings.schema.json"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/hyprshelld/components/io.github.coastlinesec.hyprshelld.bluetooth")

install(FILES "components/io.github.coastlinesec.hyprshelld.power/manifest.json"
              "components/io.github.coastlinesec.hyprshelld.power/settings.schema.json"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/hyprshelld/components/io.github.coastlinesec.hyprshelld.power")
install(FILES "components/io.github.coastlinesec.hyprshelld.network/manifest.json"
              "components/io.github.coastlinesec.hyprshelld.network/settings.schema.json"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/hyprshelld/components/io.github.coastlinesec.hyprshelld.network")

install(FILES "firewalld/hs-hotspot-fwd.xml" DESTINATION "lib/firewalld/policies")
install(FILES "firewalld/hyprshelld.xml" "firewalld/hs-hotspot.xml"
    DESTINATION "lib/firewalld/zones")

install(FILES "components/io.github.coastlinesec.hyprshelld.system-tray/manifest.json"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/hyprshelld/components/io.github.coastlinesec.hyprshelld.system-tray")

install(FILES "components/io.github.coastlinesec.hyprshelld.audio/manifest.json"
              "components/io.github.coastlinesec.hyprshelld.audio/settings.schema.json"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/hyprshelld/components/io.github.coastlinesec.hyprshelld.audio")

install(FILES "components/io.github.coastlinesec.hyprshelld.microphone/manifest.json"
              "components/io.github.coastlinesec.hyprshelld.microphone/settings.schema.json"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/hyprshelld/components/io.github.coastlinesec.hyprshelld.microphone")

set(hyprshelld_applications_binary_dir "${CMAKE_CURRENT_BINARY_DIR}/applications")
file(MAKE_DIRECTORY "${hyprshelld_applications_binary_dir}")

set(
    hyprshelld_settings_desktop_file
    "${hyprshelld_applications_binary_dir}/${HYPRSHELLD_SETTINGS_DESKTOP_ID}.desktop"
)

configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/applications/hyprshelld-settings.desktop.in"
    "${hyprshelld_settings_desktop_file}"
    @ONLY
)

install(
    FILES "${hyprshelld_settings_desktop_file}"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/applications"
)

configure_file(applications/hyprshelld-calendard.desktop.in
    "${CMAKE_CURRENT_BINARY_DIR}/io.github.CoastLineSec.HyprShelld.Calendard.desktop" @ONLY)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/io.github.CoastLineSec.HyprShelld.Calendard.desktop"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/applications")
install(FILES
    components/io.github.coastlinesec.hyprshelld.calendard/manifest.json
    components/io.github.coastlinesec.hyprshelld.calendard/settings.schema.json
    DESTINATION "${CMAKE_INSTALL_DATADIR}/hyprshelld/components/io.github.coastlinesec.hyprshelld.calendard")

configure_file(applications/hyprshelld-email.desktop.in
    "${CMAKE_CURRENT_BINARY_DIR}/io.github.CoastLineSec.HyprShelld.Email.desktop" @ONLY)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/io.github.CoastLineSec.HyprShelld.Email.desktop"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/applications")
install(FILES
    components/io.github.coastlinesec.hyprshelld.emaild/manifest.json
    components/io.github.coastlinesec.hyprshelld.emaild/settings.schema.json
    DESTINATION "${CMAKE_INSTALL_DATADIR}/hyprshelld/components/io.github.coastlinesec.hyprshelld.emaild")

configure_file(applications/hyprshelld-contacts.desktop.in
    "${CMAKE_CURRENT_BINARY_DIR}/io.github.CoastLineSec.HyprShelld.Contacts.desktop" @ONLY)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/io.github.CoastLineSec.HyprShelld.Contacts.desktop"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/applications")
install(FILES
    components/io.github.coastlinesec.hyprshelld.contactsd/manifest.json
    components/io.github.coastlinesec.hyprshelld.contactsd/settings.schema.json
    DESTINATION "${CMAKE_INSTALL_DATADIR}/hyprshelld/components/io.github.coastlinesec.hyprshelld.contactsd")

configure_file(applications/hyprshelld-files.desktop.in
    "${CMAKE_CURRENT_BINARY_DIR}/io.github.CoastLineSec.HyprShelld.Files.desktop" @ONLY)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/io.github.CoastLineSec.HyprShelld.Files.desktop"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/applications")
install(FILES
    components/io.github.coastlinesec.hyprshelld.files/manifest.json
    components/io.github.coastlinesec.hyprshelld.files/settings.schema.json
    DESTINATION "${CMAKE_INSTALL_DATADIR}/hyprshelld/components/io.github.coastlinesec.hyprshelld.files")

configure_file(applications/hyprshelld-notepadd.desktop.in
    "${CMAKE_CURRENT_BINARY_DIR}/io.github.CoastLineSec.HyprShelld.Notepadd.desktop" @ONLY)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/io.github.CoastLineSec.HyprShelld.Notepadd.desktop"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/applications")
install(FILES
    components/io.github.coastlinesec.hyprshelld.notepadd/manifest.json
    components/io.github.coastlinesec.hyprshelld.notepadd/settings.schema.json
    DESTINATION "${CMAKE_INSTALL_DATADIR}/hyprshelld/components/io.github.coastlinesec.hyprshelld.notepadd")
configure_file(applications/hyprshelld-weather.desktop.in
    "${CMAKE_CURRENT_BINARY_DIR}/io.github.CoastLineSec.HyprShelld.Weather.desktop" @ONLY)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/io.github.CoastLineSec.HyprShelld.Weather.desktop"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/applications")
install(FILES
    components/io.github.coastlinesec.hyprshelld.weatherd/manifest.json
    components/io.github.coastlinesec.hyprshelld.weatherd/settings.schema.json
    DESTINATION "${CMAKE_INSTALL_DATADIR}/hyprshelld/components/io.github.coastlinesec.hyprshelld.weatherd")

configure_file(applications/hyprshelld-clock.desktop.in
    "${CMAKE_CURRENT_BINARY_DIR}/io.github.CoastLineSec.HyprShelld.Clock.desktop" @ONLY)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/io.github.CoastLineSec.HyprShelld.Clock.desktop"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/applications")
install(FILES
    components/io.github.coastlinesec.hyprshelld.clockd/manifest.json
    components/io.github.coastlinesec.hyprshelld.clockd/settings.schema.json
    DESTINATION "${CMAKE_INSTALL_DATADIR}/hyprshelld/components/io.github.coastlinesec.hyprshelld.clockd")

configure_file(applications/hyprshelld-calculatord.desktop.in
    "${CMAKE_CURRENT_BINARY_DIR}/io.github.CoastLineSec.HyprShelld.Calculator.desktop" @ONLY)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/io.github.CoastLineSec.HyprShelld.Calculator.desktop"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/applications")
install(FILES
    components/io.github.coastlinesec.hyprshelld.calculatord/manifest.json
    components/io.github.coastlinesec.hyprshelld.calculatord/settings.schema.json
    DESTINATION "${CMAKE_INSTALL_DATADIR}/hyprshelld/components/io.github.coastlinesec.hyprshelld.calculatord")

install(
    FILES "${CMAKE_CURRENT_SOURCE_DIR}/mime/org.hyprshelld.component.xml"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/mime/packages"
)

# Direct installs can leave old artifacts behind. Remove only known retired
# installation paths and leave user configuration and data alone.
configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/remove_obsolete_artifacts.cmake.in"
    "${CMAKE_CURRENT_BINARY_DIR}/remove_obsolete_artifacts.cmake"
    @ONLY
)
install(SCRIPT "${CMAKE_CURRENT_BINARY_DIR}/remove_obsolete_artifacts.cmake")

install(
    FILES "${PROJECT_SOURCE_DIR}/interfaces/hyprland/057/config.schema.json"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/hyprshelld/schemas/hyprland/057"
)

# Desktop launchers outside the shell expect a single hicolor fallback.
foreach(app IN ITEMS Files Emaild Contactsd Calendard Notepadd Weather Clock Calculator Settings)
    set(desktop_name "${app}")
    if(app STREQUAL "Contactsd" OR app STREQUAL "Emaild")
        string(REGEX REPLACE "d$" "" desktop_name "${app}")
    endif()
    install(FILES "branding/icons/light/${app}-light.png"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/icons/hicolor/256x256/apps"
        RENAME "io.github.CoastLineSec.HyprShelld.${desktop_name}.png")
endforeach()
install(FILES branding/Lucide-LICENSE.txt branding/Lucide-static-LICENSE.txt
        DESTINATION "${CMAKE_INSTALL_DATADIR}/licenses/hyprshelld")
