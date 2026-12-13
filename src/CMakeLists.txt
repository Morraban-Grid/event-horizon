include(FetchContent)
FetchContent_Declare(
    tomlplusplus
    GIT_REPOSITORY https://github.com/marzer/tomlplusplus.git
    GIT_TAG        v3.4.0
)
FetchContent_MakeAvailable(tomlplusplus)

find_package(Threads REQUIRED)

add_library(eh_core STATIC
    core/bodies.cpp
    core/parallel.cpp
    physics/gravity.cpp
    physics/integrators.cpp
    physics/diagnostics.cpp
    io/scenario.cpp
    io/csv_writer.cpp
    io/binary_snapshot.cpp
    io/async_writer.cpp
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
