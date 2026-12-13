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
    test_simulation.cpp
    test_cluster.cpp
    test_shipped_scenarios.cpp
    test_allocations.cpp
    test_force_model.cpp
    test_octree.cpp
    test_barnes_hut.cpp
    test_jerk.cpp
    test_hermite.cpp
    test_collisions.cpp
)
target_link_libraries(eh_tests PRIVATE eh_core Catch2::Catch2WithMain)
target_compile_definitions(eh_tests PRIVATE EH_SCENARIOS_DIR="${PROJECT_SOURCE_DIR}/scenarios")

include(Catch)
catch_discover_tests(eh_tests DISCOVERY_MODE PRE_TEST)

# Command-line interface, exercised as a real process.
add_test(NAME cli_version COMMAND event-horizon --version)
set_tests_properties(cli_version PROPERTIES PASS_REGULAR_EXPRESSION "^${PROJECT_VERSION}")

add_test(NAME cli_missing_scenario_fails
         COMMAND event-horizon run ${CMAKE_CURRENT_BINARY_DIR}/does-not-exist.toml)
set_tests_properties(cli_missing_scenario_fails PROPERTIES WILL_FAIL TRUE)

add_test(NAME cli_no_subcommand_fails COMMAND event-horizon)
set_tests_properties(cli_no_subcommand_fails PROPERTIES WILL_FAIL TRUE)

add_test(NAME cli_negative_threads_fails
         COMMAND event-horizon run ${PROJECT_SOURCE_DIR}/scenarios/two-body-circular.toml
                 --threads -1 --out ${CMAKE_CURRENT_BINARY_DIR}/cli_out_bad)
set_tests_properties(cli_negative_threads_fails PROPERTIES WILL_FAIL TRUE)

add_test(NAME cli_run_two_body
         COMMAND event-horizon run ${PROJECT_SOURCE_DIR}/scenarios/two-body-circular.toml
                 --threads 2 --out ${CMAKE_CURRENT_BINARY_DIR}/cli_out)
set_tests_properties(cli_run_two_body PROPERTIES PASS_REGULAR_EXPRESSION "max relative energy drift")

add_test(NAME cli_generate_cluster
         COMMAND event-horizon generate-cluster --bodies 5 --seed 1)
set_tests_properties(cli_generate_cluster PROPERTIES PASS_REGULAR_EXPRESSION "\\[\\[body\\]\\]")
