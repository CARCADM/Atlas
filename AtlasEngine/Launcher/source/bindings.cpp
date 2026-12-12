#include "bindings.hpp"

#include <cmath>
#include <glm/gtc/matrix_transform.hpp>
#include <stdexcept>
#include <string>
#include <utility>

namespace {
// Read plain tables without invoking Lua metamethods across C++ stack frames.
float number(lua_State* lua, int index)
{
    const float value = static_cast<float>(lua_tonumber(lua, index));
    if (lua_type(lua, index) != LUA_TNUMBER || !std::isfinite(value))
        throw std::invalid_argument("Expected a finite number");
    return value;
}

lua_Integer integer(lua_State* lua, int index)
{
    if (!lua_isinteger(lua, index)) throw std::invalid_argument("Expected an integer ID");
    return lua_tointeger(lua, index);
}

std::string text(lua_State* lua, int index)
{
    if (lua_type(lua, index) != LUA_TSTRING) throw std::invalid_argument("Expected a string");
    size_t length = 0;
    const char* value = lua_tolstring(lua, index, &length);
    return std::string(value, length);
}

bool boolean(lua_State* lua)
{
    if (!lua_isboolean(lua, 1)) throw std::invalid_argument("Expected a boolean");
    return lua_toboolean(lua, 1) != 0;
}

Vector vectorAt(lua_State* lua, int index)
{
    if (!lua_istable(lua, index) || lua_rawlen(lua, index) != 3)
        throw std::invalid_argument("Expected a vector {x, y, z}");
    index = lua_absindex(lua, index);
    auto component = [&](int i) {
        lua_rawgeti(lua, index, i);
        const float value = number(lua, -1);
        lua_pop(lua, 1);
        return value;
    };
    return {component(1), component(2), component(3)};
}

void pushVector(lua_State* lua, Vector v)
{
    lua_createtable(lua, 3, 0);
    int index = 1;
    for (float value : {v.x, v.y, v.z}) {
        lua_pushnumber(lua, value);
        lua_rawseti(lua, -2, index++);
    }
}

// All field accesses restore the stack before the next read.
class Options {
public:
    Options(lua_State* lua, int index) : lua_(lua), index_(index)
    {
        if (!lua_istable(lua, index)) throw std::invalid_argument("Expected an options table");
    }

    template<class T>
    T get(const char* key, T fallback, T (*read)(lua_State*, int)) const
    {
        lua_pushstring(lua_, key);
        lua_rawget(lua_, index_);
        if (!lua_isnil(lua_, -1)) fallback = read(lua_, -1);
        lua_pop(lua_, 1);
        return fallback;
    }

    float scalar(const char* key, float fallback) const { return get(key, fallback, number); }
    Vector vec(const char* key, Vector fallback = {}) const { return get(key, fallback, vectorAt); }
    std::string name(const char* key) const { return get(key, {}, text); }

