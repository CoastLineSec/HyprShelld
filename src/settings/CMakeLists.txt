qt_add_library(
    hyprshelld-settings-route-intent
    STATIC
        settings_route_intent.cpp
        settings_route_intent.h
)

target_include_directories(
    hyprshelld-settings-route-intent
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}"
)

target_link_libraries(
    hyprshelld-settings-route-intent
    PUBLIC
        Qt6::Core
        hyprshelld-searchd-core
)

qt_add_executable(
    hyprshelld-settings
    main.cpp
)

qt_add_qml_module(
    hyprshelld-settings
    URI HyprShelld.Settings
    QML_FILES
        Main.qml
        AccountProviderIcon.qml
        AccountProviderPicker.qml
        AdvancedPage.qml
        AnimationCollectionsSummary.qml
        AnimationCurveEditor.qml
        AnimationRuleEditor.qml
        AppearancePage.qml
        AppearancePreview.qml
        BarPreview.qml
        BarSettingsPage.qml
        BindingEditor.qml
        BindingsPage.qml
        CompositorRecoveryDialog.qml
        ComponentPill.qml
        ComponentReviewDialog.qml
        ComponentsPage.qml
        ColorsPage.qml
        DisplayAdoptionDialog.qml
        DisplaysPage.qml
        DisplaySettingsCard.qml
        DisplayTopologyPreview.qml
        EnvironmentVariablesPage.qml
        GenericComponentSettings.qml
        GestureEditor.qml
        GestureSummaryList.qml
        InputDevicesPane.qml
        InputDeviceEditor.qml
        InputDeviceOverrideRow.qml
        InputDevicePreview.qml
        InputDevicesPage.qml
        InputPage.qml
        HyprlandCatalogPage.qml
        HyprlandCategoryGraphic.qml
        HyprlandOptionRow.qml
        HyprlandOverviewPage.qml
        KeyboardShortcutsPage.qml
        LauncherSettingsPage.qml
        LockLoginPage.qml
        LockLoginPreview.qml
        IdleLockingCard.qml
        LoginSettingsCard.qml
        SharedTypographyCard.qml
        NightLightCard.qml
        OnlineAccountsPage.qml
        PermissionsPage.qml
        RuleDecimalField.qml
        RuleOptionalField.qml
        RuleSafeIntegerField.qml
        RuleSummaryList.qml
        RulesPage.qml
        SchemaSettingRow.qml
        SearchdFilesystemSettings.qml
        SearchdFilesystemStatusCard.qml
        SettingsDecimalRow.qml
        SettingsSelectRow.qml
        SettingsSliderRow.qml
        SettingsSpinBoxRow.qml
        SettingsToggleRow.qml
        ShellHealthWarning.qml
        ThemeAutomationCard.qml
        ThemeModeSelector.qml
        TimePage.qml
        WallpaperPage.qml
        WallpaperBuiltInCard.qml
        WallpaperRotationCard.qml
        WallpaperLibraryCard.qml
        WallpaperPreview.qml
        WallpaperTransitionCard.qml
        WallpaperTransitionPreview.qml
        WorkspaceSwitcherSettings.qml
        WorkspaceRuleEditor.qml
        WorkspaceRuleSummaryList.qml
        WindowsLayoutPage.qml
        WorkspacesPage.qml
    RESOURCES
        providers/google.png
        providers/microsoft.svg
        providers/nextcloud.svg
        providers/fastmail.svg
        providers/icloud.png
        providers/yahoo.svg
        providers/NOTICE.md
)

target_link_libraries(
    hyprshelld-settings
    PRIVATE
        Qt6::Gui
        Qt6::Qml
        Qt6::Quick
        Qt6::QuickControls2
        hyprshelld-client
        hyprshelld-settings-route-intent
        hyprshelld-ui
)

target_compile_definitions(
    hyprshelld-settings
    PRIVATE
        HYPRSHELLD_SETTINGS_DESKTOP_ID="${HYPRSHELLD_SETTINGS_DESKTOP_ID}"
)

file(
    RELATIVE_PATH settings_library_path
    "${CMAKE_INSTALL_FULL_BINDIR}"
    "${CMAKE_INSTALL_FULL_LIBDIR}"
)

set_target_properties(
    hyprshelld-settings
    PROPERTIES
        INSTALL_RPATH "\$ORIGIN/${settings_library_path}"
)

install(
    TARGETS hyprshelld-settings
    RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
)
