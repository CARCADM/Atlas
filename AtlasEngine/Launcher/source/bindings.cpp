#include "bindings.hpp"

#include "bindingValues.hpp"

#include <cmath>
#include <glm/gtc/matrix_transform.hpp>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {
using namespace LuaBinding;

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

void pushContact(lua_State* lua, const CollisionContact& hit)
{
    lua_newtable(lua);
    pushVector(lua, hit.normal);
    lua_setfield(lua, -2, "normal");
    lua_pushnumber(lua, hit.penetrationDepth);
    lua_setfield(lua, -2, "penetrationDepth");
}

int contact(lua_State* lua, Bindings&)
{
    const auto a = body({lua, 1});
    const auto b = body({lua, 2});
    const auto hit = a.collider.contact(b.collider, a.transform, b.transform);
    if (hit) pushContact(lua, *hit);
    else lua_pushnil(lua);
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
    pushContact(lua, hit->contact);
    pushResponse(lua, hit->first);
    lua_setfield(lua, -2, "first");
    pushResponse(lua, hit->second);
    lua_setfield(lua, -2, "second");
    return 1;
}

template<class T>
std::vector<T> readArray(lua_State* lua, int index, T (*read)(lua_State*, int))
{
    if (!lua_istable(lua, index)) throw std::invalid_argument("Expected a mesh array");
    index = lua_absindex(lua, index);
    const auto count = lua_rawlen(lua, index);
    std::vector<T> result;
    result.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        lua_rawgeti(lua, index, static_cast<lua_Integer>(i + 1));
        result.push_back(read(lua, -1));
        lua_pop(lua, 1);
    }
    return result;
}

std::vector<glm::vec3> positions(lua_State* lua, int index)
{
    return readArray<glm::vec3>(lua, index, [](lua_State* state, int i) {
        return vectorAt(state, i).toGlm();
    });
}

std::vector<unsigned int> indices(lua_State* lua, int index)
{
    return readArray<unsigned int>(lua, index, [](lua_State* state, int i) {
        const auto value = integer(state, i);
        if (value < 1 || value > std::numeric_limits<unsigned int>::max())
            throw std::invalid_argument("Mesh indices start at 1");
        return static_cast<unsigned int>(value - 1);
    });
}

std::vector<Vector2> texCoords(lua_State* lua, int index)
{
    return readArray(lua, index, vector2At);
}

Renderer geometry(const std::string& kind, const Options& options)
{
    if (kind == "mesh") {
        const auto type = options.name("renderType", "3D");
        if (type != "2D" && type != "3D") throw std::invalid_argument("Expected renderType 2D or 3D");
        return Renderer(options.get("points", {}, positions), options.get("indices", {}, indices),
                        options.get("normals", {}, positions),
                        type == "2D" ? RenderType::TwoD : RenderType::ThreeD,
                        options.get("texCoords", {}, texCoords));
    }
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
    throw std::invalid_argument("Expected cube, triangle, rectangle, prism or mesh");
}

TextureWrap wrap(const std::string& name)
{
    if (name == "repeat") return TextureWrap::Repeat;
    if (name == "mirror") return TextureWrap::MirroredRepeat;
    if (name == "clamp") return TextureWrap::ClampToEdge;
    throw std::invalid_argument("Expected wrap clamp, repeat or mirror");
}

TextureFilter filter(const std::string& name)
{
    if (name == "nearest") return TextureFilter::Nearest;
    if (name == "linear") return TextureFilter::Linear;
    throw std::invalid_argument("Expected nearest or linear texture filtering");
}

TextureSampling sampling(const Options& options, TextureSampling result)
{
    if (options.has("wrap"))
        result.wrapU = result.wrapV = result.wrapW = wrap(options.name("wrap"));
    if (options.has("wrapU")) result.wrapU = wrap(options.name("wrapU"));
    if (options.has("wrapV")) result.wrapV = wrap(options.name("wrapV"));
    if (options.has("wrapW")) result.wrapW = wrap(options.name("wrapW"));
    if (options.has("minFilter")) result.minFilter = filter(options.name("minFilter"));
    if (options.has("magFilter")) result.magFilter = filter(options.name("magFilter"));
    if (options.has("mipmap")) {
        const auto mipmap = options.name("mipmap");
        if (mipmap == "disabled") result.mipmap = MipmapFilter::Disabled;
        else if (mipmap == "nearest") result.mipmap = MipmapFilter::Nearest;
        else if (mipmap == "linear") result.mipmap = MipmapFilter::Linear;
        else throw std::invalid_argument("Expected mipmap linear, nearest or disabled");
    }
    return result;
}

