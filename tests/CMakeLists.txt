include(FetchContent)

FetchContent_Declare(Catch2
    GIT_REPOSITORY https://github.com/catchorg/Catch2.git
    GIT_TAG        v3.16.1
    GIT_SHALLOW    TRUE)
FetchContent_MakeAvailable(Catch2)

list(APPEND CMAKE_MODULE_PATH "${catch2_SOURCE_DIR}/extras")
include(Catch)

# All test files under tests/ (one folder per library) are collected automatically,
# except HeaderChecks/, which is built separately below.
fudo_glob_sources(FUDO_TEST_SOURCES .)
list(FILTER FUDO_TEST_SOURCES EXCLUDE REGEX "/HeaderChecks/")
add_executable(FudoTests ${FUDO_TEST_SOURCES})

# Test helpers are included as "Fakes/..."
target_include_directories(FudoTests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")

# The calculations of the simulations are pure functions in their private headers, tested on their own (included as "WaterFlow.h", "WindMath.h", ...)
target_include_directories(FudoTests PRIVATE
    "${PROJECT_SOURCE_DIR}/Libraries/FudoWater/src"
    "${PROJECT_SOURCE_DIR}/Libraries/FudoWind/src")

target_link_libraries(FudoTests PRIVATE
    Fudo::Core
    Fudo::Terrain
    Fudo::Water
    Fudo::Wind
    Fudo::World
    Catch2::Catch2WithMain)

catch_discover_tests(FudoTests DISCOVERY_MODE PRE_TEST)

# Header checks: compiles the header-only templates of the core with exactly the core settings
# (no exceptions, UE-compatible warnings as errors).
# The test executable above uses different settings (exceptions, default warnings),
# and templates are only compiled where they are used,
# so without this a warning in a template could first appear in the UE build.
# Only compiled, never linked or run. Kept out of the core sources, so it is not copied to the UE side.
fudo_glob_sources(FUDO_HEADER_CHECK_SOURCES HeaderChecks)
add_library(FudoHeaderChecks OBJECT ${FUDO_HEADER_CHECK_SOURCES})
target_link_libraries(FudoHeaderChecks PRIVATE Fudo::Core Fudo::Terrain Fudo::Water Fudo::Wind Fudo::World)
fudo_configure_core_target(FudoHeaderChecks)
