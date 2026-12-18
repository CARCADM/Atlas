#include "shader.hpp"
#include "private/shaderState.hpp"
#include "private/storageBuffer.hpp"
#include "assets.hpp"
#include "light.hpp"

#include <algorithm>
#include <array>
#include <fstream>
#include <stdexcept>
#include <unordered_map>

namespace {
std::string shaderLog(GLuint object, bool program)
{
    GLint length = 0;
    if (program) glGetProgramiv(object, GL_INFO_LOG_LENGTH, &length);
    else glGetShaderiv(object, GL_INFO_LOG_LENGTH, &length);
    std::string log(std::max(length, 1), '\0');
    if (program) glGetProgramInfoLog(object, length, nullptr, log.data());
    else glGetShaderInfoLog(object, length, nullptr, log.data());
    return log;
}
GLuint compileStage(GLenum type, const std::string& source, const std::string& label)
{
    GLuint shader = glCreateShader(type);
    if (!shader) throw std::runtime_error(label + ": could not allocate shader stage");
    const char* data = source.c_str();
    glShaderSource(shader, 1, &data, nullptr);
    glCompileShader(shader);
    GLint ok = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        auto log = shaderLog(shader, false);
        glDeleteShader(shader);
        throw std::runtime_error(label + " compilation failed: " + log);
    }
    return shader;
}
const std::string textureVertexInputs = R"(
layout(location=2) in vec2 texCoord;
uniform vec2 uvOffset;
uniform vec2 uvScale;
out vec2 surfaceUV;
out vec3 cubeDirection;
)";
const std::string baseVertex = R"(#version 330 core
layout(location=0) in vec3 position;
uniform mat4 model;
uniform mat4 viewProjection;
)" + textureVertexInputs + R"(
void main() {
    surfaceUV = uvOffset + texCoord * uvScale;
    cubeDirection = position;
    gl_Position = viewProjection * model * vec4(position,1.0);
}
)";
const std::string litVertex = R"(#version 430 core
layout(location=0) in vec3 position;
layout(location=1) in vec3 normal;
uniform mat4 model;
uniform mat4 viewProjection;
uniform mat3 normalMatrix;
out vec3 worldPosition;
out vec3 worldNormal;
)" + textureVertexInputs + R"(
void main() {
    surfaceUV = uvOffset + texCoord * uvScale;
    cubeDirection = position;
    vec4 world = model * vec4(position,1.0);
    worldPosition = world.xyz;
    worldNormal = normalMatrix * normal;
    gl_Position = viewProjection * world;
}
)";
const std::string materialGLSL = R"(
struct Material {
    vec3 baseColor;
    vec3 ambientColor;
    vec3 diffuseColor;
    vec3 specularColor;
    float shininess;
    float opacity;
    float metallic;
    float roughness;
    float ambientOcclusion;
    float normalScale;
    vec3 emissiveColor;
    float emissiveStrength;
};
uniform Material material;
in vec2 surfaceUV;
in vec3 cubeDirection;
uniform sampler2D surfaceTexture;
uniform samplerCube surfaceCubemap;
uniform bool hasTexture2D;
uniform bool hasCubemap;
vec4 sampleSurface() {
    vec4 texel = hasTexture2D ? texture(surfaceTexture, surfaceUV) : vec4(1.0);
    if (hasCubemap) {
        vec3 direction = dot(cubeDirection,cubeDirection) > 0.0 ? cubeDirection : vec3(0,0,1);
        texel *= texture(surfaceCubemap, direction);
    }
    return texel;
}
)";
const std::string unlitFragment = std::string("#version 430 core\n") + materialGLSL + R"(
out vec4 fragmentColor;
void main() { fragmentColor = vec4(material.baseColor, material.opacity) * sampleSurface(); }
)";

constexpr std::array<const char*, 4> sceneLightArrayNames{
    "sceneLightPositionType", "sceneLightDirectionRange", "sceneLightColorIntensity", "sceneLightSpotCosines"
};

