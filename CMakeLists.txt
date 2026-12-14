cmake_minimum_required(VERSION 3.24)
project(event_horizon VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(EH_BUILD_TESTS "Build tests" ON)
option(EH_BUILD_BENCHMARKS "Build benchmarks" OFF)
option(EH_BUILD_VIEWER "Build the interactive viewer (needs GLFW; the eh_view library always builds)" ON)
option(EH_ENABLE_OPENMP "Parallelize with OpenMP when available" ON)

add_subdirectory(src)

if(EH_BUILD_BENCHMARKS)
    add_subdirectory(benchmarks)
endif()

if(EH_BUILD_TESTS)
    include(CTest)
    add_subdirectory(tests)
endif()
