#include "renderer.hpp"
#include "assets.hpp"
#include "util.hpp"
#include <glad/gl.h>
#include <glm/gtc/constants.hpp>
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

out vec4 fragmentColor;
vec3 safeNormal(vec3 v) { return v / max(length(v), 0.000001); }

vec3 directLight(vec3 base, vec3 n, vec3 v, vec3 l, vec3 radiance) {
    float diffuse = max(dot(n, l), 0.0);
    if (diffuse <= 0.0) return vec3(0.0);
    float specular = pow(max(dot(n, safeNormal(l + v)), 0.0), material.shininess);
    return radiance * (base * material.diffuseColor * diffuse + material.specularColor * specular);
}

vec3 sceneLight(int index, vec3 base, vec3 n, vec3 v) {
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
        for (int i = 0; i < sceneLightCount; ++i)
            color += sceneLight(i, base, n, v);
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
        {"hasTexture2D", GL_BOOL}, {"hasCubemap", GL_BOOL}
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
}

Renderer::~Renderer() { release(); }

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
                                const glm::vec3& cameraPosition) const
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
    const bool useTexture = textureLocation >= 0 && surface.image.valid();
    const bool useCube = cubeLocation >= 0 && cube.image.valid();
    glUniform1i(textureLocation, 0);
    glUniform1i(cubeLocation, 1);
    glUniform1i(state.location("hasTexture2D"), useTexture);
    glUniform1i(state.location("hasCubemap"), useCube);

    GLint previousUnit = GL_TEXTURE0, previous2D = 0, previousCube = 0;
    const bool hasSamplers = textureLocation >= 0 || cubeLocation >= 0;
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
