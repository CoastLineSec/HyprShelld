set(dock_qml_files qmldir DockApplications.qml DockApplicationModel.js)

foreach(file IN LISTS dock_qml_files)
    configure_file("${file}" "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/Dock/${file}" COPYONLY)
endforeach()

install(FILES ${dock_qml_files} DESTINATION "${QT6_INSTALL_QML}/HyprShelld/Dock")
