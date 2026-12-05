foreach(test protocol settings policy playlist motion cacheindex licence nowplaying
             drift commands cliargs media)
    ambient_test(unit_${test} unit SOURCES test_${test}.cpp LIBS ambient_core)
endforeach()