Texture cubemap(lua_State* lua, int index)
{
    if (lua_isboolean(lua, index) && !lua_toboolean(lua, index)) return {};
    const Options faces(lua, index);
    return Texture::loadCubemap({faces.name("positiveX"), faces.name("negativeX"),
                                 faces.name("positiveY"), faces.name("negativeY"),
                                 faces.name("positiveZ"), faces.name("negativeZ")});
}

void setSurface(Renderer& mesh, Bindings& scene, const Options& options, Material surface = {})
{
    if (options.has("shader")) {
        const auto shader = options.name("shader");
        surface.shader = shader.empty() ? Shader{} : scene.shaders.registerShader(shader);
    }
    if (options.has("texture")) {
        const auto texture = options.name("texture");
        surface.texture2D.image = texture.empty() ? Texture{} : Texture::load2D(texture);
    }
    surface.cubemap.image = options.get("cubemap", surface.cubemap.image, cubemap);
    surface.texture2D.sampling = sampling(options, surface.texture2D.sampling);
    surface.cubemap.sampling = sampling(options, surface.cubemap.sampling);
    if (options.has("color")) surface.baseColor = options.vec("color").toGlm();
    if (options.has("ambient")) surface.ambientColor = options.vec("ambient").toGlm();
    if (options.has("diffuse")) surface.diffuseColor = options.vec("diffuse").toGlm();
    if (options.has("specular")) surface.specularColor = options.vec("specular").toGlm();
    surface.shininess = options.scalar("shininess", surface.shininess);
    surface.opacity = options.scalar("opacity", surface.opacity);
    surface.castShadows = options.flag("castShadows", surface.castShadows);
    surface.receiveShadows = options.flag("receiveShadows", surface.receiveShadows);
    if (!surface.shader.valid())
        surface.shader = mesh.renderType() == RenderType::TwoD ? ShaderCompiler::builtin2D()
                                                              : ShaderCompiler::builtin3D();
    mesh.material = std::move(surface);
}

int create(lua_State* lua, Bindings& scene)
{
    if (!scene.window) throw std::logic_error("Create meshes in Start or Update");
    if (lua_gettop(lua) == 1) lua_newtable(lua);
    const Options options(lua, 2);
    auto mesh = geometry(text(lua, 1), options);
    mesh.transform = options.transform();
    mesh.uvRegion.scale = {options.scalar("repeatU", 1), options.scalar("repeatV", 1)};
    setSurface(mesh, scene, options);
    const auto id = scene.nextMesh++;
    scene.meshes.emplace(id, std::move(mesh));
    lua_pushinteger(lua, id);
    return 1;
}

Renderer& meshAt(Bindings& scene, lua_Integer id)
{
    const auto found = scene.meshes.find(id);
    if (found == scene.meshes.end()) throw std::invalid_argument("Unknown or destroyed mesh");
    return found->second;
}

Renderer& meshAt(lua_State* lua, Bindings& scene)
{
    return meshAt(scene, integer(lua, 1));
}

int shadowResolution(const Options& options, int fallback)
{
    const auto resolution = options.get<lua_Integer>("resolution", fallback, integer);
    if (resolution <= 0 || resolution > std::numeric_limits<int>::max())
        throw std::invalid_argument("Shadow resolution must be a positive integer in range");
    return static_cast<int>(resolution);
}

int setShadowBounds(lua_State* lua, Bindings& scene)
{
    const Options options(lua, 1);
    const auto minimum = options.vec("minimum", scene.lights.shadowBounds.minimum);
    const auto maximum = options.vec("maximum", scene.lights.shadowBounds.maximum);
    if (maximum.x <= minimum.x || maximum.y <= minimum.y || maximum.z <= minimum.z)
        throw std::invalid_argument("Shadow bounds must have positive extents");
    const int resolution = shadowResolution(options, scene.lights.shadowResolution);
    scene.lights.shadowBounds = {minimum, maximum};
    scene.lights.shadowResolution = resolution;
    return 0;
}

std::vector<const Renderer*> shadowCasters(lua_State* lua, Bindings& scene, int index)
{
    const auto ids = readArray(lua, index, integer);
    std::vector<const Renderer*> casters;
    casters.reserve(ids.size());
    for (const auto id : ids) casters.push_back(&meshAt(scene, id));
    return casters;
}

