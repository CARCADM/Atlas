add_library(AtlasPhysics OBJECT
    source/Collisions.cpp
    source/PhysicsObject.cpp
    source/PhysicsWorld.cpp
)
add_library(Atlas::Physics ALIAS AtlasPhysics)
target_compile_definitions(AtlasPhysics PRIVATE ATLAS_ENGINE_BUILD)
set_target_properties(AtlasPhysics PROPERTIES CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)

target_include_directories(AtlasPhysics PUBLIC header)
target_link_libraries(AtlasPhysics PUBLIC Atlas::MathTypes PRIVATE Jolt)
