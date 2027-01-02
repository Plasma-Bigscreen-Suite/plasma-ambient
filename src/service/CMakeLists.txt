# The service: everything that touches the session (Wayland, D-Bus, network, the window).
add_library(ambient_service STATIC
    activation.cpp
    ambientwindow.cpp
    app.cpp
    bridgeclient.cpp
    controller.cpp
    dbusendpoint.cpp
    dbusinhibitions.cpp
    displayclient.cpp
    httpclient.cpp
    idleprobe.cpp
    immichclient.cpp
    inhibitionwatcher.cpp
    lockwatcher.cpp
    mediacache.cpp
    motionscenery.cpp
    mpriswatcher.cpp
    namewatcher.cpp
    offlinestore.cpp
    peerwatcher.cpp
    ports.cpp
    scenethumbnails.cpp
    scenicclient.cpp
    settingscontroller.cpp
    settingsstore.cpp
    settingswindow.cpp
    updates.cpp
    updateunits.cpp
    slideshow.cpp
    streamrelay.cpp
    viewbridge.cpp
    waylandidlenotifier.cpp
)
ambient_strict(ambient_service)
# The motion scenery catalogue, checked by the unit tests and compiled in.
qt_add_resources(ambient_service "scenery" PREFIX "/scenery" BASE ${PROJECT_SOURCE_DIR}/data
    FILES ${PROJECT_SOURCE_DIR}/data/scenery.json)
if(AMBIENT_TEST_HOOKS)
    target_sources(ambient_service PRIVATE fifoidlesource.cpp)
endif()
# The protocol code the scanner generates is not ours: it is compiled in its own target without
# our warning flags or instrumentation.
add_library(ambient_wayland_protocols STATIC)
qt_generate_wayland_protocol_client_sources(ambient_wayland_protocols
    FILES ${PROJECT_SOURCE_DIR}/protocols/ext-idle-notify-v1.xml)
target_link_libraries(ambient_wayland_protocols PUBLIC Qt6::WaylandClient)
target_include_directories(ambient_wayland_protocols PUBLIC ${CMAKE_CURRENT_BINARY_DIR})

target_include_directories(ambient_service PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(ambient_service PUBLIC
    ambient_core ambient_wayland_protocols ambient_viewsplugin Qt6::Gui Qt6::DBus Qt6::Network Qt6::Quick
    Qt6::WaylandClient)

qt_add_executable(plasma-ambient-service main.cpp)
target_link_libraries(plasma-ambient-service PRIVATE ambient_service)
ambient_strict(plasma-ambient-service)
