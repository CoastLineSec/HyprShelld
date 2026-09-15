install(
    FILES
        shell.qml
        WallpaperTransitionRouter.qml
        WallpaperTransitionRouting.js
        WallpaperTransitionSurface.qml
        BarSurface.qml
        LauncherSurface.qml
        LauncherSurfaceRouter.qml
        ColorPickerSurface.qml
        HyprlandWorkspaceSource.qml
        HyprlandSocketRequest.qml
        HyprlandEventStream.qml
        HyprlandWorkspaceProtocol.js
        WorkspaceProjection.js
    DESTINATION "${CMAKE_INSTALL_DATADIR}/hyprshelld/surfaced"
)

install(
    FILES
        components/BarComponentHost.qml
        components/ComponentFactory.qml
        components/BuiltinComponentFactory.qml
        components/DeclarativeComponentFactory.qml
        components/LauncherButtonComponent.qml
        components/TimeComponent.qml
        components/WorkspaceSwitcherComponent.qml
    DESTINATION "${CMAKE_INSTALL_DATADIR}/hyprshelld/surfaced/components"
)
