#include "renderer.hpp"
#include "assets.hpp"
#include "util.hpp"
#include "windowpresentation.hpp"
#include <glad/gl.h>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <string>
#include <utility>
#include <filesystem>
#include <fstream>
#include <algorithm>
#include <array>

namespace {
Viewer* activeViewer = nullptr;
std::uint64_t nextGeometryId = 1;

struct DrawBuffer {
    std::vector<const Renderer*> meshes;
    const SceneLighting* scene = nullptr;
    std::unordered_map<const SceneLighting*, SceneShadows> shadowMaps;
};

DrawBuffer& drawBuffer()
{
    static DrawBuffer buffer;
    return buffer;
}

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
        throw std::runtime_error(label +
                                 (type == GL_VERTEX_SHADER ? " [vertex] compilation failed: "
                                                           : " [fragment] compilation failed: ") +
                                 log);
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
const std::string litVertex = R"(#version 330 core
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
const std::string unlitFragment = std::string("#version 330 core\n") + materialGLSL + R"(
out vec4 fragmentColor;
void main() { fragmentColor = vec4(material.baseColor, material.opacity) * sampleSurface(); }
)";

constexpr std::array<const char*, 4> sceneLightArrayNames{
    "sceneLightPositionType", "sceneLightDirectionRange", "sceneLightColorIntensity", "sceneLightSpotCosines"
};

const std::string litFragment = std::string("#version 330 core\n") + materialGLSL + R"(
in vec3 worldPosition;
in vec3 worldNormal;
uniform vec3 cameraPosition;
uniform vec3 lightDirection;
uniform vec3 lightColor;
uniform vec3 lightAmbientColor;
uniform int sceneLightCount;
uniform vec3 sceneAmbientColor;
const int maxLights = )" + std::to_string(SceneLighting::maxLights) + R"(;
uniform vec4 sceneLightPositionType[maxLights];
uniform vec4 sceneLightDirectionRange[maxLights];
uniform vec4 sceneLightColorIntensity[maxLights];
uniform vec4 sceneLightSpotCosines[maxLights];
uniform sampler2DArray shadowMaps;
uniform mat4 shadowMatrices[maxLights];
// Signed one-based layer (negative for six faces), strength, depth bias, filter radius.
uniform vec4 shadowSettings[maxLights];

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
    vec4 settings = shadowSettings[index];
    if (settings.x == 0.0 || incidence <= 0.0) return 1.0;
    int layer = int(abs(settings.x)) - 1;
    vec3 p = worldPosition;
    if (settings.x < 0.0) {
        p -= sceneLightPositionType[index].xyz;
        mat3 face = shadowFace(p, layer);
        p = p * face;
        dx = dx * face;
        dy = dy * face;
    }
    mat4 projection = shadowMatrices[index];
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

vec3 directLight(vec3 base, vec3 n, vec3 v, vec3 l, vec3 radiance) {
    float diffuse = max(dot(n, l), 0.0);
    if (diffuse <= 0.0) return vec3(0.0);
    float specular = pow(max(dot(n, safeNormal(l + v)), 0.0), material.shininess);
    return radiance * (base * material.diffuseColor * diffuse + material.specularColor * specular);
}

vec3 sceneLight(int index, vec3 base, vec3 n, vec3 v, vec3 dx, vec3 dy) {
    vec4 positionType = sceneLightPositionType[index];
    vec4 directionRange = sceneLightDirectionRange[index];
    vec4 colorIntensity = sceneLightColorIntensity[index];
    vec3 l = -directionRange.xyz;
    float attenuation = 1.0;

    if (positionType.w != 0.0) {
        vec3 toLight = positionType.xyz - worldPosition;
        float distanceToLight = length(toLight);
        if (distanceToLight >= directionRange.w || distanceToLight == 0.0) return vec3(0.0);
        l = toLight / distanceToLight;
        float falloff = 1.0 - distanceToLight / directionRange.w;
        attenuation = falloff * falloff;

        if (positionType.w == 2.0) {
            vec2 cone = sceneLightSpotCosines[index].xy;
            float alignment = dot(-l, directionRange.xyz);
            if (alignment <= cone.y) return vec3(0.0);
            if (cone.x > cone.y)
                attenuation *= smoothstep(cone.y, cone.x, alignment);
        }
    }
    attenuation *= shadowVisibility(index, dx, dy, dot(n, l));
    return directLight(base, n, v, l, colorIntensity.rgb * (colorIntensity.w * attenuation));
}

void main() {
    vec3 n = safeNormal(worldNormal);
    if (!gl_FrontFacing) n = -n;
    vec3 v = safeNormal(cameraPosition - worldPosition);
    vec4 texel = sampleSurface();
    vec3 base = texel.rgb * material.baseColor;
    vec3 ambient = sceneLightCount < 0 ? lightAmbientColor : sceneAmbientColor;
    vec3 color = base * material.ambientColor * ambient;
    if (sceneLightCount < 0) {
        color += directLight(base, n, v, safeNormal(-lightDirection), lightColor);
    } else {
        vec3 dx = dFdx(worldPosition);
        vec3 dy = dFdy(worldPosition);
        for (int i = 0; i < sceneLightCount; ++i)
            color += sceneLight(i, base, n, v, dx, dy);
    }
    fragmentColor = vec4(color, material.opacity * texel.a);
}
)";

struct Vertex { glm::vec3 position; glm::vec3 normal; Vector2 uv; };

const Vector2* checkedTexCoords(const std::vector<Vector2>& coords, std::size_t count)
{
    if (!coords.empty() && coords.size() != count)
        throw std::invalid_argument("Texture coordinates must be empty or match the point count");
    return coords.empty() ? nullptr : coords.data();
}

const glm::vec3* checkedNormals(const std::vector<glm::vec3>& normals, std::size_t count)
{
    if (!normals.empty() && normals.size() != count)
        throw std::invalid_argument("Normals must be empty or match the point count");
    return normals.empty() ? nullptr : normals.data();
}

void positive(float value)
{
    if (!std::isfinite(value) || value <= 0.0f)
        throw std::invalid_argument("Primitive dimensions must be finite and positive");
}

// Duplicate face vertices so primitive normals remain flat at hard edges.
const std::vector<Vector2> quadUV{{0,0}, {1,0}, {1,1}, {0,1}};

struct Mesh {
    std::vector<glm::vec3> points, normals;
    std::vector<unsigned int> indices;
    std::vector<Vector2> texCoords;
    // Supply corners counterclockwise as seen from outside. Indices and normals share that order.
    void face(const std::vector<glm::vec3>& corners, const std::vector<Vector2>& uv)
    {
        const auto base = static_cast<unsigned int>(points.size());
        const auto normal = glm::normalize(glm::cross(corners[1] - corners[0], corners[2] - corners[0]));
        for (const auto& point : corners) {
            points.push_back(point);
            normals.push_back(normal);
        }
        texCoords.insert(texCoords.end(), uv.begin(), uv.end());
        for (unsigned int i = 1; i + 1 < corners.size(); ++i)
            indices.insert(indices.end(), {base, base + i, base + i + 1});
    }
    Renderer renderer(RenderType type = RenderType::ThreeD) const { return Renderer(points, indices, normals, type, texCoords); }
};
}

