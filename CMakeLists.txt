cmake_minimum_required(VERSION 3.25)

project(Nyx VERSION 0.1.0 LANGUAGES CXX)

# Windows executables embed the Nyx icon through a .rc resource script.
if(WIN32)
    enable_language(RC)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Pinned to the Qt 6 LTS line (6.12, released September 2026, five-year maintenance).
set(NYX_QT_MIN_VERSION 6.12)

option(NYX_BUILD_HOST "Build the Qt Quick theme host (requires Qt 6.12 LTS)" ON)

include(FetchContent)

# TagLib: audio metadata (ID3, FLAC, Vorbis, MP4, RIFF). Built statically and
# pinned; options are forced before MakeAvailable so it stays a library only.
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(BUILD_BINDINGS OFF CACHE BOOL "" FORCE)
set(BUILD_TESTING OFF CACHE BOOL "" FORCE)
set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(WITH_ZLIB OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
    taglib
    GIT_REPOSITORY https://github.com/taglib/taglib.git
    GIT_TAG v2.3.2
    GIT_SHALLOW TRUE
    EXCLUDE_FROM_ALL
)
FetchContent_MakeAvailable(taglib)

add_subdirectory(src/core)

if(NYX_BUILD_HOST)
    find_package(Qt6 ${NYX_QT_MIN_VERSION} QUIET COMPONENTS Core Gui Qml Quick)
    if(Qt6_FOUND)
        qt_standard_project_setup(REQUIRES ${NYX_QT_MIN_VERSION})
        add_subdirectory(src/host)
    else()
        message(STATUS "Nyx: Qt ${NYX_QT_MIN_VERSION} LTS not found, skipping the theme host. "
                       "Install Qt 6.12 with the MSVC kit and point QTDIR (or CMAKE_PREFIX_PATH) at it.")
    endif()
endif()
