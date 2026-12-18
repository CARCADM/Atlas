add_library(AtlasRenderer OBJECT
    source/assets.cpp
    source/core.cpp
    source/light.cpp
    source/renderer.cpp
    source/shader.cpp
    source/storageBuffer.cpp
    source/texture.cpp
)
add_library(Atlas::Renderer ALIAS AtlasRenderer)
target_compile_definitions(AtlasRenderer PRIVATE ATLAS_ENGINE_BUILD)
set_target_properties(AtlasRenderer PROPERTIES CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)

target_include_directories(AtlasRenderer
    PUBLIC header
    PRIVATE "${ATLAS_DEPENDENCIES_DIR}/stb"
)
target_link_libraries(AtlasRenderer
    PUBLIC Atlas::Engine
    PRIVATE glad OpenGL::GL
)

