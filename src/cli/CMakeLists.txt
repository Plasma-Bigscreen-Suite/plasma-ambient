# plasma-ambient: the command line client, the link handler and the updater.
add_library(ambient_cli STATIC cli.cpp updater.cpp)
ambient_strict(ambient_cli)
target_include_directories(ambient_cli PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(ambient_cli PUBLIC ambient_core Qt6::DBus Qt6::Network)

qt_add_executable(plasma-ambient main.cpp)
target_link_libraries(plasma-ambient PRIVATE ambient_cli)
ambient_strict(plasma-ambient)