const std::string litFragment = std::string("#version 430 core\n") + materialGLSL + R"(
in vec3 worldPosition;
in vec3 worldNormal;
uniform vec3 cameraPosition;
uniform vec3 lightDirection;
uniform vec3 lightColor;
uniform vec3 lightAmbientColor;
uniform int sceneLightCount;
uniform vec3 sceneAmbientColor;
struct AtlasLight {
    vec4 positionType;
    vec4 directionRange;
    vec4 colorIntensity;
    vec4 spotCosines;
    vec4 shadowSettings;
    mat4 shadowMatrix;
};
layout(std430, binding=0) readonly buffer AtlasLights { AtlasLight lights[]; };
uniform sampler2DArray shadowMaps;
uniform bool receiveShadows;
uniform sampler2D normalMap, metallicMap, roughnessMap, occlusionMap, emissiveMap;
uniform bool hasNormalMap, hasMetallicMap, hasRoughnessMap, hasOcclusionMap, hasEmissiveMap;

out vec4 fragmentColor;
vec3 safeNormal(vec3 v) { return v / max(length(v), 0.000001); }

// Columns are the face's right, up and backward axes. Match the depth pass's lookAt frames.
mat3 shadowFace(vec3 offset, inout int layer) {
    vec3 a = abs(offset);
    vec3 forward;
    vec3 up = vec3(0, -1, 0);
    if (a.x >= a.y && a.x >= a.z) {
        layer += offset.x > 0.0 ? 0 : 1;
        forward = vec3(sign(offset.x), 0, 0);
    } else if (a.y >= a.z) {
        layer += offset.y > 0.0 ? 2 : 3;
        forward = vec3(0, sign(offset.y), 0);
        up = vec3(0, 0, sign(offset.y));
    } else {
        layer += offset.z > 0.0 ? 4 : 5;
        forward = vec3(0, 0, sign(offset.z));
    }
    return mat3(cross(forward, up), up, -forward);
}

float shadowVisibility(int index, vec3 dx, vec3 dy, float incidence) {
    if (!receiveShadows) return 1.0;
    vec4 settings = lights[index].shadowSettings;
    if (settings.x == 0.0 || incidence <= 0.0) return 1.0;
    int layer = int(abs(settings.x)) - 1;
    vec3 p = worldPosition;
    if (settings.x < 0.0) {
        p -= lights[index].positionType.xyz;
        mat3 face = shadowFace(p, layer);
        p = p * face;
        dx = dx * face;
        dy = dy * face;
    }
    mat4 projection = lights[index].shadowMatrix;
    vec4 clip = projection * vec4(p, 1.0);
    if (clip.w <= 0.0) return 1.0;
    vec3 ndc = clip.xyz / clip.w;
    vec3 lightPosition = ndc * 0.5 + 0.5;
    if (any(lessThan(lightPosition, vec3(0.0))) || any(greaterThan(lightPosition, vec3(1.0))))
        return 1.0;

    // Project both derivatives onto this face, even across a cube edge. The common
    // perspective scale cancels when computing the receiver plane's depth slopes.
    vec4 qx = projection * vec4(dx, 0.0);
    vec4 qy = projection * vec4(dy, 0.0);
    vec3 planeNormal = cross(qx.xyz - ndc * qx.w, qy.xyz - ndc * qy.w);
    vec2 depthSlope = vec2(0.0);
    float bias = settings.z;
    if (abs(planeNormal.z) > length(planeNormal) * 0.0001)
        depthSlope = -planeNormal.xy / planeNormal.z;
    else
        bias *= max(1.0, 30.0 * (1.0 - incidence));

    ivec2 mapSize = textureSize(shadowMaps, 0).xy;
    ivec2 center = ivec2(floor(lightPosition.xy * vec2(mapSize)));
    float visible = 0.0;
    int radius = int(settings.w);
    for (int y = -radius; y <= radius; ++y) {
        for (int x = -radius; x <= radius; ++x) {
            ivec2 tap = center + ivec2(x, y);
            if (any(lessThan(tap, ivec2(0))) || any(greaterThanEqual(tap, mapSize))) {
                visible += 1.0;
                continue;
            }
            vec2 uv = (vec2(tap) + 0.5) / vec2(mapSize);
            float receiverDepth = lightPosition.z + dot(depthSlope, uv - lightPosition.xy);
            float depth = texelFetch(shadowMaps, ivec3(tap, layer), 0).r;
            visible += receiverDepth - bias <= depth ? 1.0 : 0.0;
        }
    }
    float width = float(2 * radius + 1);
    return mix(1.0, visible / (width * width), settings.y);
}

