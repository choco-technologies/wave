# (the test is not an application: it has no view and no icon)
set(DMOD_ASSETS_PATHS       "")
set(DMOD_ICON_PATH          "")

set(DMOD_MODULE_NAME        test_wave)
set(DMOD_MODULE_VERSION     ${PROJECT_VERSION})
set(DMOD_AUTHOR_NAME        "Choco Technologies")
set(DMOD_STACK_SIZE         4096)
set(DMOD_PRIORITY           0)
unset(DMOD_DMR_PATH)

dmod_add_test(${DMOD_MODULE_NAME} ${DMOD_MODULE_VERSION}
    wave_test.c
    ../src/library.c
)
target_include_directories(test_wave PRIVATE ../src)
target_compile_definitions(test_wave PRIVATE WAVE_NETWORK=1)
dmod_link_modules(test_wave dmjson)

# Register the test module with ctest - this replays the same two steps CI
# runs (see .github/templates/ci.yml.template): install the test module's
# dependencies with dmf-get, then execute it through dmod_loader. The test's
# exit code equals its number of failed steps (see dmod_add_test).
find_program(DMF_GET_EXECUTABLE dmf-get HINTS ${DMOD_TOOLS_BIN_DIR} PATHS ENV PATH)
find_program(DMOD_LOADER_EXECUTABLE dmod_loader HINTS ${DMOD_TOOLS_BIN_DIR} PATHS ENV PATH)

if(DMF_GET_EXECUTABLE AND DMOD_LOADER_EXECUTABLE)
    add_test(
        NAME ${DMOD_MODULE_NAME}
        COMMAND ${CMAKE_COMMAND} -E env DMOD_DMF_DIR=${DMOD_DMF_DIR}
            bash -c "${DMF_GET_EXECUTABLE} install -d ${DMOD_DMF_DIR}/${DMOD_MODULE_NAME}.dmd -y && ${DMOD_LOADER_EXECUTABLE} ${DMOD_DMF_DIR}/${DMOD_MODULE_NAME}.dmf"
    )
else()
    message(WARNING "dmf-get/dmod_loader not found - 'ctest' will not run ${DMOD_MODULE_NAME}. Build the tools first with -DDMOD_BUILD_TOOLS=ON")
endif()