int prepareShadows(lua_State* lua, Bindings& scene)
{
    if (!scene.updating) throw std::logic_error("Prepare shadows in Update");
    scene.shadowsPrepared = false;
    scene.shadows.prepare(scene.lights, shadowCasters(lua, scene, 1));
    scene.shadowsPrepared = true;
    return 0;
}

int prepareDirectionalShadow(lua_State* lua, Bindings& scene)
{
    if (!scene.updating) throw std::logic_error("Prepare directional shadows in Update");
    scene.shadowsPrepared = false;
    const auto light = integer(lua, 1);
    const Options options(lua, 2);
    if (!options.has("minimum") || !options.has("maximum"))
        throw std::invalid_argument("Provide minimum and maximum directional shadow bounds");
    const int resolution = shadowResolution(options, 1024);
    const auto casters = shadowCasters(lua, scene, 3);
    scene.shadows.prepare(scene.lights, static_cast<SceneLighting::LightId>(light),
                          {options.vec("minimum"), options.vec("maximum")}, casters,
                          resolution);
    scene.shadowsPrepared = true;
    return 0;
}

int draw(lua_State* lua, Bindings& scene)
{
    auto& mesh = meshAt(lua, scene);
    if (!lua_isnoneornil(lua, 2)) mesh.transform = Options(lua, 2).transform();
    if (!lua_isnoneornil(lua, 3)) mesh.material.baseColor = vectorAt(lua, 3).toGlm();
    if (scene.drawing) {
        if (mesh.renderType() == RenderType::ThreeD && scene.useSceneLights) {
            if (scene.shadowsPrepared) mesh.draw(scene.lights, scene.shadows);
            else mesh.draw(scene.lights);
        } else mesh.draw();
    }
    return 0;
}

int registerRenderable(lua_State* lua, Bindings& scene)
{
    lua_pushboolean(lua, Renderer::RegisterRenderable(meshAt(lua, scene)));
    return 1;
}

int removeRenderable(lua_State* lua, Bindings& scene)
{
    lua_pushboolean(lua, Renderer::RemoveRenderable(meshAt(lua, scene)));
    return 1;
}

int purgeDrawBuffer(lua_State*, Bindings&)
{
    Renderer::PurgeDrawBuffer();
    return 0;
}

int setTransform(lua_State* lua, Bindings& scene)
{
    meshAt(lua, scene).transform = Options(lua, 2).transform();
    return 0;
}

int material(lua_State* lua, Bindings& scene)
{
    setSurface(meshAt(lua, scene), scene, Options(lua, 2));
    return 0;
}

int setColor(lua_State* lua, Bindings& scene)
{
    auto& mesh = meshAt(lua, scene);
    const auto color = vectorAt(lua, 2).toGlm();
    if (color.r < 0 || color.g < 0 || color.b < 0)
        throw std::invalid_argument("Base color components must be nonnegative");
    mesh.material.baseColor = color;
    return 0;
}

int updateMaterial(lua_State* lua, Bindings& scene)
{
    auto& mesh = meshAt(lua, scene);
    setSurface(mesh, scene, Options(lua, 2), mesh.material);
    return 0;
}

int updateTransform(lua_State* lua, Bindings& scene)
{
    auto& mesh = meshAt(lua, scene);
    mesh.transform = Options(lua, 2).transform(mesh.transform);
    return 0;
}

int setSampling(lua_State* lua, Bindings& scene)
{
    auto& surface = meshAt(lua, scene).material;
    const auto slot = text(lua, 2);
    if (slot != "texture" && slot != "cubemap") throw std::invalid_argument("Expected texture or cubemap");
    auto& binding = slot == "texture" ? surface.texture2D : surface.cubemap;
    binding.sampling = sampling(Options(lua, 3), binding.sampling);
    return 0;
}

int destroy(lua_State* lua, Bindings& scene)
{
    lua_pushboolean(lua, scene.meshes.erase(integer(lua, 1)) != 0);
    return 1;
}

int uvRegion(lua_State* lua, Bindings& scene)
{
    meshAt(lua, scene).uvRegion = {vector2At(lua, 2), vector2At(lua, 3)};
    return 0;
}