vec3 linearRGB(vec3 c) {
    return mix(c / 12.92, pow((c + 0.055) / 1.055, vec3(2.4)), greaterThan(c, vec3(0.04045)));
}

vec3 displayRGB(vec3 c) {
    c = c / (1.0 + c);
    return mix(c * 12.92, 1.055 * pow(c, vec3(1.0 / 2.4)) - 0.055, greaterThan(c, vec3(0.0031308)));
}

// Reconstruct the tangent frame from the UV Jacobian, including mirrored islands.
vec3 surfaceNormal(vec3 dx, vec3 dy) {
    vec3 n = safeNormal(worldNormal);
    if (!gl_FrontFacing) n = -n;
    if (!hasNormalMap) return n;
    vec2 u = dFdx(surfaceUV);
    vec2 v = dFdy(surfaceUV);
    vec3 normal = texture(normalMap, surfaceUV).xyz * 2.0 - 1.0;
    normal.xy *= material.normalScale;
    float determinant = u.x * v.y - u.y * v.x;
    if (abs(determinant) < 1e-12) return n;
    vec3 tangent = (dx * v.y - dy * u.y) / determinant;
    tangent -= n * dot(n, tangent);
    if (length(tangent) < 1e-6) return n;
    tangent = normalize(tangent);
    vec3 bitangent = cross(n, tangent) * sign(determinant);
    return safeNormal(mat3(tangent, bitangent, n) * normal);
}

struct Surface {
    vec3 diffuse;
    vec3 f0;
    float roughness;
};

float smithGGX(float cosine, float k) {
    return cosine / (cosine * (1.0 - k) + k);
}

// Cook-Torrance with a GGX distribution, Smith masking and Schlick Fresnel.
vec3 directLight(Surface surface, vec3 n, vec3 v, vec3 l, vec3 radiance) {
    const float pi = 3.14159265;
    float nl = max(dot(n, l), 0.0);
    if (nl <= 0.0) return vec3(0.0);
    float nv = max(dot(n, v), 0.0001);
    vec3 h = safeNormal(l + v);
    float nh = clamp(dot(n, h), 0.0, 1.0);
    float vh = clamp(dot(v, h), 0.0, 1.0);
    float alpha = surface.roughness * surface.roughness;
    float a2 = alpha * alpha;
    float d = nh * nh * (a2 - 1.0) + 1.0;
    float distribution = a2 / (pi * d * d);
    float k = (surface.roughness + 1.0) * (surface.roughness + 1.0) / 8.0;
    float geometry = smithGGX(nl, k) * smithGGX(nv, k);
    vec3 fresnel = surface.f0 + (1.0 - surface.f0) * pow(1.0 - vh, 5.0);
    vec3 specular = distribution * geometry * fresnel / max(4.0 * nv * nl, 0.0001);
    return ((1.0 - fresnel) * surface.diffuse / pi + specular) * radiance * nl;
}

