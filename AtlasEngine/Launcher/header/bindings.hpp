#pragma once

#include "AtlasLib.hpp"

#include <lua.hpp>
#include <unordered_map>

/** @brief Own one script scene. Keep the window alive until after this and the Lua state are released. */
struct Bindings {
    Window* window = nullptr;
    bool drawing = false;
    bool useSceneLights = false;
    glm::vec4 background{0.55f, 0.72f, 0.88f, 1.0f};
    Viewer camera;
    SceneLighting lights;
    ShaderCompiler shaders;
    std::unordered_map<lua_Integer, Renderer> meshes;
    lua_Integer nextMesh = 1;

    /** @brief Install globals before loading Main. The state borrows this scene until lua_close. */
    void install(lua_State* state);
};
