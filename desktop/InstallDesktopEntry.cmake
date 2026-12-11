# Run by cmake --install (CMakeLists.txt): installs src/melonade-desktop.desktop with Exec= the installed binary's full path, from the
# prefix given at install time, so the menu doesn't look the binary up on PATH (~/.local/bin isn't on every session's PATH).
# MELONADE_DESKTOP_ENTRY is the source file.
set(exe "${CMAKE_INSTALL_PREFIX}/bin/melonade-desktop")
if (NOT IS_ABSOLUTE "${exe}")
    message(FATAL_ERROR "the install prefix ${CMAKE_INSTALL_PREFIX} isn't an absolute path, which the menu entry's Exec= needs")
endif()
# in quotes for spaces; these would need escapes in Exec=, so they stop the install instead
if (exe MATCHES "[\"`$\\\\%]")
    message(FATAL_ERROR "the install path ${exe} has a \" ` $ \\ or %, which the menu entry's Exec= can't hold as it is")
endif()
file(READ "${MELONADE_DESKTOP_ENTRY}" entry)
string(REPLACE "\nExec=melonade-desktop\n" "\nExec=\"${exe}\"\n" installed "${entry}")
if (installed STREQUAL entry)
    message(FATAL_ERROR "${MELONADE_DESKTOP_ENTRY} has no Exec=melonade-desktop line to replace")
endif()
set(dest "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/share/applications/melonade-desktop.desktop")
message(STATUS "Installing: ${dest}")
file(WRITE "${dest}" "${installed}")
list(APPEND CMAKE_INSTALL_MANIFEST_FILES "${dest}")