vec3 sceneLight(int index, Surface surface, vec3 n, vec3 v, vec3 dx, vec3 dy) {
    vec4 positionType = lights[index].positionType;
    vec4 directionRange = lights[index].directionRange;
    vec4 colorIntensity = lights[index].colorIntensity;
    vec3 l = -directionRange.xyz;
    float attenuation = 1.0;

    if (positionType.w != 0.0) {
        vec3 toLight = positionType.xyz - worldPosition;
        float distanceToLight = length(toLight);
        if (distanceToLight >= directionRange.w || distanceToLight == 0.0) return vec3(0.0);
        l = toLight / distanceToLight;
        float normalizedDistance = distanceToLight / directionRange.w;
        float falloff = 1.0 - pow(normalizedDistance, 4.0);
        attenuation = falloff * falloff / max(distanceToLight * distanceToLight, 0.01);

        if (positionType.w == 2.0) {
            vec2 cone = lights[index].spotCosines.xy;
            float alignment = dot(-l, directionRange.xyz);
            if (alignment <= cone.y) return vec3(0.0);
            if (cone.x > cone.y)
                attenuation *= smoothstep(cone.y, cone.x, alignment);
        }
    }
    attenuation *= shadowVisibility(index, dx, dy, dot(n, l));
    return directLight(surface, n, v, l, colorIntensity.rgb * (colorIntensity.w * attenuation));
}

void main() {
    vec3 dx = dFdx(worldPosition);
    vec3 dy = dFdy(worldPosition);
    vec3 n = surfaceNormal(dx, dy);
    vec3 v = safeNormal(cameraPosition - worldPosition);
    vec4 texel = sampleSurface();
    vec3 base = clamp(linearRGB(texel.rgb) * material.baseColor, 0.0, 1.0);
    float metallic = material.metallic;
    float roughness = material.roughness;
    float ao = material.ambientOcclusion;
    vec3 emission = material.emissiveColor * material.emissiveStrength;
    if (hasMetallicMap) metallic *= texture(metallicMap, surfaceUV).r;
    if (hasRoughnessMap) roughness *= texture(roughnessMap, surfaceUV).r;
    if (hasOcclusionMap) ao *= texture(occlusionMap, surfaceUV).r;
    if (hasEmissiveMap) emission *= linearRGB(texture(emissiveMap, surfaceUV).rgb);
    Surface surface = Surface(base * material.diffuseColor * (1.0 - metallic),
                              mix(vec3(0.04), base, metallic), clamp(roughness, 0.045, 1.0));
    vec3 ambient = sceneLightCount < 0 ? lightAmbientColor : sceneAmbientColor;
    vec3 color = base * material.ambientColor * ambient * ao + emission;
    if (sceneLightCount < 0) {
        color += directLight(surface, n, v, safeNormal(-lightDirection), lightColor);
    } else {
        for (int i = 0; i < sceneLightCount; ++i)
            color += sceneLight(i, surface, n, v, dx, dy);
    }
    fragmentColor = vec4(displayRGB(color), material.opacity * texel.a);
}
)";