namespace {
struct UniformArray {
    GLint location = -1;
    GLsizei size = 0;
};
}

struct Shader::State {
    GLuint program = 0;
    mutable std::unordered_map<std::string, GLint> locations;
    std::array<UniformArray, sceneLightArrayNames.size()> sceneLightArrays;

    void uploadUniforms(const Renderer& mesh, const glm::mat4& viewProjection,
                        const glm::vec3& cameraPosition) const;

    ~State()
    {
        if (program) glDeleteProgram(program);
    }
    GLint location(const std::string& name) const
    {
        auto it = locations.find(name);
        if (it != locations.end()) return it->second;
        return locations.emplace(name, glGetUniformLocation(program, name.c_str())).first->second;
    }
};

namespace {
// Only check active engine uniforms. Custom shaders can omit fields they don't use.
void validateUniforms(GLuint program, const std::string& label,
                      std::array<UniformArray, sceneLightArrayNames.size()>& sceneLightArrays)
{
    static const std::unordered_map<std::string, GLenum> expected = {
        {"model", GL_FLOAT_MAT4}, {"viewProjection", GL_FLOAT_MAT4}, {"normalMatrix", GL_FLOAT_MAT3},
        {"cameraPosition", GL_FLOAT_VEC3}, {"lightDirection", GL_FLOAT_VEC3},
        {"lightColor", GL_FLOAT_VEC3}, {"lightAmbientColor", GL_FLOAT_VEC3},
        {"sceneLightCount", GL_INT}, {"sceneAmbientColor", GL_FLOAT_VEC3},
        {"material.baseColor", GL_FLOAT_VEC3}, {"material.ambientColor", GL_FLOAT_VEC3},
        {"material.diffuseColor", GL_FLOAT_VEC3}, {"material.specularColor", GL_FLOAT_VEC3},
        {"material.shininess", GL_FLOAT}, {"material.opacity", GL_FLOAT},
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
            if (!isArray || type != GL_FLOAT_VEC4 || size > static_cast<GLint>(SceneLighting::maxLights))
                throw std::runtime_error(label + ": incompatible scene light array '" + key + "'");
            sceneLightArrays[array - sceneLightArrayNames.begin()] = {glGetUniformLocation(program, name.data()), size};
            continue;
        }
        if (key == "shadowMatrices" || key == "shadowSettings") {
            const GLenum expectedType = key == "shadowMatrices" ? GL_FLOAT_MAT4 : GL_FLOAT_VEC4;
            if (!isArray || type != expectedType || size > static_cast<GLint>(SceneLighting::maxLights))
                throw std::runtime_error(label + ": incompatible shadow array '" + key + "'");
            continue;
        }
        auto it = expected.find(key);
        if (it != expected.end() && (type != it->second || size != 1 || isArray))
            throw std::runtime_error(label + ": incompatible engine uniform '" + key + "'");
    }
}

}

Shader ShaderCompiler::compile(const std::string& vertexSource, const std::string& fragmentSource,
                               const std::string& label)
{
    if (!glad_glCreateShader || !glGetString(GL_VERSION))
        throw std::runtime_error(label + ": create a Window before compiling shaders");
    auto state = std::make_shared<Shader::State>();
    GLuint vertex = 0, fragment = 0;
    try {
        vertex = compileStage(GL_VERTEX_SHADER, vertexSource, label);
        fragment = compileStage(GL_FRAGMENT_SHADER, fragmentSource, label);
        state->program = glCreateProgram();
        if (!state->program) throw std::runtime_error(label + ": could not allocate program");
        glAttachShader(state->program, vertex);
        glAttachShader(state->program, fragment);
        glLinkProgram(state->program);
        GLint ok = 0;
        glGetProgramiv(state->program, GL_LINK_STATUS, &ok);
        if (!ok) throw std::runtime_error(label + " linking failed: " + shaderLog(state->program, true));
        validateUniforms(state->program, label, state->sceneLightArrays);
    } catch (...) {
        if (vertex) glDeleteShader(vertex);
        if (fragment) glDeleteShader(fragment);
        throw;
    }
    glDetachShader(state->program, vertex);
    glDetachShader(state->program, fragment);
    glDeleteShader(vertex);
    glDeleteShader(fragment);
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
    std::array<std::string, 2> sources;
    std::array<bool, 2> seen{false, false}, content{false, false};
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
            if (trimmed == "#stage vertex") section = 0;
            else if (trimmed == "#stage fragment") section = 1;
            else fail("expected '#stage vertex' or '#stage fragment'");
            if (seen[section])
                fail("duplicate " + std::string(section == 0 ? "vertex" : "fragment") + " section");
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
    for (int i = 0; i < 2; ++i) {
        const std::string stage = i == 0 ? "vertex" : "fragment";
        if (!seen[i]) throw std::runtime_error("Shader '" + filename + "': missing " + stage + " section");
        if (!content[i]) throw std::runtime_error("Shader '" + filename + "': empty " + stage + " section");
    }
    auto shader = compile(sources[0], sources[1], filename);
    shaders_.emplace(key, shader);
    return shader;
}

void Renderer::resetMaterial()
{
    Material replacement;
    replacement.shader = type_ == RenderType::TwoD ? ShaderCompiler::builtin2D() : ShaderCompiler::builtin3D();
    material = std::move(replacement);
}

Renderer::Renderer(const std::vector<glm::vec3>& points,
                   const std::vector<unsigned int>& indices,
                   const std::vector<glm::vec3>& normals, RenderType type,
                   const std::vector<Vector2>& texCoords)
    : Renderer(points.data(), points.size(), indices.data(), indices.size(),
        checkedNormals(normals, points.size()), type, checkedTexCoords(texCoords, points.size()))
{}

