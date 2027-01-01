cmake_minimum_required(VERSION 3.18)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT DEFINED DMOD_MODULE_VERSION)
    set(DMOD_MODULE_VERSION "0.1" CACHE STRING "DMOD module version")
endif()

set(DMOD_MODE "DMOD_MODULE" CACHE STRING "DMOD build mode")
set(DMOD_BUILD_TESTS OFF CACHE BOOL "Build tests")
set(DMOD_BUILD_EXAMPLES OFF CACHE BOOL "Build examples")
set(DMOD_BUILD_TOOLS OFF CACHE BOOL "Build tools")
set(DMOD_BUILD_TEMPLATES OFF CACHE BOOL "Build templates")
option(DMOD_USE_INSTALLED_SDK "Use an installed dmod-dev SDK when available" ON)

# Explicit source paths take precedence over an installed SDK. Resolve DMOD
# before project() so DMOD_TOOLS_NAME can select the compiler in either flow.
set(_dmod_installed_sdk FALSE)
if(DMOD_USE_INSTALLED_SDK AND DMOD_MODE STREQUAL "DMOD_MODULE"
        AND NOT DMOD_DIR AND NOT FETCHCONTENT_SOURCE_DIR_DMOD)
    find_package(dmod CONFIG QUIET)
    if(dmod_FOUND)
        set(_dmod_installed_sdk TRUE)
    endif()
endif()

if(NOT _dmod_installed_sdk)
    if(DEFINED DMOD_DIR AND NOT "${DMOD_DIR}" STREQUAL "")
        set(FETCHCONTENT_SOURCE_DIR_DMOD "${DMOD_DIR}" CACHE PATH "" FORCE)
    endif()
    include(FetchContent)
    FetchContent_Declare(
        dmod
        GIT_REPOSITORY https://github.com/choco-technologies/dmod.git
        GIT_TAG        develop
    )
    FetchContent_MakeAvailable(dmod)
endif()

project(wave VERSION ${DMOD_MODULE_VERSION}
    DESCRIPTION "Wave music client for dmodOS"
    LANGUAGES C CXX)

if(NOT _dmod_installed_sdk)
    set(DMOD_DIR "${dmod_SOURCE_DIR}" CACHE PATH "DMOD source directory")
    set(DMOD_SCRIPTS_DIR "${DMOD_DIR}/scripts" CACHE PATH "DMOD scripts directory")
    include("${DMOD_DIR}/paths.cmake")
    dmod_setup_external_module()
endif()

# Name of the module
set(DMOD_MODULE_NAME        wave)

# Author (should be string)
set(DMOD_AUTHOR_NAME        "Choco Technologies")

# Stack size for the module (should be integer)
set(DMOD_STACK_SIZE         6144)

# Priority for the thread of the module (should be integer)
set(DMOD_PRIORITY           0)

# Path to the .dmr file - enables release package creation in build/packages/
set(DMOD_DMR_PATH           ${CMAKE_CURRENT_SOURCE_DIR}/wave.dmr)

# List of MAL interfaces implemented by this module (leave empty if none)
set(DMOD_MAL_IMPLS          )

# 480x800: the rent of phoneui on the Elecrow (480 x 700), 800x1280: the one of an 800x1280 screen (800 x 1120, e.g. the 8" ESP32-P4
# board - made of the 480x800 page by scripts/scale_view.py)
set(WAVE_SCREENS "480x800;800x1280" CACHE STRING "Screen variants to package")
option(WAVE_NETWORK "Connect Wave to a server over dmodOS TCP" ON)
option(WAVE_TLS "Enable HTTPS server connections" ON)
set(DMOD_ASSETS_PATHS       ${CMAKE_CURRENT_SOURCE_DIR}/views)
set(DMOD_ASSETS_SCREENS     ${WAVE_SCREENS})

# The icon of the application in the launcher: icons/icon.svg (the default one), icons/<screen>/icon.svg for a kind of screen
set(DMOD_ICON_PATH          ${CMAKE_CURRENT_SOURCE_DIR}/icons)

#
#   dmod_add_executable - create an executable module
#   it has the same signature as add_executable,
#   and can be used in the same way after the creation
#   (for example, to link libraries)
#
set(wave_sources src/wave.c src/library.c)
set(wave_dependencies dmdrvi@>=2.5 dmosi libdmview@>=0.23.3)
if(WAVE_NETWORK)
    list(APPEND wave_sources src/server.c src/net.c src/credentials.c)
    list(APPEND wave_dependencies dmjson dmhttp dmtls dmtcp dmdns dmip dmroute dmnetif dmcrypto dmsecrets)
endif()

dmod_add_executable(wave ${DMOD_MODULE_VERSION} ${wave_sources})
if(WAVE_NETWORK)
    target_compile_definitions(wave PRIVATE WAVE_NETWORK=1)
    if(WAVE_TLS)
        target_compile_definitions(wave PRIVATE WAVE_TLS=1)
    endif()
endif()
dmod_link_modules(wave ${wave_dependencies})

enable_testing()
if(NOT CMAKE_CROSSCOMPILING AND DMOD_TOOLS_NAME MATCHES "x86_64")
    add_subdirectory(tests)
endif()
