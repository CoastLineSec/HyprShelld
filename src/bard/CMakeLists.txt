install(
    FILES
        shell.qml
        BarSurface.qml
        ConnectedFrame.qml
        FrameDockOutputs.qml
        FrameOutline.js
        LauncherRequest.qml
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
        components/TimeComponent.qml
        components/WorkspaceSwitcherComponent.qml
    DESTINATION "${CMAKE_INSTALL_DATADIR}/hyprshelld/bard/components"
)
