ambient_test(test_dbusinhibitions component BUS
    SOURCES test_dbusinhibitions.cpp LIBS ambient_service)
ambient_test(test_servicecli component
    SOURCES test_servicecli.cpp)
add_dependencies(test_servicecli plasma-ambient-service)
ambient_test(test_idleprobe component BUS
    SOURCES test_idleprobe.cpp LIBS ambient_service)
