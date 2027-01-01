foreach(test protocol settings policy playlist motion cacheindex licence nowplaying burnin
             drift commands cliargs media immich scenic endpoints viewmodel
             updaterecord resolution scenery motionguard offline suiteservice)
    ambient_test(unit_${test} unit SOURCES test_${test}.cpp LIBS ambient_core)
endforeach()
# neon-outage.yml repeats ci.yml's jobs.
add_test(NAME unit_outage_drill
    COMMAND python3 ${AMBIENT_TESTS_DIR}/unit/test_outage_drill.py -v)
set_tests_properties(unit_outage_drill PROPERTIES LABELS unit TIMEOUT 60)
