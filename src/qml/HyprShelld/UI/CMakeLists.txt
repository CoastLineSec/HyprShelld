set_source_files_properties(
    ControlMetrics.qml
    SettingsMetrics.qml
    ShellTheme.qml
    ShellTime.qml
    FrameGeometry.qml
    WeatherFormat.qml
    PROPERTIES QT_QML_SINGLETON_TYPE TRUE
)

qt_add_qml_module(
    hyprshelld-ui
    SHARED
    URI HyprShelld.UI
    SOURCES
        appearance_identity.cpp
        appearance_identity.h
        lock_layout.cpp
        lock_layout.h
        color_picker_model.cpp
        color_picker_model.h
        color_palette.cpp
        color_palette.h
        time_formatter.cpp
        time_formatter.h
        power_widget_settings.h
        network_widget_settings.h
        audio_widget_settings.h
        bluetooth_widget_settings.h
        system_monitor_widget_settings.h
        active_window_widget_settings.h
        keyboard_layout_catalog.cpp
        keyboard_layout_catalog.h
        keyboard_layout_widget_settings.h
        privacy_indicator_widget_settings.h
        capture_monitor.h
        capture_monitor.cpp
        usb_camera_monitor.h
        usb_camera_monitor.cpp
        scratch_pad_widget_settings.h
        weather_widget_settings.h
        keep_awake_widget_settings.h
        night_light_widget_settings.h
        media_widget_settings.h
        media_cover.cpp
        media_cover.h
        time_widget_settings.h
        time_clock.cpp
        time_clock.h
    QML_FILES
        ControlMetrics.qml
        ControlCenter.qml
        SettingsMetrics.qml
        ShellPopupEnter.qml
        ShellScrollBar.qml
        ShellScrollView.qml
        ShellChoice.qml
        LocationActions.qml
        ControlSurface.qml
        ChoiceIndicator.qml
        ShellSwitchIndicator.qml
        ShellGlyph.qml
        ShellAction.qml
        ShellAppHeader.qml
        ShellButton.qml
        ShellSwitch.qml
        ShellSwitchDelegate.qml
        ShellSlider.qml
        ShellComboBox.qml
        ShellTextField.qml
        ShellCheckBox.qml
        ShellRadioButton.qml
        ShellSpinBox.qml
        ShellTextArea.qml
        ShellToolButton.qml
        ShellItemDelegate.qml
        ShellSearchField.qml
        ShellTabButton.qml
        ShellTabBar.qml
        ShellAppDialog.qml
        ShellSectionBackground.qml
        ShellDialog.qml
        ShellPalette.qml
        ShellTheme.qml
        ShellTime.qml
        DockItem.qml
        DockGeometry.qml
        FrameGeometry.qml
        EdgePlane.qml
        NotificationCard.qml
        FrameNotificationBanner.qml
        FrameOutline.qml
        FrameOutlinePath.js
        TimeInput.qml
        TimeWidget.qml
        CalendarMonth.qml
        BarCalendarAction.qml
        BarCalendarMonth.qml
        BarClockPanel.qml
        BarClockSummary.qml
        BarCalendarQuickEvent.qml
        ColorPicker.qml
        Bar.qml
        BarPanelCard.qml
        BarPanelHeading.qml
        BarWidgetBackground.qml
        BarWidgetRegion.qml
        BarWidgetFace.qml
        BarIconReadout.qml
        BarWidgetSlot.qml
        NetworkIcon.qml
        BluetoothSelection.js
        BluetoothIcon.qml
        BluetoothButton.qml
        MonitorMiniGraph.qml
        PrivacyIndicatorButton.qml
        PrivacyIndicatorStrip.qml
        PrivacyIndicatorIcon.qml
        PrivacyIndicatorPanel.qml
        KeyboardLayoutButton.qml
        KeyboardLayoutPanel.qml
        ScratchPadButton.qml
        ScratchPadPanel.qml
        WeatherButton.qml
        WeatherFormat.qml
        WeatherIcon.qml
        WeatherPanel.qml
        KeepAwakeButton.qml
        KeepAwakePanel.qml
        NightLightButton.qml
        NightLightPanel.qml
        SystemMonitorButton.qml
        LogicalCpuGrid.qml
        MemoryDetails.qml
        DriveHealth.qml
        SensorReadouts.qml
        TopApplications.qml
        StorageReadouts.qml
        GpuReadouts.qml
        VirtualMachineReadouts.qml
        MonitorSectionHeader.qml
        SystemMonitorPanel.qml
        PerformanceGraph.qml
        ActiveWindowWidget.qml
        ActiveWindowPanel.qml
        MediaSession.qml
        MediaButton.qml
        MediaArtwork.qml
        MediaGlyph.qml
        MediaPanel.qml
        BluetoothControls.qml
        BluetoothPrivacy.qml
        BluetoothDiscovery.qml
        BluetoothPairingPrompt.qml
        BluetoothPairedDevices.qml
        BluetoothDeviceManager.qml
        BluetoothPanel.qml
        PowerButton.qml
        PowerBatteryIndicator.qml
        PowerIcon.qml
        PowerPanel.qml
        PowerProfileSelector.qml
        BrightnessControl.qml
        NetworkButton.qml
        NetworkSharingQuick.qml
        NetworkTrafficChart.qml
        NetworkTrafficPanel.qml
        NetworkTraffic.js
        NetworkPanel.qml
        EnterpriseWifiForm.qml
        HiddenWifiForm.qml
        SavedWifiNetworks.qml
        WifiChooser.qml
        NotificationButton.qml
        VolumeIndicator.qml
        SpeakerIcon.qml
        MicrophoneIcon.qml
        BarToolTip.qml
        AudioButton.qml
        AudioPanel.qml
        PlaybackMixer.qml
        SystemTrayWidget.qml
        TrayArtwork.qml
        TrayOrder.js
        TrayButton.qml
        TrayActions.qml
        TrayPanel.qml
        NotificationActions.qml
        NotificationCenter.qml
        BarSampleButton.qml
        BarWidgetPopout.qml
        PluginAreaPanel.qml
        UnitConverterPanel.qml
        WidgetPopoutSample.qml
        BarHeightControl.qml
        LauncherButton.qml
        LauncherActionDrawer.qml
        LauncherApplicationGrid.qml
        LauncherApplicationTile.qml
        LauncherCategoryPicker.qml
        LauncherBusyIndicator.qml
        LauncherFilterFeedback.qml
        LauncherPanel.qml
        SearchBarPanel.qml
        SearchResultList.qml
        SearchResultRow.qml
        SearchResultSection.qml
        SearchSourcePicker.qml
        WorkspaceSwitcher.qml
        WallpaperTransition.qml
)

