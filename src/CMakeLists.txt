add_library(eh_core STATIC
    core/bodies.cpp
    physics/gravity.cpp
    physics/integrators.cpp
    physics/diagnostics.cpp
)
target_include_directories(eh_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_features(eh_core PUBLIC cxx_std_20)

if(MSVC)
    target_compile_options(eh_core PRIVATE /W4)
else()
    target_compile_options(eh_core PRIVATE -Wall -Wextra -Wpedantic)
endif()
