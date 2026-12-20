install(
    FILES
        shell.qml
        SettingsLaunch.js
        BarSurface.qml
        BarRevealInput.qml
        BarRevealSurface.qml
        BarRevealLease.qml
        BarStartupReveal.qml
        BarPopoutFocus.qml
        IncomingFirewallPrompt.qml
        IncomingFirewallRequests.qml
        BarPopoutSurface.qml
        ConnectedFrame.qml
        FrameDockOutputs.qml
        LauncherRequest.qml
        KeyboardLayoutSource.qml
        KeyboardLayoutProtocol.js
        HyprlandWorkspaceSource.qml
        HyprlandSocketRequest.qml
        HyprlandEventStream.qml
        HyprlandWorkspaceProtocol.js
        WorkspaceProjection.js
    DESTINATION "${CMAKE_INSTALL_DATADIR}/hyprshelld/bard"
)

install(
    FILES
        components/BarComponentHost.qml
        components/BuiltinComponentFactory.qml
        components/ComponentFactory.qml
        components/DeclarativeComponentFactory.qml
        components/LauncherButtonComponent.qml
        components/ActiveWindowComponent.qml
        components/TimeComponent.qml
        components/WorkspaceSwitcherComponent.qml
    DESTINATION "${CMAKE_INSTALL_DATADIR}/hyprshelld/bard/components"
)
