include(FetchContent)
FetchContent_Declare(
    Catch2
    GIT_REPOSITORY https://github.com/catchorg/Catch2.git
    GIT_TAG        v3.7.1
)
FetchContent_MakeAvailable(Catch2)

add_executable(eh_tests
    test_vec3.cpp
    test_bodies.cpp
    test_gravity.cpp
    test_diagnostics.cpp
    test_integrators.cpp
    test_orbits.cpp
    test_parallel.cpp
    test_scenario.cpp
    test_snapshot_io.cpp
    test_async_writer.cpp
)
target_link_libraries(eh_tests PRIVATE eh_core Catch2::Catch2WithMain)

include(Catch)
catch_discover_tests(eh_tests)
