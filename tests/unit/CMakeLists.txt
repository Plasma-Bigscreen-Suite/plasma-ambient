foreach(test protocol settings policy playlist motion cacheindex licence nowplaying burnin
             drift commands cliargs media immich scenic endpoints viewmodel
             updaterecord resolution scenery motionguard offline suiteservice)
    ambient_test(unit_${test} unit SOURCES test_${test}.cpp LIBS ambient_core)
endforeach()
