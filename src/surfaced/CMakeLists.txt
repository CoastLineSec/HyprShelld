install(
    FILES
        shell.qml
        WallpaperTransitionRouter.qml
        WallpaperTransitionRouting.js
        WallpaperTransitionSurface.qml
        ColorPickerSurface.qml
        AudioOsd.qml
    DESTINATION "${CMAKE_INSTALL_DATADIR}/hyprshelld/surfaced"
)