find_package(Qt6 6.8 REQUIRED COMPONENTS ShaderTools)
pkg_check_modules(Fontconfig REQUIRED IMPORTED_TARGET fontconfig)
pkg_check_modules(KeyboardLayout REQUIRED IMPORTED_TARGET xkbregistry>=1.0 xkbcommon>=1.0 xkeyboard-config)
pkg_get_variable(xkb_base xkeyboard-config xkb_base)
set_property(SOURCE keyboard_layout_catalog.cpp APPEND PROPERTY COMPILE_DEFINITIONS HYPRSHELLD_XKB_BASE="${xkb_base}")
qt_add_shaders(hyprshelld-ui wallpaper-transition-shaders
    PREFIX "/qt/qml/HyprShelld/UI"
    FILES shaders/wallpaper-reveal.frag
)

target_link_libraries(
    hyprshelld-ui
    PUBLIC
        Qt6::Qml
        Qt6::Quick
        Qt6::QuickControls2
        hyprshelld-color-core
        hyprshelld-component-core
        hyprshelld-lock-presentation
        PkgConfig::Fontconfig
    PRIVATE
        Qt6::Concurrent
        PkgConfig::KeyboardLayout
        PkgConfig::PipeWire
        PkgConfig::Systemd
        hyprshelld-wall-clock
)
target_include_directories(hyprshelld-ui PRIVATE "${PROJECT_SOURCE_DIR}/src")

# The applications import this module from QML, not through C++ calls.
# Retain its registration even with --as-needed and link-time optimization.
target_sources(hyprshelld-ui INTERFACE
    "$<$<STREQUAL:$<TARGET_PROPERTY:TYPE>,EXECUTABLE>:${CMAKE_CURRENT_SOURCE_DIR}/ui_registration.cpp>"
)

qt_query_qml_module(
    hyprshelld-ui
    PLUGIN_TARGET module_plugin
    TARGET_PATH module_target_path
    QMLDIR module_qmldir
    TYPEINFO module_typeinfo
    QML_FILES module_qml_files
    QML_FILES_DEPLOY_PATHS module_qml_deploy_paths
)

set(module_install_dir "${QT6_INSTALL_QML}/${module_target_path}")

if(IS_ABSOLUTE "${module_install_dir}")
    set(module_install_absolute "${module_install_dir}")
else()
    set(module_install_absolute "${CMAKE_INSTALL_PREFIX}/${module_install_dir}")
endif()

if(IS_ABSOLUTE "${CMAKE_INSTALL_LIBDIR}")
    set(library_install_absolute "${CMAKE_INSTALL_LIBDIR}")
else()
    set(library_install_absolute "${CMAKE_INSTALL_PREFIX}/${CMAKE_INSTALL_LIBDIR}")
endif()

file(
    RELATIVE_PATH module_library_path
    "${module_install_absolute}"
    "${library_install_absolute}"
)

set_target_properties(
    "${module_plugin}"
    PROPERTIES
        INSTALL_RPATH "\$ORIGIN/${module_library_path}"
)

install(
    TARGETS hyprshelld-ui
    ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}"
    LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}"
    RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
)

install(
    TARGETS "${module_plugin}"
    ARCHIVE DESTINATION "${module_install_dir}"
    LIBRARY DESTINATION "${module_install_dir}"
    RUNTIME DESTINATION "${module_install_dir}"
)

install(
    FILES
        "${module_qmldir}"
        "${module_typeinfo}"
    DESTINATION "${module_install_dir}"
)

list(LENGTH module_qml_files module_qml_file_count)
if(module_qml_file_count GREATER 0)
    math(EXPR module_qml_last_index "${module_qml_file_count} - 1")
    foreach(index RANGE 0 ${module_qml_last_index})
        list(GET module_qml_files ${index} source_file)
        list(GET module_qml_deploy_paths ${index} deploy_path)
        get_filename_component(destination_name "${deploy_path}" NAME)
        get_filename_component(destination_dir "${deploy_path}" DIRECTORY)

        install(
            FILES "${source_file}"
            DESTINATION "${module_install_dir}/${destination_dir}"
            RENAME "${destination_name}"
        )
    endforeach()
endif()

set(identity_dir "${PROJECT_SOURCE_DIR}/data/branding")
file(GLOB identity_assets CONFIGURE_DEPENDS
    "${identity_dir}/icons/*/*.png" "${identity_dir}/glyphs/*.svg")
qt_add_resources(hyprshelld-ui "hyprshelld_identity"
    PREFIX "/hyprshelld"
    BASE "${identity_dir}"
    FILES ${identity_assets} "${identity_dir}/hyprshelld-logo.png")
