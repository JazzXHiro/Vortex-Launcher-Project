# Copies tools/legendary/ next to VortexLauncher. Run by the sync_legendary
# target with -DSRC=<source dir> -DDST=<build dir>.
#
# A missing source is a warning, not an error: the launcher runs without
# Legendary (Epic games list and launch through the Epic Games Launcher), so a
# checkout without the binary still builds.
if(NOT EXISTS "${SRC}/legendary.exe")
    message(STATUS "Legendary: ${SRC}/legendary.exe not found -- Epic sign-in and installs will be unavailable in this build")
    return()
endif()
file(MAKE_DIRECTORY "${DST}")
file(GLOB _files "${SRC}/*")
foreach(_f IN LISTS _files)
    get_filename_component(_name "${_f}" NAME)
    execute_process(COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${_f}" "${DST}/${_name}")
endforeach()
