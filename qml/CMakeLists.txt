# The views, compiled into the service as the QML module org.bigscreen.ambient. Views only: every
# decision is made in C++ (QML cannot be measured for coverage).
qt_add_library(ambient_views STATIC)
qt_add_qml_module(ambient_views
    URI org.bigscreen.ambient
    VERSION 1.0
    OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}/qml/org/bigscreen/ambient
    PLUGIN_TARGET ambient_viewsplugin
    CLASS_NAME AmbientViewsPlugin
    QML_FILES
        Ambient.qml
        ClockBlock.qml
        Fallback.qml
        InfoBlock.qml
        Layer.qml
        ScenePreview.qml
        Settings.qml
        VideoLayer.qml
)

# The standard settings editor uses Qt Quick Controls, without KDE Frameworks.
target_link_libraries(ambient_views PRIVATE Qt6::QuickControls2)
