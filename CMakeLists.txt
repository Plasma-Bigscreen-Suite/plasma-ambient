cmake_minimum_required(VERSION 3.25)

project(plasma-ambient LANGUAGES C CXX)

# The release version is stamped in by the release build; it is never committed. A source tarball
# carries it in a VERSION file.
set(ambient_default_version "0.0.0-dev")
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/VERSION)
    file(STRINGS ${CMAKE_CURRENT_SOURCE_DIR}/VERSION ambient_default_version LIMIT_COUNT 1)
endif()
set(AMBIENT_VERSION "${ambient_default_version}" CACHE STRING "Version stamped into the binaries")

option(AMBIENT_TESTS "Build the tests" ON)
option(AMBIENT_COVERAGE "Instrument our own code for line coverage" OFF)
# Warnings are errors in CI and development only: a television that builds a release from source
# with a newer compiler or Qt must not fail on a new warning.
option(AMBIENT_WERROR "Treat warnings as errors" OFF)
option(AMBIENT_TEST_HOOKS "Build the hooks the integration tests drive (never in releases)" OFF)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui DBus Network Qml Quick WaylandClient QuickControls2)
qt_standard_project_setup(REQUIRES 6.8)
# Installed programs find Qt through the system's loader paths only, never beside themselves.
set(CMAKE_SKIP_INSTALL_RPATH ON)
if(QT_KNOWN_POLICY_QTP0006)
    qt_policy(SET QTP0006 NEW)
endif()

# Our own code is warning-free. Generated code (moc, the Wayland scanner, QML) is built without
# these flags.
function(ambient_strict target)
    target_compile_options(${target} PRIVATE -Wall -Wextra)
    if(AMBIENT_WERROR)
        target_compile_options(${target} PRIVATE -Werror)
    endif()
    if(AMBIENT_COVERAGE)
        target_compile_options(${target} PRIVATE --coverage -O0 -fno-inline -fprofile-update=atomic)
        target_link_options(${target} PRIVATE --coverage)
    endif()
endfunction()

if(AMBIENT_COVERAGE)
    add_link_options(--coverage)
endif()

if(AMBIENT_TEST_HOOKS)
    add_compile_definitions(AMBIENT_TEST_HOOKS)
endif()

add_compile_definitions(
    AMBIENT_VERSION="${AMBIENT_VERSION}"
    QT_NO_KEYWORDS
    QT_NO_CAST_FROM_ASCII
    QT_NO_URL_CAST_FROM_STRING
)

add_subdirectory(src/core)
add_subdirectory(qml)
add_subdirectory(src/service)
add_subdirectory(src/cli)

# A release: bin/ and share/plasma-ambient/ (installer, units, D-Bus activation, desktop entries
# and BUILD_INFO, which the installer reads to decide whether the prebuilt binaries fit).
configure_file(packaging/BUILD_INFO.in ${PROJECT_BINARY_DIR}/BUILD_INFO @ONLY)
install(TARGETS plasma-ambient-service plasma-ambient RUNTIME DESTINATION bin)
install(FILES ${PROJECT_BINARY_DIR}/BUILD_INFO DESTINATION share/plasma-ambient)
install(PROGRAMS packaging/install.sh packaging/get.sh DESTINATION share/plasma-ambient)
# fits.awk: whether prebuilt programs fit a system; services.json.in: the services where systemd is
# not what runs them; capabilities.toml: what building needs, by package manager; requirements.json:
# what the suite is told that Ambient needs.
install(FILES packaging/fits.awk packaging/services.json.in packaging/capabilities.toml packaging/requirements.json
    DESTINATION share/plasma-ambient)
install(DIRECTORY packaging/systemd packaging/dbus packaging/applications
    DESTINATION share/plasma-ambient)

if(AMBIENT_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