int textureSize(lua_State* lua, Bindings& scene)
{
    const auto& surface = meshAt(lua, scene).material;
    const auto slot = lua_isnoneornil(lua, 2) ? "texture" : text(lua, 2);
    if (slot != "texture" && slot != "cubemap") throw std::invalid_argument("Expected texture or cubemap");
    const auto& image = slot == "texture" ? surface.texture2D.image : surface.cubemap.image;
    if (!image.valid()) {
        lua_pushnil(lua);
        return 1;
    }
    lua_pushinteger(lua, image.width());
    lua_pushinteger(lua, image.height());
    lua_pushinteger(lua, image.mipLevels());
    return 3;
}

int camera(lua_State* lua, Bindings& scene)
{
    const auto size = current(scene).pixelSize();
    const Options options(lua, 1);
    const float nearPlane = options.scalar("near", 0.1f);
    const float farPlane = options.scalar("far", 100);
    const float fov = options.scalar("fov", 45);
    const auto transform = options.transform();
    const bool orthographic = options.has("halfExtent");
    if (nearPlane >= farPlane || (!orthographic && (nearPlane <= 0 || fov <= 0 || fov >= 180)))
        throw std::invalid_argument("Invalid camera field of view or clipping planes");
    if (size.x > 0 && size.y > 0) {
        scene.camera.projection = orthographic
            ? Viewport::orthographic(size.x, size.y, options.scalar("halfExtent", 1), nearPlane, farPlane)
            : glm::perspective(glm::radians(fov), Viewport::aspectRatio(size.x, size.y), nearPlane, farPlane);
    }
    scene.camera.transform = transform;
    scene.camera.activate();
    return 0;
}

Light readLight(const Options& options, Light light = {}, bool partial = false)
{
    if (!partial || options.has("type")) {
        const auto type = options.name("type");
        if (type == "spot") light.type = LightType::Spot;
        else if (type == "point") light.type = LightType::Point;
        else if (type == "directional") light.type = LightType::Directional;
        else throw std::invalid_argument("Expected directional, point or spot");
    }
    light.transform = options.transform(light.transform);
    if (options.has("color")) light.color = options.vec("color").toGlm();
    light.intensity = options.scalar("intensity", light.intensity);
    light.range = options.scalar("range", light.range);
    light.innerAngleDegrees = options.scalar("inner", light.innerAngleDegrees);
    light.outerAngleDegrees = options.scalar("outer", light.outerAngleDegrees);
    light.castShadows = options.flag("castShadows", light.castShadows);
    light.receiveShadows = options.flag("receiveShadows", light.receiveShadows);
    light.shadowStrength = options.scalar("shadowStrength", light.shadowStrength);
    light.shadowBias = options.scalar("shadowBias", light.shadowBias);
    const auto radius = options.get<lua_Integer>("shadowFilterRadius", light.shadowFilterRadius, integer);
    if (radius < 0 || radius > 2 || light.shadowStrength < 0 || light.shadowStrength > 1 ||
        light.shadowBias < 0 || light.shadowBias > 1)
        throw std::invalid_argument("Shadow strength and bias must be in [0,1] and filter radius in [0,2]");
    light.shadowFilterRadius = static_cast<int>(radius);
    return light;
}

int updateLight(lua_State* lua, Bindings& scene)
{
    scene.lights.light(integer(lua, 1)) = readLight({lua, 2});
    return 0;
}

int editLight(lua_State* lua, Bindings& scene)
{
    auto& light = scene.lights.light(integer(lua, 1));
    light = readLight(Options(lua, 2), light, true);
    return 0;
}

int setLighting(lua_State* lua, Bindings& scene)
{
    auto& mesh = meshAt(lua, scene);
    const Options options(lua, 2);
    auto lighting = mesh.lighting;
    if (options.has("direction")) lighting.direction = options.vec("direction").toGlm();
    if (options.has("color")) lighting.color = options.vec("color").toGlm();
    if (options.has("ambient")) lighting.ambientColor = options.vec("ambient").toGlm();
    mesh.lighting = lighting;
    return 0;
}