// Only check active engine uniforms. Custom shaders can omit fields they don't use.
void validateUniforms(GLuint program, const std::string& label,
                      std::array<GLint, sceneLightArrayNames.size()>& sceneLightArrays,
                      GLint& legacyLimit)
{
    static const std::unordered_map<std::string, GLenum> expected = {
        {"model", GL_FLOAT_MAT4}, {"viewProjection", GL_FLOAT_MAT4}, {"normalMatrix", GL_FLOAT_MAT3},
        {"cameraPosition", GL_FLOAT_VEC3}, {"lightDirection", GL_FLOAT_VEC3},
        {"lightColor", GL_FLOAT_VEC3}, {"lightAmbientColor", GL_FLOAT_VEC3},
        {"sceneLightCount", GL_INT}, {"sceneAmbientColor", GL_FLOAT_VEC3},
        {"material.baseColor", GL_FLOAT_VEC3}, {"material.ambientColor", GL_FLOAT_VEC3},
        {"material.diffuseColor", GL_FLOAT_VEC3}, {"material.specularColor", GL_FLOAT_VEC3},
        {"material.shininess", GL_FLOAT}, {"material.opacity", GL_FLOAT},
        {"material.metallic", GL_FLOAT}, {"material.roughness", GL_FLOAT},
        {"material.ambientOcclusion", GL_FLOAT}, {"material.normalScale", GL_FLOAT},
        {"material.emissiveColor", GL_FLOAT_VEC3}, {"material.emissiveStrength", GL_FLOAT},
        {"normalMap", GL_SAMPLER_2D}, {"metallicMap", GL_SAMPLER_2D},
        {"roughnessMap", GL_SAMPLER_2D}, {"occlusionMap", GL_SAMPLER_2D},
        {"emissiveMap", GL_SAMPLER_2D}, {"hasNormalMap", GL_BOOL},
        {"hasMetallicMap", GL_BOOL}, {"hasRoughnessMap", GL_BOOL},
        {"hasOcclusionMap", GL_BOOL}, {"hasEmissiveMap", GL_BOOL}, {"receiveShadows", GL_BOOL},
        {"uvOffset", GL_FLOAT_VEC2}, {"uvScale", GL_FLOAT_VEC2},
        {"surfaceTexture", GL_SAMPLER_2D}, {"surfaceCubemap", GL_SAMPLER_CUBE},
        {"hasTexture2D", GL_BOOL}, {"hasCubemap", GL_BOOL},
        {"shadowLightIndex", GL_INT}, {"shadowViewProjection", GL_FLOAT_MAT4},
        {"directionalShadowMap", GL_SAMPLER_2D}, {"shadowMaps", GL_SAMPLER_2D_ARRAY}
    };

    GLint count = 0, maxLength = 0;
    glGetProgramiv(program, GL_ACTIVE_UNIFORMS, &count);
    glGetProgramiv(program, GL_ACTIVE_UNIFORM_MAX_LENGTH, &maxLength);
    std::string name(std::max(1, maxLength), '\0');
    for (GLint i = 0; i < count; ++i) {
        GLsizei length = 0;
        GLint size = 0;
        GLenum type = 0;
        glGetActiveUniform(program, i, maxLength, &length, &size, &type, name.data());
        const std::string activeName(name.data(), length);
        const bool isArray = activeName.size() >= 3 && activeName.compare(activeName.size() - 3, 3, "[0]") == 0;
        const auto key = isArray ? activeName.substr(0, activeName.size() - 3) : activeName;
        const auto array = std::find(sceneLightArrayNames.begin(), sceneLightArrayNames.end(), key);
        if (array != sceneLightArrayNames.end()) {
            if (!isArray || type != GL_FLOAT_VEC4 || size > static_cast<GLint>(SceneLighting::legacyLightCount))
                throw std::runtime_error(label + ": incompatible scene light array '" + key + "'");
            legacyLimit = legacyLimit ? std::min(legacyLimit, size) : size;
            sceneLightArrays[array - sceneLightArrayNames.begin()] = glGetUniformLocation(program, name.data());
            continue;
        }
        if (key == "shadowMatrices" || key == "shadowSettings") {
            legacyLimit = legacyLimit ? std::min(legacyLimit, size) : size;
            const GLenum expectedType = key == "shadowMatrices" ? GL_FLOAT_MAT4 : GL_FLOAT_VEC4;
            if (!isArray || type != expectedType || size > static_cast<GLint>(SceneLighting::legacyLightCount))
                throw std::runtime_error(label + ": incompatible shadow array '" + key + "'");
            continue;
        }
        auto it = expected.find(key);
        if (it != expected.end() && (type != it->second || size != 1 || isArray))
            throw std::runtime_error(label + ": incompatible engine uniform '" + key + "'");
    }
}

}

Shader::State::~State()
{
    if (!program) return;
    // A shadow pass or compute dispatch may later save and restore the active program.
    GLint current = 0;
    glGetIntegerv(GL_CURRENT_PROGRAM, &current);
    if (static_cast<GLuint>(current) == program) glUseProgram(0);
    glDeleteProgram(program);
}