Renderer::Renderer(const glm::vec3* points, std::size_t pointCount,
                   const unsigned int* indices, std::size_t indexCount,
                   const glm::vec3* normals, RenderType type, const Vector2* texCoords)
    : type_(type)
{
    if (!points || !indices || pointCount == 0 || indexCount == 0 || indexCount % 3 != 0)
        throw std::invalid_argument("Mesh requires points and triangle index triples");
    if (pointCount > static_cast<std::size_t>(std::numeric_limits<int>::max()) / sizeof(Vertex) ||
        indexCount > static_cast<std::size_t>(std::numeric_limits<int>::max()) / sizeof(unsigned int))
        throw std::invalid_argument("Mesh exceeds supported buffer size");

    // Initialize the registry before any mesh that may unregister during static teardown.
    (void)drawBuffer();
    std::vector<Vertex> vertices(pointCount);
    glm::vec3 low = points[0], high = points[0];
    for (std::size_t i = 0; i < pointCount; ++i) {
        for (int axis = 0; axis < 3; ++axis) {
            if (!std::isfinite(points[i][axis]) || (normals && !std::isfinite(normals[i][axis])))
                throw std::invalid_argument("Mesh coordinates and normals must be finite");
        }
        const Vector2 uv = texCoords ? texCoords[i] : Vector2{};
        if (!std::isfinite(uv.x) || !std::isfinite(uv.y))
            throw std::invalid_argument("Texture coordinates must be finite");
        vertices[i] = {points[i], normals ? normals[i] : glm::vec3(0.0f), uv};
        low = glm::min(low, points[i]);
        high = glm::max(high, points[i]);
    }
    for (std::size_t i = 0; i < indexCount; i += 3) {
        const auto a = indices[i], b = indices[i + 1], c = indices[i + 2];
        if (a >= pointCount || b >= pointCount || c >= pointCount)
            throw std::invalid_argument("Mesh index is out of range");
        if (!normals) {
            const auto normal = glm::cross(points[b] - points[a], points[c] - points[a]);
            vertices[a].normal += normal;
            vertices[b].normal += normal;
            vertices[c].normal += normal;
        }
    }
    if (!normals) {
        for (auto& vertex : vertices) {
            const float length = glm::length(vertex.normal);
            vertex.normal = length > 0.0f ? vertex.normal / length : glm::vec3(0, 0, 1);
        }
    }

    if (!texCoords) {
        const glm::vec3 extent = high - low;
        std::array<int, 3> axes{0, 1, 2};
        if (type == RenderType::ThreeD) {
            std::stable_sort(axes.begin(), axes.end(), [&](int a, int b) {
                return extent[a] > extent[b];
            });
            if (axes[0] > axes[1]) std::swap(axes[0], axes[1]);
        }
        auto coordinate = [&](const glm::vec3& point, int axis) {
            if (!std::isfinite(extent[axis]))
                return (point[axis] * 0.5f - low[axis] * 0.5f) /
                       (high[axis] * 0.5f - low[axis] * 0.5f);
            return extent[axis] > 0.0f ? (point[axis] - low[axis]) / extent[axis] : 0.5f;
        };
        for (auto& vertex : vertices)
            vertex.uv = {coordinate(vertex.position, axes[0]), coordinate(vertex.position, axes[1])};
    }

    resetMaterial();
    indexCount_ = static_cast<int>(indexCount);
    glGenVertexArrays(1, &vao_);
    glGenBuffers(1, &vbo_);
    glGenBuffers(1, &ebo_);
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glBufferData(GL_ARRAY_BUFFER, vertices.size() * sizeof(Vertex), vertices.data(), GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo_);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, indexCount * sizeof(unsigned int), indices, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), reinterpret_cast<void*>(offsetof(Vertex, position)));
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), reinterpret_cast<void*>(offsetof(Vertex, normal)));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex), reinterpret_cast<void*>(offsetof(Vertex, uv)));
    glEnableVertexAttribArray(2);
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    geometryId_ = nextGeometryId++;
}

SceneLighting::SceneLighting()
{
    // The registry must outlive any scene that may detach during static teardown.
    (void)drawBuffer();
}

SceneLighting::~SceneLighting()
{
    auto& buffer = drawBuffer();
    if (buffer.scene == this) buffer.scene = nullptr;
    buffer.shadowMaps.erase(this);
}

void Renderer::setDrawBufferScene(const SceneLighting* scene) noexcept
{
    drawBuffer().scene = scene;
}

bool Renderer::castsShadow() const noexcept
{
    return type_ == RenderType::ThreeD && material.castShadows && material.opacity >= 1.0f &&
           !material.texture2D.image.hasTransparency() && !material.cubemap.image.hasTransparency();
}

void Renderer::drawRegistered()
{
    auto& buffer = drawBuffer();
    const auto* scene = buffer.scene;
    const SceneShadows* shadows = nullptr;
    if (scene) {
        const auto receivesShadow = [](const Renderer* mesh) {
            return mesh->type_ == RenderType::ThreeD && mesh->material.receiveShadows;
        };
        if (std::any_of(buffer.meshes.begin(), buffer.meshes.end(), receivesShadow) &&
            std::any_of(buffer.meshes.begin(), buffer.meshes.end(), [](const Renderer* mesh) {
                return mesh->castsShadow();
            })) {
            auto& map = buffer.shadowMaps.try_emplace(scene).first->second;
            map.prepare(*scene, buffer.meshes);
            shadows = &map;
        }
    }

    for (const Renderer* mesh : buffer.meshes) {
        if (!scene || mesh->type_ == RenderType::TwoD) mesh->draw();
        else if (shadows && mesh->material.receiveShadows) mesh->draw(*scene, *shadows);
        else mesh->draw(*scene);
    }
}

bool Renderer::RegisterRenderable(const Renderer& renderable)
{
    if (!renderable.vao_) throw std::logic_error("Cannot register a moved-from Renderer");
    auto& meshes = drawBuffer().meshes;
    if (std::find(meshes.begin(), meshes.end(), &renderable) != meshes.end()) return false;
    meshes.push_back(&renderable);
    if (meshes.size() == 1) windowPresentation::setBeforeSwap(drawRegistered);
    return true;
}

bool Renderer::RemoveRenderable(const Renderer& renderable) noexcept
{
    auto& buffer = drawBuffer();
    const auto entry = std::find(buffer.meshes.begin(), buffer.meshes.end(), &renderable);
    if (entry == buffer.meshes.end()) return false;
    buffer.meshes.erase(entry);
    if (buffer.meshes.empty()) {
        buffer.shadowMaps.clear();
        windowPresentation::setBeforeSwap(nullptr);
    }
    return true;
}

void Renderer::PurgeDrawBuffer() noexcept
{
    auto& buffer = drawBuffer();
    if (buffer.meshes.empty()) return;
    buffer.meshes.clear();
    buffer.shadowMaps.clear();
    windowPresentation::setBeforeSwap(nullptr);
}

Renderer::~Renderer()
{
    RemoveRenderable(*this);
    release();
}

void Renderer::release() noexcept
{
    if (ebo_) glDeleteBuffers(1, &ebo_);
    if (vbo_) glDeleteBuffers(1, &vbo_);
    if (vao_) glDeleteVertexArrays(1, &vao_);
    vao_ = vbo_ = ebo_ = 0;
    indexCount_ = 0;
}

Renderer::Renderer(Renderer&& other) noexcept { *this = std::move(other); }

Renderer& Renderer::operator=(Renderer&& other) noexcept
{
    if (this != &other) {
        RemoveRenderable(*this);
        RemoveRenderable(other);
        release();
        transform = other.transform;
        uvRegion = other.uvRegion;
        material = std::move(other.material);
        lighting = other.lighting;
        type_ = other.type_;
        vao_ = std::exchange(other.vao_, 0);
        vbo_ = std::exchange(other.vbo_, 0);
        ebo_ = std::exchange(other.ebo_, 0);
        indexCount_ = std::exchange(other.indexCount_, 0);
        geometryId_ = std::exchange(other.geometryId_, 0);
    }
    return *this;
}

Viewer::Viewer()
{
    if (!activeViewer) activate();
}

Viewer::~Viewer() { deactivate(); }

void Viewer::activate() noexcept { activeViewer = this; }

void Viewer::deactivate() noexcept
{
    if (activeViewer == this) activeViewer = nullptr;
}

Viewer* Viewer::active() noexcept { return activeViewer; }

