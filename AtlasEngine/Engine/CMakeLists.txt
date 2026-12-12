add_library(AtlasEngineRuntime OBJECT
    source/event.cpp
    source/transform.cpp
    source/util.cpp
    source/window.cpp
)
add_library(Atlas::Engine ALIAS AtlasEngineRuntime)
target_compile_definitions(AtlasEngineRuntime PRIVATE ATLAS_ENGINE_BUILD)
set_target_properties(AtlasEngineRuntime PROPERTIES CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)

# Share the public math data types independently of the engine runtime.
add_library(AtlasMathTypes INTERFACE)
add_library(Atlas::MathTypes ALIAS AtlasMathTypes)
target_include_directories(AtlasMathTypes INTERFACE header "${PROJECT_SOURCE_DIR}/include")
target_link_libraries(AtlasMathTypes INTERFACE glm::glm)

target_link_libraries(AtlasEngineRuntime
    PUBLIC Atlas::MathTypes
    PRIVATE SDL3::SDL3-static glad
)
