# SPDX-License-Identifier: GPL-2.0-or-later
cmake_minimum_required(VERSION 3.16)
project(fcitx5-doubao VERSION 0.3.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Fcitx5Core 5.0.0 REQUIRED)
include(GNUInstallDirs)
include("${FCITX_INSTALL_CMAKECONFIG_DIR}/Fcitx5Utils/Fcitx5CompilerSettings.cmake")

set(DOUBAO_HOST_DIR "${CMAKE_INSTALL_FULL_LIBEXECDIR}/fcitx5-doubao")
set(DOUBAO_SETTINGS "${CMAKE_INSTALL_FULL_BINDIR}/doubao-ime-settings")
set(DOUBAO_MINGW_CC "x86_64-w64-mingw32-gcc" CACHE STRING "MinGW-w64 C compiler for the Wine-side helpers")

add_library(doubao MODULE src/doubao.cpp src/enginehost.cpp src/config.cpp)
target_link_libraries(doubao PRIVATE Fcitx5::Core)
target_compile_definitions(doubao PRIVATE FCITX5_DOUBAO_HOST="${DOUBAO_HOST_DIR}/doubao-engine-host"
                                          FCITX5_DOUBAO_SETTINGS="${DOUBAO_SETTINGS}")
set_target_properties(doubao PROPERTIES PREFIX "" OUTPUT_NAME "fcitx5-doubao")
install(TARGETS doubao DESTINATION "${FCITX_INSTALL_LIBDIR}/fcitx5")

configure_file(data/doubao-addon.conf.in doubao-addon.conf @ONLY)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/doubao-addon.conf" RENAME doubao.conf
        DESTINATION "${FCITX_INSTALL_PKGDATADIR}/addon")
install(FILES data/doubao.conf DESTINATION "${FCITX_INSTALL_PKGDATADIR}/inputmethod")

# Windows helpers that run inside the engine sandbox.
foreach(helper engine-bridge.exe signal_exit.exe service-launcher.exe alias-shim.dll)
  get_filename_component(name "${helper}" NAME_WE)
  set(source "${CMAKE_CURRENT_SOURCE_DIR}/../host/${name}.c")
  set(flags -O2 -s)
  if(helper MATCHES "[.]dll$")
    list(APPEND flags -shared)
  endif()
  add_custom_command(OUTPUT "${helper}"
                     COMMAND ${DOUBAO_MINGW_CC} ${flags} -o "${helper}" "${source}"
                     DEPENDS "${source}" VERBATIM)
  list(APPEND DOUBAO_HELPERS "${CMAKE_CURRENT_BINARY_DIR}/${helper}")
endforeach()
add_custom_target(doubao-helpers ALL DEPENDS ${DOUBAO_HELPERS})
install(PROGRAMS ../host/doubao-engine-host ${DOUBAO_HELPERS} DESTINATION "${DOUBAO_HOST_DIR}")

# The settings window (GTK 4 + libadwaita, Python).
install(PROGRAMS ../settings/doubao-ime-settings DESTINATION "${CMAKE_INSTALL_BINDIR}")
install(FILES ../settings/io.github.shitan677.DoubaoImeSettings.desktop
        DESTINATION "${CMAKE_INSTALL_DATADIR}/applications")

set(CPACK_GENERATOR DEB)
set(CPACK_PACKAGE_NAME fcitx5-doubao)
set(CPACK_PACKAGE_CONTACT "fcitx5-doubao")
set(CPACK_DEBIAN_PACKAGE_DEPENDS "fcitx5, bubblewrap, python3, python3-gi, gir1.2-gtk-4.0, gir1.2-adw-1")
set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
include(CPack)
