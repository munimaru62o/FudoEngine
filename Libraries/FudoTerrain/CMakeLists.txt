fudo_add_core_library(FudoTerrain Fudo::Terrain)

# FudoTerrain depends only on FudoCore. It must not depend on a simulation (FudoWater, FudoWind):
# they are joined only in FudoWorld, through interfaces and change events.
target_link_libraries(FudoTerrain PUBLIC Fudo::Core)
