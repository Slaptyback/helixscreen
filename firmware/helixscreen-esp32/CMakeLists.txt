# SPDX-License-Identifier: GPL-3.0-or-later
cmake_minimum_required(VERSION 3.16)

# sdkconfig.local carries real WiFi/Moonraker credentials for the Task 10
# network HIL scenario (CONFIG_HELIX_NET_HIL) and is git-ignored — never
# committed. When present, layer it on top of sdkconfig.defaults; absent by
# default so a clean checkout builds with HIL disabled and empty credentials.
set(SDKCONFIG_DEFAULTS "sdkconfig.defaults")
if(EXISTS "${CMAKE_CURRENT_LIST_DIR}/sdkconfig.local")
    list(APPEND SDKCONFIG_DEFAULTS "sdkconfig.local")
endif()
# A debug overlay named by the build (scripts/esp32_build_debug_heap.sh) layers on last.
if(DEFINED ENV{HELIX_SDKCONFIG_OVERLAY})
    list(APPEND SDKCONFIG_DEFAULTS "$ENV{HELIX_SDKCONFIG_OVERLAY}")
endif()

# The board table the image is built for, boards/<HELIX_BOARD>.h:
# `idf.py -DHELIX_BOARD=waveshare_7b`. One build directory per board
# (`-B build-<board> -DSDKCONFIG=build-<board>/sdkconfig`), since the
# CMake cache keeps the choice.
set(HELIX_BOARD "ktouch" CACHE STRING "Board header in boards/ (boards/<name>.h)")
if(NOT EXISTS "${CMAKE_CURRENT_LIST_DIR}/boards/${HELIX_BOARD}.h")
    message(FATAL_ERROR "No board header boards/${HELIX_BOARD}.h for HELIX_BOARD=${HELIX_BOARD}")
endif()

# Extra components from outside this tree, each folder a component or a folder of components:
# `idf.py -DHELIX_EXTRA_COMPONENT_DIRS=/path/to/components`. The image then calls the three
# functions of main/extra_component.h, which they define; empty (the default) builds the image
# exactly as before. One cache entry per build directory, like HELIX_BOARD.
set(HELIX_EXTRA_COMPONENT_DIRS "" CACHE STRING "Folders of extra components built into the image (main/extra_component.h)")
if(HELIX_EXTRA_COMPONENT_DIRS)
    list(APPEND EXTRA_COMPONENT_DIRS ${HELIX_EXTRA_COMPONENT_DIRS})
endif()

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
# fmt's locale support references std::locale from every object that formats a
# float, and one reference links all of libstdc++'s facets. No format string here
# uses {:L}.
idf_build_set_property(COMPILE_DEFINITIONS "FMT_USE_LOCALE=0" APPEND)

# The app version is VERSION.txt, the same file the Makefile reads, so a firmware image
# reports the version a Linux build of the same commit does. The numeric fields come from
# the core triple, with any prerelease or build suffix cut off. helixapp and helixnet read
# these build properties; editing VERSION.txt reconfigures.
set(HELIX_VERSION_FILE "${CMAKE_CURRENT_LIST_DIR}/../../VERSION.txt")
file(STRINGS "${HELIX_VERSION_FILE}" HELIX_VERSION LIMIT_COUNT 1)
string(STRIP "${HELIX_VERSION}" HELIX_VERSION)
if(NOT HELIX_VERSION MATCHES "^([0-9]+)\\.([0-9]+)\\.([0-9]+)")
    message(FATAL_ERROR "VERSION.txt does not start with MAJOR.MINOR.PATCH: '${HELIX_VERSION}'")
endif()
idf_build_set_property(HELIX_VERSION "${HELIX_VERSION}")
idf_build_set_property(HELIX_VERSION_MAJOR "${CMAKE_MATCH_1}")
idf_build_set_property(HELIX_VERSION_MINOR "${CMAKE_MATCH_2}")
idf_build_set_property(HELIX_VERSION_PATCH "${CMAKE_MATCH_3}")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${HELIX_VERSION_FILE}")
project(helixscreen_esp32)

# The extra components (above): main links them and, with helixapp, compiles its side of the
# hook (HELIX_EXTRA_COMPONENT: the start call, the UI-thread pass, the console's extra handler,
# app_boot_moonraker_address).
if(HELIX_EXTRA_COMPONENT_DIRS)
    idf_build_get_property(helix_components BUILD_COMPONENTS)
    idf_component_get_property(helix_main_lib main COMPONENT_LIB)
    idf_component_get_property(helix_app_lib helixapp COMPONENT_LIB)
    set(helix_extra_found "")
    foreach(component ${helix_components})
        idf_component_get_property(component_dir ${component} COMPONENT_DIR)
        get_filename_component(component_dir "${component_dir}" REALPATH)
        foreach(extra_dir ${HELIX_EXTRA_COMPONENT_DIRS})
            get_filename_component(extra_dir "${extra_dir}" REALPATH)
            string(FIND "${component_dir}/" "${extra_dir}/" at)
            if(at EQUAL 0)
                idf_component_get_property(component_lib ${component} COMPONENT_LIB)
                target_link_libraries(${helix_main_lib} PRIVATE ${component_lib})
                list(APPEND helix_extra_found ${component})
            endif()
        endforeach()
    endforeach()
    if(NOT helix_extra_found)
        message(FATAL_ERROR "HELIX_EXTRA_COMPONENT_DIRS names no component: ${HELIX_EXTRA_COMPONENT_DIRS}")
    endif()
    message(STATUS "Extra components: ${helix_extra_found}")
    target_compile_definitions(${helix_main_lib} PRIVATE HELIX_EXTRA_COMPONENT=1)
    target_compile_definitions(${helix_app_lib} PRIVATE HELIX_EXTRA_COMPONENT=1)
endif()

# The ELF's SHA256 beside the image. A crash prints the first nine hex digits of the
# flashed ELF's hash ("ELF file SHA256:"), and symbolizing is only exact against that
# same ELF, so the sidecar is what a crash report is matched against.
add_custom_command(TARGET ${CMAKE_PROJECT_NAME}.elf POST_BUILD
    COMMAND sh -c "sha256sum ${CMAKE_PROJECT_NAME}.elf > ${CMAKE_PROJECT_NAME}.elf.sha256"
    WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
    VERBATIM)