int addLight(lua_State* lua, Bindings& scene)
{
    const Light light = readLight({lua, 1});
    lua_pushinteger(lua, scene.lights.addLight(light));
    scene.useSceneLights = true;
    Renderer::setDrawBufferScene(&scene.lights);
    return 1;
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
    Renderer::setDrawBufferScene(&scene.lights);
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

int settings(lua_State* lua, Bindings& scene)
{
    current(scene);
    const auto state = Core::graphicsSettings();
    lua_newtable(lua);
    lua_pushboolean(lua, state.backfaceCulling);
    lua_setfield(lua, -2, "backfaceCulling");
    lua_pushboolean(lua, state.depthTest);
    lua_setfield(lua, -2, "depthTest");
    lua_pushboolean(lua, state.depthWrite);
    lua_setfield(lua, -2, "depthWrite");
    lua_pushstring(lua, state.frontFace == FrontFaceWinding::Clockwise ? "cw" : "ccw");
    lua_setfield(lua, -2, "frontFace");
    lua_pushstring(lua, state.depthComparison == DepthComparison::Less ? "less" : "lessEqual");
    lua_setfield(lua, -2, "depthComparison");
    lua_pushstring(lua, state.rasterMode == RasterMode::Fill ? "fill" : "wireframe");
    lua_setfield(lua, -2, "rasterMode");
    return 1;
}

int setSettings(lua_State* lua, Bindings& scene)
{
    current(scene);
    const Options options(lua, 1);
    auto state = Core::graphicsSettings();
    state.backfaceCulling = options.flag("backfaceCulling", state.backfaceCulling);
    state.depthTest = options.flag("depthTest", state.depthTest);
    state.depthWrite = options.flag("depthWrite", state.depthWrite);
    if (options.has("frontFace")) {
        const auto winding = options.name("frontFace");
        if (winding == "cw") state.frontFace = FrontFaceWinding::Clockwise;
        else if (winding == "ccw") state.frontFace = FrontFaceWinding::CounterClockwise;
        else throw std::invalid_argument("Expected frontFace cw or ccw");
    }
    if (options.has("depthComparison")) {
        const auto comparison = options.name("depthComparison");
        if (comparison == "less") state.depthComparison = DepthComparison::Less;
        else if (comparison == "lessEqual") state.depthComparison = DepthComparison::LessEqual;
        else throw std::invalid_argument("Expected depthComparison less or lessEqual");
    }
    if (options.has("rasterMode")) {
        const auto mode = options.name("rasterMode");
        if (mode == "fill") state.rasterMode = RasterMode::Fill;
        else if (mode == "wireframe") state.rasterMode = RasterMode::Wireframe;
        else throw std::invalid_argument("Expected rasterMode fill or wireframe");
    }
    Core::setGraphicsSettings(state);
    return 0;
}

int resetSettings(lua_State*, Bindings& scene)
{
    current(scene);
    Core::resetGraphicsSettings();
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
    using namespace LuaBinding;
    // Lua copies this pointer into every new coroutine's extra space.
    static_assert(LUA_EXTRASPACE >= sizeof(Bindings*));
    *static_cast<Bindings**>(lua_getextraspace(lua)) = this;
    installEngine(lua);
    const luaL_Reg renderer[] = {
        {"create", invoke<create>}, {"destroy", invoke<destroy>}, {"draw", invoke<draw>},
        {"RegisterRenderable", invoke<registerRenderable>}, {"RemoveRenderable", invoke<removeRenderable>},
        {"PurgeDrawBuffer", invoke<purgeDrawBuffer>}, {"setTransform", invoke<setTransform>},
        {"material", invoke<material>}, {"camera", invoke<::camera>}, {"addLight", invoke<addLight>},
        {"removeLight", invoke<removeLight>}, {"ambient", invoke<ambient>},
        {"background", invoke<::background>}, {"culling", invoke<culling>}, {"rotate", invoke<rotate>},
        {"updateLight", invoke<updateLight>}, {"uvRegion", invoke<uvRegion>},
        {"textureSize", invoke<textureSize>}, {"setColor", invoke<setColor>},
        {"prepareShadows", invoke<prepareShadows>},
        {"prepareDirectionalShadow", invoke<prepareDirectionalShadow>},
        {"setShadowBounds", invoke<setShadowBounds>},
        {"updateMaterial", invoke<updateMaterial>}, {"updateTransform", invoke<updateTransform>},
        {"setSampling", invoke<setSampling>}, {"editLight", invoke<editLight>},
        {"setLighting", invoke<setLighting>}, {nullptr, nullptr}
    };
    const luaL_Reg physics[] = {
        {"overlaps", invoke<overlaps>}, {"contact", invoke<contact>},
        {"testCollision", invoke<testCollision>}, {nullptr, nullptr}
    };
    const luaL_Reg graphics[] = {
        {"graphicsSettings", invoke<settings>}, {"setGraphicsSettings", invoke<setSettings>},
        {"resetGraphicsSettings", invoke<resetSettings>}, {nullptr, nullptr}
    };
    installTable(lua, "Renderer", renderer);
    installTable(lua, "Physics", physics);
    installTable(lua, "Core", graphics);
}
