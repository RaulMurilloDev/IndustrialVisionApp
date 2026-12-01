if(NOT APPIMAGETOOL OR NOT EXISTS "${APPIMAGETOOL}")
    message(FATAL_ERROR "Install appimagetool or configure -DAPPIMAGETOOL=/path/to/appimagetool.")
endif()

if(PROCESSOR MATCHES "^(aarch64|arm64)$")
    set(architecture aarch64)
elseif(PROCESSOR MATCHES "^(x86_64|amd64)$")
    set(architecture x86_64)
else()
    message(FATAL_ERROR "AppImage packaging does not support ${PROCESSOR}. Use a 64-bit ARM or x86 build.")
endif()

if(APPIMAGE_RUNTIME)
    if(NOT EXISTS "${APPIMAGE_RUNTIME}")
        message(FATAL_ERROR "AppImage runtime not found: ${APPIMAGE_RUNTIME}")
    endif()
    set(runtime_option --runtime-file "${APPIMAGE_RUNTIME}")
endif()

file(REMOVE_RECURSE "${APP_DIR}")
file(MAKE_DIRECTORY "${APP_DIR}" "${OUTPUT_DIR}")
if(DEB_PACKAGE)
    execute_process(
        COMMAND dpkg-deb -x "${DEB_PACKAGE}" "${APP_DIR}"
        RESULT_VARIABLE result
    )
else()
    execute_process(
        COMMAND "${CMAKE_COMMAND}" --install "${BUILD_DIR}" --config "${BUILD_CONFIG}"
            --prefix "${APP_DIR}/usr" --strip
        RESULT_VARIABLE result
    )
endif()
if(NOT result STREQUAL "0")
    message(FATAL_ERROR "AppDir staging failed (${result}).")
endif()

configure_file("${CMAKE_CURRENT_LIST_DIR}/AppRun" "${APP_DIR}/AppRun" COPYONLY)
if(DEB_PACKAGE)
    configure_file("${APP_DIR}/usr/share/applications/industrialvision.desktop"
        "${APP_DIR}/industrialvision.desktop" COPYONLY)
else()
    configure_file("${CMAKE_CURRENT_LIST_DIR}/industrialvision.desktop"
        "${APP_DIR}/industrialvision.desktop" COPYONLY)
endif()
configure_file("${CMAKE_CURRENT_LIST_DIR}/industrialvision.svg"
    "${APP_DIR}/industrialvision.svg" COPYONLY)

execute_process(
    COMMAND "${CMAKE_COMMAND}" -E env "ARCH=${architecture}" APPIMAGE_EXTRACT_AND_RUN=1
        "${APPIMAGETOOL}" --no-appstream ${runtime_option} "${APP_DIR}"
        "${OUTPUT_DIR}/IndustrialVision-${VERSION}-${architecture}.AppImage"
    RESULT_VARIABLE result
)
if(NOT result STREQUAL "0")
    message(FATAL_ERROR "appimagetool failed (${result}).")
endif()
