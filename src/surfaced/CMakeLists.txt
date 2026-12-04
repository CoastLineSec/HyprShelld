install(
    FILES
        shell.qml
        WallpaperTransitionRouter.qml
        WallpaperTransitionRouting.js
        WallpaperTransitionSurface.qml
        LauncherSurface.qml
        LauncherSurfaceRouter.qml
        ColorPickerSurface.qml
    DESTINATION "${CMAKE_INSTALL_DATADIR}/hyprshelld/surfaced"
)
