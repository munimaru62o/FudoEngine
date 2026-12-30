fudo_add_core_library(FudoSim Fudo::Sim)

# FudoSim depends only on FudoCore. It must not depend on FudoTerrain or on another simulation:
# they are joined only in FudoWorld.
target_link_libraries(FudoSim PUBLIC Fudo::Core)
