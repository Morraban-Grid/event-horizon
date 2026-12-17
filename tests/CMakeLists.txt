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
    test_driver.cpp
    test_black_holes.cpp
    test_view.cpp
    test_view_render.cpp
    test_view_session.cpp
    test_view_live.cpp
    test_pn_input.cpp
    test_post_newtonian.cpp
    test_pn_integrator.cpp
)
target_link_libraries(eh_tests PRIVATE eh_core eh_view Catch2::Catch2WithMain)
target_include_directories(eh_tests SYSTEM PRIVATE ${EH_STB_DIR})
target_compile_definitions(eh_tests PRIVATE EH_SCENARIOS_DIR="${PROJECT_SOURCE_DIR}/scenarios"
                                          EH_TEST_DATA_DIR="${PROJECT_SOURCE_DIR}/tests/data")

include(Catch)
catch_discover_tests(eh_tests TEST_SPEC "~[perf]" DISCOVERY_MODE PRE_TEST)
# Tests that measure wall-clock time are meaningless while other tests share the cores.
catch_discover_tests(eh_tests TEST_SPEC "[perf]" DISCOVERY_MODE PRE_TEST PROPERTIES RUN_SERIAL TRUE)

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

add_test(NAME cli_hermite_with_barnes_hut_fails
         COMMAND event-horizon run ${PROJECT_SOURCE_DIR}/tests/data/hermite-barnes-hut.toml
                 --out ${CMAKE_CURRENT_BINARY_DIR}/cli_out_invalid)
set_tests_properties(cli_hermite_with_barnes_hut_fails PROPERTIES WILL_FAIL TRUE)
# With PASS_REGULAR_EXPRESSION the exit status is ignored, so this one checks the message
# (stderr is captured too) and the previous one checks that the run fails.
add_test(NAME cli_hermite_with_barnes_hut_message
         COMMAND event-horizon run ${PROJECT_SOURCE_DIR}/tests/data/hermite-barnes-hut.toml
                 --out ${CMAKE_CURRENT_BINARY_DIR}/cli_out_invalid)
set_tests_properties(cli_hermite_with_barnes_hut_message PROPERTIES
                     PASS_REGULAR_EXPRESSION "error: .*hermite4.*barnes_hut")

add_test(NAME cli_zero_diagnostics_interval_fails
         COMMAND event-horizon run ${PROJECT_SOURCE_DIR}/scenarios/two-body-circular.toml
                 --diagnostics-interval 0 --out ${CMAKE_CURRENT_BINARY_DIR}/cli_out_bad)
set_tests_properties(cli_zero_diagnostics_interval_fails PROPERTIES WILL_FAIL TRUE)

add_test(NAME cli_diagnostics_interval_override
         COMMAND event-horizon run ${PROJECT_SOURCE_DIR}/scenarios/two-body-circular.toml
                 --diagnostics-interval 50 --out ${CMAKE_CURRENT_BINARY_DIR}/cli_out_diag)
set_tests_properties(cli_diagnostics_interval_override PROPERTIES PASS_REGULAR_EXPRESSION "max relative energy drift")

# Spec 004 N1/A17: no graphics includes in the core or the viewer library.
add_test(NAME headless_core_has_no_graphics_dependency
         COMMAND ${CMAKE_COMMAND} -DSOURCE_DIR=${PROJECT_SOURCE_DIR}/src
                 -P ${PROJECT_SOURCE_DIR}/tools/check_headless_core.cmake)

# Spec 004 A10: the screenshot command, exercised as a real process.
add_test(NAME cli_view_screenshot
         COMMAND event-horizon-view screenshot ${PROJECT_SOURCE_DIR}/tests/data/v2_snapshot.ehs
                 --size 320x180 -o ${CMAKE_CURRENT_BINARY_DIR}/cli_shot.png)
set_tests_properties(cli_view_screenshot PROPERTIES PASS_REGULAR_EXPRESSION "wrote .*320x180")
function(eh_view_cli_error name message)
    add_test(NAME cli_view_screenshot_${name}
             COMMAND event-horizon-view screenshot ${PROJECT_SOURCE_DIR}/tests/data/v2_snapshot.ehs
                     ${ARGN} -o ${CMAKE_CURRENT_BINARY_DIR}/cli_shot_bad.png)
    set_tests_properties(cli_view_screenshot_${name} PROPERTIES PASS_REGULAR_EXPRESSION "error: [^\n]*${message}")
endfunction()
eh_view_cli_error(frame_out_of_range "--frame 9999 is out of range" --frame 9999)
eh_view_cli_error(bad_size "--size 'banana'" --size banana)
eh_view_cli_error(huge_size "--size '99999x10'" --size 99999x10)
eh_view_cli_error(bad_target "--target 'moon'" --target moon)
eh_view_cli_error(frame_and_time "--frame and --time" --frame 1 --time 0.5)
eh_view_cli_error(bad_zoom "--zoom must be positive" --zoom 0)
add_test(NAME cli_view_screenshot_missing_file
         COMMAND event-horizon-view screenshot ${CMAKE_CURRENT_BINARY_DIR}/does-not-exist.ehs)
set_tests_properties(cli_view_screenshot_missing_file PROPERTIES WILL_FAIL TRUE)

# Spec 004 A11: needs the OpenGL layer to be built; skips itself without a GL context.
if(TARGET eh_view_gl)
    add_executable(eh_view_gl_tests test_view_gl.cpp)
    target_link_libraries(eh_view_gl_tests PRIVATE eh_view_gl Catch2::Catch2WithMain)
    target_compile_definitions(eh_view_gl_tests PRIVATE EH_SCENARIOS_DIR="${PROJECT_SOURCE_DIR}/scenarios")
    catch_discover_tests(eh_view_gl_tests DISCOVERY_MODE PRE_TEST PROPERTIES SKIP_RETURN_CODE 4)
endif()

# Spec 004 R18: without a display (or without the OpenGL layer) `replay` fails and points
# to `screenshot`. On Windows and macOS a display cannot be taken away this way.
if(NOT TARGET eh_view_gl OR (UNIX AND NOT APPLE))
    add_test(NAME cli_view_replay_without_display
             COMMAND ${CMAKE_COMMAND} -E env --unset=DISPLAY --unset=WAYLAND_DISPLAY
                     $<TARGET_FILE:event-horizon-view> replay ${PROJECT_SOURCE_DIR}/tests/data/v2_snapshot.ehs)
    set_tests_properties(cli_view_replay_without_display PROPERTIES
                         PASS_REGULAR_EXPRESSION "error: .*event-horizon-view screenshot")
endif()

# Spec 004 R18: `run` without a display fails the same way, before writing anything.
if(NOT TARGET eh_view_gl OR (UNIX AND NOT APPLE))
    add_test(NAME cli_view_run_without_display
             COMMAND ${CMAKE_COMMAND} -E env --unset=DISPLAY --unset=WAYLAND_DISPLAY
                     $<TARGET_FILE:event-horizon-view> run ${PROJECT_SOURCE_DIR}/scenarios/two-body-circular.toml
                     --out ${CMAKE_CURRENT_BINARY_DIR}/cli_out_no_display)
    set_tests_properties(cli_view_run_without_display PROPERTIES
                         PASS_REGULAR_EXPRESSION "error: .*(event-horizon-view screenshot)")
endif()