glm::mat4 Viewer::viewMatrix() const
{
    const glm::vec3 position = transform.position.toGlm();
    const glm::vec3 scale = transform.scale.toGlm();
    for (int axis = 0; axis < 3; ++axis) {
        if (!std::isfinite(position[axis]) || !std::isfinite(scale[axis]) || scale[axis] == 0.0f)
            throw std::invalid_argument("Viewer transform must be finite with nonzero scale");
    }
    // A camera moves the world in the opposite direction of its world transform.
    const glm::mat4 view = glm::inverse(transform.matrix());
    for (int column = 0; column < 4; ++column)
        for (int row = 0; row < 4; ++row)
            if (!std::isfinite(view[column][row]))
                throw std::invalid_argument("Viewer transform cannot be inverted reliably");
    return view;
}

glm::mat4 Viewer::viewProjectionMatrix() const
{
    return projection * viewMatrix();
}

void Renderer::draw() const
{
    draw(activeViewer ? activeViewer->viewProjectionMatrix() : glm::mat4(1.0f),
         activeViewer ? activeViewer->transform.position.toGlm() : glm::vec3(0, 0, 5));
}

void Renderer::draw(const SceneLighting& scene) const
{
    draw(scene, activeViewer ? activeViewer->viewProjectionMatrix() : glm::mat4(1.0f),
         activeViewer ? activeViewer->transform.position.toGlm() : glm::vec3(0, 0, 5));
}

namespace {
bool validColor(const glm::vec3& color)
{
    return std::isfinite(color.x) && std::isfinite(color.y) && std::isfinite(color.z)
        && color.x >= 0 && color.y >= 0 && color.z >= 0;
}

void validateSurface(const Material& material, const Lighting& lighting, const UVRegion& region)
{
    if (!validColor(material.baseColor) || !validColor(material.ambientColor) ||
        !validColor(material.diffuseColor) || !validColor(material.specularColor) ||
        !std::isfinite(material.shininess) || material.shininess < 1 ||
        !std::isfinite(material.opacity) || material.opacity < 0 || material.opacity > 1)
        throw std::invalid_argument("Material colors must be finite/nonnegative, shininess >= 1, opacity in [0,1]");

    const float directionLength = glm::length(lighting.direction);
    if (!validColor(lighting.color) || !validColor(lighting.ambientColor) ||
        !std::isfinite(directionLength) || directionLength == 0)
        throw std::invalid_argument("Lighting needs finite colors and a finite nonzero direction");

    if (!std::isfinite(region.offset.x) || !std::isfinite(region.offset.y) ||
        !std::isfinite(region.scale.x) || !std::isfinite(region.scale.y))
        throw std::invalid_argument("UV region offset and scale must be finite");
}

// A transparent draw must leave the caller's blending and depth-write choices intact.
class ScopedTransparency {
public:
    explicit ScopedTransparency(bool transparent) : active(transparent)
    {
        if (!active) return;
        blend = glIsEnabled(GL_BLEND);
        glGetBooleanv(GL_DEPTH_WRITEMASK, &depthMask);
        glGetIntegerv(GL_BLEND_SRC_RGB, &srcRGB);
        glGetIntegerv(GL_BLEND_DST_RGB, &dstRGB);
        glGetIntegerv(GL_BLEND_SRC_ALPHA, &srcAlpha);
        glGetIntegerv(GL_BLEND_DST_ALPHA, &dstAlpha);
        glGetIntegerv(GL_BLEND_EQUATION_RGB, &equationRGB);
        glGetIntegerv(GL_BLEND_EQUATION_ALPHA, &equationAlpha);

        glEnable(GL_BLEND);
        glBlendEquationSeparate(GL_FUNC_ADD, GL_FUNC_ADD);
        glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask(GL_FALSE);
    }

    ~ScopedTransparency()
    {
        if (!active) return;
        glBlendFuncSeparate(srcRGB, dstRGB, srcAlpha, dstAlpha);
        glBlendEquationSeparate(equationRGB, equationAlpha);
        glDepthMask(depthMask);
        if (!blend) glDisable(GL_BLEND);
    }

private:
    bool active;
    GLboolean blend, depthMask;
    GLint srcRGB, dstRGB, srcAlpha, dstAlpha, equationRGB, equationAlpha;
};

// Keep the selected window and caller's raster settings intact through the depth pass.
class ScopedShadowPass {
public:
    ScopedShadowPass()
        : culling_(glIsEnabled(GL_CULL_FACE)), depthTest_(glIsEnabled(GL_DEPTH_TEST)),
          scissor_(glIsEnabled(GL_SCISSOR_TEST))
    {
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &drawFramebuffer_);
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &readFramebuffer_);
        glGetIntegerv(GL_VIEWPORT, viewport_);
        glGetIntegerv(GL_CURRENT_PROGRAM, &program_);
        glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vao_);
        glGetIntegerv(GL_TEXTURE_BINDING_2D_ARRAY, &texture_);
        glGetIntegerv(GL_POLYGON_MODE, polygonMode_);
        glGetIntegerv(GL_DEPTH_FUNC, &depthFunc_);
        glGetBooleanv(GL_DEPTH_WRITEMASK, &depthMask_);
        glGetDoublev(GL_DEPTH_CLEAR_VALUE, &clearDepth_);
        glGetDoublev(GL_DEPTH_RANGE, depthRange_);
    }

    ~ScopedShadowPass()
    {
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, drawFramebuffer_);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, readFramebuffer_);
        glViewport(viewport_[0], viewport_[1], viewport_[2], viewport_[3]);
        glUseProgram(program_);
        glBindVertexArray(vao_);
        glBindTexture(GL_TEXTURE_2D_ARRAY, texture_);
        glPolygonMode(GL_FRONT_AND_BACK, polygonMode_[0]);
        glDepthFunc(depthFunc_);
        glDepthMask(depthMask_);
        glClearDepth(clearDepth_);
        glDepthRange(depthRange_[0], depthRange_[1]);
        if (culling_) glEnable(GL_CULL_FACE);
        if (!depthTest_) glDisable(GL_DEPTH_TEST);
        if (scissor_) glEnable(GL_SCISSOR_TEST);
    }

private:
    GLint drawFramebuffer_, readFramebuffer_, viewport_[4], program_, vao_, texture_, polygonMode_[2], depthFunc_;
    GLboolean culling_, depthTest_, scissor_, depthMask_;
    GLdouble clearDepth_, depthRange_[2];
};