    Transform transform() const
    {
        return {vec("position"), Math::fromEulerDegrees(vec("rotation")), vec("scale", Vector(1))};
    }

private:
    lua_State* lua_;
    int index_;
};

PhysicsObject body(const Options& options)
{
    const auto shape = options.name("shape");
    Collision::Shape collider;
    if (shape == "sphere")
        collider = Collisions::Sphere{options.vec("center"), options.scalar("radius", 0.5f)};
    else if (shape == "capsule")
        collider = Collisions::Capsule{options.vec("start"), options.vec("finish"), options.scalar("radius", 0.5f)};
    else if (shape == "aabb")
        collider = Collisions::AABB{options.vec("min", Vector(-0.5f)), options.vec("max", Vector(0.5f))};
    else if (shape == "obb")
        collider = Collisions::OBB{options.vec("center"), options.vec("halfExtents", Vector(0.5f)), {}};
    else
        throw std::invalid_argument("Expected shape sphere, capsule, aabb or obb");

    PhysicsObject result(Collision(collider), options.scalar("mass", 1), options.scalar("restitution", 0));
    result.transform = options.transform();
    result.velocity = options.vec("velocity");
    return result;
}

int overlaps(lua_State* lua, Bindings&)
{
    const auto a = body({lua, 1});
    const auto b = body({lua, 2});
    lua_pushboolean(lua, a.collider.overlaps(b.collider, a.transform, b.transform));
    return 1;
}

void pushResponse(lua_State* lua, const CollisionResponse& response)
{
    lua_newtable(lua);
    pushVector(lua, response.positionCorrection);
    lua_setfield(lua, -2, "positionCorrection");
    pushVector(lua, response.velocityChange);
    lua_setfield(lua, -2, "velocityChange");
}

int testCollision(lua_State* lua, Bindings&)
{
    const auto a = body({lua, 1});
    const auto b = body({lua, 2});
    const auto hit = lua_rawequal(lua, 1, 2) ? std::nullopt : a.testCollision(b);
    if (!hit) {
        lua_pushnil(lua);
        return 1;
    }
    lua_newtable(lua);
    pushVector(lua, hit->contact.normal);
    lua_setfield(lua, -2, "normal");
    lua_pushnumber(lua, hit->contact.penetrationDepth);
    lua_setfield(lua, -2, "penetrationDepth");
    pushResponse(lua, hit->first);
    lua_setfield(lua, -2, "first");
    pushResponse(lua, hit->second);
    lua_setfield(lua, -2, "second");
    return 1;
}

Renderer primitive(const std::string& kind, const Options& options)
{
    if (kind == "cube") return Renderer::cube(options.scalar("side", 1));
    if (kind == "triangle") return Renderer::triangle(options.scalar("side", 1));
    if (kind == "rectangle") return Renderer::rectangle(options.scalar("width", 1), options.scalar("height", 1));
    if (kind == "prism") {
        const float sides = options.scalar("sides", 3);
        if (sides < 3 || sides > 4096 || std::floor(sides) != sides)
            throw std::invalid_argument("Prism sides must be an integer from 3 to 4096");
        return Renderer::prism(options.scalar("radius", 0.5f), options.scalar("depth", 1),
                               static_cast<unsigned int>(sides));
    }
    throw std::invalid_argument("Expected cube, triangle, rectangle or prism");
}

void setSurface(Renderer& mesh, Bindings& scene, const Options& options)
{
    Material surface;
    const auto shader = options.name("shader");
    if (!shader.empty()) surface.shader = scene.shaders.registerShader(shader);
    const auto texture = options.name("texture");
    if (!texture.empty()) surface.texture2D.image = Texture::load2D(texture);
    const auto wrap = options.name("wrap");
    if (wrap == "repeat")
        surface.texture2D.sampling.wrapU = surface.texture2D.sampling.wrapV = TextureWrap::Repeat;
    else if (!wrap.empty() && wrap != "clamp")
        throw std::invalid_argument("Expected wrap repeat or clamp");
    surface.baseColor = options.vec("color", Vector(1)).toGlm();
    surface.ambientColor = options.vec("ambient", Vector(0.2f)).toGlm();
    surface.diffuseColor = options.vec("diffuse", Vector(1)).toGlm();
    surface.specularColor = options.vec("specular", Vector(0.35f)).toGlm();
    surface.shininess = options.scalar("shininess", 32);
    surface.opacity = options.scalar("opacity", 1);
    mesh.resetMaterial();
    if (!surface.shader.valid()) surface.shader = mesh.material.shader;
    mesh.material = std::move(surface);
}

int create(lua_State* lua, Bindings& scene)
{
    if (!scene.window) throw std::logic_error("Create meshes in Start or Update");
    if (lua_gettop(lua) == 1) lua_newtable(lua);
    const Options options(lua, 2);
    auto mesh = primitive(text(lua, 1), options);
    mesh.transform = options.transform();
    mesh.uvRegion.scale = {options.scalar("repeatU", 1), options.scalar("repeatV", 1)};
    setSurface(mesh, scene, options);
    const auto id = scene.nextMesh++;
    scene.meshes.emplace(id, std::move(mesh));
    lua_pushinteger(lua, id);
    return 1;
}

Renderer& meshAt(lua_State* lua, Bindings& scene)
{
    const auto found = scene.meshes.find(integer(lua, 1));
    if (found == scene.meshes.end()) throw std::invalid_argument("Unknown or destroyed mesh");
    return found->second;
}

int draw(lua_State* lua, Bindings& scene)
{
    auto& mesh = meshAt(lua, scene);
    if (!lua_isnoneornil(lua, 2)) mesh.transform = Options(lua, 2).transform();
    if (!lua_isnoneornil(lua, 3)) mesh.material.baseColor = vectorAt(lua, 3).toGlm();
    if (scene.drawing) {
        if (mesh.renderType() == RenderType::ThreeD && scene.useSceneLights) mesh.draw(scene.lights);
        else mesh.draw();
    }
    return 0;
}

int material(lua_State* lua, Bindings& scene)
{
    setSurface(meshAt(lua, scene), scene, Options(lua, 2));
    return 0;
}

int destroy(lua_State* lua, Bindings& scene)
{
    lua_pushboolean(lua, scene.meshes.erase(integer(lua, 1)) != 0);
    return 1;
}

int camera(lua_State* lua, Bindings& scene)
{
    if (!scene.window) throw std::logic_error("Set the camera in Start or Update");
    const Options options(lua, 1);
    const float fov = options.scalar("fov", 45);
    if (fov <= 0 || fov >= 180) throw std::invalid_argument("Expected 0 < fov < 180");
    scene.camera.transform = options.transform();
    const auto size = scene.window->pixelSize();
    if (size.x > 0 && size.y > 0)
        scene.camera.projection = glm::perspective(glm::radians(fov), Viewport::aspectRatio(size.x, size.y),
                                                  0.1f, 100.0f);
    scene.camera.activate();
    return 0;
}

int addLight(lua_State* lua, Bindings& scene)
{
    const Options options(lua, 1);
    Light light;
    const auto type = options.name("type");
    if (type == "spot") light.type = LightType::Spot;
    else if (type == "point") light.type = LightType::Point;
    else if (type != "directional") throw std::invalid_argument("Expected directional, point or spot");
    light.transform = options.transform();
    light.color = options.vec("color", Vector(1)).toGlm();
    light.intensity = options.scalar("intensity", 1);
    light.range = options.scalar("range", 10);
    light.innerAngleDegrees = options.scalar("inner", 20);
    light.outerAngleDegrees = options.scalar("outer", 30);
    lua_pushinteger(lua, scene.lights.addLight(light));
    scene.useSceneLights = true;
    return 1;
}

KeyCode key(lua_State* lua)
{
    static constexpr const char* names[] = {
        "Unknown", "A", "B", "C", "D", "E",
        "F", "G", "H", "I", "J", "K",
        "L", "M", "N", "O", "P", "Q",
        "R", "S", "T", "U", "V", "W",
        "X", "Y", "Z", "Digit0", "Digit1", "Digit2",
        "Digit3", "Digit4", "Digit5", "Digit6", "Digit7", "Digit8",
        "Digit9", "Escape", "Enter", "Tab", "Space", "Backspace",
        "Delete", "Insert", "Home", "End", "PageUp", "PageDown",
        "Left", "Right", "Up", "Down", "LeftShift", "RightShift",
        "LeftControl", "RightControl", "LeftAlt", "RightAlt", "LeftSuper", "RightSuper",
        "CapsLock", "NumLock", "ScrollLock", "F1", "F2", "F3",
        "F4", "F5", "F6", "F7", "F8", "F9",
        "F10", "F11", "F12", "Minus", "Equals", "LeftBracket",
        "RightBracket", "Backslash", "Semicolon", "Apostrophe", "Grave", "Comma",
        "Period", "Slash", "PrintScreen", "Pause", "Keypad0", "Keypad1",
        "Keypad2", "Keypad3", "Keypad4", "Keypad5", "Keypad6", "Keypad7",
        "Keypad8", "Keypad9", "KeypadEnter", "KeypadPlus", "KeypadMinus", "KeypadMultiply",
        "KeypadDivide", "KeypadDecimal", "MouseLeft", "MouseMiddle", "MouseRight", "MouseBack",
        "MouseForward",
    };
    static_assert(sizeof(names) / sizeof(*names) == static_cast<int>(KeyCode::Count));
    const auto name = text(lua, 1);
    for (int i = 1; i < static_cast<int>(KeyCode::Count); ++i)
        if (name == names[i]) return static_cast<KeyCode>(i);
    throw std::invalid_argument("Unknown key: " + name);
}

Window& current(Bindings& scene)
{
    if (!scene.window) throw std::logic_error("Window unavailable before Start");
    return *scene.window;
}

template<auto query>
int input(lua_State* lua, Bindings& scene)
{
    lua_pushboolean(lua, query(key(lua), current(scene).id()));
    return 1;
}

int mouseDelta(lua_State* lua, Bindings& scene)
{
    const auto delta = Input::GetMouseDelta(current(scene).id());
    lua_pushnumber(lua, delta.x);
    lua_pushnumber(lua, delta.y);
    return 2;
}

// Catch native errors before raising a Lua error, so C++ temporaries unwind normally.
using Operation = int (*)(lua_State*, Bindings&);
template<Operation operation>
int invoke(lua_State* lua)
{
    try {
        return operation(lua, *static_cast<Bindings*>(lua_touserdata(lua, lua_upvalueindex(1))));
    } catch (const std::exception& error) {
        lua_pushstring(lua, error.what());
    }
    return lua_error(lua);
}

int background(lua_State* lua, Bindings& scene)
{
    scene.background = glm::vec4(vectorAt(lua, 1).toGlm(), 1);
    return 0;
}

int ambient(lua_State* lua, Bindings& scene)
{
    scene.lights.ambientColor = vectorAt(lua, 1).toGlm();
    scene.useSceneLights = true;
    return 0;
}

int removeLight(lua_State* lua, Bindings& scene)
{
    lua_pushboolean(lua, scene.lights.removeLight(integer(lua, 1)));
    return 1;
}

int culling(lua_State* lua, Bindings& scene)
{
    current(scene);
    Core::setBackfaceCulling(boolean(lua));
    return 0;
}

int mouseScroll(lua_State* lua, Bindings& scene)
{
    lua_pushinteger(lua, Input::GetMouseScroll(current(scene).id()));
    return 1;
}

int capture(lua_State* lua, Bindings& scene)
{
    current(scene).setRelativeMouseMode(boolean(lua));
    return 0;
}

int closeWindow(lua_State*, Bindings& scene)
{
    current(scene).close();
    return 0;
}

int rotate(lua_State* lua, Bindings&)
{
    pushVector(lua, Math::rotate(vectorAt(lua, 1), Math::fromEulerDegrees(vectorAt(lua, 2))));
    return 1;
}
}