GLint Shader::State::location(const std::string& name) const
{
    const auto found = locations.find(name);
    if (found != locations.end()) return found->second;
    return locations.emplace(name, glGetUniformLocation(program, name.c_str())).first->second;
}

Shader Shader::load(const std::string& filename)
{
    return ShaderCompiler{}.registerShader(filename);
}

bool Shader::isCompute() const noexcept
{
    return state_ && state_->compute;
}

bool Shader::hasGeometry() const noexcept
{
    return state_ && state_->geometry;
}

std::vector<float> Shader::dispatch(const std::vector<float>& data, unsigned groupsX,
                                    unsigned groupsY, unsigned groupsZ) const
{
    if (!isCompute()) throw std::logic_error("Shader dispatch requires a compute program");
    if (!glGetString(GL_VERSION)) throw std::logic_error("Shader dispatch requires a current Window");
    const unsigned groups[] = {groupsX, groupsY, groupsZ};
    for (GLuint axis = 0; axis < 3; ++axis) {
        GLint limit = 0;
        glGetIntegeri_v(GL_MAX_COMPUTE_WORK_GROUP_COUNT, axis, &limit);
        if (!groups[axis] || groups[axis] > static_cast<unsigned>(limit))
            throw std::invalid_argument("Compute group counts must be positive and within GPU limits");
    }

    StorageBuffer buffer;
    const auto bytes = data.size() * sizeof(float);
    buffer.upload(data.data(), bytes);
    std::vector<float> result(data.size());
    ScopedStorageBinding binding(1, buffer.name());
    GLint previous = 0;
    glGetIntegerv(GL_CURRENT_PROGRAM, &previous);
    glUseProgram(state_->program);
    glDispatchCompute(groupsX, groupsY, groupsZ);
    glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT | GL_BUFFER_UPDATE_BARRIER_BIT);
    glGetBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, static_cast<GLsizeiptr>(bytes), result.data());
    glUseProgram(glIsProgram(previous) ? previous : 0);
    return result;
}

Shader ShaderCompiler::compile(const std::string& vertex, const std::string& fragment,
                               const std::string& label, const std::string& geometry,
                               const std::string& compute)
{
    if (!glad_glCreateShader || !glGetString(GL_VERSION))
        throw std::runtime_error(label + ": create a Window before compiling shaders");
    auto state = std::make_shared<Shader::State>();
    state->program = glCreateProgram();
    if (!state->program) throw std::runtime_error(label + ": could not allocate program");
    state->geometry = !geometry.empty();
    state->compute = !compute.empty();

    // Mark each attached stage for deletion immediately so a later failure also releases it.
    const auto attach = [&](GLenum type, const std::string& source, const char* stage) {
        if (source.empty()) return;
        GLuint id = compileStage(type, source, label + " [" + stage + "]");
        glAttachShader(state->program, id);
        glDeleteShader(id);
    };
    attach(GL_VERTEX_SHADER, vertex, "vertex");
    attach(GL_GEOMETRY_SHADER, geometry, "geometry");
    attach(GL_FRAGMENT_SHADER, fragment, "fragment");
    attach(GL_COMPUTE_SHADER, compute, "compute");
    glLinkProgram(state->program);
    GLint ok = 0;
    glGetProgramiv(state->program, GL_LINK_STATUS, &ok);
    if (!ok) throw std::runtime_error(label + " linking failed: " + shaderLog(state->program, true));
    GLuint stages[3];
    GLsizei count = 0;
    glGetAttachedShaders(state->program, 3, &count, stages);
    for (GLsizei i = 0; i < count; ++i) glDetachShader(state->program, stages[i]);

    if (state->geometry) {
        GLint input = 0;
        glGetProgramiv(state->program, GL_GEOMETRY_INPUT_TYPE, &input);
        if (input != GL_TRIANGLES)
            throw std::runtime_error(label + ": geometry stage must accept triangles");
    }
    if (!state->compute) {
        validateUniforms(state->program, label, state->sceneLightArrays, state->legacyLimit);
        const auto block = glGetProgramResourceIndex(state->program, GL_SHADER_STORAGE_BLOCK, "AtlasLights");
        state->sceneBuffer = block != GL_INVALID_INDEX;
        if (state->sceneBuffer) glShaderStorageBlockBinding(state->program, block, 0);
    }
    return Shader(std::move(state));
}

