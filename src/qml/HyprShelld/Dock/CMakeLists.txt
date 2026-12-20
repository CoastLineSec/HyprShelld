# Quickshell isolates each shell's configuration root. Package the same
# read-only IPC transport used by Bard in the dock's named import module.
set(dock_module_dir "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/Dock")
set(dock_qml_files
    DockApplications.qml
    DockApplicationModel.js
    PanelWindowTracker.qml
    PanelOverlap.js
    "${PROJECT_SOURCE_DIR}/src/bard/BarRevealInput.qml"
    "${PROJECT_SOURCE_DIR}/src/bard/HyprlandWorkspaceSource.qml"
    "${PROJECT_SOURCE_DIR}/src/bard/HyprlandEventStream.qml"
    "${PROJECT_SOURCE_DIR}/src/bard/HyprlandSocketRequest.qml"
    "${PROJECT_SOURCE_DIR}/src/bard/HyprlandWorkspaceProtocol.js"
    "${PROJECT_SOURCE_DIR}/src/bard/WorkspaceProjection.js"
)
configure_file(qmldir.in "${dock_module_dir}/qmldir" COPYONLY)
foreach(file IN LISTS dock_qml_files)
    get_filename_component(name "${file}" NAME)
    configure_file("${file}" "${dock_module_dir}/${name}" COPYONLY)
endforeach()
install(FILES "${dock_module_dir}/qmldir" ${dock_qml_files} DESTINATION "${QT6_INSTALL_QML}/HyprShelld/Dock")
