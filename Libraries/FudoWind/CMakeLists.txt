fudo_add_core_library(FudoWind Fudo::Wind)

# FudoWind depends only on FudoCore. It must not depend on FudoTerrain or on another simulation:
# they are joined only in FudoWorld.
target_link_libraries(FudoWind PUBLIC Fudo::Core)