Shader ShaderCompiler::builtin2D()
{
    static std::weak_ptr<Shader::State> cached;
    if (auto state = cached.lock()) return Shader(state);
    auto shader = compile(baseVertex, unlitFragment, "Built-in 2D shader");
    cached = shader.state_;
    return shader;
}

Shader ShaderCompiler::builtin3D()
{
    static std::weak_ptr<Shader::State> cached;
    if (auto state = cached.lock()) return Shader(state);
    auto shader = compile(litVertex, litFragment, "Built-in 3D shader");
    cached = shader.state_;
    return shader;
}

Shader ShaderCompiler::registerShader(const std::string& filename)
{
    const auto path = Assets::resolve(filename);
    if (path.extension() != ".atlas")
        throw std::invalid_argument("Expected a .atlas shader: " + filename);
    const auto key = path.u8string();
    const auto cached = shaders_.find(key);
    if (cached != shaders_.end()) return cached->second;
    std::ifstream file(path, std::ios::binary);
    if (!file) throw std::runtime_error("Shader '" + filename + "' could not be opened at " + path.string());
    constexpr std::array<const char*, 4> names{"vertex", "fragment", "geometry", "compute"};
    std::array<std::string, 4> sources;
    std::array<bool, 4> seen{}, content{};
    int section = -1;
    std::size_t lineNumber = 0;
    std::string line;
    while (std::getline(file, line)) {
        ++lineNumber;
        if (lineNumber == 1 && line.compare(0, 3, "\xEF\xBB\xBF") == 0) line.erase(0, 3);
        auto start = line.find_first_not_of(" \t\r");
        auto end = line.find_last_not_of(" \t\r");
        const std::string trimmed = start == std::string::npos ? "" : line.substr(start, end - start + 1);
        auto fail = [&](const std::string& reason) {
            throw std::runtime_error("Shader '" + filename + "', line " + std::to_string(lineNumber) + ": " +
                                     reason);
        };
        if (trimmed.rfind("#stage", 0) == 0) {
            auto stage = std::find_if(names.begin(), names.end(), [&](const char* name) {
                return trimmed == std::string("#stage ") + name;
            });
            if (stage == names.end()) fail("expected #stage vertex, fragment, geometry or compute");
            section = static_cast<int>(stage - names.begin());
            if (seen[section]) fail("duplicate " + std::string(*stage) + " section");
            if (seen[3] || (section == 3 && (seen[0] || seen[1] || seen[2])))
                fail("compute must be the only stage in its file");
            seen[section] = true;
            sources[section] = std::string(lineNumber, '\n'); // Preserve original source line numbers.
        }
        else if (section < 0) {
            if (!trimmed.empty() && trimmed.rfind("//", 0) != 0)
                fail("GLSL content must appear inside a stage section");
        }
        else {
            sources[section] += line + '\n';
            if (!trimmed.empty() && trimmed.rfind("//", 0) != 0) content[section] = true;
        }
    }
    if (file.bad()) throw std::runtime_error("Shader '" + filename + "': file read failed");
    for (std::size_t i = 0; i < names.size(); ++i) {
        if (!seen[i] && !seen[3] && i < 2)
            throw std::runtime_error("Shader '" + filename + "': missing " + names[i] + " section");
        if (seen[i] && !content[i])
            throw std::runtime_error("Shader '" + filename + "': empty " + names[i] + " section");
    }
    auto shader = compile(sources[0], sources[1], filename, sources[2], sources[3]);
    shaders_.emplace(key, shader);
    return shader;
}