glm::mat4 directionalShadowProjection(const DirectionalShadowBounds& bounds, const glm::vec3& direction)
{
    const auto minimum = bounds.minimum.toGlm();
    const auto maximum = bounds.maximum.toGlm();
    const auto finite = [](const glm::vec3& v) {
        return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
    };
    const auto extent = maximum - minimum;
    const float radius = glm::length(extent * 0.5f);
    if (!finite(minimum) || !finite(maximum) || !std::isfinite(radius) ||
        glm::any(glm::lessThanEqual(extent, glm::vec3(0.0f))))
        throw std::invalid_argument("Shadow bounds need finite minimum and maximum with positive extents");
    const auto center = minimum + extent * 0.5f;
    const glm::vec3 up = std::abs(direction.y) > 0.99f ? glm::vec3(0, 0, 1) : glm::vec3(0, 1, 0);
    const float padding = std::max(0.01f, radius * 0.01f);
    const auto view = glm::lookAt(center - direction * (radius + 2.0f * padding), center, up);
    glm::vec3 low(std::numeric_limits<float>::max());
    glm::vec3 high(std::numeric_limits<float>::lowest());
    for (const float x : {minimum.x, maximum.x}) {
        for (const float y : {minimum.y, maximum.y}) {
            for (const float z : {minimum.z, maximum.z}) {
                const auto corner = glm::vec3(view * glm::vec4(x, y, z, 1));
                if (!finite(corner)) throw std::invalid_argument("Shadow bounds exceed supported precision");
                low = glm::min(low, corner);
                high = glm::max(high, corner);
            }
        }
    }
    return glm::ortho(low.x - padding, high.x + padding, low.y - padding, high.y + padding,
                      -high.z - padding, -low.z + padding) * view;
}

// Only projection inputs belong in this snapshot. Brightness, filtering and bias
// affect shading, so editing them should never force a new depth pass.
struct ShadowView {
    SceneLighting::LightId id;
    LightType type;
    glm::vec3 position{0};
    glm::vec3 direction{0};
    float range = 0;
    float outer = 0;
    int firstLayer = 0;
    bool sixFaces = false;
    glm::mat4 projection{1};

    bool matches(const Light& light) const
    {
        if (type != light.type) return false;
        if (type != LightType::Directional &&
            (position != light.transform.position.toGlm() || range != light.range)) return false;
        if (type == LightType::Spot && outer != light.outerAngleDegrees) return false;
        return type == LightType::Point ||
               direction == Math::rotate({0, 0, -1}, light.transform.rotation).toGlm();
    }

    glm::mat4 faceMatrix(int face) const
    {
        if (!sixFaces) return projection;
        static const glm::vec3 axes[] = {
            {1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}
        };
        const auto axis = axes[face];
        const glm::vec3 up = axis.y == 0 ? glm::vec3(0, -1, 0) : glm::vec3(0, 0, axis.y);
        return projection * glm::lookAt(glm::vec3(0), axis, up) * glm::translate(glm::mat4(1), -position);
    }
};

bool shadowsEnabled(const Light& light)
{
    if (!(light.shadowStrength >= 0 && light.shadowStrength <= 1) ||
        !(light.shadowBias >= 0 && light.shadowBias <= 1) ||
        light.shadowFilterRadius < 0 || light.shadowFilterRadius > 2)
        throw std::invalid_argument("Shadow strength and bias must be in [0,1] and filter radius in [0,2]");
    return light.castShadows && light.receiveShadows && light.shadowStrength > 0 && light.intensity > 0;
}

ShadowView makeShadowView(SceneLighting::LightId id, const Light& light, int layer,
                          const DirectionalShadowBounds& bounds, int resolution)
{
    ShadowView view{id, light.type};
    view.firstLayer = layer;
    if (light.type != LightType::Point)
        view.direction = Math::rotate({0, 0, -1}, light.transform.rotation).toGlm();
    if (light.type == LightType::Directional) {
        view.projection = directionalShadowProjection(bounds, view.direction);
        return view;
    }
    view.position = light.transform.position.toGlm();
    view.range = light.range;
    if (!std::isfinite(view.position.x) || !std::isfinite(view.position.y) ||
        !std::isfinite(view.position.z) || !std::isfinite(view.range) || view.range <= 0)
        throw std::invalid_argument("Local shadows need a finite light position and positive range");
    if (light.type == LightType::Spot) {
        view.outer = light.outerAngleDegrees;
        if (!(view.outer > 0 && view.outer <= 90))
            throw std::invalid_argument("Spot shadow outer angle must be in (0,90]");
    } else if (light.type != LightType::Point) {
        throw std::invalid_argument("Unknown shadow light type");
    }

    // Near-hemispherical cones cannot be represented reliably by a single perspective view.
    view.sixFaces = light.type == LightType::Point || view.outer >= 85.0f;
    const float nearPlane = view.range * 0.001f;
    if (view.sixFaces) {
        // Overlap neighboring faces by the largest filter radius plus a texel for rounding.
        const float halfWidth = nearPlane * (1.0f + 6.0f / resolution);
        view.projection = glm::frustum(-halfWidth, halfWidth, -halfWidth, halfWidth, nearPlane, view.range);
    } else {
        const glm::vec3 up = std::abs(view.direction.y) > 0.99f ? glm::vec3(0, 0, 1) : glm::vec3(0, 1, 0);
        view.projection = glm::perspective(glm::radians(2 * view.outer), 1.0f, nearPlane, view.range) *
                          glm::lookAt(glm::vec3(0), view.direction, up) *
                          glm::translate(glm::mat4(1), -view.position);
    }
    return view;
}
}

struct DirectionalShadowMap::State {
    struct Caster {
        std::uint64_t geometryId;
        GLuint vao;
        GLsizei indexCount;
        glm::mat4 model;

        bool operator==(const Caster& other) const noexcept
        {
            return geometryId == other.geometryId && model == other.model;
        }
    };

    Shader depthShader;
    GLuint framebuffer = 0;
    GLuint texture = 0;
    int resolution = 0;
    const SceneLighting* scene = nullptr;
    int layers = 0;
    std::vector<ShadowView> views;
    std::vector<Caster> casters;
    GLuint legacyTexture = 0;
    int legacyLayer = -1;

    ~State()
    {
        if (framebuffer) glDeleteFramebuffers(1, &framebuffer);
        if (texture) glDeleteTextures(1, &texture);
        if (legacyTexture) glDeleteTextures(1, &legacyTexture);
    }

    // Older custom shaders expect a standalone sampler2D. Only copy a layer when
    // one of those shaders actually requests it, once per changed depth image.
    void bindDirectionalLayer(int layer)
    {
        if (!legacyTexture) glGenTextures(1, &legacyTexture);
        glBindTexture(GL_TEXTURE_2D, legacyTexture);
        if (legacyLayer == layer) return;
        GLint previous = 0;
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &previous);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, framebuffer);
        glFramebufferTextureLayer(GL_READ_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, texture, 0, layer);
        glCopyTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, 0, 0, resolution, resolution, 0);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, previous);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
        constexpr GLfloat border[] = {1, 1, 1, 1};
        glTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, border);
        legacyLayer = layer;
    }
};

DirectionalShadowMap::DirectionalShadowMap() = default;
DirectionalShadowMap::~DirectionalShadowMap() = default;

void DirectionalShadowMap::prepare(const SceneLighting& scene, const std::vector<const Renderer*>& casters)
{
    prepareLights(scene, casters, scene.shadowBounds, scene.shadowResolution, 0);
}

void DirectionalShadowMap::prepare(const SceneLighting& scene, SceneLighting::LightId lightId,
                                   const DirectionalShadowBounds& bounds,
                                   const std::vector<const Renderer*>& casters, int resolution)
{
    if (scene.light(lightId).type != LightType::Directional)
        throw std::invalid_argument("Directional shadows require a directional light");
    prepareLights(scene, casters, bounds, resolution, lightId);
}

