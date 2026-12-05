# Integration tests run real processes against private compositors and buses.
add_test(NAME integration_idle
    COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/test_idle_compositor.sh
        $<TARGET_FILE:plasma-ambient-service>)
set_tests_properties(integration_idle PROPERTIES
    LABELS integration TIMEOUT 60 SKIP_RETURN_CODE 77 RUN_SERIAL TRUE)
