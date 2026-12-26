# Run by `cmake --install build --prefix ~/.local` on Omarchy: has the icon
# follow the theme, by installing the theme-set hook and running it once.
# A package installs for every user, from a build machine, so it skips this.
set(home "$ENV{HOME}")
if(home STREQUAL "" OR NOT "$ENV{DESTDIR}" STREQUAL "" OR NOT CMAKE_INSTALL_PREFIX STREQUAL "${home}/.local")
  return()
endif()
find_program(NEDEN_HOOK_INSTALL omarchy-hook-install)
find_program(NEDEN_DRAW_ICONS omarchy-theme-set-icons)
if(NOT NEDEN_HOOK_INSTALL OR NOT NEDEN_DRAW_ICONS)
  return()
endif()

# Neden 0.1.0 put its icon where Omarchy links the drawn one, and Omarchy
# leaves a file there alone. Only that same file goes, never the user's own.
set(old "${home}/.local/share/icons/hicolor/scalable/apps/neden.svg")
set(own "${home}/.local/share/icons/hicolor/512x512/apps/neden.svg")
if(EXISTS "${old}" AND NOT IS_SYMLINK "${old}")
  file(SHA256 "${old}" old_hash)
  file(SHA256 "${own}" own_hash)
  if(old_hash STREQUAL own_hash)
    file(REMOVE "${old}")
  endif()
endif()

set(theme "")
if(EXISTS "${home}/.local/state/omarchy/current/theme.name")
  file(STRINGS "${home}/.local/state/omarchy/current/theme.name" theme LIMIT_COUNT 1)
endif()
execute_process(COMMAND "${NEDEN_HOOK_INSTALL}" theme-set "${home}/.local/share/neden/neden-icon" RESULT_VARIABLE hooked)
if(hooked EQUAL 0)
  execute_process(COMMAND bash "${home}/.config/omarchy/hooks/theme-set.d/neden-icon" "${theme}" RESULT_VARIABLE hooked)
endif()
if(NOT hooked EQUAL 0)
  message(WARNING "Neden is installed, but its icon could not be set to follow the Omarchy theme.")
endif()
