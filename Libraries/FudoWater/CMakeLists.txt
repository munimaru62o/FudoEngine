fudo_add_core_library(FudoWater Fudo::Water)

# FudoWater depends only on FudoCore. It must not depend on FudoTerrain or on another simulation:
# they are joined only in FudoWorld.
target_link_libraries(FudoWater PUBLIC Fudo::Core)
