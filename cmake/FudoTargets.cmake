# Target helpers for the FudoEngine core libraries.
#
# Source files are collected with GLOB_RECURSE CONFIGURE_DEPENDS instead of being listed.
# On the UE side, sync_deps.py copies whole folders and UBT compiles every .cpp in them,
# so the CMake build must compile exactly the same set of files (no "forgot to list it"
# file that only UE compiles). CONFIGURE_DEPENDS re-runs CMake when files are added or
# removed (supported by the Ninja and Visual Studio generators used here).

# Collects the source and header files under the given folders (relative to the current
# source directory) into <out_var>.
function(fudo_glob_sources out_var)
    set(patterns "")
    foreach(dir IN LISTS ARGN)
        get_filename_component(base "${CMAKE_CURRENT_SOURCE_DIR}/${dir}" ABSOLUTE)   # normalizes "."
        list(APPEND patterns "${base}/*.cpp" "${base}/*.h")
    endforeach()
    file(GLOB_RECURSE files CONFIGURE_DEPENDS ${patterns})
    set(${out_var} ${files} PARENT_SCOPE)
endfunction()

# Creates a core library from <lib>/include and <lib>/src.
#   fudo_add_core_library(FudoCore Fudo::Core)
# - include/ is the public include directory, src/ stays private (implementation and internal headers).
#   Internal headers are included by their path from src/ (e.g. "lower/LowerWater.h").
#   UE compiles all libraries as one module, with the src/ of each on its include path, so their names must be unique in the whole core
# - The core compiler settings (fudo_configure_core_target) are always applied
# - Link other core libraries with target_link_libraries(<target> PUBLIC Fudo::Core) afterwards
function(fudo_add_core_library target alias)
    fudo_glob_sources(sources include src)
    add_library(${target} STATIC ${sources})
    add_library(${alias} ALIAS ${target})

    target_include_directories(${target} PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/include")
    target_include_directories(${target} PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src")

    fudo_configure_core_target(${target})
endfunction()
