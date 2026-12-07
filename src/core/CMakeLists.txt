# Logic without GUI or I/O. Everything here is unit tested.
add_library(ambient_core STATIC
    burnin.cpp
    cacheindex.cpp
    cliargs.cpp
    commands.cpp
    drift.cpp
    endpoints.cpp
    immich.cpp
    licence.cpp
    media.cpp
    motion.cpp
    nowplaying.cpp
    playlist.cpp
    policy.cpp
    protocol.cpp
    resolution.cpp
    scenic.cpp
    settings.cpp
    updaterecord.cpp
    viewmodel.cpp
)
target_include_directories(ambient_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(ambient_core PUBLIC Qt6::Core)
ambient_strict(ambient_core)
