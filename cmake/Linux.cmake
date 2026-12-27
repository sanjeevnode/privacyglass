# The GTK 3 + WebKitGTK build, with a .deb via `cpack`.

include(GNUInstallDirs)
find_package(PkgConfig REQUIRED)
# 2.40: webkit_response_policy_decision_is_main_frame_main_resource()
pkg_check_modules(WEBKIT REQUIRED IMPORTED_TARGET webkit2gtk-4.1>=2.40)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

add_executable(privacyglass
  src/linux/main.cpp
  src/linux/MainWindow.cpp
  src/linux/WebView.cpp
  ${COMMON_SOURCES})
target_include_directories(privacyglass PRIVATE src ${CMAKE_BINARY_DIR}/generated)
target_link_libraries(privacyglass PRIVATE PkgConfig::WEBKIT)
target_compile_definitions(privacyglass PRIVATE APP_VERSION="${APP_VERSION_FULL}")
target_compile_options(privacyglass PRIVATE -Wall -Wextra)

set(APP_ID io.github.sanjeevnode.PrivacyGlass)
install(TARGETS privacyglass)
install(FILES packaging/linux/${APP_ID}.desktop
  DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES assets/icons/icon.png
  DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/512x512/apps RENAME ${APP_ID}.png)

set(CPACK_GENERATOR DEB)
set(CPACK_PACKAGE_NAME privacyglass)
set(CPACK_PACKAGE_VERSION ${APP_VERSION_FULL})
set(CPACK_PACKAGE_CONTACT "sanjeevnode <https://github.com/sanjeevnode/privacyglass>")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "WhatsApp Web with chats blurred by default")
set(CPACK_PACKAGE_HOMEPAGE_URL "https://github.com/sanjeevnode/privacyglass")
set(CPACK_PACKAGE_DIRECTORY ${CMAKE_SOURCE_DIR}/dist)
set(CPACK_PACKAGING_INSTALL_PREFIX /usr)
set(CPACK_STRIP_FILES ON)
set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
set(CPACK_DEBIAN_PACKAGE_SECTION net)
set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
# Codecs for voice messages and videos.
set(CPACK_DEBIAN_PACKAGE_RECOMMENDS "gstreamer1.0-plugins-good, gstreamer1.0-libav")
include(CPack)
