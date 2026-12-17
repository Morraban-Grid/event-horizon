# The viewer library: scene, camera, frame sources, playback and the software renderer.
# It depends only on eh_core, never on a graphics API, so its tests run on any machine
# (spec 004 R19, N1).
include(FetchContent)
# stb_image_write (PNG encoder; also stb_image for the tests), public domain / MIT.
# Pinned to a commit (ADR 0006): the repository has no release tags.
FetchContent_Declare(
    stb
    GIT_REPOSITORY https://github.com/nothings/stb.git
    GIT_TAG        21866938dc8288aec83f31bb02e655a0d3847cd7
)
FetchContent_MakeAvailable(stb)  # no CMakeLists.txt in stb: it is only downloaded

add_library(eh_view STATIC
    frame_source.cpp
    camera.cpp
    scene.cpp
    playback.cpp
    trails.cpp
    soft_renderer.cpp
    png.cpp
    screenshot.cpp
    diagnostics_log.cpp
    session.cpp
    live_source.cpp
)
target_link_libraries(eh_view PUBLIC eh_core)
target_include_directories(eh_view PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_include_directories(eh_view SYSTEM PRIVATE ${stb_SOURCE_DIR})
target_compile_features(eh_view PUBLIC cxx_std_20)
# The software renderer must give the same bytes on every machine (spec 004 R15): no
# fused multiply-add contraction.
if(MSVC)
    target_compile_options(eh_view PRIVATE /W4 /fp:precise)
else()
    target_compile_options(eh_view PRIVATE -Wall -Wextra -Wpedantic -ffp-contract=off)
endif()
set(EH_STB_DIR ${stb_SOURCE_DIR} CACHE INTERNAL "stb include directory")

# N1, at configure time: neither the core nor this library may link a graphics library.
foreach(tgt eh_core eh_view)
    get_target_property(libs ${tgt} LINK_LIBRARIES)
    if(libs MATCHES "[Gg][Ll][Ff][Ww]|[Oo]pen[Gg][Ll]|imgui|glad|Vulkan|SDL")
        message(FATAL_ERROR "${tgt} must not link a graphics library (spec 004 N1): ${libs}")
    endif()
endforeach()

if(EH_BUILD_VIEWER)
    add_subdirectory(gl)
endif()
