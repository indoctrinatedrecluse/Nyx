cmake_minimum_required(VERSION 3.25)

project(Nyx VERSION 0.3.0 LANGUAGES C CXX)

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

# Opus: Ogg Opus decoding. Built statically and pinned; only the decoder
# library is needed (the Ogg container is parsed by nyx-core itself).
set(OPUS_BUILD_SHARED_LIBRARY OFF CACHE BOOL "" FORCE)
set(OPUS_BUILD_TESTING OFF CACHE BOOL "" FORCE)
set(OPUS_BUILD_PROGRAMS OFF CACHE BOOL "" FORCE)
set(OPUS_BUILD_FRAMEWORK OFF CACHE BOOL "" FORCE)
set(OPUS_INSTALL_PKG_CONFIG_MODULE OFF CACHE BOOL "" FORCE)
set(OPUS_INSTALL_CMAKE_CONFIG_MODULE OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
    opus
    GIT_REPOSITORY https://github.com/xiph/opus.git
    GIT_TAG v1.5.2
    GIT_SHALLOW TRUE
    EXCLUDE_FROM_ALL
)
FetchContent_MakeAvailable(opus)

# stb_vorbis: Ogg Vorbis decoding. A single pinned C file, fetched once into
# the build tree and verified against its SHA-256.
set(NYX_STB_VORBIS_SHA256 "97a8febc738e6a29fafc8d8bc557c7f17ad3db7ba6544485f59395cc6008b764")
set(NYX_STB_VORBIS_DIR "${CMAKE_BINARY_DIR}/_deps/stb_vorbis")
set(NYX_STB_VORBIS_FILE "${NYX_STB_VORBIS_DIR}/stb_vorbis.c")
if(NOT EXISTS "${NYX_STB_VORBIS_FILE}")
    file(MAKE_DIRECTORY "${NYX_STB_VORBIS_DIR}")
    file(DOWNLOAD
        "https://raw.githubusercontent.com/nothings/stb/21866938dc8288aec83f31bb02e655a0d3847cd7/stb_vorbis.c"
        "${NYX_STB_VORBIS_FILE}"
        TLS_VERIFY ON
        STATUS NYX_STB_STATUS)
    list(GET NYX_STB_STATUS 0 NYX_STB_CODE)
    if(NOT NYX_STB_CODE EQUAL 0)
        message(FATAL_ERROR "Nyx: could not download stb_vorbis.c (${NYX_STB_STATUS})")
    endif()
endif()
file(SHA256 "${NYX_STB_VORBIS_FILE}" NYX_STB_ACTUAL_SHA256)
if(NOT NYX_STB_ACTUAL_SHA256 STREQUAL NYX_STB_VORBIS_SHA256)
    message(FATAL_ERROR "Nyx: stb_vorbis.c checksum mismatch (${NYX_STB_ACTUAL_SHA256})")
endif()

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
