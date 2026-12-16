# The OpenGL layer of the viewer (spec 004 R14, R19, R20). If anything it needs is missing
# (a C compiler, OpenGL, X11 headers, or the network on the first configure), it prints why
# and defines no targets: the rest of the project builds as usual.
function(eh_viewer_unavailable why)
    message(WARNING "Event Horizon: building without the interactive viewer: ${why}. "
                    "`event-horizon-view screenshot` still works.")
endfunction()

include(CheckLanguage)
check_language(C)
if(NOT CMAKE_C_COMPILER)
    eh_viewer_unavailable("no C compiler (GLFW and glad are C)")
    return()
endif()
enable_language(C)

set(OpenGL_GL_PREFERENCE GLVND)
find_package(OpenGL)
if(NOT OpenGL_FOUND)
    eh_viewer_unavailable("OpenGL development files not found")
    return()
endif()
if(UNIX AND NOT APPLE)
    find_package(X11)
    if(NOT X11_FOUND OR NOT X11_Xrandr_INCLUDE_PATH OR NOT X11_Xinerama_INCLUDE_PATH
       OR NOT X11_Xcursor_INCLUDE_PATH OR NOT X11_Xi_INCLUDE_PATH OR NOT X11_Xshape_INCLUDE_PATH)
        eh_viewer_unavailable("X11 development headers not found (Debian/Ubuntu: xorg-dev)")
        return()
    endif()
endif()

# Downloads a pinned archive without making a network failure fatal.
function(eh_fetch_archive name url sha256 out_var)
    set(file "${CMAKE_BINARY_DIR}/_downloads/${name}.tar.gz")
    set(have "")
    if(EXISTS "${file}")
        file(SHA256 "${file}" have)
    endif()
    if(NOT have STREQUAL sha256)
        file(DOWNLOAD "${url}" "${file}" STATUS status TIMEOUT 60)
        list(GET status 0 code)
        if(NOT code EQUAL 0)
            file(REMOVE "${file}")
            set(${out_var} "" PARENT_SCOPE)
            return()
        endif()
        file(SHA256 "${file}" have)
        if(NOT have STREQUAL sha256)
            message(FATAL_ERROR "${name}: checksum mismatch for ${url} (got ${have}, expected ${sha256})")
        endif()
    endif()
    set(${out_var} "${file}" PARENT_SCOPE)
endfunction()

eh_fetch_archive(glfw https://github.com/glfw/glfw/archive/refs/tags/3.4.tar.gz
    c038d34200234d071fae9345bc455e4a8f2f544ab60150765d7704e08f3dac01 glfw_archive)
eh_fetch_archive(imgui https://github.com/ocornut/imgui/archive/refs/tags/v1.91.5.tar.gz
    2aa2d169c569368439e5d5667e0796d09ca5cc6432965ce082e516937d7db254 imgui_archive)
if(NOT glfw_archive OR NOT imgui_archive)
    eh_viewer_unavailable("GLFW or Dear ImGui could not be downloaded")
    return()
endif()

include(FetchContent)
set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_WAYLAND OFF CACHE BOOL "" FORCE)  # X11, which also covers XWayland and WSLg
FetchContent_Declare(glfw URL "${glfw_archive}" DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_Declare(imgui URL "${imgui_archive}" DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(glfw imgui)  # imgui has no CMakeLists.txt: built below

add_library(eh_thirdparty_gl STATIC
    glad/src/glad.c
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_glfw.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp
)
target_include_directories(eh_thirdparty_gl SYSTEM PUBLIC
    glad/include ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends)
target_link_libraries(eh_thirdparty_gl PUBLIC glfw OpenGL::GL ${CMAKE_DL_LIBS})

add_library(eh_view_gl STATIC gl_renderer.cpp viewer_app.cpp)
target_link_libraries(eh_view_gl PUBLIC eh_view eh_thirdparty_gl)
if(MSVC)
    target_compile_options(eh_view_gl PRIVATE /W4)
else()
    target_compile_options(eh_view_gl PRIVATE -Wall -Wextra -Wpedantic)
endif()
