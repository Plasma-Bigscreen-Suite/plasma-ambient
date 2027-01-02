# Integration tests run real processes against private compositors and buses.
add_test(NAME integration_idle
    COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/test_idle_compositor.sh
        $<TARGET_FILE:plasma-ambient-service>)
set_tests_properties(integration_idle PROPERTIES
    LABELS integration TIMEOUT 60 SKIP_RETURN_CODE 77 RUN_SERIAL TRUE)

# Idleness reaches the service through the PLASMA_AMBIENT_IDLE_FIFO hook, built with the hooks only.
if(AMBIENT_TEST_HOOKS)
    ambient_test(test_endtoend integration BUS SOURCES test_endtoend.cpp
        LIBS ambient_core ambient_testsupport Qt6::DBus)
    # Reads the service's settings window from inside. Qt finds it below QT_PLUGIN_PATH/generic.
    add_library(windowprobe MODULE windowprobe.cpp)
    target_link_libraries(windowprobe PRIVATE Qt6::Gui Qt6::Network Qt6::Quick)
    target_compile_options(windowprobe PRIVATE -Wall -Wextra)
    if(AMBIENT_WERROR)
        target_compile_options(windowprobe PRIVATE -Werror)
    endif()
    set_target_properties(windowprobe PROPERTIES
        LIBRARY_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/plugins/generic)
    add_dependencies(test_endtoend plasma-ambient-service plasma-ambient windowprobe)
endif()