void Bindings::install(lua_State* lua)
{
    const luaL_Reg renderer[] = {
        {"create", invoke<create>}, {"destroy", invoke<destroy>}, {"draw", invoke<draw>},
        {"material", invoke<material>}, {"camera", invoke<::camera>}, {"addLight", invoke<addLight>},
        {"removeLight", invoke<removeLight>}, {"ambient", invoke<ambient>},
        {"background", invoke<::background>}, {"culling", invoke<culling>}, {"rotate", invoke<rotate>},
        {nullptr, nullptr}
    };
    const luaL_Reg controls[] = {
        {"GetDown", invoke<input<Input::GetDown>>}, {"GetUp", invoke<input<Input::GetUp>>},
        {"GetPressed", invoke<input<Input::GetPressed>>}, {"GetMouseDelta", invoke<mouseDelta>},
        {"GetMouseScroll", invoke<mouseScroll>}, {"capture", invoke<capture>},
        {"close", invoke<closeWindow>}, {nullptr, nullptr}
    };
    const luaL_Reg physics[] = {
        {"overlaps", invoke<overlaps>}, {"testCollision", invoke<testCollision>}, {nullptr, nullptr}
    };
    auto installTable = [&](const char* name, const luaL_Reg* methods) {
        lua_newtable(lua);
        lua_pushlightuserdata(lua, this);
        luaL_setfuncs(lua, methods, 1);
        lua_setglobal(lua, name);
    };
    installTable("Renderer", renderer);
    installTable("Input", controls);
    installTable("Physics", physics);
}
