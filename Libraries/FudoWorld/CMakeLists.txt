fudo_add_core_library(FudoWorld Fudo::World)

# FudoWorld is the only library that depends on the domain modules (FudoTerrain, FudoWater and FudoWind).
# It joins them, so the modules below it never depend on each other.
target_link_libraries(FudoWorld PUBLIC Fudo::Core Fudo::Terrain Fudo::Water Fudo::Wind)