void DirectionalShadowMap::prepareLights(const SceneLighting& scene, const std::vector<const Renderer*>& casters,
                                         const DirectionalShadowBounds& bounds, int resolution,
                                         SceneLighting::LightId selected)
{
    const bool hasDepth = state_ && state_->scene;
    if (state_) state_->scene = nullptr;
    std::vector<State::Caster> eligible;
    eligible.reserve(casters.size());
    for (const auto* caster : casters) {
        if (!caster || !caster->vao_) throw std::invalid_argument("Shadow casters must be live meshes");
        if (caster->castsShadow())
            eligible.push_back({caster->geometryId_, caster->vao_, caster->indexCount_, caster->transform.matrix()});
    }

    int layers = 0;
    std::vector<ShadowView> views;
    for (const auto& entry : scene.lights_) {
        if ((selected && entry.id != selected) || !shadowsEnabled(entry.light)) continue;
        if (resolution <= 0) throw std::invalid_argument("Shadow resolution must be positive");
        views.push_back(makeShadowView(entry.id, entry.light, layers, bounds, resolution));
        layers += views.back().sixFaces ? 6 : 1;
    }
    if (!layers || eligible.empty()) {
        state_.reset();
        return;
    }

    const bool resize = !state_ || state_->resolution != resolution || state_->layers != layers;
    const bool redrawAll = resize || !hasDepth || state_->casters != eligible;
    std::vector<std::pair<int, glm::mat4>> dirtyLayers;
    for (std::size_t i = 0; i < views.size(); ++i) {
        const auto& view = views[i];
        if (!redrawAll && i < state_->views.size()) {
            const auto& previous = state_->views[i];
            if (view.firstLayer == previous.firstLayer && view.sixFaces == previous.sixFaces &&
                view.projection == previous.projection && view.position == previous.position)
                continue;
        }
        for (int face = 0; face < (view.sixFaces ? 6 : 1); ++face) {
            dirtyLayers.emplace_back(view.firstLayer + face, view.faceMatrix(face));
        }
    }
    if (dirtyLayers.empty()) {
        state_->views = std::move(views);
        state_->scene = &scene;
        return;
    }

    if (!glad_glBindFramebuffer || !glGetString(GL_VERSION))
        throw std::logic_error("Create a Window before preparing shadows");
    if (resize) {
        GLint textureLimit = 0, layerLimit = 0;
        glGetIntegerv(GL_MAX_TEXTURE_SIZE, &textureLimit);
        glGetIntegerv(GL_MAX_ARRAY_TEXTURE_LAYERS, &layerLimit);
        if (resolution > textureLimit || layers > layerLimit)
            throw std::invalid_argument("Shadow resolution exceeds supported texture dimensions");

        auto next = std::make_unique<State>();
        next->depthShader = state_ ? state_->depthShader : ShaderCompiler::compile(
            R"(#version 330 core
layout(location=0) in vec3 position;
uniform mat4 model;
uniform mat4 viewProjection;
void main() { gl_Position = viewProjection * model * vec4(position, 1.0); }
)", "#version 330 core\nvoid main() {}\n", "Scene shadow depth shader");
        {
            ScopedShadowPass restore;
            glGenFramebuffers(1, &next->framebuffer);
            glGenTextures(1, &next->texture);
            if (!next->framebuffer || !next->texture)
                throw std::runtime_error("Could not allocate scene shadow objects");
            glBindTexture(GL_TEXTURE_2D_ARRAY, next->texture);
            glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_DEPTH_COMPONENT24, resolution, resolution, layers,
                         0, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, nullptr);
            glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            glBindFramebuffer(GL_FRAMEBUFFER, next->framebuffer);
            glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, next->texture, 0, 0);
            glDrawBuffer(GL_NONE);
            glReadBuffer(GL_NONE);
            if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
                throw std::runtime_error("Cannot allocate shadow layers. Reduce resolution or shadow light count");
        }
        next->resolution = resolution;
        next->layers = layers;
        state_ = std::move(next);
    }

    ScopedShadowPass restore;
    glBindFramebuffer(GL_FRAMEBUFFER, state_->framebuffer);
    glViewport(0, 0, resolution, resolution);
    glDisable(GL_CULL_FACE);
    glDisable(GL_SCISSOR_TEST);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glDepthMask(GL_TRUE);
    glDepthRange(0.0, 1.0);
    glClearDepth(1.0);
    const auto& shader = *state_->depthShader.state_;
    glUseProgram(shader.program);
    const auto modelLocation = shader.location("model");
    const auto viewLocation = shader.location("viewProjection");
    for (const auto& [layer, matrix] : dirtyLayers) {
        if (layer == state_->legacyLayer) state_->legacyLayer = -1;
        glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, state_->texture, 0, layer);
        glClear(GL_DEPTH_BUFFER_BIT);
        glUniformMatrix4fv(viewLocation, 1, GL_FALSE, glm::value_ptr(matrix));
        for (const auto& caster : eligible) {
            glUniformMatrix4fv(modelLocation, 1, GL_FALSE, glm::value_ptr(caster.model));
            glBindVertexArray(caster.vao);
            glDrawElements(GL_TRIANGLES, caster.indexCount, GL_UNSIGNED_INT, nullptr);
        }
    }
    state_->casters = std::move(eligible);
    state_->views = std::move(views);
    state_->scene = &scene;
}

void Shader::State::uploadUniforms(const Renderer& mesh, const glm::mat4& viewProjection,
                                   const glm::vec3& cameraPosition) const
{
    const auto model = mesh.transform.matrix();
    const GLint normalLocation = location("normalMatrix");
    glm::mat3 normalMatrix(1.0f);
    if (normalLocation >= 0) {
        const glm::mat3 basis(model);
        const float determinant = glm::determinant(basis);
        if (!std::isfinite(determinant) || std::abs(determinant) < 1e-12f)
            throw std::invalid_argument("Lit mesh transform must be invertible to transform normals");
        normalMatrix = glm::transpose(glm::inverse(basis));
    }

    // OpenGL ignores location -1, so shaders may omit any unused inputs.
    glUseProgram(program);
    glUniformMatrix4fv(location("model"), 1, GL_FALSE, glm::value_ptr(model));
    glUniformMatrix4fv(location("viewProjection"), 1, GL_FALSE, glm::value_ptr(viewProjection));
    glUniformMatrix3fv(normalLocation, 1, GL_FALSE, glm::value_ptr(normalMatrix));
    glUniform2f(location("uvOffset"), mesh.uvRegion.offset.x, mesh.uvRegion.offset.y);
    glUniform2f(location("uvScale"), mesh.uvRegion.scale.x, mesh.uvRegion.scale.y);

    const auto setVector = [&](const char* name, const glm::vec3& value) {
        glUniform3fv(location(name), 1, glm::value_ptr(value));
    };
    setVector("material.baseColor", mesh.material.baseColor);
    setVector("material.ambientColor", mesh.material.ambientColor);
    setVector("material.diffuseColor", mesh.material.diffuseColor);
    setVector("material.specularColor", mesh.material.specularColor);
    glUniform1f(location("material.shininess"), mesh.material.shininess);
    glUniform1f(location("material.opacity"), mesh.material.opacity);

    setVector("cameraPosition", cameraPosition);
    setVector("lightDirection", mesh.lighting.direction);
    setVector("lightColor", mesh.lighting.color);
    setVector("lightAmbientColor", mesh.lighting.ambientColor);
}

