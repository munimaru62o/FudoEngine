include(FetchContent)

FetchContent_Declare(Catch2
    GIT_REPOSITORY https://github.com/catchorg/Catch2.git
    GIT_TAG        v3.16.1
    GIT_SHALLOW    TRUE)
FetchContent_MakeAvailable(Catch2)

list(APPEND CMAKE_MODULE_PATH "${catch2_SOURCE_DIR}/extras")
include(Catch)

# All test files under tests/ (one folder per library) are collected automatically
fudo_glob_sources(FUDO_TEST_SOURCES .)
add_executable(FudoTests ${FUDO_TEST_SOURCES})

# Test helpers are included as "Fakes/..."
target_include_directories(FudoTests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")

target_link_libraries(FudoTests PRIVATE
    Fudo::Core
    Catch2::Catch2WithMain)

catch_discover_tests(FudoTests DISCOVERY_MODE PRE_TEST)
