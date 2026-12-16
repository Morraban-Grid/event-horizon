include(FetchContent)
FetchContent_Declare(
    tomlplusplus
    GIT_REPOSITORY https://github.com/marzer/tomlplusplus.git
    GIT_TAG        v3.4.0
)
FetchContent_Declare(
    CLI11
    GIT_REPOSITORY https://github.com/CLIUtils/CLI11.git
    GIT_TAG        v2.4.2
)
FetchContent_MakeAvailable(tomlplusplus CLI11)

find_package(Threads REQUIRED)

add_library(eh_core STATIC
    core/bodies.cpp
    core/parallel.cpp
    physics/gravity.cpp
    physics/integrators.cpp
    physics/diagnostics.cpp
    physics/barnes_hut.cpp
    physics/hermite.cpp
    physics/collisions.cpp
    physics/post_newtonian.cpp
    spatial/octree.cpp
    io/scenario.cpp
    io/csv_writer.cpp
    io/binary_snapshot.cpp
    io/async_writer.cpp
    io/cluster.cpp
    sim/simulation.cpp
)
target_link_libraries(eh_core
    PUBLIC  Threads::Threads
    PRIVATE tomlplusplus::tomlplusplus)
target_include_directories(eh_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_features(eh_core PUBLIC cxx_std_20)

if(MSVC)
    target_compile_options(eh_core PRIVATE /W4)
else()
    target_compile_options(eh_core PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(event-horizon app/main.cpp)
target_link_libraries(event-horizon PRIVATE eh_core CLI11::CLI11)
target_compile_definitions(event-horizon PRIVATE EH_VERSION="${PROJECT_VERSION}")

if(EH_ENABLE_OPENMP)
    find_package(OpenMP COMPONENTS CXX)
    if(OpenMP_CXX_FOUND)
        target_link_libraries(eh_core PUBLIC OpenMP::OpenMP_CXX)
        message(STATUS "Event Horizon: OpenMP enabled")
    else()
        message(STATUS "Event Horizon: OpenMP not found, using the serial fallback")
    endif()
else()
    message(STATUS "Event Horizon: OpenMP disabled by option")
endif()

add_subdirectory(view)

add_executable(event-horizon-view app/view_main.cpp)
target_link_libraries(event-horizon-view PRIVATE eh_view CLI11::CLI11)
target_compile_definitions(event-horizon-view PRIVATE EH_VERSION="${PROJECT_VERSION}")
if(TARGET eh_view_gl)
    target_link_libraries(event-horizon-view PRIVATE eh_view_gl)
    target_compile_definitions(event-horizon-view PRIVATE EH_VIEW_HAS_GL)
endif()