void Renderer::draw(const glm::mat4& viewProjection, const glm::vec3& cameraPosition) const
{
    drawWithLighting(nullptr, viewProjection, cameraPosition);
}

void Renderer::draw(const SceneLighting& scene, const glm::mat4& viewProjection,
                    const glm::vec3& cameraPosition) const
{
    drawWithLighting(&scene, viewProjection, cameraPosition);
}

void Renderer::draw(const SceneLighting& scene, const DirectionalShadowMap& shadows) const
{
    draw(scene, shadows, activeViewer ? activeViewer->viewProjectionMatrix() : glm::mat4(1.0f),
         activeViewer ? activeViewer->transform.position.toGlm() : glm::vec3(0, 0, 5));
}

void Renderer::draw(const SceneLighting& scene, const DirectionalShadowMap& shadows,
                    const glm::mat4& viewProjection, const glm::vec3& cameraPosition) const
{
    drawWithLighting(&scene, viewProjection, cameraPosition, &shadows);
}

void Renderer::uploadSceneLighting(const Shader::State& shader, const SceneLighting* scene) const
{
    const GLint countLocation = shader.location("sceneLightCount");
    const GLint ambientLocation = shader.location("sceneAmbientColor");
    const auto& uniforms = shader.sceneLightArrays;
    const bool hasArrays = std::any_of(uniforms.begin(), uniforms.end(),
                                       [](const UniformArray& array) { return array.location >= 0; });
    if (countLocation < 0 && ambientLocation < 0 && !hasArrays) return;

    if (!scene) {
        glUniform1i(countLocation, -1);
        glUniform3fv(ambientLocation, 1, glm::value_ptr(lighting.ambientColor));
        return;
    }
    if (!validColor(scene->ambientColor))
        throw std::invalid_argument("Scene ambient color must be finite and nonnegative");

    if (hasArrays && scene->size() > 0) {
        using LightArray = std::array<glm::vec4, SceneLighting::maxLights>;
        std::array<LightArray, sceneLightArrayNames.size()> packed;
        auto& [positions, directions, colors, cones] = packed;

        for (std::size_t i = 0; i < scene->size(); ++i) {
            const auto& light = scene->lights_[i].light;
            const bool positional = light.type == LightType::Point || light.type == LightType::Spot;
            const bool aimed = light.type == LightType::Directional || light.type == LightType::Spot;
            if (!aimed && !positional)
                throw std::invalid_argument("Unknown scene light type");
            if (!validColor(light.color) || !std::isfinite(light.intensity) || light.intensity < 0.0f)
                throw std::invalid_argument("Light color and intensity must be finite and nonnegative");

            glm::vec3 position(0.0f);
            float range = 0.0f;
            if (positional) {
                position = light.transform.position.toGlm();
                if (!std::isfinite(position.x) || !std::isfinite(position.y) || !std::isfinite(position.z) ||
                    !std::isfinite(light.range) || light.range <= 0.0f)
                    throw std::invalid_argument("Point and spot lights need a finite position and positive range");
                range = light.range;
            }
            const auto direction = aimed ? Math::rotate({0.0f, 0.0f, -1.0f}, light.transform.rotation).toGlm()
                                         : glm::vec3(0.0f);

            glm::vec4 cone(0.0f);
            if (light.type == LightType::Spot) {
                const float inner = light.innerAngleDegrees;
                const float outer = light.outerAngleDegrees;
                if (!std::isfinite(inner) || !std::isfinite(outer) || inner < 0.0f || inner >= outer || outer > 90.0f)
                    throw std::invalid_argument("Spot half angles must satisfy 0 <= inner < outer <= 90 degrees");
                cone = {Math::cos(Math::radians(inner)), Math::cos(Math::radians(outer)), 0.0f, 0.0f};
            }
            positions[i] = glm::vec4(position, static_cast<float>(light.type));
            directions[i] = glm::vec4(direction, range);
            colors[i] = glm::vec4(light.color, light.intensity);
            cones[i] = cone;
        }

        for (std::size_t i = 0; i < uniforms.size(); ++i) {
            const auto& uniform = uniforms[i];
            if (uniform.location < 0) continue;
            const auto count = std::min(uniform.size, static_cast<GLsizei>(scene->size()));
            glUniform4fv(uniform.location, count, glm::value_ptr(packed[i][0]));
        }
    }

    glUniform1i(countLocation, static_cast<GLint>(scene->size()));
    glUniform3fv(ambientLocation, 1, glm::value_ptr(scene->ambientColor));
}

