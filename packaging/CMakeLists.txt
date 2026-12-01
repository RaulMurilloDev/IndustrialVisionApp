find_program(APPIMAGETOOL NAMES appimagetool
    DOC "Path to appimagetool (executable or AppImage)")
set(APPIMAGE_RUNTIME "" CACHE FILEPATH "Optional local AppImage runtime for the target architecture")

set(INDUSTRIALVISION_CAMERA_STAGE "" CACHE PATH "Extracted matching Raspberry Pi libcamera runtime")
if(INDUSTRIALVISION_CAMERA_STAGE)
    set(INDUSTRIALVISION_CAMERA_PACKAGE "" CACHE STRING "Debian package owning the private libcamera ABI")
    if(NOT INDUSTRIALVISION_CAMERA_PACKAGE MATCHES "^libcamera[0-9]+\\.[0-9]+$")
        message(FATAL_ERROR "Specify the package owning the private libcamera ABI")
    endif()
    configure_file(shlibdeps-private-camera.in shlibdeps-private-camera @ONLY)
    configure_file(PrivateCameraCPack.cmake.in PrivateCameraCPack.cmake @ONLY)
    set(private_prefix opt/industrialvision)
    set(camera_lib "${INDUSTRIALVISION_CAMERA_STAGE}/usr/lib/aarch64-linux-gnu")
    install(TARGETS industrialvision_app RUNTIME DESTINATION "${private_prefix}/bin")
    file(GLOB camera_libraries "${camera_lib}/libcamera*.so.*" "${camera_lib}/libpisp.so.*")
    install(FILES ${camera_libraries} DESTINATION "${private_prefix}/lib")
    install(DIRECTORY "${camera_lib}/libcamera/ipa/" DESTINATION "${private_prefix}/lib/ipa" USE_SOURCE_PERMISSIONS)
    install(DIRECTORY "${INDUSTRIALVISION_CAMERA_STAGE}/usr/libexec/aarch64-linux-gnu/libcamera/"
        DESTINATION "${private_prefix}/libexec" USE_SOURCE_PERMISSIONS)
    install(DIRECTORY "${INDUSTRIALVISION_CAMERA_STAGE}/usr/share/libcamera"
        DESTINATION "${private_prefix}/share")
    install(DIRECTORY "${INDUSTRIALVISION_CAMERA_STAGE}/usr/share/libpisp"
        DESTINATION "${private_prefix}/share")
    install(DIRECTORY "${INDUSTRIALVISION_CAMERA_STAGE}/usr/share/doc/"
        DESTINATION usr/share/doc/industrialvision/third-party)
    install(FILES qt.conf DESTINATION "${private_prefix}/bin")
    install(PROGRAMS industrialvision DESTINATION usr/bin)
    install(FILES industrialvision DESTINATION usr/bin RENAME industrialvision_app
        PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)
    file(READ "${CMAKE_CURRENT_SOURCE_DIR}/industrialvision.desktop" desktop_entry)
    string(REPLACE "Exec=industrialvision_app" "Exec=industrialvision" desktop_entry "${desktop_entry}")
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/industrialvision.desktop" "${desktop_entry}")
    install(FILES "${CMAKE_CURRENT_BINARY_DIR}/industrialvision.desktop" DESTINATION usr/share/applications)
else()
    install(TARGETS industrialvision_app RUNTIME DESTINATION bin)
    install(FILES industrialvision.desktop DESTINATION share/applications)
endif()
if(INDUSTRIALVISION_CAMERA_STAGE)
    install(FILES industrialvision.svg DESTINATION usr/share/icons/hicolor/scalable/apps)
else()
    install(FILES industrialvision.svg DESTINATION share/icons/hicolor/scalable/apps)
endif()

set(package_dir "${CMAKE_BINARY_DIR}/packages")
set(app_dir "${CMAKE_CURRENT_BINARY_DIR}/IndustrialVision.AppDir")

if(NOT INDUSTRIALVISION_CAMERA_STAGE)
    add_custom_target(package-appimage
        COMMAND "${CMAKE_COMMAND}"
            "-DAPPIMAGETOOL=${APPIMAGETOOL}"
            "-DAPPIMAGE_RUNTIME=${APPIMAGE_RUNTIME}"
            "-DAPP_DIR=${app_dir}"
            "-DOUTPUT_DIR=${package_dir}"
            "-DVERSION=${PROJECT_VERSION}"
            "-DPROCESSOR=${CMAKE_SYSTEM_PROCESSOR}"
            "-DBUILD_DIR=${CMAKE_BINARY_DIR}"
            "-DBUILD_CONFIG=$<CONFIG>"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/BuildAppImage.cmake"
        DEPENDS industrialvision_app
        USES_TERMINAL
        VERBATIM
    )
endif()


add_custom_target(package-deb
    COMMAND "${CMAKE_CPACK_COMMAND}" -G DEB -C "$<CONFIG>"
        --config "${CMAKE_BINARY_DIR}/CPackConfig.cmake"
    DEPENDS industrialvision_app
    USES_TERMINAL
    VERBATIM
)

if(TARGET package-appimage)
    add_custom_target(packages DEPENDS package-deb package-appimage)
endif()

set(CPACK_GENERATOR DEB)
set(CPACK_PACKAGE_NAME industrialvision)
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Recipe-driven industrial vision station")
set(CPACK_PACKAGE_CONTACT "OpenVisionInspector contributors")
set(CPACK_PACKAGE_DIRECTORY "${package_dir}")
set(CPACK_PACKAGING_INSTALL_PREFIX /usr)
set(CPACK_STRIP_FILES TRUE)
set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
set(CPACK_DEBIAN_PACKAGE_SECTION graphics)
set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS TRUE)
set(CPACK_DEBIAN_PACKAGE_DEPENDS "qt6-qpa-plugins")
set(CPACK_DEBIAN_PACKAGE_RECOMMENDS "qt6-wayland, libcamera-ipa")
if(INDUSTRIALVISION_CAMERA_STAGE)
    set(CPACK_PROJECT_CONFIG_FILE "${CMAKE_CURRENT_BINARY_DIR}/PrivateCameraCPack.cmake")
    set(CPACK_PACKAGING_INSTALL_PREFIX /)
    set(CPACK_DEBIAN_PACKAGE_RELEASE 1)
    # CPack must preserve the signed IPA modules byte-for-byte.
    set(CPACK_STRIP_FILES FALSE)
    set(CPACK_DEBIAN_PACKAGE_DEPENDS "qt6-qpa-plugins, qt6-wayland, qt6-image-formats-plugins, libqt6svg6, fonts-dejavu-core, libssl3t64, ca-certificates, gstreamer1.0-plugins-base")
    unset(CPACK_DEBIAN_PACKAGE_RECOMMENDS)
endif()
set(CPACK_OUTPUT_CONFIG_FILE "${CMAKE_BINARY_DIR}/CPackConfig.cmake")
set(CPACK_SOURCE_OUTPUT_CONFIG_FILE "${CMAKE_BINARY_DIR}/CPackSourceConfig.cmake")
include(CPack)
