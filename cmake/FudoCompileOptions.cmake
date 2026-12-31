# Compiler settings for the FudoEngine core libraries.
#
# - Exceptions and RTTI are disabled ONLY on the core targets (FudoCore / FudoTerrain / FudoWater / FudoWind / FudoWorld).
#   Catch2 and the test executables keep them enabled.
# - FUDO_UE_COMPAT=ON adds the UE 5.8 compatible settings on top.

if(MSVC)
    # CMake puts /EHsc and /GR into the global CMAKE_CXX_FLAGS by default, and a
    # target cannot remove them (adding /EHs-c- / /GR- only produces D9025 warnings).
    # Remove them globally and give them back to every target that is NOT a core
    # library, using the FUDO_CORE_LIBRARY target property set below.
    string(REGEX REPLACE "/EH[a-z-]*" "" CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS}")
    string(REGEX REPLACE "/GR-?" "" CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS}")
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS}" CACHE STRING "Flags used by the CXX compiler" FORCE)

    add_compile_options(
        "$<$<NOT:$<BOOL:$<TARGET_PROPERTY:FUDO_CORE_LIBRARY>>>:/EHsc>"
        /utf-8)
endif()

function(fudo_configure_core_target target)
    set_target_properties(${target} PROPERTIES FUDO_CORE_LIBRARY ON)
    target_compile_features(${target} PUBLIC cxx_std_20)

    if(MSVC)
        # Always: no exceptions (no /EHsc, and the STL without exceptions), no RTTI
        target_compile_options(${target} PRIVATE /GR- /W4)
        target_compile_definitions(${target} PRIVATE _HAS_EXCEPTIONS=0)

        if(FUDO_UE_COMPAT)
            target_compile_options(${target} PRIVATE
                /WX
                # Shadowing and undefined identifiers in #if are errors in UE 5.8
                /we4456 /we4458 /we4459
                /we4668
                # Conformance mode
                /permissive- /Zc:__cplusplus /Zc:inline /Zc:preprocessor
                # Editor targets use /fp:precise
                /fp:precise
                # Warnings disabled by UE 5.8 (VCToolChain.cs / CppCompileWarnings.cs)
                /wd4251 /wd4275 /wd4324 /wd4201 /wd4702 /wd4180 /wd4996 /wd4200 /wd4714)
        endif()
    else()
        target_compile_options(${target} PRIVATE
            -fno-exceptions -fno-rtti
            -Wall -Wextra)

        if(FUDO_UE_COMPAT)
            target_compile_options(${target} PRIVATE
                -Werror -Wshadow -Wundef)
        endif()
    endif()
endfunction()