void Renderer::drawWithLighting(const SceneLighting* scene, const glm::mat4& viewProjection,
                                const glm::vec3& cameraPosition, const DirectionalShadowMap* shadows) const
{
    if (!vao_) throw std::logic_error("Cannot draw a moved-from Renderer");
    validateSurface(material, lighting, uvRegion);
    const auto& surface = material.texture2D;
    const auto& cube = material.cubemap;
    if (surface.image.isCubemap())
        throw std::invalid_argument("material.texture2D requires an image loaded with Texture::load2D");
    if (cube.image.valid() && !cube.image.isCubemap())
        throw std::invalid_argument("material.cubemap requires an image loaded with Texture::loadCubemap");

    Shader shader = material.shader;
    if (!shader.valid())
        shader = type_ == RenderType::TwoD ? ShaderCompiler::builtin2D() : ShaderCompiler::builtin3D();
    const auto& state = *shader.state_;
    state.uploadUniforms(*this, viewProjection, cameraPosition);
    uploadSceneLighting(state, scene);

    // Different sampler types must use distinct units, even when one image is absent.
    const GLint textureLocation = state.location("surfaceTexture");
    const GLint cubeLocation = state.location("surfaceCubemap");
    const GLint shadowLocation = state.location("directionalShadowMap");
    const GLint layersLocation = state.location("shadowMaps");
    const GLint settingsLocation = state.location("shadowSettings[0]");
    const GLint matricesLocation = state.location("shadowMatrices[0]");
    GLint shadowIndex = -1;
    int legacyLayer = -1;
    bool useLayers = false;
    auto* map = shadows ? shadows->state_.get() : nullptr;
    if (scene && scene->size() && (shadowLocation >= 0 || layersLocation >= 0)) {
        std::array<glm::vec4, SceneLighting::maxLights> settings;
        std::array<glm::mat4, SceneLighting::maxLights> matrices;
        settings.fill(glm::vec4(0));
        matrices.fill(glm::mat4(1));
        if (material.receiveShadows && type_ == RenderType::ThreeD && map && map->scene == scene) {
            for (std::size_t i = 0; i < scene->size(); ++i) {
                const auto& entry = scene->lights_[i];
                const auto& light = entry.light;
                if (!shadowsEnabled(light)) continue;
                const auto view = std::find_if(map->views.begin(), map->views.end(),
                    [&](const ShadowView& candidate) { return candidate.id == entry.id; });
                if (view == map->views.end() || !view->matches(light)) continue;
                const float layer = static_cast<float>(view->firstLayer + 1);
                settings[i] = {view->sixFaces ? -layer : layer, light.shadowStrength,
                               light.shadowBias, static_cast<float>(light.shadowFilterRadius)};
                matrices[i] = view->projection;
                useLayers = layersLocation >= 0;
                if (shadowLocation >= 0 && shadowIndex < 0 && light.type == LightType::Directional) {
                    shadowIndex = static_cast<GLint>(i);
                    legacyLayer = view->firstLayer;
                    glUniformMatrix4fv(state.location("shadowViewProjection"), 1, GL_FALSE,
                                       glm::value_ptr(view->projection));
                }
            }
        }
        const auto count = static_cast<GLsizei>(scene->size());
        glUniform4fv(settingsLocation, count, glm::value_ptr(settings.front()));
        if (useLayers) glUniformMatrix4fv(matricesLocation, count, GL_FALSE, glm::value_ptr(matrices.front()));
    }
    glUniform1i(state.location("shadowLightIndex"), shadowIndex);
    glUniform1i(layersLocation, 3);
    const bool useTexture = textureLocation >= 0 && surface.image.valid();
    const bool useCube = cubeLocation >= 0 && cube.image.valid();
    glUniform1i(textureLocation, 0);
    glUniform1i(cubeLocation, 1);
    glUniform1i(shadowLocation, 2);
    glUniform1i(state.location("hasTexture2D"), useTexture);
    glUniform1i(state.location("hasCubemap"), useCube);

    GLint previousUnit = GL_TEXTURE0, previous2D = 0, previousCube = 0, previousShadow = 0;
    GLint previousLayers = 0;
    const bool hasSamplers = textureLocation >= 0 || cubeLocation >= 0 || shadowIndex >= 0 || useLayers;
    if (hasSamplers) glGetIntegerv(GL_ACTIVE_TEXTURE, &previousUnit);
    if (textureLocation >= 0) {
        glActiveTexture(GL_TEXTURE0);
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &previous2D);
        if (useTexture) surface.image.bind(surface.sampling);
        else glBindTexture(GL_TEXTURE_2D, 0);
    }
    if (cubeLocation >= 0) {
        glActiveTexture(GL_TEXTURE1);
        glGetIntegerv(GL_TEXTURE_BINDING_CUBE_MAP, &previousCube);
        if (useCube) cube.image.bind(cube.sampling);
        else glBindTexture(GL_TEXTURE_CUBE_MAP, 0);
    }
    if (shadowIndex >= 0) {
        glActiveTexture(GL_TEXTURE2);
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &previousShadow);
        map->bindDirectionalLayer(legacyLayer);
    }
    if (useLayers) {
        glActiveTexture(GL_TEXTURE3);
        glGetIntegerv(GL_TEXTURE_BINDING_2D_ARRAY, &previousLayers);
        glBindTexture(GL_TEXTURE_2D_ARRAY, map->texture);
    }

    // Every mesh uses the same winding and culling rules from Core.
    const bool transparent = material.opacity < 1 ||
        (useTexture && surface.image.hasTransparency()) ||
        (useCube && cube.image.hasTransparency());
    ScopedTransparency blending(transparent);
    glBindVertexArray(vao_);
    glDrawElements(GL_TRIANGLES, indexCount_, GL_UNSIGNED_INT, nullptr);
    glBindVertexArray(0);

    if (textureLocation >= 0) {
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(previous2D));
    }
    if (cubeLocation >= 0) {
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_CUBE_MAP, static_cast<GLuint>(previousCube));
    }
    if (shadowIndex >= 0) {
        glActiveTexture(GL_TEXTURE2);
        glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(previousShadow));
    }
    if (useLayers) {
        glActiveTexture(GL_TEXTURE3);
        glBindTexture(GL_TEXTURE_2D_ARRAY, static_cast<GLuint>(previousLayers));
    }
    if (hasSamplers) glActiveTexture(static_cast<GLenum>(previousUnit));
}

Renderer Renderer::rectangle(float width, float height)
{
    positive(width);
    positive(height);
    Mesh mesh;
    mesh.face({{-width/2, -height/2, 0}, {width/2, -height/2, 0},
               {width/2, height/2, 0}, {-width/2, height/2, 0}}, quadUV);
    return mesh.renderer(RenderType::TwoD);
}

Renderer Renderer::triangle(float side)
{
    positive(side);
    const float height = side * std::sqrt(3.0f) / 2.0f;
    Mesh mesh;
    mesh.face({{-side/2, -height/3, 0}, {side/2, -height/3, 0}, {0, 2*height/3, 0}}, {{0,0}, {1,0}, {0.5f,1}});
    return mesh.renderer(RenderType::TwoD);
}

Renderer Renderer::cube(float side)
{
    positive(side);
    const float h = side / 2;
    const glm::vec3 p[] = {{-h,-h,-h}, {h,-h,-h}, {h,h,-h}, {-h,h,-h},
                           {-h,-h,h}, {h,-h,h}, {h,h,h}, {-h,h,h}};
    Mesh mesh;
    mesh.face({p[4],p[5],p[6],p[7]}, quadUV);
    mesh.face({p[1],p[0],p[3],p[2]}, quadUV);
    mesh.face({p[5],p[1],p[2],p[6]}, quadUV);
    mesh.face({p[0],p[4],p[7],p[3]}, quadUV);
    mesh.face({p[3],p[7],p[6],p[2]}, quadUV);
    mesh.face({p[0],p[1],p[5],p[4]}, quadUV);
    return mesh.renderer();
}

Renderer Renderer::prism(float radius, float depth, unsigned int sides)
{
    positive(radius);
    positive(depth);
    if (sides < 3 || sides > 4096)
        throw std::invalid_argument("Prism side count must be between 3 and 4096");
    Mesh mesh;
    for (unsigned int i = 0; i < sides; ++i) {
        const float a = glm::half_pi<float>() + glm::two_pi<float>() * i / sides;
        const float b = glm::half_pi<float>() + glm::two_pi<float>() * (i + 1) / sides;
        const glm::vec3 frontA{radius * std::cos(a), radius * std::sin(a), depth/2};
        const glm::vec3 frontB{radius * std::cos(b), radius * std::sin(b), depth/2};
        const glm::vec3 backA{frontA.x, frontA.y, -depth/2};
        const glm::vec3 backB{frontB.x, frontB.y, -depth/2};
        const Vector2 capA{0.5f + 0.5f * std::cos(a), 0.5f + 0.5f * std::sin(a)};
        const Vector2 capB{0.5f + 0.5f * std::cos(b), 0.5f + 0.5f * std::sin(b)};
        mesh.face({{0,0,depth/2}, frontA, frontB}, {{0.5f,0.5f}, capA, capB});
        mesh.face({{0,0,-depth/2}, backB, backA},
                  {{0.5f,0.5f}, {1.0f-capB.x,capB.y}, {1.0f-capA.x,capA.y}});
        mesh.face({backA, backB, frontB, frontA}, quadUV);
    }
    return mesh.renderer();
}
