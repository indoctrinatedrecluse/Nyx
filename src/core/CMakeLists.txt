# The player core. Deliberately Qt-free: it owns the audio device, the library,
# playback state and the local channel, and must be able to run and be tested
# without a UI toolkit present.
#
# Dependencies: miniaudio (vendored single header, audio device + MP3/FLAC/WAV
# decoding), stb_vorbis (Ogg Vorbis, fetched at configure time), libopus (Ogg
# Opus, fetched at configure time) and TagLib (fetched at configure time,
# metadata tags).

add_executable(nyx_core
    main.cpp
    player.cpp
    dsp.cpp
    channel.cpp
    decoder.cpp
    ogg_opus.cpp
    json.cpp
    store.cpp
    vorbis_bridge.c
    "${NYX_STB_VORBIS_FILE}"
)

target_include_directories(nyx_core PRIVATE
    ${PROJECT_SOURCE_DIR}/src/api
    ${PROJECT_SOURCE_DIR}/third_party/miniaudio
    ${NYX_STB_VORBIS_DIR}
    # TagLib only publishes INSTALL_INTERFACE include dirs; in the build tree we
    # point at its headers (taglib/ and taglib/toolkit/) and the generated
    # taglib_config.h ourselves.
    ${taglib_SOURCE_DIR}/taglib
    ${taglib_SOURCE_DIR}/taglib/toolkit
    ${taglib_BINARY_DIR}
)

target_compile_definitions(nyx_core PRIVATE MA_NO_ENCODING)

target_link_libraries(nyx_core PRIVATE tag opus)

if(WIN32)
    target_compile_definitions(nyx_core PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
    # WASAPI backend uses COM; MP4/AAC decoding uses Media Foundation.
    target_sources(nyx_core PRIVATE mf_decoder.cpp)
    target_link_libraries(nyx_core PRIVATE ole32 mfplat mfreadwrite mfuuid)
    # Embed the Nyx icon in the executable.
    set(NYX_ICON_ICO "${PROJECT_SOURCE_DIR}/assets/icon/nyx.ico")
    configure_file("${PROJECT_SOURCE_DIR}/assets/icon/nyx.rc.in"
                   "${CMAKE_CURRENT_BINARY_DIR}/nyx_core.rc" @ONLY)
    target_sources(nyx_core PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/nyx_core.rc")
endif()

set_target_properties(nyx_core PROPERTIES OUTPUT_NAME "nyx-core")
