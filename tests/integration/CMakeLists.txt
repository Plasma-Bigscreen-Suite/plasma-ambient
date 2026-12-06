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
    add_dependencies(test_endtoend plasma-ambient-service plasma-ambient)
endif()
