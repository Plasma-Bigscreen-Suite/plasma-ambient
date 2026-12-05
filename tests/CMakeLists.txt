find_package(Qt6 REQUIRED COMPONENTS Test Network)

set(AMBIENT_TESTS_DIR ${CMAKE_CURRENT_SOURCE_DIR})

# ambient_test(NAME LEVEL SOURCES... [LIBS ...] [BUS])
# LEVEL is unit, component or integration: the CTest label the CI job selects.
# BUS runs the test under its own dbus-run-session, so it never sees the desktop's session bus.
function(ambient_test name level)
    cmake_parse_arguments(TEST "BUS" "" "SOURCES;LIBS" ${ARGN})
    add_executable(${name} ${TEST_SOURCES})
    target_link_libraries(${name} PRIVATE Qt6::Test ${TEST_LIBS})
    target_include_directories(${name} PRIVATE ${AMBIENT_TESTS_DIR}/support)
    target_compile_definitions(${name} PRIVATE
        AMBIENT_FIXTURES="${AMBIENT_TESTS_DIR}/fixtures"
        AMBIENT_BINARY_DIR="${PROJECT_BINARY_DIR}"
        AMBIENT_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
    # Tests build requests and responses as partial aggregates.
    target_compile_options(${name} PRIVATE -Wall -Wextra -Wno-missing-field-initializers)
    if(AMBIENT_WERROR)
        target_compile_options(${name} PRIVATE -Werror)
    endif()
    if(TEST_BUS)
        add_test(NAME ${name} COMMAND dbus-run-session -- $<TARGET_FILE:${name}>)
    else()
        add_test(NAME ${name} COMMAND ${name})
    endif()
    set_tests_properties(${name} PROPERTIES
        LABELS ${level}
        TIMEOUT 300
        # No test reaches the internet: every endpoint points at a closed local port unless the
        # test sets its own.
        ENVIRONMENT "PLASMA_AMBIENT_ENDPOINTS=${AMBIENT_TESTS_DIR}/fixtures/endpoints-offline.json;QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QT_LOGGING_RULES=*.debug=false;LC_ALL=C.UTF-8")
endfunction()

# Fakes shared by the component and integration tests.
add_library(ambient_testsupport STATIC support/fakehttp.cpp support/fakeimmich.cpp)
target_include_directories(ambient_testsupport PUBLIC support)
target_link_libraries(ambient_testsupport PUBLIC Qt6::Network Qt6::Gui)

add_subdirectory(unit)

add_subdirectory(component)

add_subdirectory(integration)
