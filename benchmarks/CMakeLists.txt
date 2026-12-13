include(FetchContent)
set(BENCHMARK_ENABLE_TESTING OFF CACHE BOOL "" FORCE)
set(BENCHMARK_ENABLE_GTEST_TESTS OFF CACHE BOOL "" FORCE)
set(BENCHMARK_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
    benchmark
    GIT_REPOSITORY https://github.com/google/benchmark.git
    GIT_TAG        v1.9.1
)
FetchContent_MakeAvailable(benchmark)

add_executable(eh_bench bench_kernels.cpp)
target_link_libraries(eh_bench PRIVATE eh_core benchmark::benchmark_main)

# Prints the strong-scaling table used to check spec 001 acceptance criterion A5.
add_executable(eh_scaling scaling.cpp)
target_link_libraries(eh_scaling PRIVATE eh_core)
