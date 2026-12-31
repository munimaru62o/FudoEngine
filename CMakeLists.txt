cmake_minimum_required(VERSION 3.25)

project(FudoEngine
    VERSION 0.1.0
    DESCRIPTION "Voxel-grid based real-time simulation engine (UE-independent core)"
    LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(FUDO_UE_COMPAT "Apply UE 5.8 compatible compiler settings to the core targets" OFF)
option(FUDO_BUILD_TESTS "Build the FudoEngine tests" ${PROJECT_IS_TOP_LEVEL})

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(FudoCompileOptions)
include(FudoTargets)

# Libraries (dependencies always point downward: Core <- Terrain / Water / Wind <- World)
add_subdirectory(Libraries/FudoCore)
add_subdirectory(Libraries/FudoTerrain)
add_subdirectory(Libraries/FudoWater)
add_subdirectory(Libraries/FudoWind)
add_subdirectory(Libraries/FudoWorld)

if(FUDO_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
