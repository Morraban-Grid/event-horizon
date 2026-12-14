# The viewer library: scene, camera, frame sources, playback and (later) the software
# renderer. It depends only on eh_core, never on a graphics API, so its tests run on any
# machine (spec 004 R19, N1).
add_library(eh_view STATIC
    frame_source.cpp
    camera.cpp
    scene.cpp
    playback.cpp
)
target_link_libraries(eh_view PUBLIC eh_core)
target_include_directories(eh_view PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_compile_features(eh_view PUBLIC cxx_std_20)
if(MSVC)
    target_compile_options(eh_view PRIVATE /W4)
else()
    target_compile_options(eh_view PRIVATE -Wall -Wextra -Wpedantic)
endif()

# N1, at configure time: neither the core nor this library may link a graphics library.
foreach(tgt eh_core eh_view)
    get_target_property(libs ${tgt} LINK_LIBRARIES)
    if(libs MATCHES "[Gg][Ll][Ff][Ww]|[Oo]pen[Gg][Ll]|imgui|glad|Vulkan|SDL")
        message(FATAL_ERROR "${tgt} must not link a graphics library (spec 004 N1): ${libs}")
    endif()
endforeach()
