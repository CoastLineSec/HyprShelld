# Keep the installed manual repository-shaped. Include referenced source files
# for offline reading, without assuming this snapshot has been published yet.
# This is only an install layout, not a second content source or website build.
set(hyprshelld_manual_root "${CMAKE_CURRENT_BINARY_DIR}/manual")
set(hyprshelld_manual_destination "${CMAKE_INSTALL_DATADIR}/doc/hyprshelld")
set(hyprshelld_manual_files README.md tools/BUILDING.md
    tests/quickshell/qualification/README.md packaging/arch/PKGBUILD.in)
foreach(directory IN ITEMS docs tools/reference data/branding data/wallpaper/backgrounds)
    file(GLOB_RECURSE entries CONFIGURE_DEPENDS LIST_DIRECTORIES false
        RELATIVE "${PROJECT_SOURCE_DIR}" "${PROJECT_SOURCE_DIR}/${directory}/*")
    list(APPEND hyprshelld_manual_files ${entries})
endforeach()

set(hyprshelld_manual_pending ${hyprshelld_manual_files})
set(hyprshelld_manual_files)
while(hyprshelld_manual_pending)
    list(POP_FRONT hyprshelld_manual_pending relative_path)
    if(relative_path IN_LIST hyprshelld_manual_files)
        continue()
    endif()
    list(APPEND hyprshelld_manual_files "${relative_path}")
    set(source "${PROJECT_SOURCE_DIR}/${relative_path}")
    set(destination "${hyprshelld_manual_root}/${relative_path}")
    # configure_file also makes edits to the source refresh the installed copy.
    configure_file("${source}" "${destination}" COPYONLY)
    if(relative_path MATCHES "\\.md$")
        file(READ "${source}" contents)
        get_filename_component(parent "${source}" DIRECTORY)
        # Follow the inline Markdown links used by this manual. External URLs
        # and same-page fragments require no additional local file.
        # Unbalanced square brackets cannot be individual CMake list entries.
        string(REPLACE "](" "HSD_MANUAL_LINK(" link_input "${contents}")
        string(REGEX MATCHALL "HSD_MANUAL_LINK\\([^()\n]+\\)" links "${link_input}")
        foreach(link IN LISTS links)
            string(REGEX REPLACE "^HSD_MANUAL_LINK\\((.*)\\)$" "\\1" target "${link}")
            if(target MATCHES "^([A-Za-z][A-Za-z0-9+.-]*:|#)")
                continue()
            endif()
            string(REGEX REPLACE "#.*$" "" local_path "${target}")
            get_filename_component(absolute_path "${parent}/${local_path}" ABSOLUTE)
            file(RELATIVE_PATH repository_path "${PROJECT_SOURCE_DIR}" "${absolute_path}")
            if(repository_path MATCHES "^\\.\\./" OR NOT EXISTS "${absolute_path}")
                message(FATAL_ERROR "Broken manual source link in ${relative_path}: ${target}")
            endif()
            if(repository_path IN_LIST hyprshelld_manual_files)
                continue()
            endif()
            if(IS_DIRECTORY "${absolute_path}")
                file(GLOB_RECURSE referenced_files CONFIGURE_DEPENDS
                    LIST_DIRECTORIES false RELATIVE "${PROJECT_SOURCE_DIR}"
                    "${absolute_path}/*")
                list(APPEND hyprshelld_manual_pending ${referenced_files})
            else()
                list(APPEND hyprshelld_manual_pending "${repository_path}")
            endif()
        endforeach()
    endif()
    get_filename_component(relative_parent "${relative_path}" DIRECTORY)
    install(FILES "${destination}"
        DESTINATION "${hyprshelld_manual_destination}/${relative_parent}"
        COMPONENT Documentation)
endwhile()
