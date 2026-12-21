# The Qt Quick theme host. This is the process a theme runs inside; it must be
# replaceable and crash-tolerant, because the core lives in nyx-core.
#
# The QML in qml/ is the built-in fallback surface, the fallback dock pieces
# and the curated primitive registry (NyxRect ... NyxList). They are compiled
# into the QML module Nyx.Host and loaded by module name. Theme packs never go
# through this module directly: the theme manager validates a pack, generates
# QML against these primitives and loads the result from disk at runtime.

option(NYX_ENABLE_3D "Enable Qt Quick 3D model3d primitive support (links Qt6::Quick3D)" ON)

set(_nyx_qt_components Core Gui Widgets Qml Quick Network)
if(NYX_ENABLE_3D)
    list(APPEND _nyx_qt_components Quick3D ShaderTools)
endif()
find_package(Qt6 ${NYX_QT_MIN_VERSION} REQUIRED COMPONENTS ${_nyx_qt_components})

qt_add_executable(nyx_host
    main.cpp
    playerclient.h
    playerclient.cpp
    hostsettings.h
    hostsettings.cpp
    shellintegration.h
    shellintegration.cpp
    windowshape.h
    windowshape.cpp
    nyxarchive.h
    nyxarchive.cpp
    themecatalog.h
    themecatalog.cpp
    themebuilder.h
    themebuilder.cpp
    themebuild_util.h
    themebuild_util.cpp
    themebridge.h
    themebridge.cpp
    thememanager.h
    thememanager.cpp
)

# The Nyx icon: embedded as the executable icon on Windows and compiled into
# the host's resources so the window/taskbar icon matches (:/nyx.png).
set(NYX_ICON_DIR "${PROJECT_SOURCE_DIR}/assets/icon")
qt_add_resources(nyx_host "nyxicon"
    PREFIX "/"
    BASE "${NYX_ICON_DIR}"
    FILES "${NYX_ICON_DIR}/nyx.png"
)
if(WIN32)
    set(NYX_ICON_ICO "${NYX_ICON_DIR}/nyx.ico")
    configure_file("${NYX_ICON_DIR}/nyx.rc.in" "${CMAKE_CURRENT_BINARY_DIR}/nyx_host.rc" @ONLY)
    target_sources(nyx_host PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/nyx_host.rc")
endif()

qt_add_qml_module(nyx_host
    URI Nyx.Host
    VERSION 1.0
    QML_FILES
        qml/FallbackSurface.qml
        qml/FallbackSlot.qml
        qml/ThemePicker.qml
        qml/MediaDrawer.qml
        qml/MiniWidget.qml
        qml/NyxRect.qml
        qml/NyxText.qml
        qml/NyxImage.qml
        qml/NyxGroup.qml
        qml/NyxSlider.qml
        qml/NyxRing.qml
        qml/NyxDial.qml
        qml/NyxSpectrum.qml
        qml/NyxList.qml
        qml/NyxPolygon.qml
        qml/NyxGlow.qml
        qml/NyxParticles.qml
        qml/NyxAurora.qml
        qml/NyxWave.qml
        qml/NyxModel3D.qml
        qml/NyxShader.qml
)

target_include_directories(nyx_host PRIVATE ${PROJECT_SOURCE_DIR}/src/api)
target_link_libraries(nyx_host PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Qml
    Qt6::Quick
    Qt6::Network
)
if(NYX_ENABLE_3D)
    target_link_libraries(nyx_host PRIVATE Qt6::Quick3D)
endif()

if(WIN32)
    # Shell integration uses the System Media Transport Controls through
    # C++/WinRT and the taskbar COM interfaces. Prefer WindowsSdkDir from the
    # MSVC environment before falling back to the default Kits glob.
    set(_nyx_cppwinrt_dir "")
    if(DEFINED ENV{WindowsSdkDir} AND DEFINED ENV{WindowsSDKVersion})
        string(REGEX REPLACE "[/\\]+$" "" _nyx_sdk_ver "$ENV{WindowsSDKVersion}")
        set(_nyx_env_cppwinrt "$ENV{WindowsSdkDir}/Include/${_nyx_sdk_ver}/cppwinrt")
        if(EXISTS "${_nyx_env_cppwinrt}")
            set(_nyx_cppwinrt_dir "${_nyx_env_cppwinrt}")
        endif()
    endif()
    if(NOT _nyx_cppwinrt_dir)
        file(GLOB _nyx_cppwinrt_dirs
            "C:/Program Files (x86)/Windows Kits/10/Include/*/cppwinrt"
            "C:/Program Files/Windows Kits/10/Include/*/cppwinrt")
        if(_nyx_cppwinrt_dirs)
            list(SORT _nyx_cppwinrt_dirs)
            list(GET _nyx_cppwinrt_dirs -1 _nyx_cppwinrt_dir)
        endif()
    endif()
    if(_nyx_cppwinrt_dir)
        target_include_directories(nyx_host PRIVATE "${_nyx_cppwinrt_dir}")
    endif()
    target_link_libraries(nyx_host PRIVATE windowsapp ole32 uuid)
endif()

set_target_properties(nyx_host PROPERTIES
    OUTPUT_NAME "nyx-host"
    WIN32_EXECUTABLE ON
)

# Ship the bundled theme packs next to the executable (the default search
# location). Editing a pack under themes/ is picked up the next time the host
# is built or run with --theme.
if(EXISTS "${PROJECT_SOURCE_DIR}/themes")
    add_custom_command(TARGET nyx_host POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
                "${PROJECT_SOURCE_DIR}/themes" "$<TARGET_FILE_DIR:nyx_host>/themes"
        COMMENT "Copying theme packs next to nyx-host"
    )
endif()
