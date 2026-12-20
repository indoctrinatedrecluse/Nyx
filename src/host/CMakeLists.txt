# The Qt Quick theme host. This is the process a theme runs inside; it must be
# replaceable and crash-tolerant, because the core lives in nyx-core.
#
# The QML in qml/ is the built-in fallback surface, compiled into a QML module
# (Nyx.Host) and loaded by module name. Theme files will never go through this
# module: they are loaded from disk at runtime by the theme loader.

find_package(Qt6 ${NYX_QT_MIN_VERSION} REQUIRED COMPONENTS Core Gui Qml Quick Quick3D ShaderTools Network)

qt_add_executable(nyx_host
    main.cpp
    playerclient.h
    playerclient.cpp
)

qt_add_qml_module(nyx_host
    URI Nyx.Host
    VERSION 1.0
    QML_FILES
        qml/FallbackSurface.qml
)

target_include_directories(nyx_host PRIVATE ${PROJECT_SOURCE_DIR}/src/api)
target_link_libraries(nyx_host PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Qml
    Qt6::Quick
    Qt6::Quick3D
    Qt6::Network
)

set_target_properties(nyx_host PROPERTIES
    OUTPUT_NAME "nyx-host"
    WIN32_EXECUTABLE ON
)
