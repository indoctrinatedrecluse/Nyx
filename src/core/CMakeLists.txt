# The player core. Deliberately Qt-free: it owns the audio device, the library,
# playback state and the local channel, and must be able to run and be tested
# without a UI toolkit present.

add_executable(nyx_core
    main.cpp
)

target_include_directories(nyx_core PRIVATE ${PROJECT_SOURCE_DIR}/src/api)

set_target_properties(nyx_core PROPERTIES OUTPUT_NAME "nyx-core")

if(WIN32)
    target_compile_definitions(nyx_core PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
endif()
